/*
 * fake_port.h
 * Description: a made-up USB port and a made-up piano that receives, holds off, stalls, fails for
 *              good, gets unplugged and comes back, for the real gear.cpp and usb_gear.cpp
 * Status: complete
 * Required: stub/, piano.h. For one file of a test, because all of it is defined in here
 *
 * The port is strict where ESP-IDF is: a transfer that is already on its way, an interface that is
 * released with transfers in flight or a device that is closed too early are findings. So is a port
 * that is switched off after the plug was pulled, where ESP-IDF 5.4 ends in an abort().
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <functional>
#include <set>

#include "gear.cpp"  // whole, to get at how the settings are stored
#include "piano.h"
#include "usb/usb_host.h"

namespace {

int g_failed = 0;
int g_flashes = 0, g_reds = 0;  // of the light
int g_green = 0, g_amber = 0;

void check(bool good, const char *what)
{
    if (good) return;
    g_failed++;
    if (g_failed < 40) printf("FAIL %s (at %.3f s)\n", what, sim::g_now / 1e6);
}

uint32_t g_seed = 1;
uint32_t random(uint32_t below)
{
    g_seed = g_seed * 1664525 + 1013904223;
    return (g_seed >> 8) % below;
}

constexpr int64_t kMs = 1000, kSecond = 1000000;
using Bytes = std::vector<uint8_t>;

}  // namespace

// The device and the port ---------------------------------------------------------------------------

enum class Mood {
    Fine,
    Holds,     // takes nothing and says nothing, as a device with a full buffer does
    Stalls,    // every transfer out fails
    Dead,      // and the control endpoint fails as well
    Mute       // and the control endpoint says nothing at all
};

struct FakeDevice {
    std::vector<Bytes> configurations;
    uint16_t vid = 0x1234, pid = 0x5678;
    std::string maker = "Example", product = "Piano";
    Mood mood = Mood::Fine;
    int stalls = 0;          // so many transfers out fail, and then it is fine again
    bool takes_anyway = false;  // a transfer that fails has arrived all the same
    int64_t takes_us = 100;  // for one transfer
    int wire_room = 0;       // an adapter with so many bytes of room. It holds off when that is full
    bool answers = false;    // who are you
    int64_t gives_back = 0;  // whatever it gets, so long after it. 0 for never
    Piano piano;

    int64_t wire_free = 0;
    int64_t last_note = 0;  // when a note arrived
    usb_device_desc_t device = {};
    usb_str_desc_t texts[2] = {};
    int configuration = 0;
    int alternate = 0;  // the setting it is in
};

struct FakeClient {};

namespace {

struct Flight {
    usb_transfer_t *t;
    int64_t due;  // kNever while the device keeps it waiting
    usb_transfer_status_t status;
};

FakeClient g_fake_client;
usb_host_client_config_t g_client_config;
bool (*g_filter)(const usb_device_desc_t *, uint8_t *);
sim::Task *g_client_task = nullptr;
bool g_unblocked = false;
int g_wakes = 0;  // how often the client task came round
std::multimap<int64_t, std::function<void()>> g_events;
std::vector<Flight> g_flights;

FakeDevice *g_plugged = nullptr;
bool g_powered = true;
FakeDevice *g_there = nullptr;   // enumerated
FakeDevice *g_opened = nullptr;
int g_claimed_interface = -1, g_claimed_alternate = 0;
bool g_told_first = false;
int g_claims_fail = 0, g_switches_fail = 0;  // so many times
int64_t g_pulled_at = sim::kNever;  // the plug, until the device is closed
int64_t g_off_at = 0;               // when the port was switched off
constexpr int64_t kTold = 100;      // so long after it the client is told. Until then it cannot know
std::set<int> g_halted;

void after(int64_t us, std::function<void()> what)
{
    g_events.emplace(sim::g_now + us, what);
    if (g_client_task) g_client_task->wake = std::min(g_client_task->wake, sim::g_now + us);
}

void appear()
{
    if (!g_powered || !g_plugged || g_there) return;
    FakeDevice &d = *g_plugged;
    d.device = {d.vid, d.pid, uint8_t(d.configurations.size())};
    uint8_t wanted = 1;
    g_filter(&d.device, &wanted);
    d.configuration = wanted >= 1 && wanted <= d.configurations.size() ? wanted - 1 : 0;
    const std::string *const texts[] = {&d.maker, &d.product};
    for (int i = 0; i < 2; i++) {
        d.texts[i].bLength = 2 + 2 * texts[i]->size();
        for (size_t n = 0; n < texts[i]->size(); n++) d.texts[i].wData[n] = uint8_t((*texts[i])[n]);
    }
    d.alternate = 0;
    g_there = &d;
    g_pulled_at = sim::kNever;
    usb_host_client_event_msg_t m = {};
    m.event = USB_HOST_CLIENT_EVENT_NEW_DEV;
    m.new_dev.address = 1;
    g_client_config.async.client_event_callback(&m, nullptr);
}

// As ESP-IDF does it: the transfers come back first, and then it says that the device is gone. The
// library does that, so it only happens while the client sleeps. Nobody promises that order, so the
// test can have it the other way round too
void vanish()
{
    if (!g_there) return;
    g_there = nullptr;
    for (Flight &f : g_flights) f = {f.t, sim::g_now + (g_told_first ? 2 * kMs : 0), USB_TRANSFER_STATUS_NO_DEVICE};
    if (!g_opened) return;
    after(kTold, [] {
        usb_host_client_event_msg_t m = {};
        m.event = USB_HOST_CLIENT_EVENT_DEV_GONE;
        m.dev_gone.dev_hdl = g_opened;
        g_client_config.async.client_event_callback(&m, nullptr);
    });
}

void plug(FakeDevice &d)
{
    g_plugged = &d;
    after(100 * kMs, appear);
}

void unplug(int64_t in = 0)
{
    g_plugged = nullptr;
    g_pulled_at = sim::g_now + in;
    after(in, vanish);
}

void receive(FakeDevice &d, const usb_transfer_t &t)
{
    static const int kLength[16] = {0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1};
    static Bytes exclusive;
    for (int i = 0; i + 4 <= t.num_bytes; i += 4) {
        const uint8_t *p = t.data_buffer + i;
        const int code = p[0] & 15, n = kLength[code];
        check(n > 0, "a packet with a reserved code");
        for (int k = n; k < 3; k++) check(!p[1 + k], "a packet with something where 0 belongs");
        if (d.wire_room) d.wire_free = std::max(d.wire_free, sim::g_now) + n * 320;
        if (code == 4 || (code >= 5 && code <= 7)) {
            if (p[1] == 0xf0) exclusive.clear();
            exclusive.insert(exclusive.end(), p + 1, p + 1 + n);
            if (code == 4) continue;
            d.piano.take(exclusive.data(), exclusive.size());
            continue;
        }
        if ((p[1] & 0xf0) == 0x90) d.last_note = d.wire_room ? d.wire_free : sim::g_now;
        d.piano.take(p + 1, n);
    }
}

// The piano plays, or answers. With more it says that so many bytes more came than there is room for
void send(FakeDevice &d, const Bytes &packets, int more = 0)
{
    for (Flight &f : g_flights) {
        if (!(f.t->bEndpointAddress & 0x80) || f.due != sim::kNever) continue;
        check(packets.size() <= size_t(f.t->num_bytes), "the test sends too much at once");
        memcpy(f.t->data_buffer, packets.data(), packets.size());
        f.t->actual_num_bytes = packets.size() + more;
        f.due = sim::g_now;
        f.status = USB_TRANSFER_STATUS_COMPLETED;
        after(0, [] {});
        return;
    }
    check(&d != g_there, "nobody waits for what the piano plays");
}

// As soon as somebody waits for it
void give_back(FakeDevice &d, const Bytes &all)
{
    if (&d != g_there) return;
    for (const Flight &f : g_flights) {
        if ((f.t->bEndpointAddress & 0x80) && f.due == sim::kNever) {
            send(d, all);
            return;
        }
    }
    after(100, [&d, all] { give_back(d, all); });
}

void finish(usb_transfer_t *t, usb_transfer_status_t status)
{
    FakeDevice *d = t->device_handle;
    const bool out = t->bEndpointAddress && !(t->bEndpointAddress & 0x80);
    if (out && status == USB_TRANSFER_STATUS_COMPLETED) {
        t->actual_num_bytes = t->num_bytes;
        const size_t before = d->piano.got.size();
        receive(*d, *t);
        if (d->gives_back) {
            const Bytes all(t->data_buffer, t->data_buffer + t->num_bytes);
            after(d->gives_back, [d, all] { give_back(*d, all); });
        }
        for (size_t i = before; d->answers && i < d->piano.got.size(); i++) {
            if (uint8_t(d->piano.got[i][0]) != 0xf0) continue;
            after(700, [d] {
                send(*d, {0x04, 0xf0, 0x7e, 0x10, 0x04, 6, 2, 0x41, 0x04, 1, 2, 3, 0x04, 4, 5, 6, 0x07, 7, 8, 0xf7});
            });
        }
    } else if (out && d->takes_anyway) {
        receive(*d, *t);
    }
    if (status != USB_TRANSFER_STATUS_COMPLETED && t->bEndpointAddress) g_halted.insert(t->bEndpointAddress);
    t->status = status;
    t->callback(t);
}

}  // namespace

int usb_host_install(const usb_host_config_t *c)
{
    g_filter = c->enum_filter_cb;
    return ESP_OK;
}
int usb_host_lib_handle_events(TickType_t, uint32_t *)
{
    sim::sleep_until(sim::kNever);
    return ESP_OK;
}
int usb_host_lib_set_root_port_power(bool on)
{
    if (on && g_switches_fail) {
        g_switches_fail--;
        return ESP_ERR_INVALID_STATE;
    }
    if (!on) {
        check(g_pulled_at > sim::g_now - kTold, "the port is switched off after the plug was pulled, ESP-IDF aborts");
        g_off_at = sim::g_now;
    }
    g_powered = on;
    after(on ? 200 * kMs : 10 * kMs, on ? appear : vanish);
    return ESP_OK;
}
int usb_host_client_register(const usb_host_client_config_t *c, usb_host_client_handle_t *out)
{
    g_client_config = *c;
    g_client_task = sim::g_me;
    *out = &g_fake_client;
    return ESP_OK;
}
int usb_host_client_unblock(usb_host_client_handle_t)
{
    g_unblocked = true;
    if (sim::g_me != g_client_task) g_client_task->wake = std::min(g_client_task->wake, sim::g_now);
    return ESP_OK;
}
int usb_host_client_handle_events(usb_host_client_handle_t, TickType_t ticks)
{
    const int64_t end = ticks == portMAX_DELAY ? sim::kNever : sim::g_now + ticks * kMs;
    g_wakes++;
    for (;;) {
        bool any = g_unblocked;
        g_unblocked = false;
        while (!g_events.empty() && g_events.begin()->first <= sim::g_now) {
            const auto what = g_events.begin()->second;
            g_events.erase(g_events.begin());
            what();
            any = true;
        }
        for (size_t i = 0; i < g_flights.size(); i++) {
            if (g_flights[i].due > sim::g_now) continue;
            const Flight f = g_flights[i];
            g_flights.erase(g_flights.begin() + i);
            finish(f.t, f.status);
            any = true;
            i = size_t(-1);  // the list is another one now
        }
        if (any || sim::g_now >= end) return ESP_OK;
        int64_t next = end;
        if (!g_events.empty()) next = std::min(next, g_events.begin()->first);
        for (const Flight &f : g_flights) next = std::min(next, f.due);
        sim::sleep_until(next);
    }
}
int usb_host_device_open(usb_host_client_handle_t, uint8_t address, usb_device_handle_t *out)
{
    check(!g_opened, "a second device is opened");
    if (!g_there || address != 1) return ESP_ERR_NOT_FOUND;
    *out = g_opened = g_there;
    return ESP_OK;
}
int usb_host_device_close(usb_host_client_handle_t, usb_device_handle_t d)
{
    check(d == g_opened && g_claimed_interface < 0 && g_flights.empty(), "the device is closed while it is in use");
    g_opened = nullptr;
    g_pulled_at = sim::kNever;
    g_halted.clear();
    return ESP_OK;
}
int usb_host_get_device_descriptor(usb_device_handle_t d, const usb_device_desc_t **out)
{
    *out = &d->device;
    return ESP_OK;
}
int usb_host_get_active_config_descriptor(usb_device_handle_t d, const usb_config_desc_t **out)
{
    *out = reinterpret_cast<const usb_config_desc_t *>(d->configurations[d->configuration].data());
    return ESP_OK;
}
int usb_host_device_info(usb_device_handle_t d, usb_device_info_t *out)
{
    *out = {&d->texts[0], &d->texts[1]};
    return ESP_OK;
}
int usb_host_interface_claim(usb_host_client_handle_t, usb_device_handle_t d, uint8_t number, uint8_t alternate)
{
    check(g_claimed_interface < 0, "an interface is claimed twice");
    if (d != g_there) return ESP_ERR_INVALID_STATE;
    if (g_claims_fail) {
        g_claims_fail--;
        return ESP_ERR_NOT_FOUND;
    }
    g_claimed_interface = number;
    g_claimed_alternate = alternate;
    g_halted.clear();
    return ESP_OK;
}
int usb_host_interface_release(usb_host_client_handle_t, usb_device_handle_t, uint8_t number)
{
    for (const Flight &f : g_flights) check(!f.t->bEndpointAddress, "the interface is released with a transfer on its way");
    check(g_claimed_interface == number, "an interface is released that is not claimed");
    g_claimed_interface = -1;
    return ESP_OK;
}
int usb_host_endpoint_halt(usb_device_handle_t, uint8_t endpoint)
{
    g_halted.insert(endpoint);
    return ESP_OK;
}
int usb_host_endpoint_flush(usb_device_handle_t, uint8_t endpoint)
{
    if (!g_halted.count(endpoint)) return ESP_ERR_INVALID_STATE;
    for (Flight &f : g_flights) {
        if (f.t->bEndpointAddress == endpoint) f = {f.t, sim::g_now, USB_TRANSFER_STATUS_CANCELED};
    }
    return ESP_OK;
}
int usb_host_transfer_alloc(size_t size, int, usb_transfer_t **out)
{
    *out = new usb_transfer_t{};
    constexpr int kBehind = 64;  // what lies behind it looks like notes
    (*out)->data_buffer = new uint8_t[size + kBehind];
    for (size_t i = 0; i < size + kBehind; i++) (*out)->data_buffer[i] = "\x09\x90\x01\x01"[i % 4];
    (*out)->data_buffer_size = size;
    return ESP_OK;
}
int usb_host_transfer_free(usb_transfer_t *t)
{
    for (const Flight &f : g_flights) check(f.t != t, "a transfer is freed while it is on its way");
    delete[] t->data_buffer;
    delete t;
    return ESP_OK;
}
int usb_host_transfer_submit(usb_transfer_t *t)
{
    FakeDevice *d = t->device_handle;
    for (const Flight &f : g_flights) check(f.t != t, "a transfer is sent while it is still on its way");
    check(d == g_opened && g_claimed_interface >= 0, "a transfer without an interface");
    if (d != g_there || g_halted.count(t->bEndpointAddress)) return ESP_ERR_INVALID_STATE;
    check(d->alternate == g_claimed_alternate, "a transfer in a setting the device is not in");
    if (t->bEndpointAddress & 0x80) {
        g_flights.push_back({t, sim::kNever, USB_TRANSFER_STATUS_COMPLETED});
        return ESP_OK;
    }
    check(t->num_bytes > 0 && t->num_bytes % 4 == 0 && size_t(t->num_bytes) <= t->data_buffer_size,
          "a transfer out that is not made of whole packets");
    Flight f = {t, sim::g_now + d->takes_us, USB_TRANSFER_STATUS_COMPLETED};
    if (d->wire_room) {  // it takes it when all of it fits
        const int64_t room_at = d->wire_free - (d->wire_room - t->num_bytes / 4 * 3) * 320;
        f.due = std::max(f.due, room_at);
    }
    if (d->mood == Mood::Holds) f.due = sim::kNever;
    if (d->mood == Mood::Stalls || d->mood == Mood::Dead || d->mood == Mood::Mute || d->stalls) f.status = USB_TRANSFER_STATUS_STALL;
    if (d->stalls) d->stalls--;
    g_flights.push_back(f);
    return ESP_OK;
}
int usb_host_transfer_submit_control(usb_host_client_handle_t, usb_transfer_t *t)
{
    FakeDevice *d = t->device_handle;
    if (d != g_there) return ESP_ERR_INVALID_STATE;
    const bool good = d->mood != Mood::Dead;
    if (good && t->data_buffer[1] == USB_B_REQUEST_SET_INTERFACE) d->alternate = t->data_buffer[2];
    g_flights.push_back({t, d->mood == Mood::Mute ? sim::kNever : sim::g_now + kMs,
                         good ? USB_TRANSFER_STATUS_COMPLETED : USB_TRANSFER_STATUS_STALL});
    return ESP_OK;
}

void status_light::levels(uint8_t green, uint8_t, uint8_t amber)
{
    g_green = std::max<int>(g_green, green);
    g_amber = std::max<int>(g_amber, amber);
}
void status_light::note() { g_flashes++; }
void status_light::error(uint32_t) { g_reds++; }

namespace {

Bytes configuration(std::initializer_list<Bytes> parts)
{
    Bytes all = {9, 2, 0, 0, 2, 1, 0, 0x80, 50};
    for (const auto &p : parts) all.insert(all.end(), p.begin(), p.end());
    all[2] = all.size();
    return all;
}
const Bytes kMidi = {9, 4, 1, 0, 2, 1, 3, 0, 0, 7, 0x24, 1, 0, 1, 65, 0};
const Bytes kOwn = {9, 4, 0, 0, 2, 0xff, 3, 0, 0};
const Bytes kOut = {9, 5, 0x02, 2, 64, 0, 0, 0, 0, 5, 0x25, 1, 1, 1};
const Bytes kOutTwo = {9, 5, 0x02, 2, 64, 0, 0, 0, 0, 6, 0x25, 1, 2, 1, 2};
const Bytes kIn = {9, 5, 0x81, 2, 64, 0, 0, 0, 0, 5, 0x25, 1, 1, 3};

}  // namespace
