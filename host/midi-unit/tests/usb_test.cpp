/*
 * usb_test.cpp
 * Description: the real gear.cpp and usb_gear.cpp against a made-up USB port and a made-up piano
 * Status: complete
 * Required: built and started by run.py, fake_port.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "fake_port.h"

// The tests -------------------------------------------------------------------------------------------

namespace {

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

using usb_gear::State;
State state() { return gear::state().usb.state; }

void calm(FakeDevice &d, const char *what)
{
    gear::release();
    sim::pass(4 * kSecond);
    check(d.piano.rests(), what);
    check(d.piano.nonsense == 0, "a message that is none arrives");
}

std::vector<std::string> g_heard;
void listen()
{
    if (sim::g_locks_held) g_heard.push_back("called with the lock held");
    Played::Message m;
    for (;;) {
        const Played::Next n = gear::next(m);
        if (n == Played::Next::Nothing) return;
        if (n == Played::Next::LetGo) g_heard.push_back("let go");
        else g_heard.emplace_back(reinterpret_cast<const char *>(m.data), 3);
    }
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
    s.volume = 4;
    gear::keep(s);
    check(gear::stored() == s, "the settings are not read as they were written");
    std::string &blob = fake_nvs::kept["set"];
    const std::string good = blob;
    for (size_t i = 0; i < good.size(); i++) {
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
    check(g_heard.size() == 2 && g_heard[1] == "let go", "a key hangs in the band when a keyboard is unplugged");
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
    check(g_heard.size() == 3 && g_heard[0] == std::string("\x90\x3c\x64") && g_heard[1] == std::string("\xb0\x40\x7f"),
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

// Gear that gives back whatever it gets, here even faster than a transfer takes
void test_gives_back(FakeDevice &d)
{
    d.piano = Piano();
    g_heard.clear();
    for (const int64_t delay : {50, 3000, 100000}) {
        unplug();
        sim::pass(kSecond);
        g_heard.clear();
        d.gives_back = delay;
        plug(d);
        sim::pass(kSecond);
        const gear::State before = gear::state();
        for (int i = 0; i < 400; i++) {
            const int key = 30 + random(60);
            gear::note_on(key, 1 + random(127));
            gear::controller(random(2) ? 64 : 74, random(128));
            gear::bend(int(random(16384)) - 8192);
            sim::pass(random(8 * kMs));
            if (random(3)) gear::note_off(key);
            sim::pass(random(8 * kMs));
        }
        gear::panic();
        sim::pass(2 * kSecond);
        check(g_heard.empty(), "what the band plays comes back as if somebody had played it");
        const gear::State s = gear::state();
        check(s.notes_in == before.notes_in && s.others_in == before.others_in, "what comes back counts as played");
        check(s.played.echoes > before.played.echoes + 800, "the made-up gear gives nothing back");
        send(d, {0x09, 0x90, 60, 100});
        sim::pass(20 * kMs);
        check(g_heard.size() == 1, "gear that gives everything back is not heard");
        send(d, {0x08, 0x80, 60, 0});
        sim::pass(20 * kMs);
        check(g_heard.size() == 2, "gear that gives everything back is not heard");
    }
    d.gives_back = 0;
    calm(d, "something hangs after gear that gives back");
}

// The channel and the cable are not to be waited for, see house_task()
// A channel slider on the main board, dragged: one write once it is still, not one for each step
void test_channel_is_kept()
{
    sim::pass(5 * kSecond);
    Settings s = gear::settings();
    const Settings before = s;
    const int commits = fake_nvs::commits;
    for (int c = 1; c <= 10; c++) {
        s.channel = c;
        gear::use(s);
        sim::pass(50 * kMs);
    }
    check(fake_nvs::commits == commits, "every step of a channel slider is written to flash");
    sim::pass(1500 * kMs);
    check(gear::stored().channel == 10 && fake_nvs::commits == commits + 1, "a new channel is not kept once it is still");
    s.cable = 3;
    gear::use(s);
    sim::pass(1500 * kMs);
    check(gear::stored().cable == 3, "a new channel is not kept once it is still");
    gear::use(before);
    sim::pass(5 * kSecond);
}

// A note on a channel that is not kept yet is marked in flash at once, and swept after a power cut
void test_note_is_marked(FakeDevice &d)
{
    if (g_plugged != &d) plug(d);
    sim::pass(5 * kSecond);
    Settings s = gear::settings();
    const Settings before = s;
    s.channel = 5;
    gear::use(s);
    sim::pass(100 * kMs);
    gear::note_on(60, 100);
    sim::pass(100 * kMs);
    check(d.piano.down[5][60] == 1, "it does not play on another channel");
    check(gear::stored().channel != 5 && gear::marked_in_flash()[5], "a note on a new channel is not marked in flash");
    unplug();
    {
        Guard g(gear::g_lock);
        gear::g_bridge = Bridge();
    }
    gear::from_flash();  // the power was off
    sim::pass(300 * kMs);
    // The gear is not there yet, and another channel is kept meanwhile. Then the power goes again
    s.channel = 7;
    gear::use(s);
    sim::pass(1500 * kMs);
    check(gear::stored().channel == 7, "a new channel is not kept once it is still");
    {
        Guard g(gear::g_lock);
        gear::g_bridge = Bridge();
    }
    gear::from_flash();
    sim::pass(300 * kMs);
    plug(d);
    sim::pass(3 * kSecond);
    check(d.piano.rests(), "a note hangs on a channel that was new when the power went");

    // A pedal halfway down holds the sound as well
    s.channel = 9;
    gear::use(s);
    sim::pass(100 * kMs);
    gear::controller(64, 64);
    sim::pass(100 * kMs);
    check(gear::marked_in_flash()[9], "a pedal on a new channel is not marked in flash");
    gear::controller(64, 0);
    gear::use(before);
    sim::pass(5 * kSecond);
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
    gear::pass_on(true);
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
    test_gives_back(piano);
    test_keeping();
    test_channel_is_kept();
    test_note_is_marked(piano);
    if (count < 2) test_random(piano);
    check(sim::g_slept_with_lock == 0, "a task sleeps with the lock held");
    check(g_flashes > 0 && g_green == 255, "the light does not show what goes out");
    printf("USB port and settings: %s\n", g_failed ? "FAILED" : "all passed");
    fflush(stdout);
    _Exit(g_failed != 0);  // the tasks never end
}
