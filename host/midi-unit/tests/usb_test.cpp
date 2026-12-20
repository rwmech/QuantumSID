/*
 * usb_test.cpp
 * Description: the real gear.cpp and usb_gear.cpp against a made-up USB port and a made-up piano that
 *              receives, holds off, stalls, fails for good, gets unplugged and comes back
 * Status: complete
 * Required: built and started by run.py, stub/, piano.h
 *
 * The port is strict where ESP-IDF is: a transfer that is already on its way, an interface that is
 * released with transfers in flight or a device that is closed too early are findings. So is a port
 * that is switched off after the plug was pulled, where ESP-IDF 5.4 ends in an abort().
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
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
    if (g_failed < 40) printf("FAIL usb: %s (at %.3f s)\n", what, sim::g_now / 1e6);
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

bool listens()
{
    for (const Flight &f : g_flights) {
        if ((f.t->bEndpointAddress & 0x80) && f.due == sim::kNever) return true;
    }
    return false;
}

// A transfer in fails. The other one is flushed with it
void fail_in()
{
    usb_transfer_status_t status = USB_TRANSFER_STATUS_ERROR;
    g_halted.insert(0x81);
    for (Flight &f : g_flights) {
        if (!(f.t->bEndpointAddress & 0x80)) continue;
        f.due = sim::g_now;
        f.status = status;
        status = USB_TRANSFER_STATUS_CANCELED;
    }
    after(0, [] {});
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

void finish(usb_transfer_t *t, usb_transfer_status_t status)
{
    FakeDevice *d = t->device_handle;
    const bool out = t->bEndpointAddress && !(t->bEndpointAddress & 0x80);
    if (out && status == USB_TRANSFER_STATUS_COMPLETED) {
        t->actual_num_bytes = t->num_bytes;
        const size_t before = d->piano.got.size();
        receive(*d, *t);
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

// The tests -------------------------------------------------------------------------------------------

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

using usb_gear::State;
State state() { return gear::state().usb.state; }

std::vector<std::string> g_heard;
void listen(const uint8_t *m, int length, int64_t)
{
    if (sim::g_locks_held) g_heard.push_back("called with the lock held");
    g_heard.emplace_back(reinterpret_cast<const char *>(m), length);
}

void calm(FakeDevice &d, const char *what)
{
    gear::release();
    sim::pass(4 * kSecond);
    check(d.piano.rests(), what);
    check(d.piano.nonsense == 0, "a message that is none arrives");
}

void test_settings_at_start()
{
    Settings s;
    s.channel = 3;
    s.transpose = -5;
    s.curve = Curve::Hard;
    s.low = 10;
    s.high = 120;
    s.cable = 1;
    s.clock = true;
    s.bank_high = 1;
    s.bank_low = 2;
    s.program = 3;
    gear::keep(s);
    check(gear::stored() == s, "the settings are not read as they were written");
    std::string &blob = fake_nvs::kept["set"];
    const std::string good = blob;
    for (size_t i = 0; i < good.size() - 1; i++) {
        if (i == 7) continue;  // the clock: anything but 0 is on
        blob = good;
        blob[i] = char(0x90);
        if (i != 4) check(gear::stored() == Settings(), "a broken store gives broken settings");
    }
    blob = good.substr(0, 5);
    check(gear::stored() == Settings(), "a store of another size is taken");
    blob.clear();
    fake_nvs::kept.clear();
    check(gear::stored() == Settings(), "an empty store does not give the settings from the start");
    s = Settings();
    s.channel = 3;
    gear::keep(s);
    fake_nvs::commits = 0;
}

void test_plain(FakeDevice &d)
{
    sim::pass(kSecond);
    check(state() == State::Empty, "there is a device where none is");
    d.piano.down[3][60] = 1;  // from before
    d.piano.controller[3][64] = 127;
    plug(d);
    sim::pass(kSecond);
    const gear::State s = gear::state();
    check(s.usb.state == State::Ready && s.usb.takes && s.usb.gives && s.usb.cables == 1, "a plain piano is not ready");
    check(std::string(s.usb.name) == "Example Piano", "the name of the device is wrong");
    check(d.piano.rests(), "what sounded before the start hangs");

    int64_t longest = 0;
    for (int i = 0; i < 50; i++) {
        const int64_t begin = sim::g_now;
        gear::note_on(60, 100);
        sim::pass(20 * kMs + i * 37);
        check(d.piano.down[3][60] == 1, "a note does not arrive, or not on the channel of the store");
        longest = std::max(longest, d.last_note - begin);
        gear::note_off(60);
        sim::pass(20 * kMs + i * 53);
        check(d.piano.down[3][60] == 0, "a note does not end");
    }
    printf("from the call to the made-up piano, which takes %d us for a transfer: %d us at most\n",
           static_cast<int>(d.takes_us), static_cast<int>(longest));
    check(longest <= d.takes_us, "a note waits although nothing is in its way");

    g_wakes = 0;
    sim::pass(10 * kSecond);
    check(g_wakes < 5, "the USB task comes round all the time with nothing to do");

    for (int key = 50; key < 60; key++) gear::note_on(key, 100);
    sim::pass(5 * kMs);
    check(d.piano.sounding() == 10, "ten keys at once do not arrive at once");
    calm(d, "something hangs after release()");
}

void test_unplug(FakeDevice &d)
{
    gear::note_on(60, 100);
    gear::sustain(true);
    sim::pass(20 * kMs);
    g_told_first = true;
    unplug();
    sim::pass(20 * kMs);
    g_told_first = false;
    check(state() == State::Empty, "gear that is gone is still shown");
    gear::note_off(60);
    gear::sustain(false);
    gear::note_on(64, 100);
    gear::note_off(64);
    sim::pass(kSecond);
    check(d.piano.sounding() == 1, "the test has nothing hanging");
    plug(d);
    sim::pass(kSecond);
    check(state() == State::Ready && d.piano.rests(), "a note hangs after the gear was unplugged and plugged in again");

    // In the middle of a transfer, with more that waits
    const uint32_t errors = gear::state().usb.errors;
    g_reds = 0;
    d.takes_us = 5 * kMs;
    for (int key = 50; key < 70; key++) gear::note_on(key, 100);
    sim::pass(7 * kMs);
    unplug();
    sim::pass(50 * kMs);
    check(gear::state().usb.errors == errors && !g_reds, "a pulled plug counts as a failure");
    d.takes_us = 100;
    plug(d);
    sim::pass(kSecond);
    calm(d, "something hangs after unplugging in the middle of a transfer");
}

void test_holds(FakeDevice &d)
{
    const gear::State before = gear::state();
    gear::note_on(60, 100);
    sim::pass(20 * kMs);
    d.mood = Mood::Holds;
    for (int i = 0; i < 100; i++) {
        gear::note_on(70, 100);
        gear::note_off(70);
        gear::bend(i * 10);
        sim::pass(10 * kMs);
    }
    const int notes = d.piano.notes;
    const gear::State s = gear::state();
    check(s.usb.timeouts > before.usb.timeouts && s.usb.state != State::Empty, "gear that takes nothing is not noticed");
    d.mood = Mood::Fine;
    gear::note_off(60);
    sim::pass(2 * kSecond);
    check(state() == State::Ready, "gear that takes something again is not ready");
    check(d.piano.notes - notes <= 2, "old notes come out after a long pause");
    gear::note_on(62, 100);
    sim::pass(20 * kMs);
    check(d.piano.down[3][62] == 1, "no note arrives after a long pause");
    calm(d, "something hangs after a long pause");
}

void test_stalls(FakeDevice &d)
{
    for (const bool anyway : {false, true}) {
        for (int stalls = 1; stalls < 4; stalls++) {
            gear::note_on(60, 100);
            sim::pass(20 * kMs);
            d.takes_anyway = anyway;
            d.stalls = stalls;
            gear::note_off(60);  // this one gets lost
            sim::pass(kSecond);
            check(state() == State::Ready && d.piano.sounding() == 0, "a note hangs because its end got lost in a failure");
        }
    }
    d.takes_anyway = false;
    calm(d, "something hangs after failures");
}

void test_fails_for_good(FakeDevice &d)
{
    for (const Mood mood : {Mood::Stalls, Mood::Dead, Mood::Holds}) {
        gear::note_on(60, 100);
        sim::pass(20 * kMs);
        d.mood = mood;
        gear::note_on(61, 100);
        bool rested = false;
        for (int i = 0; i < 60 && !rested; i++) {
            gear::note_on(60 + i % 10, 100);
            sim::pass(kSecond);
            rested = state() == State::Resting;
        }
        check(rested, "gear that fails for good is tried without a rest");
        const uint32_t errors = gear::state().usb.errors;
        sim::pass(20 * kSecond);
        check(gear::state().usb.errors == errors, "it is tried again during the rest");
        d.mood = Mood::Fine;
        sim::pass(15 * kSecond);
        check(state() == State::Ready, "gear that works again is not used again by itself");
        calm(d, "something hangs after a long failure");
    }
    // Unplugged during the rest, and another one after it
    d.mood = Mood::Dead;
    gear::note_on(60, 100);
    for (int i = 0; i < 60 && state() != State::Resting; i++) sim::pass(kSecond);
    unplug();
    sim::pass(kSecond);
    check(state() == State::Empty, "gear that was unplugged during its rest is still shown");
    d.mood = Mood::Fine;
    plug(d);
    sim::pass(2 * kSecond);
    check(state() == State::Ready, "gear that was plugged in again has to wait for the rest to end");
    calm(d, "something hangs after unplugging during the rest");
}

// The plug is pulled while the port is about to be switched off, at every moment around it. With
// gear that only receives and still answers control requests, the restart follows on a failure and its
// line in the log, and the library had no time to see anything
void test_pulled_at_restart()
{
    unplug();
    sim::pass(kSecond);
    FakeDevice d;
    d.configurations = {configuration({kMidi, kOut})};
    d.pid = 6;
    plug(d);
    sim::pass(kSecond);
    const auto fail = [&d] {
        d.mood = Mood::Stalls;
        gear::note_on(60, 100);
    };
    const int64_t begin = sim::g_now;
    g_off_at = 0;
    fail();
    for (int i = 0; i < 5000 && !g_off_at; i++) sim::pass(kMs);
    const int64_t takes = g_off_at - begin;
    check(takes > 0, "gear that fails does not get its port restarted");
    for (int64_t early = -2 * kMs; early < 15 * kMs; early += 250) {
        d.mood = Mood::Fine;
        if (!g_plugged) plug(d);
        sim::pass(3 * kSecond);
        check(state() == State::Ready, "gear is not ready after its plug was pulled at a restart");
        fail();
        unplug(takes - early);
        sim::pass(takes + 100 * kMs);
        check(state() == State::Empty, "gear that was pulled at a restart is still shown");
    }
    d.mood = Mood::Fine;
    plug(d);
    sim::pass(2 * kSecond);
    calm(d, "something hangs after a plug was pulled at a restart");
    unplug();
    sim::pass(kSecond);
}

// What else the port and ESP-IDF can do
void test_trouble(FakeDevice &d)
{
    plug(d);
    sim::pass(kSecond);
    for (int i = 0; i < 5; i++) {
        gear::note_on(60, 100);
        sim::pass(20 * kMs);
        fail_in();
        gear::note_off(60);
        sim::pass(300 * kMs);
        check(state() == State::Ready && listens(), "nothing comes in any more after one failure");
        check(d.piano.sounding() == 0, "a note hangs after a failure on the way in");
    }
    g_heard.clear();
    Bytes full;
    for (int i = 0; i < 16; i++) full.insert(full.end(), {0x09, 0x90, uint8_t(40 + i), 90});
    send(d, full, 64);
    sim::pass(20 * kMs);
    check(g_heard.size() == 16, "more is read than there is room for");

    gear::note_on(60, 100);
    sim::pass(20 * kMs);
    d.mood = Mood::Mute;
    gear::note_on(62, 100);
    sim::pass(10 * kSecond);
    check(state() != State::Ready, "gear that says nothing at all is not noticed");
    d.mood = Mood::Fine;
    sim::pass(40 * kSecond);
    check(state() == State::Ready, "gear that said nothing at all is not used again");
    calm(d, "something hangs after a control request without an answer");
    d.mood = Mood::Mute;
    gear::note_on(62, 100);
    sim::pass(200 * kMs);
    unplug();
    sim::pass(kSecond);
    check(state() == State::Empty, "gear that was unplugged while a control request waits is still shown");

    d.mood = Mood::Fine;
    g_claims_fail = 3;
    plug(d);
    sim::pass(2 * kSecond);
    check(!g_claims_fail && state() == State::Ready, "an interface that cannot be claimed at once is given up");

    d.mood = Mood::Dead;
    g_off_at = 0;
    g_switches_fail = 5;
    gear::note_on(60, 100);
    for (int i = 0; i < 300 && !g_off_at; i++) sim::pass(10 * kMs);
    d.mood = Mood::Fine;
    sim::pass(2 * kSecond);
    check(!g_switches_fail && state() == State::Ready, "a port that does not switch on at once stays off");
    calm(d, "something hangs after trouble with the port");
}

void test_others()
{
    unplug();
    sim::pass(kSecond);
    FakeDevice stick;
    stick.configurations = {configuration({kOwn, kOut, kIn})};
    stick.product = "With a driver of its own";
    g_reds = 0;
    plug(stick);
    sim::pass(2 * kSecond);
    const gear::State s = gear::state();
    check(s.usb.state == State::NotMidi && s.usb.own_kind, "gear with the maker's own driver is not told apart");
    check(g_reds > 0, "no red light for gear that cannot be used");
    gear::note_on(60, 100);
    gear::note_off(60);
    unplug();
    sim::pass(kSecond);

    FakeDevice second;  // MIDI only in its second configuration
    second.configurations = {configuration({kOwn, kOut, kIn}), configuration({kMidi, kOut, kIn})};
    second.pid = 2;
    plug(second);
    sim::pass(3 * kSecond);
    check(state() == State::Ready, "MIDI in the second configuration is not found");
    gear::note_on(60, 100);
    sim::pass(20 * kMs);
    check(second.piano.down[3][60] == 1, "no note arrives in the second configuration");
    calm(second, "something hangs in the second configuration");
    unplug();
    sim::pass(kSecond);

    FakeDevice newer;  // MIDI 2.0 in setting 0, 1.0 in setting 1
    Bytes two = kMidi, one = kMidi;
    two[4] = 0;
    two[12] = 0;
    two[13] = 2;
    one[3] = 1;
    newer.configurations = {configuration({two, one, kOut, kIn})};
    newer.pid = 5;
    plug(newer);
    sim::pass(kSecond);
    gear::note_on(60, 100);
    sim::pass(20 * kMs);
    check(state() == State::Ready && newer.alternate == 1 && newer.piano.down[3][60] == 1, "MIDI in another setting is not used");
    calm(newer, "something hangs in another setting");
    unplug();
    sim::pass(kSecond);

    FakeDevice keyboard;  // it only plays
    keyboard.configurations = {configuration({kMidi, kIn})};
    keyboard.pid = 3;
    plug(keyboard);
    sim::pass(kSecond);
    const gear::State k = gear::state();
    check(k.usb.state == State::Ready && !k.usb.takes && k.usb.gives, "a keyboard that takes nothing is not told apart");
    gear::note_on(60, 100);
    gear::note_off(60);
    g_wakes = 0;
    sim::pass(kSecond);
    check(g_wakes < 10, "a keyboard that takes nothing keeps the USB task busy");
    check(gear::state().usb.errors == k.usb.errors, "something is sent to a keyboard that takes nothing");
    g_heard.clear();
    send(keyboard, {0x09, 0x90, 40, 90});
    sim::pass(20 * kMs);
    check(g_heard.size() == 1, "a keyboard that takes nothing is not heard");
    unplug();
    sim::pass(kSecond);
}

// An adapter that holds off when its buffer is full, with everything moving at once
void test_adapter()
{
    FakeDevice a;
    a.configurations = {configuration({kMidi, kOutTwo, kIn})};
    a.product = "Adapter";
    a.pid = 4;
    a.wire_room = 64;
    plug(a);
    sim::pass(kSecond);
    const gear::State s = gear::state();
    check(s.usb.state == State::Ready && s.usb.cables == 2 && s.cable == 0, "the two ports of an adapter are not seen");
    const uint32_t errors = s.usb.errors;
    int64_t longest = 0;
    for (int i = 0; i < 3000; i++) {
        gear::bend(i % 8000);
        gear::controller(1, i % 128);
        gear::controller(74, i % 128);
        gear::pressure(i % 128);
        if (i % 50 == 10) {
            const int64_t begin = sim::g_now;
            gear::note_on(90, 80);
            sim::pass(15 * kMs);
            check(a.piano.down[3][90] == 1, "a note does not get through between wheels");
            longest = std::max(longest, a.last_note - begin);
            gear::note_off(90);
        }
        sim::pass(kMs);
    }
    printf("behind a made-up adapter with four wheels moving: a key has arrived after %.1f ms at most\n", longest / 1000.0);
    check(longest <= 10 * kMs, "wheels keep a key waiting behind an adapter");
    check(gear::state().usb.errors == errors, "an adapter that is busy counts as a failure");
    calm(a, "something hangs behind an adapter");
    unplug();
    sim::pass(kSecond);
}

void test_inwards(FakeDevice &d)
{
    plug(d);
    sim::pass(kSecond);
    g_heard.clear();
    g_amber = 0;
    const gear::State before = gear::state();
    send(d, {0x09, 0x90, 60, 100, 0x0f, 0xfe, 0, 0, 0x0b, 0xb0, 64, 127, 0x08, 0x80, 60, 0});
    sim::pass(100 * kMs);
    const gear::State s = gear::state();
    check(g_heard.size() == 4 && g_heard[0] == std::string("\x90\x3c\x64") && g_heard[1] == std::string("\xfe"),
          "what the piano plays is not handed on");
    check(s.notes_in == before.notes_in + 1 && s.others_in == before.others_in + 2 && s.realtime_in == before.realtime_in + 1,
          "what comes in is counted wrong");
    check(g_amber > 0, "the light does not show what comes in");

    d.answers = true;
    gear::ask();
    sim::pass(100 * kMs);
    const gear::Answer a = gear::answer();
    check(a.here && !a.own && a.maker[0] == 0x41 && a.us == 700 + d.takes_us, "the answer or its time is wrong");
    d.answers = false;
    gear::ask();
    sim::pass(100 * kMs);
    check(!gear::answer().here, "an answer from before counts again");
    calm(d, "something hangs after listening");
}

void test_keeping()
{
    sim::pass(5 * kSecond);
    const int before = fake_nvs::commits;
    Settings s = gear::settings();
    for (int i = 0; i < 20; i++) {
        s.transpose = i;
        check(gear::use(s), "good settings are refused");
        sim::pass(100 * kMs);
    }
    check(fake_nvs::commits == before, "every step of a setting is written to flash");
    sim::pass(5 * kSecond);
    check(fake_nvs::commits == before + 1 && gear::stored() == s, "the settings are not kept, or more than once");
    s.transpose = 0;
    gear::use(s);
    sim::pass(5 * kSecond);
}

// Anything at all. At the end the gear works again, and nothing may hang
void test_random(FakeDevice &d)
{
    for (int round = 0; round < 60; round++) {
        g_seed = round + 1;
        for (int i = 0; i < 300; i++) {
            switch (random(28)) {
            case 0: d.mood = Mood::Holds; break;
            case 1: d.mood = Mood::Stalls; break;
            case 2: if (!random(4)) d.mood = Mood::Dead; break;
            case 3: case 4: case 5: d.mood = Mood::Fine; break;
            case 6: d.stalls = random(3); d.takes_anyway = random(2); break;
            case 14: if (!random(4)) fail_in(); break;
            case 15: if (!random(3)) g_claims_fail = random(4); break;
            case 16: if (!random(3)) g_switches_fail = random(4); break;
            case 17: if (!random(6)) d.mood = Mood::Mute; break;
            case 7: if (!random(4)) { if (g_plugged) unplug(); else plug(d); } break;
            case 8: d.takes_us = 50 + random(3000); break;
            case 9: gear::sustain(random(2)); break;
            case 10: gear::bend(int(random(16384)) - 8192); break;
            case 11: if (!random(6)) gear::panic(); break;
            case 12: {
                if (random(4)) break;
                Settings s = gear::settings();
                s.channel = random(16);
                gear::use(s);
                break;
            }
            case 13: if (listens() && !random(3)) send(d, {0x09, 0x90, 60, 100}); break;
            default:
                if (random(5) < 3) gear::note_on(60 + random(24), 1 + random(127));
                else gear::note_off(60 + random(24));
            }
            sim::pass(random(4) ? random(8000) : random(400000));
        }
        d.mood = Mood::Fine;
        d.stalls = 0;
        d.takes_us = 100;
        if (!g_plugged) plug(d);
        sim::pass(40 * kSecond);
        check(state() == State::Ready, "it does not get going again after random trouble");
        calm(d, "something hangs after random trouble");
    }
}

}  // namespace

int main(int count, char **)  // with any argument without the random part, for run.py --bugs
{
    test_settings_at_start();
    gear::listen(listen);
    gear::start();
    FakeDevice piano;
    piano.configurations = {configuration({kMidi, kOut, kIn})};
    test_plain(piano);
    test_unplug(piano);
    test_holds(piano);
    test_stalls(piano);
    test_fails_for_good(piano);
    test_pulled_at_restart();
    test_trouble(piano);
    test_others();
    test_adapter();
    test_inwards(piano);
    test_keeping();
    if (count < 2) test_random(piano);
    check(sim::g_slept_with_lock == 0, "a task sleeps with the lock held");
    check(g_flashes > 0 && g_green == 255, "the light does not show what goes out");
    printf("USB port and settings: %s\n", g_failed ? "FAILED" : "all passed");
    fflush(stdout);
    _Exit(g_failed != 0);  // the tasks never end
}
