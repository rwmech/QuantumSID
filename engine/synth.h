/*
 * File: synth.h
 * Description: The keyboard synth: parts, voice allocation and everything that
 *   moves while a note sounds.
 * Status: complete
 * Required libraries: third_party/resid16 through sid_chip.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_SYNTH_H
#define QSID_SYNTH_H

#include <stdint.h>

#include "qsid_instrument.h"
#include "sid_chip.h"

namespace qsid {

class Synth {
 public:
  // Loads the factory sounds and default parts. `chips` is an array of
  // kSidCount, clocked at `clock` Hz.
  void init(uint32_t sample_rate, uint32_t clock, SidChip *chips);

  const Instrument &instrument(uint8_t slot) const { return slots_[slot]; }
  // Both take checked data. Sounding notes follow an edited instrument at the
  // next control step, unless its voice mode changes, which ends them.
  void write_instrument(uint8_t slot, const Instrument &instrument);
  void write_part(uint8_t index, const Part &part);

  // One MIDI channel message for the parts on this SID. Anything else is
  // ignored.
  void midi(uint8_t sid, uint8_t status, uint8_t data1, uint8_t data2);

  // Forgets all notes without touching the SID, for when something else has
  // used or reset it.
  void forget_notes();
  // The same, and puts all controllers back.
  void reset_controllers();

  bool sounding() const;

  // Call once per sample, before the SID is clocked.
  void sample();

  // Controller 7, 0 to 127.
  uint8_t volume() const { return volume_; }

 private:
  static constexpr uint8_t kVoices = kSidCount * kVoicesPerSid;
  static constexpr uint8_t kHeldKeys = 12;

  // A key that is down and how fast it went down, 1 to 127.
  struct Key {
    uint8_t number;
    uint8_t velocity;
  };

  struct VoiceState {
    bool active;     // a note sounds or fades
    bool gate;
    bool sustained;  // the key is up, the pedal holds the note
    bool cut;        // fade at once
    bool restart;    // the envelope has to start over
    uint8_t part;
    uint8_t key;     // as the keyboard sent it, so that the note-off finds it
    uint8_t slot;
    uint8_t osc;     // the oscillator of the instrument that this voice plays
    uint8_t stack;   // voices of this note
    uint8_t velocity;
    bool one_note;   // it may go back to an older key, see plays_one_note()
    bool filter_ran; // the filter envelope has been started for this note
    int16_t gain;    // where the gain of the SID voice goes
    uint32_t stamp;  // order of the last change, for stealing
    float pitch;     // MIDI note number, moving with the glide
    float target;
    float glide_step;
    float age;       // seconds since the note started
    float vibrato;   // phases, 0 to 1
    float pwm;
    float arp;
    float step_time;
    uint8_t arp_step;
    uint8_t step;    // position in the attack table
  };

  struct PartState {
    Key held[kHeldKeys];  // keys that are down, the latest one last
    uint8_t held_count;
    bool pedal;
    bool has_last;
    float last_pitch;  // where a glide starts in poly mode
    float bend;        // semitones
    uint8_t vibrato;   // controller 1
    int8_t resonance;  // offsets from controllers 71 and 74
    int16_t cutoff;
  };

  struct FilterState {
    bool owned;
    uint8_t part;  // the part that played the latest note through the filter
    uint8_t slot;
    uint8_t velocity;
    float pitch;
    float level;  // envelope, 0 to 1
    bool rising;
    bool silent;  // nothing sounded, so the cutoff may jump
    float lfo;
    float cutoff;
    float cutoff_step;
  };

  uint8_t voices_of(const Part &part) const;
  bool plays_one_note(const Part &part) const;
  void note_on(uint8_t index, Key key);
  void note_off(uint8_t index, uint8_t key);
  void controller(uint8_t index, uint8_t number, uint8_t value);
  void set_pedal(uint8_t index, bool down);
  void release_part(uint8_t index, bool cut);
  void hold_key(PartState &state, Key key);
  void drop_key(PartState &state, uint8_t key);
  const Key *waiting_key(uint8_t index) const;
  uint8_t allocate(const Part &part, uint8_t index, uint8_t key) const;
  void start_voice(uint8_t v, uint8_t index, Key key, uint8_t osc, uint8_t stack);
  void move_voice(uint8_t v, uint8_t index, Key key);
  void release_voice(uint8_t v);
  bool in_filter(const VoiceState &voice) const;
  void find_filter_owner(uint8_t sid, bool came_in);
  void own_filter(uint8_t index, uint8_t slot, float pitch, uint8_t velocity);

  void control_step();
  void update_voice(uint8_t v, float seconds);
  void update_gain(uint8_t v);
  int gain_step(const VoiceState &voice, bool quieter, uint8_t model) const;
  void move_gains();
  void update_filter(uint8_t sid, float seconds);
  float modulated_pitch(VoiceState &voice, const Instrument &instrument,
                        float seconds);
  uint16_t frequency_register(float pitch) const;
  void put(uint8_t sid, uint8_t reg, uint8_t value);
  void put_cutoff(uint8_t sid, float cutoff);

  // All zero until init(), so that the object takes no flash.
  SidChip *chips_ = nullptr;
  float hertz_to_register_ = 0;
  float step_seconds_ = 0;
  uint32_t step_samples_ = 0;
  uint32_t samples_left_ = 0;
  uint32_t stamp_ = 0;
  uint8_t volume_ = 0;
  bool gains_move_ = false;

  Instrument slots_[kInstrumentSlots] = {};
  Part parts_[kPartCount] = {};
  PartState part_states_[kPartCount] = {};
  VoiceState voices_[kVoices] = {};
  FilterState filters_[kSidCount] = {};
};

}  // namespace qsid

#endif  // QSID_SYNTH_H
