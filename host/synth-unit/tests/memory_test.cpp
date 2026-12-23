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

#include <initializer_list>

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
long g_asked = 0;  // how often engine.cpp looked at what is free: once for each load
long g_rich = -1;  // so many looks see g_free, those after it nothing. -1 for all of them

// Every block that is allocated now, with its size, and their sum as the chip would count it
struct Block {
    void *at;
    size_t size;
};
constexpr size_t kBlocks = 1 << 16;
Block g_blocks[kBlocks];
void *const kGone = reinterpret_cast<void *>(1);
long g_live = 0;  // bytes, as on the chip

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
            g_blocks[i].at = kGone;
            return;
        }
    }
}

// What a block that is allocated now takes on the chip, 0 if it is not one
long tracked(const void *p)
{
    if (!p) return 0;
    for (size_t i = slot(p), n = 0; g_blocks[i].at && n < kBlocks; i = (i + 1) % kBlocks, n++)
        if (g_blocks[i].at == p) return on_chip(g_blocks[i].size);
    return 0;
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

// Nothing loaded, so that the sound before is not counted: a load that the Wi-Fi leaves no room for
// unloads and stops there, see room_for_wifi()
void empty(int sound)
{
    const size_t had = g_free;
    g_free = 0;
    engine::choose(sound);
    g_free = had;
    peak(0, 0.1f);
}

// A sound with so many voices, from nothing: what it takes on the chip once all have played, or -1
long cost(int sound, int asked)
{
    empty(sound);
    const long before = g_live + chip_less_here();
    if (!engine::choose(sound, asked)) return -1;
    return played_in(engine::voices()) - before;
}

void voices()
{
    long most = 0;
    const char *most_of = "";
    for (int i = 0; i < sounds::kCount; i++) {
        const sounds::Sound &s = sounds::kTable[i];
        // What sizes.txt and the table are to hold: a part that comes with the sound, and one for
        // each voice. Each number of voices has to stay within them
        const long one = cost(i, 1);
        const long real = cost(i, engine::kMaxVoices);
        if (real < 0 || one < 0) {
            fail(s.name, " does not load");
            continue;
        }
        const int v = engine::voices();
        const long each = v > 1 ? (real - one + v - 2) / (v - 1) : one;
        printf("voice-bytes\t%ld\t%ld\t%s\n", one > each ? one - each : 0, each, s.name);
        for (int n = 1; n <= v; n++) {
            const long takes = n == 1 ? one : n == v ? real : cost(i, n);
            // With a margin of 1 % at least: AMY may take a little more on the chip than here
            if (takes + takes / 100 > s.fixed_bytes + n * s.voice_bytes) {
                printf("FAIL memory: %s takes %ld bytes with %d voices, the table says %d, which leaves no margin. "
                       "Run run.py --sizes, then tools/gen_sounds.py\n", s.name, takes, n, s.fixed_bytes + n * s.voice_bytes);
                g_failed++;
                break;
            }
        }
        printf("%-20s %2d oscillators, %2d voices, at most %5d bytes for them, %6ld on the chip, %5ld for one\n",
               s.name, s.oscs, v, s.fixed_bytes + v * s.voice_bytes, real, one);
        if (v > kMostVoices) fail(s.name, " gets more than 10 voices");
        if (v > 1 && v * s.oscs * kMostPerOsc > kBudget) fail(s.name, " gets more voices than fit");
        if (v > 1 && s.fixed_bytes + v * s.voice_bytes > kBudget) fail(s.name, " gets more voices than fit");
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

// What a sound holds may grow with the keys it gets: the piano sets the breakpoints of a key from
// its pitch and velocity. Every key from 21 to 108, softly, half and hard, all voices at once, must
// stay within the table
void grows()
{
    for (int i = 0; i < sounds::kCount; i++) {
        const sounds::Sound &s = sounds::kTable[i];
        empty(i);
        const long before = g_live + chip_less_here();
        if (!engine::choose(i, engine::kMaxVoices)) continue;  // voices() says so
        const int v = engine::voices();
        long top = 0;
        for (const int velocity : {1, 64, 127}) {
            for (int low = 21; low <= 108; low += v) {
                for (int k = 0; k < v && low + k <= 108; k++) engine::note_on(low + k, velocity);
                peak(0, 0.05f);
                const long now = g_live + chip_less_here() - before;
                top = now > top ? now : top;
                for (int k = 0; k < v && low + k <= 108; k++) engine::note_off(low + k);
            }
        }
        peak(0, 0.3f);
        const long held = g_live + chip_less_here() - before;
        top = held > top ? held : top;
        printf("%-20s holds at most %6ld bytes over all keys, the table says %d\n", s.name, top,
               s.fixed_bytes + v * s.voice_bytes);
        if (top > s.fixed_bytes + v * s.voice_bytes) {
            printf("FAIL memory: %s holds %ld bytes after keys of every pitch and velocity, the table says %d\n",
                   s.name, top, s.fixed_bytes + v * s.voice_bytes);
            g_failed++;
        }
    }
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

    // Many loads in a row that get no memory at all, and stops too. AMY 1.2.226 kept the voices of
    // each marked as taken (the instrument it could not make never gives them back), and from the
    // sixth on a load got 1 voice and played nothing, also with memory again
    const int fm = find("FM Brass");
    for (int k = 0; k < 12; k++) {
        g_allow = 0, g_refuse = 1000000000;
        if (k % 3 == 2) engine::silence();
        else engine::choose(k % 2 ? before : fm, engine::kMaxVoices);
        g_allow = -1;
    }
    for (const int sound : {fm, before, find("Grand Piano")}) {
        const bool loaded = engine::choose(sound, engine::kMaxVoices);
        const int wanted = sound == fm ? 6 : sound == before ? 10 : 2;
        if (!loaded || engine::voices() != wanted || peak(57, 0.3f) < -60) {
            printf("FAIL memory: %s gets %d voices after 12 loads without memory, or is silent\n", sounds::kTable[sound].name,
                   engine::voices());
            g_failed++;
        }
        peak(0, 0.3f);
    }
    // And partly: one allocation fails, many times over
    for (int k = 0; k < 12; k++) {
        g_allow = 5 + 7 * k, g_refuse = 1;
        engine::choose(k % 2 ? before : fm, engine::kMaxVoices);
        g_allow = -1;
    }
    if (!engine::choose(fm, engine::kMaxVoices) || engine::voices() != 6 || peak(57, 0.3f) < -60)
        fail("FM Brass is short of voices or silent after loads that lost an allocation", "");
    peak(0, 0.3f);
    // AMY has fewer voices left than asked for, here because other synths took them: the load
    // starts AMY afresh and gets them all. A synth takes at most 32 voices, so two others take all
    // that are free, and only the 6 of FM Brass come free for the 10 of the pad
    int take = static_cast<int>(amy_global.config.max_voices) - engine::voices();
    for (const int other : {2, 3}) {
        amy_event e = amy_default_event();
        e.synth = static_cast<uint8_t>(other);
        e.num_voices = static_cast<uint16_t>(take > 32 ? 32 : take);
        e.oscs_per_voice = 1;
        amy_add_event(&e);
        amy_settle_deltas();
        take -= instrument_get_num_voices(other, nullptr);
    }
    if (take != 0) fail("the test does not take AMY's voices with two other synths", "");
    if (!engine::choose(before, engine::kMaxVoices) || engine::chosen() != before || engine::voices() != 10 ||
        peak(57, 0.3f) < -60)
        fail("a load gets fewer voices than asked for when AMY has no more", "");
    peak(0, 0.3f);
    // The same shortfall, and then no room for the second try nor for the sound from before. The
    // load after it, which finds no room either, is tried once and not again for that shortfall
    engine::choose(fm, engine::kMaxVoices);
    take = static_cast<int>(amy_global.config.max_voices) - engine::voices();
    for (const int other : {2, 3}) {
        amy_event e = amy_default_event();
        e.synth = static_cast<uint8_t>(other);
        e.num_voices = static_cast<uint16_t>(take > 32 ? 32 : take);
        e.oscs_per_voice = 1;
        amy_add_event(&e);
        amy_settle_deltas();
        take -= instrument_get_num_voices(other, nullptr);
    }
    g_rich = 1;
    if (engine::choose(before, engine::kMaxVoices) || engine::voices() != 0)
        fail("a load without room for its second try counts as done", "");
    g_rich = -1;
    const size_t plenty = g_free;
    g_free = 0, g_asked = 0;
    engine::choose(fm, engine::kMaxVoices);
    g_free = plenty;
    if (g_asked != 1) printf("FAIL memory: a load without room is tried %ld times, for a shortfall of the load before\n", g_asked), g_failed++;
    if (!engine::choose(fm, engine::kMaxVoices) || engine::voices() != 6) fail("FM Brass does not load afterwards", "");
}

// Without PSRAM a sound leaves memory to the Wi-Fi: fewer voices, or none. Every sound, with room
// for one voice, for all of them, and for a little less than that
void room_for_wifi()
{
    for (int i = 0; i < sounds::kCount; i++) {
        const sounds::Sound &s = sounds::kTable[i];
        const long full = cost(i, engine::kMaxVoices);
        const int most = engine::voices();
        if (full < 0) continue;  // voices() says so
        for (const int n : {1, most}) {
            // less 1: room for n voices but not for the fixed part, less 2: half a voice short
            for (const int less : {0, 1, 2}) {
                g_free = kKeepFree + n * s.voice_bytes + 16 + (less == 1 ? 0 : s.fixed_bytes) -
                         (less == 2 ? s.voice_bytes / 2 + 16 : 0);
                const int expect = n - ((less == 2 || (less == 1 && s.fixed_bytes > 16)) ? 1 : 0);
                const long used = cost(i, engine::kMaxVoices);
                const int got = used < 0 ? 0 : engine::voices();
                const long left = static_cast<long>(g_free) - (used < 0 ? 0 : used);
                g_free = 200 * 1024;
                if (got != expect) {
                    printf("FAIL memory: %s gets %d voices with room for %d%s\n", s.name, got, n,
                           less == 1 ? " without the fixed part" : less == 2 ? " and a half less" : "");
                    g_failed++;
                }
                if (left < static_cast<long>(kKeepFree)) {
                    printf("FAIL memory: %s leaves %ld bytes to the Wi-Fi, not %zu\n", s.name, left, kKeepFree);
                    g_failed++;
                }
            }
        }
    }

    const int fm = find("FM Brass");
    const size_t voice = sounds::kTable[fm].voice_bytes;
    g_free = kKeepFree + sounds::kTable[fm].fixed_bytes + 3 * voice + 100;
    if (!engine::choose(fm, engine::kMaxVoices) || engine::voices() != 3 || engine::held_back() != 3)
        fail("a sound does not take fewer voices when the memory is short", "");
    g_free = kKeepFree + sounds::kTable[fm].fixed_bytes + voice - 100;
    if (engine::choose(fm, engine::kMaxVoices) || engine::voices() != 0)
        fail("a sound is loaded without room for the Wi-Fi", "");
    g_free = 200 * 1024, g_largest = kKeepLargest - 1;
    if (engine::choose(fm, engine::kMaxVoices) || engine::voices() != 0)
        fail("a sound is loaded when no large block is left for the Wi-Fi", "");
    g_largest = 100 * 1024;
    if (!engine::choose(fm, engine::kMaxVoices) || engine::voices() != 6 || engine::held_back() != 0)
        fail("a sound does not get its voices back when there is memory again", "");

    // The page says how many voices fit
    if (!engine::choose(fm, 1) || engine::voices() != 1 || engine::max_voices() != 6)
        fail("a sound with one voice says that no more fit", "");

    // And that the memory was short, until a sound gets all it asks for
    g_free = kKeepFree + sounds::kTable[fm].fixed_bytes + 3 * voice + 100;
    engine::choose(fm, engine::kMaxVoices);
    if (!engine::silence() || engine::voices() != 3 || engine::held_back() != 3)
        fail("after a stop it no longer says that the memory was short", "");
    if (engine::choose(find("Grand Piano")) || engine::chosen() != fm || engine::voices() != 3 || engine::held_back() != 3)
        fail("after a sound that did not load it no longer says that the memory was short", "");
    g_free = 200 * 1024;
    if (!engine::choose(fm, engine::kMaxVoices) || engine::held_back() != 0)
        fail("it says that the memory is short when it is not", "");
}

}  // namespace

size_t qsid_free_internal()
{
    g_asked++;
    if (g_rich == 0) return 0;
    if (g_rich > 0) g_rich--;
    return g_free;
}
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
    // The delay lines of the chorus come with the start, so that the first sound with a chorus is
    // not charged for them
    long chorus = tracked(amy_global.bus[0]->chorus.delay_mod);
    for (int c = 0; c < AMY_NCHANS; c++) chorus += tracked(amy_global.bus[0]->chorus.chorus_delay_lines[c]);
    if (!amy_global.bus[0]->chorus.chorus_delay_lines[0] || !amy_global.bus[0]->chorus.delay_mod)
        fail("the chorus has no delay lines after the start", "");
    // Once with memory first: the thread-local variables of AMY get theirs at the first use, and the
    // runtime crashes when it gets none. With a sound without a chorus, so that the sizes are
    // measured from a start without one
    engine::choose(find("FM Bass"));
    if (!amy_global.bus[0]->chorus.chorus_delay_lines[0]) fail("the chorus loses its delay lines at a load", "");
    printf("the delay lines of the chorus take %ld bytes, from the start\n", chorus);
    peak(57, 0.1f);
    voices();
    grows();
    out_of_memory();
    room_for_wifi();
    printf("memory: %s\n", g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
