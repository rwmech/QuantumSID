/*
 * File: test_engine.cpp
 * Description: Tests for engine.h as the firmware uses it: commands in, audio
 *   and events out. Pitch and filter are measured in the audio itself.
 * Status: complete
 * Required libraries: third_party/resid16
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "engine.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <initializer_list>
#include <vector>

#include "qsid_crc.h"
#include "qsid_instrument.h"
#include "qsid_presets.h"
#include "test.h"
#include "tune_builder.h"

using namespace qsid;
using test::TuneFile;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr uint32_t kRate = 48000;
constexpr int kNoReply = -1;

using Sound = std::vector<int16_t>;

struct Answer {
  uint8_t type;
  size_t len;
  uint8_t payload[kMaxPayload + 8];  // the last 8 must stay as they are
};
Answer answer;

void send(uint8_t type, const uint8_t *payload, size_t len) {
  memset(&answer, 0xA5, sizeof(answer));
  engine::command(type, payload, len, &answer.type, answer.payload, &answer.len);
  for (size_t i = 0; i < 8; i++) CHECK(answer.payload[kMaxPayload + i] == 0xA5);
}

void read_instrument(int slot) {
  const uint8_t payload = static_cast<uint8_t>(slot);
  send(CMD_INSTR_READ, &payload, 1);
}

// The result code of an ACK, or kNoReply. Other replies count as a failure.
int result() {
  if (answer.type == 0) return kNoReply;
  CHECK_EQ(answer.type, MSG_ACK);
  CHECK_EQ(answer.len, 1);
  return answer.payload[0];
}
int send(uint8_t type, std::initializer_list<int> bytes = {}) {
  uint8_t payload[kMaxPayload];
  size_t len = 0;
  for (int byte : bytes) payload[len++] = static_cast<uint8_t>(byte);
  send(type, payload, len);
  return result();
}

Status status() {
  send(CMD_STATUS, nullptr, 0);
  Status out = {};
  CHECK_EQ(answer.type, MSG_STATUS);
  CHECK(decode_status(answer.payload, answer.len, out));
  return out;
}

int config(int id, int value) {
  return send(CMD_CONFIG, {id, value & 255, value >> 8});
}
void midi(int state, int a, int b) {
  CHECK_EQ(send(CMD_MIDI, {0, state, a, b}), kNoReply);
}
void down(int key) { midi(0x90, key, 100); }
void up(int key) { midi(0x80, key, 0); }
// By name, because the numbers move when sounds are added.
void choose(const char *name) {
  size_t i = 0;
  while (i < preset_count() && strcmp(preset(i).instrument.name, name) != 0) i++;
  CHECK(i < preset_count());
  midi(0xC0, static_cast<int>(i), 0);
}

int write_instrument(int slot, const Instrument &instrument) {
  uint8_t payload[1 + kInstrumentSize];
  payload[0] = static_cast<uint8_t>(slot);
  memcpy(payload + 1, &instrument, kInstrumentSize);
  send(CMD_INSTR_WRITE, payload, sizeof(payload));
  return result();
}
int write_part(int index, const Part &part) {
  uint8_t payload[1 + kPartSize];
  payload[0] = static_cast<uint8_t>(index);
  memcpy(payload + 1, &part, kPartSize);
  send(CMD_PART_WRITE, payload, sizeof(payload));
  return result();
}

int begin_upload(size_t size) {
  uint8_t payload[4];
  put_u32(payload, static_cast<uint32_t>(size));
  send(CMD_TUNE_BEGIN, payload, 4);
  return result();
}
int upload_piece(const uint8_t *file, size_t offset, size_t count) {
  uint8_t payload[kMaxPayload];
  put_u32(payload, static_cast<uint32_t>(offset));
  memcpy(payload + 4, file + offset, count);
  send(CMD_TUNE_DATA, payload, 4 + count);
  return result();
}
int end_upload(uint32_t crc) {
  uint8_t payload[4];
  put_u32(payload, crc);
  send(CMD_TUNE_END, payload, 4);
  return result();
}
int upload(const uint8_t *file, size_t size) {
  if (begin_upload(size) != RES_OK) return -2;
  for (size_t at = 0; at < size; at += kMaxTuneChunk) {
    const size_t left = size - at;
    if (upload_piece(file, at, left < kMaxTuneChunk ? left : kMaxTuneChunk) != RES_OK) {
      return -3;
    }
  }
  return end_upload(crc32(file, size));
}
int upload(const TuneFile &file) { return upload(file.bytes, file.size); }

Sound render(double ms, size_t block = 64, uint32_t rate = kRate) {
  Sound out(static_cast<size_t>(lround(ms * rate / 1000)));
  for (size_t at = 0; at < out.size(); at += block) {
    const size_t left = out.size() - at;
    engine::render(&out[at], left < block ? left : block);
  }
  return out;
}

int event() {
  uint8_t code = 0;
  return engine::poll_event(&code) ? code : kNoReply;
}

// A module that has just started, with its start event read.
void boot(uint32_t rate = kRate) {
  engine::init(rate);
  CHECK_EQ(event(), EVT_MODULE_STARTED);
  CHECK_EQ(event(), kNoReply);
}

double rms(const Sound &sound) {
  double mean = 0;
  for (int16_t s : sound) mean += s;
  mean /= double(sound.size());
  double sum = 0;
  for (int16_t s : sound) sum += (s - mean) * (s - mean);
  return sqrt(sum / double(sound.size()));
}
// What is heard of a note after its first 50 ms: each 10 ms without its mean.
// The offset of a 6581 voice moves with its envelope, and rms() takes that for
// sound even if the waveform is silent.
double heard(const Sound &sound) {
  constexpr size_t kPiece = 480;
  double sum = 0;
  size_t pieces = 0;
  for (size_t at = 5 * kPiece; at + kPiece <= sound.size(); at += kPiece) {
    const double level = rms(Sound(sound.begin() + long(at),
                                   sound.begin() + long(at + kPiece)));
    sum += level * level;
    pieces++;
  }
  return pieces == 0 ? 0 : sqrt(sum / double(pieces));
}
double db(double ratio) { return 20 * log10(ratio); }
int peak(const Sound &sound) {
  int top = 0;
  for (int16_t s : sound) top = abs(int(s)) > top ? abs(int(s)) : top;
  return top;
}
// How far the output moves. A constant level, which cannot be heard, is 0.
int swing(const Sound &sound) {
  const auto ends = std::minmax_element(sound.begin(), sound.end());
  return *ends.second - *ends.first;
}
int biggest_step(const Sound &sound) {
  int top = 0;
  for (size_t i = 1; i < sound.size(); i++) {
    const int step = abs(sound[i] - sound[i - 1]);
    top = step > top ? step : top;
  }
  return top;
}

// The frequency of a simple wave, from where it crosses its mean.
double hertz(const Sound &sound, uint32_t rate) {
  double mean = 0;
  for (int16_t s : sound) mean += s;
  mean /= double(sound.size());
  double first = -1;
  double last = -1;
  int count = 0;
  bool below = false;
  for (size_t i = 1; i < sound.size(); i++) {
    const double a = sound[i - 1] - mean;
    const double b = sound[i] - mean;
    if (b < -50) below = true;
    if (!below || a >= 0 || b < 0) continue;
    below = false;
    const double at = double(i) - b / (b - a);
    if (count++ == 0) first = at;
    last = at;
  }
  return count > 1 ? (count - 1) * double(rate) / (last - first) : 0;
}

// Level of one frequency, with a window that keeps the others out.
double level_at(const Sound &sound, double frequency) {
  double re = 0;
  double im = 0;
  const double n = double(sound.size());
  for (size_t i = 0; i < sound.size(); i++) {
    const double w = 0.5 - 0.5 * cos(2 * kPi * double(i) / n);
    const double phase = 2 * kPi * frequency * double(i) / kRate;
    re += w * sound[i] * cos(phase);
    im += w * sound[i] * sin(phase);
  }
  return 4 * sqrt(re * re + im * im) / n;
}

// How much of a note lies in its harmonics from 2 kHz up, in dB below the rest.
double brightness(const Sound &sound, double base) {
  double low = 0;
  double high = 0;
  for (int h = 1; h * base < 10000; h++) {
    const double level = level_at(sound, h * base);
    (h * base < 2000 ? low : high) += level * level;
  }
  return 10 * log10(high / low);
}

Instrument steady(uint8_t waveform) {
  Instrument out;
  default_instrument(out);
  out.filter_mode = FILTER_NONE;
  out.osc[0].wave = waveform;
  out.osc[0].attack = 0;
  out.osc[0].sustain = 15;
  out.osc[0].release = 3;
  return out;
}

// A tune that sounds one triangle note of 421 Hz from its start.
TuneFile tone_tune() {
  TuneFile file;
  file.at(0x1000, {0xA9, 0x0F, 0x8D, 0x18, 0xD4, 0xA9, 0xF0, 0x8D, 0x06, 0xD4,
                   0xA9, 0x1C, 0x8D, 0x01, 0xD4, 0xA9, 0x11, 0x8D, 0x04, 0xD4, 0x60});
  file.at(0x1040, {0x60});
  return file;
}
constexpr double kToneHertz = 0x1C00 * 985248.0 / 16777216;

// What the spec says about each command's payload length.
bool legal_length(int type, size_t len) {
  switch (type) {
    case 0x13: case 0x31: case 0x42: return len == 1;
    case 0x40: return len == 3;
    case 0x10: case 0x12: case 0x20: return len == 4;
    case 0x11: return len >= 5 && len <= 240;
    case 0x30: return len == 101;
    case 0x32: return len == 9;
    case 0x41: return len >= 3 && len <= 201 && len % 2 == 1;
    default: return len == 0;
  }
}
bool in_spec(int type) {
  for (int known : {0x01, 0x02, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x20,
                    0x21, 0x30, 0x31, 0x32, 0x40, 0x41, 0x42}) {
    if (type == known) return true;
  }
  return false;
}

}  // namespace

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------

TEST(engine_pitch_of_the_audio) {
  for (uint32_t rate : {44100u, 48000u, 96000u}) {
    boot(rate);
    CHECK_EQ(write_instrument(0, steady(WAVE_TRIANGLE)), RES_OK);
    for (int key = 33; key <= 105; key += 8) {
      down(key);
      render(40, 64, rate);
      const double want = 440 * pow(2, (key - 69) / 12.0);
      // 0.06 Hz is one step of the SID's frequency register.
      CHECK_NEAR(hertz(render(600, 64, rate), rate), want, 0.04 + want * 2e-4);
      up(key);
      render(120, 64, rate);
    }
  }
}

TEST(engine_envelope_is_heard) {
  boot();
  Instrument sound = steady(WAVE_TRIANGLE);
  sound.osc[0].attack = 10;  // 500 ms
  sound.osc[0].decay = 0;
  sound.osc[0].sustain = 8;
  sound.osc[0].release = 10;  // 1.5 s
  write_instrument(0, sound);
  CHECK_EQ(peak(render(20)), 0);
  down(69);
  render(115);
  const double quarter = rms(render(20));
  render(230);
  const double three_quarters = rms(render(20));
  CHECK_NEAR(three_quarters / quarter, 3, 0.15);
  render(200);
  const double held = rms(render(20));
  CHECK_NEAR(held / quarter, 4 * 8 / 15.0, 0.15);
  CHECK_EQ(engine::state(), STATE_KEYBOARD);
  up(69);
  render(1700);
  CHECK(rms(render(20)) < 2);
  CHECK_EQ(engine::state(), STATE_IDLE);
}

TEST(engine_filter_changes_the_spectrum) {
  boot();
  Instrument sound = steady(WAVE_SAW);
  sound.osc[0].filter = 1;
  sound.filter_mode = FILTER_LOW;
  sound.cutoff = 100;
  sound.filter_amount = 1900;
  sound.filter_decay = 10;  // 1.5 s
  write_instrument(0, sound);
  down(45);
  // The filter opens with the note and closes over the decay.
  const double open = brightness(render(150), 110);
  render(500);
  const double half = brightness(render(150), 110);
  render(700);
  const double closed = brightness(render(150), 110);
  CHECK(open > half + 6);
  CHECK(half > closed + 6);

  // The same by hand, with controller 74.
  sound.cutoff = 256;
  sound.filter_amount = 0;
  write_instrument(0, sound);
  double before = -200;
  for (int value : {50, 56, 64, 80}) {
    midi(0xB0, 74, value);
    render(60);
    const double now = brightness(render(150), 110);
    CHECK(now > before + 2);
    before = now;
  }
}

TEST(engine_presets_are_heard) {
  for (uint8_t chip : {CHIP_8580, CHIP_6581}) {
    boot();
    config(CFG_CHIP_MODEL, chip);
    for (size_t i = 0; i < preset_count(); i++) {
      midi(0xC0, static_cast<int>(i), 0);
      for (int key : {48, 55, 64}) down(key);
      const Sound sound = render(400);
      CHECK(heard(sound) > 150);  // 350 and up, and 35 for a silent waveform
      CHECK(peak(sound) < 32767);
      midi(0xB0, 120, 0);
      render(60);
      CHECK_EQ(engine::state(), STATE_IDLE);
    }
  }
}

TEST(engine_6581_notes_do_not_thump) {
  // Each voice of a 6581 has a DC offset, and taking one into the filter or out
  // of it moves the output by a sixth of the range. A slow attack shows it best:
  // nothing else can be heard yet.
  boot();
  config(CFG_CHIP_MODEL, CHIP_6581);
  config(CFG_VOLUME, 255);
  render(300);
  for (uint8_t mode : {FILTER_LOW, FILTER_BAND, FILTER_HIGH}) {
    Instrument filtered = steady(WAVE_TRIANGLE);
    filtered.mode = MODE_STACK3;
    filtered.filter_mode = mode;
    filtered.cutoff = 1000;
    filtered.resonance = 15;
    for (Oscillator &osc : filtered.osc) {
      osc = filtered.osc[0];
      osc.attack = 12;  // 1 s
      osc.filter = 1;
    }
    Instrument open = filtered;
    for (Oscillator &osc : open.osc) osc.filter = 0;
    Instrument other = filtered;
    other.filter_mode = FILTER_LOW;
    write_instrument(0, filtered);
    write_instrument(1, open);
    write_instrument(2, other);
    for (int slot : {0, 1, 0, 2, 1, 2, 0}) {
      midi(0xC0, slot, 0);
      down(48);
      CHECK(swing(render(8)) < 600);
      midi(0xB0, 120, 0);
      render(300);
      CHECK(swing(render(20)) < 5);
    }
  }

  // Choosing the chip moves the output by the 6581's mixer offset, about 600,
  // and not by three voices.
  config(CFG_CHIP_MODEL, CHIP_8580);
  render(100);
  config(CFG_CHIP_MODEL, CHIP_6581);
  CHECK(swing(render(100)) < 1000);

  // RAW gets the real chip. The change to it is not heard, not even while a
  // note sounds through the filter, but what it writes thumps.
  Instrument held = steady(WAVE_TRIANGLE);
  held.filter_mode = FILTER_LOW;
  held.cutoff = 1500;
  held.osc[0].filter = 1;
  write_instrument(0, held);
  midi(0xC0, 0, 0);
  down(60);
  render(500);
  const int before = swing(render(50));
  CHECK_EQ(send(CMD_RAW, {0, 2, 0}), RES_OK);
  CHECK_NEAR(swing(render(50)), before, before / 50);
  send(CMD_PANIC);
  render(100);
  CHECK_EQ(send(CMD_RAW, {0, 2, 0}), RES_OK);
  CHECK(swing(render(50)) < 5);
  CHECK_EQ(send(CMD_RAW, {0, 0x16, 0x80, 0x18, 0x1F}), RES_OK);
  render(300);
  CHECK_EQ(send(CMD_RAW, {0, 0x17, 1}), RES_OK);
  CHECK(swing(render(8)) > 4000);

  // And so does a tune: $D418 = $1F, $D416 = $80, and then $D417 = 1 in the
  // twentieth frame.
  TuneFile file;
  file.clock_and_model(1, 1);
  file.at(0x1000, {0xA9, 0x1F, 0x8D, 0x18, 0xD4, 0xA9, 0x80, 0x8D, 0x16, 0xD4, 0x60});
  file.at(0x1040, {0xE6, 0x02, 0xA5, 0x02, 0xC9, 0x14, 0xD0, 0x05, 0xA9, 0x01, 0x8D,
                   0x17, 0xD4, 0x60});
  CHECK_EQ(upload(file), RES_OK);
  send(CMD_PLAY, {0});
  render(300);
  CHECK(swing(render(200)) > 4000);
}

TEST(engine_velocity_is_heard) {
  // A sound without sustain and one that holds. The level is taken over the
  // same part of the note each time.
  for (int sustain : {0, 15}) {
    Instrument sound = steady(WAVE_TRIANGLE);
    sound.osc[0].sustain = static_cast<uint8_t>(sustain);
    sound.osc[0].decay = 9;
    const auto play = [&](int velocity) {
      boot();
      CHECK_EQ(write_instrument(0, sound), RES_OK);
      midi(0xC0, 0, 0);
      midi(0x90, 60, velocity);
      return render(300);
    };
    // Amount 0 gives every velocity the same samples, and full velocity gives
    // them with any amount.
    const Sound plain = play(1);
    CHECK(play(127) == plain);
    sound.velocity_loudness = 100;
    sound.velocity_brightness = 100;
    CHECK(play(127) == plain);
    CHECK_NEAR(db(rms(play(64)) / rms(plain)), -11, 0.5);
    const Sound soft = play(1);
    CHECK_NEAR(db(rms(soft) / rms(plain)), -30, 0.7);
    CHECK(peak(soft) > 50);
  }

  // A soft note on the voice of a loud one, and the other way round: no step
  // is bigger than those of the loud note. The fastest attack has the fastest
  // change of level.
  Instrument held = steady(WAVE_TRIANGLE);
  held.osc[0].attack = 0;
  held.mode = MODE_STACK2;
  held.osc[1].wave = WAVE_SILENT;
  held.velocity_loudness = 100;
  boot();
  CHECK_EQ(write_instrument(0, held), RES_OK);
  midi(0xC0, 0, 0);
  midi(0x90, 36, 127);
  render(50);
  const int usual = biggest_step(render(100));
  for (int velocity : {1, 127, 1, 127}) {
    midi(0x90, 36, velocity);
    CHECK(biggest_step(render(20)) < usual * 2);
  }
}

TEST(engine_velocity_leaves_tunes_alone) {
  // The demo after a boot, and after soft notes that still sound. The step
  // between the two sounds fades for about 25 ms first.
  boot();
  send(CMD_PLAY_DEMO);
  render(60);
  const Sound fresh = render(1500);
  boot();
  Instrument sound = steady(WAVE_SAW);
  sound.velocity_loudness = 100;
  CHECK_EQ(write_instrument(0, sound), RES_OK);
  midi(0xC0, 0, 0);
  for (int key : {48, 52, 55}) midi(0x90, key, 1);
  render(50);
  send(CMD_PLAY_DEMO);
  render(60);
  CHECK(render(1500) == fresh);

  // RAW on voices that soft notes have left.
  std::vector<Sound> heard;
  for (int soft : {0, 1}) {
    boot();
    CHECK_EQ(write_instrument(0, sound), RES_OK);
    midi(0xC0, 0, 0);
    if (soft != 0) {
      for (int key : {48, 52, 55}) midi(0x90, key, 1);
      render(20);
      for (int key : {48, 52, 55}) up(key);
    }
    render(400);
    CHECK_EQ(send(CMD_RAW, {0, 1, 0x20, 5, 0, 6, 0xF0, 4, 0x11}), RES_OK);
    render(100);
    heard.push_back(render(200));
  }
  CHECK(rms(heard[0]) > 1000);
  CHECK_NEAR(db(rms(heard[1]) / rms(heard[0])), 0, 0.1);
}

TEST(engine_volume) {
  boot();
  write_instrument(0, steady(WAVE_TRIANGLE));
  down(60);
  CHECK_EQ(config(CFG_VOLUME, 255), RES_OK);
  render(100);
  const double full = rms(render(100));
  CHECK(full > 2000);
  CHECK_EQ(config(CFG_VOLUME, 128), RES_OK);
  render(100);
  CHECK_NEAR(rms(render(100)) / full, 128.0 * 128 / (255 * 255), 0.01);
  config(CFG_VOLUME, 255);
  midi(0xB0, 7, 64);
  render(100);
  CHECK_NEAR(rms(render(100)) / full, 64.0 * 64 / (127 * 127), 0.01);
  config(CFG_VOLUME, 0);
  render(200);
  CHECK_EQ(peak(render(20)), 0);

  // A tune does not listen to the keyboard's volume knob.
  boot();
  CHECK_EQ(upload(tone_tune()), RES_OK);
  send(CMD_PLAY, {0});
  render(200);
  const double tune = rms(render(100));
  midi(0xB0, 7, 10);
  render(100);
  CHECK_NEAR(rms(render(100)) / tune, 1, 0.01);
}

TEST(engine_blocks_and_restarts_do_not_matter) {
  // The same commands give the same samples, however they are cut into blocks
  // and whatever happened before init().
  Sound first;
  test::Random random(3);
  for (size_t block : {64u, 1u, 7u, 64u, 128u}) {
    boot();
    config(CFG_CHIP_MODEL, CHIP_6581);
    Sound all;
    const auto add = [&](double ms) {
      const Sound part = render(ms, block);
      all.insert(all.end(), part.begin(), part.end());
    };
    choose("Organ");
    for (int key : {40, 47, 56, 61}) {
      down(key);
      add(50);
    }
    up(56);
    choose("Square Lead");  // its pulse width moves
    down(70);
    add(100);
    send(CMD_PLAY_DEMO);
    add(300);
    if (first.empty()) {
      first = all;
    } else {
      CHECK(first == all);
    }
    // Leave it in a different mess each time.
    for (int i = 0; i < 200; i++) {
      const uint8_t reg = static_cast<uint8_t>(random.below(25));
      send(CMD_STOP);
      send(CMD_RAW, {0, reg, random.byte()});
      midi(0x90 + int(random.below(3)) * 16, int(random.below(128)),
           int(random.below(128)));
      render(1);
    }
  }
}

// ---------------------------------------------------------------------------
// Tunes
// ---------------------------------------------------------------------------

TEST(engine_key_stops_a_tune) {
  boot();
  write_instrument(0, steady(WAVE_TRIANGLE));
  CHECK_EQ(upload(tone_tune()), RES_OK);
  for (bool paused : {false, true}) {
    CHECK_EQ(send(CMD_PLAY, {0}), RES_OK);
    CHECK(engine::busy());
    render(100);
    CHECK_NEAR(hertz(render(200), kRate), kToneHertz, 0.5);
    if (paused) {
      CHECK_EQ(send(CMD_PAUSE), RES_OK);
      render(50);
    }
    // None of these is a key press.
    up(60);
    midi(0x90, 60, 0);
    midi(0xB0, 1, 100);
    midi(0xB0, 1, 0);
    midi(0xE0, 0, 64);
    midi(0x90, 200, 100);
    render(20);
    CHECK_EQ(engine::state(), paused ? STATE_PAUSED : STATE_TUNE);
    CHECK_EQ(event(), kNoReply);

    down(81);
    CHECK(!engine::busy());
    CHECK_EQ(engine::state(), STATE_KEYBOARD);
    CHECK_EQ(event(), EVT_TUNE_STOPPED_BY_KEY);
    CHECK_EQ(event(), kNoReply);
    CHECK(rms(render(10)) > 500);  // heard at once
    render(40);
    CHECK_NEAR(hertz(render(300), kRate), 880, 0.5);  // and only the key
    up(81);
    render(300);
    CHECK(rms(render(50)) < 2);  // the tune does not come back
    CHECK_EQ(engine::state(), STATE_IDLE);
    CHECK_EQ(event(), kNoReply);
  }
}

TEST(engine_pause_resume_stop) {
  boot();
  CHECK_EQ(send(CMD_PAUSE), RES_WRONG_STATE);
  CHECK_EQ(send(CMD_RESUME), RES_WRONG_STATE);
  CHECK_EQ(send(CMD_STOP), RES_OK);
  CHECK_EQ(upload(tone_tune()), RES_OK);
  CHECK_EQ(engine::state(), STATE_IDLE);
  CHECK_EQ(send(CMD_PLAY, {1}), RES_OK);
  CHECK_EQ(send(CMD_RESUME), RES_OK);  // a repeat after a lost ACK
  render(100);
  const int normal = biggest_step(render(200));

  // Every switch comes at another point of the wave. None may click.
  Sound all;
  const auto add = [&](double ms) {
    const Sound part = render(ms);
    all.insert(all.end(), part.begin(), part.end());
  };
  for (int i = 0; i < 24; i++) {
    CHECK_EQ(send(CMD_PAUSE), RES_OK);
    CHECK_EQ(send(CMD_PAUSE), RES_OK);
    add(15);
    CHECK_EQ(send(CMD_RESUME), RES_OK);
    add(5.3);
  }
  CHECK(biggest_step(all) < normal + normal / 2);
  send(CMD_PAUSE);
  render(60);
  CHECK_EQ(peak(render(50)), 0);
  const uint32_t at = status().play_time_ms;
  render(500);
  CHECK_EQ(status().play_time_ms, at);
  CHECK_EQ(status().state, STATE_PAUSED);
  send(CMD_RESUME);
  render(1000);
  CHECK_NEAR(status().play_time_ms, at + 1000, 1);
  all.clear();
  for (int i = 0; i < 24; i++) {
    CHECK_EQ(send(CMD_PLAY, {0}), RES_OK);
    add(40.3);
    if (i % 2 == 0) CHECK_EQ(send(CMD_STOP), RES_OK);
    if (i % 4 == 0) add(10);
  }
  send(CMD_STOP);
  CHECK(biggest_step(all) < normal + normal / 2);
  CHECK(!engine::busy());
  render(60);
  CHECK_EQ(peak(render(50)), 0);
  CHECK_EQ(send(CMD_PLAY, {0}), RES_OK);  // the file is still there
}

TEST(engine_upload) {
  boot();
  const TuneFile file = tone_tune();
  const uint32_t crc = crc32(file.bytes, file.size);
  const uint8_t *bytes = file.bytes;
  const size_t size = file.size;
  CHECK_EQ(send(CMD_PLAY, {0}), RES_WRONG_STATE);
  CHECK_EQ(upload_piece(bytes, 0, 50), RES_WRONG_STATE);
  CHECK_EQ(end_upload(crc), RES_WRONG_STATE);
  CHECK_EQ(begin_upload(0), RES_BAD_VALUE);
  CHECK_EQ(begin_upload(kMaxTuneSize + 1), RES_BAD_VALUE);
  CHECK_EQ(begin_upload(0xFFFFFFFF), RES_BAD_VALUE);
  CHECK_EQ(begin_upload(kMaxTuneSize), RES_OK);

  CHECK_EQ(begin_upload(size), RES_OK);
  CHECK_EQ(begin_upload(size), RES_OK);  // again after a lost ACK
  CHECK_EQ(upload_piece(bytes, 50, 10), RES_BAD_VALUE);  // a gap
  CHECK_EQ(upload_piece(bytes, 0, 50), RES_OK);
  CHECK_EQ(upload_piece(bytes, 0, 50), RES_OK);  // again
  CHECK_EQ(upload_piece(bytes, 20, 50), RES_BAD_VALUE);  // half old, half new
  uint8_t other[kMaxTuneChunk] = {};
  uint8_t payload[4 + 50] = {};
  send(CMD_TUNE_DATA, payload, sizeof(payload));  // the same place, other bytes
  CHECK_EQ(result(), RES_BAD_VALUE);
  CHECK_EQ(end_upload(crc), RES_WRONG_STATE);  // not all there yet
  CHECK_EQ(upload_piece(bytes, 50, size - 50), RES_OK);
  put_u32(payload, static_cast<uint32_t>(size));
  send(CMD_TUNE_DATA, payload, 5);  // one byte too many
  CHECK_EQ(result(), RES_BAD_VALUE);
  put_u32(payload, 0xFFFFFFF0);  // the end of this piece wraps around to 4
  send(CMD_TUNE_DATA, payload, 4 + 20);
  CHECK_EQ(result(), RES_BAD_VALUE);
  CHECK_EQ(end_upload(crc), RES_OK);
  CHECK_EQ(end_upload(crc), RES_OK);  // again
  CHECK_EQ(end_upload(crc ^ 1), RES_WRONG_STATE);
  CHECK_EQ(send(CMD_PLAY, {2}), RES_BAD_VALUE);  // it has one song
  CHECK_EQ(send(CMD_PLAY, {1}), RES_OK);
  render(100);
  CHECK_NEAR(hertz(render(200), kRate), kToneHertz, 0.5);

  // A new file stops the tune, whose bytes it overwrites.
  CHECK_EQ(begin_upload(size), RES_OK);
  CHECK_EQ(engine::state(), STATE_IDLE);
  CHECK_EQ(send(CMD_PLAY, {1}), RES_WRONG_STATE);

  // A wrong CRC or a file that is no tune.
  CHECK_EQ(upload_piece(bytes, 0, size), RES_OK);
  CHECK_EQ(end_upload(crc ^ 0x10000), RES_FILE_REJECTED);
  CHECK_EQ(end_upload(crc ^ 0x10000), RES_FILE_REJECTED);  // again
  CHECK_EQ(end_upload(crc), RES_WRONG_STATE);
  CHECK_EQ(send(CMD_PLAY, {0}), RES_WRONG_STATE);
  CHECK_EQ(upload(other, sizeof(other)), RES_FILE_REJECTED);
  CHECK_EQ(send(CMD_PLAY, {0}), RES_WRONG_STATE);
  CHECK_EQ(upload(file), RES_OK);  // and it recovers
  CHECK_EQ(send(CMD_PLAY, {0}), RES_OK);
}

TEST(engine_says_why_a_file_is_refused) {
  boot();
  CHECK_EQ(engine::file_fault(), FILE_OK);
  const struct {
    FileFault fault;
    void (*spoil)(TuneFile &);
    bool rsid;
  } files[] = {
      {FILE_NOT_SID, [](TuneFile &f) { f.bytes[0] = 'M'; }, false},
      {FILE_NOT_SID, [](TuneFile &f) { f.size = 3; }, false},
      {FILE_BAD_VERSION, [](TuneFile &f) { f.set16(4, 5); }, false},
      {FILE_BAD_VERSION, [](TuneFile &f) { f.set16(4, 1); }, true},
      {FILE_BAD_HEADER, [](TuneFile &f) { f.size = 0x75; }, false},
      {FILE_BAD_HEADER, [](TuneFile &f) { f.set16(6, 0x70); }, false},
      {FILE_BAD_HEADER, [](TuneFile &f) { f.set16(14, 0); }, false},
      {FILE_BAD_HEADER, [](TuneFile &f) { f.set16(12, 0x1000); }, true},
      {FILE_TOO_LONG, [](TuneFile &f) { f.set16(8, 0xFFFF); }, false},
      {FILE_BAD_START, [](TuneFile &f) { f.set16(10, 0xD000); }, true},
      {FILE_NEEDS_PLAYER, [](TuneFile &f) { f.set16(0x76, 1); }, false},
      {FILE_NEEDS_BASIC, [](TuneFile &f) { f.set16(0x76, 2); }, true},
  };
  for (const auto &bad : files) {
    TuneFile file(bad.rsid);
    file.at(0x1000, {0x60}).at(0x1040, {0x60});
    CHECK_EQ(upload(file), RES_OK);
    CHECK_EQ(engine::file_fault(), FILE_OK);
    bad.spoil(file);
    CHECK_EQ(upload(file), RES_FILE_REJECTED);
    CHECK_EQ(engine::file_fault(), bad.fault);
  }
  const TuneFile good = tone_tune();
  CHECK_EQ(upload(good), RES_OK);
  CHECK_EQ(begin_upload(0), RES_BAD_VALUE);
  CHECK_EQ(engine::file_fault(), FILE_BAD_SIZE);
  CHECK_EQ(begin_upload(good.size), RES_OK);
  CHECK_EQ(engine::file_fault(), FILE_OK);
  CHECK_EQ(upload_piece(good.bytes, 0, good.size), RES_OK);
  const uint32_t crc = crc32(good.bytes, good.size);
  CHECK_EQ(end_upload(crc ^ 1), RES_FILE_REJECTED);
  CHECK_EQ(engine::file_fault(), FILE_DAMAGED);

  // A bad size after that changes nothing: TUNE_END still answers for the file.
  CHECK_EQ(begin_upload(kMaxTuneSize + 1), RES_BAD_VALUE);
  CHECK_EQ(end_upload(crc ^ 1), RES_FILE_REJECTED);
  CHECK_EQ(engine::file_fault(), FILE_DAMAGED);

  // Each has words of its own that fit one line.
  for (int i = 0; i <= FILE_FAULT_COUNT; i++) {
    const char *text = file_fault_text(static_cast<FileFault>(i));
    CHECK(strlen(text) > 5 && strlen(text) < 60);
    for (int k = 0; k < i; k++) {
      CHECK(strcmp(text, file_fault_text(static_cast<FileFault>(k))) != 0);
    }
  }
}

TEST(engine_knows_when_init_is_done) {
  boot();
  CHECK(engine::tune_init_done());
  // LDX #0, LDY #0, then count Y and X down to 0: an init of 0.33 s.
  TuneFile file;
  file.at(0x1000, {0xA2, 0x00, 0xA0, 0x00, 0x88, 0xD0, 0xFD, 0xCA, 0xD0, 0xF8, 0x60});
  file.at(0x1040, {0x60});
  CHECK_EQ(upload(file), RES_OK);
  CHECK(engine::tune_init_done());
  CHECK_EQ(send(CMD_PLAY, {0}), RES_OK);
  CHECK(!engine::tune_init_done());
  render(320);
  CHECK(!engine::tune_init_done());
  CHECK_EQ(send(CMD_PAUSE), RES_OK);
  CHECK(!engine::tune_init_done());
  render(100);
  CHECK(!engine::tune_init_done());
  CHECK_EQ(send(CMD_RESUME), RES_OK);
  render(30);
  CHECK(engine::tune_init_done());
  CHECK_EQ(send(CMD_PAUSE), RES_OK);
  CHECK(engine::tune_init_done());
  // The next start counts again, and a stop in the middle of it ends it.
  CHECK_EQ(send(CMD_PLAY, {0}), RES_OK);
  CHECK(!engine::tune_init_done());
  render(50);
  CHECK_EQ(send(CMD_STOP), RES_OK);
  CHECK(engine::tune_init_done());
}

TEST(engine_crashed_tune_ends) {
  boot();
  TuneFile file = tone_tune();
  file.at(0x1040, {0x02});  // an opcode that stops the CPU
  CHECK_EQ(upload(file), RES_OK);
  CHECK_EQ(send(CMD_PLAY, {0}), RES_OK);
  render(200);
  CHECK_EQ(event(), EVT_TUNE_ERROR);
  CHECK_EQ(event(), kNoReply);
  CHECK_EQ(engine::state(), STATE_IDLE);
  render(60);
  CHECK_EQ(peak(render(50)), 0);
  down(60);
  CHECK(rms(render(50)) > 300);
}

TEST(engine_picks_the_chip) {
  boot();
  CHECK_EQ(status().chip_model, CHIP_8580);
  const struct {
    unsigned flags;
    int model;
  } rows[4] = {{0, CHIP_6581}, {1, CHIP_6581}, {2, CHIP_8580}, {3, CHIP_6581}};
  for (const auto &row : rows) {
    TuneFile file = tone_tune();
    file.clock_and_model(1, row.flags);
    CHECK_EQ(upload(file), RES_OK);
    send(CMD_PLAY, {0});
    CHECK_EQ(status().chip_model, row.model);
    for (int choice : {CHIP_6581, CHIP_8580}) {
      CHECK_EQ(config(CFG_CHIP_MODEL, choice), RES_OK);
      CHECK_EQ(status().chip_model, choice);
      send(CMD_PLAY, {0});
      CHECK_EQ(status().chip_model, choice);
    }
    config(CFG_CHIP_MODEL, CHIP_FROM_TUNE);
    CHECK_EQ(status().chip_model, row.model);
    send(CMD_STOP);
    CHECK_EQ(status().chip_model, CHIP_8580);
  }
}

TEST(engine_status_of_a_tune) {
  boot();
  TuneFile file = tone_tune();
  file.set16(14, 7);
  file.set16(16, 3);
  CHECK_EQ(upload(file), RES_OK);
  CHECK_EQ(status().subtune, 0);
  CHECK_EQ(status().subtune_count, 0);
  send(CMD_PLAY, {0});  // 0 is the song the file starts with
  CHECK_EQ(status().subtune, 3);
  CHECK_EQ(status().subtune_count, 7);
  CHECK_EQ(send(CMD_PLAY, {7}), RES_OK);
  CHECK_EQ(send(CMD_PLAY, {8}), RES_BAD_VALUE);  // and the tune goes on
  CHECK_EQ(status().subtune, 7);
  render(1500);
  CHECK_NEAR(status().play_time_ms, 1500, 1);
  send(CMD_PLAY, {1});
  CHECK_EQ(status().play_time_ms, 0);
  send(CMD_STOP);
  CHECK_EQ(status().subtune, 0);
  CHECK_EQ(status().play_time_ms, 0);
}

TEST(engine_mutes_tune_voices) {
  boot();
  write_instrument(0, steady(WAVE_TRIANGLE));
  CHECK_EQ(upload(tone_tune()), RES_OK);
  CHECK_EQ(config(CFG_MUTE_VOICES, 6), RES_OK);
  send(CMD_PLAY, {0});
  render(200);
  CHECK(rms(render(50)) > 500);
  config(CFG_MUTE_VOICES, 1);
  render(100);
  CHECK(rms(render(50)) < 5);
  config(CFG_MUTE_VOICES, 0);
  render(100);
  CHECK(rms(render(50)) > 500);
  config(CFG_MUTE_VOICES, 7);  // for tunes only
  down(60);
  render(20);
  CHECK(rms(render(50)) > 500);
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

TEST(engine_checks_every_length) {
  boot();
  uint8_t payload[kMaxPayload + 1] = {};
  for (int type = 0; type < 256; type++) {
    for (size_t len = 0; len <= kMaxPayload; len++) {
      send(static_cast<uint8_t>(type), payload, len);
      if (type == CMD_MIDI || type == CMD_PANIC) {
        CHECK_EQ(answer.type, 0);
        CHECK_EQ(answer.len, 0);
        continue;
      }
      const bool ack = answer.type == MSG_ACK;
      const int code = ack ? answer.payload[0] : -1;
      if (!in_spec(type)) {
        CHECK_EQ(code, RES_UNKNOWN_COMMAND);
      } else if (!legal_length(type, len)) {
        CHECK_EQ(code, RES_BAD_LENGTH);
      } else {
        CHECK(code != RES_UNKNOWN_COMMAND && code != RES_BAD_LENGTH);
      }
    }
  }
  send(CMD_PLAY, nullptr, 0);
  CHECK_EQ(result(), RES_BAD_LENGTH);
}

TEST(engine_info_and_status) {
  boot();
  engine::set_identity({1, 22, 133, 0x01000000});
  boot();  // keeps it
  send(CMD_HELLO, nullptr, 0);
  CHECK_EQ(answer.type, MSG_INFO);
  Info info = {};
  CHECK(decode_info(answer.payload, answer.len, info));
  CHECK_EQ(info.protocol, 1);
  CHECK_EQ(info.fw_major, 1);
  CHECK_EQ(info.fw_minor, 22);
  CHECK_EQ(info.fw_patch, 133);
  CHECK_EQ(info.sid_count, 1);
  CHECK_EQ(info.instrument_slots, 128);
  CHECK_EQ(info.part_count, 3);
  CHECK_EQ(info.instrument_size, 100);
  CHECK_EQ(info.part_size, 8);
  CHECK_EQ(info.max_tune_size, 65662);
  CHECK_EQ(info.flash_size, 0x01000000);
  engine::set_health(57, 1000000, 3);
  const Status now = status();
  CHECK_EQ(now.cpu_load, 57);
  CHECK_EQ(now.underruns, 1000000);
  CHECK_EQ(now.dropped_frames, 3);
  CHECK_EQ(now.state, STATE_IDLE);
  engine::set_identity({});
}

TEST(engine_instruments_and_parts) {
  boot();
  for (int slot = 0; slot < kInstrumentSlots; slot++) {
    read_instrument(slot);
    CHECK_EQ(answer.type, MSG_INSTR);
    CHECK_EQ(answer.len, 1 + kInstrumentSize);
    CHECK_EQ(answer.payload[0], slot);
    if (size_t(slot) < preset_count()) {
      CHECK(memcmp(answer.payload + 1, &preset(size_t(slot)).instrument,
                   kInstrumentSize) == 0);
    }
  }
  CHECK_EQ(send(CMD_INSTR_READ, {128}), RES_BAD_VALUE);
  const Instrument good = preset(7).instrument;
  CHECK_EQ(write_instrument(127, good), RES_OK);
  CHECK_EQ(write_instrument(128, good), RES_BAD_VALUE);
  Instrument bad = good;
  bad.osc[1].wave = 9;
  CHECK_EQ(write_instrument(127, bad), RES_BAD_VALUE);
  read_instrument(127);
  CHECK(memcmp(answer.payload + 1, &good, kInstrumentSize) == 0);

  Part part;
  default_part(1, part);
  CHECK_EQ(write_part(2, part), RES_OK);
  CHECK_EQ(write_part(3, part), RES_BAD_VALUE);
  part.slot = 128;
  CHECK_EQ(write_part(1, part), RES_BAD_VALUE);
  part.slot = 0;
  part.sid = 1;
  CHECK_EQ(write_part(1, part), RES_BAD_VALUE);
}

TEST(engine_config_ranges) {
  boot();
  const int top[6] = {0, 255, 2, 19, 1, 7};
  for (int id = 1; id < 6; id++) {
    for (int value = 0; value <= top[id]; value++) CHECK_EQ(config(id, value), RES_OK);
    CHECK_EQ(config(id, top[id] + 1), RES_BAD_VALUE);
    CHECK_EQ(config(id, 256), RES_BAD_VALUE);
    CHECK_EQ(config(id, 65535), RES_BAD_VALUE);
  }
  CHECK_EQ(config(0, 0), RES_BAD_VALUE);
  CHECK_EQ(config(6, 0), RES_BAD_VALUE);
}

TEST(engine_filter_curve_is_used) {
  // Two 6581s from different ends of the measured ones.
  double level[2];
  for (int i = 0; i < 2; i++) {
    boot();
    config(CFG_CHIP_MODEL, CHIP_6581);
    config(CFG_6581_CURVE, i == 0 ? 6 : 19);
    Instrument sound = steady(WAVE_SAW);
    sound.osc[0].filter = 1;
    sound.filter_mode = FILTER_LOW;
    sound.cutoff = 1200;
    write_instrument(0, sound);
    down(45);
    render(50);
    level[i] = brightness(render(150), 110);
  }
  CHECK(fabs(level[0] - level[1]) > 3);
}

TEST(engine_raw_registers) {
  boot();
  write_instrument(0, steady(WAVE_TRIANGLE));
  // A triangle of 421 Hz on voice 2.
  CHECK_EQ(send(CMD_RAW, {0, 0x18, 15, 8, 0x1C, 13, 0xF0, 11, 0x11}), RES_OK);
  render(50);
  CHECK_NEAR(hertz(render(200), kRate), kToneHertz, 0.5);
  CHECK_EQ(send(CMD_RAW, {1, 0, 0}), RES_BAD_VALUE);
  // Nothing of a bad batch is written.
  CHECK_EQ(send(CMD_RAW, {0, 11, 0x10, 25, 0}), RES_BAD_VALUE);
  render(50);
  CHECK_NEAR(hertz(render(200), kRate), kToneHertz, 0.5);

  // A key starts on a clean SID, whatever RAW left there.
  CHECK_EQ(send(CMD_RAW, {0, 0x18, 0x80, 0x17, 0xF7, 4, 0x08, 18, 0x81, 20, 0xF0}), RES_OK);
  down(69);
  CHECK_EQ(event(), kNoReply);
  render(50);
  CHECK_NEAR(hertz(render(300), kRate), 440, 0.3);
  CHECK_EQ(engine::light(1), 0);

  // It also works between keyboard notes, and not at all in a tune.
  CHECK_EQ(send(CMD_RAW, {0, 0x18, 15}), RES_OK);
  CHECK_EQ(upload(tone_tune()), RES_OK);
  send(CMD_PLAY, {0});
  CHECK_EQ(send(CMD_RAW, {0, 0x18, 0}), RES_WRONG_STATE);
  send(CMD_PAUSE);
  CHECK_EQ(send(CMD_RAW, {0, 0x18, 0}), RES_WRONG_STATE);
  send(CMD_STOP);
  CHECK_EQ(send(CMD_RAW, {0, 0x18, 0}), RES_OK);

  // STOP ends what RAW plays, without a click.
  CHECK_EQ(send(CMD_RAW, {0, 0x18, 15, 8, 0x1C, 13, 0xF0, 11, 0x11}), RES_OK);
  render(50);
  const Sound before = render(50);
  CHECK(rms(before) > 1000);
  CHECK_EQ(send(CMD_STOP), RES_OK);
  CHECK(biggest_step(render(60)) < biggest_step(before) * 2);
  CHECK_EQ(peak(render(50)), 0);
  // Without RAW it leaves the keyboard alone.
  down(69);
  render(50);
  CHECK_EQ(send(CMD_STOP), RES_OK);
  CHECK_NEAR(hertz(render(200), kRate), 440, 0.5);
}

TEST(engine_clock_of_a_tune) {
  // The same note is 3.8 percent higher on an NTSC machine, and the keyboard is
  // in tune again after it.
  boot();
  TuneFile file = tone_tune();
  file.clock_and_model(2, 2);
  CHECK_EQ(upload(file), RES_OK);
  CHECK_EQ(send(CMD_PLAY, {0}), RES_OK);
  render(100);
  CHECK_NEAR(hertz(render(300), kRate), kToneHertz * 1022727 / 985248, 0.5);
  CHECK_EQ(send(CMD_STOP), RES_OK);
  write_instrument(0, steady(WAVE_TRIANGLE));
  down(69);
  render(50);
  CHECK_NEAR(hertz(render(300), kRate), 440, 0.3);
}

TEST(engine_event_queue) {
  // With nobody reading them, the first 8 events are kept in order.
  engine::init(kRate);
  for (int i = 0; i < 20; i++) {
    CHECK_EQ(send(CMD_PLAY_DEMO), RES_OK);
    down(60);
  }
  CHECK_EQ(event(), EVT_MODULE_STARTED);
  for (int i = 0; i < 7; i++) CHECK_EQ(event(), EVT_TUNE_STOPPED_BY_KEY);
  CHECK_EQ(event(), kNoReply);
}

TEST(engine_panic) {
  boot();
  write_instrument(0, steady(WAVE_TRIANGLE));
  for (int key : {60, 64, 67}) down(key);
  midi(0xB0, 64, 127);
  midi(0xE0, 127, 127);
  render(50);
  CHECK_EQ(send(CMD_PANIC), kNoReply);
  CHECK_EQ(engine::state(), STATE_IDLE);
  render(60);
  CHECK_EQ(peak(render(50)), 0);
  down(69);  // the pitch wheel and the pedal are back too
  render(50);
  CHECK_NEAR(hertz(render(200), kRate), 440, 0.5);
  up(69);
  render(200);
  CHECK_EQ(engine::state(), STATE_IDLE);
  send(CMD_PLAY_DEMO);
  send(CMD_PANIC);
  CHECK(!engine::busy());
  CHECK_EQ(event(), kNoReply);
}

TEST(engine_monitor_and_lights) {
  boot();
  write_instrument(0, steady(WAVE_TRIANGLE));
  uint8_t payload[kMaxPayload];
  render(500);
  CHECK(!engine::poll_monitor(payload));
  CHECK_EQ(send(CMD_MONITOR, {51}), RES_BAD_VALUE);
  down(69);
  for (int rate : {1, 10, 50}) {
    CHECK_EQ(send(CMD_MONITOR, {rate}), RES_OK);
    int count = 0;
    for (int block = 0; block < 1500; block++) {  // 2 seconds
      render(64 * 1000.0 / kRate);
      if (!engine::poll_monitor(payload)) continue;
      count++;
      CHECK(!engine::poll_monitor(payload));
    }
    CHECK_NEAR(count, rate * 2, 1);
  }
  Monitor monitor = {};
  CHECK(decode_monitor(payload, kMonitorSize, monitor));
  CHECK_EQ(monitor.sid, 0);
  CHECK_EQ(monitor.regs[4], 0x11);
  CHECK_NEAR(monitor.regs[0] | monitor.regs[1] << 8, 440 * 16777216.0 / 985248, 1);
  CHECK_EQ(monitor.env[0], 255);
  CHECK_EQ(monitor.env[1], 0);
  CHECK_EQ(engine::light(0), 255);
  CHECK_EQ(engine::light(1), 0);
  CHECK_EQ(engine::light(3), 0);
  CHECK_EQ(engine::light(255), 0);
  CHECK_EQ(send(CMD_MONITOR, {0}), RES_OK);
  render(2000);
  CHECK(!engine::poll_monitor(payload));

  // The LED goes dark in a pause.
  upload(tone_tune());
  send(CMD_PLAY, {0});
  render(100);
  CHECK_EQ(engine::light(0), 255);
  send(CMD_PAUSE);
  render(10);
  CHECK_EQ(engine::light(0), 0);
}

TEST(engine_survives_random_commands) {
  test::Random random(2026);
  boot();
  const uint8_t types[] = {0x01, 0x02, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
                           0x20, 0x20, 0x20, 0x20, 0x21, 0x30, 0x31, 0x32, 0x40, 0x40,
                           0x41, 0x41, 0x42, 0x30, 0x32, 0x13, 0x17};
  const TuneFile good = tone_tune();
  int played = 0;
  for (int round = 0; round < 60000; round++) {
    uint8_t payload[kMaxPayload];
    for (uint8_t &byte : payload) byte = random.byte();
    const uint8_t type =
        random.below(50) == 0 ? random.byte() : types[random.below(sizeof(types))];
    size_t len = random.below(kMaxPayload + 1);
    // Most of the time, something that gets past the first checks.
    if (random.below(10) != 0) {
      while (!legal_length(type, len)) len = (len + 1) % (kMaxPayload + 1);
      if (type == CMD_MIDI) {
        payload[0] = 0;
        payload[1] = static_cast<uint8_t>(0x80 + random.below(128));
        payload[2] &= 127;
        payload[3] &= 127;
      } else if (type == CMD_INSTR_WRITE) {
        Instrument instrument;
        memcpy(&instrument, payload + 1, sizeof(instrument));
        clamp_instrument(instrument);
        memcpy(payload + 1, &instrument, sizeof(instrument));
        payload[0] &= 127;
      } else if (type == CMD_PART_WRITE) {
        Part part;
        memcpy(&part, payload + 1, sizeof(part));
        clamp_part(part);
        memcpy(payload + 1, &part, sizeof(part));
        payload[0] = static_cast<uint8_t>(payload[0] % 3);
      } else if (type == CMD_CONFIG) {
        payload[0] = static_cast<uint8_t>(payload[0] % 7);
        payload[2] = 0;
        if (payload[0] != CFG_VOLUME) payload[1] &= 15;
      } else if (type == CMD_RAW) {
        payload[0] = 0;
        for (size_t i = 1; i < len; i += 2) payload[i] = static_cast<uint8_t>(payload[i] % 25);
      } else if (type == CMD_PLAY) {
        payload[0] &= 1;
      } else if (type == CMD_TUNE_BEGIN && random.below(2) == 0) {
        // Now and then a whole file, so that PLAY has something to play.
        CHECK_EQ(upload(good), RES_OK);
        continue;
      } else if (type == CMD_TUNE_BEGIN) {
        payload[2] = payload[3] = 0;
      } else if (type == CMD_TUNE_DATA) {
        put_u32(payload, random.below(400));
      }
    }
    send(type, payload, len);
    CHECK(answer.len <= kMaxPayload);
    CHECK((answer.type == 0) == (type == CMD_MIDI || type == CMD_PANIC));
    if (answer.type == MSG_ACK) CHECK(answer.payload[0] <= RES_BUSY);
    CHECK(engine::state() <= STATE_KEYBOARD);
    if (engine::busy()) played++;
    if (random.below(3) == 0) {
      int16_t block[128];
      engine::render(block, random.below(129));
      uint8_t code = 0;
      while (engine::poll_event(&code)) CHECK(code >= 1 && code <= 3);
      engine::poll_monitor(payload);
    }
  }
  CHECK(played > 1000);

  // It still works.
  send(CMD_PANIC);
  config(CFG_VOLUME, 192);
  write_instrument(0, steady(WAVE_TRIANGLE));
  for (int i = 0; i < 3; i++) {
    Part part;
    default_part(static_cast<uint8_t>(i), part);
    CHECK_EQ(write_part(i, part), RES_OK);
  }
  down(69);
  render(100);
  CHECK_NEAR(hertz(render(300), kRate), 440, 0.3);
  CHECK_EQ(upload(good), RES_OK);
}

TEST(engine_odd_sample_rates) {
  for (uint32_t rate : {0u, 31999u, 96001u, 0xFFFFFFFFu}) {
    engine::init(rate);
    down(60);
    CHECK(rms(render(50)) > 300);
  }
  boot();
}
