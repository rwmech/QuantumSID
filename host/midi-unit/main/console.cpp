/*
 * console.cpp
 * Description: the serial console of the bench, 115200 baud. Plays the part of the band for now
 * Status: complete, not yet run on hardware
 * Required: console.h, commands.h, gear.h, unit.h and wifi.h of host/esp32-web, ESP-IDF 5.4 (esp_driver_uart, esp_timer)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "console.h"

#include <stdio.h>

#include "board.h"
#include "commands.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gear.h"
#include "unit.h"
#include "wifi.h"

namespace console {
namespace {

using commands::Verb;

const char *const kCurves[] = {"as played", "soft", "hard", "fixed"};

// Pieces ------------------------------------------------------------------------------------------

enum class Piece { None, Scale, Chord };
Piece g_piece = Piece::None;
int g_step = 0;
int64_t g_next = 0;
int64_t g_ping_until = 0;
const uint8_t kScale[] = {60, 62, 64, 65, 67, 69, 71, 72};
const uint8_t kChord[] = {36, 43, 48, 52, 55, 60, 64, 67, 72, 76};

void play(Piece piece)
{
    gear::release();
    g_piece = piece;
    g_step = 0;
    g_next = esp_timer_get_time();
}

void print_waits()
{
    const gear::State s = gear::state();
    printf("longest wait of a note: %u us. Longest USB transfer: %u us\n", static_cast<unsigned>(s.out.slowest),
           static_cast<unsigned>(s.usb.slowest_us));
}

void step()
{
    if (g_piece == Piece::Scale) {
        constexpr int kNotes = sizeof kScale;
        if (g_step) gear::note_off(kScale[g_step - 1]);
        if (g_step == kNotes) {
            g_piece = Piece::None;
            printf("scale done\n");
            return;
        }
        gear::note_on(kScale[g_step++], 80);
        g_next += 250000;
        return;
    }
    constexpr int kWheel = 200;  // moves of the pitch wheel, one every 5 ms
    if (g_step == 0) {
        gear::take_slowest();
        for (const uint8_t key : kChord) gear::note_on(key, 80);
    }
    if (g_step < kWheel) {
        const int way = g_step % 100;
        gear::bend((way < 50 ? way : 100 - way) * 160);
        g_step++;
        g_next += 5000;
        return;
    }
    for (const uint8_t key : kChord) gear::note_off(key);
    gear::bend(0);
    g_piece = Piece::None;
    print_waits();
}

void tick()
{
    while (g_piece != Piece::None && esp_timer_get_time() >= g_next) step();
    if (!g_ping_until) return;
    const gear::Answer a = gear::answer();
    if (a.here) {
        g_ping_until = 0;
        if (a.own) printf("our own question came back after %u us\n", static_cast<unsigned>(a.us));
        else printf("answer after %u us, maker %02x %02x %02x\n", static_cast<unsigned>(a.us), a.maker[0],
                    a.maker[1], a.maker[2]);
    } else if (esp_timer_get_time() > g_ping_until) {
        g_ping_until = 0;
        printf("no answer. Much gear gives none, it does not mean that anything is wrong\n");
    }
}

// The band's clock does this later
void tempo(int beats)
{
    static esp_timer_handle_t timer = nullptr;
    if (!timer) {
        esp_timer_create_args_t args = {};
        args.callback = [](void *) { gear::clock(); };
        args.name = "tempo";
        if (esp_timer_create(&args, &timer) != ESP_OK) return;
    }
    if (esp_timer_is_active(timer)) {
        esp_timer_stop(timer);
        gear::run(gear::Run::Stop);
    }
    if (beats) {
        gear::run(gear::Run::Start);
        esp_timer_start_periodic(timer, 60000000 / 24 / beats);
    }
}

// Status ------------------------------------------------------------------------------------------

const char *words(usb_gear::State s)
{
    switch (s) {
    case usb_gear::State::Empty: return "nothing there";
    case usb_gear::State::NotMidi: return "a device without standard MIDI";
    case usb_gear::State::Ready: return "connected";
    case usb_gear::State::Retrying: return "recovering";
    case usb_gear::State::Resting: return "keeps failing, tried again every 30 s";
    case usb_gear::State::Failed: return "USB did not start";
    }
    return "";
}

void print_out(const Port::Figures &f, int waiting, int sounding)
{
    printf("out: %u notes, %u others, %d keys down, %d wait. %u thinned out, %u too late, %u refused\n",
           static_cast<unsigned>(f.notes), static_cast<unsigned>(f.others), sounding, waiting,
           static_cast<unsigned>(f.thinned), static_cast<unsigned>(f.late), static_cast<unsigned>(f.refused));
}

void print_status()
{
    const gear::State s = gear::state();
    const Settings set = gear::settings();
    if (s.usb.state == usb_gear::State::Empty || s.usb.state == usb_gear::State::Failed) {
        printf("USB device: %s\n", words(s.usb.state));
    } else {
        printf("USB device: %s, %s, %04x:%04x\n", s.usb.name, words(s.usb.state), s.usb.vid, s.usb.pid);
        if (s.usb.state == usb_gear::State::NotMidi) {
            if (s.usb.own_kind) printf("  it wants its maker's driver. Look for a USB driver setting in its menu, and put it on Generic\n");
        } else {
            printf("  takes notes: %s, gives notes: %s, %d cables, sent on cable %d\n", s.usb.takes ? "yes" : "no",
                   s.usb.gives ? "yes" : "no", s.usb.cables, s.cable + 1);
            printf("  with an adapter this is the adapter. What is behind it cannot be seen from here\n");
        }
    }
    print_out(s.out, s.waiting, s.sounding);
    printf("in: %u notes, %u others, %u realtime, last %02x %02x %02x\n", static_cast<unsigned>(s.notes_in),
           static_cast<unsigned>(s.others_in), static_cast<unsigned>(s.realtime_in), s.last_in[0], s.last_in[1],
           s.last_in[2]);
    printf("in: %u came back of what was sent, %u without room, %u times let go for that\n",
           static_cast<unsigned>(s.played.echoes), static_cast<unsigned>(s.played.refused),
           static_cast<unsigned>(s.played.broken));
    printf("USB trouble: %u failed, %u of them not taken in time, %u times set up anew\n",
           static_cast<unsigned>(s.usb.errors), static_cast<unsigned>(s.usb.timeouts),
           static_cast<unsigned>(s.usb.recoveries));
    print_waits();
    gear::take_slowest();
    printf("channel %d, keys %d to %d, transpose %d, curve %s, cable %d, clock %s, ", set.channel + 1, set.low,
           set.high, set.transpose, kCurves[static_cast<int>(set.curve)], set.cable + 1, set.clock ? "on" : "off");
    if (set.volume == Settings::kNone) printf("volume as the gear has it, ");
    else printf("volume %d, ", set.volume);
    if (set.program == Settings::kNone) {
        printf("no sound chosen\n");
    } else {
        printf("sound %d, bank %d %d\n", set.program + 1, set.bank_high == Settings::kNone ? 0 : set.bank_high,
               set.bank_low == Settings::kNone ? 0 : set.bank_low);
    }
    // The address the main board shows on the card comes with a HELLO once the hotspot gave it
    const uint32_t ip = wifi::band_address();  // in the order of the network
    if (unit::in_band()) {
        printf("band: set to Band, as %s, address %u.%u.%u.%u%s\n", wifi::own_name(), unsigned(ip & 255),
               unsigned(ip >> 8 & 255), unsigned(ip >> 16 & 255), unsigned(ip >> 24), ip ? "" : " (none yet)");
    } else {
        printf("band: Solo, own network %s, page at http://192.168.4.1\n", wifi::hotspot_name().c_str());
    }
    printf("free: %u KB internal, lowest so far %u KB\n",
           static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
           static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024));
}

void run(const char *line, size_t length)
{
    commands::Command c;
    if (const char *wrong = commands::parse(line, length, c)) {
        printf("%s\n", wrong);
        return;
    }
    Settings s = gear::settings();
    const int n = c.number[0];
    switch (c.verb) {
    case Verb::Nothing: return;
    case Verb::Help: printf("%s", commands::kHelp); return;
    case Verb::Status: print_status(); return;
    case Verb::Scale: play(Piece::Scale); return;
    case Verb::Chord: play(Piece::Chord); return;
    case Verb::Hold: gear::note_on(n, c.count > 1 ? c.number[1] : 80); break;
    case Verb::Pedal: gear::sustain(n != commands::kOff); break;
    case Verb::Release:
        g_piece = Piece::None;
        gear::release();
        break;
    case Verb::Panic:
        g_piece = Piece::None;
        gear::panic();
        break;
    case Verb::Channel: s.channel = n - 1; break;
    case Verb::Transpose: s.transpose = n; break;
    case Verb::Range:
        s.low = n;
        s.high = c.number[1];
        break;
    case Verb::Curve: s.curve = static_cast<Curve>(n); break;
    case Verb::Sound:
        s.program = n ? n - 1 : Settings::kNone;
        s.bank_high = n && c.count > 1 ? c.number[1] : Settings::kNone;
        s.bank_low = n && c.count > 2 ? c.number[2] : Settings::kNone;
        break;
    case Verb::Volume: s.volume = n; break;
    case Verb::Cable: s.cable = n - 1; break;
    case Verb::Clock: s.clock = n != commands::kOff; break;
    case Verb::Tempo:
        tempo(n);
        if (n && !s.clock) printf("nothing goes out until clock is on\n");
        break;
    case Verb::Ping:
        gear::ask();
        g_ping_until = esp_timer_get_time() + 500000;
        return;
    }
    if (!(s == gear::settings()) && !gear::use(s)) {
        printf("that does not work\n");
        return;
    }
    printf("ok\n");
}

void task(void *)
{
    char line[commands::kMaxLine];
    size_t length = 0;
    bool too_long = false;
    for (;;) {
        tick();
        const bool busy = g_piece != Piece::None || g_ping_until;
        char c;
        if (uart_read_bytes(kConsole, &c, 1, busy ? pdMS_TO_TICKS(1) : portMAX_DELAY) != 1) continue;
        if (c == '\r' || c == '\n') {
            if (too_long) printf("line too long\n");
            else run(line, length);
            length = 0;
            too_long = false;
        } else if (c == 8 || c == 127) {
            if (length) length--;
        } else if (length < sizeof line) {
            line[length++] = c;
        } else {
            too_long = true;
        }
    }
}

}  // namespace

void start()
{
    if (uart_driver_install(kConsole, 512, 0, 0, nullptr, 0) != ESP_OK) {
        ESP_LOGE("console", "no console");
        return;
    }
    xTaskCreatePinnedToCore(task, "console", 4096, nullptr, kPrioConsole, nullptr, kCoreRest);
}

}  // namespace console
