/*
 * File: synth.cpp
 * Description: The keyboard synth, see synth.h.
 * Status: complete
 * Required libraries: third_party/resid16 through sid_chip.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "synth.h"

#include <math.h>
#include <string.h>

#include "qsid_presets.h"

namespace qsid {

namespace {

// Control steps per second. Vibrato, glide, pulse width and the envelope of the
// filter move at this rate. The cutoff itself moves on every sample.
constexpr uint32_t kControlRate = 500;

constexpr float kBendRange = 2.0f;         // semitones, the MIDI default
constexpr float kWheelVibrato = 0.5f;      // semitones at controller 1 = 127
constexpr float kWheelVibratoRate = 5.5f;  // Hz, if the sound has none
constexpr int kCutoffTop = 2047;

// What the softest key takes away when its amount is 100 percent.
constexpr float kSoftestLevel = 5.0f;   // halvings of the level, 30 dB
constexpr float kSoftestCutoff = 3.0f;  // octaves
constexpr uint8_t kTopVelocity = 127;
// Most that is added to the gain of a voice per sample, so that a note that takes
// over a sounding voice does not click. From one end to the other takes 5 ms.
constexpr int kGainStep = 10;

// $D418 without the filter mode: full volume.
constexpr uint8_t kFullVolume = 0x0F;

// 0 to 1 in, a triangle from 0 up to 1, down to -1 and back out.
float triangle(float phase) {
  if (phase < 0.25f) return 4.0f * phase;
  if (phase < 0.75f) return 2.0f - 4.0f * phase;
  return 4.0f * phase - 4.0f;
}

void advance(float &phase, float hertz, float seconds) {
  phase += hertz * seconds;
  while (phase >= 1.0f) phase -= 1.0f;
}

float clamped(float value, float low, float high) {
  return value < low ? low : value > high ? high : value;
}

// How soft a key was, 0 for full speed to 1 for velocity 1.
float softness(uint8_t velocity) {
  return static_cast<float>(kTopVelocity - velocity) / float(kTopVelocity - 1);
}

// Velocity 100 is 4 dB down, 64 is 11 and 1 is 30. That is close to the square
// law most synths use, but the softest notes can still be heard.
int velocity_gain(uint8_t percent, uint8_t velocity) {
  if (percent == 0 || velocity == kTopVelocity) return SidChip::kFullGain;
  const float soft = softness(velocity);
  const float halvings = kSoftestLevel * 0.01f * static_cast<float>(percent) *
                         soft * (1.0f + soft) * 0.5f;
  return static_cast<int>(float(SidChip::kFullGain) * exp2f(-halvings) + 0.5f);
}

float key_pitch(const Part &part, uint8_t key) {
  return clamped(static_cast<float>(key + part.transpose), 0.0f, 127.0f);
}

// What a part that is switched off still takes. It may be fading, and has to stop
// too. And the wheels and knobs move on meanwhile: it would come back with an old
// bend or vibrato that nobody holds any more.
bool heard_when_off(uint8_t status, uint8_t number) {
  if ((status & 0xF0) == 0xE0) return true;
  return (status & 0xF0) == 0xB0 && (number == 1 || number == 71 || number == 74 ||
                                     number == 120 || number == 123);
}

uint8_t bits_set(uint8_t mask) {
  return static_cast<uint8_t>((mask & 1) + (mask >> 1 & 1) + (mask >> 2 & 1));
}

// The voice that plays oscillator `osc` of a stack of `count`. A SID voice takes
// ring modulation and sync from the voice before it, so the voices have to
// follow each other, where 1 follows 3.
uint8_t stack_voice(uint8_t mask, uint8_t count, uint8_t osc) {
  for (uint8_t first = 0; first < kVoicesPerSid; first++) {
    bool fits = true;
    for (uint8_t i = 0; i < count; i++) {
      fits = fits && (mask >> (first + i) % kVoicesPerSid & 1) != 0;
    }
    if (fits) return static_cast<uint8_t>((first + osc) % kVoicesPerSid);
  }
  return 0;
}

}  // namespace

void Synth::init(uint32_t sample_rate, uint32_t clock, SidChip *chips) {
  chips_ = chips;
  hertz_to_register_ = 16777216.0f / static_cast<float>(clock);
  step_samples_ = sample_rate / kControlRate;
  step_seconds_ =
      static_cast<float>(step_samples_) / static_cast<float>(sample_rate);
  samples_left_ = step_samples_;
  stamp_ = 0;

  for (uint8_t i = 0; i < kInstrumentSlots; i++) {
    if (i < preset_count()) {
      slots_[i] = preset(i).instrument;
    } else {
      default_instrument(slots_[i]);
    }
  }
  for (uint8_t i = 0; i < kPartCount; i++) default_part(i, parts_[i]);
  forget_notes();
  reset_controllers();
  // Pulse width sweeps of neighbouring voices start apart, so chords move.
  for (uint8_t v = 0; v < kVoices; v++) {
    voices_[v] = VoiceState{};
    voices_[v].pwm = static_cast<float>(v % 3) / 3.0f;
  }
}

void Synth::forget_notes() {
  gains_move_ = false;
  for (VoiceState &voice : voices_) {
    voice.active = voice.gate = voice.sustained = voice.cut = false;
  }
  for (PartState &state : part_states_) {
    state.held_count = 0;
    state.has_last = false;
  }
  for (FilterState &filter : filters_) {
    filter = FilterState{};
    filter.silent = true;
  }
}

void Synth::reset_controllers() {
  forget_notes();
  for (PartState &state : part_states_) state = PartState{};
  volume_ = 127;
}

bool Synth::sounding() const {
  for (const VoiceState &voice : voices_) {
    if (voice.active) return true;
  }
  return false;
}

// ---------------------------------------------------------------------------
// Sounds and parts
// ---------------------------------------------------------------------------

void Synth::write_instrument(uint8_t slot, const Instrument &instrument) {
  const bool new_mode = slots_[slot].mode != instrument.mode;
  bool was_in[kVoices];
  for (uint8_t v = 0; v < kVoices; v++) was_in[v] = in_filter(voices_[v]);
  slots_[slot] = instrument;
  for (uint8_t i = 0; new_mode && i < kPartCount; i++) {
    if (parts_[i].slot == slot) release_part(i, false);
  }
  bool came_in[kSidCount] = {};
  for (uint8_t v = 0; v < kVoices; v++) {
    if (voices_[v].active && !was_in[v] && in_filter(voices_[v])) {
      came_in[v / kVoicesPerSid] = true;
    }
  }
  for (uint8_t sid = 0; sid < kSidCount; sid++) find_filter_owner(sid, came_in[sid]);
}

void Synth::write_part(uint8_t index, const Part &part) {
  // The host sends all parts again after every reconnect.
  if (memcmp(&parts_[index], &part, sizeof(part)) == 0) return;
  release_part(index, false);
  part_states_[index].pedal = false;
  part_states_[index].has_last = false;
  parts_[index] = part;
}

uint8_t Synth::voices_of(const Part &part) const {
  const uint8_t mode = slots_[part.slot].mode;
  const uint8_t wanted = mode == MODE_STACK3 ? 3 : mode == MODE_STACK2 ? 2 : 1;
  const uint8_t allowed = bits_set(part.voices);
  return wanted < allowed ? wanted : allowed;
}

// Stacks play one note at a time, and so does a part with a single voice. Such
// a part goes back to the key before when the latest one is let go.
bool Synth::plays_one_note(const Part &part) const {
  return slots_[part.slot].mode != MODE_POLY || bits_set(part.voices) == 1;
}

// ---------------------------------------------------------------------------
// MIDI
// ---------------------------------------------------------------------------

void Synth::midi(uint8_t sid, uint8_t status, uint8_t data1, uint8_t data2) {
  if (status < 0x80 || status >= 0xF0 || data1 > 127 || data2 > 127) return;
  const uint8_t channel = static_cast<uint8_t>((status & 0x0F) + 1);
  for (uint8_t i = 0; i < kPartCount; i++) {
    Part &part = parts_[i];
    if ((part.enabled == 0 && !heard_when_off(status, data1)) || part.sid != sid) {
      continue;
    }
    if (part.channel != 0 && part.channel != channel) continue;
    switch (status & 0xF0) {
      case 0x90:
        if (data2 != 0) {
          if (data1 >= part.key_low && data1 <= part.key_high) {
            note_on(i, {data1, data2});
          }
          break;
        }
        // Velocity 0 is a note-off.
        note_off(i, data1);
        break;
      case 0x80:
        note_off(i, data1);
        break;
      case 0xB0:
        controller(i, data1, data2);
        break;
      case 0xC0:
        // Sounding notes keep their sound.
        if (data1 < kInstrumentSlots) part.slot = data1;
        break;
      case 0xE0:
        part_states_[i].bend = static_cast<float>((data2 << 7 | data1) - 8192) *
                               (kBendRange / 8192.0f);
        break;
      default:  // pressure is not used
        break;
    }
  }
}

void Synth::controller(uint8_t index, uint8_t number, uint8_t value) {
  PartState &state = part_states_[index];
  switch (number) {
    case 1:
      state.vibrato = value;
      break;
    case 7:
      volume_ = value;  // the SID has one volume, so this is for all parts
      break;
    case 64:
      set_pedal(index, value >= 64);
      break;
    case 71:
      state.resonance = static_cast<int8_t>((value - 64) / 4);
      break;
    case 74:
      state.cutoff = static_cast<int16_t>((value - 64) * 16);
      break;
    case 120:
      release_part(index, true);
      break;
    case 123:
      release_part(index, false);
      break;
    default:
      break;
  }
}

void Synth::hold_key(PartState &state, Key key) {
  drop_key(state, key.number);
  if (state.held_count == kHeldKeys) {
    memmove(state.held, state.held + 1, (kHeldKeys - 1) * sizeof(Key));
    state.held_count--;
  }
  state.held[state.held_count++] = key;
}

void Synth::drop_key(PartState &state, uint8_t key) {
  uint8_t kept = 0;
  for (uint8_t i = 0; i < state.held_count; i++) {
    if (state.held[i].number != key) state.held[kept++] = state.held[i];
  }
  state.held_count = kept;
}

// The latest key that is down and not heard. A voice of a stack goes back to it.
const Synth::Key *Synth::waiting_key(uint8_t index) const {
  const PartState &state = part_states_[index];
  for (uint8_t i = state.held_count; i > 0; i--) {
    const Key &key = state.held[i - 1];
    bool heard = false;
    for (const VoiceState &voice : voices_) {
      heard = heard || (voice.active && voice.gate && !voice.sustained &&
                        voice.part == index && voice.key == key.number);
    }
    if (!heard) return &key;
  }
  return nullptr;
}

void Synth::note_on(uint8_t index, Key key) {
  const Part &part = parts_[index];
  PartState &state = part_states_[index];
  const Instrument &instrument = slots_[part.slot];
  const uint8_t count = voices_of(part);
  if (count == 0) return;
  hold_key(state, key);

  if (!plays_one_note(part)) {
    const uint8_t v = allocate(part, index, key.number);
    start_voice(v, index, key, 0, 1);
  } else {
    // With a glide time, a key pressed while another is down (its gate is still
    // open) slides there and the envelopes go on.
    const uint8_t base = static_cast<uint8_t>(part.sid * kVoicesPerSid);
    bool slide = instrument.glide != 0;
    for (uint8_t osc = 0; osc < count; osc++) {
      // Another part may have taken one of the voices since.
      const VoiceState &voice =
          voices_[base + stack_voice(part.voices, count, osc)];
      slide = slide && voice.active && voice.gate && !voice.sustained &&
              voice.part == index && voice.slot == part.slot &&
              voice.stack == count;
    }
    for (uint8_t osc = 0; osc < count; osc++) {
      const uint8_t v =
          static_cast<uint8_t>(base + stack_voice(part.voices, count, osc));
      if (slide) {
        move_voice(v, index, key);
      } else {
        start_voice(v, index, key, osc, count);
      }
    }
    if (slide) return;
  }

  bool filtered = false;
  for (uint8_t osc = 0; osc < count; osc++) {
    filtered = filtered || instrument.osc[osc].filter != 0;
  }
  if (filtered && instrument.filter_mode != FILTER_NONE) {
    own_filter(index, part.slot, key_pitch(part, key.number), key.velocity);
  }
  // Also takes the voices of an unfiltered sound out of the filter at once.
  update_filter(part.sid, 0.0f);
}

void Synth::note_off(uint8_t index, uint8_t key) {
  PartState &state = part_states_[index];
  drop_key(state, key);
  // Found once for all voices of a stack. What a voice does depends on the sound
  // it plays, and the part may have another one by now.
  const Key *const next = waiting_key(index);
  for (uint8_t v = 0; v < kVoices; v++) {
    VoiceState &voice = voices_[v];
    if (!voice.active || !voice.gate || voice.part != index || voice.key != key) {
      continue;
    }
    if (state.pedal) {
      voice.sustained = true;
    } else if (next != nullptr && voice.one_note) {
      move_voice(v, index, *next);
    } else {
      release_voice(v);
    }
  }
}

void Synth::set_pedal(uint8_t index, bool down) {
  PartState &state = part_states_[index];
  if (state.pedal == down) return;
  state.pedal = down;
  if (down) return;
  const Key *const next = waiting_key(index);
  for (uint8_t v = 0; v < kVoices; v++) {
    VoiceState &voice = voices_[v];
    if (!voice.active || !voice.sustained || voice.part != index) continue;
    if (next != nullptr && voice.one_note) {
      move_voice(v, index, *next);
    } else {
      release_voice(v);
    }
  }
}

void Synth::release_part(uint8_t index, bool cut) {
  part_states_[index].held_count = 0;
  for (uint8_t v = 0; v < kVoices; v++) {
    if (!voices_[v].active || voices_[v].part != index) continue;
    release_voice(v);
    if (cut) voices_[v].cut = true;
  }
}

// ---------------------------------------------------------------------------
// Voices
// ---------------------------------------------------------------------------

// For one note of a poly part: the voice that already plays this key, else a
// free one, else the one that was let go first, else the oldest that only the
// pedal holds, else the oldest.
uint8_t Synth::allocate(const Part &part, uint8_t index, uint8_t key) const {
  uint8_t best = 0;
  int best_rank = -1;
  for (uint8_t i = 0; i < kVoicesPerSid; i++) {
    if ((part.voices >> i & 1) == 0) continue;
    const uint8_t v = static_cast<uint8_t>(part.sid * kVoicesPerSid + i);
    const VoiceState &voice = voices_[v];
    int rank = 0;
    if (!voice.active) {
      rank = 3;
    } else if (voice.part == index && voice.key == key) {
      rank = 4;
    } else if (!voice.gate) {
      rank = 2;
    } else if (voice.sustained) {
      rank = 1;
    }
    // Stamps only grow, so the older of two is the smaller one.
    if (rank > best_rank ||
        (rank == best_rank && voice.stamp < voices_[best].stamp)) {
      best = v;
      best_rank = rank;
    }
  }
  return best;
}

void Synth::start_voice(uint8_t v, uint8_t index, Key key, uint8_t osc,
                        uint8_t stack) {
  const Part &part = parts_[index];
  PartState &state = part_states_[index];
  const Instrument &instrument = slots_[part.slot];
  VoiceState &voice = voices_[v];
  const float pwm = voice.pwm;  // runs on from note to note
  voice = VoiceState{};
  voice.pwm = pwm;
  voice.active = true;
  voice.gate = true;
  voice.restart = true;
  voice.part = index;
  voice.key = key.number;
  voice.velocity = key.velocity;
  voice.one_note = plays_one_note(part);
  voice.slot = part.slot;
  voice.osc = osc;
  voice.stack = stack;
  voice.stamp = ++stamp_;
  voice.target = voice.pitch = key_pitch(part, key.number);
  if (instrument.glide != 0 && state.has_last && !plays_one_note(part)) {
    voice.pitch = state.last_pitch;
    voice.glide_step = (voice.target - voice.pitch) * step_seconds_ /
                       (static_cast<float>(instrument.glide) * 0.01f);
  }
  if (osc + 1 == stack) {
    state.last_pitch = voice.target;
    state.has_last = true;
  }
  update_voice(v, 0.0f);
}

// Takes a sounding voice to another key without a new envelope. The voice gets
// the velocity of that key as well.
void Synth::move_voice(uint8_t v, uint8_t index, Key key) {
  VoiceState &voice = voices_[v];
  const Instrument &instrument = slots_[voice.slot];
  voice.key = key.number;
  voice.velocity = key.velocity;
  voice.sustained = false;
  voice.target = key_pitch(parts_[index], key.number);
  if (instrument.glide != 0) {
    voice.glide_step = (voice.target - voice.pitch) * step_seconds_ /
                       (static_cast<float>(instrument.glide) * 0.01f);
  } else {
    voice.pitch = voice.target;
  }
  part_states_[index].last_pitch = voice.target;
  FilterState &filter = filters_[v / kVoicesPerSid];
  if (filter.part == index) {
    filter.pitch = voice.target;
    filter.velocity = key.velocity;
  }
}

void Synth::release_voice(uint8_t v) {
  VoiceState &voice = voices_[v];
  if (voice.gate) voice.stamp = ++stamp_;
  voice.gate = false;
  voice.sustained = false;
}

// A voice in the filter with no output selected would be silent.
bool Synth::in_filter(const VoiceState &voice) const {
  const Instrument &own = slots_[voice.slot];
  return own.osc[voice.osc].filter != 0 && own.filter_mode != FILTER_NONE;
}

void Synth::own_filter(uint8_t index, uint8_t slot, float pitch, uint8_t velocity) {
  FilterState &filter = filters_[parts_[index].sid];
  filter.owned = true;
  filter.part = index;
  filter.slot = slot;
  filter.velocity = velocity;
  filter.pitch = pitch;
  filter.rising = true;
  if (filter.silent) filter.level = 0.0f;
  for (uint8_t i = 0; i < kVoicesPerSid; i++) {
    VoiceState &voice = voices_[parts_[index].sid * kVoicesPerSid + i];
    if (voice.active && voice.part == index && voice.slot == slot &&
        voice.target == pitch) {
      voice.filter_ran = true;
    }
  }
}

// After an edit of a sound. The latest note that goes through the filter gets it if
// the edit has sent a note into it, or has taken away the sound that sets it. Held
// notes come before those that only fade. A note whose filter envelope has been
// started goes on from there: an edit starts no envelope a second time.
void Synth::find_filter_owner(uint8_t sid, bool came_in) {
  FilterState &filter = filters_[sid];
  const bool gives_up =
      filter.owned && slots_[filter.slot].filter_mode == FILTER_NONE;
  if (!came_in && !gives_up) return;
  const VoiceState *latest = nullptr;
  for (uint8_t i = 0; i < kVoicesPerSid; i++) {
    const VoiceState &voice = voices_[sid * kVoicesPerSid + i];
    if (!voice.active || !in_filter(voice)) continue;
    if (latest == nullptr || (voice.gate && !latest->gate) ||
        (voice.gate == latest->gate && voice.stamp > latest->stamp)) {
      latest = &voice;
    }
  }
  if (latest == nullptr) return;
  const bool ran = latest->filter_ran;
  const bool same =
      filter.owned && filter.part == latest->part && filter.slot == latest->slot;
  const bool rising = filter.rising && same;
  const float level = filter.level;
  own_filter(latest->part, latest->slot, latest->target, latest->velocity);
  if (!ran) return;
  filter.rising = rising;
  filter.level = level;
}

// ---------------------------------------------------------------------------
// Movement
// ---------------------------------------------------------------------------

void Synth::put(uint8_t sid, uint8_t reg, uint8_t value) {
  if (chips_[sid].regs()[reg] != value) chips_[sid].write(reg, value);
}

void Synth::put_cutoff(uint8_t sid, float cutoff) {
  const unsigned value =
      static_cast<unsigned>(clamped(cutoff, 0.0f, float(kCutoffTop)) + 0.5f);
  put(sid, 0x15, static_cast<uint8_t>(value & 7));
  put(sid, 0x16, static_cast<uint8_t>(value >> 3));
}

uint16_t Synth::frequency_register(float pitch) const {
  const float hertz = 440.0f * exp2f((pitch - 69.0f) / 12.0f);
  float value = hertz * hertz_to_register_;
  // The SID stops short of 4 kHz. Higher notes come down by octaves.
  while (value > 65535.0f) value *= 0.5f;
  return static_cast<uint16_t>(value + 0.5f);
}

float Synth::modulated_pitch(VoiceState &voice, const Instrument &instrument,
                             float seconds) {
  const PartState &state = part_states_[voice.part];
  const Oscillator &osc = instrument.osc[voice.osc];

  if (voice.pitch != voice.target) {
    voice.pitch += voice.glide_step * (seconds / step_seconds_);
    const float left = voice.target - voice.pitch;
    if (left * voice.glide_step <= 0.0f) voice.pitch = voice.target;
  }
  float pitch = voice.pitch + state.bend + static_cast<float>(osc.semitones) +
                static_cast<float>(osc.cents) * 0.01f;

  float rate = static_cast<float>(instrument.vibrato_rate) * 0.1f;
  if (rate == 0.0f) rate = kWheelVibratoRate;
  float depth = static_cast<float>(state.vibrato) * (kWheelVibrato / 127.0f);
  const bool due = voice.age >= static_cast<float>(instrument.vibrato_delay) * 0.01f;
  if (due) depth += static_cast<float>(instrument.vibrato_depth) * 0.01f;
  if (depth > 0.0f) {
    advance(voice.vibrato, rate, seconds);
    pitch += depth * triangle(voice.vibrato);
  } else {
    voice.vibrato = 0.0f;
  }

  if (instrument.arp_pattern != ARP_OFF) {
    uint8_t notes = 1;
    const uint8_t *offsets = arp_offsets(instrument.arp_pattern, notes);
    voice.arp += static_cast<float>(instrument.arp_rate) * seconds;
    while (voice.arp >= 1.0f) {
      voice.arp -= 1.0f;
      voice.arp_step++;
    }
    voice.arp_step = static_cast<uint8_t>(voice.arp_step % notes);
    pitch += static_cast<float>(offsets[voice.arp_step]);
  }
  return pitch;
}

// A voice that is still heard goes to its new gain in small steps, a silent one
// at once.
void Synth::update_gain(uint8_t v) {
  VoiceState &voice = voices_[v];
  SidChip &chip = chips_[v / kVoicesPerSid];
  const int index = v % kVoicesPerSid;
  voice.gain = static_cast<int16_t>(
      velocity_gain(slots_[voice.slot].velocity_loudness, voice.velocity));
  if (chip.envelope(index) == 0) chip.set_voice_gain(index, voice.gain);
  if (chip.voice_gain(index) != voice.gain) gains_move_ = true;
}

// How much the gain of a voice may change per sample. A fast change makes the DC
// of a 6581 voice jump, which is a thump on top of the note. So a sound with a
// slow attack takes about as long as its attack does, where that cannot be heard
// as a late note. An 8580 voice has much less DC, so there a soft key gets rid of
// a loud note as fast as it can.
int Synth::gain_step(const VoiceState &voice, bool quieter, uint8_t model) const {
  if (quieter && model != CHIP_6581) return kGainStep;
  const uint8_t attack = slots_[voice.slot].osc[voice.osc].attack;
  const uint32_t samples = attack_time_ms(attack) * step_samples_ * kControlRate / 1000;
  const int step = static_cast<int>((SidChip::kFullGain + samples / 2) / samples);
  return step < 1 ? 1 : step > kGainStep ? kGainStep : step;
}

void Synth::move_gains() {
  gains_move_ = false;
  for (uint8_t v = 0; v < kVoices; v++) {
    if (!voices_[v].active) continue;
    SidChip &chip = chips_[v / kVoicesPerSid];
    const int index = v % kVoicesPerSid;
    const int now = chip.voice_gain(index);
    int left = voices_[v].gain - now;
    if (left == 0) continue;
    const int step = gain_step(voices_[v], left < 0, chip.model());
    if (left > step) left = step;
    if (left < -step) left = -step;
    chip.set_voice_gain(index, now + left);
    gains_move_ = true;
  }
}

// Moves one voice on by `seconds` and writes what changed to the SID. A note-on
// calls it with 0, so the note sounds at once.
void Synth::update_voice(uint8_t v, float seconds) {
  VoiceState &voice = voices_[v];
  if (!voice.active) return;
  const uint8_t sid = v / kVoicesPerSid;
  const uint8_t index = v % kVoicesPerSid;
  const uint8_t base = static_cast<uint8_t>(index * 7);
  const Instrument &instrument = slots_[voice.slot];
  const Oscillator &osc = instrument.osc[voice.osc];
  voice.age += seconds;
  update_gain(v);
  float pitch = modulated_pitch(voice, instrument, seconds);
  uint8_t wave = osc.wave;
  bool silent = wave == WAVE_SILENT;

  // The attack table belongs to the first oscillator.
  if (voice.osc == 0 && voice.step < instrument.attack_steps &&
      voice.step < kAttackSteps) {
    voice.step_time += seconds * 1000.0f;
    const float length =
        instrument.attack_step_ms != 0 ? instrument.attack_step_ms : 1.0f;
    while (voice.step_time >= length && voice.step < instrument.attack_steps) {
      voice.step_time -= length;
      voice.step++;
    }
    if (voice.step < instrument.attack_steps && voice.step < kAttackSteps) {
      const AttackStep &step = instrument.steps[voice.step];
      pitch += static_cast<float>(step.pitch);
      if (step.wave == STEP_SILENT) {
        wave = WAVE_SILENT;
      } else if (step.wave != STEP_SAME) {
        wave = step.wave;
      }
    }
    silent = false;
  }

  float width = static_cast<float>(osc.pulse_width);
  if (osc.pwm_depth != 0) {
    advance(voice.pwm, static_cast<float>(osc.pwm_rate) * 0.1f, seconds);
    width += triangle(voice.pwm) * static_cast<float>(osc.pwm_depth) * 20.47f;
    // At the very ends a pulse is no longer heard.
    width = clamped(width, 64.0f, 4031.0f);
  }

  const uint16_t frequency = frequency_register(pitch);
  const uint16_t pulse = static_cast<uint16_t>(width);
  put(sid, base, static_cast<uint8_t>(frequency));
  put(sid, static_cast<uint8_t>(base + 1), static_cast<uint8_t>(frequency >> 8));
  put(sid, static_cast<uint8_t>(base + 2), static_cast<uint8_t>(pulse));
  put(sid, static_cast<uint8_t>(base + 3), static_cast<uint8_t>(pulse >> 8));
  // The SID's decay stops at the sustain level and nowhere else. If that is
  // raised above the level of the voice, the note would fade to nothing, so it
  // gets a new attack from where it is.
  const uint8_t sustain_before = chips_[sid].regs()[base + 6] >> 4;
  if (osc.sustain > sustain_before &&
      chips_[sid].envelope(index) < osc.sustain * 17) {
    voice.restart = true;
  }
  put(sid, static_cast<uint8_t>(base + 5),
      static_cast<uint8_t>(osc.attack << 4 | osc.decay));
  put(sid, static_cast<uint8_t>(base + 6),
      static_cast<uint8_t>(osc.sustain << 4 | (voice.cut ? 0 : osc.release)));

  // The voice before oscillator 1 belongs to the same note only in a full stack.
  const bool has_source = voice.osc != 0 || voice.stack == kVoicesPerSid;
  uint8_t control = static_cast<uint8_t>(wave << 4);
  if (has_source && osc.ring != 0) control |= 0x04;
  if (has_source && osc.sync != 0) control |= 0x02;
  // An oscillator that is only there to modulate the next one stays shut.
  if (voice.gate && !silent) control |= 0x01;
  const uint8_t reg = static_cast<uint8_t>(base + 4);
  SidChip &chip = chips_[sid];
  const bool was_open = (chip.regs()[reg] & 1) != 0;
  const bool open = (control & 1) != 0;
  if (voice.restart && was_open) chip.write(reg, control & 0xFE);
  if (open && (voice.restart || !was_open)) {
    chip.prepare_attack(index);
  } else if (!open && (was_open || voice.cut)) {
    chip.prepare_release(index);
  }
  put(sid, reg, control);
  voice.restart = false;

  if (!voice.gate && chip.envelope(index) == 0) {
    voice.active = false;
    // RAW may use the voice next.
    chip.set_voice_gain(index, SidChip::kFullGain);
  }
}

void Synth::update_filter(uint8_t sid, float seconds) {
  FilterState &filter = filters_[sid];
  if (!filter.owned) return;
  const Instrument &instrument = slots_[filter.slot];
  const PartState &state = part_states_[filter.part];

  // Which voices go through it. A silent voice stays where it was, because
  // moving it would click on a 6581.
  uint8_t routed = chips_[sid].regs()[0x17] & 7;
  bool held = false;
  bool sounds = false;
  for (uint8_t i = 0; i < kVoicesPerSid; i++) {
    const VoiceState &voice = voices_[sid * kVoicesPerSid + i];
    if (!voice.active) continue;
    const bool in = in_filter(voice);
    routed = static_cast<uint8_t>((routed & ~(1u << i)) | (in ? 1u << i : 0u));
    sounds = sounds || in;
    held = held || (in && voice.gate && voice.part == filter.part);
  }

  if (!held) {
    const float x = 5.0f * seconds * 1000.0f /
                    static_cast<float>(decay_time_ms(instrument.filter_release));
    filter.level -= filter.level * x / (1.0f + x);
    filter.rising = false;
  } else if (filter.rising) {
    filter.level += seconds * 1000.0f /
                    static_cast<float>(attack_time_ms(instrument.filter_attack));
    if (filter.level >= 1.0f) {
      filter.level = 1.0f;
      filter.rising = false;
    }
  } else {
    // The same shape as the SID's own decay: fast at first, then slower.
    const float x = 5.0f * seconds * 1000.0f /
                    static_cast<float>(decay_time_ms(instrument.filter_decay));
    const float sustain = static_cast<float>(instrument.filter_sustain) / 15.0f;
    filter.level += (sustain - filter.level) * x / (1.0f + x);
  }

  advance(filter.lfo, static_cast<float>(instrument.filter_lfo_rate) * 0.1f, seconds);
  float cutoff = static_cast<float>(instrument.cutoff) +
                 static_cast<float>(instrument.filter_amount) * filter.level +
                 static_cast<float>(instrument.filter_lfo_depth) * 10.23f *
                     triangle(filter.lfo);
  if (instrument.key_track != 0) {
    cutoff *= exp2f((filter.pitch - 60.0f) / 12.0f *
                    static_cast<float>(instrument.key_track) * 0.01f);
  }
  if (instrument.velocity_brightness != 0) {
    cutoff *= exp2f(-kSoftestCutoff * 0.01f *
                    static_cast<float>(instrument.velocity_brightness) *
                    softness(filter.velocity));
  }
  cutoff = clamped(cutoff + static_cast<float>(state.cutoff), 0.0f, float(kCutoffTop));

  if (filter.silent && sounds) {
    filter.cutoff = cutoff;
    filter.cutoff_step = 0.0f;
    put_cutoff(sid, cutoff);
  } else {
    filter.cutoff_step =
        (cutoff - filter.cutoff) / static_cast<float>(step_samples_);
  }
  filter.silent = !sounds;

  int resonance = instrument.resonance + state.resonance;
  resonance = resonance < 0 ? 0 : resonance > 15 ? 15 : resonance;
  put(sid, 0x17, static_cast<uint8_t>(resonance << 4 | routed));
  put(sid, 0x18, static_cast<uint8_t>(instrument.filter_mode << 4 | kFullVolume));
}

void Synth::control_step() {
  for (uint8_t v = 0; v < kVoices; v++) update_voice(v, step_seconds_);
  for (uint8_t sid = 0; sid < kSidCount; sid++) update_filter(sid, step_seconds_);
}

void Synth::sample() {
  if (--samples_left_ == 0) {
    samples_left_ = step_samples_;
    control_step();
  }
  if (gains_move_) move_gains();
  for (uint8_t sid = 0; sid < kSidCount; sid++) {
    FilterState &filter = filters_[sid];
    if (filter.cutoff_step == 0.0f) continue;
    filter.cutoff += filter.cutoff_step;
    put_cutoff(sid, filter.cutoff);
  }
}

}  // namespace qsid
