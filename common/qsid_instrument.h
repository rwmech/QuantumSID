/*
 * File: qsid_instrument.h
 * Description: The instrument and part blobs that travel over the link, the
 *   field tables that describe them, and range checks. The module checks blobs
 *   with these tables and the web page builds its editor from them.
 * Status: complete for blob format 1
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_INSTRUMENT_H
#define QSID_INSTRUMENT_H

#include <stddef.h>
#include <stdint.h>

#include "qsid_protocol.h"

namespace qsid {

constexpr uint8_t kInstrumentFormat = 1;
constexpr size_t kNameSize = 16;  // 15 characters and a 0
constexpr size_t kOscCount = 3;
constexpr size_t kAttackSteps = 8;

enum VoiceMode : uint8_t {
  MODE_POLY = 0,    // one voice per note, uses oscillator 1 only
  MODE_STACK2 = 1,  // two voices on one note
  MODE_STACK3 = 2,  // three voices on one note
};

// The values are the SID's own waveform bits (the high half of its control
// register), so 3, 5, 6 and 7 are the combined waveforms. Noise together with
// another waveform locks up a real SID, so it is not a legal value.
enum Waveform : uint8_t {
  WAVE_SILENT = 0,
  WAVE_TRIANGLE = 1,
  WAVE_SAW = 2,
  WAVE_TRIANGLE_SAW = 3,
  WAVE_PULSE = 4,
  WAVE_PULSE_TRIANGLE = 5,
  WAVE_PULSE_SAW = 6,
  WAVE_PULSE_TRIANGLE_SAW = 7,
  WAVE_NOISE = 8,
};

// Waveform values in the attack table. 1 to 8 are the same as Waveform.
enum StepWaveform : uint8_t {
  STEP_SAME = 0,  // the oscillator's own waveform, only the pitch moves
  STEP_SILENT = 9,
};

// The SID's own mode bits ($D418 bits 4 to 6).
enum FilterMode : uint8_t {
  FILTER_NONE = 0,
  FILTER_LOW = 1,
  FILTER_BAND = 2,
  FILTER_HIGH = 4,
};

enum ArpPattern : uint8_t {
  ARP_OFF = 0,
  ARP_OCTAVE,
  ARP_FIFTH,
  ARP_MAJOR,
  ARP_MINOR,
  ARP_MAJOR_OCTAVE,
  ARP_MINOR_OCTAVE,
  ARP_SUS4,
  ARP_DIMINISHED,
  ARP_SEVENTH,
  ARP_MINOR_SEVENTH,
  ARP_PATTERN_COUNT
};

// Every member sits at its natural alignment, so there is no padding and the
// layout is the same on every little-endian target. A blob inside a payload is
// usually not aligned: always memcpy it into one of these first.
struct Oscillator {
  uint8_t wave;    // Waveform
  uint8_t ring;    // 1: ring modulated by the previous oscillator
  uint8_t sync;    // 1: hard synced to the previous oscillator
  uint8_t filter;  // 1: goes through the filter
  uint16_t pulse_width;  // 0 to 4095, 2048 is a square
  uint8_t attack;        // SID values 0 to 15 for all four
  uint8_t decay;
  uint8_t sustain;
  uint8_t release;
  int8_t semitones;
  int8_t cents;
  uint8_t pwm_depth;  // percent
  uint8_t pwm_rate;   // 0.1 Hz
};

struct AttackStep {
  uint8_t wave;  // StepWaveform
  int8_t pitch;  // semitones from the oscillator's own pitch
};

struct Instrument {
  uint8_t format;  // kInstrumentFormat
  char name[kNameSize];
  uint8_t mode;  // VoiceMode
  Oscillator osc[kOscCount];
  uint16_t cutoff;        // 0 to 2047, the SID's own scale
  uint8_t resonance;      // 0 to 15
  uint8_t filter_mode;    // FilterMode bits
  uint8_t filter_attack;  // SID time values 0 to 15
  uint8_t filter_decay;
  uint8_t filter_sustain;
  uint8_t filter_release;
  int16_t filter_amount;     // cutoff steps at the envelope's peak, signed
  uint8_t filter_lfo_depth;  // percent
  uint8_t filter_lfo_rate;   // 0.1 Hz
  uint8_t key_track;         // percent, 100 moves the cutoff with the pitch
  uint8_t vibrato_depth;     // cents
  uint8_t vibrato_rate;      // 0.1 Hz
  uint8_t vibrato_delay;     // 10 ms
  uint8_t glide;             // 10 ms
  uint8_t arp_pattern;       // ArpPattern
  uint8_t arp_rate;          // steps per second
  uint8_t attack_steps;      // how many of steps[] are used, 0 is off
  uint8_t attack_step_ms;    // length of one step
  AttackStep steps[kAttackSteps];  // oscillator 1 only
  // What the speed of the key does, percent. Full speed is always the sound as
  // it is, and softer keys take away from it. Older blobs have 0 here.
  uint8_t velocity_loudness;
  uint8_t velocity_brightness;
  uint8_t reserved;  // send as 0
};

constexpr size_t kInstrumentSize = 100;
static_assert(sizeof(Oscillator) == 14, "oscillator layout changed");
static_assert(sizeof(Instrument) == kInstrumentSize, "blob layout changed");
static_assert(kInstrumentSize + 1 <= kMaxPayload, "blob must fit one frame");

struct Part {
  uint8_t enabled;
  uint8_t sid;      // SID index, 0 for now
  uint8_t channel;  // MIDI channel 1 to 16, 0 for any
  uint8_t slot;     // instrument slot
  uint8_t voices;   // bit mask 1 to 7, bit 0 is voice 1
  uint8_t key_low;  // MIDI note, both ends are included
  uint8_t key_high;
  int8_t transpose;  // semitones
};

constexpr size_t kPartSize = 8;
static_assert(sizeof(Part) == kPartSize, "blob layout changed");

enum FieldType : uint8_t {
  FIELD_U8,
  FIELD_S8,
  FIELD_U16,
  FIELD_S16,
  FIELD_TEXT
};

// The control that suits the field in an editor.
enum FieldControl : uint8_t { CTRL_SLIDER, CTRL_SELECT, CTRL_TOGGLE, CTRL_TEXT };

struct Field {
  const char *key;    // stable id, lower case letters, digits and _ only
  const char *label;  // user-facing
  const char *group;  // user-facing, fields of a group are next to each other
  const char *unit;   // user-facing, "" if there is none
  // For a field with a name per value: names[value - min], max - min + 1 of
  // them. Null otherwise.
  const char *const *names;
  uint8_t offset;  // in the blob
  FieldType type;
  FieldControl control;
  uint8_t decimals;  // shown value = raw value / 10^decimals, in `unit`
  int16_t min;       // for FIELD_TEXT, max is the longest text allowed
  int16_t max;
};

struct FieldTable {
  const Field *fields;
  size_t count;
  const Field *begin() const { return fields; }
  const Field *end() const { return fields + count; }
};

FieldTable instrument_fields();
FieldTable part_fields();

// Null if there is no such key.
const Field *find_field(const FieldTable &table, const char *key);

// Read or write one number in a blob. `blob` needs no alignment. field_set
// clamps the value into range and returns what it stored. Both do nothing and
// return 0 for FIELD_TEXT.
int32_t field_get(const Field &field, const void *blob);
int32_t field_set(const Field &field, void *blob, int32_t value);

// Stores `text` as the instrument's name: at most 15 characters, anything
// outside printable ASCII becomes '?', and the rest of the field is zeroed.
void set_instrument_name(Instrument &instrument, const char *text);

// True if the module will accept the blob as it is.
bool validate_instrument(const Instrument &instrument);
bool validate_part(const Part &part);

// Force every field into range. Returns true if anything had to change.
bool clamp_instrument(Instrument &instrument);
bool clamp_part(Part &part);

// A plain saw sound, the start point for a new instrument.
void default_instrument(Instrument &out);

// Part 0 plays instrument slot 0 over the whole keyboard with all 3 voices.
// Parts 1 and 2 are off.
void default_part(uint8_t index, Part &out);

// The SID's envelope times in milliseconds for the values 0 to 15. Attack is
// 0 to peak, decay and release are peak to 0.
uint16_t attack_time_ms(uint8_t value);
uint16_t decay_time_ms(uint8_t value);

// The semitone offsets of an arpeggio pattern. `count` is at least 1.
const uint8_t *arp_offsets(uint8_t pattern, uint8_t &count);

}  // namespace qsid

#endif  // QSID_INSTRUMENT_H
