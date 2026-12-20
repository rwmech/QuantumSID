/*
 * usb_gear.cpp
 * Description: USB host for one class compliant MIDI device on GPIO19/20, both ways
 * Status: complete, tested on a PC against a made-up device, not yet run on hardware
 * Required: ESP-IDF 5.4 (usb), CONFIG_USB_HOST_ENABLE_ENUM_FILTER_CALLBACK, descriptors.h,
 *           util.h and text.h of host/esp32-web
 *
 * Made from host/esp32-web/main/usb_midi.cpp, which only receives. New in here: the way out, a
 * limit on how long a transfer may take, and that it never gives up for good. Two tasks on core 1.
 * One runs the USB host library, the other owns the device.
 *
 * One transfer at a time goes out, with as much as waits and fits into one packet. So nothing
 * queues up in the driver, where it could not be thinned out or taken back any more.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "usb_gear.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <atomic>

#include "board.h"
#include "descriptors.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "usb/usb_host.h"
#include "util.h"

namespace usb_gear {
namespace {

const char *TAG = "usb";
constexpr int kTransfers = 2;    // in: one is always waiting while the other is handled
constexpr int kMaxFails = 6;     // failures in a row before the port is restarted
constexpr int kMaxRestarts = 3;  // port restarts in a row before a longer rest
constexpr int kControlTimeoutMs = 500;
constexpr int kOutTimeoutMs = 500;  // ESP-IDF has no timeout of its own for a transfer
constexpr int kRestMs = 30000;
constexpr int kLookMs = 10;  // before the port is switched off: has the plug been pulled?

enum class Phase : uint8_t {
    Idle,       // no device
    Other,      // device without MIDI, kept open so its removal is reported
    Streaming,
    Draining,   // failed, waiting for the last transfer to come back
    Waiting,    // failed, short pause before the next try
    Resting,    // failed too often, long pause
    PortOff     // port switched off to force a fresh start
};

std::atomic<usb_host_client_handle_t> g_client{nullptr};
usb_device_handle_t g_dev = nullptr;
usb_transfer_t *g_in[kTransfers] = {};
usb_transfer_t *g_out = nullptr;
usb_transfer_t *g_control = nullptr;
descriptors::Target g_target = {};
Phase g_phase = Phase::Idle;
bool g_claimed = false;
bool g_open = false;  // on_open() was called, and on_close() not yet
bool g_gone = false;
bool g_lost = false;  // a transfer said so already, the message comes a moment later
uint8_t g_new_address = 0;
int g_in_flight = 0;
bool g_out_busy = false;
bool g_out_fails = false;  // the last one out failed. What comes in does not make up for that
int64_t g_out_since = 0;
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

int64_t now_ms() { return esp_timer_get_time() / 1000; }

void set_state(State s)
{
    Guard g(g_info_lock);
    g_info.state = s;
}

void close_way()
{
    if (g_open) {
        g_open = false;
        on_close();
    }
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

// A transfer failed or never came back
void count_error(const char *way, int status)
{
    ESP_LOGW(TAG, "transfer %s failed, status %d", way, status);
    Guard g(g_info_lock);
    g_info.errors++;
}

bool came_to_an_end(const usb_transfer_t *t)
{
    g_lost = g_lost || t->status == USB_TRANSFER_STATUS_NO_DEVICE;
    return t->status == USB_TRANSFER_STATUS_NO_DEVICE || t->status == USB_TRANSFER_STATUS_CANCELED;
}

void on_in(usb_transfer_t *t)
{
    const int64_t at = esp_timer_get_time();
    g_in_flight--;
    if (t->status == USB_TRANSFER_STATUS_COMPLETED) {
        on_packets(t->data_buffer, std::min(t->actual_num_bytes, t->num_bytes), at);
        if (!g_out_fails) {
            g_fails = 0;
            g_restarts = 0;
        }
        if (g_phase == Phase::Streaming && !g_gone) {
            if (usb_host_transfer_submit(t) == ESP_OK) {
                g_in_flight++;
            } else {
                g_phase = Phase::Draining;
            }
        }
        return;
    }
    if (came_to_an_end(t)) {
        return;
    }
    count_error("in", t->status);  // error, stall or overflow: the endpoint has halted
    if (g_phase == Phase::Streaming) {
        g_phase = Phase::Draining;
    }
}

// Sends what waits, if nothing is on its way
void pump()
{
    if (g_phase != Phase::Streaming || g_gone || g_lost || !g_open || !g_target.out || g_out_busy) {
        return;
    }
    const int n = on_room(g_out->data_buffer, g_target.out_packet & ~3);
    if (!n) {
        return;
    }
    g_out->num_bytes = n;
    g_out_since = esp_timer_get_time();
    if (usb_host_transfer_submit(g_out) != ESP_OK) {
        g_out_fails = true;
        count_error("out", -1);
        g_phase = Phase::Draining;
        return;
    }
    g_out_busy = true;
    g_in_flight++;
}

void on_out(usb_transfer_t *t)
{
    const uint32_t took = static_cast<uint32_t>(esp_timer_get_time() - g_out_since);
    g_in_flight--;
    g_out_busy = false;
    if (t->status == USB_TRANSFER_STATUS_COMPLETED && t->actual_num_bytes == t->num_bytes) {
        g_out_fails = false;
        g_fails = 0;
        g_restarts = 0;
        {
            Guard g(g_info_lock);
            if (took > g_info.slowest_us) {
                g_info.slowest_us = took;
            }
        }
        pump();
        return;
    }
    if (came_to_an_end(t)) {
        return;
    }
    g_out_fails = true;
    count_error("out", t->status);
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
        if (!g_target.in) {
            break;
        }
        if (!t && usb_host_transfer_alloc(g_target.in_packet, 0, &t) != ESP_OK) {
            return false;
        }
        t->device_handle = g_dev;
        t->bEndpointAddress = g_target.in;
        t->callback = on_in;
        t->num_bytes = g_target.in_packet;
        if (usb_host_transfer_submit(t) != ESP_OK) {
            return false;
        }
        g_in_flight++;
    }
    if (g_target.out) {
        if (!g_out && usb_host_transfer_alloc(g_target.out_packet, 0, &g_out) != ESP_OK) {
            return false;
        }
        g_out->device_handle = g_dev;
        g_out->bEndpointAddress = g_target.out;
        g_out->callback = on_out;
    }
    g_open = true;
    on_open(g_target.out ? g_target.cables : 0);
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
// root_port_recycle), or in its assert() if the library has not seen it yet. It cannot see it while
// this task runs, which has the higher priority and may have written to the log for milliseconds.
// So first let it work, and look. Nothing that takes time may come between the look and the switch.
void restart_port()
{
    close_way();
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

void rest_or_restart()
{
    if (++g_restarts <= kMaxRestarts) {
        restart_port();
        return;
    }
    ESP_LOGE(TAG, "the device keeps failing, next try in %d s", kRestMs / 1000);
    close_way();
    end_stream();
    g_phase = Phase::Resting;
    g_until = now_ms() + kRestMs;
    set_state(State::Resting);
}

// The transfers stopped. Halt and flush so that all of them come back, then rebuild.
void fail_stream()
{
    close_way();
    if (g_claimed) {
        for (const uint8_t endpoint : {g_target.in, g_target.out}) {
            if (endpoint) {
                usb_host_endpoint_halt(g_dev, endpoint);
                usb_host_endpoint_flush(g_dev, endpoint);
            }
        }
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
        rest_or_restart();
        return;
    }
    // Clearing the halt resets the data toggle of the device. The host side only starts from zero
    // again with a new pipe, so the interface is released and claimed too. Without that the first
    // packet after a stall can be dropped as a repeat, and that could be the end of a note.
    bool cleared = true;
    for (const uint8_t endpoint : {g_target.in, g_target.out}) {
        if (endpoint && !control(USB_BM_REQUEST_TYPE_RECIP_ENDPOINT, USB_B_REQUEST_CLEAR_FEATURE, 0, endpoint)) {
            cleared = false;
        }
    }
    end_stream();
    if (g_control_busy) {
        rest_or_restart();  // not even the control endpoint answers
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
    g_gone = g_lost = false;
    g_fails = 0;
    g_out_fails = false;
    const esp_err_t err = usb_host_device_open(g_client, address, &g_dev);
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
    const uint8_t *bytes = reinterpret_cast<const uint8_t *>(cfg);
    g_target = {};
    const bool midi = cfg && descriptors::find(bytes, cfg->wTotalLength, g_target);
    const bool own_kind = cfg && descriptors::has_own_kind(bytes, cfg->wTotalLength);
    {
        Guard g(g_info_lock);
        strlcpy(g_info.name, name.c_str(), sizeof g_info.name);
        g_info.vid = vid;
        g_info.pid = pid;
        g_info.takes = g_target.out != 0;
        g_info.gives = g_target.in != 0;
        g_info.own_kind = own_kind;
        g_info.cables = g_target.cables;
    }

    if (midi) {
        ESP_LOGI(TAG, "%s: MIDI on interface %d alternate %d, in 0x%02x, out 0x%02x, %d cables", name.c_str(),
                 g_target.interface, g_target.alternate, g_target.in, g_target.out, g_target.cables);
        if (begin_stream()) {
            set_state(State::Ready);
        } else {
            g_phase = Phase::Draining;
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
    ESP_LOGW(TAG, "%s has no standard MIDI", name.c_str());
    g_phase = Phase::Other;
    set_state(State::NotMidi);
}

void close_device()
{
    close_way();
    end_stream();
    for (usb_transfer_t *&t : g_in) {
        if (t) {
            usb_host_transfer_free(t);
            t = nullptr;
        }
    }
    if (g_out) {
        usb_host_transfer_free(g_out);
        g_out = nullptr;
    }
    usb_host_device_close(g_client, g_dev);
    g_dev = nullptr;
    g_gone = false;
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

TickType_t patience()
{
    if (g_phase == Phase::Draining || g_phase == Phase::Waiting || g_phase == Phase::PortOff || g_gone) {
        return pdMS_TO_TICKS(5);
    }
    if (g_phase == Phase::Resting) {
        return pdMS_TO_TICKS(500);
    }
    if (g_out_busy) {
        return pdMS_TO_TICKS(20);
    }
    const uint32_t us = g_open ? on_pause() : UINT32_MAX;
    return us == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(us / 1000 + 1);  // wake() ends either
}

void client_task(void *)
{
    const usb_host_client_config_t conf = {
        .is_synchronous = false,
        .max_num_event_msg = 8,
        .async = {.client_event_callback = on_client_event, .callback_arg = nullptr},
    };
    usb_host_client_handle_t client = nullptr;
    if (usb_host_client_register(&conf, &client) != ESP_OK ||
        usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + 8, 0, &g_control) != ESP_OK) {
        ESP_LOGE(TAG, "USB host client did not start");
        set_state(State::Failed);
        vTaskDelete(nullptr);
        return;
    }
    g_client = client;
    bool failing = false;
    for (;;) {
        usb_host_client_handle_events(client, patience());

        if (g_gone && g_dev) {
            close_way();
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
        if (g_phase == Phase::Streaming && g_out_busy &&
            esp_timer_get_time() - g_out_since > kOutTimeoutMs * 1000LL) {
            g_out_fails = true;
            count_error("out", USB_TRANSFER_STATUS_TIMED_OUT);
            {
                Guard g(g_info_lock);
                g_info.timeouts++;
            }
            g_phase = Phase::Draining;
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
        if (g_phase == Phase::Resting && now_ms() >= g_until) {
            restart_port();
            continue;
        }
        if (g_new_address && !g_dev) {
            open_device();
        }
        pump();
    }
}

void library_task(void *)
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
    xTaskCreatePinnedToCore(client_task, "usb_gear", 6144, nullptr, kPrioUsbClient, nullptr, kCoreOut);
    for (;;) {
        uint32_t flags;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
    }
}

}  // namespace

void start() { xTaskCreatePinnedToCore(library_task, "usb_lib", 4096, nullptr, kPrioUsbLib, nullptr, kCoreOut); }

Info info()
{
    Guard g(g_info_lock);
    return g_info;
}

void take_slowest()
{
    Guard g(g_info_lock);
    g_info.slowest_us = 0;
}

void wake()
{
    const usb_host_client_handle_t client = g_client;
    if (client) {
        usb_host_client_unblock(client);
    }
}

}  // namespace usb_gear
