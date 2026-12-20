/*
 * memory_test.cpp
 * Description: the engine as it is built without PSRAM: how many voices each sound gets, and that a
 *              load without memory leaves a whole sound or none
 * Status: complete
 * Required: built and started by run.py, with engine.cpp built for QSID_SMALL_MEMORY and malloc,
 *           calloc and realloc wrapped by the linker
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "sounds.h"

extern "C" {
int16_t *amy_simple_fill_buffer();
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
}

namespace {

// What engine.cpp allows for without PSRAM. If these change there, they change here, with a reason
constexpr int kBudget = 42 * 1024, kMostPerOsc = 840, kMostVoices = 10;

int g_failed = 0;
long g_allow = -1;  // allocations that still work, -1 for all of them
long g_refuse = 0;  // then this many fail

void fail(const char *what, const char *detail)
{
    printf("FAIL memory: %s%s\n", what, detail);
    g_failed++;
}

bool refused()
{
    if (g_allow < 0) return false;
    if (g_allow > 0) {
        g_allow--;
        return false;
    }
    if (g_refuse > 0) {
        g_refuse--;
        return true;
    }
    g_allow = -1;
    return false;
}

float peak(int note, float seconds)
{
    if (note) engine::note_on(note, 100);
    int top = 0;
    for (int b = 0; b < static_cast<int>(seconds * 44100 / 256); b++) {
        const int16_t *s = amy_simple_fill_buffer();
        for (int i = 0; i < 512; i++) top = abs(s[i]) > top ? abs(s[i]) : top;
    }
    if (note) engine::note_off(note);
    return top ? 20 * log10f(top / 32768.0f) : -120;
}

int find(const char *name)
{
    for (int i = 0; i < sounds::kCount; i++)
        if (!strcmp(sounds::kTable[i].name, name)) return i;
    printf("FAIL memory: no sound %s\n", name);
    exit(1);
}

void voices()
{
    for (int i = 0; i < sounds::kCount; i++) {
        const sounds::Sound &s = sounds::kTable[i];
        if (!engine::choose(i, engine::kMaxVoices)) {
            fail(s.name, " does not load");
            continue;
        }
        const int v = engine::voices();
        printf("%-20s %2d oscillators, %2d voices, at most %5d bytes for them\n", s.name, s.oscs, v,
               v * s.oscs * kMostPerOsc);
        if (v > kMostVoices) fail(s.name, " gets more than 10 voices");
        if (v > 1 && v * s.oscs * kMostPerOsc > kBudget) fail(s.name, " gets more voices than fit");
        if (v < 1) fail(s.name, " gets no voice");
    }
    if (engine::choose(find("Grand Piano"), engine::kMaxVoices), engine::voices() != 2)
        fail("the piano does not get 2 voices", "");
    if (engine::choose(find("FM Brass"), engine::kMaxVoices), engine::voices() != 6)
        fail("FM does not get 6 voices", "");
}

void out_of_memory()
{
    const int before = find("Warm Pad"), next = find("Tine Piano");
    if (!engine::choose(before)) return fail("Warm Pad does not load", "");
    const int had = engine::voices();
    const float plays = peak(57, 0.5f);
    peak(0, 0.5f);

    // Some allocations in, one fails: the new sound may not come half, the old one comes back
    g_allow = 10, g_refuse = 1;
    if (engine::choose(next)) fail("a load that got no memory counts as done", "");
    g_allow = -1;
    if (engine::chosen() != before || engine::voices() != had)
        fail("the sound from before is gone after a load without memory", "");
    if (fabsf(peak(57, 0.5f) - plays) > 3) fail("the sound from before does not play as before", "");
    peak(0, 0.5f);

    // Nothing works: nothing may play, and the next load must work again
    g_allow = 0, g_refuse = 1000000000;
    engine::choose(next);
    if (engine::voices() != 0 || engine::chosen() != -1)
        fail("half a sound is left when no memory is there at all", "");
    peak(0, 0.3f);  // the end of the sound from before, which AMY lets fade
    const float none = peak(57, 0.5f);
    g_allow = -1;
    if (none > -70) fail("a key sounds after a load without memory", "");
    if (!engine::choose(next) || engine::chosen() != next) fail("a load after a lack of memory fails", "");

    g_allow = 0, g_refuse = 1000000000;
    engine::silence();
    peak(0, 0.3f);
    const float after_stop = peak(57, 0.5f);
    g_allow = -1;
    if (engine::voices() != 0 || after_stop > -70) fail("half a sound is left after a stop without memory", "");
}

}  // namespace

extern "C" void *__wrap_malloc(size_t n) { return refused() ? nullptr : __real_malloc(n); }
extern "C" void *__wrap_calloc(size_t a, size_t b) { return refused() ? nullptr : __real_calloc(a, b); }
extern "C" void *__wrap_realloc(void *p, size_t n) { return refused() ? nullptr : __real_realloc(p, n); }

int main()
{
    if (!engine::start(true)) return printf("FAIL memory: the engine does not start\n"), 1;
    voices();
    out_of_memory();
    printf("memory: %s\n", g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
