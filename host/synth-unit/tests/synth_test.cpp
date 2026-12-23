/*
 * synth_test.cpp
 * Description: main/synth.cpp with a stand-in for the engine that only keeps book of the keys: lost
 *              messages, the load test, demos, stop, the way out of an overload, the keys that are
 *              held as the band sees them, and mute
 * Status: complete
 * Required: built and started by run.py, stub/
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>

#include <functional>
#include <set>
#include <string>
#include <vector>

#include "audio.h"
#include "engine.h"
#include "fake_idf.h"
#include "sounds.h"
#include "status_light.h"
#include "synth.h"

namespace {

struct Due {
    uint32_t at;
    std::function<void()> what;
};

uint32_t g_end = 0;
std::vector<Due> g_due;
int g_failed = 0;

void check(bool good, const char *what)
{
    if (good) return;
    printf("FAIL synth: %s\n", what);
    g_failed++;
}

// What the stand-in for the engine knows
std::set<int> g_down, g_by_pedal;  // keys held, keys only the pedal holds
bool g_pedal = false;
int g_controllers[128];
int g_bend = 0, g_sound = -1, g_voices = 0;
int g_restruck = 0, g_silenced = 0, g_errors = 0;
bool g_muted = false, g_loud_load = false, g_quiet = false;
bool g_no_memory = false;  // the engine does not start
int g_held_back = 0;       // voices left out as the memory is short
std::function<void()> g_while_loading;  // once

// What the stand-in for the audio says
int g_holds = 1000;      // more notes than this break up
uint32_t g_average = 0;
std::vector<int> g_steps;  // notes that sounded at each take() of the load test

int sounding() { return static_cast<int>(g_down.size() + g_by_pedal.size()); }

void loaded()
{
    if (!g_muted) g_loud_load = true;
    g_down.clear();
    g_by_pedal.clear();
    if (!g_while_loading) return;
    const auto now = g_while_loading;
    g_while_loading = nullptr;
    now();
}

int played(int note)
{
    while (note < sounds::kTable[g_sound].lowest) note += 12;
    return note;
}

}  // namespace

uint32_t fake::now_ms = 1000;
void (*fake::task)(void *) = nullptr;

void fake::wait(int ms)
{
    for (; ms > 0; ms--) {
        now_ms++;
        for (size_t i = 0; i < g_due.size();) {
            if (g_due[i].at > now_ms) {
                i++;
                continue;
            }
            const auto what = g_due[i].what;
            g_due.erase(g_due.begin() + i);
            what();
        }
        if (now_ms >= g_end) throw Done();
    }
}

namespace audio {
bool start() { return true; }
void volume(int) {}
void mute(bool on) { g_muted = on; }
void quiet(bool on) { g_quiet = on; }
int level() { return 0; }
Stats take()
{
    if (synth::state().testing) g_steps.push_back(sounding());
    Stats s = {};
    s.blocks = 1;
    s.average_us = g_average;
    s.missed = sounding() > g_holds;
    return s;
}
}  // namespace audio

namespace status_light {
void levels(uint8_t, uint8_t, uint8_t) {}
void note() {}
void error(uint32_t) { g_errors++; }
}  // namespace status_light

namespace engine {
uint32_t refused() { return 0; }
int held_back() { return g_held_back; }
bool start(bool)
{
    g_controllers[7] = g_controllers[11] = 127;
    g_controllers[74] = 64;
    return !g_no_memory;
}
bool choose(int index, int voices)
{
    const sounds::Sound &s = sounds::kTable[index];
    g_sound = index;
    g_voices = s.voices == 1 || voices <= 0 ? s.voices : voices;
    loaded();
    return true;
}
int chosen() { return g_sound; }
int voices() { return g_voices; }
int max_voices() { return kMaxVoices; }
void note_on(int note, int)
{
    note = played(note);
    if (g_down.count(note)) g_restruck++;
    g_by_pedal.erase(note);
    g_down.insert(note);
}
void note_off(int note)
{
    note = played(note);
    if (g_down.erase(note) && g_pedal) g_by_pedal.insert(note);
}
void bend(int value) { g_bend = value; }
void controller(int number, int value)
{
    g_controllers[number] = value;
    if (number == 64 && !(g_pedal = value >= 64)) g_by_pedal.clear();
    if (number == 121) g_controllers[1] = 0, g_controllers[11] = 127, g_bend = 0, controller(64, 0);
    if (number == 123) all_off();
    if (number == 120) silence();
}
void all_off()
{
    controller(64, 0);
    g_down.clear();
}
bool silence()
{
    g_silenced++;
    loaded();
    return true;
}
}  // namespace engine

namespace {

constexpr int kQueue = 128;  // as in synth.cpp

// The player task from its start, for ms. The greeting it plays is stopped first
void play(uint32_t ms, std::initializer_list<Due> due)
{
    const uint32_t start = fake::now_ms;
    g_end = start + ms;
    g_due.clear();
    for (const Due &d : due) g_due.push_back({start + d.at, d.what});
    g_steps.clear();
    g_restruck = g_silenced = g_errors = 0;
    synth::stop();
    try {
        fake::task(nullptr);
    } catch (fake::Done &) {
    }
}

void fill(int but)  // the queue, with something that does nothing
{
    for (int i = 0; i < kQueue - but; i++) synth::controller(5, i & 127);
}

void test_lost()
{
    play(1000, {{100, [] {
        g_while_loading = [] {
            fill(1);
            synth::note_on(60, 100);
            synth::note_off(60);
        };
        synth::choose(5);
    }}});
    check(!sounding(), "a key whose key up was lost sounds on");

    play(1000, {{100, [] {
        g_while_loading = [] {
            synth::controller(7, 30), synth::controller(1, 90), synth::sustain(true), synth::bend(8000);
            synth::note_on(60, 100);
            synth::note_off(60);
            synth::note_on(64, 100);
            fill(7);
            synth::release();
        };
        synth::choose(6);
    }}});
    check(!sounding() && !g_pedal && !g_bend, "a lost release of the keyboard leaves something held");
    check(g_controllers[7] == 127 && !g_controllers[1], "a lost release of the keyboard leaves its controllers");

    play(1000, {{100, [] {
        g_while_loading = [] {
            synth::controller(7, 30), synth::bend(8000), synth::sustain(true);
            fill(3);
            synth::sustain(false);
            synth::bend(0);
        };
        synth::choose(7);
    }}});
    check(!g_pedal && !g_bend, "a lost pedal up or bend leaves it where it was");
    check(g_controllers[7] == 30, "a lost message sets the volume controller back");
    synth::release();

    // Again while it cleans up after the first time
    play(1000, {{100, [] {
        g_while_loading = [] {
            g_while_loading = [] {
                fill(0);
                synth::note_on(62, 100);
                synth::note_off(62);
            };
            synth::choose(9);
            fill(2);
            synth::note_on(60, 100);
            synth::note_off(60);
        };
        synth::choose(8);
    }}});
    check(!sounding(), "a key up lost during the cleaning up is forgotten");
    check(g_sound == 9, "a sound change that waited is gone");

    play(400, {{100, [] { synth::note_on(62, 100); }}, {200, [] { check(g_down.count(62), "no key sounds any more"); }},
               {300, [] { synth::note_off(62); }}});
    check(!sounding(), "a key does not end");
}

void test_load()
{
    synth::choose(3);
    play(500000, {{100, [] { synth::controller(7, 30), synth::sustain(true), synth::note_on(60, 100); }},
                  {200, [] { synth::load_test(synth::kAllSounds, engine::kMaxVoices); }},
                  {5000, [] { synth::note_on(60, 100), synth::sustain(false); }},
                  {6000, [] { synth::release(); }},
                  {499000, [] { check(!synth::state().testing, "the load test does not end"); }}});
    check(!g_restruck, "the load test strikes keys that are held");
    check(g_sound == 3 && g_voices == sounds::kTable[3].voices, "the load test does not put the sound back");
    check(!sounding() && !g_pedal, "a pedal up during the load test is lost");
    check(g_controllers[7] == 127, "a release during the load test is lost");
    // take() comes three times a step: before the keys, after the start and at the end
    size_t at = 0;
    bool right = true;
    for (int sound = 0; sound < sounds::kCount; sound++) {
        const int most = sounds::kTable[sound].demo == demo::Style::Drums ? 12 : engine::kMaxVoices;
        for (int n = 1; n <= most; n++, at += 3)
            right = right && at + 2 < g_steps.size() && !g_steps[at] && g_steps[at + 1] == n && g_steps[at + 2] == n;
    }
    check(right, "a step of the load test does not sound as many notes as it says");

    g_holds = 5;
    play(20000, {{100, [] { synth::load_test(0, 32); }}});
    check(g_steps.size() == 6 * 3 + 1, "the load test goes on after it broke up");
    g_holds = 1000;

    // The engine knows that the memory is short only if it is asked for all the voices again
    synth::choose(3);
    g_held_back = 2;
    play(20000, {{100, [] { synth::voices(4); }}, {200, [] { synth::load_test(0, 1); }}});
    check(g_sound == 3 && g_voices == 4 + 2, "after a load test it does not ask for the voices that were left out");
    g_held_back = 0;

    // A row of them that came while a sound was loading: one inside the other would fill the stack
    play(200000, {{100, [] {
        g_while_loading = [] {
            for (int i = 0; i < kQueue; i++) synth::load_test(0, 1);
        };
        synth::choose(5);
    }}});
    check(g_steps.size() == 3 + 1, "load tests that wait run inside one another");

    play(3000, {{100, [] { synth::load_test(synth::kAllSounds, 32); }},
                {2000, [] { check(synth::state().testing, "the load test is over too soon"), synth::stop(); }},
                {2500, [] { check(!synth::state().testing, "stop does not end the load test"); }}});
    check(!sounding(), "stop leaves the keys of the load test");
}

void test_rest()
{
    play(1000, {{100, [] { synth::note_on(60, 100), synth::sustain(true); }}, {500, [] { synth::stop(); }}});
    check(g_silenced == 2 && !sounding(), "stop does not silence a held key");
    synth::release();

    for (int i = 0; i < synth::count(); i++) {
        static int sound;
        static bool heard;
        sound = i, heard = false;
        play(60000, {{100, [] { synth::demo(sound); }},
                     {3000, [] { heard = synth::state().demo; }},
                     {59000, [] { check(!synth::state().demo, "a demo does not end"); }}});
        check(heard && g_sound == i, "a demo does not play");
        check(!sounding(), "a demo leaves a key held");
    }
    play(2000, {{100, [] { synth::demo(0); }}, {1000, [] { synth::note_on(90, 100); }},
                {1100, [] { check(!synth::state().demo && sounding() == 1, "a key does not end the demo"); }},
                {1200, [] { synth::note_off(90); }}});
    check(!sounding(), "a key after a demo does not end");

    play(3000, {{100, [] { synth::note_on(60, 100); }}, {1000, [] { g_average = audio::kBlockUs; }},
                {1600, [] { g_average = 0; }}});
    check(!sounding() && g_errors, "an overload does not let go");

    play(500, {{100, [] {
        synth::note_on(0, 100), synth::note_on(128, 100), synth::note_on(60, 128);
        synth::choose(-1), synth::choose(synth::count()), synth::demo(-1), synth::voices(0), synth::voices(33);
        synth::load_test(-2, 5), synth::load_test(0, 0), synth::load_test(0, 33), synth::bend(8192);
        synth::controller(128, 1), synth::controller(1, 128);
    }}});
    check(!sounding() && g_steps.empty() && !g_bend && !g_controllers[1], "takes something out of range");
    check(!g_loud_load, "loads a sound without muting");

    // Controller 120, all sound off: the engine loads the sound again for it, as for a stop
    play(1000, {{100, [] { synth::note_on(60, 100); }}, {500, [] { synth::controller(120, 0); }}});
    check(g_silenced == 2 && !sounding(), "all sound off from a keyboard leaves a key");
    check(!g_loud_load, "all sound off loads the sound without muting");
    g_loud_load = false;

    // The panic of the main board sends it on all 16 channels. The key behind them must not wait for 16 loads
    static bool heard, gone;
    heard = gone = false;
    play(2000, {{90, [] { synth::note_on(64, 100); }},
                {100, [] {
                    for (int i = 0; i < 16; i++) synth::controller(120, 0);
                    synth::note_on(60, 100);
                }},
                {160, [] { heard = g_down.count(60) && !g_down.count(64) && !g_muted; }},
                {1000, [] { synth::controller(120, 0); }},
                {1060, [] { gone = !sounding(); }}});
    check(heard, "a key right after all sound off on 16 channels comes late");
    check(gone && g_silenced == 3, "all sound off does not silence a key struck after the one before");
    // A key that was let go may still fade
    play(1000, {{100, [] { synth::note_on(60, 100), synth::note_off(60); }}, {200, [] { synth::controller(120, 0); }}});
    check(g_silenced == 2, "all sound off leaves a sound that fades");
}

// What the band asks: is a key held here, and mute
void test_held()
{
    static int seen[8];
    play(1000, {{100, [] { synth::note_on(60, 100), synth::note_on(62, 90), synth::sustain(true); }},
                {200, [] { seen[0] = synth::state().held; }},
                {300, [] { synth::note_off(60); }},
                {400, [] { seen[1] = synth::state().held; }},
                {500, [] { synth::controller(123, 0); }},
                {600, [] { seen[2] = synth::state().held; }},
                {700, [] { synth::note_on(64, 100), synth::sustain(true), synth::release(); }},
                {800, [] { seen[3] = synth::state().held; }},
                {850, [] { synth::note_on(65, 100); }},
                {900, [] { synth::stop(); }},
                {990, [] { seen[4] = synth::state().held; }}});  // a stop takes 35 ms, for the fade
    check(seen[0] == 3 && seen[1] == 2, "a key that is held is not counted");
    check(!seen[2] && !seen[3] && !seen[4], "a key that was let go counts as held");
    play(5000, {{100, [] { synth::demo(0); }}, {3000, [] { seen[5] = synth::state().held; }}});
    check(!seen[5], "the keys of a demo count as held");

    synth::volume(40);
    synth::mute(true);
    check(synth::state().muted && g_quiet && synth::state().volume == 40, "mute does not mute, or moves the volume");
    synth::mute(false);
    check(!synth::state().muted && !g_quiet, "mute does not end");
}

}  // namespace

int main()
{
    g_no_memory = true;
    check(!synth::start() && synth::state().sound < 0, "names a sound when it did not start");
    g_no_memory = false;
    if (!synth::start()) return printf("FAIL synth: does not start\n"), 1;
    g_loud_load = false;  // the first sound, nothing plays yet
    test_lost();
    test_load();
    test_rest();
    test_held();
    printf("synth.cpp: %s\n", g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
