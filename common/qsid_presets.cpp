/*
 * File: qsid_presets.cpp
 * Description: The factory sounds. All of it is constant data in flash.
 *   Cutoff values are set for the 8580 filter, which is what the keyboard uses
 *   unless the user picks the 6581. On a 6581 they come out darker.
 * Status: complete, levels and filter settings still to be tuned by ear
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

constexpr Preset kPresets[] = {
    {"Keys", poly("Piano", osc(WAVE_PULSE, {0, 10, 0, 6}, kFilt, 0, 0, 1200, 8, 4),
                  {FILTER_LOW, 320, 2, 900, {0, 9, 2, 6}, 45, 0, 10})},
    {"Keys", poly("Bright Piano", osc(WAVE_PULSE, {0, 10, 0, 5}, kDry, 0, 0, 700, 6, 3),
                  kNoFilter, kStill, {1, 8, {{WAVE_SAW, 12}}})},
    {"Keys", poly("E-Piano", osc(WAVE_TRIANGLE, {0, 10, 3, 7}), kNoFilter,
                  {5, 48, 40, 0, ARP_OFF, 25},
                  {3, 8, {{WAVE_PULSE, 24}, {WAVE_TRIANGLE, 36}, {WAVE_TRIANGLE, 24}}})},
    {"Keys", poly("Clavinet", osc(WAVE_PULSE, {0, 9, 0, 2}, kFilt, 0, 0, 480),
                  {FILTER_LOW | FILTER_BAND, 500, 9, 700, {0, 7, 0, 3}, 40, 0, 10})},
    {"Keys", poly("Harpsichord", osc(WAVE_PULSE, {0, 9, 0, 4}, kDry, 0, 0, 280),
                  kNoFilter, kStill, {2, 8, {{WAVE_SAW, 24}, {WAVE_PULSE, 12}}})},

    {"Organ", poly("Organ", osc(WAVE_PULSE, {1, 0, 15, 2}, kFilt),
                   {FILTER_LOW, 420, 0, 0, {0, 9, 0, 6}, 60, 0, 10},
                   {7, 62, 0, 0, ARP_OFF, 25}, {1, 6, {{WAVE_PULSE, 19}}})},
    {"Organ", stack("Drawbars", MODE_STACK3, osc(WAVE_TRIANGLE, {1, 0, 15, 2}),
                    osc(WAVE_TRIANGLE, {1, 0, 15, 2}, kDry, 12),
                    osc(WAVE_PULSE, {1, 0, 10, 2}, kDry, 19, 2), kNoFilter,
                    {6, 65, 0, 0, ARP_OFF, 25})},
    {"Organ", stack("Church Organ", MODE_STACK3, osc(WAVE_PULSE, {5, 0, 15, 9}, kFilt),
                    osc(WAVE_PULSE, {6, 0, 13, 9}, kFilt, -12, 4),
                    osc(WAVE_TRIANGLE, {5, 0, 15, 9}, kDry, 12, -3),
                    {FILTER_LOW, 520, 1, 0, {0, 9, 0, 6}, 30, 0, 10})},

    {"Brass", poly("Brass", osc(WAVE_SAW, {4, 9, 11, 5}, kFilt),
                   {FILTER_LOW, 110, 4, 620, {5, 8, 8, 6}, 40, 0, 10},
                   {8, 52, 35, 0, ARP_OFF, 25})},
    {"Brass", stack("Brass Section", MODE_STACK3,
                    osc(WAVE_SAW, {4, 9, 12, 6}, kFilt, 0, -7),
                    osc(WAVE_SAW, {5, 9, 12, 6}, kFilt, 0, 8),
                    osc(WAVE_SAW, {4, 9, 10, 6}, kFilt, -12, 2),
                    {FILTER_LOW, 90, 5, 800, {6, 9, 9, 7}, 30, 0, 10},
                    {7, 50, 40, 0, ARP_OFF, 25})},
    {"Brass", stack("Synth Horn", MODE_STACK2, osc(WAVE_SAW, {3, 9, 10, 5}, kFilt),
                    osc(WAVE_PULSE, {4, 9, 10, 5}, kFilt, 0, 6, 1500, 20, 8),
                    osc(WAVE_SAW, {3, 9, 10, 5}, kFilt, -12),
                    {FILTER_LOW, 150, 3, 450, {4, 9, 7, 5}, 50, 0, 10},
                    {10, 55, 30, 4, ARP_OFF, 25})},

    {"Strings and pads",
     poly("Strings", osc(WAVE_PULSE, {9, 9, 12, 9}, kDry, 0, 0, 2048, 45, 6),
          kNoFilter, {6, 50, 30, 0, ARP_OFF, 25})},
    {"Strings and pads",
     stack("String Machine", MODE_STACK3, osc(WAVE_SAW, {9, 9, 12, 10}, kFilt, 0, -9),
           osc(WAVE_SAW, {9, 9, 12, 10}, kFilt, 0, 9),
           osc(WAVE_SAW, {9, 9, 10, 10}, kFilt, 12, 3),
           {FILTER_LOW, 700, 1, 0, {0, 9, 0, 6}, 30, 10, 3},
           {5, 52, 25, 0, ARP_OFF, 25})},
    {"Strings and pads",
     stack("Slow Pad", MODE_STACK3,
           osc(WAVE_PULSE, {11, 10, 12, 11}, kFilt, 0, -6, 2048, 40, 3),
           osc(WAVE_PULSE, {11, 10, 12, 11}, kFilt, 0, 7, 1600, 35, 4),
           osc(WAVE_TRIANGLE, {10, 10, 13, 11}, kDry, -12),
           {FILTER_LOW, 360, 6, 300, {12, 12, 8, 11}, 20, 18, 2})},
    {"Strings and pads",
     stack("Choir", MODE_STACK3,
           osc(WAVE_PULSE, {9, 9, 12, 9}, kFilt, 0, -8, 900, 12, 5),
           osc(WAVE_PULSE, {9, 9, 12, 9}, kFilt, 0, 8, 1100, 12, 6),
           osc(WAVE_TRIANGLE, {9, 9, 9, 9}),
           {FILTER_BAND, 150, 9, 0, {0, 9, 0, 6}, 25, 4, 4},
           {14, 52, 35, 0, ARP_OFF, 25})},
    {"Strings and pads",
     poly("Flute", osc(WAVE_TRIANGLE, {5, 8, 12, 5}), kNoFilter,
          {14, 50, 35, 0, ARP_OFF, 25},
          {2, 12, {{WAVE_NOISE, 24}, {WAVE_TRIANGLE, 12}}})},

    {"Bass", stack("Synth Bass", MODE_STACK2, osc(WAVE_SAW, {0, 9, 8, 4}, kFilt, -12),
                   osc(WAVE_PULSE, {0, 9, 8, 4}, kFilt, -12, 6),
                   osc(WAVE_TRIANGLE, {0, 9, 10, 4}, kDry, -24),
                   {FILTER_LOW, 60, 8, 620, {0, 8, 1, 5}, 25, 0, 10})},
    {"Bass", stack("Acid Bass", MODE_STACK2, osc(WAVE_SAW, {0, 9, 9, 3}, kFilt, -12),
                   kUnused, kUnused, {FILTER_LOW, 50, 15, 800, {0, 8, 0, 4}, 20, 0, 10},
                   {0, 55, 0, 6, ARP_OFF, 25})},
    {"Bass", poly("PWM Bass", osc(WAVE_PULSE, {0, 9, 10, 4}, kFilt, -12, 0, 1400, 35, 9),
                  {FILTER_LOW, 200, 4, 350, {0, 8, 2, 4}, 30, 0, 10})},
    {"Bass", poly("Slap Bass", osc(WAVE_TRIANGLE_SAW, {0, 9, 4, 3}, kDry, -12),
                  kNoFilter, kStill,
                  {3, 8, {{WAVE_NOISE, 36}, {WAVE_PULSE, 12}, {WAVE_PULSE, 0}}})},
    {"Bass", stack("Wobble Bass", MODE_STACK2, osc(WAVE_SAW, {0, 9, 13, 4}, kFilt, -12, -5),
                   osc(WAVE_PULSE, {0, 9, 13, 4}, kFilt, -24, 5),
                   osc(WAVE_SAW, {0, 9, 13, 4}, kFilt, -12, 5),
                   {FILTER_LOW, 420, 13, 0, {0, 9, 0, 6}, 0, 38, 30})},

    {"Lead", stack("Square Lead", MODE_STACK2,
                   osc(WAVE_PULSE, {1, 9, 11, 5}, kDry, 0, 0, 2048, 10, 10),
                   osc(WAVE_PULSE, {1, 9, 9, 5}, kDry, 0, 9, 1700, 15, 7),
                   osc(WAVE_PULSE, {1, 9, 8, 5}, kDry, 12, -6), kNoFilter,
                   {16, 58, 25, 3, ARP_OFF, 25})},
    {"Lead", stack("Saw Lead", MODE_STACK3, osc(WAVE_SAW, {1, 9, 12, 6}, kFilt, 0, -8),
                   osc(WAVE_SAW, {1, 9, 12, 6}, kFilt, 0, 8),
                   osc(WAVE_PULSE, {1, 9, 9, 6}, kFilt, -12, 0, 1800),
                   {FILTER_LOW, 600, 6, 700, {2, 9, 4, 6}, 40, 0, 10},
                   {14, 56, 30, 4, ARP_OFF, 25})},
    // Oscillator 3 is the silent sync master. The table sweeps the pitch of
    // oscillator 1 against it, which gives the tearing sound.
    {"Lead", stack("Sync Lead", MODE_STACK3, osc(WAVE_SAW, {0, 9, 12, 6}, kSync, 7),
                   osc(WAVE_SAW, {0, 9, 7, 6}, kDry, 0, 6), kUnused, kNoFilter,
                   {12, 56, 30, 0, ARP_OFF, 25},
                   {8, 28, {{STEP_SAME, 24}, {STEP_SAME, 20}, {STEP_SAME, 17},
                            {STEP_SAME, 14}, {STEP_SAME, 11}, {STEP_SAME, 8},
                            {STEP_SAME, 5}, {STEP_SAME, 2}}})},
    {"Lead", stack("Filter Sweep", MODE_STACK3, osc(WAVE_SAW, {1, 10, 13, 9}, kFilt, 0, -6),
                   osc(WAVE_SAW, {1, 10, 13, 9}, kFilt, 0, 7),
                   osc(WAVE_PULSE, {1, 10, 12, 9}, kFilt, -12, 0, 2048, 30, 4),
                   {FILTER_LOW, 30, 13, 1500, {12, 12, 2, 10}, 0, 0, 10})},

    {"Plucked and struck", poly("Pluck", osc(WAVE_SAW, {0, 9, 0, 6}, kFilt),
                                {FILTER_LOW, 80, 5, 1100, {0, 8, 0, 6}, 40, 0, 10})},
    {"Plucked and struck",
     poly("Harp", osc(WAVE_TRIANGLE, {0, 10, 0, 9}), kNoFilter, kStill,
          {2, 8, {{WAVE_PULSE, 12}, {WAVE_PULSE, 0}}})},
    {"Plucked and struck",
     poly("Marimba", osc(WAVE_TRIANGLE, {0, 8, 0, 6}), kNoFilter, kStill,
          {2, 10, {{WAVE_TRIANGLE, 36}, {WAVE_TRIANGLE, 24}}})},
    {"Plucked and struck",
     stack("Bells", MODE_STACK2, osc(WAVE_TRIANGLE, {0, 9, 0, 8}, kDry, 19, 31),
           osc(WAVE_TRIANGLE, {0, 11, 0, 10}, kRing),
           osc(WAVE_TRIANGLE, {0, 10, 0, 9}, kRing, 12, 13))},
    {"Plucked and struck",
     poly("Music Box", osc(WAVE_TRIANGLE, {0, 10, 0, 9}, kDry, 12), kNoFilter, kStill,
          {2, 6, {{WAVE_PULSE, 24}, {WAVE_TRIANGLE, 31}}})},

    {"Arpeggio", poly("Arp Major", osc(WAVE_PULSE, {0, 9, 9, 6}, kDry, 0, 0, 1500, 30, 7),
                      kNoFilter, {0, 55, 0, 0, ARP_MAJOR, 50})},
    {"Arpeggio", poly("Arp Minor", osc(WAVE_PULSE, {0, 9, 9, 6}, kDry, 0, 0, 1500, 30, 7),
                      kNoFilter, {0, 55, 0, 0, ARP_MINOR, 50})},
    {"Arpeggio", stack("Arp Sweep", MODE_STACK2, osc(WAVE_SAW, {0, 10, 11, 8}, kFilt),
                       osc(WAVE_PULSE, {0, 10, 11, 8}, kFilt, -12, 7, 2048, 25, 5),
                       osc(WAVE_SAW, {0, 10, 11, 8}, kFilt, 12),
                       {FILTER_LOW, 260, 11, 0, {0, 9, 0, 6}, 0, 22, 2},
                       {0, 55, 0, 0, ARP_MINOR_OCTAVE, 12})},

    // Made to be played around middle C.
    {"Drums and effects",
     poly("Kick", osc(WAVE_TRIANGLE, {0, 8, 0, 7}, kDry, -24), kNoFilter, kStill,
          {8, 8, {{WAVE_NOISE, 48}, {WAVE_PULSE, 26}, {WAVE_TRIANGLE, 22},
                  {WAVE_TRIANGLE, 17}, {WAVE_TRIANGLE, 12}, {WAVE_TRIANGLE, 8},
                  {WAVE_TRIANGLE, 5}, {WAVE_TRIANGLE, 2}}})},
    {"Drums and effects",
     poly("Snare", osc(WAVE_NOISE, {0, 8, 0, 6}, kDry, 24), kNoFilter, kStill,
          {5, 10, {{WAVE_NOISE, 12}, {WAVE_TRIANGLE, -22}, {WAVE_PULSE, -27},
                   {WAVE_NOISE, 6}, {WAVE_TRIANGLE, -31}}})},
    {"Drums and effects",
     poly("Closed Hat", osc(WAVE_NOISE, {0, 4, 0, 3}, kFilt, 46),
          {FILTER_HIGH, 1500, 3, 0, {0, 9, 0, 6}, 0, 0, 10})},
    {"Drums and effects",
     poly("Open Hat", osc(WAVE_NOISE, {0, 9, 0, 8}, kFilt, 46),
          {FILTER_HIGH, 1400, 3, 0, {0, 9, 0, 6}, 0, 0, 10})},
    {"Drums and effects",
     poly("Tom", osc(WAVE_TRIANGLE, {0, 9, 0, 8}, kDry, -12), kNoFilter, kStill,
          {8, 14, {{WAVE_NOISE, 24}, {WAVE_PULSE, 12}, {WAVE_TRIANGLE, 10},
                   {WAVE_TRIANGLE, 8}, {WAVE_TRIANGLE, 6}, {WAVE_TRIANGLE, 4},
                   {WAVE_TRIANGLE, 2}, {WAVE_TRIANGLE, 1}}})},
    {"Drums and effects",
     poly("Clap", osc(WAVE_NOISE, {0, 8, 0, 7}, kFilt, 20),
          {FILTER_BAND, 260, 7, 0, {0, 9, 0, 6}, 0, 0, 10}, kStill,
          {6, 8, {{STEP_SAME, 0}, {STEP_SILENT, 0}, {STEP_SAME, 2},
                  {STEP_SILENT, 0}, {STEP_SAME, -2}, {STEP_SILENT, 0}}})},
    {"Drums and effects",
     poly("Laser", osc(WAVE_PULSE, {0, 8, 0, 4}, kDry, -12, 0, 1200), kNoFilter, kStill,
          {8, 18, {{STEP_SAME, 48}, {STEP_SAME, 41}, {STEP_SAME, 34},
                   {STEP_SAME, 27}, {STEP_SAME, 20}, {STEP_SAME, 13},
                   {STEP_SAME, 7}, {STEP_SAME, 3}}})},
};

constexpr size_t kCount = sizeof(kPresets) / sizeof(kPresets[0]);
static_assert(kCount <= kInstrumentSlots, "every preset needs a slot");

}  // namespace

size_t preset_count() { return kCount; }

const Preset &preset(size_t index) { return kPresets[index < kCount ? index : 0]; }

}  // namespace qsid
