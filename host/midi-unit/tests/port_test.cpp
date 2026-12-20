/*
 * port_test.cpp
 * Description: port.cpp, bridge.cpp, packets.cpp and descriptors.cpp: every rule about hanging notes,
 *              order, thinning, the wire behind an adapter, packets and descriptors
 * Status: complete
 * Required: built and started by run.py, piano.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>

#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "bridge.h"
#include "descriptors.h"
#include "packets.h"
#include "piano.h"

namespace {

int g_failed = 0;

void check(bool good, const char *what)
{
    if (good) return;
    g_failed++;
    if (g_failed < 40) printf("FAIL port: %s\n", what);
}

uint32_t g_seed = 1;
uint32_t random(uint32_t below)
{
    g_seed = g_seed * 1664525 + 1013904223;
    return (g_seed >> 8) % below;
}

constexpr uint32_t kByteUs = 320;  // on the wire behind an adapter

// The bridge and a piano behind a cheap adapter, which has room for so many bytes and throws away
// the rest without saying so
struct Bench {
    static constexpr int kRoom = 48;
    Bridge bridge;
    Piano piano;
    uint32_t now = 1000;
    uint32_t wire_busy = 0, wire_at = 0;  // what the adapter still has to send, seen at wire_at
    int dropped = 0;
    uint32_t last_note_through = 0;

    void into_adapter(const Message &m)
    {
        const uint32_t gone = now - wire_at;
        wire_busy = wire_busy > gone ? wire_busy - gone : 0;
        wire_at = now;
        if (static_cast<int>(wire_busy / kByteUs) + m.size > kRoom) {
            dropped++;
            return;
        }
        wire_busy += m.size * kByteUs;
        if ((m.data[0] & 0xf0) == 0x90) last_note_through = now + wire_busy;
        piano.take(m.data, m.size);
    }
    void take()  // what can go out now
    {
        Message m;
        while (bridge.out.next(m, now)) into_adapter(m);
    }
    void pass(uint32_t us)  // and meanwhile everything goes out as early as it may
    {
        const uint32_t end = now + us;
        for (;;) {
            take();
            const uint32_t pause = bridge.out.pause(now);
            check(pause != 0, "next() has nothing although its pause is over");
            if (!pause || pause >= end - now) break;
            now += pause;
        }
        now = end;
    }
    void settle()
    {
        pass(4000000);  // all 16 channels of a cable are swept in 2.3 s
        check(dropped == 0, "an adapter with little room has to throw something away");
        dropped = 0;
    }
    void start(int cables = 16)
    {
        bridge.opened(cables, now);
        settle();
        piano.got.clear();
    }
};

std::string bytes(std::initializer_list<int> list)
{
    std::string s;
    for (const int b : list) s += static_cast<char>(b);
    return s;
}

// Hanging notes ---------------------------------------------------------------------------------

void test_start()
{
    Bench b;
    b.piano.down[0][60] = 1;  // from before a restart
    b.piano.controller[0][64] = 127;
    b.bridge.opened(1, b.now);
    b.bridge.note_on(72, 100, b.now);  // somebody plays at once
    b.pass(20000);
    check(b.piano.down[0][72] == 1, "a key waits for the whole sweep after a start");
    b.settle();
    check(b.piano.down[0][60] == 0, "a note from before a restart hangs");
    check(b.piano.controller[0][64] == 0, "a pedal from before a restart stays down");
    check(b.piano.down[0][72] == 1, "the sweep ends a new note");
    b.bridge.note_off(72, 64, b.now);
    b.settle();
    check(b.piano.rests(), "not at rest after a start and one key");
}

void test_release()
{
    Bench b;
    b.start();
    for (const int key : {48, 52, 55}) b.bridge.note_on(key, 90, b.now);
    b.bridge.controller(64, 127, b.now);
    b.bridge.controller(1, 80, b.now);
    b.bridge.controller(7, 50, b.now);
    b.bridge.bend(4000, b.now);
    b.bridge.pressure(30, b.now);
    b.settle();
    check(b.piano.sounding() == 3, "three keys do not sound");
    b.piano.got.clear();
    b.bridge.release(b.now);
    b.settle();
    check(b.piano.rests(), "something hangs after the band was lost");
    check(b.piano.controller[0][7] == 50, "the volume of the piano is moved on the way out");
    const auto &got = b.piano.got;
    const auto at = [&](const std::string &m) { return std::find(got.begin(), got.end(), m) - got.begin(); };
    check(at(bytes({0x80, 55, 64})) < at(bytes({0xb0, 123, 0})) && at(bytes({0xb0, 123, 0})) < at(bytes({0xb0, 64, 0})) &&
              at(bytes({0xb0, 64, 0})) < static_cast<int>(got.size()),
          "not real ends, then all notes off, then the pedal");
}

void test_moves()
{
    for (int what = 0; what < 5; what++) {
        Bench b;
        b.start();
        b.bridge.note_on(60, 90, b.now);
        b.bridge.controller(64, 127, b.now);
        if (what % 2) b.settle();  // with the note out already, or still waiting
        Settings s = b.bridge.settings();
        if (what < 2) s.channel = 4;
        else if (what < 4) s.transpose = 12;
        else s.low = 61;
        check(b.bridge.use(s, b.now), "good settings are refused");
        b.bridge.note_off(60, 64, b.now);
        b.settle();
        check(b.piano.rests(), "a note hangs after a change of channel, transpose or range");
        b.bridge.note_on(62, 90, b.now);
        b.settle();
        check(b.piano.down[what < 2 ? 4 : 0][what >= 2 && what < 4 ? 74 : 62] == 1, "a key after the change goes elsewhere");
        // And back, while it is down
        b.bridge.use(Settings(), b.now);
        b.bridge.note_off(62, 64, b.now);
        b.settle();
        check(b.piano.rests(), "a note hangs after the change back");
    }
}

void test_twice()
{
    Bench b;
    b.start();
    b.bridge.note_on(60, 90, b.now);
    b.settle();
    b.bridge.note_on(60, 70, b.now);  // its end was lost on the way to us
    b.settle();
    check(b.piano.down[0][60] == 1, "a second start leaves the first one open");
    b.bridge.note_off(60, 64, b.now);
    b.settle();
    check(b.piano.rests(), "a key struck twice hangs");
    b.bridge.note_on(61, 0, b.now);
    b.bridge.note_on(60, 90, b.now);
    b.bridge.note_on(60, 0, b.now);
    b.settle();
    check(b.piano.rests() && b.piano.nonsense == 0, "velocity 0 is not a key up");
}

// More than fits. What was struck must end, and what does not fit must not start
void test_full()
{
    Bench b;
    b.start();
    for (int key = 0; key < 60; key++) b.bridge.note_on(key, 90, b.now);
    b.bridge.controller(64, 127, b.now);
    b.pass(70000);
    check(b.piano.notes == 60, "the keys before it was full did not sound");
    for (int i = 0; i < 400; i++) b.bridge.controller(80, i % 128, b.now);  // none of these may be thinned out
    for (int key = 100; key < 128; key++) b.bridge.note_on(key, 90, b.now);
    check(b.bridge.out.figures().refused > 0, "a full queue refuses nothing");
    for (int key = 0; key < 128; key++) b.bridge.note_off(key, 64, b.now);
    b.bridge.controller(64, 0, b.now);
    b.settle();
    check(b.piano.rests(), "a note or pedal hangs after a full queue");

    Bench c;
    c.start();
    for (int i = 0; i < 400; i++) c.bridge.controller(80, i % 128, c.now);
    for (int round = 0; round < 4; round++) c.bridge.release(c.now);
    c.settle();
    check(c.piano.rests(), "not at rest after a release into a full queue");
}

void test_panic()
{
    Bench b;
    b.start();
    b.piano.down[0][33] = 1;  // nobody here knows about this one
    for (int key = 40; key < 80; key++) b.bridge.note_on(key, 90, b.now);
    b.bridge.panic(b.now);
    b.pass(3000);
    check(std::count(b.piano.got.begin(), b.piano.got.end(), bytes({0xb0, 120, 0})) == 1,
          "panic does not start with the sound off");
    b.settle();
    check(b.piano.rests(), "something hangs after panic");
}

void test_unplug()
{
    Bench b;
    b.start();
    b.bridge.note_on(60, 90, b.now);
    b.settle();
    b.bridge.out.close();
    b.bridge.note_on(62, 90, b.now);
    b.bridge.note_off(60, 64, b.now);
    Message m;
    check(!b.bridge.out.next(m, b.now) && b.bridge.out.pause(b.now) == Port::kNothing, "something goes to gear that is gone");
    b.bridge.opened(1, b.now);
    b.settle();
    check(b.piano.sounding() == 0, "a note hangs after the gear was plugged in again");
    b.bridge.note_off(62, 64, b.now);
    b.settle();
    check(b.piano.rests(), "not at rest after plugging in again");
}

// The gear drops out for a moment, and so much happens meanwhile
void test_hiccup()
{
    {
        Bench b;
        b.start();
        b.bridge.note_on(60, 90, b.now);
        b.bridge.bend(3000, b.now);
        b.settle();
        Settings s;
        s.channel = 5;
        b.bridge.use(s, b.now);  // what lets go of it on channel 1 never gets out
        b.bridge.out.close();
        b.bridge.opened(1, b.now);
        b.settle();
        check(b.piano.rests(), "a note hangs on the channel from before the gear dropped out");
    }
    {
        Bench b;
        b.start();
        b.bridge.note_on(100, 90, b.now);
        b.settle();
        b.bridge.out.close();
        b.bridge.opened(1, b.now);
        b.bridge.note_on(100, 90, b.now);  // before the sweep is there
        b.settle();
        check(b.piano.down[0][100] == 1, "a key that still sounded is struck again without its end");
        b.bridge.note_off(100, 64, b.now);
        b.settle();
        check(b.piano.rests(), "not at rest after a key that still sounded");
    }
    {
        Bench b;
        b.start();
        for (int i = 0; i < 8; i++) {  // the adapter goes on sending what it has
            for (int key = 60; key < 70; key++) b.bridge.note_on(key, 90, b.now);
            b.take();
            b.bridge.out.close();
            b.bridge.opened(1, b.now);
        }
        b.settle();
        check(b.piano.rests(), "not at rest after several short failures");
    }
    {
        Bench b;
        b.start();
        Settings s;
        s.channel = 5;
        b.bridge.note_on(60, 90, b.now);
        b.settle();
        b.bridge.use(s, b.now);
        b.bridge.out.close();
        b.bridge.opened(1, b.now);
        b.pass(20000);
        b.bridge.use(Settings(), b.now);  // back on the channel that is still to be swept
        b.bridge.controller(64, 127, b.now);
        b.bridge.note_on(60, 90, b.now);
        b.settle();
        check(b.piano.controller[0][64] == 127 && b.piano.down[0][60] == 1, "the sweep takes away what was played after it was due");
    }
}

void test_modes()
{
    Bench b;
    b.start();
    b.bridge.note_on(60, 90, b.now);
    b.bridge.controller(64, 127, b.now);
    b.bridge.bend(100, b.now);
    b.settle();
    for (const int number : {122, 124, 125, 126, 127}) b.bridge.controller(number, 0, b.now);
    b.settle();
    for (const auto &m : b.piano.got) {
        check(!(uint8_t(m[0]) == 0xb0 && (m[1] == 122 || m[1] > 123)), "the piano's own keys can be switched off");
    }
    b.piano.got.clear();
    for (const int number : {101, 100, 6, 38, 99, 98, 96, 97}) b.bridge.controller(number, 2, b.now);
    b.settle();
    check(b.piano.got.empty(), "the tuning of the gear can be moved");
    b.bridge.controller(123, 0, b.now);
    b.settle();
    check(b.piano.sounding() == 0 && b.piano.controller[0][64] == 127, "all notes off does not end the notes, or lifts the pedal");
    b.bridge.controller(121, 0, b.now);
    b.settle();
    check(b.piano.rests(), "a reset of the controllers does not put them back");
    b.bridge.note_on(60, 90, b.now);
    b.bridge.controller(120, 0, b.now);
    b.settle();
    check(b.piano.rests(), "sound off leaves something behind");
}

// Order and time ----------------------------------------------------------------------------------

void test_order()
{
    Bench b;
    b.start();
    b.bridge.controller(0, 1, b.now);
    b.bridge.controller(32, 2, b.now);
    b.bridge.program(3, b.now);
    b.bridge.note_on(60, 90, b.now);
    b.bridge.controller(64, 127, b.now);
    b.bridge.note_off(60, 10, b.now);
    b.bridge.controller(64, 0, b.now);
    b.bridge.controller(64, 127, b.now);
    b.settle();
    const std::vector<std::string> want = {bytes({0xb0, 0, 1}), bytes({0xb0, 32, 2}), bytes({0xc0, 3}),
                                           bytes({0x90, 60, 90}), bytes({0xb0, 64, 127}), bytes({0x80, 60, 10}),
                                           bytes({0xb0, 64, 0}), bytes({0xb0, 64, 127})};
    check(b.piano.got == want, "the order is not the one that was played");
}

void test_thinning()
{
    Bench b;
    b.start();
    b.bridge.note_on(60, 90, b.now);
    for (int i = 0; i < 100; i++) b.bridge.bend(i * 10, b.now);
    b.bridge.note_on(61, 90, b.now);
    b.bridge.bend(5000, b.now);
    b.settle();
    const std::vector<std::string> want = {bytes({0x90, 60, 90}), bytes({0x90, 61, 90}),
                                           bytes({0xe0, 13192 & 127, 13192 >> 7})};
    check(b.piano.got == want, "old places of a wheel are sent, or the newest one overtakes a note");
    check(b.bridge.out.figures().thinned == 100, "what was thinned out is not counted");

    // A half pedal moves a lot, and still no press or release may get lost
    b.piano.got.clear();
    for (const int v : {80, 90, 100}) b.bridge.controller(64, v, b.now);
    b.bridge.note_off(60, 64, b.now);
    b.bridge.controller(64, 110, b.now);
    for (const int v : {30, 10, 0}) b.bridge.controller(64, v, b.now);
    b.bridge.controller(64, 90, b.now);
    b.settle();
    std::vector<int> pedal;
    bool off = false, held = false;
    for (const auto &m : b.piano.got) {
        if (uint8_t(m[0]) == 0xb0 && m[1] == 64) pedal.push_back(m[2]);
        if (uint8_t(m[0]) == 0x80) {
            off = true;
            held = !pedal.empty() && pedal.back() >= 64;
        }
    }
    check(off && held, "the pedal comes down after the key it has to hold");
    check(std::count(pedal.begin(), pedal.end(), 0) == 1 && pedal.back() == 90, "a release of the pedal got lost");
    check(pedal.size() < 8, "a moving pedal is not thinned out");
}

void test_wire()
{
    Bench b;
    b.start();
    // Ten fingers, and a wheel that moves every 2 ms
    uint32_t begin = b.now;
    for (const int key : {36, 43, 48, 52, 55, 60, 64, 67, 72, 76}) b.bridge.note_on(key, 80, b.now);
    b.take();
    check(b.piano.sounding() == 10, "ten keys at once do not go out at once");
    for (int i = 0; i < 50; i++) {
        b.bridge.bend(i * 50, b.now);
        b.pass(2000);
    }
    printf("ten keys at once: the bridge holds back none of them (longest %.1f ms). Behind an adapter the last one has "
           "arrived after %.1f ms\n",
           b.bridge.out.figures().slowest / 1000.0, (b.last_note_through - begin) / 1000.0);
    b.settle();
    check(b.piano.bend[0] == 8192 + 49 * 50, "the wheel does not arrive where it was left");

    // Four wheels with four times of what the wire can carry, and a key now and then
    uint32_t longest = 0;
    b.bridge.out.take_slowest();
    for (int i = 0; i < 2000; i++) {
        b.bridge.bend(i % 8000, b.now);
        b.bridge.controller(1, i % 128, b.now);
        b.bridge.controller(74, i % 128, b.now);
        b.bridge.pressure(i % 128, b.now);
        if (i % 50 == 10) {
            begin = b.now;
            b.bridge.note_on(90, 80, b.now);
        }
        if (i % 50 == 40) {
            longest = std::max(longest, b.last_note_through - begin);
            b.bridge.note_off(90, 64, b.now);
        }
        b.pass(1000);
    }
    printf("four wheels with four times of what the wire carries: a key has arrived after %.1f ms at most\n", longest / 1000.0);
    check(longest <= 8000, "wheels keep a key waiting");
    b.settle();
    check(b.piano.controller[0][74] == 1999 % 128 && b.piano.pressure[0] == 1999 % 128, "a wheel does not arrive where it was left");
}

void test_late()
{
    Bench b;
    b.start();
    b.bridge.note_on(60, 90, b.now);
    b.now += 150000;  // the gear took nothing meanwhile
    b.bridge.note_on(62, 90, b.now);
    b.take();
    check(b.piano.down[0][60] == 0 && b.piano.down[0][62] == 1, "a note starts long after it was played");
    check(b.bridge.out.figures().late == 1, "a late note is not counted");
    b.bridge.note_off(60, 64, b.now);
    b.bridge.note_off(62, 64, b.now);
    b.settle();
    check(b.piano.rests(), "not at rest after a late note");
}

void test_clock_wraps()
{
    Bench b;
    b.now = 0xfffff000;
    b.start();
    b.now = 0xfffff000;
    b.bridge.note_on(60, 90, b.now);
    b.settle();
    b.bridge.note_off(60, 64, b.now);
    b.settle();
    check(b.piano.notes == 1 && b.piano.rests(), "a note is lost when the time starts again from 0");
}

void test_realtime()
{
    Bench b;
    b.start();
    b.bridge.realtime(0xfa);
    b.settle();
    check(b.piano.realtime.empty(), "the clock goes out without being asked for");
    Settings s;
    s.clock = true;
    b.bridge.use(s, b.now);
    for (int i = 0; i < 15; i++) b.bridge.note_on(60 + i, 90, b.now);
    b.take();  // the wire has more than enough now, and some still wait
    check(b.bridge.out.waiting() > 0, "the test has nothing waiting");
    b.bridge.realtime(0xfa);
    b.bridge.realtime(0xf8);
    b.bridge.realtime(0x90);  // is none
    Message m;
    b.bridge.out.next(m, b.now);
    check(m.size == 1 && m.data[0] == 0xfa, "start waits behind the notes");
    b.piano.take(m.data, m.size);
    b.settle();
    check(b.piano.realtime == bytes({0xfa, 0xf8}), "start and clock do not arrive as sent");
    for (int i = 0; i < 100; i++) b.bridge.realtime(0xf8);
    b.bridge.realtime(0xfc);
    b.piano.realtime.clear();
    b.settle();
    check(!b.piano.realtime.empty() && b.piano.realtime.back() == char(0xfc) && b.piano.realtime.size() < 10,
          "a stop is lost among clocks that wait");
    b.bridge.realtime(0xfa);
    b.bridge.use(Settings(), b.now);
    b.piano.realtime.clear();
    b.settle();
    check(b.piano.realtime == bytes({0xfc}), "the gear runs on after the clock was switched off");
}

// Settings --------------------------------------------------------------------------------------

void test_settings()
{
    Bench b;
    b.start();
    Settings s;
    s.low = 40;
    s.high = 80;
    s.transpose = -12;
    s.channel = 9;
    s.bank_high = 1;
    s.bank_low = 2;
    s.program = 5;
    check(b.bridge.use(s, b.now), "good settings are refused");
    for (const int key : {39, 40, 80, 81, -1, 128, 1000}) b.bridge.note_on(key, 100, b.now);
    b.bridge.note_on(50, 128, b.now);
    b.bridge.note_on(50, -1, b.now);
    b.settle();
    check(b.piano.sounding() == 2 && b.piano.down[9][28] == 1 && b.piano.down[9][68] == 1, "range or transpose is wrong");
    check(b.piano.program[9] == 5 && b.piano.controller[9][0] == 1 && b.piano.controller[9][32] == 2, "the sound is not chosen");
    b.bridge.release(b.now);
    b.bridge.out.close();
    b.piano.program[9] = 0;
    b.bridge.opened(1, b.now);
    b.settle();
    check(b.piano.program[9] == 5, "gear that was plugged in again has another sound");

    s.program = 9;  // and no bank
    s.bank_high = s.bank_low = Settings::kNone;
    b.bridge.use(s, b.now);
    b.settle();
    check(b.piano.program[9] == 9 && b.piano.controller[9][0] == 0 && b.piano.controller[9][32] == 0,
          "a sound without a bank comes from the bank before");
    Bench c;
    c.start();
    c.piano.controller[0][0] = 8;  // somebody chose it at the piano
    c.piano.controller[0][32] = 1;
    c.bridge.program(9, c.now);
    c.settle();
    check(c.piano.program[0] == 9 && c.piano.controller[0][0] == 0 && c.piano.controller[0][32] == 0,
          "a program of the band comes from whichever bank is there");
    c.bridge.controller(0, 3, c.now);
    c.bridge.controller(32, 4, c.now);
    c.bridge.program(7, c.now);
    c.settle();
    check(c.piano.program[0] == 7 && c.piano.controller[0][0] == 3 && c.piano.controller[0][32] == 4,
          "the bank of the band is not kept");

    s.transpose = 48;
    s.high = 127;
    b.bridge.use(s, b.now);
    b.bridge.note_on(100, 100, b.now);
    b.settle();
    check(b.piano.sounding() == 0 && b.piano.nonsense == 0, "a key above the last one is sent");

    for (int i = 0; i < 9; i++) {
        Settings bad = s;
        if (i == 0) bad.channel = 16;
        if (i == 1) bad.low = 90, bad.high = 80;
        if (i == 2) bad.high = 128;
        if (i == 3) bad.transpose = 49;
        if (i == 4) bad.transpose = -49;
        if (i == 5) bad.curve = Curve::Count;
        if (i == 6) bad.cable = 16;
        if (i == 7) bad.program = 128;
        if (i == 8) bad.bank_low = 200;
        check(!b.bridge.use(bad, b.now) && b.bridge.settings() == s, "bad settings are taken");
    }
    for (int c = 0; c < int(Curve::Count); c++) {
        for (int v = 1; v < 128; v++) {
            const int out = shaped(Curve(c), v), next = shaped(Curve(c), std::min(127, v + 1));
            check(out >= 1 && out <= 127 && next >= out, "a velocity curve leaves its range or falls");
        }
        if (Curve(c) != Curve::Fixed) check(shaped(Curve(c), 1) == 1 && shaped(Curve(c), 127) == 127, "a curve moves its ends");
    }
    check(shaped(Curve::Soft, 40) > 40 && shaped(Curve::Hard, 40) < 40, "soft and hard are the wrong way round");
}

// Anything at all, with gear that is slow, gone and back. At the end nothing may hang
void test_volume()
{
    Bench b;
    b.piano.controller[0][7] = b.piano.controller[5][7] = 77;
    b.start();
    Settings s;
    s.channel = 5;
    b.bridge.use(s, b.now);
    b.settle();
    s = Settings();
    s.transpose = 1;
    b.bridge.use(s, b.now);
    b.settle();
    check(b.piano.controller[0][7] == 77 && b.piano.controller[5][7] == 77, "a volume that nobody has moved is sent");
    s.volume = 40;
    b.bridge.use(s, b.now);
    b.settle();
    check(b.piano.controller[0][7] == 40, "the volume is not sent");
    b.piano.controller[0][7] = 50;  // at the piano itself
    s.transpose = 2;
    b.bridge.use(s, b.now);
    b.settle();
    check(b.piano.controller[0][7] == 50, "the volume is sent again with every setting");
    s.channel = 3;
    b.bridge.use(s, b.now);
    b.settle();
    check(b.piano.controller[3][7] == 40, "the volume does not come along to another channel");
    b.bridge.controller(7, 90, b.now);
    check(b.bridge.settings().volume == 90, "a volume that was played is not taken over");
    b.bridge.controller(7, 128, b.now);
    check(b.bridge.settings().volume == 90, "a volume out of range is taken over");
    b.bridge.out.close();
    b.piano.controller[3][7] = 0;
    b.bridge.opened(1, b.now);
    b.settle();
    check(b.piano.controller[3][7] == 90, "gear that was plugged in again has another volume");
    s.volume = 128;
    check(!b.bridge.use(s, b.now), "a volume out of range is taken over");
}

void test_random()
{
    for (int round = 0; round < 3000; round++) {
        g_seed = round + 1;
        auto b = std::make_unique<Bench>();
        b->start(2);
        std::set<int> keys;
        const bool crowded = round % 3 == 0;
        for (int i = 0; i < 400; i++) {
            const int key = random(crowded ? 128 : 12) + (crowded ? 0 : 60);
            switch (random(20)) {
            case 0: case 1: case 2: case 3: case 4: case 5:
                b->bridge.note_on(key, 1 + random(127), b->now);
                keys.insert(key);
                break;
            case 6: case 7: case 8: case 9:
                b->bridge.note_off(key, 64, b->now);
                keys.erase(key);
                break;
            case 10: b->bridge.bend(int(random(16384)) - 8192, b->now); break;
            case 11: b->bridge.controller(64 + random(6), random(3) ? random(128) : 0, b->now); break;
            case 12: b->bridge.controller(random(128), random(128), b->now); break;
            case 13: b->bridge.pressure(random(128), b->now); break;
            case 14: if (!random(8)) b->bridge.release(b->now); break;
            case 15: {
                if (random(8)) break;
                Settings s = b->bridge.settings();
                s.channel = random(16);
                s.transpose = int(random(25)) - 12;
                b->bridge.use(s, b->now);
                break;
            }
            case 16: if (!random(10)) b->bridge.panic(b->now); break;
            case 17:
                if (random(8)) break;
                b->bridge.out.close();  // what it had on its way is lost with it
                b->bridge.opened(1 + random(3), b->now);
                break;
            case 18: b->now += random(crowded ? 2000 : 6000); break;  // it takes nothing meanwhile
            default: if (random(3)) b->pass(random(crowded ? 4000 : 12000));
            }
        }
        if (round % 2) {  // the player lets go, nobody else says anything
            for (const int key : keys) b->bridge.note_off(key, 64, b->now);
            b->settle();
            check(b->piano.sounding() == 0, "a note hangs after random playing, with all keys up");
        }
        b->bridge.release(b->now);
        b->settle();
        check(b->piano.rests(), "something hangs after random playing");
        check(b->piano.nonsense == 0, "a message that is none was sent");
        check(!b->bridge.out.waiting(), "something waits for ever");
    }
}

// Packets and descriptors ----------------------------------------------------------------------------

struct Got : packets::Reader::Out {
    std::vector<std::string> messages, identities;
    void message(const uint8_t *d, int n) override { messages.emplace_back(reinterpret_cast<const char *>(d), n); }
    void identity(const uint8_t *d, int n) override { identities.emplace_back(reinterpret_cast<const char *>(d), n); }
};

std::string packed(const Message &m)
{
    uint8_t out[8];
    const int n = packets::pack(m, out);
    return std::string(reinterpret_cast<char *>(out), n);
}

void test_packets()
{
    check(packed({{0x93, 60, 100}, 3, 0}) == bytes({0x09, 0x93, 60, 100}), "a note is packed wrong");
    check(packed({{0x80, 60, 64}, 3, 5}) == bytes({0x58, 0x80, 60, 64}), "the cable is packed wrong");
    check(packed({{0xc0, 7, 99}, 2, 0}) == bytes({0x0c, 0xc0, 7, 0}), "what a short message leaves free is not 0");
    check(packed({{0xf8, 99, 99}, 1, 0}) == bytes({0x0f, 0xf8, 0, 0}), "a clock is packed wrong");
    check(packed({{0xf0, 0x7e, 0x7f, 6, 1, 0xf7}, 6, 1}) == bytes({0x14, 0xf0, 0x7e, 0x7f, 0x17, 6, 1, 0xf7}),
          "the question is packed wrong");

    Got got;
    packets::Reader reader;
    const auto read = [&](std::initializer_list<int> list) {
        const std::string s = bytes(list);
        // In a block of its own size, so that a read past the end is one outside of it
        std::unique_ptr<uint8_t[]> copy(new uint8_t[s.size()]);
        memcpy(copy.get(), s.data(), s.size());
        reader.read(copy.get(), s.size(), got);
    };
    read({0x09, 0x90, 60, 100, 0x3f, 0xfe, 0, 0, 0x0c, 0xc0, 5, 0, 0, 0, 0, 0});
    check(got.messages == std::vector<std::string>{bytes({0x90, 60, 100}), bytes({0xfe}), bytes({0xc0, 5})},
          "messages are read wrong");
    got = {};
    read({0x09, 0x80, 60, 100, 0x09, 0x90, 200, 1, 0x09, 60, 1, 1, 0x0f, 0x90, 0, 0, 0x09, 0x90, 60});
    check(got.messages.empty(), "packets that contradict themselves are taken");
    read({0x04, 0xf0, 0x7e, 0x10, 0x04, 6, 2, 0x41, 0x0f, 0xf8, 0, 0, 0x04, 1, 2, 3, 0x04, 4, 5, 6, 0x06, 7, 0xf7, 0});
    check(got.identities.size() == 1 && got.identities[0].size() == 14 && got.messages.size() == 1,
          "an answer is not put together");
    got = {};
    read({0x04, 1, 2, 3, 0x05, 0xf7, 0, 0});  // its begin is missing
    for (int i = 0; i < 1000; i++) read({0x04, i ? 1 : 0xf0, 2, 3});  // and one without an end
    read({0x05, 0xf7, 0, 0});
    read({0x04, 0xf0, 0x7e, 0x10, 0x04, 6, 2, 0x41});  // and one that is too long
    for (int i = 0; i < 1000; i++) read({0x04, 1, 2, 3});
    read({0x05, 0xf7, 0, 0});
    check(got.identities.empty(), "half an answer counts");
    read({0x04, 0xf0, 0x7e, 0x7f, 0x07, 6, 1, 0xf7});
    check(got.identities.size() == 1 && packets::is_question(reinterpret_cast<const uint8_t *>(got.identities[0].data()), 6),
          "our own question is not known again");
    got = {};
    for (int i = 0; i < 200000; i++) read({int(random(256)), int(random(256)), int(random(256)), int(random(256))});
    for (const auto &m : got.messages) {
        bool good = uint8_t(m[0]) >= 0x80 && m.size() <= 3;
        for (size_t i = 1; i < m.size(); i++) good = good && uint8_t(m[i]) < 0x80;
        check(good, "nonsense gets through from random packets");
    }
}

using Bytes = std::vector<uint8_t>;

Bytes join(std::initializer_list<Bytes> parts)
{
    Bytes all = {9, 2, 0, 0, 2, 1, 0, 0x80, 50};
    for (const auto &p : parts) all.insert(all.end(), p.begin(), p.end());
    all[2] = all.size();
    return all;
}

Bytes interface_of(uint8_t number, uint8_t kind, uint8_t sub, uint8_t alternate = 0)
{
    return {9, 4, number, alternate, 2, kind, sub, 0, 0};
}
Bytes header(uint8_t high = 1) { return {7, 0x24, 1, 0, high, 65, 0}; }
Bytes endpoint(uint8_t address, uint8_t packet = 64, uint8_t type = 2) { return {9, 5, address, type, packet, 0, 0, 0, 0}; }
Bytes jacks(uint8_t n)
{
    Bytes d = {uint8_t(4 + n), 0x25, 1, n};
    d.resize(4 + n);
    return d;
}

bool find(const Bytes &b, descriptors::Target &t)
{
    std::unique_ptr<uint8_t[]> copy(new uint8_t[b.size()]);
    std::copy(b.begin(), b.end(), copy.get());
    t = {};
    return descriptors::find(copy.get(), b.size(), t);
}

void test_descriptors()
{
    descriptors::Target t;
    const Bytes plain = join({interface_of(0, 1, 1), interface_of(1, 1, 3), header(), endpoint(0x02), jacks(1), endpoint(0x81), jacks(1)});
    check(find(plain, t) && t.interface == 1 && t.out == 2 && t.in == 0x81 && t.out_packet == 64 && t.cables == 1,
          "a plain piano is not found");
    // The jacks of the way in must not count for the way out
    check(find(join({interface_of(1, 1, 3), header(), endpoint(0x02), jacks(3), endpoint(0x81), jacks(1)}), t) && t.cables == 3,
          "the cables are counted wrong");
    check(find(join({interface_of(0, 1, 3), header(), endpoint(0x81), interface_of(1, 1, 3), header(), endpoint(0x02), endpoint(0x83)}), t) &&
              t.interface == 1 && t.out == 2,
          "of several interfaces not the one that can be sent to is taken");
    check(find(join({interface_of(0, 1, 3), header(), endpoint(0x01), interface_of(1, 1, 3), header(), endpoint(0x02), endpoint(0x83)}), t) &&
              t.interface == 0,
          "of several that can be sent to not the first one is taken");
    check(find(join({interface_of(1, 1, 3), header(2), endpoint(0x02), endpoint(0x81), interface_of(1, 1, 3, 1), header(1), endpoint(0x02), endpoint(0x81)}), t) &&
              t.alternate == 1,
          "the MIDI 2.0 setting is taken");
    check(find(join({interface_of(1, 1, 3), header(), endpoint(0x81)}), t) && !t.out && t.in == 0x81, "a keyboard without a way in is not found");
    check(find(join({interface_of(1, 1, 3), header(), endpoint(0x02)}), t) && t.out == 2 && !t.in, "gear that only takes is not found");
    const Bytes own = join({interface_of(0, 0xff, 3), endpoint(0x02), endpoint(0x81)});
    check(!find(own, t) && descriptors::has_own_kind(own.data(), own.size()), "a maker's own interface is not told apart");
    check(!descriptors::has_own_kind(plain.data(), plain.size()), "a plain piano counts as a maker's own");
    check(!find(join({interface_of(1, 1, 3), header(), endpoint(0x02, 4), endpoint(0x81, 200), endpoint(0x80)}), t), "impossible endpoints are taken");
    for (int i = 0; i < 100000; i++) {
        Bytes b = plain;
        for (uint32_t n = 1 + random(4); n; n--) b[random(b.size())] = random(256);
        b.resize(random(b.size() + 1));
        if (find(b, t)) {
            check(t.cables >= 1 && t.cables <= 16 && (t.in || t.out) && t.out_packet <= 64 && t.in_packet <= 64,
                  "a broken descriptor gives nonsense");
        }
        descriptors::has_own_kind(b.data(), b.size());
    }
}

void test_cables()
{
    Bench b;
    Settings s;
    s.cable = 1;
    b.bridge.use(s, b.now);
    b.bridge.opened(2, b.now);
    Message m;
    const auto all_on = [&](int cable) {
        bool all = true;
        for (int i = 0; i < 1000; i++, b.now += 1000) {
            while (b.bridge.out.next(m, b.now)) all = all && m.cable == cable;
        }
        return all;
    };
    check(all_on(1) && b.bridge.cable() == 1, "not everything goes to the chosen cable");
    b.bridge.note_on(60, 90, b.now);
    b.bridge.out.next(m, b.now);
    s.cable = 0;
    b.bridge.use(s, b.now);
    bool ended = false;
    for (int i = 0; i < 100; i++, b.now += 1000) {
        while (b.bridge.out.next(m, b.now)) ended = ended || (m.data[0] == 0x80 && m.data[1] == 60 && m.cable == 1);
    }
    check(ended, "a note hangs on the cable from before");
    s.cable = 7;
    b.bridge.use(s, b.now);
    b.bridge.note_on(60, 90, b.now);
    check(all_on(0) && b.bridge.cable() == 0, "something goes to a cable that is not there");
}

}  // namespace

int main(int count, char **)  // with any argument without the random part, for run.py --bugs
{
    test_start();
    test_release();
    test_moves();
    test_twice();
    test_full();
    test_panic();
    test_unplug();
    test_hiccup();
    test_modes();
    test_order();
    test_thinning();
    test_wire();
    test_late();
    test_clock_wraps();
    test_realtime();
    test_settings();
    test_volume();
    test_packets();
    test_descriptors();
    test_cables();
    if (count < 2) test_random();
    printf("port, bridge, packets, descriptors: %s\n", g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
