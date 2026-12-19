/*
 * File: qsid_instrument.cpp
 * Description: Field tables for the instrument and part blobs, range checks
 *   and defaults.
 * Status: complete for blob format 1
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "qsid_instrument.h"

#include <string.h>

namespace qsid {

namespace {

constexpr const char *kModeNames[] = {"Poly: 1 voice per note, 3 notes",
                                      "Stack of 2 voices, 1 note",
                                      "Stack of 3 voices, 1 note"};
constexpr const char *kWaveNames[] = {
    "Silent",           "Triangle",    "Saw",
    "Triangle + saw",   "Pulse",       "Pulse + triangle",
    "Pulse + saw",      "Pulse + triangle + saw", "Noise"};
constexpr const char *kStepWaveNames[] = {
    "Same as oscillator", "Triangle", "Saw",
    "Triangle + saw",     "Pulse",    "Pulse + triangle",
    "Pulse + saw",        "Pulse + triangle + saw", "Noise", "Silent"};
constexpr const char *kOffOn[] = {"Off", "On"};
constexpr const char *kFilterModeNames[] = {
    "None (filtered sound is silent)", "Low pass",  "Band pass",
    "Low + band pass",                 "High pass", "Notch (low + high pass)",
    "Band + high pass",                "All three"};
constexpr const char *kAttackNames[] = {
    "2 ms",   "8 ms",   "16 ms",  "24 ms",  "38 ms", "56 ms", "68 ms", "80 ms",
    "100 ms", "250 ms", "500 ms", "800 ms", "1 s",   "3 s",   "5 s",   "8 s"};
constexpr const char *kDecayNames[] = {
    "6 ms",   "24 ms",  "48 ms", "72 ms", "114 ms", "168 ms", "204 ms", "240 ms",
    "300 ms", "750 ms", "1.5 s", "2.4 s", "3 s",    "9 s",    "15 s",   "24 s"};
constexpr const char *kArpNames[] = {
    "Off",              "Octave",         "Fifth",
    "Major chord",      "Minor chord",    "Major + octave",
    "Minor + octave",   "Sus 4 chord",    "Diminished chord",
    "Seventh chord",    "Minor seventh chord"};
constexpr const char *kChannelNames[] = {"Any", "1",  "2",  "3",  "4",  "5",
                                         "6",   "7",  "8",  "9",  "10", "11",
                                         "12",  "13", "14", "15", "16"};
constexpr const char *kVoiceMaskNames[] = {
    "Voice 1",        "Voice 2",        "Voices 1 and 2", "Voice 3",
    "Voices 1 and 3", "Voices 2 and 3", "All 3 voices"};

constexpr uint16_t kAttackMs[16] = {2,   8,   16,  24,  38,   56,   68,   80,
                                    100, 250, 500, 800, 1000, 3000, 5000, 8000};
constexpr uint16_t kDecayMs[16] = {6,   24,  48,   72,   114,  168,  204,   240,
                                   300, 750, 1500, 2400, 3000, 9000, 15000, 24000};

#define AT(member) static_cast<uint8_t>(offsetof(Instrument, member))
#define OSC_AT(n, member)                                          \
  static_cast<uint8_t>(offsetof(Instrument, osc) +                 \
                       ((n) - 1) * sizeof(Oscillator) +            \
                       offsetof(Oscillator, member))
#define STEP_AT(n, member)                                         \
  static_cast<uint8_t>(offsetof(Instrument, steps) +               \
                       ((n) - 1) * sizeof(AttackStep) +            \
                       offsetof(AttackStep, member))
#define PART_AT(member) static_cast<uint8_t>(offsetof(Part, member))

#define OSC_FIELDS(n, title)                                                \
  {"osc" #n "_wave", "Waveform", title, "", kWaveNames, OSC_AT(n, wave),    \
   FIELD_U8, CTRL_SELECT, 0, 0, 8},                                         \
  {"osc" #n "_pulse_width", "Pulse width", title, "", nullptr,              \
   OSC_AT(n, pulse_width), FIELD_U16, CTRL_SLIDER, 0, 0, 4095},             \
  {"osc" #n "_pwm_depth", "Pulse width sweep depth", title, "%", nullptr,   \
   OSC_AT(n, pwm_depth), FIELD_U8, CTRL_SLIDER, 0, 0, 100},                 \
  {"osc" #n "_pwm_rate", "Pulse width sweep rate", title, "Hz", nullptr,    \
   OSC_AT(n, pwm_rate), FIELD_U8, CTRL_SLIDER, 1, 0, 200},                  \
  {"osc" #n "_attack", "Attack", title, "", kAttackNames, OSC_AT(n, attack), \
   FIELD_U8, CTRL_SLIDER, 0, 0, 15},                                        \
  {"osc" #n "_decay", "Decay", title, "", kDecayNames, OSC_AT(n, decay),    \
   FIELD_U8, CTRL_SLIDER, 0, 0, 15},                                        \
  {"osc" #n "_sustain", "Sustain level", title, "", nullptr,                \
   OSC_AT(n, sustain), FIELD_U8, CTRL_SLIDER, 0, 0, 15},                    \
  {"osc" #n "_release", "Release", title, "", kDecayNames,                  \
   OSC_AT(n, release), FIELD_U8, CTRL_SLIDER, 0, 0, 15},                    \
  {"osc" #n "_semitones", "Pitch", title, "semitones", nullptr,             \
   OSC_AT(n, semitones), FIELD_S8, CTRL_SLIDER, 0, -48, 48},                \
  {"osc" #n "_cents", "Fine pitch", title, "cents", nullptr,                \
   OSC_AT(n, cents), FIELD_S8, CTRL_SLIDER, 0, -100, 100},                  \
  {"osc" #n "_filter", "Through the filter", title, "", kOffOn,             \
   OSC_AT(n, filter), FIELD_U8, CTRL_TOGGLE, 0, 0, 1},                      \
  {"osc" #n "_ring", "Ring modulation", title, "", kOffOn, OSC_AT(n, ring), \
   FIELD_U8, CTRL_TOGGLE, 0, 0, 1},                                         \
  {"osc" #n "_sync", "Hard sync", title, "", kOffOn, OSC_AT(n, sync),       \
   FIELD_U8, CTRL_TOGGLE, 0, 0, 1}

#define STEP_FIELDS(n)                                                     \
  {"step" #n "_wave", "Step " #n " waveform", "Attack table", "",          \
   kStepWaveNames, STEP_AT(n, wave), FIELD_U8, CTRL_SELECT, 0, 0, 9},      \
  {"step" #n "_pitch", "Step " #n " pitch", "Attack table", "semitones",   \
   nullptr, STEP_AT(n, pitch), FIELD_S8, CTRL_SLIDER, 0, -60, 60}

constexpr Field kInstrumentFields[] = {
    {"name", "Name", "Sound", "", nullptr, AT(name), FIELD_TEXT, CTRL_TEXT, 0, 0,
     kNameSize - 1},
    {"mode", "Voices", "Sound", "", kModeNames, AT(mode), FIELD_U8, CTRL_SELECT,
     0, 0, 2},
    OSC_FIELDS(1, "Oscillator 1"),
    OSC_FIELDS(2, "Oscillator 2"),
    OSC_FIELDS(3, "Oscillator 3"),
    {"filter_mode", "Type", "Filter", "", kFilterModeNames, AT(filter_mode),
     FIELD_U8, CTRL_SELECT, 0, 0, 7},
    {"cutoff", "Cutoff", "Filter", "", nullptr, AT(cutoff), FIELD_U16,
     CTRL_SLIDER, 0, 0, 2047},
    {"resonance", "Resonance", "Filter", "", nullptr, AT(resonance), FIELD_U8,
     CTRL_SLIDER, 0, 0, 15},
    {"filter_amount", "Envelope amount", "Filter", "", nullptr,
     AT(filter_amount), FIELD_S16, CTRL_SLIDER, 0, -2047, 2047},
    {"filter_attack", "Envelope attack", "Filter", "", kAttackNames,
     AT(filter_attack), FIELD_U8, CTRL_SLIDER, 0, 0, 15},
    {"filter_decay", "Envelope decay", "Filter", "", kDecayNames,
     AT(filter_decay), FIELD_U8, CTRL_SLIDER, 0, 0, 15},
    {"filter_sustain", "Envelope sustain level", "Filter", "", nullptr,
     AT(filter_sustain), FIELD_U8, CTRL_SLIDER, 0, 0, 15},
    {"filter_release", "Envelope release", "Filter", "", kDecayNames,
     AT(filter_release), FIELD_U8, CTRL_SLIDER, 0, 0, 15},
    {"filter_lfo_depth", "Sweep depth", "Filter", "%", nullptr,
     AT(filter_lfo_depth), FIELD_U8, CTRL_SLIDER, 0, 0, 100},
    {"filter_lfo_rate", "Sweep rate", "Filter", "Hz", nullptr,
     AT(filter_lfo_rate), FIELD_U8, CTRL_SLIDER, 1, 0, 200},
    {"key_track", "Follow the keyboard", "Filter", "%", nullptr, AT(key_track),
     FIELD_U8, CTRL_SLIDER, 0, 0, 100},
    {"velocity_loudness", "Softer keys are quieter", "Playing hard or soft", "%",
     nullptr, AT(velocity_loudness), FIELD_U8, CTRL_SLIDER, 0, 0, 100},
    {"velocity_brightness", "Softer keys are darker", "Playing hard or soft",
     "%", nullptr, AT(velocity_brightness), FIELD_U8, CTRL_SLIDER, 0, 0, 100},
    {"vibrato_depth", "Vibrato depth", "Vibrato and glide", "cents", nullptr,
     AT(vibrato_depth), FIELD_U8, CTRL_SLIDER, 0, 0, 100},
    {"vibrato_rate", "Vibrato rate", "Vibrato and glide", "Hz", nullptr,
     AT(vibrato_rate), FIELD_U8, CTRL_SLIDER, 1, 0, 200},
    {"vibrato_delay", "Vibrato delay", "Vibrato and glide", "s", nullptr,
     AT(vibrato_delay), FIELD_U8, CTRL_SLIDER, 2, 0, 255},
    {"glide", "Glide time", "Vibrato and glide", "s", nullptr, AT(glide),
     FIELD_U8, CTRL_SLIDER, 2, 0, 255},
    {"arp_pattern", "Pattern", "Arpeggio", "", kArpNames, AT(arp_pattern),
     FIELD_U8, CTRL_SELECT, 0, 0, ARP_PATTERN_COUNT - 1},
    {"arp_rate", "Speed", "Arpeggio", "notes per second", nullptr, AT(arp_rate),
     FIELD_U8, CTRL_SLIDER, 0, 1, 100},
    {"attack_steps", "Steps used", "Attack table", "", nullptr,
     AT(attack_steps), FIELD_U8, CTRL_SLIDER, 0, 0, kAttackSteps},
    {"attack_step_ms", "Step length", "Attack table", "ms", nullptr,
     AT(attack_step_ms), FIELD_U8, CTRL_SLIDER, 0, 5, 100},
    STEP_FIELDS(1),
    STEP_FIELDS(2),
    STEP_FIELDS(3),
    STEP_FIELDS(4),
    STEP_FIELDS(5),
    STEP_FIELDS(6),
    STEP_FIELDS(7),
    STEP_FIELDS(8),
};

constexpr Field kPartFields[] = {
    {"enabled", "On", "Part", "", kOffOn, PART_AT(enabled), FIELD_U8,
     CTRL_TOGGLE, 0, 0, 1},
    {"sid", "SID", "Part", "", nullptr, PART_AT(sid), FIELD_U8, CTRL_SLIDER, 0,
     0, kSidCount - 1},
    {"slot", "Instrument", "Part", "", nullptr, PART_AT(slot), FIELD_U8,
     CTRL_SELECT, 0, 0, kInstrumentSlots - 1},
    {"voices", "SID voices", "Part", "", kVoiceMaskNames, PART_AT(voices),
     FIELD_U8, CTRL_SELECT, 0, 1, 7},
    {"channel", "MIDI channel", "Part", "", kChannelNames, PART_AT(channel),
     FIELD_U8, CTRL_SELECT, 0, 0, 16},
    {"key_low", "Lowest key", "Part", "", nullptr, PART_AT(key_low), FIELD_U8,
     CTRL_SLIDER, 0, 0, 127},
    {"key_high", "Highest key", "Part", "", nullptr, PART_AT(key_high), FIELD_U8,
     CTRL_SLIDER, 0, 0, 127},
    {"transpose", "Transpose", "Part", "semitones", nullptr, PART_AT(transpose),
     FIELD_S8, CTRL_SLIDER, 0, -48, 48},
};

#undef AT
#undef OSC_AT
#undef STEP_AT
#undef PART_AT
#undef OSC_FIELDS
#undef STEP_FIELDS

constexpr FieldTable kInstrumentTable = {
    kInstrumentFields, sizeof(kInstrumentFields) / sizeof(kInstrumentFields[0])};
constexpr FieldTable kPartTable = {kPartFields,
                                   sizeof(kPartFields) / sizeof(kPartFields[0])};

struct ArpShape {
  uint8_t count;
  uint8_t offsets[4];
};
constexpr ArpShape kArpShapes[] = {
    {1, {0, 0, 0, 0}},  {2, {0, 12, 0, 0}}, {2, {0, 7, 0, 0}},
    {3, {0, 4, 7, 0}},  {3, {0, 3, 7, 0}},  {4, {0, 4, 7, 12}},
    {4, {0, 3, 7, 12}}, {3, {0, 5, 7, 0}},  {3, {0, 3, 6, 0}},
    {4, {0, 4, 7, 10}}, {4, {0, 3, 7, 10}}};
static_assert(sizeof(kArpShapes) / sizeof(kArpShapes[0]) == ARP_PATTERN_COUNT,
              "one shape per pattern");

// A name list that is too short would be read past its end by the editor.
template <size_t N>
constexpr size_t count_of(const char *const (&)[N]) {
  return N;
}
static_assert(count_of(kModeNames) == 3, "one name per value");
static_assert(count_of(kWaveNames) == 9, "one name per value");
static_assert(count_of(kStepWaveNames) == 10, "one name per value");
static_assert(count_of(kOffOn) == 2, "one name per value");
static_assert(count_of(kFilterModeNames) == 8, "one name per value");
static_assert(count_of(kAttackNames) == 16, "one name per value");
static_assert(count_of(kDecayNames) == 16, "one name per value");
static_assert(count_of(kArpNames) == ARP_PATTERN_COUNT, "one name per value");
static_assert(count_of(kChannelNames) == 17, "one name per value");
static_assert(count_of(kVoiceMaskNames) == 7, "one name per value");

bool printable(char c) { return c >= 0x20 && c <= 0x7E; }

bool in_range(const FieldTable &table, const void *blob) {
  for (const Field &f : table) {
    if (f.type == FIELD_TEXT) continue;
    const int32_t v = field_get(f, blob);
    if (v < f.min || v > f.max) return false;
  }
  return true;
}

void clamp_fields(const FieldTable &table, void *blob) {
  for (const Field &f : table) {
    if (f.type != FIELD_TEXT) field_set(f, blob, field_get(f, blob));
  }
}

}  // namespace

FieldTable instrument_fields() { return kInstrumentTable; }
FieldTable part_fields() { return kPartTable; }

const Field *find_field(const FieldTable &table, const char *key) {
  if (key == nullptr) return nullptr;
  for (const Field &f : table) {
    if (strcmp(f.key, key) == 0) return &f;
  }
  return nullptr;
}

int32_t field_get(const Field &field, const void *blob) {
  const uint8_t *p = static_cast<const uint8_t *>(blob) + field.offset;
  switch (field.type) {
    case FIELD_U8: return p[0];
    case FIELD_S8: return static_cast<int8_t>(p[0]);
    case FIELD_U16: return get_u16(p);
    case FIELD_S16: return static_cast<int16_t>(get_u16(p));
    case FIELD_TEXT: break;
  }
  return 0;
}

int32_t field_set(const Field &field, void *blob, int32_t value) {
  if (field.type == FIELD_TEXT) return 0;
  if (value < field.min) value = field.min;
  if (value > field.max) value = field.max;
  uint8_t *p = static_cast<uint8_t *>(blob) + field.offset;
  if (field.type == FIELD_U8 || field.type == FIELD_S8) {
    p[0] = static_cast<uint8_t>(value);
  } else {
    put_u16(p, static_cast<uint16_t>(value));
  }
  return value;
}

void set_instrument_name(Instrument &instrument, const char *text) {
  // `text` may be the instrument's own name, so build the result apart.
  char clean[kNameSize] = {};
  for (size_t i = 0; i + 1 < kNameSize && text != nullptr && text[i] != 0; i++) {
    clean[i] = printable(text[i]) ? text[i] : '?';
  }
  memcpy(instrument.name, clean, kNameSize);
}

bool validate_instrument(const Instrument &instrument) {
  if (instrument.format != kInstrumentFormat) return false;
  size_t n = 0;
  while (n < kNameSize && instrument.name[n] != 0) {
    if (!printable(instrument.name[n])) return false;
    n++;
  }
  if (n == kNameSize) return false;
  return in_range(kInstrumentTable, &instrument);
}

bool validate_part(const Part &part) {
  return in_range(kPartTable, &part) &&
         part.key_low <= part.key_high;
}

bool clamp_instrument(Instrument &instrument) {
  const Instrument before = instrument;
  instrument.format = kInstrumentFormat;
  instrument.name[kNameSize - 1] = 0;
  set_instrument_name(instrument, instrument.name);
  clamp_fields(kInstrumentTable, &instrument);
  instrument.reserved = 0;
  return memcmp(&before, &instrument, sizeof(Instrument)) != 0;
}

bool clamp_part(Part &part) {
  const Part before = part;
  clamp_fields(kPartTable, &part);
  if (part.key_low > part.key_high) {
    const uint8_t low = part.key_high;
    part.key_high = part.key_low;
    part.key_low = low;
  }
  return memcmp(&before, &part, sizeof(Part)) != 0;
}

void default_instrument(Instrument &out) {
  memset(&out, 0, sizeof(out));
  out.format = kInstrumentFormat;
  set_instrument_name(out, "New sound");
  for (size_t i = 0; i < kOscCount; i++) {
    Oscillator &osc = out.osc[i];
    osc.wave = WAVE_SAW;
    osc.pulse_width = 2048;
    osc.attack = 1;
    osc.decay = 9;
    osc.sustain = 10;
    osc.release = 6;
    osc.pwm_rate = 10;
  }
  // Only heard in the stack modes: a light detune.
  out.osc[1].cents = 8;
  out.osc[2].cents = -8;
  out.cutoff = 1024;
  out.filter_mode = FILTER_LOW;
  out.filter_decay = 9;
  out.filter_release = 6;
  out.filter_lfo_rate = 10;
  out.vibrato_rate = 55;
  out.arp_rate = 25;
  out.attack_step_ms = 20;
}

void default_part(uint8_t index, Part &out) {
  memset(&out, 0, sizeof(out));
  out.enabled = index == 0 ? 1 : 0;
  out.slot = index < kInstrumentSlots ? index : 0;
  out.voices =
      index == 0 ? 7 : static_cast<uint8_t>(1u << (index % kVoicesPerSid));
  out.key_high = 127;
}

uint16_t attack_time_ms(uint8_t value) { return kAttackMs[value & 15]; }
uint16_t decay_time_ms(uint8_t value) { return kDecayMs[value & 15]; }

const uint8_t *arp_offsets(uint8_t pattern, uint8_t &count) {
  const ArpShape &shape = kArpShapes[pattern < ARP_PATTERN_COUNT ? pattern : 0];
  count = shape.count;
  return shape.offsets;
}

}  // namespace qsid
