/*
 * engine.cpp
 * Description: one AMY synth with the sounds of sounds.h
 * Status: complete, tested on a PC by tests/
 * Required: AMY (third_party/amy), sounds.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "engine.h"

#include <math.h>
#include <string.h>

#include "sounds.h"
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#ifndef CONFIG_SPIRAM
#define QSID_SMALL_MEMORY
#endif
#endif
#ifdef QSID_SMALL_MEMORY
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_log.h"
#else
#include <stdio.h>
// tests/memory_test.cpp says how much internal memory there is
size_t qsid_free_internal();
size_t qsid_largest_internal();
#endif
#endif

extern "C" {
#include "amy.h"  // last, it defines true and false
}

namespace engine {
namespace {

constexpr int kSynth = 1;
constexpr int kMaxOscs = 512;       // only pointers until a voice uses them
constexpr int kOscBytes = 840;      // the most an oscillator takes without PSRAM, see below
#ifdef QSID_SMALL_MEMORY
// Without PSRAM, as on an ESP32 WROOM, everything shares the 270 KB of internal memory of the chip:
// the stacks, ESP-IDF, the Wi-Fi, the 64 KB that AMY takes at the start whatever plays, and the
// oscillators of the sound. kOscBudget, 42 KB, is the most for those oscillators alone, worked out
// from what was left on paper (README.md, "On an original ESP32"). That this leaves enough for the
// Wi-Fi is not measured yet, so load() also looks at what is free when it loads, see kKeepFree.
// What an oscillator takes on the chip, worked out from AMY's alloc_osc(): 448 bytes of synthinfo
// and 96 of mod_synthinfo, each rounded to 32, and the breakpoints. Those are 16 for most, 672
// bytes in all, and 32 for a partial of the piano, which grows them at its first key: 800 bytes.
// heap_caps_aligned_alloc() adds 4 bytes of header, and up to 32 can be lost to the alignment. So
// 840 is the most for an oscillator, and a voice of the piano 24 * 836 + 708 bytes. FM gets 6
// voices, the piano 2. A voice is more than its oscillators, though: the plucked string has a
// buffer of its own and the drums more breakpoints. So the voices that fit are counted with what
// tests/memory_test.cpp measured for one voice of each sound (voice_bytes, from tools/sizes.txt)
constexpr int kOscBudget = 42 * 1024;
// Not more than 10 voices, even where they would fit
constexpr int kSmallVoices = 10;
// What a sound leaves free in internal memory, for what grows while the board runs: the dynamic
// buffers of the Wi-Fi (up to 32 for sending, 1.6 KB each), lwIP (about 11 KB for each TCP
// connection that is busy, as during an update), the web server with its 4 KB block of an update
// and the text of /api/state, ESP-NOW and mDNS. And one block that large, for a buffer of the
// Wi-Fi and that 4 KB block. Both are a reasoned guess until heap_caps_get_minimum_free_size() is
// read on a board in use
constexpr size_t kKeepFree = 32 * 1024, kKeepLargest = 8 * 1024;
#endif
constexpr float kBendOctaves = 2.0f / 12;
constexpr float kWheelVibrato = 0.04f;  // octaves each way with the wheel all the way up
constexpr float kBrightOctaves = 3.0f;  // controller 74 from the middle to either end

struct Source {  // what was loaded last, for silence()
    const char *patch = nullptr;
    int number = 0, oscs = 0;
    float level = 1;
    int fixed = 0, bytes = 0;  // without PSRAM: what it takes anyway, and for each voice. See size_of()
};

// What a sound takes on a chip without PSRAM: measured for our sounds (sizes.txt, held by
// tests/memory_test.cpp), worked out from the oscillators for one that was not measured
void size_of(const sounds::Sound &s, int &fixed, int &bytes)
{
    fixed = s.voice_bytes ? s.fixed_bytes : 0;
    bytes = s.voice_bytes ? s.voice_bytes : s.oscs * kOscBytes;
}

Source g_source;
int g_sound = -1;
int g_voices = 0;
int g_held_back = 0;  // voices left out at the last load, as the memory was short
bool g_short_of_voices = false;  // the last load got fewer voices from AMY than it asked for

// Where the keyboard's controllers stand. A sound change keeps them
int g_volume = 127, g_expression = 127, g_wheel = 0, g_bright = 64;
bool g_pedal = false;

amy_event event()
{
    amy_event e = amy_default_event();
    e.synth = kSynth;
    return e;
}

#ifdef QSID_SMALL_MEMORY
#ifdef ESP_PLATFORM
size_t free_internal() { return heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
size_t largest_internal() { return heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
void say_short(int wanted, int most, size_t free, size_t largest)
{
    ESP_LOGW("engine", "memory is short: %d of %d voices, %u bytes free, the largest block %u", most, wanted,
             unsigned(free), unsigned(largest));
}
#else
size_t free_internal() { return qsid_free_internal(); }
size_t largest_internal() { return qsid_largest_internal(); }
void say_short(int, int, size_t, size_t) {}
#endif
#endif

// fixed and bytes: what the sound takes without PSRAM anyway and for each voice
int fitting(int oscs, int fixed, int bytes)
{
    // Each voice lies in one half of the oscillators, so the halves are counted apart
    int fit = oscs > 0 ? 2 * (kMaxOscs / 2 / oscs) : 1;
#ifdef QSID_SMALL_MEMORY
    int room = oscs > 0 ? kOscBudget / (oscs * kOscBytes) : 1;
    if (bytes > 0 && (kOscBudget - fixed) / bytes < room) room = (kOscBudget - fixed) / bytes;  // a buffer of its own
    if (fit > room) fit = room > 0 ? room : 1;
    if (fit > kSmallVoices) fit = kSmallVoices;
#else
    (void)fixed, (void)bytes;
#endif
    return fit < kMaxVoices ? fit : kMaxVoices;
}

void send_level()
{
    if (!g_voices) return;
    amy_event e = event();
    const float v = g_volume / 127.0f, x = g_expression / 127.0f;
    e.synth_level = g_source.level * v * v * x * x;
    amy_add_event(&e);
}

void send_vibrato()
{
    if (g_sound < 0 || !g_voices) return;
    const sounds::Sound &s = sounds::kTable[g_sound];
    for (int osc = 0; osc < 16; osc++) {
        if (!(s.vibrato_oscs >> osc & 1)) continue;
        amy_event e = event();
        e.osc = osc;
        e.freq_coefs[COEF_MOD0] = s.vibrato + kWheelVibrato * g_wheel / 127;
        amy_add_event(&e);
    }
}

void send_brightness()
{
    if (g_sound < 0 || !g_voices || !sounds::kTable[g_sound].cutoff) return;
    amy_event e = event();
    e.osc = 0;
    e.filter_freq_coefs[COEF_CONST] =
        sounds::kTable[g_sound].cutoff * powf(2, kBrightOctaves * (g_bright - 64) / 64);
    amy_add_event(&e);
}

bool load(const Source &source, int voices)
{
    amy_event e = event();
    e.num_voices = 0;  // the old sound goes first, so its oscillators are free again
    amy_add_event(&e);
    e = event();  // a stand-in, AMY complains on the console about a patch for nobody
    e.num_voices = 1;
    e.oscs_per_voice = 1;
    amy_add_event(&e);
    char plain[] = "x0,0,0k0h0M0Z";  // effects belong to the sound
    amy_add_message(plain);
    g_voices = 0;
    g_short_of_voices = false;  // also for the returns before AMY is asked
    const uint32_t before = amy_get_oom_count();
    const int fit = fitting(source.oscs, source.fixed, source.bytes);
    if (voices > fit) voices = fit;
    g_held_back = 0;
#ifdef QSID_SMALL_MEMORY
    // The sound from before is gone now (AMY frees the oscillators of a voice it lets go of), so
    // what is free is what the new one may take, less what has to stay free
    amy_settle_deltas();
    const size_t spare = free_internal(), largest = largest_internal();
    const long room = largest < kKeepLargest ? 0 : static_cast<long>(spare) - static_cast<long>(kKeepFree) - source.fixed;
    const int most = room <= 0 ? 0 : static_cast<int>(room / (source.bytes > 0 ? source.bytes : kOscBytes));
    if (most < voices) {
        g_held_back = voices - most;
        say_short(voices, most, spare, largest);
        voices = most;
        if (!voices) return false;
    }
#endif
    e = event();
    e.num_voices = voices;
    if (source.patch)
        patches_store_patch(&e, const_cast<char *>(source.patch));
    else
        e.patch_number = source.number;
    amy_add_event(&e);
    amy_settle_deltas();
    g_voices = instrument_get_num_voices(kSynth, nullptr);  // 0 if AMY refused
    if (amy_get_oom_count() != before) return false;
    // Fewer than asked for, with memory enough: AMY had no voices left to give, see unload()
    g_short_of_voices = g_voices != voices;
    if (g_short_of_voices) return false;
    g_source = source;
    return true;
}

// After a load that failed, AMY's full reset, which frees every oscillator too. Unloading the
// synth would not do: AMY marks the voices of a load as taken before it makes the instrument, and
// when that gets no memory nothing gives them back (patches_load_patch() and
// patches_voices_for_load_synth() in patches.c of AMY 1.2.226, read, not changed). From the sixth
// such load in a row a load got 1 voice and played nothing. load() sends everything a sound needs,
// effects too, so nothing else has to be set again
void unload()
{
    amy_event e = amy_default_event();
    e.reset_osc = RESET_ALL_OSCS;
    amy_add_event(&e);
    amy_settle_deltas();
    g_voices = 0;
}

void send_pedal()
{
    if (!g_voices) return;
    amy_event e = event();
    e.pedal = g_pedal ? 127 : 0;
    amy_add_event(&e);
}

// A sound that was just loaded knows nothing of them. The bend is AMY's own and stays
void send_controllers()
{
    send_level();
    if (g_wheel) send_vibrato();
    if (g_bright != 64) send_brightness();
    if (g_pedal) send_pedal();
}

// Half a sound, with oscillators that got no memory, would play wrong. So a load that fails puts
// back the sound from before, and if that fails too, leaves nothing that plays
bool replace(const Source &source, int voices, int index)
{
    const Source old = g_source;
    const int old_sound = g_sound, old_voices = g_voices, old_held_back = g_held_back;
    g_sound = -1;
    bool loaded = load(source, voices);
    if (!loaded) {
        unload();
        loaded = g_short_of_voices && load(source, voices);  // after the reset AMY has them all again
    }
    if (loaded) {
        g_sound = index;
        send_controllers();
        return true;
    }
    unload();
    if (old_voices && load(old, old_voices)) {
        g_held_back += old_held_back;  // it is asked only for what it had
        g_sound = old_sound;
        send_controllers();
    } else {
        unload();
    }
    return false;
}

// AMY's plucked string is silent below its lowest pitch, so those keys play octaves up
int in_range(int note)
{
    if (g_sound >= 0)
        while (note < sounds::kTable[g_sound].lowest) note += 12;
    return note;
}

}  // namespace

bool start(bool balance)
{
    amy_config_t c = amy_default_config();
    c.audio = AMY_AUDIO_IS_NONE;  // rendering is done outside, so AMY starts no task
    c.midi = AMY_MIDI_IS_NONE;
    c.platform.multicore = 0;
    c.platform.multithread = 0;
    c.features.default_synths = 0;
    c.features.startup_bleep = 0;
    c.features.custom = 0;
    c.max_oscs = kMaxOscs;
    c.max_buses = 1;
    c.max_synths = 4;
    c.max_sequencer_tags = 4;
    c.max_memory_patches = 4;
    c.overload_threshold = 0;  // audio.cpp looks after that
#ifdef CONFIG_SPIRAM
    // As Tulip does it on the same chip: what is large goes to PSRAM, the mixing blocks stay in
    // the internal memory
    c.ram_caps_events = MALLOC_CAP_SPIRAM;
    c.ram_caps_synth = MALLOC_CAP_SPIRAM;
    c.ram_caps_oscs = MALLOC_CAP_SPIRAM;
    c.ram_caps_delay = MALLOC_CAP_SPIRAM;
    c.ram_caps_sample = MALLOC_CAP_SPIRAM;
    c.ram_caps_sysex = MALLOC_CAP_SPIRAM;
    c.ram_caps_block = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    c.ram_caps_fbl = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
#ifdef QSID_OSCS_INTERNAL
    c.ram_caps_oscs = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
#endif
#endif
    amy_start(c);
    // AMY allocates the delay lines of its chorus at the first sound that has one, about 5.2 KB, and
    // frees them only when it stops, not at a reset (config_chorus() and oscs_deinit() in amy.c of
    // AMY 1.2.226, read). So they come here, always, and no load and no guard has to count them
    char chorus_on[] = "k0.01Z", chorus_off[] = "k0Z";
    amy_add_message(chorus_on);
    amy_add_message(chorus_off);
    amy_settle_deltas();
    // Only read when voices are handed out: one to each half in turn
    amy_global.config.platform.multicore = balance;
    return amy_get_oom_count() == 0;
}

bool choose(int index, int voices)
{
    if (index < 0 || index >= sounds::kCount) return false;
    const sounds::Sound &s = sounds::kTable[index];
    if (voices <= 0 || s.voices == 1) voices = s.voices;  // a drum kit is one voice
    Source source = {s.patch, s.amy_patch, s.oscs, s.level};
    size_of(s, source.fixed, source.bytes);
    return replace(source, voices, index);
}

#ifdef QSID_UPSTREAM_SOUNDS
bool choose_amy_patch(int number)
{
    if (number < 0 || number > 256) return false;
    const int oscs = number < 128 ? 6 : number < 256 ? 8 : 25;
    return replace({nullptr, number, oscs, 1.0f, 0, oscs * kOscBytes}, 8, -1);
}
#endif

int chosen() { return g_sound; }
int voices() { return g_voices; }
uint32_t refused() { return amy_get_oom_count(); }
int held_back() { return g_held_back; }

int max_voices()
{
    if (g_sound < 0 || sounds::kTable[g_sound].voices == 1) return g_voices;  // a drum kit is one voice
    int fixed, bytes;
    size_of(sounds::kTable[g_sound], fixed, bytes);
    return fitting(sounds::kTable[g_sound].oscs, fixed, bytes);
}

void note_on(int note, int velocity)
{
    if (note < 1 || note > 127 || velocity < 1 || velocity > 127 || !g_voices) return;
    amy_event e = event();
    e.midi_note = in_range(note);
    e.velocity = velocity / 127.0f;
    amy_add_event(&e);
}

void note_off(int note)
{
    if (note < 1 || note > 127 || !g_voices) return;
    amy_event e = event();
    e.midi_note = in_range(note);
    e.velocity = 0;
    amy_add_event(&e);
}

void bend(int value)
{
    if (value < -8192 || value > 8191) return;
    amy_event e = event();
    e.pitch_bend = kBendOctaves * value / 8192;
    amy_add_event(&e);
}

void controller(int number, int value)
{
    if (value < 0 || value > 127) return;
    switch (number) {
    case 1:
        g_wheel = value;
        send_vibrato();
        break;
    case 7:
        g_volume = value;
        send_level();
        break;
    case 11:
        g_expression = value;
        send_level();
        break;
    case 64:
        g_pedal = value >= 64;
        send_pedal();
        break;
    case 74:
        g_bright = value;
        send_brightness();
        break;
    case 120:
        silence();
        break;
    case 121:
        g_wheel = 0;
        g_expression = 127;
        send_vibrato();
        send_level();
        bend(0);
        controller(64, 0);
        break;
    case 123:
        all_off();
        break;
    }
}

void all_off()
{
    controller(64, 0);
    if (!g_voices) return;
    amy_event e = event();
    e.velocity = 0;  // without a key it means all of them
    amy_add_event(&e);
}

bool silence()
{
    // Loading the sound again is the sure way. AMY's RESET_ALL_NOTES is quicker, but after it the
    // piano and the plucked string stay silent on the voices that were cut off.
    if (!g_voices) return true;
    const int held_back = g_held_back;  // the load asks only for the voices that there are
    if (!load(g_source, g_voices)) {
        unload();  // no half a sound
        g_sound = -1;
        return false;
    }
    g_held_back += held_back;
    send_controllers();
    return true;
}

}  // namespace engine
