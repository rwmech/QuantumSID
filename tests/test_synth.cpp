/*
 * File: test_synth.cpp
 * Description: Tests for the keyboard synth, read from the SID registers and
 *   envelopes it produces: voices, stacks, stealing, pedal, glide, envelopes,
 *   modulation, filter, parts, and notes that must not hang.
 * Status: complete
 * Required libraries: third_party/resid16
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "synth.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <initializer_list>

#include "test.h"

using namespace qsid;

namespace {

constexpr uint32_t kRate = 48000;
constexpr double kStepMs = 2.0;  // one control step

SidChip chips[kSidCount];
Synth synth;
uint32_t carried;

const uint8_t *regs() { return chips[0].regs(); }
bool gate(int v) { return (regs()[v * 7 + 4] & 1) != 0; }
int wave(int v) { return regs()[v * 7 + 4] >> 4; }
int pulse(int v) { return regs()[v * 7 + 2] | regs()[v * 7 + 3] << 8; }
int cutoff() { return regs()[0x15] | regs()[0x16] << 3; }
int frequency(int v) { return regs()[v * 7] | regs()[v * 7 + 1] << 8; }
int envelope(int v) { return chips[0].envelope(v); }
// The pitch a voice is set to, as a MIDI note number.
double pitch(int v) {
  return 69 + 12 * log2(frequency(v) * double(kPalClock) / 16777216 / 440);
}

int gates() { return gate(0) + gate(1) + gate(2); }
// The voice that plays a pitch, or -1.
int voice_at(double key) {
  for (int v = 0; v < 3; v++) {
    if (gate(v) && fabs(pitch(v) - key) < 0.1) return v;
  }
  return -1;
}

template <class F>
void run(double ms, F each) {
  for (long n = lround(ms * kRate / 1000); n > 0; n--) {
    synth.sample();
    int cycles = kPalClock / kRate;
    carried += kPalClock % kRate;
    if (carried >= kRate) {
      carried -= kRate;
      cycles++;
    }
    chips[0].clock(cycles);
    each();
  }
}
void run(double ms) {
  run(ms, [] {});
}

void midi(int status, int a, int b) {
  synth.midi(0, static_cast<uint8_t>(status), static_cast<uint8_t>(a),
             static_cast<uint8_t>(b));
}
void down(int key, int channel = 1) { midi(0x90 + channel - 1, key, 100); }
void up(int key, int channel = 1) { midi(0x80 + channel - 1, key, 0); }
void control(int number, int value) { midi(0xB0, number, value); }

// A steady saw without filter or movement. Tests add what they are about.
Instrument plain(uint8_t mode = MODE_POLY) {
  Instrument out;
  default_instrument(out);
  out.mode = mode;
  out.filter_mode = FILTER_NONE;
  for (Oscillator &osc : out.osc) {
    osc.attack = 0;
    osc.sustain = 15;
    osc.release = 2;
    osc.cents = 0;
  }
  return out;
}

Part part_with(uint8_t slot, uint8_t voices) {
  Part part;
  default_part(0, part);
  part.slot = slot;
  part.voices = voices;
  return part;
}

// A fresh synth with `sound` in slot 0, played by part 1.
void start(const Instrument &sound, uint8_t voices = 7) {
  CHECK(validate_instrument(sound));
  static bool ready = false;
  if (!ready) chips[0].init();
  ready = true;
  chips[0].set_model(CHIP_8580);
  chips[0].reset(15);
  carried = 0;
  synth.init(kRate, kPalClock, chips);
  synth.write_instrument(0, sound);
  synth.write_part(0, part_with(0, voices));
}

}  // namespace

TEST(synth_notes_are_in_tune) {
  start(plain());
  for (int key = 0; key < 128; key++) {
    down(key);
    // The SID stops at 3.8 kHz, so the top keys play octaves lower.
    double hertz = 440 * pow(2, (key - 69) / 12.0);
    while (hertz * 16777216 / kPalClock > 65535) hertz /= 2;
    const double want = hertz * 16777216 / kPalClock;
    int best = 0;
    for (int v = 1; v < 3; v++) {
      if (abs(frequency(v) - int(want)) < abs(frequency(best) - int(want))) best = v;
    }
    CHECK(gate(best));
    CHECK_NEAR(frequency(best), want, 0.6 + want * 2e-5);
    midi(0xB0, 120, 0);
    run(10);
  }
}

TEST(synth_stack_uses_the_voices_it_may) {
  // The rule: a stack plays its first N oscillators, where N is the smaller of
  // the stack size and the number of voices the part may use.
  const int offset[3] = {0, 7, 12};
  for (uint8_t mode : {MODE_POLY, MODE_STACK2, MODE_STACK3}) {
    for (int mask = 1; mask < 8; mask++) {
      Instrument sound = plain(mode);
      for (int i = 0; i < 3; i++) {
        sound.osc[i].semitones = static_cast<int8_t>(offset[i]);
      }
      start(sound, static_cast<uint8_t>(mask));
      down(60);
      run(5);
      const int size = mode == MODE_STACK3 ? 3 : mode == MODE_STACK2 ? 2 : 1;
      const int allowed = (mask & 1) + (mask >> 1 & 1) + (mask >> 2 & 1);
      const int wanted = size < allowed ? size : allowed;
      CHECK_EQ(gates(), wanted);
      int before = -1;
      for (int osc = 0; osc < wanted; osc++) {
        const int v = voice_at(60 + offset[osc]);
        if (!CHECK(v >= 0)) continue;
        CHECK((mask >> v & 1) != 0);
        // Ring modulation and sync come from the voice before.
        if (osc > 0) CHECK_EQ(v, (before + 1) % 3);
        before = v;
      }
      up(60);
      run(200);
      CHECK_EQ(gates(), 0);
      CHECK(!synth.sounding());
    }
  }
}

TEST(synth_ring_and_sync_need_a_source) {
  for (uint8_t mode : {MODE_POLY, MODE_STACK2, MODE_STACK3}) {
    Instrument sound = plain(mode);
    for (Oscillator &osc : sound.osc) osc.ring = osc.sync = 1;
    start(sound);
    down(60);
    const int voices = mode == MODE_STACK3 ? 3 : mode == MODE_STACK2 ? 2 : 1;
    for (int v = 0; v < voices; v++) {
      // The first voice would take it from one that plays something else.
      const bool has_source = v > 0 || mode == MODE_STACK3;
      CHECK_EQ(regs()[v * 7 + 4] & 6, has_source ? 6 : 0);
    }
  }
}

TEST(synth_silent_oscillator_only_modulates) {
  Instrument sound = plain(MODE_STACK2);
  sound.osc[0].wave = WAVE_SILENT;
  sound.osc[0].release = 13;  // 9 s, which must not count
  sound.osc[1].sync = 1;
  start(sound);
  down(60);
  run(5);
  CHECK(!gate(0));
  CHECK_NEAR(pitch(0), 60, 0.01);  // still runs, so it can sync the other
  CHECK(gate(1));
  up(60);
  run(200);
  CHECK(!synth.sounding());
}

TEST(synth_steals_the_right_voice) {
  Instrument sound = plain();
  sound.osc[0].release = 12;  // 3 s
  start(sound);
  for (int key : {60, 62, 64}) {
    down(key);
    run(5);
  }
  CHECK_EQ(gates(), 3);
  const int first = voice_at(60);
  const int second = voice_at(62);
  const int third = voice_at(64);

  down(67);  // all are held: the oldest goes
  run(5);
  CHECK_EQ(voice_at(67), first);
  CHECK_EQ(voice_at(62), second);
  up(60);  // its voice has gone, so this must not end the new note
  run(5);
  CHECK_EQ(voice_at(67), first);

  up(64);
  run(5);
  down(69);  // one is fading: it goes before any held one
  run(5);
  CHECK_EQ(voice_at(69), third);
  CHECK_EQ(voice_at(62), second);

  down(62);  // the same key again takes its own voice
  run(5);
  CHECK_EQ(voice_at(62), second);
  CHECK_EQ(voice_at(67), first);

  // Of two that fade, the one let go first. Then a free voice before a fading
  // one.
  up(69);
  run(5);
  up(67);
  run(5);
  down(72);
  run(5);
  CHECK_EQ(voice_at(72), third);
  start(sound);
  down(60);
  run(5);
  const int fading = voice_at(60);
  up(60);
  run(5);
  down(62);
  CHECK(voice_at(62) >= 0 && voice_at(62) != fading);

  // A note that only the pedal holds goes before a key that is down, even if
  // that is older, and after a note that fades.
  start(sound);
  control(64, 127);
  for (int key : {60, 62, 64}) {
    down(key);
    run(5);
  }
  const int pedal_only = voice_at(62);
  up(62);
  down(67);
  run(5);
  CHECK_EQ(voice_at(67), pedal_only);
  CHECK(voice_at(60) >= 0 && voice_at(64) >= 0);
  start(sound);
  for (int key : {60, 62, 64}) {
    down(key);
    run(5);
  }
  const int fades = voice_at(64);
  up(64);
  control(64, 127);
  up(60);
  down(67);
  run(5);
  CHECK_EQ(voice_at(67), fades);
  CHECK(voice_at(60) >= 0);

  // Voices the part may not use stay out of it.
  start(sound, 6);
  for (int key : {60, 62, 64, 65}) {
    down(key);
    run(5);
    CHECK(!gate(0));
  }
  CHECK(voice_at(64) > 0 && voice_at(65) > 0);
}

TEST(synth_one_voice_returns_to_the_key_before) {
  for (uint8_t mode : {MODE_POLY, MODE_STACK3}) {
    Instrument sound = plain(mode);
    for (Oscillator &osc : sound.osc) {
      osc.sustain = 8;
      osc.decay = 0;
    }
    start(sound, mode == MODE_POLY ? 2 : 7);
    const int v = mode == MODE_POLY ? 1 : 0;
    int top = 0;
    const auto find_top = [&] { top = envelope(v) > top ? envelope(v) : top; };
    down(60);
    run(20);
    CHECK_EQ(envelope(v), 8 * 17);
    down(64);
    run(20, find_top);
    CHECK_NEAR(pitch(v), 64, 0.01);
    CHECK(top >= 250);  // a new key starts the envelope again
    down(67);
    run(20);
    up(67);
    top = 0;
    run(20, find_top);  // going back does not
    CHECK_EQ(top, 8 * 17);
    CHECK_NEAR(pitch(v), 64, 0.01);
    up(60);
    run(5);
    CHECK_NEAR(pitch(v), 64, 0.01);
    CHECK(gate(v));
    up(64);
    run(5);
    CHECK_EQ(gates(), 0);
  }
}

TEST(synth_notes_keep_the_rule_of_their_sound) {
  // Three notes of a poly sound, then a stack is chosen: a key that goes up
  // ends its own note, and no voice moves to another key.
  start(plain());
  synth.write_instrument(1, plain(MODE_STACK3));
  synth.write_instrument(2, plain(MODE_STACK2));
  synth.write_instrument(3, plain(MODE_POLY));
  for (int pedal : {0, 1}) {
    midi(0xC0, 0, 0);
    for (int key : {60, 64, 67}) down(key);
    run(5);
    midi(0xC0, 1, 0);
    if (pedal != 0) control(64, 127);
    up(60);
    control(64, 0);
    run(5);
    CHECK_EQ(gates(), 2);
    CHECK(voice_at(64) >= 0 && voice_at(67) >= 0);
    up(67);
    run(5);
    CHECK_EQ(gates(), 1);
    up(64);
    run(60);
    CHECK_EQ(gates(), 0);
  }

  // A stack, then a poly note: the stack goes back to its older key, not to the
  // one that another voice plays.
  midi(0xC0, 2, 0);
  down(48);
  down(52);
  midi(0xC0, 3, 0);
  down(72);
  run(5);
  CHECK_EQ(gates(), 3);
  const int poly = voice_at(72);
  up(52);
  run(5);
  CHECK_EQ(gates(), 3);
  int low = 0;
  for (int v = 0; v < 3; v++) low += fabs(pitch(v) - 48) < 0.1;
  CHECK_EQ(low, 2);
  CHECK_EQ(voice_at(72), poly);
  up(48);  // and now there is no key left for it
  run(5);
  CHECK_EQ(gates(), 1);
}

TEST(synth_raised_sustain_is_heard) {
  Instrument sound = plain();
  sound.osc[0].sustain = 8;
  sound.osc[0].decay = 3;
  start(sound);
  down(60);
  run(300);
  const int v = voice_at(60);
  CHECK_EQ(envelope(v), 8 * 17);
  // In one step, and as a slider sends it.
  sound.osc[0].sustain = 12;
  synth.write_instrument(0, sound);
  int lowest = 255;
  run(300, [&] { lowest = envelope(v) < lowest ? envelope(v) : lowest; });
  CHECK(lowest >= 8 * 17);
  CHECK_EQ(envelope(v), 12 * 17);
  for (int sustain = 13; sustain < 16; sustain++) {
    sound.osc[0].sustain = static_cast<uint8_t>(sustain);
    synth.write_instrument(0, sound);
    run(7);
  }
  run(300);
  CHECK_EQ(envelope(v), 255);
  CHECK(gate(v));
  // Down is what the SID does by itself.
  sound.osc[0].sustain = 4;
  synth.write_instrument(0, sound);
  run(1000);
  CHECK_EQ(envelope(v), 4 * 17);
  // A note that fades stays a note that fades.
  sound.osc[0].release = 9;
  synth.write_instrument(0, sound);
  up(60);
  run(50);
  sound.osc[0].sustain = 15;
  synth.write_instrument(0, sound);
  run(1500);
  CHECK(!synth.sounding());
}

TEST(synth_envelope_times) {
  for (int value = 0; value < 12; value++) {
    Instrument sound = plain();
    sound.osc[0].attack = static_cast<uint8_t>(value);
    sound.osc[0].release = static_cast<uint8_t>(value);
    start(sound, 1);
    down(60);
    const double attack = attack_time_ms(static_cast<uint8_t>(value));
    const double release = decay_time_ms(static_cast<uint8_t>(value));
    double t = 0;
    double peak = -1;
    run(attack * 1.2 + 5, [&] {
      t += 1000.0 / kRate;
      if (peak < 0 && envelope(0) == 255) peak = t;
    });
    CHECK_NEAR(peak, attack, 1 + attack * 0.05);
    CHECK_EQ(envelope(0), 255);
    up(60);
    t = 0;
    double silent = -1;
    run(release * 1.2 + 10, [&] {
      t += 1000.0 / kRate;
      if (silent < 0 && envelope(0) == 0) silent = t;
    });
    CHECK_NEAR(silent, release, 1 + kStepMs + release * 0.05);
    CHECK(!synth.sounding());
  }
}

TEST(synth_sustain_levels) {
  for (int sustain = 0; sustain < 16; sustain++) {
    Instrument sound = plain();
    sound.osc[0].decay = 3;
    sound.osc[0].sustain = static_cast<uint8_t>(sustain);
    start(sound, 1);
    down(60);
    run(150);
    CHECK_EQ(envelope(0), sustain * 17);
    CHECK(gate(0));
    CHECK(synth.sounding());  // also when the sustain level is 0
  }
}

TEST(synth_envelope_starts_at_once) {
  // The SID's envelope counter can miss its target when the rate changes, and
  // then a note comes up to 33 ms late. Whatever came before, a key must not.
  test::Random random(7);
  for (int round = 0; round < 400; round++) {
    Instrument sound = plain();
    const uint8_t attack = static_cast<uint8_t>(random.below(5));
    sound.osc[0].attack = attack;
    sound.osc[0].decay = static_cast<uint8_t>(random.below(16));
    sound.osc[0].sustain = static_cast<uint8_t>(random.below(16));
    sound.osc[0].release = static_cast<uint8_t>(random.below(16));
    start(sound, 1);
    down(60);
    run(random.below(60));
    up(60);
    run(random.below(60));
    down(60);
    double t = 0;
    double peak = -1;
    run(60, [&] {
      t += 1000.0 / kRate;
      // With a fast decay the very top is over before the sample ends.
      if (peak < 0 && envelope(0) >= 250) peak = t;
    });
    // Sooner is right: an attack starts from where the last note has faded to.
    CHECK(peak > 0);
    CHECK(peak < 1 + attack_time_ms(attack) * 1.05);
  }
}

TEST(synth_short_tap_of_a_slow_sound_is_quiet) {
  // On a real SID a gate shorter than the first step of the attack turns the
  // envelope over from 0 to 255: a ghost note at full volume.
  for (int attack = 8; attack < 16; attack++) {
    for (double tap : {0.0, 0.1, 1.0, 2.5, 7.0, 21.0, 40.0}) {
      Instrument sound = plain();
      sound.osc[0].attack = static_cast<uint8_t>(attack);
      sound.osc[0].release = 9;
      start(sound, 1);
      run(5 + tap);
      down(60);
      run(tap);
      up(60);
      int top = 0;
      run(100, [&] { top = envelope(0) > top ? envelope(0) : top; });
      const double ms = attack_time_ms(static_cast<uint8_t>(attack));
      CHECK(top <= 2 + 255 * (tap + kStepMs) / ms);
    }
  }
}

TEST(synth_glides) {
  Instrument sound = plain(MODE_STACK2);
  sound.glide = 20;  // 200 ms
  start(sound);
  down(48);
  run(50);
  CHECK_NEAR(pitch(0), 48, 0.01);
  down(60);
  double last = pitch(0);
  run(100, [&] {
    CHECK(pitch(0) >= last);
    last = pitch(0);
    CHECK_EQ(envelope(0), 255);  // a slide keeps the envelope
  });
  CHECK_NEAR(pitch(0), 54, 0.3);
  CHECK_NEAR(pitch(1), 54, 0.3);
  run(90);
  CHECK(pitch(0) < 59.9);
  run(20);
  CHECK_NEAR(pitch(0), 60, 0.01);
  up(60);  // and back to the key that is still down
  run(100);
  CHECK_NEAR(pitch(0), 54, 0.3);
  up(48);
  run(5);
  CHECK_EQ(gates(), 0);
  down(72);  // no key was down: no slide
  run(1);
  CHECK_NEAR(pitch(0), 72, 0.01);

  // Poly slides from the last note, whether it is still down or not.
  sound.mode = MODE_POLY;
  start(sound);
  down(48);
  run(50);
  up(48);
  run(100);
  down(60);
  run(100);
  double middle = 0;
  for (int v = 0; v < 3; v++) {
    if (gate(v)) middle = pitch(v);
  }
  CHECK_NEAR(middle, 54, 0.3);
  run(120);
  CHECK(voice_at(60) >= 0);
}

TEST(synth_slide_leaves_a_stolen_voice_alone) {
  Instrument sound = plain(MODE_STACK2);
  sound.glide = 20;
  start(sound, 3);
  synth.write_instrument(1, plain());
  Part other = part_with(1, 2);
  other.channel = 2;
  synth.write_part(1, other);
  Part stack = part_with(0, 3);
  stack.channel = 1;
  synth.write_part(0, stack);
  down(48, 1);
  down(70, 2);  // takes the second voice of the stack
  run(10);
  CHECK_NEAR(pitch(1), 70, 0.01);
  down(60, 1);  // which takes it back
  run(10);
  CHECK_NEAR(pitch(1), 60, 0.01);
  up(70, 2);
  up(60, 1);
  up(48, 1);
  run(10);
  CHECK_EQ(gates(), 0);

  down(48, 1);
  down(60, 1);
  down(70, 2);
  run(10);
  up(60, 1);
  up(48, 1);
  run(10);
  CHECK_EQ(gates(), 1);
  CHECK_NEAR(pitch(1), 70, 0.01);
  up(70, 2);
  run(10);
  CHECK_EQ(gates(), 0);
}

TEST(synth_pedal_holds_notes) {
  start(plain());
  down(60);
  control(64, 127);
  up(60);
  down(64);
  run(50);
  CHECK(voice_at(60) >= 0);
  control(64, 0);  // 64 is still held by its key
  run(5);
  CHECK_EQ(gates(), 1);
  CHECK(voice_at(64) >= 0);
  up(64);
  run(5);
  CHECK_EQ(gates(), 0);

  // One voice: lifting the pedal goes back to the key that is down.
  start(plain(), 1);
  down(60);
  control(64, 127);
  down(67);
  up(67);
  run(5);
  CHECK(voice_at(67) == 0);
  control(64, 0);
  run(5);
  CHECK(voice_at(60) == 0);
  up(60);
  run(5);
  CHECK_EQ(gates(), 0);
}

TEST(synth_bends) {
  start(plain());
  down(60);
  for (int bend : {0, 4096, 8192, 12288, 16383}) {
    midi(0xE0, bend & 127, bend >> 7);
    run(3);
    CHECK_NEAR(pitch(0), 60 + (bend - 8192) / 4096.0, 0.01);
  }
}

TEST(synth_arpeggio) {
  for (uint8_t pattern = ARP_OFF; pattern < ARP_PATTERN_COUNT; pattern++) {
    Instrument sound = plain();
    sound.arp_pattern = pattern;
    sound.arp_rate = 25;  // 40 ms a step
    start(sound);
    down(48);
    uint8_t count = 0;
    const uint8_t *offsets = arp_offsets(pattern, count);
    double t = 0;
    run(40.0 * (count * 2 + 1), [&] {
      t += 1000.0 / kRate;
      const double in_step = fmod(t, 40);
      if (in_step < 3 || in_step > 37) return;
      CHECK_NEAR(pitch(0), 48 + offsets[int(t / 40) % count], 0.02);
    });
  }
}

TEST(synth_attack_table) {
  Instrument sound = plain(MODE_STACK2);
  sound.osc[0].wave = WAVE_TRIANGLE;
  sound.attack_steps = 4;
  sound.attack_step_ms = 30;
  sound.steps[0] = {WAVE_NOISE, 24};
  sound.steps[1] = {STEP_SAME, -12};
  sound.steps[2] = {STEP_SILENT, 0};
  sound.steps[3] = {WAVE_PULSE, 7};
  sound.steps[4] = {WAVE_NOISE, 1};  // not used
  start(sound);
  down(60);
  CHECK_EQ(wave(0), WAVE_NOISE);  // from the very first cycle
  const struct {
    int wave;
    int key;
  } want[6] = {{WAVE_NOISE, 84}, {WAVE_TRIANGLE, 48}, {WAVE_SILENT, 60},
               {WAVE_PULSE, 67}, {WAVE_TRIANGLE, 60}, {WAVE_TRIANGLE, 60}};
  run(15);
  for (int i = 0; i < 6; i++) {
    CHECK_EQ(wave(0), want[i].wave);
    CHECK_NEAR(pitch(0), want[i].key, 0.01);
    CHECK_EQ(wave(1), WAVE_SAW);  // the table is for oscillator 1 only
    CHECK_NEAR(pitch(1), 60, 0.01);
    run(30);
  }
}

TEST(synth_pulse_width_sweep) {
  Instrument sound = plain();
  sound.osc[0].wave = WAVE_PULSE;
  sound.osc[0].pulse_width = 2000;
  start(sound, 1);
  down(60);
  run(300, [] { CHECK_EQ(pulse(0), 2000); });

  sound.osc[0].pwm_depth = 50;
  sound.osc[0].pwm_rate = 20;  // 2 Hz
  synth.write_instrument(0, sound);
  int low = 4095;
  int high = 0;
  int rises = 0;
  bool above = pulse(0) > 2000;
  run(2000, [&] {
    const int now = pulse(0);
    low = now < low ? now : low;
    high = now > high ? now : high;
    if (now > 2100 && !above) rises++;
    above = now > 2100 || (above && now > 1900);
  });
  CHECK_NEAR(low, 2000 - 1023, 20);
  CHECK_NEAR(high, 2000 + 1023, 20);
  CHECK_EQ(rises, 4);

  sound.osc[0].pwm_depth = 100;
  sound.osc[0].pulse_width = 4000;
  synth.write_instrument(0, sound);
  // At 0 or 4095 the pulse would fall silent.
  run(1000, [] { CHECK(pulse(0) >= 64 && pulse(0) <= 4031); });
}

TEST(synth_vibrato) {
  Instrument sound = plain();
  sound.vibrato_depth = 50;
  sound.vibrato_rate = 50;   // 5 Hz
  sound.vibrato_delay = 30;  // 300 ms
  start(sound, 1);
  down(60);
  run(295, [] { CHECK_NEAR(pitch(0), 60, 0.005); });
  double low = 60;
  double high = 60;
  int rises = 0;
  bool above = false;
  const auto watch = [&] {
    const double now = pitch(0);
    low = now < low ? now : low;
    high = now > high ? now : high;
    if (now > 60.1 && !above) rises++;
    above = now > 60.1 || (above && now > 59.9);
  };
  run(1005, watch);
  CHECK_NEAR(low, 59.5, 0.03);
  CHECK_NEAR(high, 60.5, 0.03);
  CHECK_EQ(rises, 5);

  // The wheel works on a sound that has no vibrato.
  sound.vibrato_depth = 0;
  sound.vibrato_delay = 0;
  start(sound, 1);
  down(60);
  run(200, [] { CHECK_NEAR(pitch(0), 60, 0.005); });
  control(1, 127);
  low = high = 60;
  run(1000, watch);
  CHECK_NEAR(low, 59.5, 0.03);
  CHECK_NEAR(high, 60.5, 0.03);
  control(1, 0);
  run(5);
  CHECK_NEAR(pitch(0), 60, 0.005);
}

TEST(synth_filter_envelope) {
  Instrument sound = plain();
  sound.osc[0].filter = 1;
  sound.osc[0].release = 10;
  sound.filter_mode = FILTER_LOW;
  sound.cutoff = 200;
  sound.filter_amount = 1500;
  sound.filter_attack = 8;  // 100 ms
  sound.filter_decay = 8;   // 300 ms
  sound.filter_sustain = 6;
  sound.filter_release = 8;
  start(sound, 1);
  down(60);
  CHECK_EQ(cutoff(), 200);
  CHECK_EQ(regs()[0x17] & 7, 1);
  CHECK_EQ(regs()[0x18], FILTER_LOW << 4 | 15);
  int last = cutoff();
  const auto is_smooth = [&] {
    // The cutoff has to move in small steps, or a sweep is heard as a buzz.
    CHECK(abs(cutoff() - last) <= 3);
    last = cutoff();
  };
  run(50, is_smooth);
  CHECK_NEAR(cutoff(), 950, 40);
  run(52, is_smooth);
  CHECK_NEAR(cutoff(), 1700, 60);
  run(350, is_smooth);
  CHECK_NEAR(cutoff(), 200 + 1500 * 6 / 15, 15);
  up(60);
  run(400, is_smooth);
  CHECK_NEAR(cutoff(), 200, 15);

  // Downwards, and held at the end of the range.
  sound.cutoff = 1000;
  sound.filter_amount = -2000;
  start(sound, 1);
  down(60);
  run(60);
  CHECK_EQ(cutoff(), 0);
  run(500);
  CHECK_NEAR(cutoff(), 1000 - 2000 * 6 / 15, 15);
}

TEST(synth_filter_controls) {
  Instrument sound = plain();
  sound.osc[0].filter = 1;
  sound.filter_mode = FILTER_BAND;
  sound.cutoff = 600;
  sound.resonance = 8;
  start(sound, 1);
  down(60);
  run(5);
  CHECK_EQ(regs()[0x17] >> 4, 8);
  control(74, 96);
  control(71, 80);
  run(5);
  CHECK_EQ(cutoff(), 600 + 32 * 16);
  CHECK_EQ(regs()[0x17] >> 4, 12);
  control(74, 0);
  control(71, 127);
  run(5);
  CHECK_EQ(cutoff(), 0);
  CHECK_EQ(regs()[0x17] >> 4, 15);

  // An octave up doubles the cutoff at 100 percent.
  sound.key_track = 100;
  start(sound, 1);
  down(72);
  CHECK_NEAR(cutoff(), 1200, 2);
  start(sound, 1);
  down(48);
  CHECK_NEAR(cutoff(), 300, 2);

  sound.key_track = 0;
  sound.filter_lfo_depth = 40;
  sound.filter_lfo_rate = 40;  // 4 Hz
  start(sound, 1);
  down(60);
  int low = 2047;
  int high = 0;
  run(500, [&] {
    low = cutoff() < low ? cutoff() : low;
    high = cutoff() > high ? cutoff() : high;
  });
  CHECK_NEAR(low, 600 - 409, 12);
  CHECK_NEAR(high, 600 + 409, 12);
}

TEST(synth_velocity_loudness) {
  Instrument sound = plain();
  sound.velocity_loudness = 100;
  start(sound);
  // Full at 127, and every velocity is louder than the one before.
  int before = 0;
  for (int velocity = 1; velocity < 128; velocity++) {
    start(sound);
    midi(0x90, 60, velocity);
    const int gain = chips[0].voice_gain(voice_at(60));
    CHECK(gain > before);
    before = gain;
  }
  CHECK_EQ(before, int(SidChip::kFullGain));
  start(sound);
  midi(0x90, 60, 1);
  midi(0x90, 64, 64);
  midi(0x90, 67, 100);
  const double soft = chips[0].voice_gain(voice_at(60));
  const double half = chips[0].voice_gain(voice_at(64));
  const double firm = chips[0].voice_gain(voice_at(67));
  CHECK_NEAR(20 * log10(soft / SidChip::kFullGain), -30, 0.5);
  CHECK_NEAR(20 * log10(half / SidChip::kFullGain), -11, 0.5);
  CHECK_NEAR(20 * log10(firm / SidChip::kFullGain), -4, 0.5);

  // Half the amount is half the decibels, and 0 is none.
  sound.velocity_loudness = 50;
  start(sound);
  midi(0x90, 60, 1);
  CHECK_NEAR(20 * log10(chips[0].voice_gain(voice_at(60)) /
                        double(SidChip::kFullGain)), -15, 0.5);
  sound.velocity_loudness = 0;
  synth.write_instrument(0, sound);
  run(20);
  CHECK_EQ(chips[0].voice_gain(voice_at(60)), int(SidChip::kFullGain));

  // A voice that has faded out is an ordinary SID voice again.
  sound.velocity_loudness = 100;
  start(sound);
  midi(0x90, 60, 1);
  const int v = voice_at(60);
  up(60);
  run(200);
  CHECK(!synth.sounding());
  CHECK_EQ(chips[0].voice_gain(v), int(SidChip::kFullGain));
}

TEST(synth_velocity_moves_in_small_steps) {
  // A soft note takes over a loud voice, and then the other way round.
  Instrument sound = plain();
  sound.velocity_loudness = 100;
  start(sound, 1);
  midi(0x90, 60, 127);
  run(50);
  for (int velocity : {1, 127}) {
    const int from = chips[0].voice_gain(0);
    midi(0x90, 62, velocity);
    CHECK_EQ(chips[0].voice_gain(0), from);
    int last = from;
    int biggest = 0;
    run(8, [&] {
      const int gain = chips[0].voice_gain(0);
      if (abs(gain - last) > biggest) biggest = abs(gain - last);
      last = gain;
    });
    CHECK(biggest > 0);
    CHECK(biggest <= SidChip::kFullGain / 100);
    CHECK_EQ(last, velocity == 1 ? 64 : int(SidChip::kFullGain));
  }
}

TEST(synth_velocity_moves_with_the_attack) {
  // A loud note takes over a soft voice. With a fast attack it is there at once.
  // With a slow one its gain takes its time, since a jump of it is a thump on a
  // 6581, but it does not come later than a note from silence.
  const auto half_level = [](const Instrument &sound, bool take_over) {
    start(sound, 1);
    if (take_over) {
      midi(0x90, 60, 1);
      run(500);
    }
    midi(0x90, 62, 127);
    int samples = 0;
    int reached = -1;
    run(100, [&] {
      const int level = chips[0].voice_gain(0) * chips[0].envelope(0);
      if (reached < 0 && level >= SidChip::kFullGain * 128) reached = samples;
      samples++;
    });
    return reached * 1000.0 / kRate;
  };
  Instrument sound = plain();
  sound.velocity_loudness = 100;
  sound.osc[0].sustain = 15;
  sound.osc[0].attack = 0;
  CHECK(half_level(sound, true) < 3);
  for (int attack : {1, 2, 3, 5, 7}) {
    sound.osc[0].attack = static_cast<uint8_t>(attack);
    const double fresh = half_level(sound, false);
    const double taken = half_level(sound, true);
    CHECK(fresh > 0);
    CHECK(taken > 0 && taken < fresh + 0.5);
    CHECK(taken > (fresh < 20 ? fresh : 20) * 0.8);
  }
}

TEST(synth_velocity_soft_after_loud) {
  // A soft note takes over a loud voice. On an 8580 the loud level is gone in
  // 5 ms, whatever the attack. On a 6581 that would be a thump, so there it goes
  // with the attack.
  const auto fall_ms = [](uint8_t attack, uint8_t model) {
    Instrument sound = plain();
    sound.velocity_loudness = 100;
    sound.osc[0].sustain = 15;
    sound.osc[0].attack = attack;
    start(sound, 1);
    chips[0].set_model(model);
    midi(0x90, 60, 127);
    run(1000);
    midi(0x90, 62, 1);
    int samples = 0;
    run(100, [&] { samples += chips[0].voice_gain(0) > 64 ? 1 : 0; });
    return samples * 1000.0 / kRate;
  };
  for (uint8_t attack : {0, 3, 5, 9, 10}) {
    CHECK_NEAR(fall_ms(attack, CHIP_8580), 4.5, 0.5);
  }
  CHECK(fall_ms(0, CHIP_6581) < 5);
  CHECK(fall_ms(3, CHIP_6581) > 15);
  for (uint8_t attack : {5, 9, 10}) {
    const double ms = fall_ms(attack, CHIP_6581);
    CHECK(ms > 35 && ms < 50);
  }
}

TEST(synth_velocity_brightness) {
  Instrument sound = plain();
  sound.filter_mode = FILTER_LOW;
  sound.cutoff = 1600;
  sound.osc[0].filter = 1;
  sound.velocity_brightness = 100;
  start(sound);
  midi(0x90, 48, 127);
  CHECK_EQ(cutoff(), 1600);
  // The latest note decides, also while the others are still held, and keeps
  // its cutoff while it fades.
  midi(0x90, 52, 1);
  run(5);
  CHECK_EQ(cutoff(), 200);
  up(52);
  run(1);
  CHECK_EQ(cutoff(), 200);
  midi(0x90, 55, 64);
  run(5);
  CHECK_EQ(cutoff(), 566);

  // A note that does not go through the filter leaves it alone.
  Instrument open = plain();
  open.velocity_brightness = 100;
  synth.write_instrument(1, open);
  midi(0xC0, 1, 0);
  midi(0x90, 72, 127);
  run(5);
  CHECK_EQ(cutoff(), 566);

  // Half the amount is half the octaves, and 0 is none.
  sound.velocity_brightness = 50;
  start(sound);
  midi(0x90, 48, 1);
  CHECK_EQ(cutoff(), 566);
  sound.velocity_brightness = 0;
  start(sound);
  midi(0x90, 48, 1);
  CHECK_EQ(cutoff(), 1600);
}

TEST(synth_velocity_belongs_to_the_key) {
  // A stack has one velocity, and goes back to that of the older key.
  Instrument sound = plain(MODE_STACK3);
  sound.filter_mode = FILTER_LOW;
  sound.cutoff = 1600;
  for (Oscillator &osc : sound.osc) osc.filter = 1;
  sound.velocity_loudness = sound.velocity_brightness = 100;
  for (int glide : {0, 2}) {
    sound.glide = static_cast<uint8_t>(glide);
    start(sound);
    midi(0x90, 48, 1);
    for (int v = 0; v < 3; v++) CHECK_EQ(chips[0].voice_gain(v), 64);
    CHECK_EQ(cutoff(), 200);
    midi(0x90, 60, 127);
    run(40);
    for (int v = 0; v < 3; v++) {
      CHECK_EQ(chips[0].voice_gain(v), int(SidChip::kFullGain));
    }
    CHECK_EQ(cutoff(), 1600);
    up(60);
    run(40);
    CHECK_EQ(gates(), 3);
    for (int v = 0; v < 3; v++) CHECK_EQ(chips[0].voice_gain(v), 64);
    CHECK_EQ(cutoff(), 200);
  }
  // The same when the pedal lets go of the younger key.
  start(sound);
  midi(0x90, 48, 1);
  control(64, 127);
  midi(0x90, 60, 127);
  up(60);
  run(40);
  CHECK_EQ(chips[0].voice_gain(0), int(SidChip::kFullGain));
  control(64, 0);
  run(40);
  CHECK_EQ(chips[0].voice_gain(0), 64);
}

TEST(synth_shares_the_filter) {
  Instrument low = plain();
  low.osc[0].filter = 1;
  low.filter_mode = FILTER_LOW;
  low.cutoff = 500;
  Instrument high = low;
  high.filter_mode = FILTER_HIGH;
  high.cutoff = 1500;
  start(low, 1);
  synth.write_instrument(1, high);
  synth.write_instrument(2, plain());
  for (uint8_t i = 1; i < 3; i++) {
    Part part = part_with(i, static_cast<uint8_t>(1 << i));
    part.channel = static_cast<uint8_t>(i + 1);
    synth.write_part(i, part);
  }
  Part part = part_with(0, 1);
  part.channel = 1;
  synth.write_part(0, part);

  down(60, 1);
  CHECK_EQ(regs()[0x18] >> 4, FILTER_LOW);
  CHECK_EQ(cutoff(), 500);
  down(60, 3);  // does not use it, so it leaves it alone
  run(5);
  CHECK_EQ(regs()[0x18] >> 4, FILTER_LOW);
  CHECK_EQ(regs()[0x17] & 7, 1);
  down(60, 2);  // the latest note that does has it
  run(5);
  CHECK_EQ(regs()[0x18] >> 4, FILTER_HIGH);
  CHECK_NEAR(cutoff(), 1500, 1);
  CHECK_EQ(regs()[0x17] & 7, 3);

  // A voice that went through the filter comes out with the note, not later.
  start(low, 1);
  synth.write_instrument(1, plain());
  down(60);
  run(20);
  CHECK_EQ(regs()[0x17] & 7, 1);
  midi(0xC0, 1, 0);
  down(62);
  CHECK_EQ(regs()[0x17] & 7, 0);
}

TEST(synth_edit_brings_in_the_filter) {
  // A held note goes into the filter as soon as its sound says so, whether nobody
  // has used the filter yet or another sound has.
  for (int before = 0; before < 2; before++) {
    Instrument sound = plain();
    sound.filter_mode = FILTER_LOW;
    sound.cutoff = 400;
    start(sound);
    Instrument other = plain();
    other.osc[0].filter = 1;
    other.filter_mode = FILTER_HIGH;
    other.cutoff = 1500;
    synth.write_instrument(1, other);
    if (before != 0) {
      midi(0xC0, 1, 0);
      down(50);
      run(20);
      up(50);
      run(500);
      midi(0xC0, 0, 0);
    }
    down(60);
    run(20);
    const int v = voice_at(60);
    CHECK_EQ(regs()[0x17] >> v & 1, 0);
    sound.osc[0].filter = 1;
    synth.write_instrument(0, sound);
    run(5);
    CHECK(gate(v));
    CHECK_EQ(regs()[0x17] >> v & 1, 1);
    CHECK_EQ(regs()[0x18] >> 4, FILTER_LOW);
    CHECK_NEAR(cutoff(), 400, 1);
  }
}

// Two sounds that go through the filter, each on a channel and a voice of its own.
void share_filter(Instrument &low, Instrument &high) {
  low = plain();
  low.osc[0].filter = 1;
  low.filter_mode = FILTER_LOW;
  low.cutoff = 500;
  high = low;
  high.filter_mode = FILTER_HIGH;
  high.cutoff = 1500;
  start(low, 1);
  synth.write_instrument(1, high);
  for (uint8_t i = 0; i < 2; i++) {
    Part part = part_with(i, static_cast<uint8_t>(1 << i));
    part.channel = static_cast<uint8_t>(i + 1);
    synth.write_part(i, part);
  }
}

TEST(synth_edit_gives_the_filter_back) {
  // Off and on again: the latest note has its own filter back, and follows edits.
  Instrument low;
  Instrument high;
  share_filter(low, high);
  down(60, 1);
  run(5);
  down(64, 2);
  run(5);
  high.filter_mode = FILTER_NONE;
  synth.write_instrument(1, high);
  run(20);
  high.filter_mode = FILTER_HIGH;
  synth.write_instrument(1, high);
  run(20);
  CHECK_EQ(regs()[0x17] & 7, 3);
  CHECK_EQ(regs()[0x18] >> 4, FILTER_HIGH);
  CHECK_NEAR(cutoff(), 1500, 1);
  high.cutoff = 1200;
  synth.write_instrument(1, high);
  run(20);
  CHECK_NEAR(cutoff(), 1200, 1);

  // The older of two held notes comes back in: the later one keeps the filter.
  low.filter_mode = FILTER_NONE;
  synth.write_instrument(0, low);
  run(20);
  low.filter_mode = FILTER_LOW;
  synth.write_instrument(0, low);
  run(20);
  CHECK_EQ(regs()[0x17] & 7, 3);
  CHECK_EQ(regs()[0x18] >> 4, FILTER_HIGH);

  // A held note comes in while the note that has the filter only fades.
  share_filter(low, high);
  high.osc[0].release = 9;
  synth.write_instrument(1, high);
  low.osc[0].filter = 0;
  synth.write_instrument(0, low);
  down(60, 1);
  run(5);
  down(64, 2);
  run(5);
  up(64, 2);
  run(5);
  low.osc[0].filter = 1;
  synth.write_instrument(0, low);
  run(5);
  CHECK_EQ(regs()[0x18] >> 4, FILTER_LOW);
  CHECK_NEAR(cutoff(), 500, 1);
}

TEST(synth_edit_leaves_a_fading_note_its_filter) {
  // The sound that sets the filter goes out of it while another note only fades,
  // which must go on being heard, also after an edit of a third sound.
  Instrument low;
  Instrument high;
  share_filter(low, high);
  low.osc[0].release = 12;
  synth.write_instrument(0, low);
  down(60, 1);
  run(5);
  down(64, 2);
  run(5);
  up(60, 1);
  run(5);
  high.filter_mode = FILTER_NONE;
  synth.write_instrument(1, high);
  run(20);
  CHECK(envelope(0) > 100);
  CHECK_EQ(regs()[0x17] & 7, 1);
  CHECK_EQ(regs()[0x18] >> 4, FILTER_LOW);
  synth.write_instrument(5, plain());
  run(20);
  CHECK_EQ(regs()[0x18] >> 4, FILTER_LOW);
}

TEST(synth_edit_does_not_start_the_filter_again) {
  // Out of the filter for a moment and back in: the envelope of a held note has
  // run and only goes to its sustain level, here 0, without a new peak.
  Instrument low;
  Instrument high;
  for (int others = 0; others < 2; others++) {
    share_filter(low, high);
    high.filter_mode = FILTER_LOW;
    high.cutoff = 200;
    high.filter_amount = 1000;
    high.filter_attack = 2;
    high.filter_decay = 5;
    high.filter_sustain = 0;
    synth.write_instrument(1, high);
    if (others != 0) down(60, 1);
    run(5);
    down(64, 2);
    int peak = 0;
    run(100, [&] { peak = cutoff() > peak ? cutoff() : peak; });
    CHECK(peak > 1000);
    run(1000);
    CHECK_NEAR(cutoff(), 200, 5);
    high.osc[0].filter = 0;
    high.filter_mode = FILTER_NONE;
    synth.write_instrument(1, high);
    run(20);
    high.osc[0].filter = 1;
    high.filter_mode = FILTER_LOW;
    synth.write_instrument(1, high);
    run(4);
    peak = 0;
    run(300, [&] { peak = cutoff() > peak ? cutoff() : peak; });
    CHECK(peak < 520);  // it may glide there from the 500 of the other sound
    CHECK_NEAR(cutoff(), 200, 5);
  }
}

TEST(synth_edit_leaves_the_filter_to_others) {
  // Two parts go through the filter and the later one sets it. Without a filter in
  // that sound the other would be routed to no output and fall silent.
  Instrument low = plain();
  low.osc[0].filter = 1;
  low.filter_mode = FILTER_LOW;
  low.cutoff = 500;
  Instrument high = low;
  high.filter_mode = FILTER_HIGH;
  high.cutoff = 1500;
  start(low, 1);
  synth.write_instrument(1, high);
  for (uint8_t i = 0; i < 2; i++) {
    Part part = part_with(i, static_cast<uint8_t>(1 << i));
    part.channel = static_cast<uint8_t>(i + 1);
    synth.write_part(i, part);
  }
  down(60, 1);
  run(5);
  down(64, 2);
  run(5);
  CHECK_EQ(regs()[0x18] >> 4, FILTER_HIGH);
  high.filter_mode = FILTER_NONE;
  synth.write_instrument(1, high);
  run(5);
  CHECK_EQ(gates(), 2);
  CHECK_EQ(regs()[0x17] & 7, 1);
  CHECK_EQ(regs()[0x18] >> 4, FILTER_LOW);
  CHECK_NEAR(cutoff(), 500, 1);
}

TEST(synth_parts_share_the_voices) {
  start(plain(), 1);
  for (uint8_t i = 0; i < 3; i++) {
    Instrument sound = plain();
    sound.osc[0].wave = static_cast<uint8_t>(1 << i);  // triangle, saw, pulse
    synth.write_instrument(i, sound);
  }
  // Two on a split keyboard, one on its own channel.
  Part bass = part_with(0, 1);
  bass.key_high = 47;
  bass.transpose = 12;
  Part lead = part_with(1, 2);
  lead.key_low = 48;
  Part third = part_with(2, 4);
  third.channel = 10;
  bass.channel = lead.channel = 1;
  synth.write_part(0, bass);
  synth.write_part(1, lead);
  synth.write_part(2, third);

  down(40, 1);
  CHECK_EQ(gates(), 1);
  CHECK_NEAR(pitch(0), 52, 0.01);
  down(48, 1);
  CHECK_EQ(gates(), 2);
  CHECK_NEAR(pitch(1), 48, 0.01);
  down(50, 10);
  CHECK_EQ(gates(), 3);
  CHECK_NEAR(pitch(2), 50, 0.01);
  for (int v = 0; v < 3; v++) CHECK_EQ(wave(v), 1 << v);
  down(47, 2);  // no part listens there
  CHECK_NEAR(pitch(0), 52, 0.01);
  up(50, 1);  // not the channel of that note
  run(5);
  CHECK_EQ(gates(), 3);
  up(50, 10);
  run(5);
  CHECK_EQ(gates(), 2);

  // All three in unison on any channel. Off means off.
  for (uint8_t i = 0; i < 3; i++) {
    synth.write_part(i, part_with(i, static_cast<uint8_t>(1 << i)));
  }
  run(100);
  down(60, 7);
  CHECK_EQ(gates(), 3);
  up(60, 7);
  run(100);
  Part off = part_with(1, 2);
  off.enabled = 0;
  synth.write_part(1, off);
  down(60, 7);
  CHECK(gate(0) && !gate(1) && gate(2));
}

TEST(synth_part_that_is_off_follows_the_wheels) {
  // The wheels and knobs move while the part is off. When it is on again it must
  // not go on from where they were before.
  Instrument sound = plain();
  sound.osc[0].filter = 1;
  sound.filter_mode = FILTER_LOW;
  sound.cutoff = 1000;
  sound.resonance = 4;
  start(sound);
  midi(0xE0, 127, 127);
  control(1, 127);
  control(71, 127);
  control(74, 127);
  Part part = part_with(0, 7);
  part.enabled = 0;
  synth.write_part(0, part);
  midi(0xE0, 0, 64);
  control(1, 0);
  control(71, 64);
  control(74, 64);
  control(7, 0);  // the volume is still only for parts that are on
  CHECK_EQ(synth.volume(), 127);
  part.enabled = 1;
  synth.write_part(0, part);
  down(60);
  double low = 200;
  double high = 0;
  run(400, [&] {
    low = fmin(low, pitch(0));
    high = fmax(high, pitch(0));
  });
  CHECK_NEAR(low, 60, 0.01);
  CHECK_NEAR(high, 60, 0.01);
  CHECK_NEAR(cutoff(), 1000, 1);
  CHECK_EQ(regs()[0x17] >> 4, 4);
}

TEST(synth_edits_while_playing) {
  Instrument sound = plain();
  start(sound);
  Instrument other = plain();
  other.osc[0].wave = WAVE_PULSE;
  synth.write_instrument(5, other);
  down(60);
  run(5);
  const int v = voice_at(60);
  midi(0xC0, 5, 0);  // a note that sounds keeps its sound
  run(5);
  CHECK_EQ(wave(v), WAVE_SAW);
  down(64);
  CHECK_EQ(wave(voice_at(64)), WAVE_PULSE);
  up(60);
  up(64);
  run(5);
  CHECK_EQ(gates(), 0);
  synth.write_instrument(127, sound);
  midi(0xC0, 127, 0);  // every program number has a slot
  down(64);
  CHECK_EQ(wave(voice_at(64)), WAVE_SAW);

  start(sound);
  down(60);
  run(5);
  sound.osc[0].wave = WAVE_TRIANGLE;  // an edit is heard at once
  synth.write_instrument(0, sound);
  run(5);
  CHECK_EQ(wave(0), WAVE_TRIANGLE);
  CHECK(gate(0));
  synth.write_part(0, part_with(0, 7));  // the same part again: no change
  run(5);
  CHECK(gate(0));
  sound.mode = MODE_STACK3;
  synth.write_instrument(0, sound);
  run(5);
  CHECK_EQ(gates(), 0);
  down(60);
  CHECK_EQ(gates(), 3);
  synth.write_part(0, part_with(0, 1));
  run(5);
  CHECK_EQ(gates(), 0);
}

TEST(synth_all_off) {
  Instrument sound = plain();
  sound.osc[0].release = 13;  // 9 s
  start(sound);
  for (int key : {60, 64, 67}) down(key);
  control(64, 127);
  run(20);
  control(123, 0);
  run(5);
  CHECK_EQ(gates(), 0);
  run(100);
  CHECK(synth.sounding());  // the release is heard
  control(120, 0);
  run(40);
  CHECK(!synth.sounding());
  for (int v = 0; v < 3; v++) CHECK_EQ(envelope(v), 0);

  // Hosts send both, and the second must not undo the first.
  down(60);
  run(20);
  control(120, 0);
  control(123, 0);
  run(40);
  CHECK(!synth.sounding());

  // The tail of a part that has just been switched off.
  down(60);
  run(20);
  Part off = part_with(0, 7);
  off.enabled = 0;
  synth.write_part(0, off);
  run(50);
  CHECK(synth.sounding());
  control(120, 0);
  run(40);
  CHECK(!synth.sounding());
  down(60);
  run(5);
  CHECK(!synth.sounding());
}

TEST(synth_ignores_odd_midi) {
  start(plain());
  down(60);
  run(20);
  uint8_t before[kSidRegisters];
  memcpy(before, regs(), sizeof(before));
  for (int status : {0x00, 0x7F, 0x90, 0xA0, 0xD0, 0xE0, 0xF0, 0xF8, 0xFF}) {
    // Data bytes above 127 are never legal, and pressure is not used.
    const bool used = status == 0x90 || status == 0xE0;
    synth.midi(0, static_cast<uint8_t>(status), used ? 200 : 60, 100);
    synth.midi(0, static_cast<uint8_t>(status), 60, 200);
  }
  synth.midi(1, 0x90, 72, 100);  // a SID that is not there
  synth.midi(255, 0x80, 60, 0);
  control(12, 99);
  run(20);
  CHECK(memcmp(before, regs(), sizeof(before)) == 0);
}

TEST(synth_leaves_no_note_hanging) {
  test::Random random(99);
  const auto pick = [&random](int low, int high) {
    return static_cast<uint8_t>(low + int(random.below(uint32_t(high - low + 1))));
  };
  for (int round = 0; round < 150; round++) {
    start(plain());
    for (int slot = 0; slot < 6; slot++) {
      Instrument sound = plain(pick(0, 2));
      for (Oscillator &osc : sound.osc) {
        osc.release = pick(0, 6);
        osc.sustain = pick(0, 15);
        osc.wave = pick(0, 8);
      }
      sound.glide = pick(0, 1) != 0 ? pick(0, 30) : uint8_t{0};
      sound.attack_steps = pick(0, 8);
      synth.write_instrument(static_cast<uint8_t>(slot), sound);
    }
    const auto new_part = [&] {
      Part part = part_with(pick(0, 5), pick(1, 7));
      part.enabled = pick(0, 3) != 0;
      part.channel = pick(0, 2);
      part.key_low = pick(0, 1) != 0 ? uint8_t{0} : uint8_t{60};
      return part;
    };
    for (uint8_t i = 0; i < 3; i++) synth.write_part(i, new_part());

    bool held[2][128] = {};
    for (int event = 0; event < 60; event++) {
      const int channel = pick(1, 2);
      const int key = pick(48, 72);
      switch (pick(0, 11)) {
        case 0:
          control(64, pick(0, 1) * 127);
          break;
        case 1:
          midi(0xB0 + channel - 1, 64, pick(0, 1) * 127);
          break;
        case 2:
          midi(0xC0 + channel - 1, pick(0, 5), 0);
          break;
        case 3:
          if (pick(0, 3) == 0) synth.write_part(pick(0, 2), new_part());
          break;
        case 4:
          if (pick(0, 5) == 0) control(pick(0, 1) != 0 ? 123 : 120, 0);
          break;
        default:
          if (held[channel - 1][key]) {
            up(key, channel);
          } else {
            down(key, channel);
          }
          held[channel - 1][key] = !held[channel - 1][key];
      }
      if (pick(0, 2) == 0) run(pick(0, 8));
    }
    // Every key and the pedal up: silence, after the longest release.
    for (int channel = 1; channel < 3; channel++) {
      for (int key = 0; key < 128; key++) {
        if (held[channel - 1][key]) up(key, channel);
      }
      midi(0xB0 + channel - 1, 64, 0);
    }
    run(10);
    CHECK_EQ(gates(), 0);
    run(260);
    CHECK(!synth.sounding());
    for (int v = 0; v < 3; v++) CHECK_EQ(envelope(v), 0);
  }
}
