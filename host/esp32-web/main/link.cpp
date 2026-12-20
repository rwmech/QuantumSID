/*
 * link.cpp
 * Description: UART link to the sound module, protocol 1 (docs/protocol.md)
 * Status: complete, first run against a module 2026-12-19
 * Required: ESP-IDF 5.4 (esp_driver_uart, esp_driver_gpio), common/ frame codec
 *
 * Two kinds of traffic share the wire. Commands wait for their answer, one at a time.
 * Notes are written straight to the driver's buffer by whoever has them and never wait
 * for anything. The driver must never be full: whoever waits for it holds its lock, and a
 * key would wait behind that lock. So everything else waits here until the wire is almost
 * free, and the most a key can find in front of it is one command and six notes.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "link.h"

#include <string.h>

#include <algorithm>
#include <atomic>

#include "app.h"
#include "board.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/task.h"
#include "player.h"
#include "qsid_frame.h"
#include "qsid_instrument.h"
#include "sound.h"
#include "status_light.h"
#include "timing.h"

static_assert(kModuleBaud == qsid::kUartBaud, "board.h and the protocol disagree");

namespace modlink {
namespace {

const char *TAG = "link";

constexpr int kUartBuffer = 4096;
constexpr int64_t kByteUs = 10000000LL / kModuleBaud;  // start bit, 8 data bits, stop bit
constexpr uint8_t kMonitorHz = 25;
constexpr int kHelloMs = 500;
constexpr int kHelloAgainMs = 5000;  // to a module that answers but does not match
constexpr int kStatusBusyMs = 250;
constexpr int kStatusIdleMs = 1000;
constexpr uint32_t kErrorLightMs = 3000;
const char *kSoundOffText =
    "The sound module is connected, but its sound is off. Unplug the module to start it again";

TaskHandle_t g_link_task = nullptr;
SemaphoreHandle_t g_reply_ready = nullptr;
Lock g_command_lock;
uint8_t g_seq = 0;

// Short copies only, so a spinlock does
portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
struct {
    bool active;
    uint8_t seq;
    uint8_t type;
    uint8_t len;
    uint8_t payload[qsid::kMaxPayload];
} g_reply;
Module g_module = {};
Status g_status = {};
Stats g_stats = {};
LinkErrors g_errors;
int64_t g_answered_at = 0;  // the last STATUS, link task only
uint8_t g_monitor[qsid::kMonitorSize];
bool g_monitor_new = false;
ModuleFigures g_figures;
Wire g_wire(kByteUs);

std::atomic<bool> g_want_monitor{false};
std::atomic<bool> g_module_started{false};

bool take_wire(size_t n, size_t ahead, int64_t &done)
{
    portENTER_CRITICAL(&g_mux);
    const bool ok = g_wire.take(esp_timer_get_time(), n, ahead, done);
    portEXIT_CRITICAL(&g_mux);
    return ok;
}

// Returns the time its last bit leaves, or 0 if it was not sent.
int64_t send_frame(uint8_t type, uint8_t seq, const uint8_t *payload, size_t len, size_t ahead, bool may_wait)
{
    uint8_t out[qsid::kMaxEncodedFrame];
    const size_t n = qsid::encode_frame(type, seq, payload, len, out, sizeof out);
    if (n == 0) {
        return 0;
    }
    int64_t done = 0;
    while (!take_wire(n, ahead, done)) {
        if (!may_wait) {
            return 0;
        }
        vTaskDelay(1);
    }
    return uart_write_bytes(kModuleUart, out, n) == static_cast<int>(n) ? done : 0;
}

// Sends a command and waits for the answer with the same number. A retry keeps the
// number, so a late answer to the first try counts for the second.
int exchange(uint8_t type, const void *payload, size_t len, uint8_t want, uint8_t *out, size_t &out_len,
             int tries)
{
    Guard g(g_command_lock);
    g_seq = g_seq == 255 ? 1 : g_seq + 1;  // 0 is for the module's own events
    for (int i = 0; i < tries; i++) {
        xSemaphoreTake(g_reply_ready, 0);
        portENTER_CRITICAL(&g_mux);
        g_reply.active = true;
        g_reply.seq = g_seq;
        portEXIT_CRITICAL(&g_mux);
        send_frame(type, g_seq, static_cast<const uint8_t *>(payload), len, Wire::kCanWait, true);
        if (xSemaphoreTake(g_reply_ready, pdMS_TO_TICKS(qsid::kHostTimeoutMs)) == pdTRUE) {
            // active is off again, so the receive task leaves the reply alone
            if (g_reply.type == qsid::MSG_ACK && g_reply.len == 1) {
                const uint8_t result = g_reply.payload[0];
                return want == qsid::MSG_ACK || result != qsid::RES_OK ? result : kBadReply;
            }
            if (g_reply.type != want || g_reply.len > out_len) {
                return kBadReply;
            }
            memcpy(out, g_reply.payload, g_reply.len);
            out_len = g_reply.len;
            return kOk;
        }
        portENTER_CRITICAL(&g_mux);
        g_reply.active = false;
        if (g_module.connected) {
            g_errors.timeout();
        }
        portEXIT_CRITICAL(&g_mux);
    }
    return kTimeout;
}

void handle_frame(const qsid::Frame &f)
{
    if (f.type == qsid::MSG_MONITOR) {
        if (f.len == qsid::kMonitorSize) {
            portENTER_CRITICAL(&g_mux);
            memcpy(g_monitor, f.payload, sizeof g_monitor);
            g_monitor_new = true;
            portEXIT_CRITICAL(&g_mux);
            const uint8_t *voice = f.payload + 1 + qsid::kSidRegisters;
            status_light::levels(voice[0], voice[1], voice[2]);
        }
        return;
    }
    if (f.type == qsid::MSG_EVENT) {
        switch (f.len ? f.payload[0] : 0) {
        case qsid::EVT_TUNE_STOPPED_BY_KEY:
            player::send(player::Cmd::KeyStop);
            break;
        case qsid::EVT_TUNE_ERROR:
            player::send(player::Cmd::Error);
            status_light::error(kErrorLightMs);
            break;
        case qsid::EVT_MODULE_STARTED:
            g_module_started = true;
            xTaskNotifyGive(g_link_task);
            break;
        default:
            break;
        }
        return;
    }
    bool mine = false;
    portENTER_CRITICAL(&g_mux);
    if (g_reply.active && f.seq == g_reply.seq) {
        g_reply.active = false;
        g_reply.type = f.type;
        g_reply.len = f.len;
        memcpy(g_reply.payload, f.payload, f.len);
        mine = true;
    }
    portEXIT_CRITICAL(&g_mux);
    if (mine) {
        xSemaphoreGive(g_reply_ready);
    }
}

void receive_task(void *)
{
    // Installed from this task so the interrupt is served by the MIDI core
    uart_config_t conf = {};
    conf.baud_rate = kModuleBaud;
    conf.data_bits = UART_DATA_8_BITS;
    conf.parity = UART_PARITY_DISABLE;
    conf.stop_bits = UART_STOP_BITS_1;
    conf.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    conf.source_clk = UART_SCLK_DEFAULT;
    ESP_ERROR_CHECK(uart_driver_install(kModuleUart, kUartBuffer, kUartBuffer, 0, nullptr, ESP_INTR_FLAG_IRAM));
    ESP_ERROR_CHECK(uart_param_config(kModuleUart, &conf));
    ESP_ERROR_CHECK(uart_set_pin(kModuleUart, kPinModuleTx, kPinModuleRx, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    gpio_pullup_en(kPinModuleRx);  // quiet line while no module is wired up
    xTaskNotifyGive(g_link_task);

    static qsid::FrameDecoder decoder;
    uint8_t buf[256];
    for (;;) {
        int n = uart_read_bytes(kModuleUart, buf, 1, portMAX_DELAY);
        size_t more = 0;
        if (n == 1 && uart_get_buffered_data_len(kModuleUart, &more) == ESP_OK && more) {
            const int got = uart_read_bytes(kModuleUart, buf + 1, std::min(more, sizeof buf - 1), 0);
            n += std::max(got, 0);
        }
        // The count comes before the frame, which may say that the module has just started
        const auto count = [] {
            portENTER_CRITICAL(&g_mux);
            g_errors.bad_frames(decoder.dropped());
            portEXIT_CRITICAL(&g_mux);
        };
        for (int i = 0; i < n; i++) {
            if (decoder.feed(buf[i])) {
                count();
                handle_frame(decoder.frame());
            }
        }
        count();
    }
}

void busy_changed(void *)
{
    BaseType_t wake = pdFALSE;
    vTaskNotifyGiveFromISR(g_link_task, &wake);
    portYIELD_FROM_ISR(wake);
}

bool hello()
{
    uint8_t raw[qsid::kMaxPayload];
    size_t len = sizeof raw;
    qsid::Info info = {};
    if (exchange(qsid::CMD_HELLO, nullptr, 0, qsid::MSG_INFO, raw, len, 1) != kOk ||
        !qsid::decode_info(raw, len, info)) {
        return false;
    }
    Module m = {};
    m.connected = true;
    m.matches = info.protocol == qsid::kProtocolVersion && info.instrument_size == qsid::kInstrumentSize &&
                info.part_size == qsid::kPartSize && info.instrument_slots >= qsid::kInstrumentSlots &&
                info.part_count >= qsid::kPartCount;
    m.protocol = info.protocol;
    m.major = info.fw_major;
    m.minor = info.fw_minor;
    m.patch = info.fw_patch;
    m.sids = info.sid_count;
    m.slots = info.instrument_slots;
    m.parts = info.part_count;
    m.max_tune = info.max_tune_size;
    m.flash = info.flash_size;
    portENTER_CRITICAL(&g_mux);
    g_module = m;
    portEXIT_CRITICAL(&g_mux);
    ESP_LOGI(TAG, "module firmware %u.%u.%u, protocol %u%s", m.major, m.minor, m.patch, m.protocol,
             m.matches ? "" : ", does not match this firmware");
    return true;
}

void lost(const char *why)
{
    bool was;
    portENTER_CRITICAL(&g_mux);
    was = g_module.connected;
    g_module.connected = false;
    g_status = {0, 0, 0, 0, 0, 0, 0, 0, g_status.serial + 1};
    g_figures.forget();
    g_errors.lost();
    portEXIT_CRITICAL(&g_mux);
    if (was) {
        ESP_LOGW(TAG, "%s", why);
        player::send(player::Cmd::Lost);
        status_light::error(kErrorLightMs);
        app::changed();
    }
}

void set_sound_off(bool off)
{
    portENTER_CRITICAL(&g_mux);
    const bool was = g_module.sound_off;
    g_module.sound_off = off;
    portEXIT_CRITICAL(&g_mux);
    if (off && !was) {
        ESP_LOGE(TAG, "%s", kSoundOffText);
        app::changed();
    }
}

enum class Answer { None, SoundOff, Ok };

Answer ask_status()
{
    uint8_t raw[qsid::kMaxPayload];
    size_t len = sizeof raw;
    qsid::Status s = {};
    const int result =
        exchange(qsid::CMD_STATUS, nullptr, 0, qsid::MSG_STATUS, raw, len, qsid::kHostTries);
    if (result == qsid::RES_SOUND_OFF) {
        return Answer::SoundOff;
    }
    if (result != kOk || !qsid::decode_status(raw, len, s)) {
        return Answer::None;
    }
    static int64_t told_at = 0;
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&g_mux);
    const Status old = g_status;
    g_status = {s.state,    s.subtune,   s.subtune_count,  s.chip_model,  s.play_time_ms,
                s.cpu_load, s.underruns, s.dropped_frames, old.serial + 1};
    portEXIT_CRITICAL(&g_mux);
    const bool news = old.state != s.state || old.song != s.subtune || old.songs != s.subtune_count ||
                      old.chip != s.chip_model;
    const bool numbers = old.cpu != s.cpu_load || old.underruns != s.underruns ||
                         old.dropped != s.dropped_frames || s.state == qsid::STATE_TUNE;
    if (news || (numbers && now - told_at >= 1000000)) {
        told_at = now;
        app::changed();
    }
    return Answer::Ok;
}

int read_board(qsid::Board &b)
{
    uint8_t raw[qsid::kMaxPayload];
    size_t len = sizeof raw;
    const int result = exchange(qsid::CMD_BOARD, nullptr, 0, qsid::MSG_BOARD, raw, len, 1);
    return result == kOk && !qsid::decode_board(raw, len, b) ? kBadReply : result;
}

void restarted()
{
    portENTER_CRITICAL(&g_mux);
    g_stats.restarts++;
    g_errors.restarted();
    portEXIT_CRITICAL(&g_mux);
}

// The message that it has started is often lost in the noise of the start itself. How long it
// has been running tells the same. Firmware from before 2026-12-19 does not say.
bool started_since(int64_t at)
{
    qsid::Board b = {};
    return read_board(b) == kOk && b.uptime_s * 1000000LL < esp_timer_get_time() - at;
}

// One try only. It asks again a second later anyway, and STATUS finds out if the module is gone.
void ask_board()
{
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&g_mux);
    const bool due = g_figures.due(now);
    if (due) {
        g_figures.asked(now);
    }
    portEXIT_CRITICAL(&g_mux);
    if (!due) {
        return;
    }
    qsid::Board b = {};
    const int result = read_board(b);
    portENTER_CRITICAL(&g_mux);
    if (result == kOk) {
        g_figures.board(esp_timer_get_time(), b);
    } else if (result != kTimeout) {
        g_figures.refused();
    }
    portEXIT_CRITICAL(&g_mux);
}

void link_task(void *)
{
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);  // the UART is ready

    gpio_config_t busy = {};
    busy.pin_bit_mask = 1ULL << kPinModuleBusy;
    busy.mode = GPIO_MODE_INPUT;
    busy.pull_down_en = GPIO_PULLDOWN_ENABLE;
    busy.intr_type = GPIO_INTR_ANYEDGE;
    ESP_ERROR_CHECK(gpio_config(&busy));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(kPinModuleBusy, busy_changed, nullptr));

    bool monitor_on = false;
    bool greet = false;  // it has none of our sounds yet
    bool told = false;  // of a restart, since the last answer
    int wait_ms = 0;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait_ms));
        if (g_module_started.exchange(false) && g_answered_at) {
            if (!told) {
                restarted();
            }
            told = true;
            lost("the module restarted");
        }
        Module m = module();
        if (!m.connected || !m.matches) {
            monitor_on = false;
            if (!hello()) {
                lost("the module does not answer");
                wait_ms = kHelloMs;
                continue;
            }
            m = module();
            app::changed();
            if (!m.matches) {
                wait_ms = kHelloAgainMs;
                continue;
            }
            greet = true;
            if (g_answered_at && !told && started_since(g_answered_at)) {
                restarted();
            }
        }
        // HELLO is answered even with the sound off, so STATUS is what tells
        const Answer answer = ask_status();
        if (answer == Answer::None) {
            lost("the module stopped answering");
            wait_ms = 0;
            continue;
        }
        set_sound_off(answer == Answer::SoundOff);
        g_answered_at = esp_timer_get_time();
        told = false;
        portENTER_CRITICAL(&g_mux);
        g_errors.answered();
        portEXIT_CRITICAL(&g_mux);
        ask_board();
        if (answer == Answer::SoundOff) {
            monitor_on = false;
            greet = true;
            status_light::error(kErrorLightMs);
            wait_ms = kStatusIdleMs;
            continue;
        }
        if (greet) {
            greet = false;
            // It may still hold notes from before this board restarted
            send_frame(qsid::CMD_PANIC, 0, nullptr, 0, Wire::kCanWait, true);
            sound::push_all();
        }
        const bool want = g_want_monitor || status_light::on();  // the levels are in there
        if (want != monitor_on) {
            const uint8_t rate = want ? kMonitorHz : 0;
            if (command(qsid::CMD_MONITOR, &rate, 1) == kOk) {
                monitor_on = want;
            }
        }
        wait_ms = status().state == qsid::STATE_TUNE ? kStatusBusyMs : kStatusIdleMs;
    }
}

}  // namespace

bool ready()
{
    portENTER_CRITICAL(&g_mux);
    const bool yes = g_module.connected && g_module.matches && !g_module.sound_off;
    portEXIT_CRITICAL(&g_mux);
    return yes;
}

void start()
{
    g_reply_ready = xSemaphoreCreateBinary();
    xTaskCreatePinnedToCore(link_task, "link", 4096, nullptr, kPrioLink, &g_link_task, kCoreWeb);
    xTaskCreatePinnedToCore(receive_task, "link_rx", 4096, nullptr, kPrioLinkRx, nullptr, kCoreMidi);
}

bool midi(uint8_t status, uint8_t data1, uint8_t data2, int64_t t0, Hurry hurry)
{
    if (!ready()) {
        return true;  // nobody is there to miss it
    }
    const uint8_t payload[4] = {0, status, data1, data2};  // SID 0
    const bool can_wait = hurry == Hurry::CanWait;
    const bool key_up = (status & 0xf0) == 0x80;
    const size_t ahead = can_wait               ? Wire::kCanWait
                         : hurry == Hurry::Must ? Wire::kMust
                         : key_up               ? Wire::kKeyUp
                                                : Wire::kKey;
    const int64_t done = send_frame(qsid::CMD_MIDI, 0, payload, sizeof payload, ahead, can_wait);
    if (done && t0) {
        const uint32_t took = static_cast<uint32_t>(done - t0);
        portENTER_CRITICAL(&g_mux);
        g_stats.worst_us = std::max(g_stats.worst_us, took);
        portEXIT_CRITICAL(&g_mux);
    }
    return done != 0;
}

void panic()
{
    if (ready()) {
        send_frame(qsid::CMD_PANIC, 0, nullptr, 0, Wire::kKeyUp, false);
    }
}

int command(uint8_t type, const void *payload, size_t len)
{
    const Module m = module();
    if (!m.connected) {
        return kOffline;
    }
    if (!m.matches) {
        return kMismatch;
    }
    if (m.sound_off) {
        return qsid::RES_SOUND_OFF;
    }
    size_t none = 0;
    return exchange(type, payload, len, qsid::MSG_ACK, nullptr, none, qsid::kHostTries);
}

void poll_now()
{
    if (g_link_task) {
        xTaskNotifyGive(g_link_task);
    }
}

void want_monitor(bool on)
{
    if (g_want_monitor.exchange(on) != on) {
        poll_now();
    }
}

bool take_monitor(uint8_t out[29])
{
    static_assert(qsid::kMonitorSize == 29, "the page expects 29 bytes");
    portENTER_CRITICAL(&g_mux);
    const bool is_new = g_monitor_new;
    if (is_new) {
        memcpy(out, g_monitor, sizeof g_monitor);
        g_monitor_new = false;
    }
    portEXIT_CRITICAL(&g_mux);
    return is_new;
}

ModuleFigures::State figures(qsid::Board &out)
{
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&g_mux);
    const ModuleFigures::State state = g_figures.state(now);
    out = g_figures.board();
    g_figures.watch(now);
    const bool due = g_figures.due(now);
    portEXIT_CRITICAL(&g_mux);
    if (due && state == ModuleFigures::State::Waiting) {
        poll_now();  // somebody has just begun to look
    }
    return state;
}

Module module()
{
    portENTER_CRITICAL(&g_mux);
    const Module m = g_module;
    portEXIT_CRITICAL(&g_mux);
    return m;
}

Status status()
{
    portENTER_CRITICAL(&g_mux);
    const Status s = g_status;
    portEXIT_CRITICAL(&g_mux);
    return s;
}

Stats stats()
{
    portENTER_CRITICAL(&g_mux);
    Stats s = g_stats;
    s.bad_frames = g_errors.frames();
    s.timeouts = g_errors.timeouts();
    portEXIT_CRITICAL(&g_mux);
    return s;
}

const char *result_text(int result)
{
    switch (result) {
    case kTimeout:
        return "The sound module did not answer";
    case kOffline:
        return "The sound module is not connected";
    case kBadReply:
        return "The sound module gave an answer that makes no sense";
    case kMismatch:
        return "The sound module has firmware that does not match this board";
    case qsid::RES_SOUND_OFF:
        return kSoundOffText;
    default:
        return qsid::result_text(static_cast<uint8_t>(result));
    }
}

}  // namespace modlink
