/*
 * gear.cpp
 * Description: holds the bridge and its lock together with the USB port, keeps the settings and
 *              moves the light
 * Status: complete, tested on a PC, not yet run on hardware
 * Required: gear.h, packets.h, util.h and status_light.h of host/esp32-web,
 *           ESP-IDF 5.4 (nvs_flash)
 *
 * There is no task between a call and the gear: the call puts the message where it waits, and the
 * USB task takes it from there. The lock is never held while anything waits.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "gear.h"

#include <string.h>

#include <atomic>

#include "board.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "packets.h"
#include "status_light.h"
#include "util.h"

namespace gear {
namespace {

const char *TAG = "gear";
constexpr uint32_t kHouseMs = 50;
constexpr int kKeepAfter = 2000 / kHouseMs;  // most settings are written once they stay the same that long
constexpr int kKeepPlaceAfter = 1000 / kHouseMs;  // a new channel or cable, sooner

Lock g_lock;
Bridge g_bridge;  // under g_lock, like the three below
bool g_asking = false;
int64_t g_asked_at = 0;  // when the question went out, 0 for not yet
Answer g_answer = {};

Played g_played;  // under g_lock
void (*g_heard)() = nullptr;
std::atomic<uint32_t> g_notes_in{0}, g_others_in{0}, g_realtime_in{0}, g_last_in{0};
std::atomic<int> g_glow_out{0}, g_glow_in{0};

uint32_t now() { return static_cast<uint32_t>(esp_timer_get_time()); }

template <typename What>
void with(What what)
{
    {
        Guard g(g_lock);
        what(g_bridge);
    }
    usb_gear::wake();
}

// Under g_lock
void went_out(const Message &m)
{
    if (m.size == 6 && g_asking) g_asked_at = esp_timer_get_time();
    g_played.sent(m.data, m.size, now());
}

// Settings ------------------------------------------------------------------------------------------

constexpr uint8_t kVersion = 1;
constexpr size_t kStored = 12;

void to_bytes(const Settings &s, uint8_t (&b)[kStored])
{
    const uint8_t all[kStored] = {kVersion, s.channel, s.low, s.high, uint8_t(s.transpose), uint8_t(s.curve),
                                  s.cable, s.clock, s.bank_high, s.bank_low, s.program,
                                  uint8_t(s.volume + 1)};  // 0 for none, as it was before there was one
    memcpy(b, all, sizeof all);
}

bool from_bytes(const uint8_t (&b)[kStored], Settings &s)
{
    if (b[0] != kVersion || b[5] >= uint8_t(Curve::Count)) return false;
    s.channel = b[1];
    s.low = b[2];
    s.high = b[3];
    s.transpose = int8_t(b[4]);
    s.curve = Curve(b[5]);
    s.cable = b[6];
    s.clock = b[7] != 0;
    s.bank_high = b[8];
    s.bank_low = b[9];
    s.program = b[10];
    s.volume = b[11] - 1;
    return s.good();
}

Settings stored()
{
    Settings s;
    uint8_t bytes[kStored] = {};
    size_t size = sizeof bytes;
    nvs_handle_t h;
    if (nvs_open("gear", NVS_READONLY, &h) != ESP_OK) return s;
    const bool there = nvs_get_blob(h, "set", bytes, &size) == ESP_OK && size == sizeof bytes;
    nvs_close(h);
    return there && from_bytes(bytes, s) ? s : Settings();
}

void keep(const Settings &s)
{
    uint8_t bytes[kStored];
    to_bytes(s, bytes);
    nvs_handle_t h;
    if (nvs_open("gear", NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_blob(h, "set", bytes, sizeof bytes) != ESP_OK || nvs_commit(h) != ESP_OK) {
        ESP_LOGW(TAG, "the settings were not kept");
    }
    nvs_close(h);
}

// Where the gear may hold a note, kept in flash as soon as a note goes to a channel that is not in it
// yet. So a power cut leaves nothing hanging, also while a channel slider is dragged and its new place
// is not kept yet. One bit for each channel of a cable
using Places = Port::Places;
constexpr size_t kPlaceBytes = 32;

Places marked_in_flash()
{
    Places p;
    uint8_t bytes[kPlaceBytes] = {};
    size_t size = sizeof bytes;
    nvs_handle_t h;
    if (nvs_open("gear", NVS_READONLY, &h) != ESP_OK) return p;
    const bool there = nvs_get_blob(h, "sweep", bytes, &size) == ESP_OK && size == sizeof bytes;
    nvs_close(h);
    for (size_t i = 0; there && i < 256; i++) p[i] = bytes[i / 8] >> (i % 8) & 1;
    return p;
}

void mark(const Places &p)
{
    uint8_t bytes[kPlaceBytes] = {};
    for (size_t i = 0; i < 256; i++) bytes[i / 8] |= p[i] << (i % 8);
    nvs_handle_t h;
    if (nvs_open("gear", NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_blob(h, "sweep", bytes, sizeof bytes) != ESP_OK || nvs_commit(h) != ESP_OK) {
        ESP_LOGW(TAG, "where to sweep was not kept");
    }
    nvs_close(h);
}

// As after a power cut: the settings, and everything that may still sound swept once the gear is there
void from_flash()
{
    const Settings s = stored();
    const Places p = marked_in_flash();
    Guard g(g_lock);
    g_bridge.use(s, now());
    g_bridge.out.may_hold(p);
}

// --------------------------------------------------------------------------------------------------

// Green for what goes out, amber for what the gear plays, white flashes for notes, red for trouble
void light()
{
    static uint32_t errors = 0, lost = 0;
    static usb_gear::State before = usb_gear::State::Empty;
    const State s = state();
    const uint32_t lost_now = s.out.refused + s.out.late;
    const bool worse = s.usb.state != before && (s.usb.state == usb_gear::State::NotMidi ||
                                                 s.usb.state == usb_gear::State::Failed ||
                                                 s.usb.state == usb_gear::State::Resting);
    if (worse) status_light::error(3000);
    else if (s.usb.errors != errors || lost_now != lost) status_light::error(500);
    errors = s.usb.errors;
    lost = lost_now;
    before = s.usb.state;
    if (s.sounding) g_glow_out = 255;
    status_light::levels(g_glow_out, 0, g_glow_in);
    g_glow_out = g_glow_out * 3 / 4;
    g_glow_in = g_glow_in * 3 / 4;
}

void house_task(void *)
{
    Settings kept = settings(), seen = kept;
    Places marked = marked_in_flash();
    int same = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(kHouseMs));
        light();
        const Settings s = settings();
        Places sounded, used;
        {
            Guard g(g_lock);
            sounded = g_bridge.out.sounded();
            used = g_bridge.out.used();
        }
        if ((sounded & ~marked).any()) {
            marked |= sounded;
            mark(marked);
        }
        same = s == seen ? same + 1 : 0;
        seen = s;
        const bool moved = s.channel != kept.channel || s.cable != kept.cable;
        if (same >= (moved ? kKeepPlaceAfter : kKeepAfter) && !(s == kept)) {
            keep(s);
            kept = s;
            // What has been swept since goes. What came from flash stays until it is swept, which
            // it is only once the gear is there
            const Places now_marked = sounded | (marked & used);
            if (moved && marked != now_marked) {
                marked = now_marked;
                mark(marked);
            }
        }
    }
}

// What comes in. Only the USB task uses it
struct Inwards : packets::Reader::Out {
    int64_t at = 0;
    void message(const uint8_t *d, int length) override
    {
        if (d[0] >= 0xf8) {
            g_realtime_in++;
            return;
        }
        bool wanted = false;
        {
            Guard g(g_lock);
            if (!g_played.came(d, length, at)) return;
            wanted = g_played.on();
        }
        const bool note = (d[0] & 0xf0) == 0x90 && d[2];
        (note ? g_notes_in : g_others_in)++;
        g_last_in = d[0] | (length > 1 ? d[1] : 0) << 8 | (length > 2 ? d[2] : 0) << 16;
        g_glow_in = 255;
        if (g_heard && wanted) g_heard();  // nobody takes it otherwise
    }
    void identity(const uint8_t *d, int length) override
    {
        Guard g(g_lock);
        if (!g_asking || !g_asked_at) return;
        g_answer = {};
        g_answer.here = true;
        g_answer.own = packets::is_question(d, length);
        g_answer.us = static_cast<uint32_t>(at - g_asked_at);
        if (!g_answer.own) memcpy(g_answer.maker, d + 5, d[5] ? 1 : 3);
        g_asking = false;
    }
} g_inwards;
packets::Reader g_reader;

}  // namespace

void start()
{
    from_flash();
    usb_gear::start();
    xTaskCreatePinnedToCore(house_task, "house", 4096, nullptr, kPrioHouse, nullptr, kCoreRest);
}

void note_on(int key, int velocity)
{
    with([=](Bridge &b) { b.note_on(key, velocity, now()); });
    if (velocity) status_light::note();
}

void note_off(int key, int velocity)
{
    with([=](Bridge &b) { b.note_off(key, velocity, now()); });
}

void controller(int number, int value)
{
    with([=](Bridge &b) { b.controller(number, value, now()); });
    g_glow_out = 255;
}

void sustain(bool down) { controller(64, down ? 127 : 0); }

void bend(int value)
{
    with([=](Bridge &b) { b.bend(value, now()); });
    g_glow_out = 255;
}

void pressure(int value)
{
    with([=](Bridge &b) { b.pressure(value, now()); });
}

void program(int number)
{
    with([=](Bridge &b) { b.program(number, now()); });
}

void release()
{
    with([](Bridge &b) { b.release(now()); });
}

void panic()
{
    with([](Bridge &b) { b.panic(now()); });
}

void clock()
{
    with([](Bridge &b) { b.realtime(0xf8); });
}

void run(Run what)
{
    with([=](Bridge &b) { b.realtime(what == Run::Start ? 0xfa : what == Run::GoOn ? 0xfb : 0xfc); });
}

Settings settings()
{
    Guard g(g_lock);
    return g_bridge.settings();
}

bool use(const Settings &s)
{
    bool good = false;
    with([&](Bridge &b) { good = b.use(s, now()); });
    return good;
}

void listen(void (*heard)()) { g_heard = heard; }

void pass_on(bool on)
{
    Guard g(g_lock);
    g_played.pass_on(on);
}

Played::Next next(Played::Message &out)
{
    Guard g(g_lock);
    return g_played.next(out);
}

void ask()
{
    with([](Bridge &b) {
        g_asking = true;
        g_asked_at = 0;
        g_answer = {};
        b.out.ask();
    });
}

Answer answer()
{
    Guard g(g_lock);
    return g_answer;
}

State state()
{
    State s = {};
    s.usb = usb_gear::info();
    const uint32_t last = g_last_in;
    s.notes_in = g_notes_in;
    s.others_in = g_others_in;
    s.realtime_in = g_realtime_in;
    for (int i = 0; i < 3; i++) s.last_in[i] = last >> 8 * i;
    Guard g(g_lock);
    s.out = g_bridge.out.figures();
    s.played = g_played.figures();
    s.waiting = g_bridge.out.waiting();
    s.sounding = g_bridge.out.sounding();
    s.cable = g_bridge.cable();
    return s;
}

void take_slowest()
{
    usb_gear::take_slowest();
    Guard g(g_lock);
    g_bridge.out.take_slowest();
}

}  // namespace gear

// What the USB task asks for --------------------------------------------------------------------------

void usb_gear::on_open(int cables)
{
    gear::g_reader.reset();
    Guard g(gear::g_lock);
    if (cables) gear::g_bridge.opened(cables, gear::now());
}

void usb_gear::on_close()
{
    bool wanted = false;
    {
        Guard g(gear::g_lock);
        gear::g_bridge.out.close();
        gear::g_played.gone();
        wanted = gear::g_played.on();
    }
    if (gear::g_heard && wanted) gear::g_heard();
}

int usb_gear::on_room(uint8_t *out, int room)
{
    Guard g(gear::g_lock);
    int size = 0;
    Message m;
    while (size + 8 <= room && gear::g_bridge.out.next(m, gear::now())) {
        uint8_t packets[8];
        const int n = packets::pack(m, packets);
        memcpy(out + size, packets, n);
        size += n;
        gear::went_out(m);
    }
    return size;
}

void usb_gear::on_packets(const uint8_t *p, int length, int64_t at)
{
    gear::g_inwards.at = at;
    gear::g_reader.read(p, length, gear::g_inwards);
}

uint32_t usb_gear::on_pause()
{
    Guard g(gear::g_lock);
    return gear::g_bridge.out.pause(gear::now());
}
