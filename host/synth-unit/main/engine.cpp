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

extern "C" {
#include "amy.h"  // last, it defines true and false
}

namespace engine {
namespace {

constexpr int kSynth = 1;
constexpr int kMaxOscs = 512;       // only pointers until a voice uses them
#ifdef QSID_SMALL_MEMORY
// Without PSRAM, as on an ESP32 WROOM, the oscillators share the 270 KB of the chip with the stacks
// and the Wi-Fi. They get this much, on top of the 64 KB that AMY takes anyway. That leaves some
// 64 KB for the Wi-Fi, beside the 100 KB of stacks, see README.md. What an oscillator takes on the
// chip, worked out from AMY's alloc_osc(): 448 bytes of synthinfo and 96 of mod_synthinfo, each
// rounded to 32, and the breakpoints. Those are 16 for most, 672 bytes in all, and 32 for a partial
// of the piano, which grows them at its first key: 800 bytes. heap_caps_aligned_alloc() adds 4
// bytes of header, and up to 32 can be lost to the alignment. So 840 is the most, and a voice of
// the piano 24 * 836 + 708 bytes. FM gets 6 voices, the piano 2. tests/memory_test.cpp holds these
constexpr int kOscBudget = 42 * 1024, kOscBytes = 840;
// The plucked string has one oscillator and a buffer of 3212 bytes for each voice: 10 take 39.6 KB
constexpr int kSmallVoices = 10;
#endif
constexpr float kBendOctaves = 2.0f / 12;
constexpr float kWheelVibrato = 0.04f;  // octaves each way with the wheel all the way up
constexpr float kBrightOctaves = 3.0f;  // controller 74 from the middle to either end

struct Source {  // what was loaded last, for silence()
    const char *patch = nullptr;
    int number = 0, oscs = 0;
    float level = 1;
};

Source g_source;
int g_sound = -1;
int g_voices = 0;

// Where the keyboard's controllers stand. A sound change keeps them
int g_volume = 127, g_expression = 127, g_wheel = 0, g_bright = 64;
bool g_pedal = false;

amy_event event()
{
    amy_event e = amy_default_event();
    e.synth = kSynth;
    return e;
}

int fitting(int oscs)
{
    // Each voice lies in one half of the oscillators, so the halves are counted apart
    int fit = oscs > 0 ? 2 * (kMaxOscs / 2 / oscs) : 1;
#ifdef QSID_SMALL_MEMORY
    const int room = oscs > 0 ? kOscBudget / (oscs * kOscBytes) : 1;
    if (fit > room) fit = room > 0 ? room : 1;
    if (fit > kSmallVoices) fit = kSmallVoices;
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
    const uint32_t before = amy_get_oom_count();
    const int fit = fitting(source.oscs);
    if (voices > fit) voices = fit;
    e = event();
    e.num_voices = voices;
    if (source.patch)
        patches_store_patch(&e, const_cast<char *>(source.patch));
    else
        e.patch_number = source.number;
    amy_add_event(&e);
    amy_settle_deltas();
    g_voices = instrument_get_num_voices(kSynth, nullptr);  // 0 if AMY refused
    if (!g_voices || amy_get_oom_count() != before) return false;
    g_source = source;
    return true;
}

void unload()
{
    amy_event e = event();
    e.num_voices = 0;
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
    const int old_sound = g_sound, old_voices = g_voices;
    g_sound = -1;
    if (load(source, voices)) {
        g_sound = index;
        send_controllers();
        return true;
    }
    unload();
    if (old_voices && load(old, old_voices)) {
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
    // Only read when voices are handed out: one to each half in turn
    amy_global.config.platform.multicore = balance;
    return amy_get_oom_count() == 0;
}

bool choose(int index, int voices)
{
    if (index < 0 || index >= sounds::kCount) return false;
    const sounds::Sound &s = sounds::kTable[index];
    if (voices <= 0 || s.voices == 1) voices = s.voices;  // a drum kit is one voice
    return replace({s.patch, s.amy_patch, s.oscs, s.level}, voices, index);
}

#ifdef QSID_UPSTREAM_SOUNDS
bool choose_amy_patch(int number)
{
    if (number < 0 || number > 256) return false;
    const int oscs = number < 128 ? 6 : number < 256 ? 8 : 25;
    return replace({nullptr, number, oscs, 1.0f}, 8, -1);
}
#endif

int chosen() { return g_sound; }
int voices() { return g_voices; }
uint32_t refused() { return amy_get_oom_count(); }

int max_voices() { return g_sound < 0 || g_voices == 1 ? g_voices : fitting(sounds::kTable[g_sound].oscs); }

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
    if (!load(g_source, g_voices)) {
        unload();  // no half a sound
        g_sound = -1;
        return false;
    }
    send_controllers();
    return true;
}

}  // namespace engine
