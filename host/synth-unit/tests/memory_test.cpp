/*
 * memory_test.cpp
 * Description: the engine as it is built without PSRAM: how many voices each sound gets, what they
 *              really allocate, that a load without memory leaves a whole sound or none, and that
 *              a load leaves memory to the Wi-Fi
 * Status: complete
 * Required: built and started by run.py, with engine.cpp built for QSID_SMALL_MEMORY and malloc,
 *           calloc, realloc and free wrapped by the linker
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
#include "amy.h"  // last, it defines true and false
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
}

namespace {

// What engine.cpp allows for without PSRAM. If these change there, they change here, with a reason
constexpr int kBudget = 42 * 1024, kMostPerOsc = 840, kMostVoices = 10;
constexpr size_t kKeepFree = 32 * 1024, kKeepLargest = 8 * 1024;

// What the chip says is free, for engine.cpp. Plenty, unless a test says otherwise
size_t g_free = 200 * 1024, g_largest = 100 * 1024;

// Every block that is allocated now, with its size, and their sum as the chip would count it
struct Block {
    void *at;
    size_t size;
};
constexpr size_t kBlocks = 1 << 16;
Block g_blocks[kBlocks];
void *const kGone = reinterpret_cast<void *>(1);
long g_live = 0;  // bytes, as on the chip
long g_raw = 0, g_count = 0;  // as asked for, and how many blocks

// heap_caps_aligned_alloc() of an oscillator: rounded to 32, 4 bytes of header and up to 28 lost to
// the alignment. Every block is counted so, which is too much for the small ones, never too little
long on_chip(size_t size) { return static_cast<long>((size + 31) & ~size_t(31)) + 32; }

// The block of an oscillator holds pointers, which are 8 bytes here and 4 on the chip. Its two
// structs there, read from what xtensa-esp32-elf-gcc of ESP-IDF 5.4.0 makes of amy.h (2026-12-20):
constexpr size_t kChipSynthinfo = 444, kChipModSynthinfo = 84;
constexpr size_t round32(size_t n) { return (n + 31) & ~size_t(31); }

// What the oscillators that are allocated now take on the chip, less what they take here
long chip_less_here()
{
    long d = 0;
    for (int osc = 0; osc < AMY_OSCS; osc++) {
        if (!synth[osc]) continue;
        const size_t points = 8 * (synth[osc]->max_num_breakpoints[0] + synth[osc]->max_num_breakpoints[1]);
        d += on_chip(round32(kChipSynthinfo) + round32(kChipModSynthinfo) + points) -
             on_chip(round32(sizeof(struct synthinfo)) + round32(sizeof(struct mod_synthinfo)) + points);
    }
    return d;
}

size_t slot(const void *p) { return (reinterpret_cast<uintptr_t>(p) >> 4) * 2654435761u % kBlocks; }

void track(void *p, size_t size)
{
    if (!p) return;
    for (size_t i = slot(p), n = 0; n < kBlocks; i = (i + 1) % kBlocks, n++) {
        if (!g_blocks[i].at || g_blocks[i].at == kGone) {
            g_blocks[i] = {p, size};
            g_live += on_chip(size);
            g_raw += static_cast<long>(size);
            g_count++;
            return;
        }
    }
    printf("FAIL memory: too many blocks to count\n");
    exit(1);
}

void untrack(void *p)
{
    if (!p) return;
    for (size_t i = slot(p), n = 0; g_blocks[i].at && n < kBlocks; i = (i + 1) % kBlocks, n++) {
        if (g_blocks[i].at == p) {
            g_live -= on_chip(g_blocks[i].size);
            g_raw -= static_cast<long>(g_blocks[i].size);
            g_count--;
            g_blocks[i].at = kGone;
            return;
        }
    }
}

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

// What a sound holds on the chip once every voice has played: the piano grows its breakpoints at the
// first key
long played_in(int voices)
{
    for (int k = 0; k < voices; k++) engine::note_on(48 + 3 * k, 100);
    peak(0, 0.2f);
    for (int k = 0; k < voices; k++) engine::note_off(48 + 3 * k);
    peak(0, 0.1f);
    return g_live + chip_less_here();
}

void voices()
{
    long most = 0;
    const char *most_of = "";
    for (int i = 0; i < sounds::kCount; i++) {
        const sounds::Sound &s = sounds::kTable[i];
        // Nothing loaded, so that the sound before is not counted: a load that the Wi-Fi leaves no
        // room for unloads and stops there, see room_for_wifi(). A load that AMY gets no memory
        // for would do too, but after about four of them AMY has no voices left to give
        const size_t had = g_free;
        g_free = 0;
        engine::choose(i);
        g_free = had;
        peak(0, 0.1f);
        const long before = g_live + chip_less_here(), raw = g_raw, count = g_count;
        if (!engine::choose(i, engine::kMaxVoices)) {
            fail(s.name, " does not load");
            continue;
        }
        const int v = engine::voices();
        const long real = played_in(v) - before;
        printf("%-20s %2d oscillators, %2d voices, at most %5d bytes for them, %6ld on the chip (%ld asked for in %ld blocks)\n",
               s.name, s.oscs, v, v * s.oscs * kMostPerOsc, real, g_raw - raw, g_count - count);
        if (v > kMostVoices) fail(s.name, " gets more than 10 voices");
        if (v > 1 && v * s.oscs * kMostPerOsc > kBudget) fail(s.name, " gets more voices than fit");
        if (v > 1 && real > kBudget) fail(s.name, " allocates more than the budget");
        if (v < 1) fail(s.name, " gets no voice");
        if (real > most) most = real, most_of = s.name;
    }
    printf("the most a sound allocates: %ld bytes, %s, of %d\n", most, most_of, kBudget);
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

    // Some memory, then none, in the middle of the load that a stop does: at every point of it
    bool partly = false;
    for (int n = 1; n < 400; n++) {
        if (!engine::choose(before)) return fail("Warm Pad does not load", "");
        g_allow = n, g_refuse = 1000000000;
        const bool whole = engine::silence();
        g_allow = -1;
        if (whole) break;  // n allocations are enough for all of it
        partly = true;
        peak(0, 0.3f);
        if (engine::voices() != 0 || peak(57, 0.5f) > -70) {
            printf("FAIL memory: half a sound is left after a stop that ran out of memory after %d allocations\n", n);
            g_failed++;
            break;
        }
    }
    if (!partly) fail("no stop ran out of memory halfway", "");
    if (!engine::choose(next)) fail("a load after a stop without memory fails", "");
}

// Without PSRAM a sound leaves memory to the Wi-Fi: fewer voices, or none
void room_for_wifi()
{
    const int fm = find("FM Brass");
    const size_t voice = sounds::kTable[fm].oscs * kMostPerOsc;
    g_free = kKeepFree + 3 * voice + 100;
    if (!engine::choose(fm, engine::kMaxVoices) || engine::voices() != 3 || engine::held_back() != 3)
        fail("a sound does not take fewer voices when the memory is short", "");
    g_free = kKeepFree + voice - 100;
    if (engine::choose(fm, engine::kMaxVoices) || engine::voices() != 0)
        fail("a sound is loaded without room for the Wi-Fi", "");
    g_free = 200 * 1024, g_largest = kKeepLargest - 1;
    if (engine::choose(fm, engine::kMaxVoices) || engine::voices() != 0)
        fail("a sound is loaded when no large block is left for the Wi-Fi", "");
    g_largest = 100 * 1024;
    if (!engine::choose(fm, engine::kMaxVoices) || engine::voices() != 6 || engine::held_back() != 0)
        fail("a sound does not get its voices back when there is memory again", "");
}

}  // namespace

size_t qsid_free_internal() { return g_free; }
size_t qsid_largest_internal() { return g_largest; }

extern "C" void *__wrap_malloc(size_t n)
{
    void *const p = refused() ? nullptr : __real_malloc(n);
    track(p, n);
    return p;
}
extern "C" void *__wrap_calloc(size_t a, size_t b)
{
    void *const p = refused() ? nullptr : __real_calloc(a, b);
    track(p, a * b);
    return p;
}
extern "C" void *__wrap_realloc(void *p, size_t n)
{
    if (refused()) return nullptr;
    void *const to = __real_realloc(p, n);
    if (to || !n) untrack(p);
    track(to, n);
    return to;
}
extern "C" void __wrap_free(void *p)
{
    untrack(p);
    __real_free(p);
}

int main()
{
    if (!engine::start(true)) return printf("FAIL memory: the engine does not start\n"), 1;
    // Once with memory first: the thread-local variables of AMY get theirs at the first use, and the
    // runtime crashes when it gets none
    engine::choose(0);
    peak(57, 0.1f);
    voices();
    out_of_memory();
    room_for_wifi();
    printf("memory: %s\n", g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
