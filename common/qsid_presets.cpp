/*
 * File: qsid_presets.cpp
 * Description: The factory sounds. All of it is constant data in flash.
 *   Cutoff values are set for the 8580 filter, which is what the keyboard uses
 *   unless the user picks the 6581. On a 6581 they come out darker.
 *   The keys in the comments are MIDI notes, 60 is middle C. They are the range
 *   in which a sound comes closest to the instrument, all keys play.
 * Status: complete, levels evened out by measurement, still to be tuned by ear
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "qsid_presets.h"

namespace qsid {

namespace {

// Routing bits for osc().
constexpr uint8_t kDry = 0;
constexpr uint8_t kFilt = 1;
constexpr uint8_t kRing = 2;
constexpr uint8_t kSync = 4;

struct Adsr {
  uint8_t a, d, s, r;
};

constexpr Oscillator osc(uint8_t wave, Adsr env, uint8_t routing = kDry,
                         int semitones = 0, int cents = 0,
                         uint16_t pulse_width = 2048, uint8_t pwm_depth = 0,
                         uint8_t pwm_rate = 10) {
  Oscillator o{};
  o.wave = wave;
  o.ring = (routing & kRing) != 0 ? 1 : 0;
  o.sync = (routing & kSync) != 0 ? 1 : 0;
  o.filter = (routing & kFilt) != 0 ? 1 : 0;
  o.pulse_width = pulse_width;
  o.attack = env.a;
  o.decay = env.d;
  o.sustain = env.s;
  o.release = env.r;
  o.semitones = static_cast<int8_t>(semitones);
  o.cents = static_cast<int8_t>(cents);
  o.pwm_depth = pwm_depth;
  o.pwm_rate = pwm_rate;
  return o;
}

struct FilterSet {
  uint8_t mode;
  uint16_t cutoff;
  uint8_t resonance;
  int16_t amount;
  Adsr env;
  uint8_t key_track;
  uint8_t lfo_depth;
  uint8_t lfo_rate;
};
// All three outputs together: what goes in comes out, with a peak at the cutoff.
// That is how a body or a throat colours a sound, and unlike the low pass it
// leaves high notes alone on a 6581, whose filter stays near 220 Hz up to a
// cutoff value of about 400.
constexpr uint8_t kPeak = FILTER_LOW | FILTER_BAND | FILTER_HIGH;

constexpr FilterSet kNoFilter = {FILTER_LOW, 1024, 0, 0, {0, 9, 0, 6}, 0, 0, 10};

struct Motion {
  uint8_t vib_depth;
  uint8_t vib_rate;
  uint8_t vib_delay;
  uint8_t glide;
  uint8_t arp;
  uint8_t arp_rate;
};
constexpr Motion kStill = {0, 55, 0, 0, ARP_OFF, 25};

struct Steps {
  uint8_t count;
  uint8_t ms;
  AttackStep step[kAttackSteps];
};
constexpr Steps kNoSteps = {0, 20, {}};

template <size_t N>
constexpr Instrument stack(const char (&name)[N], uint8_t mode, Oscillator o1,
                           Oscillator o2, Oscillator o3, FilterSet f = kNoFilter,
                           Motion m = kStill, Steps t = kNoSteps) {
  static_assert(N <= kNameSize, "preset name is too long");
  Instrument i{};
  i.format = kInstrumentFormat;
  for (size_t k = 0; k < N; k++) i.name[k] = name[k];
  i.mode = mode;
  i.osc[0] = o1;
  i.osc[1] = o2;
  i.osc[2] = o3;
  i.cutoff = f.cutoff;
  i.resonance = f.resonance;
  i.filter_mode = f.mode;
  i.filter_attack = f.env.a;
  i.filter_decay = f.env.d;
  i.filter_sustain = f.env.s;
  i.filter_release = f.env.r;
  i.filter_amount = f.amount;
  i.filter_lfo_depth = f.lfo_depth;
  i.filter_lfo_rate = f.lfo_rate;
  i.key_track = f.key_track;
  i.vibrato_depth = m.vib_depth;
  i.vibrato_rate = m.vib_rate;
  i.vibrato_delay = m.vib_delay;
  i.glide = m.glide;
  i.arp_pattern = m.arp;
  i.arp_rate = m.arp_rate;
  i.attack_steps = t.count;
  i.attack_step_ms = t.ms;
  for (size_t k = 0; k < kAttackSteps; k++) i.steps[k] = t.step[k];
  return i;
}

// Oscillators 2 and 3 are not heard in poly mode. They get a detuned copy, so
// switching the sound to a stack in the editor gives a usable start.
template <size_t N>
constexpr Instrument poly(const char (&name)[N], Oscillator o,
                          FilterSet f = kNoFilter, Motion m = kStill,
                          Steps t = kNoSteps) {
  Oscillator up = o;
  Oscillator down = o;
  up.cents = 8;
  down.cents = -8;
  return stack(name, MODE_POLY, o, up, down, f, m, t);
}

constexpr Oscillator kUnused = osc(WAVE_SILENT, {0, 0, 0, 0});

// How much a soft key takes away, in percent. Brightness moves the cutoff, so it
// is for sounds with a low pass: a peak that stands for a body has to stay put.
constexpr Instrument touch(uint8_t loudness, uint8_t brightness, Instrument i) {
  i.velocity_loudness = loudness;
  i.velocity_brightness = brightness;
  return i;
}

constexpr Preset kPresets[] = {
    // ---- Pianos ----
    // Keys 21 to 108.
    {"Pianos", touch(75, 45,
     poly("Piano", osc(WAVE_PULSE, {0, 10, 0, 6}, kFilt, 0, 0, 1200, 8, 4),
          {FILTER_LOW, 320, 2, 900, {0, 9, 2, 6}, 45, 0, 10}))},
    // Keys 36 to 96.
    {"Pianos", touch(70, 0,
     poly("Bright Piano", osc(WAVE_PULSE, {0, 10, 0, 5}, kDry, 0, 0, 700, 6, 3),
          kNoFilter, kStill, {1, 8, {{WAVE_SAW, 12}}}))},
    // Keys 36 to 84. Two strings that are a quarter of a semitone apart.
    {"Pianos", touch(65, 0,
     stack("Honky-Tonk", MODE_STACK2,
           osc(WAVE_PULSE, {0, 10, 0, 5}, kDry, 0, -13, 900),
           osc(WAVE_SAW, {0, 10, 0, 5}, kDry, 0, 13),
           osc(WAVE_PULSE, {0, 9, 0, 5}, kDry, 12, 4, 1500), kNoFilter, kStill,
           {1, 7, {{WAVE_NOISE, 24}}}))},
    // Keys 40 to 88.
    {"Pianos", touch(70, 0,
     poly("E-Piano", osc(WAVE_TRIANGLE, {0, 10, 3, 7}), kNoFilter,
          {5, 48, 40, 0, ARP_OFF, 25},
          {3, 8, {{WAVE_PULSE, 24}, {WAVE_TRIANGLE, 36}, {WAVE_TRIANGLE, 24}}}))},
    // Keys 33 to 84. The bark when struck and the tremolo are both the filter.
    {"Pianos", touch(65, 25,
     poly("Reed E-Piano", osc(WAVE_SAW, {0, 10, 6, 5}, kFilt),
          {FILTER_LOW, 170, 5, 430, {0, 7, 0, 5}, 60, 5, 55}))},
    // Keys 36 to 84.
    {"Pianos", touch(60, 35,
     poly("Clav", osc(WAVE_PULSE, {0, 9, 0, 2}, kFilt, 0, 0, 480),
          {FILTER_LOW | FILTER_BAND, 500, 9, 700, {0, 7, 0, 3}, 40, 0, 10}))},
    // Keys 29 to 89.
    {"Pianos", poly("Harpsichord", osc(WAVE_PULSE, {0, 10, 0, 4}, kDry, 0, 0, 280),
                    kNoFilter, kStill, {2, 8, {{WAVE_SAW, 24}, {WAVE_PULSE, 12}}})},

    // ---- Organs ----
    // Keys 36 to 96.
    {"Organs", poly("Organ", osc(WAVE_PULSE, {1, 0, 12, 2}, kFilt),
                    {FILTER_LOW, 420, 0, 0, {0, 9, 0, 6}, 60, 0, 10},
                    {7, 62, 0, 0, ARP_OFF, 25}, {1, 6, {{WAVE_PULSE, 19}}})},
    // Keys 36 to 84.
    {"Organs", stack("Drawbars", MODE_STACK3, osc(WAVE_TRIANGLE, {1, 0, 11, 2}),
                     osc(WAVE_TRIANGLE, {1, 0, 11, 2}, kDry, 12),
                     osc(WAVE_PULSE, {1, 0, 7, 2}, kDry, 19, 2), kNoFilter,
                     {6, 65, 0, 0, ARP_OFF, 25})},
    // Keys 48 to 84. 16', 8' and 5 1/3'. The first voice starts with the
    // percussion, two octaves up.
    {"Organs", stack("Jazz Organ", MODE_STACK3, osc(WAVE_TRIANGLE, {0, 0, 12, 1}, kDry, -12),
                     osc(WAVE_TRIANGLE, {0, 0, 12, 1}),
                     osc(WAVE_TRIANGLE, {0, 0, 12, 1}, kDry, 7, 2), kNoFilter,
                     {9, 67, 10, 0, ARP_OFF, 25},
                     {3, 45, {{WAVE_TRIANGLE, 36}, {WAVE_TRIANGLE, 36}, {WAVE_TRIANGLE, 36}}})},
    // Keys 48 to 96. Thin and nasal, with a fast vibrato.
    {"Organs", poly("Combo Organ", osc(WAVE_PULSE, {0, 0, 15, 0}, kFilt, 0, 0, 1000),
                    {FILTER_BAND | FILTER_HIGH, 120, 2, 0, {0, 9, 0, 6}, 90, 0, 10},
                    {20, 68, 0, 0, ARP_OFF, 25})},
    // Keys 36 to 84.
    {"Organs", stack("Church Organ", MODE_STACK3, osc(WAVE_PULSE, {5, 0, 9, 9}, kFilt),
                     osc(WAVE_PULSE, {6, 0, 8, 9}, kFilt, -12, 4),
                     osc(WAVE_TRIANGLE, {5, 0, 10, 9}, kDry, 12, -3),
                     {FILTER_LOW, 520, 1, 0, {0, 9, 0, 6}, 30, 0, 10})},
    // Keys 41 to 84. Free reeds: slow to speak, then steady. A third of the pulse
    // is high, so every third harmonic is missing.
    {"Organs", poly("Reed Organ", osc(WAVE_PULSE, {7, 0, 11, 5}, kFilt, 0, 0, 1365),
                    {kPeak, 260, 11, 0, {0, 9, 0, 6}, 0, 4, 43},
                    {0, 55, 0, 0, ARP_OFF, 25}, {1, 24, {{STEP_SAME, -1}}})},
    // Keys 53 to 89. Three reeds for each note, two of them out of tune.
    {"Organs", stack("Accordion", MODE_STACK3, osc(WAVE_PULSE, {4, 0, 9, 4}, kDry, 0, 0, 600),
                     osc(WAVE_PULSE, {4, 0, 9, 4}, kDry, 0, 15, 600),
                     osc(WAVE_PULSE, {4, 0, 7, 4}, kDry, 0, -14, 800))},
    // Keys 60 to 96. Bends into the note and beats with the hands.
    {"Organs", touch(35, 0,
     poly("Harmonica", osc(WAVE_PULSE, {3, 8, 13, 3}, kFilt, 0, 0, 800),
          {FILTER_BAND | FILTER_HIGH, 330, 6, 0, {0, 9, 0, 6}, 25, 9, 52},
          {7, 52, 25, 0, ARP_OFF, 25}, {2, 26, {{STEP_SAME, -1}, {STEP_SAME, -1}}}))},

    // ---- Plucked strings ----
    // Keys 40 to 76.
    {"Plucked strings", touch(65, 25,
     poly("Nylon Guitar", osc(WAVE_PULSE, {0, 10, 0, 6}, kFilt, 0, 0, 1800),
          {FILTER_LOW, 130, 1, 520, {0, 7, 0, 6}, 100, 0, 10}, kStill,
          {1, 6, {{WAVE_NOISE, 12}}}))},
    // Keys 40 to 80.
    {"Plucked strings", touch(70, 0,
     poly("Steel Guitar", osc(WAVE_PULSE, {0, 11, 0, 7}, kFilt, 0, 0, 420, 4, 7),
          {FILTER_LOW | FILTER_HIGH, 260, 2, 1100, {0, 9, 1, 7}, 30, 0, 10},
          kStill, {2, 6, {{WAVE_NOISE, 36}, {WAVE_SAW, 24}}}))},
    // Keys 40 to 76. The side of the hand rests on the strings.
    {"Plucked strings", touch(55, 30,
     poly("Muted Guitar", osc(WAVE_PULSE, {0, 8, 0, 2}, kFilt, 0, 0, 1300),
          {FILTER_LOW, 150, 6, 900, {0, 5, 0, 3}, 50, 0, 10}, kStill,
          {1, 5, {{WAVE_NOISE, 30}}}))},
    // Keys 40 to 84. Plays a fifth on every key, as guitarists do.
    {"Plucked strings", touch(40, 20,
     stack("Dist Guitar", MODE_STACK3,
           osc(WAVE_SAW, {0, 11, 10, 5}, kFilt, 0, 4),
           osc(WAVE_PULSE, {0, 11, 10, 5}, kFilt, 0, -5, 1100, 10, 4),
           osc(WAVE_SAW, {0, 11, 9, 5}, kFilt, 7, 2),
           {FILTER_LOW | FILTER_BAND, 400, 6, 500, {0, 8, 6, 6}, 10, 0, 10},
           {18, 55, 45, 0, ARP_OFF, 25}, {1, 8, {{WAVE_NOISE, 24}}}))},
    // Keys 48 to 86. A skin instead of a wooden top: loud, dry and short.
    {"Plucked strings", touch(60, 0,
     poly("Banjo", osc(WAVE_PULSE, {0, 9, 0, 3}, kFilt, 0, 0, 480),
          {FILTER_BAND | FILTER_HIGH, 130, 5, 0, {0, 9, 0, 6}, 30, 0, 10},
          kStill, {3, 6, {{WAVE_NOISE, 24}, {WAVE_PULSE, 24}, {WAVE_PULSE, 12}}}))},
    // Keys 43 to 79. The buzz climbs through the harmonics while the note fades.
    {"Plucked strings", touch(55, 0,
     stack("Sitar", MODE_STACK2,
           osc(WAVE_PULSE, {0, 11, 0, 9}, kFilt, 0, 0, 200),
           osc(WAVE_TRIANGLE, {3, 12, 0, 10}, kDry, 12, 4),
           osc(WAVE_PULSE, {0, 11, 0, 9}, kFilt, 7, 0, 300),
           {FILTER_BAND, 150, 11, 420, {9, 11, 3, 9}, 20, 6, 12},
           {12, 45, 20, 8, ARP_OFF, 25},
           {3, 20, {{STEP_SAME, 2}, {STEP_SAME, 1}, {STEP_SAME, 1}}}))},
    // Keys 43 to 86. Hard pick, then mellow. The string sags back into tune.
    {"Plucked strings", touch(60, 30,
     poly("Koto", osc(WAVE_SAW, {0, 10, 0, 7}, kFilt),
          {FILTER_LOW | FILTER_BAND, 60, 5, 900, {0, 6, 0, 6}, 70, 0, 10},
          kStill, {3, 12, {{WAVE_PULSE, 13}, {WAVE_SAW, 1}, {WAVE_SAW, 1}}}))},
    // Keys 24 to 103.
    {"Plucked strings", touch(70, 0,
     poly("Harp", osc(WAVE_TRIANGLE, {0, 10, 0, 9}), kNoFilter, kStill,
          {2, 8, {{WAVE_PULSE, 12}, {WAVE_PULSE, 0}}}))},
    // Keys 36 to 84.
    {"Plucked strings", touch(55, 35,
     poly("Pluck", osc(WAVE_SAW, {0, 10, 0, 6}, kFilt),
          {FILTER_LOW, 80, 5, 1100, {0, 8, 0, 6}, 40, 0, 10}))},

    // ---- Basses ---- Most sound an octave below the key.
    // Keys 40 to 67.
    {"Basses", touch(55, 35,
     poly("Finger Bass", osc(WAVE_PULSE, {0, 10, 10, 4}, kFilt, -12, 0, 1300),
          {FILTER_LOW, 70, 3, 230, {0, 7, 1, 4}, 50, 0, 10}, kStill,
          {1, 8, {{WAVE_TRIANGLE, 12}}}))},
    // Keys 40 to 67. Gut strings and a big box: a thump, then nearly a sine.
    {"Basses", touch(60, 0,
     poly("Upright Bass", osc(WAVE_TRIANGLE, {0, 11, 0, 5}, kDry, -12), kNoFilter,
          kStill, {6, 10, {{WAVE_NOISE, 0}, {WAVE_PULSE, 0}, {WAVE_SAW, 0}, {WAVE_PULSE, 0},
                           {WAVE_SAW, 0}, {WAVE_PULSE, 0}}}))},
    // Keys 40 to 72. Opens slowly, slides and sings.
    {"Basses", touch(50, 25,
     stack("Fretless Bass", MODE_STACK2, osc(WAVE_SAW, {2, 10, 9, 5}, kFilt, -12),
           osc(WAVE_TRIANGLE, {1, 10, 12, 5}, kDry, -12, 3),
           osc(WAVE_TRIANGLE, {1, 10, 8, 5}, kDry, 0, 3),
           {FILTER_LOW | FILTER_BAND, 45, 7, 170, {8, 10, 4, 5}, 50, 0, 10},
           {20, 48, 30, 9, ARP_OFF, 25}, {1, 24, {{STEP_SAME, -1}}}))},
    // Keys 36 to 67.
    {"Basses", touch(55, 0,
     poly("Slap Bass", osc(WAVE_TRIANGLE_SAW, {0, 10, 5, 3}, kDry, -12),
          kNoFilter, kStill,
          {3, 14, {{WAVE_NOISE, 36}, {WAVE_PULSE, 12}, {WAVE_PULSE, 0}}}))},
    // Keys 36 to 67.
    {"Basses", touch(35, 35,
     stack("Synth Bass", MODE_STACK2, osc(WAVE_SAW, {0, 9, 8, 4}, kFilt, -12),
           osc(WAVE_PULSE, {0, 9, 8, 4}, kFilt, -12, 6),
           osc(WAVE_TRIANGLE, {0, 9, 10, 4}, kDry, -24),
           {FILTER_LOW, 60, 8, 620, {0, 8, 1, 5}, 25, 0, 10}))},
    // Keys 33 to 69.
    {"Basses", touch(35, 35,
     stack("Acid Bass", MODE_STACK2, osc(WAVE_SAW, {0, 9, 13, 3}, kFilt, -12),
           osc(WAVE_SAW, {0, 9, 13, 3}, kFilt, -12, 2), kUnused,
           {FILTER_LOW, 50, 15, 800, {0, 8, 0, 4}, 20, 0, 10},
           {0, 55, 0, 6, ARP_OFF, 25}))},
    // Keys 36 to 67.
    {"Basses", touch(35, 20,
     poly("PWM Bass", osc(WAVE_PULSE, {0, 9, 13, 4}, kFilt, -12, 0, 1400, 35, 9),
          {FILTER_LOW, 200, 4, 350, {0, 8, 2, 4}, 30, 0, 10}))},
    // Keys 36 to 60.
    {"Basses", stack("Wobble Bass", MODE_STACK2, osc(WAVE_SAW, {0, 9, 13, 4}, kFilt, -12, -5),
                     osc(WAVE_PULSE, {0, 9, 13, 4}, kFilt, -24, 5),
                     osc(WAVE_SAW, {0, 9, 13, 4}, kFilt, -12, 5),
                     {FILTER_LOW, 420, 13, 0, {0, 9, 0, 6}, 0, 38, 30})},
    // Keys 36 to 60. Needs a real speaker: there is little above 200 Hz.
    {"Basses", touch(35, 0,
     stack("Sub Bass", MODE_STACK2, osc(WAVE_TRIANGLE, {1, 0, 15, 4}, kDry, -12),
           osc(WAVE_TRIANGLE, {1, 9, 6, 4}), kUnused, kNoFilter,
           {0, 55, 0, 5, ARP_OFF, 25}, {2, 6, {{STEP_SAME, 12}, {STEP_SAME, 5}}}))},

    // ---- Strings ----
    // Keys 55 to 100. The bow bites, the vibrato comes in late.
    {"Strings", touch(45, 15,
     stack("Violin", MODE_STACK2, osc(WAVE_SAW, {5, 8, 12, 5}, kFilt),
           osc(WAVE_PULSE, {7, 8, 8, 5}, kFilt, 0, 4, 900, 12, 5),
           osc(WAVE_SAW, {8, 8, 6, 6}, kFilt, 0, -6),
           {FILTER_LOW | FILTER_BAND, 430, 4, 160, {7, 9, 8, 6}, 15, 0, 10},
           {17, 59, 28, 0, ARP_OFF, 25}, {2, 11, {{WAVE_NOISE, 24}, {STEP_SAME, -1}}}))},
    // Keys 36 to 76.
    {"Strings", touch(45, 15,
     stack("Cello", MODE_STACK3, osc(WAVE_SAW, {6, 9, 11, 6}, kFilt),
           osc(WAVE_PULSE, {8, 9, 8, 6}, kFilt, 0, -4, 1300, 14, 4),
           osc(WAVE_TRIANGLE, {6, 9, 7, 6}, kDry, 0, 2),
           {FILTER_LOW, 150, 6, 110, {8, 10, 6, 6}, 100, 0, 10},
           {15, 52, 35, 0, ARP_OFF, 25}, {2, 14, {{WAVE_NOISE, 12}, {STEP_SAME, -1}}}))},
    // Keys 36 to 88.
    {"Strings", touch(65, 40,
     poly("Pizzicato", osc(WAVE_PULSE, {0, 9, 0, 6}, kFilt, 0, 0, 2048),
          {FILTER_LOW, 70, 4, 600, {0, 6, 0, 5}, 90, 0, 10}, kStill,
          {2, 6, {{WAVE_NOISE, 7}, {WAVE_TRIANGLE, 12}}}))},
    // Keys 43 to 88.
    {"Strings", touch(35, 0,
     poly("Strings", osc(WAVE_PULSE, {9, 9, 12, 9}, kDry, 0, 0, 2048, 45, 6),
          kNoFilter, {6, 50, 30, 0, ARP_OFF, 25}))},
    // Keys 36 to 84.
    {"Strings", stack("String Machine", MODE_STACK3, osc(WAVE_SAW, {9, 9, 12, 10}, kFilt, 0, -9),
                      osc(WAVE_SAW, {9, 9, 12, 10}, kFilt, 0, 9),
                      osc(WAVE_SAW, {9, 9, 10, 10}, kFilt, 12, 3),
                      {FILTER_LOW, 700, 1, 0, {0, 9, 0, 6}, 30, 10, 3},
                      {5, 52, 25, 0, ARP_OFF, 25})},
    // Keys 43 to 88. Short, quick bow strokes.
    {"Strings", touch(40, 10,
     poly("Tremolo Strings", osc(WAVE_SAW, {6, 9, 15, 8}, kFilt),
          {FILTER_LOW, 460, 1, 0, {0, 9, 0, 6}, 40, 36, 79},
          {12, 79, 0, 0, ARP_OFF, 25}))},
    // Keys 48 to 72.
    {"Strings", touch(45, 20,
     stack("Orchestra Hit", MODE_STACK3, osc(WAVE_SAW, {0, 9, 0, 7}, kFilt, 0, -6),
           osc(WAVE_SAW, {0, 9, 0, 7}, kFilt, -12, 7),
           osc(WAVE_PULSE, {0, 9, 0, 7}, kFilt, 7, 3, 1000),
           {FILTER_LOW, 250, 2, 900, {0, 8, 0, 6}, 20, 0, 10}, kStill,
           {3, 12, {{WAVE_NOISE, 24}, {WAVE_SAW, 12}, {WAVE_SAW, 12}}}))},

    // ---- Brass ----
    // Keys 54 to 86. The harmonics near 1300 Hz are the strong ones, and they
    // take a moment to build up.
    {"Brass", touch(45, 0,
     poly("Trumpet", osc(WAVE_PULSE, {3, 8, 11, 4}, kFilt, 0, 0, 640, 2, 5),
          {kPeak, 50, 15, 175, {6, 9, 14, 5}, 0, 0, 10},
          {14, 55, 40, 0, ARP_OFF, 25}, {2, 14, {{WAVE_SAW, -2}, {WAVE_SAW, -1}}}))},
    // Keys 54 to 86.
    {"Brass", touch(40, 0,
     poly("Muted Trumpet", osc(WAVE_PULSE, {3, 8, 11, 4}, kFilt, 0, 0, 260),
          {FILTER_BAND | FILTER_HIGH, 320, 13, 0, {5, 8, 9, 5}, 0, 0, 10},
          {13, 54, 35, 0, ARP_OFF, 25}, {1, 14, {{STEP_SAME, -1}}}))},
    // Keys 40 to 72. Formant near 600 Hz. Slides between keys that overlap.
    {"Brass", touch(45, 20,
     stack("Trombone", MODE_STACK2, osc(WAVE_SAW, {4, 9, 14, 5}, kFilt),
           osc(WAVE_TRIANGLE, {5, 9, 11, 5}, kDry, 0, 2),
           osc(WAVE_PULSE, {5, 9, 9, 5}, kFilt, -12, 0, 1400),
           {FILTER_LOW | FILTER_BAND, 40, 8, 90, {6, 9, 10, 6}, 10, 0, 10},
           {8, 48, 45, 8, ARP_OFF, 25},
           {3, 14, {{STEP_SAME, -2}, {STEP_SAME, -1}, {STEP_SAME, -1}}}))},
    // Keys 41 to 77. Round: the harmonics stop near 450 Hz.
    {"Brass", touch(45, 20,
     stack("French Horn", MODE_STACK2, osc(WAVE_TRIANGLE, {5, 9, 14, 6}),
           osc(WAVE_SAW, {7, 9, 12, 6}, kFilt, 0, 2),
           osc(WAVE_TRIANGLE, {6, 9, 8, 6}, kDry, -12, 3),
           {FILTER_LOW, 45, 4, 40, {8, 9, 8, 7}, 30, 0, 10},
           {5, 48, 45, 0, ARP_OFF, 25}, {1, 18, {{STEP_SAME, -1}}}))},
    // Keys 28 to 60.
    {"Brass", touch(45, 20,
     poly("Tuba", osc(WAVE_PULSE, {4, 8, 13, 4}, kFilt, 0, 0, 1700),
          {FILTER_LOW, 30, 5, 80, {5, 8, 9, 5}, 50, 0, 10}, kStill,
          {1, 24, {{WAVE_TRIANGLE, 0}}}))},
    // Keys 48 to 84.
    {"Brass", touch(45, 25,
     poly("Brass", osc(WAVE_SAW, {4, 9, 15, 5}, kFilt),
          {FILTER_LOW, 110, 4, 620, {5, 8, 8, 6}, 40, 0, 10},
          {8, 52, 35, 0, ARP_OFF, 25}))},
    // Keys 43 to 79.
    {"Brass", touch(45, 35,
     stack("Brass Section", MODE_STACK3,
           osc(WAVE_SAW, {4, 9, 12, 6}, kFilt, 0, -7),
           osc(WAVE_SAW, {5, 9, 12, 6}, kFilt, 0, 8),
           osc(WAVE_SAW, {4, 9, 10, 6}, kFilt, -12, 2),
           {FILTER_LOW, 90, 5, 800, {6, 9, 9, 7}, 30, 0, 10},
           {7, 50, 40, 0, ARP_OFF, 25}))},
    // Keys 43 to 84.
    {"Brass", touch(35, 25,
     stack("Synth Horn", MODE_STACK2, osc(WAVE_SAW, {3, 9, 10, 5}, kFilt),
           osc(WAVE_PULSE, {4, 9, 10, 5}, kFilt, 0, 6, 1500, 20, 8),
           osc(WAVE_SAW, {3, 9, 10, 5}, kFilt, -12),
           {FILTER_LOW, 150, 3, 450, {4, 9, 7, 5}, 50, 0, 10},
           {10, 55, 30, 4, ARP_OFF, 25}))},

    // ---- Reeds and pipes ----
    // Keys 50 to 91. A tube closed at one end: odd harmonics, like a square.
    {"Reeds and pipes", touch(45, 0,
     poly("Clarinet", osc(WAVE_PULSE, {3, 8, 11, 4}, kFilt, 0, 0, 2048),
          {kPeak, 300, 5, 0, {0, 9, 0, 5}, 10, 0, 10}, kStill,
          {1, 9, {{WAVE_TRIANGLE, 19}}}))},
    // Keys 58 to 91. Formants near 1400 and 3000 Hz.
    {"Reeds and pipes", touch(35, 0,
     poly("Oboe", osc(WAVE_PULSE, {2, 8, 12, 3}, kFilt, 0, 0, 350),
          {FILTER_BAND | FILTER_HIGH, 225, 11, 0, {0, 9, 0, 6}, 0, 0, 10},
          {11, 56, 35, 0, ARP_OFF, 25}, {1, 10, {{STEP_SAME, 12}}}))},
    // Keys 34 to 72. Formant near 480 Hz, whatever the note.
    {"Reeds and pipes", touch(40, 0,
     poly("Bassoon", osc(WAVE_PULSE, {2, 8, 10, 4}, kFilt, 0, 0, 480),
          {kPeak, 80, 15, 0, {0, 9, 0, 6}, 10, 0, 10},
          {7, 50, 45, 0, ARP_OFF, 25}, {1, 12, {{WAVE_NOISE, 12}}}))},
    // Keys 49 to 80. Scoops up from below, with breath at the start.
    {"Reeds and pipes", touch(45, 0,
     stack("Saxophone", MODE_STACK2, osc(WAVE_PULSE, {3, 8, 12, 4}, kFilt, 0, 0, 1000, 5, 9),
           osc(WAVE_NOISE, {2, 8, 3, 4}, kFilt, 24),
           osc(WAVE_SAW, {3, 8, 8, 4}, kFilt, 0, -3),
           {kPeak, 80, 15, 65, {6, 8, 12, 5}, 10, 0, 10},
           {22, 53, 28, 4, ARP_OFF, 25},
           {4, 16, {{WAVE_NOISE, 24}, {STEP_SAME, -3}, {STEP_SAME, -2}, {STEP_SAME, -1}}}))},
    // Keys 60 to 96.
    {"Reeds and pipes", touch(40, 0,
     poly("Flute", osc(WAVE_TRIANGLE, {5, 8, 15, 5}), kNoFilter,
          {14, 50, 35, 0, ARP_OFF, 25},
          {2, 12, {{WAVE_NOISE, 24}, {WAVE_TRIANGLE, 12}}}))},
    // Keys 60 to 91. Straight tone and a clear chiff.
    {"Reeds and pipes", touch(20, 0,
     stack("Recorder", MODE_STACK2, osc(WAVE_TRIANGLE, {2, 0, 14, 2}),
           osc(WAVE_TRIANGLE, {1, 7, 5, 2}, kDry, 12, 2),
           osc(WAVE_TRIANGLE, {1, 6, 2, 2}, kDry, 19), kNoFilter,
           kStill, {3, 7, {{WAVE_NOISE, 31}, {WAVE_TRIANGLE, 24}, {WAVE_TRIANGLE, 12}}}))},
    // Keys 55 to 96. Half of it is air.
    {"Reeds and pipes", touch(40, 0,
     stack("Pan Flute", MODE_STACK2, osc(WAVE_TRIANGLE, {4, 9, 15, 5}),
           osc(WAVE_NOISE, {1, 8, 7, 5}, kFilt, 36),
           osc(WAVE_TRIANGLE, {2, 9, 4, 5}, kDry, 19),
           {FILTER_BAND | FILTER_HIGH, 110, 12, 0, {0, 9, 0, 6}, 100, 0, 10},
           {10, 45, 40, 0, ARP_OFF, 25}, {2, 14, {{WAVE_NOISE, 30}, {WAVE_TRIANGLE, 19}}}))},
    // Keys 60 to 84, sounding an octave up. Whistled with the lips: no
    // harmonics, and it slides.
    {"Reeds and pipes", touch(35, 0,
     stack("Whistle", MODE_STACK2, osc(WAVE_TRIANGLE, {4, 8, 15, 4}, kDry, 12),
           osc(WAVE_NOISE, {3, 8, 3, 4}, kFilt, 48),
           kUnused, {FILTER_BAND, 90, 12, 0, {0, 9, 0, 6}, 100, 0, 10},
           {30, 57, 18, 7, ARP_OFF, 25}, {2, 22, {{STEP_SAME, -3}, {STEP_SAME, -1}}}))},
    // Keys 57 to 84. The filter lifts the fundamental, so what is left is
    // nearly a sine.
    {"Reeds and pipes", touch(25, 0,
     poly("Ocarina", osc(WAVE_TRIANGLE, {3, 7, 10, 3}, kFilt),
          {kPeak, 43, 13, 0, {0, 9, 0, 6}, 100, 0, 10},
          {12, 42, 20, 0, ARP_OFF, 25}, {2, 12, {{STEP_SAME, -4}, {STEP_SAME, -2}}}))},
    // Keys 55 to 81. Every note starts with a grace note. The drones move with
    // the key, because every oscillator does.
    {"Reeds and pipes", stack("Bagpipe", MODE_STACK3, osc(WAVE_PULSE, {0, 0, 10, 1}, kDry, 0, 4, 330),
                              osc(WAVE_SAW, {2, 0, 9, 2}, kDry, -12),
                              osc(WAVE_PULSE, {2, 0, 7, 2}, kDry, -24, 3, 700), kNoFilter,
                              kStill, {2, 24, {{STEP_SAME, 7}, {STEP_SAME, 2}}})},

    // ---- Mallets and bells ----
    // Keys 53 to 89. Second mode at 4 times the first. The fans are the filter.
    {"Mallets and bells", touch(70, 0,
     poly("Vibraphone", osc(WAVE_TRIANGLE, {0, 12, 0, 8}, kFilt),
          {kPeak, 64, 10, 0, {0, 9, 0, 6}, 100, 3, 52}, kStill,
          {3, 12, {{WAVE_TRIANGLE, 40}, {WAVE_TRIANGLE, 24}, {WAVE_TRIANGLE, 24}}}))},
    // Keys 45 to 96.
    {"Mallets and bells", touch(60, 0,
     poly("Marimba", osc(WAVE_TRIANGLE, {0, 9, 0, 6}), kNoFilter, kStill,
          {2, 10, {{WAVE_TRIANGLE, 36}, {WAVE_TRIANGLE, 24}}}))},
    // Keys 65 to 96. Second mode at 3 times the first, hard sticks.
    {"Mallets and bells", touch(65, 0,
     poly("Xylophone", osc(WAVE_PULSE, {0, 7, 0, 5}), kNoFilter,
          kStill, {3, 8, {{WAVE_NOISE, 36}, {WAVE_PULSE, 31}, {WAVE_PULSE, 19}}}))},
    // Keys 67 to 96, sounding an octave up. Modes at 2.76 and 5.4.
    {"Mallets and bells", touch(70, 0,
     poly("Glockenspiel", osc(WAVE_TRIANGLE, {0, 11, 0, 10}, kDry, 12), kNoFilter,
          kStill, {4, 14, {{WAVE_TRIANGLE, 29}, {WAVE_TRIANGLE, 18},
                           {WAVE_TRIANGLE, 29}, {WAVE_TRIANGLE, 18}}}))},
    // Keys 60 to 96.
    {"Mallets and bells", touch(50, 0,
     poly("Music Box", osc(WAVE_TRIANGLE, {0, 10, 0, 9}, kDry, 12), kNoFilter,
          kStill, {2, 6, {{WAVE_PULSE, 24}, {WAVE_TRIANGLE, 31}}}))},
    // Keys 48 to 84. Thumb, tongue and the buzz of the beads.
    {"Mallets and bells", touch(65, 0,
     poly("Kalimba", osc(WAVE_TRIANGLE, {0, 10, 0, 6}), kNoFilter, kStill,
          {5, 7, {{WAVE_NOISE, 12}, {WAVE_TRIANGLE, 31}, {WAVE_SAW, 0},
                  {WAVE_TRIANGLE, 31}, {WAVE_SAW, 0}}}))},
    // Keys 52 to 84. The octave comes in after the note and beats with it.
    {"Mallets and bells", touch(70, 0,
     stack("Steel Drum", MODE_STACK3, osc(WAVE_TRIANGLE, {0, 10, 0, 7}),
           osc(WAVE_TRIANGLE, {5, 10, 0, 7}, kDry, 12, 11),
           osc(WAVE_TRIANGLE, {3, 9, 0, 6}, kRing, 19, -8), kNoFilter,
           kStill, {2, 9, {{WAVE_PULSE, 12}, {WAVE_PULSE, 0}}}))},
    // Keys 60 to 77. Modes in 2 to 3 to 4. Ring modulation of the first two
    // gives the strike note below them.
    {"Mallets and bells", touch(70, 0,
     stack("Tubular Bells", MODE_STACK3, osc(WAVE_TRIANGLE, {0, 11, 0, 11}, kDry, 12),
           osc(WAVE_TRIANGLE, {1, 11, 0, 11}, kRing, 19),
           osc(WAVE_TRIANGLE, {0, 6, 0, 6}, kDry, 25, -28), kNoFilter, kStill,
           {1, 10, {{WAVE_PULSE, 22}}}))},
    // Keys 55 to 91.
    {"Mallets and bells", touch(70, 0,
     stack("Bells", MODE_STACK2, osc(WAVE_TRIANGLE, {0, 9, 0, 8}, kDry, 19, 31),
           osc(WAVE_TRIANGLE, {0, 11, 0, 10}, kRing),
           osc(WAVE_TRIANGLE, {0, 10, 0, 9}, kRing, 12, 13)))},
    // Keys 40 to 57. Modes at 1, 1.5 and 2.
    {"Mallets and bells", touch(70, 0,
     stack("Timpani", MODE_STACK3, osc(WAVE_TRIANGLE, {0, 11, 0, 9}),
           osc(WAVE_TRIANGLE, {0, 10, 0, 8}, kDry, 7, 4),
           osc(WAVE_TRIANGLE, {0, 8, 0, 7}, kDry, 12, -9), kNoFilter,
           kStill, {4, 11, {{WAVE_NOISE, 24}, {WAVE_PULSE, 2},
                            {WAVE_TRIANGLE, 1}, {WAVE_TRIANGLE, 1}}}))},

    // ---- Voices and pads ----
    // Keys 48 to 84.
    {"Voices and pads", touch(35, 0,
     stack("Choir", MODE_STACK3,
           osc(WAVE_PULSE, {9, 9, 12, 9}, kFilt, 0, -8, 900, 12, 5),
           osc(WAVE_PULSE, {9, 9, 12, 9}, kFilt, 0, 8, 1100, 12, 6),
           osc(WAVE_TRIANGLE, {9, 9, 9, 9}),
           {FILTER_BAND, 150, 9, 0, {0, 9, 0, 6}, 25, 4, 4},
           {14, 52, 35, 0, ARP_OFF, 25}))},
    // Keys 48 to 79. One singer on "aah", formant near 1000 Hz.
    {"Voices and pads", touch(40, 0,
     stack("Solo Voice", MODE_STACK3, osc(WAVE_SAW, {6, 9, 9, 6}, kFilt),
           osc(WAVE_PULSE, {7, 9, 6, 6}, kFilt, 0, 5, 700, 10, 7),
           osc(WAVE_TRIANGLE, {6, 9, 9, 6}, kDry, 0, -2),
           {FILTER_LOW | FILTER_BAND, 125, 15, 45, {7, 9, 13, 6}, 5, 0, 10},
           {34, 56, 30, 10, ARP_OFF, 25}, {2, 24, {{STEP_SAME, -2}, {STEP_SAME, -1}}}))},
    // Keys 48 to 84. Lips nearly closed, formant near 350 Hz.
    {"Voices and pads", touch(35, 0,
     stack("Voice Ooh", MODE_STACK2, osc(WAVE_TRIANGLE, {7, 9, 12, 7}),
           osc(WAVE_SAW, {8, 9, 9, 7}, kFilt, 0, 4), osc(WAVE_TRIANGLE, {8, 9, 6, 7}, kDry, 12, -3),
           {FILTER_LOW | FILTER_BAND, 58, 12, 0, {0, 9, 0, 6}, 15, 1, 7},
           {24, 51, 32, 8, ARP_OFF, 25}, {1, 40, {{STEP_SAME, -1}}}))},
    // Keys 36 to 79.
    {"Voices and pads", touch(30, 20,
     stack("Slow Pad", MODE_STACK3,
           osc(WAVE_PULSE, {11, 10, 9, 11}, kFilt, 0, -6, 2048, 40, 3),
           osc(WAVE_PULSE, {11, 10, 9, 11}, kFilt, 0, 7, 1600, 35, 4),
           osc(WAVE_TRIANGLE, {10, 10, 10, 11}, kDry, -12),
           {FILTER_LOW, 360, 6, 300, {12, 12, 8, 11}, 20, 18, 2}))},
    // Keys 55 to 84. Wet fingers on glasses.
    {"Voices and pads", touch(30, 0,
     stack("Glass Pad", MODE_STACK3, osc(WAVE_TRIANGLE, {10, 9, 12, 11}, kDry, 12, -4),
           osc(WAVE_TRIANGLE, {11, 9, 7, 11}, kRing, 24, 5),
           osc(WAVE_TRIANGLE, {9, 9, 9, 11}, kDry, 0, 4), kNoFilter,
           {5, 35, 60, 0, ARP_OFF, 25}))},

    // ---- Leads ----
    // Keys 48 to 91.
    {"Leads", stack("Square Lead", MODE_STACK2,
                    osc(WAVE_PULSE, {1, 9, 9, 5}, kDry, 0, 0, 2048, 10, 10),
                    osc(WAVE_PULSE, {1, 9, 7, 5}, kDry, 0, 9, 1700, 15, 7),
                    osc(WAVE_PULSE, {1, 9, 8, 5}, kDry, 12, -6), kNoFilter,
                    {16, 58, 25, 3, ARP_OFF, 25})},
    // Keys 48 to 91.
    {"Leads", touch(30, 20,
     stack("Saw Lead", MODE_STACK3, osc(WAVE_SAW, {1, 9, 10, 6}, kFilt, 0, -8),
           osc(WAVE_SAW, {1, 9, 10, 6}, kFilt, 0, 8),
           osc(WAVE_PULSE, {1, 9, 8, 6}, kFilt, -12, 0, 1800),
           {FILTER_LOW, 600, 6, 700, {2, 9, 4, 6}, 40, 0, 10},
           {14, 56, 30, 4, ARP_OFF, 25}))},
    // Keys 48 to 84.
    // Oscillator 3 is the silent sync master. The table sweeps the pitch of
    // oscillator 1 against it, which gives the tearing sound.
    {"Leads", stack("Sync Lead", MODE_STACK3, osc(WAVE_SAW, {0, 9, 12, 6}, kSync, 7),
                    osc(WAVE_SAW, {0, 9, 7, 6}, kDry, 0, 6), kUnused, kNoFilter,
                    {12, 56, 30, 0, ARP_OFF, 25},
                    {8, 28, {{STEP_SAME, 24}, {STEP_SAME, 20}, {STEP_SAME, 17},
                             {STEP_SAME, 14}, {STEP_SAME, 11}, {STEP_SAME, 8},
                             {STEP_SAME, 5}, {STEP_SAME, 2}}})},
    // Keys 33 to 72.
    {"Leads", stack("Filter Sweep", MODE_STACK3, osc(WAVE_SAW, {1, 10, 11, 9}, kFilt, 0, -6),
                    osc(WAVE_SAW, {1, 10, 11, 9}, kFilt, 0, 7),
                    osc(WAVE_PULSE, {1, 10, 10, 9}, kFilt, -12, 0, 2048, 30, 4),
                    {FILTER_LOW, 30, 13, 1500, {12, 12, 2, 10}, 0, 0, 10})},
    // Keys 48 to 84. Never quite still, and it slides everywhere.
    {"Leads", stack("Theremin", MODE_STACK2, osc(WAVE_TRIANGLE, {7, 9, 14, 7}),
                    osc(WAVE_PULSE, {8, 9, 7, 7}, kFilt, 0, 2, 1400), kUnused,
                    {FILTER_LOW, 90, 4, 0, {0, 9, 0, 6}, 60, 0, 10},
                    {45, 62, 5, 22, ARP_OFF, 25})},

    // ---- Arpeggios ---- Keys 36 to 84 for all of them.
    {"Arpeggios", poly("Arp Major", osc(WAVE_PULSE, {0, 9, 9, 6}, kDry, 0, 0, 1500, 30, 7),
                       kNoFilter, {0, 55, 0, 0, ARP_MAJOR, 50})},
    {"Arpeggios", poly("Arp Minor", osc(WAVE_PULSE, {0, 9, 9, 6}, kDry, 0, 0, 1500, 30, 7),
                       kNoFilter, {0, 55, 0, 0, ARP_MINOR, 50})},
    // A chord that is struck and fades, like an electric piano.
    {"Arpeggios", poly("Arp Seventh", osc(WAVE_TRIANGLE, {0, 11, 0, 7}), kNoFilter,
                       {0, 55, 0, 0, ARP_SEVENTH, 33}, {1, 10, {{WAVE_PULSE, 12}}})},
    {"Arpeggios", stack("Arp Sweep", MODE_STACK2, osc(WAVE_SAW, {0, 10, 11, 8}, kFilt),
                        osc(WAVE_PULSE, {0, 10, 11, 8}, kFilt, -12, 7, 2048, 25, 5),
                        osc(WAVE_SAW, {0, 10, 11, 8}, kFilt, 12),
                        {FILTER_LOW, 260, 11, 0, {0, 9, 0, 6}, 0, 22, 2},
                        {0, 55, 0, 0, ARP_MINOR_OCTAVE, 12})},

    // ---- SID classics ---- What C64 tunes did to get more out of three voices.
    // Keys 36 to 60. A drum and a bass note from one voice.
    {"SID classics", poly("Drum Bass", osc(WAVE_PULSE, {0, 9, 12, 3}, kDry, -12, 0, 1000, 30, 6),
                          kNoFilter, kStill,
                          {6, 14, {{WAVE_NOISE, 48}, {WAVE_TRIANGLE, 24}, {WAVE_TRIANGLE, 17},
                                   {WAVE_TRIANGLE, 11}, {WAVE_TRIANGLE, 6}, {WAVE_NOISE, 40}}})},
    // Keys 36 to 60. Jumps an octave eight times a second.
    {"SID classics", poly("Octave Bass", osc(WAVE_SAW, {0, 9, 15, 3}, kFilt, -12),
                          {FILTER_LOW, 180, 9, 500, {0, 10, 2, 4}, 10, 0, 10},
                          {0, 55, 0, 0, ARP_OCTAVE, 8})},
    // Keys 48 to 84. Ring modulation, with the table bending the metal.
    // Oscillator 3 is silent and only modulates.
    {"SID classics", stack("Ring Lead", MODE_STACK3, osc(WAVE_TRIANGLE, {0, 9, 12, 6}, kRing),
                           osc(WAVE_TRIANGLE, {0, 9, 11, 6}, kRing, 12, 4),
                           osc(WAVE_SILENT, {0, 0, 0, 0}, kDry, 17), kNoFilter,
                           {10, 55, 30, 0, ARP_OFF, 25},
                           {3, 22, {{STEP_SAME, 12}, {STEP_SAME, 7}, {STEP_SAME, 3}}})},
    // Keys 48 to 84. A whole chord from one voice, switched 50 times a second.
    {"SID classics", poly("Chord Stab", osc(WAVE_PULSE, {0, 9, 0, 6}, kFilt, 0, 0, 1100, 20, 9),
                          {FILTER_LOW, 200, 8, 1300, {0, 8, 0, 6}, 20, 0, 10},
                          {0, 55, 0, 0, ARP_MINOR_SEVENTH, 50}, {1, 18, {{WAVE_NOISE, 36}}})},
    // Keys 36 to 79. Pulse and triangle switched on together: the chip gives
    // what is left of both, a hollow buzz.
    {"SID classics", poly("Combined Wave", osc(WAVE_PULSE_TRIANGLE, {0, 10, 15, 6}, kDry, 0, 0, 2600, 25, 8),
                          kNoFilter, {12, 58, 30, 0, ARP_OFF, 25}, {1, 16, {{WAVE_PULSE, 12}}})},

    // ---- Drums ---- Made to be played around middle C.
    {"Drums", touch(50, 0,
     poly("Kick", osc(WAVE_TRIANGLE, {0, 8, 0, 7}, kDry, -24), kNoFilter, kStill,
          {8, 8, {{WAVE_NOISE, 48}, {WAVE_PULSE, 26}, {WAVE_TRIANGLE, 22},
                  {WAVE_TRIANGLE, 17}, {WAVE_TRIANGLE, 12}, {WAVE_TRIANGLE, 8},
                  {WAVE_TRIANGLE, 5}, {WAVE_TRIANGLE, 2}}}))},
    // Long and round, for slow beats.
    {"Drums", touch(60, 0,
     poly("Deep Kick", osc(WAVE_TRIANGLE, {0, 10, 0, 9}, kDry, -24), kNoFilter, kStill,
          {6, 10, {{WAVE_TRIANGLE, 36}, {WAVE_TRIANGLE, 24}, {WAVE_TRIANGLE, 14},
                   {WAVE_TRIANGLE, 7}, {WAVE_TRIANGLE, 3}, {WAVE_TRIANGLE, 1}}}))},
    {"Drums", touch(55, 0,
     poly("Snare", osc(WAVE_NOISE, {0, 8, 0, 6}, kDry, 24), kNoFilter, kStill,
          {5, 10, {{WAVE_NOISE, 12}, {WAVE_TRIANGLE, -22}, {WAVE_PULSE, -27},
                   {WAVE_NOISE, 6}, {WAVE_TRIANGLE, -31}}}))},
    {"Drums", touch(60, 0,
     poly("Rimshot", osc(WAVE_PULSE, {0, 6, 0, 4}, kDry, 10, 0, 900), kNoFilter, kStill,
          {3, 5, {{WAVE_PULSE, 26}, {WAVE_NOISE, 36}, {WAVE_PULSE, 9}}}))},
    {"Drums", touch(60, 0,
     poly("Clap", osc(WAVE_NOISE, {0, 9, 0, 7}, kFilt, 19),
          {kPeak, 230, 15, 0, {0, 9, 0, 6}, 0, 0, 10}, kStill,
          {6, 8, {{STEP_SAME, 0}, {STEP_SILENT, 0}, {STEP_SAME, 2},
                  {STEP_SILENT, 0}, {STEP_SAME, -2}, {STEP_SILENT, 0}}}))},
    {"Drums", touch(60, 0,
     poly("Closed Hat", osc(WAVE_NOISE, {0, 6, 0, 4}, kFilt, 46),
          {FILTER_BAND | FILTER_HIGH, 950, 14, 0, {0, 9, 0, 6}, 0, 0, 10}))},
    {"Drums", touch(60, 0,
     poly("Open Hat", osc(WAVE_NOISE, {0, 9, 0, 8}, kFilt, 46),
          {FILTER_BAND, 1400, 10, 0, {0, 9, 0, 6}, 0, 0, 10}))},
    // A bright splash that takes two seconds to settle.
    {"Drums", touch(60, 0,
     poly("Crash Cymbal", osc(WAVE_NOISE, {0, 11, 0, 11}, kFilt, 42),
          {FILTER_BAND, 1000, 6, 400, {0, 8, 0, 9}, 0, 0, 10}, kStill,
          {2, 12, {{WAVE_NOISE, 10}, {WAVE_NOISE, 20}}}))},
    {"Drums", touch(60, 0,
     poly("Shaker", osc(WAVE_NOISE, {4, 7, 0, 5}, kFilt, 40),
          {FILTER_BAND | FILTER_HIGH, 600, 14, 0, {0, 9, 0, 6}, 0, 0, 10}))},
    {"Drums", touch(60, 0,
     poly("Tom", osc(WAVE_TRIANGLE, {0, 9, 0, 8}, kDry, -12), kNoFilter, kStill,
          {8, 14, {{WAVE_NOISE, 24}, {WAVE_PULSE, 12}, {WAVE_TRIANGLE, 10},
                   {WAVE_TRIANGLE, 8}, {WAVE_TRIANGLE, 6}, {WAVE_TRIANGLE, 4},
                   {WAVE_TRIANGLE, 2}, {WAVE_TRIANGLE, 1}}}))},
    {"Drums", touch(50, 0,
     poly("Conga", osc(WAVE_TRIANGLE, {0, 8, 0, 6}), kNoFilter, kStill,
          {4, 6, {{WAVE_NOISE, 12}, {WAVE_PULSE, 3}, {WAVE_TRIANGLE, 2}, {WAVE_TRIANGLE, 1}}}))},
    // Two pitches near 540 and 800 Hz.
    {"Drums", touch(60, 0,
     stack("Cowbell", MODE_STACK2, osc(WAVE_PULSE, {0, 8, 0, 6}, kFilt, 12, 50),
           osc(WAVE_PULSE, {0, 8, 0, 6}, kFilt, 19, 33), kUnused,
           {FILTER_BAND | FILTER_HIGH, 160, 5, 0, {0, 9, 0, 6}, 0, 0, 10}))},

    // ---- Effects ---- Also made for middle C.
    {"Effects",
     poly("Laser", osc(WAVE_PULSE, {0, 8, 0, 4}, kDry, -12, 0, 1200), kNoFilter, kStill,
          {8, 18, {{STEP_SAME, 48}, {STEP_SAME, 41}, {STEP_SAME, 34},
                   {STEP_SAME, 27}, {STEP_SAME, 20}, {STEP_SAME, 13},
                   {STEP_SAME, 7}, {STEP_SAME, 3}}})},
    {"Effects",
     poly("Coin", osc(WAVE_PULSE, {0, 10, 0, 6}, kDry, 28, 0, 500), kNoFilter, kStill,
          {1, 75, {{STEP_SAME, -5}}})},
    {"Effects",
     stack("Explosion", MODE_STACK2, osc(WAVE_NOISE, {0, 12, 0, 11}, kFilt),
           osc(WAVE_NOISE, {0, 11, 0, 11}, kFilt, -17), kUnused,
           {FILTER_LOW, 60, 4, 1500, {0, 9, 0, 10}, 0, 0, 10}, kStill,
           {3, 20, {{WAVE_NOISE, 36}, {WAVE_NOISE, 24}, {WAVE_NOISE, 12}}})},
    // Hold the key for these two. They move by themselves.
    {"Effects",
     poly("Wind", osc(WAVE_NOISE, {12, 0, 15, 12}, kFilt, 36),
          {FILTER_BAND, 480, 14, 0, {0, 9, 0, 6}, 0, 28, 2})},
    {"Effects",
     poly("Helicopter", osc(WAVE_NOISE, {8, 0, 15, 9}, kFilt, 5),
          {FILTER_LOW, 130, 7, 0, {0, 9, 0, 6}, 0, 22, 110})},

    // ---- Poly synths ---- One voice for each note, so they play chords. What a
    // big synthesizer does with several oscillators a note comes from the pulse
    // width, the filter and the attack steps here. New sounds go to the end of
    // this list: boards and their saved buttons know the others by their place.
    // Keys 43 to 84.
    {"Poly synths", touch(35, 20,
     poly("Warm Pad", osc(WAVE_SAW, {9, 10, 15, 10}, kFilt),
          {FILTER_LOW, 230, 2, 330, {10, 10, 9, 10}, 45, 6, 3},
          {4, 46, 45, 0, ARP_OFF, 25}))},
    // Keys 43 to 88. The width of the pulse never stands still.
    {"Poly synths", touch(35, 15,
     poly("PWM Strings", osc(WAVE_PULSE, {8, 9, 12, 9}, kFilt, 0, 0, 2048, 75, 5),
          {FILTER_LOW, 620, 0, 0, {0, 9, 0, 6}, 45, 0, 10},
          {5, 52, 35, 0, ARP_OFF, 25}))},
    // Keys 36 to 91.
    {"Poly synths", touch(40, 25,
     poly("Soft Saw", osc(WAVE_SAW, {3, 9, 15, 7}, kFilt),
          {FILTER_LOW, 330, 3, 280, {3, 9, 6, 7}, 55, 0, 10},
          {8, 54, 35, 0, ARP_OFF, 25}))},
    // Keys 55 to 91. Thin and clear, with two high partials at the start.
    {"Poly synths", touch(60, 0,
     poly("Glass Keys", osc(WAVE_PULSE, {0, 10, 3, 9}, kFilt, 0, 0, 400, 12, 4),
          {FILTER_BAND | FILTER_HIGH, 420, 5, 0, {0, 9, 0, 6}, 60, 0, 10}, kStill,
          {2, 11, {{WAVE_TRIANGLE, 31}, {WAVE_TRIANGLE, 24}}}))},
    // Keys 43 to 79. Every chord opens like a horn section.
    {"Poly synths", touch(45, 30,
     poly("Poly Brass", osc(WAVE_PULSE, {3, 9, 13, 5}, kFilt, 0, 0, 1500, 22, 7),
          {FILTER_LOW, 70, 5, 880, {6, 9, 7, 6}, 35, 0, 10},
          {6, 52, 40, 0, ARP_OFF, 25}, {1, 16, {{STEP_SAME, -1}}}))},
    // Keys 43 to 91.
    {"Poly synths", touch(55, 30,
     poly("Poly Pluck", osc(WAVE_PULSE, {0, 10, 0, 8}, kFilt, 0, 0, 1200, 40, 12),
          {FILTER_LOW, 110, 9, 1000, {0, 8, 0, 7}, 45, 0, 10}))},
    // Keys 36 to 79. Hold it: the filter takes a second to open and three to close.
    {"Poly synths", touch(30, 20,
     poly("Sweep Pad", osc(WAVE_SAW, {8, 10, 12, 11}, kFilt),
          {FILTER_LOW, 60, 11, 1000, {12, 12, 5, 11}, 25, 0, 10}))},
    // Keys 36 to 79. Jumps an octave 50 times a second, which sounds like two voices.
    {"Poly synths", touch(40, 0,
     poly("Octave Synth", osc(WAVE_PULSE, {1, 9, 10, 6}, kDry, 0, 0, 1400, 35, 6), kNoFilter,
          {0, 55, 0, 0, ARP_OCTAVE, 50}))},
};

constexpr size_t kCount = sizeof(kPresets) / sizeof(kPresets[0]);
static_assert(kCount <= kInstrumentSlots, "every preset needs a slot");

}  // namespace

size_t preset_count() { return kCount; }

const Preset &preset(size_t index) { return kPresets[index < kCount ? index : 0]; }

}  // namespace qsid
