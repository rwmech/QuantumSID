/*
 * usb_midi.cpp
 * Description: USB host for a class compliant MIDI keyboard on GPIO19/20
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4 (usb), CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK
 *
 * Two tasks on core 1. One runs the USB host library, the other owns the keyboard and
 * calls midi::input() from the transfer callback, so nothing but the two USB tasks
 * sits between the keyboard and the UART.
 *
 * The order of the calls follows the ESP-IDF usb_host_lib example and the MIT
 * licensed esp32-usb-host-demos by touchgadget. No code was copied.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "usb_midi.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <atomic>

#include "app.h"
#include "board.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "midi.h"
#include "nvs.h"
#ifndef QSID_MAIN_BOARD
#include "sid_unit.h"
#endif
#include "usb/usb_host.h"
#include "util.h"

namespace usb_midi {
namespace {

const char *TAG = "usb";
constexpr int kTransfers = 2;         // one is always waiting while the other is handled
constexpr int kMaxFails = 6;          // failures in a row before the port is restarted
constexpr int kMaxRestarts = 3;       // port restarts in a row before giving up
constexpr int kControlTimeoutMs = 500;
constexpr int kLookMs = 10;           // before the port is switched off

struct Target {
    uint8_t interface;
    uint8_t alternate;
    uint8_t endpoint;
    uint16_t packet;
};

enum class Phase : uint8_t {
    Idle,       // no device
    Other,      // device without MIDI, kept open so its removal is reported
    Streaming,
    Draining,   // failed, waiting for the last transfer to come back
    Waiting,    // failed, short pause before the next try
    PortOff     // port switched off to force a fresh start
};

usb_host_client_handle_t g_client = nullptr;
std::atomic<usb_host_client_handle_t> g_woken{nullptr};  // g_client, for other tasks once it is there
usb_device_handle_t g_dev = nullptr;
usb_transfer_t *g_in[kTransfers] = {};
usb_transfer_t *g_control = nullptr;
Target g_target = {};
Phase g_phase = Phase::Idle;
bool g_claimed = false;
bool g_gone = false;
uint8_t g_new_address = 0;
int g_in_flight = 0;
int g_fails = 0;
int g_restarts = 0;
int64_t g_until = 0;
volatile bool g_control_busy = false;
usb_transfer_status_t g_control_status;

// Configuration to ask for when a device comes back after a port restart:
// vid << 24 | pid << 8 | configuration.
std::atomic<uint64_t> g_want_config{0};

Lock g_info_lock;
Info g_info = {};
std::atomic<bool> g_save_seen{false};

int64_t now_ms() { return esp_timer_get_time() / 1000; }

void set_state(State s)
{
    {
        Guard g(g_info_lock);
        g_info.state = s;
    }
    app::changed();
}

// Looks for a MIDI streaming interface with an IN endpoint anywhere in the
// configuration. Every length comes from the device, so every step is checked.
bool find_midi(const usb_config_desc_t *cfg, Target &t)
{
    const uint8_t *p = reinterpret_cast<const uint8_t *>(cfg);
    const size_t total = cfg->wTotalLength;
    bool midi = false;
    size_t at = 0;
    while (at + 2 <= total) {
        const uint8_t len = p[at];
        const uint8_t type = p[at + 1];
        if (len < 2 || at + len > total) {
            return false;
        }
        const uint8_t *d = p + at;
        if (type == USB_B_DESCRIPTOR_TYPE_INTERFACE && len >= 9) {
            midi = d[5] == USB_CLASS_AUDIO && d[6] == 3;  // subclass 3 is MIDI streaming
            t.interface = d[2];
            t.alternate = d[3];
        } else if (midi && type == 0x24 && len >= 5 && d[2] == 1) {
            // Class header. Version 2 is the MIDI 2.0 packet format, and such a device
            // also offers version 1 in another alternate setting.
            midi = (d[3] | d[4] << 8) < 0x0200;
        } else if (midi && type == USB_B_DESCRIPTOR_TYPE_ENDPOINT && len >= 7) {
            const uint8_t kind = d[3] & USB_BM_ATTRIBUTES_XFERTYPE_MASK;
            const uint16_t packet = (d[4] | d[5] << 8) & 0x7ff;
            if ((d[2] & 0x80) && (d[2] & 0x0f) && packet >= 4 && packet <= 64 &&
                (kind == USB_BM_ATTRIBUTES_XFER_BULK || kind == USB_BM_ATTRIBUTES_XFER_INT)) {
                t.endpoint = d[2];
                t.packet = packet;
                return true;
            }
        }
        at += len;
    }
    return false;
}

void append_usb_string(std::string &out, const usb_str_desc_t *s)
{
    if (!s || s->bLength < 2) {
        return;
    }
    if (!out.empty()) {
        out += ' ';
    }
    const int n = (s->bLength - 2) / 2;
    for (int i = 0; i < n; i++) {
        const uint16_t c = s->wData[i];
        if (c == 0) {
            break;
        } else if (c < 0x80) {
            out += static_cast<char>(c);
        } else if (c < 0x800) {
            out += static_cast<char>(0xc0 | c >> 6);
            out += static_cast<char>(0x80 | (c & 0x3f));
        } else if (c < 0xd800 || c > 0xdfff) {
            out += static_cast<char>(0xe0 | c >> 12);
            out += static_cast<char>(0x80 | (c >> 6 & 0x3f));
            out += static_cast<char>(0x80 | (c & 0x3f));
        }
    }
}

void parse_packets(const uint8_t *p, int len, int64_t t0)
{
    // Bytes per MIDI message for each USB code index, 0 for what is not used here
    // (system exclusive and reserved codes).
    static const uint8_t kLen[16] = {0, 0, 2, 3, 0, 0, 0, 0, 3, 3, 3, 3, 2, 2, 3, 1};
    for (int i = 0; i + 4 <= len; i += 4) {
        const uint8_t n = kLen[p[i] & 0x0f];
        if (n && (p[i + 1] & 0x80)) {
#ifdef QSID_MAIN_BOARD
            midi::input(midi::kKeyboard, p + i + 1, n, t0);
#else
            if (sid_unit::from_port(p + i + 1, n, t0)) {  // the main board may want it elsewhere
                midi::input(midi::kKeyboard, p + i + 1, n, t0);
            }
#endif
        }
    }
}

void on_transfer(usb_transfer_t *t)
{
    const int64_t t0 = esp_timer_get_time();
    g_in_flight--;
    if (t->status == USB_TRANSFER_STATUS_COMPLETED) {
        parse_packets(t->data_buffer, std::min(t->actual_num_bytes, t->num_bytes), t0);
        g_fails = 0;
        g_restarts = 0;
        if (g_phase == Phase::Streaming && !g_gone) {
            if (usb_host_transfer_submit(t) == ESP_OK) {
                g_in_flight++;
            } else {
                g_phase = Phase::Draining;
            }
        }
        return;
    }
    if (t->status == USB_TRANSFER_STATUS_NO_DEVICE || t->status == USB_TRANSFER_STATUS_CANCELED) {
        return;
    }
    // Error, stall, overflow or timeout: the endpoint has halted
    ESP_LOGW(TAG, "transfer failed, status %d", int(t->status));
    {
        Guard g(g_info_lock);
        g_info.errors++;
    }
    if (g_phase == Phase::Streaming) {
        g_phase = Phase::Draining;
    }
}

void on_control(usb_transfer_t *t)
{
    g_control_status = t->status;
    g_control_busy = false;
}

// Runs from the client task, never from a callback.
bool control(uint8_t recipient, uint8_t request, uint16_t value, uint16_t index)
{
    if (g_control_busy || g_gone) {
        return false;
    }
    usb_setup_packet_t *s = reinterpret_cast<usb_setup_packet_t *>(g_control->data_buffer);
    s->bmRequestType = USB_BM_REQUEST_TYPE_DIR_OUT | USB_BM_REQUEST_TYPE_TYPE_STANDARD | recipient;
    s->bRequest = request;
    s->wValue = value;
    s->wIndex = index;
    s->wLength = 0;
    g_control->device_handle = g_dev;
    g_control->bEndpointAddress = 0;
    g_control->callback = on_control;
    g_control->num_bytes = sizeof(usb_setup_packet_t);
    g_control_busy = true;
    if (usb_host_transfer_submit_control(g_client, g_control) != ESP_OK) {
        g_control_busy = false;
        return false;
    }
    const int64_t end = now_ms() + kControlTimeoutMs;
    while (g_control_busy && now_ms() < end) {
        usb_host_client_handle_events(g_client, pdMS_TO_TICKS(10));
    }
    return !g_control_busy && g_control_status == USB_TRANSFER_STATUS_COMPLETED;
}

bool begin_stream()
{
    if (usb_host_interface_claim(g_client, g_dev, g_target.interface, g_target.alternate) != ESP_OK) {
        return false;
    }
    g_claimed = true;
    if (g_target.alternate != 0 &&
        !control(USB_BM_REQUEST_TYPE_RECIP_INTERFACE, USB_B_REQUEST_SET_INTERFACE,
                 g_target.alternate, g_target.interface)) {
        return false;
    }
    g_phase = Phase::Streaming;
    for (usb_transfer_t *&t : g_in) {
        if (!t && usb_host_transfer_alloc(g_target.packet, 0, &t) != ESP_OK) {
            return false;
        }
        t->device_handle = g_dev;
        t->bEndpointAddress = g_target.endpoint;
        t->callback = on_transfer;
        t->num_bytes = g_target.packet;
        if (usb_host_transfer_submit(t) != ESP_OK) {
            return false;
        }
        g_in_flight++;
    }
    return true;
}

void end_stream()
{
    if (g_claimed) {
        if (usb_host_interface_release(g_client, g_dev, g_target.interface) != ESP_OK) {
            ESP_LOGW(TAG, "interface did not release");
        }
        g_claimed = false;
    }
}

// Switching off a port whose plug was just pulled ends in an abort() inside ESP-IDF 5.4 (hub.c,
// root_port_recycle). The library cannot see the plug while this task runs, which has the higher
// priority. So let it work first, and look. Nothing that takes time may come between the look and
// the switch, not even a line in the log.
void restart_port()
{
    midi::release(midi::kKeyboard);
    const int64_t end = now_ms() + kLookMs;
    while (!g_gone && now_ms() < end) {
        usb_host_client_handle_events(g_client, pdMS_TO_TICKS(kLookMs / 2));
    }
    if (g_gone) {
        return;  // client_task() closes it
    }
    usb_host_lib_set_root_port_power(false);
    g_phase = Phase::PortOff;
    g_until = now_ms() + 300;
    ESP_LOGW(TAG, "restarting the USB port");
}

void give_up_or_restart()
{
    if (++g_restarts <= kMaxRestarts) {
        restart_port();
        return;
    }
    midi::release(midi::kKeyboard);
    ESP_LOGE(TAG, "the device keeps failing, waiting for it to be unplugged");
    end_stream();
    g_phase = Phase::Other;
    set_state(State::Stuck);
}

// The transfers stopped. Halt and flush so that all of them come back, then rebuild.
void fail_stream()
{
    midi::stalled();  // close_device() follows if it was pulled out
#ifndef QSID_MAIN_BOARD
    sid_unit::port_lost();  // and at the main board
#endif
    if (g_claimed) {
        usb_host_endpoint_halt(g_dev, g_target.endpoint);
        usb_host_endpoint_flush(g_dev, g_target.endpoint);
    }
    set_state(State::Retrying);
}

void rebuild()
{
    g_fails++;
    {
        Guard g(g_info_lock);
        g_info.recoveries++;
    }
    if (g_fails > kMaxFails) {
        give_up_or_restart();
        return;
    }
    // Clearing the halt resets the keyboard's data toggle. The host side only starts
    // from zero again with a new pipe, so the interface is released and claimed too.
    // Without that the first packet after a stall can be dropped as a repeat.
    const bool cleared = control(USB_BM_REQUEST_TYPE_RECIP_ENDPOINT, USB_B_REQUEST_CLEAR_FEATURE, 0,
                                 g_target.endpoint);
    end_stream();
    if (g_control_busy) {
        give_up_or_restart();  // not even the control endpoint answers
        return;
    }
    if (cleared && begin_stream()) {
        set_state(State::Ready);
        return;
    }
    if (g_phase == Phase::Streaming) {
        g_phase = Phase::Draining;
        return;
    }
    end_stream();
    g_phase = Phase::Waiting;
    g_until = now_ms() + (10 << g_fails);
}

void open_device()
{
    const uint8_t address = g_new_address;
    g_new_address = 0;
    g_gone = false;
    g_fails = 0;
    esp_err_t err = usb_host_device_open(g_client, address, &g_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "open: %s", esp_err_to_name(err));
        g_dev = nullptr;
        return;
    }
    const usb_device_desc_t *desc = nullptr;
    const usb_config_desc_t *cfg = nullptr;
    usb_device_info_t di = {};
    usb_host_get_device_descriptor(g_dev, &desc);
    usb_host_get_active_config_descriptor(g_dev, &cfg);
    usb_host_device_info(g_dev, &di);

    std::string name;
    append_usb_string(name, di.str_desc_manufacturer);
    append_usb_string(name, di.str_desc_product);
    name = clean_utf8(name.c_str(), sizeof(g_info.name) - 1);
    const uint16_t vid = desc ? desc->idVendor : 0;
    const uint16_t pid = desc ? desc->idProduct : 0;
    if (name.empty()) {
        char buf[32];
        snprintf(buf, sizeof buf, "USB device %04x:%04x", vid, pid);
        name = buf;
    }
    {
        Guard g(g_info_lock);
        strlcpy(g_info.name, name.c_str(), sizeof g_info.name);
        g_info.vid = vid;
        g_info.pid = pid;
        if (!g_info.ever) {
            g_info.ever = true;
            g_save_seen = true;
        }
    }

    if (cfg && find_midi(cfg, g_target)) {
        ESP_LOGI(TAG, "%s: MIDI on interface %d alternate %d endpoint 0x%02x", name.c_str(),
                 g_target.interface, g_target.alternate, g_target.endpoint);
        if (begin_stream()) {
            set_state(State::Ready);
        } else {
            g_phase = Phase::Draining;
            fail_stream();
        }
        return;
    }

    // Try the other configurations, one port restart each
    const uint8_t count = desc ? desc->bNumConfigurations : 1;
    const uint64_t id = uint64_t(vid) << 24 | uint64_t(pid) << 8;
    const uint64_t want = g_want_config;
    const uint8_t last = (want & ~uint64_t(0xff)) == id ? want & 0xff : 1;
    if (last < count && last < 8) {
        g_want_config = id | uint8_t(last + 1);
        restart_port();
        return;
    }
    ESP_LOGW(TAG, "%s has no standard MIDI input", name.c_str());
    g_phase = Phase::Other;
    set_state(State::NotMidi);
}

void close_device()
{
    end_stream();
    for (usb_transfer_t *&t : g_in) {
        if (t) {
            usb_host_transfer_free(t);
            t = nullptr;
        }
    }
    usb_host_device_close(g_client, g_dev);
    g_dev = nullptr;
    g_gone = false;
    midi::release(midi::kKeyboard);
#ifndef QSID_MAIN_BOARD
    sid_unit::port_lost();  // a keyboard plugged in again at once looks the same to the main board
#endif
    if (g_phase != Phase::PortOff) {
        g_phase = Phase::Idle;
        g_restarts = 0;
        ESP_LOGI(TAG, "USB device removed");
    }
    set_state(State::Empty);
}

void on_client_event(const usb_host_client_event_msg_t *msg, void *)
{
    if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
        g_new_address = msg->new_dev.address;
    } else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE && msg->dev_gone.dev_hdl == g_dev) {
        g_gone = true;
    }
}

bool choose_config(const usb_device_desc_t *d, uint8_t *config)
{
    const uint64_t want = g_want_config;
    if (want >> 8 == (uint64_t(d->idVendor) << 16 | d->idProduct)) {
        *config = want & 0xff;
    }
    return true;
}

void client_task(void *)
{
    const usb_host_client_config_t conf = {
        .is_synchronous = false,
        .max_num_event_msg = 8,
        .async = {.client_event_callback = on_client_event, .callback_arg = nullptr},
    };
    if (usb_host_client_register(&conf, &g_client) != ESP_OK ||
        usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + 8, 0, &g_control) != ESP_OK) {
        ESP_LOGE(TAG, "USB host client did not start");
        set_state(State::Failed);
        vTaskDelete(nullptr);
        return;
    }
    g_woken = g_client;
    bool failing = false;
    for (;;) {
        const bool busy = g_phase == Phase::Draining || g_phase == Phase::Waiting ||
                          g_phase == Phase::PortOff || g_gone;
        usb_host_client_handle_events(g_client, busy ? pdMS_TO_TICKS(5) : portMAX_DELAY);
#ifndef QSID_MAIN_BOARD
        sid_unit::port_round();
#endif

        if (g_gone && g_dev) {
            // The library returns every transfer of a removed device
            if (g_in_flight == 0 && !g_control_busy) {
                close_device();
                failing = false;
            }
            continue;
        }
        if (g_phase == Phase::PortOff) {
            if (!g_dev && now_ms() >= g_until &&
                usb_host_lib_set_root_port_power(true) == ESP_OK) {
                g_phase = Phase::Idle;
            }
            continue;
        }
        if (g_phase == Phase::Draining) {
            if (!failing) {
                fail_stream();
                failing = true;
            }
            if (g_in_flight == 0) {
                failing = false;
                rebuild();
            }
            continue;
        }
        if (g_phase == Phase::Waiting && now_ms() >= g_until) {
            rebuild();
            continue;
        }
        if (g_new_address && !g_dev) {
            open_device();
        }
    }
}

void library_task(void *parent)
{
    const usb_host_config_t conf = {
        .skip_phy_setup = false,
        .root_port_unpowered = false,
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
        .enum_filter_cb = choose_config,
    };
    const esp_err_t err = usb_host_install(&conf);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "USB host did not start: %s", esp_err_to_name(err));
        set_state(State::Failed);
        vTaskDelete(nullptr);
        return;
    }
    xTaskCreatePinnedToCore(client_task, "usb_midi", 6144, nullptr, kPrioUsbClient, nullptr, kCoreMidi);
    for (;;) {
        uint32_t flags;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
    }
}

}  // namespace

void wake()
{
    if (usb_host_client_handle_t client = g_woken) {
        usb_host_client_unblock(client);
    }
}

void start()
{
    nvs_handle_t h;
    uint8_t seen = 0;
    if (nvs_open("usb", NVS_READONLY, &h) == ESP_OK) {
        nvs_get_u8(h, "seen", &seen);
        nvs_close(h);
    }
    g_info.ever = seen != 0;
    xTaskCreatePinnedToCore(library_task, "usb_lib", 4096, nullptr, kPrioUsbLib, nullptr, kCoreMidi);
}

Info info()
{
    Guard g(g_info_lock);
    return g_info;
}

void save_if_needed()
{
    nvs_handle_t h;
    if (g_save_seen.exchange(false) && nvs_open("usb", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "seen", 1);
        nvs_commit(h);
        nvs_close(h);
    }
}

}  // namespace usb_midi
