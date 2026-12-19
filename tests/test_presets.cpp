/*
 * File: test_presets.cpp
 * Description: The factory sounds, played through the engine on both chips:
 *   level, soft keys, pitch, release, clipping, and that no two are alike.
 * Status: complete
 * Required libraries: common/, engine/ and third_party/resid16 of this repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "engine.h"
#include "qsid_crc.h"
#include "qsid_presets.h"
#include "test.h"

using namespace qsid;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr uint32_t kRate = 48000;

// The host keeps the sounds it plays, and the one of a demo, in the last slots.
constexpr size_t kHostSlots = 4;
// The rest stays free for sounds of the user.
constexpr size_t kMostPresets = 112;

// Of the names of the first 104 sounds, the list the first boards were given.
constexpr uint32_t kFirst104 = 552724925u;

using Sound = std::vector<int16_t>;

// What a sound is for decides how it is played and how loud it has to be.
enum Kind { HELD, BASS, STRUCK, DRUM, EFFECT };

struct Style {
  const char *name;  // a category, or a single sound that differs from it
  Kind kind;
  int key;     // a usual note for it
  bool tuned;  // the key decides the pitch
};

// The first match counts, so single sounds come before their category.
constexpr Style kStyles[] = {
    {"Dist Guitar", HELD, 52, true},
    {"Upright Bass", STRUCK, 48, true},
    {"Slap Bass", STRUCK, 45, true},
    {"Violin", HELD, 72, true},
    {"Cello", HELD, 50, true},
    {"Pizzicato", STRUCK, 60, true},
    {"Orchestra Hit", STRUCK, 57, true},
    {"Trumpet", HELD, 67, true},
    {"Muted Trumpet", HELD, 69, true},
    {"Tuba", HELD, 41, true},
    {"Bassoon", HELD, 48, true},
    // Bells have partials that belong to no note.
    {"Bells", STRUCK, 67, false},
    {"Timpani", STRUCK, 48, true},
    {"Slow Pad", HELD, 50, true},
    {"Arp Seventh", STRUCK, 60, false},
    {"Chord Stab", STRUCK, 60, false},
    {"Drum Bass", BASS, 45, true},
    {"Octave Bass", BASS, 45, false},
    {"Glass Keys", STRUCK, 67, true},
    {"Poly Pluck", STRUCK, 60, true},
    {"Octave Synth", HELD, 60, false},

    {"Pianos", STRUCK, 60, true},
    {"Organs", HELD, 62, true},
    {"Plucked strings", STRUCK, 60, true},
    {"Basses", BASS, 45, true},
    {"Strings", HELD, 62, true},
    {"Brass", HELD, 57, true},
    {"Reeds and pipes", HELD, 72, true},
    {"Mallets and bells", STRUCK, 67, true},
    {"Voices and pads", HELD, 62, true},
    {"Leads", HELD, 64, true},
    {"Arpeggios", HELD, 60, false},
    {"SID classics", HELD, 60, true},
    {"Drums", DRUM, 60, false},
    {"Effects", EFFECT, 60, false},
    {"Poly synths", HELD, 60, true},
};

const Style *style_of(const Preset &preset) {
  for (const Style &style : kStyles) {
    if (strcmp(style.name, preset.instrument.name) == 0) return &style;
  }
  for (const Style &style : kStyles) {
    if (strcmp(style.name, preset.category) == 0) return &style;
  }
  return nullptr;
}

// Pipes, quills, switches, bags and the C64 itself do not know how hard a key was.
bool ignores_speed(const Preset &preset) {
  const char *name = preset.instrument.name;
  const char *category = preset.category;
  return strcmp(name, "Harpsichord") == 0 || strcmp(name, "String Machine") == 0 ||
         strcmp(name, "Bagpipe") == 0 || strcmp(name, "Wobble Bass") == 0 ||
         strcmp(category, "Arpeggios") == 0 ||
         strcmp(category, "SID classics") == 0 ||
         (strcmp(category, "Organs") == 0 && strcmp(name, "Harmonica") != 0);
}

void send(uint8_t type, std::initializer_list<int> bytes) {
  uint8_t payload[8];
  size_t len = 0;
  for (int byte : bytes) payload[len++] = static_cast<uint8_t>(byte);
  uint8_t kind = 0;
  uint8_t reply[kMaxPayload];
  size_t reply_len = 0;
  engine::command(type, payload, len, &kind, reply, &reply_len);
  if (kind == MSG_ACK) CHECK_EQ(reply[0], RES_OK);
}
void midi(int status, int a, int b) { send(CMD_MIDI, {0, status, a, b}); }

Sound render(double ms) {
  Sound out(static_cast<size_t>(lround(ms * kRate / 1000)));
  engine::render(out.data(), out.size());
  return out;
}

void boot(uint8_t chip) {
  engine::init(kRate);
  send(CMD_CONFIG, {CFG_CHIP_MODEL, chip, 0});
}

// Stops what sounds and lets the output settle.
void hush() {
  midi(0xB0, 120, 0);
  render(120);
}

// The loudest 400 ms in LUFS, with the K weighting of ITU-R BS.1770, whose two
// filters are given for 48 kHz. Plain RMS would call a deep bass loud.
double loudness(const Sound &sound) {
  constexpr size_t kWindow = kRate * 4 / 10;
  std::vector<double> sum(1, 0.0);
  double x1 = 0, x2 = 0, y1 = 0, y2 = 0, z1 = 0, z2 = 0;
  for (size_t i = 0; i < sound.size() + kWindow; i++) {
    const double x = i < sound.size() ? sound[i] / 32768.0 : 0.0;
    const double y = 1.53512485958697 * x - 2.69169618940638 * x1 +
                     1.19839281085285 * x2 + 1.69065929318241 * y1 -
                     0.73248077421585 * y2;
    const double z = y - 2 * y1 + y2 + 1.99004745483398 * z1 - 0.99007225036621 * z2;
    x2 = x1; x1 = x;
    y2 = y1; y1 = y;
    z2 = z1; z1 = z;
    sum.push_back(sum.back() + z * z);
  }
  double top = 1e-12;
  for (size_t i = kWindow; i < sum.size(); i++) {
    const double power = (sum[i] - sum[i - kWindow]) / kWindow;
    top = power > top ? power : top;
  }
  return -0.691 + 10 * log10(top);
}

int peak(const Sound &sound) {
  int top = 0;
  for (int16_t s : sound) top = abs(int(s)) > top ? abs(int(s)) : top;
  return top;
}

// Highest minus lowest sample: the idle output is not exactly 0.
int swing(const Sound &sound) {
  int low = sound[0], high = sound[0];
  for (int16_t s : sound) {
    low = s < low ? s : low;
    high = s > high ? s : high;
  }
  return high - low;
}

double power_at(const Sound &sound, double frequency) {
  // A rotating pointer instead of a sine per sample.
  const double turn = 2 * kPi * frequency / kRate;
  const double c = cos(turn), s = sin(turn);
  const double wc = cos(2 * kPi / double(sound.size()));
  const double ws = sin(2 * kPi / double(sound.size()));
  double re = 0, im = 0, pr = 1, pi = 0, wr = 1, wi = 0;
  for (int16_t v : sound) {
    const double a = v * (0.5 - 0.5 * wr);
    re += a * pr;
    im += a * pi;
    const double next = pr * c - pi * s;
    pi = pr * s + pi * c;
    pr = next;
    const double wnext = wr * wc - wi * ws;
    wi = wr * ws + wi * wc;
    wr = wnext;
  }
  return re * re + im * im;
}

// How far the note is from its key in cents, from the sum of its first
// partials. The half is for sounds that play an octave below the key.
int cents_off(const Sound &sound, int key) {
  const double base = 440 * pow(2, (key - 69) / 12.0);
  int best = 0;
  double top = -1;
  for (int cents = -60; cents <= 60; cents += 2) {
    double sum = 0;
    for (double h : {0.5, 1.0, 2.0, 3.0}) {
      sum += sqrt(power_at(sound, base * h * pow(2, cents / 1200.0)));
    }
    if (sum > top) {
      top = sum;
      best = cents;
    }
  }
  return best;
}

}  // namespace

TEST(preset_list_fits_the_slots) {
  CHECK(preset_count() >= 90);
  CHECK(preset_count() <= kMostPresets);
  CHECK(preset_count() + kHostSlots <= kInstrumentSlots);
  // The module boots with slot 0 on the keyboard.
  CHECK(strcmp(preset(0).instrument.name, "Piano") == 0);
  size_t groups = 0;
  for (size_t i = 0; i < preset_count(); i++) {
    const unsigned before = test::failures;
    const Instrument &p = preset(i).instrument;
    if (i == 0 || strcmp(preset(i).category, preset(i - 1).category) != 0) groups++;
    CHECK(style_of(preset(i)) != nullptr);
    // Two sounds that only differ in their name.
    for (size_t k = 0; k < i; k++) {
      Instrument other = preset(k).instrument;
      memcpy(other.name, p.name, sizeof(other.name));
      CHECK(memcmp(&other, &p, sizeof(p)) != 0);
    }
    if (test::failures != before) printf("    preset %s\n", p.name);
  }
  CHECK(groups >= 10 && groups <= 15);
}

// The number of a sound is its slot in the module, and programs of MIDI keyboards
// and notes of users go by it. New ones belong at the end.
TEST(preset_numbers_do_not_move) {
  std::string names;
  for (size_t i = 0; i < 104 && i < preset_count(); i++) {
    names += preset(i).instrument.name;
    names += '\n';
  }
  CHECK_EQ(crc32(reinterpret_cast<const uint8_t *>(names.data()), names.size()), kFirst104);
}

TEST(preset_poly_synths_play_chords) {
  int count = 0;
  for (uint8_t chip : {CHIP_8580, CHIP_6581}) {
    boot(chip);
    for (size_t i = 0; i < preset_count(); i++) {
      if (strcmp(preset(i).category, "Poly synths") != 0) continue;
      const unsigned before = test::failures;
      count++;
      CHECK_EQ(preset(i).instrument.mode, MODE_POLY);
      // Switching between two octaves smears each note over its neighbours.
      if (preset(i).instrument.arp_pattern != ARP_OFF) continue;
      midi(0xC0, int(i), 0);
      const int key = style_of(preset(i))->key;
      for (int step : {0, 4, 7}) midi(0x90, key + step, 127);
      // Each key of the chord has to be there, not only the loudest one.
      render(700);
      const Sound sound = render(500);
      for (int step : {0, 4, 7}) {
        const double there = 440 * pow(2, (key + step - 69) / 12.0);
        const double beside = there * pow(2, 1 / 12.0);
        CHECK(power_at(sound, there) > 4 * power_at(sound, beside));
      }
      if (test::failures != before) printf("    %s on chip %d\n", preset(i).instrument.name, chip);
      hush();
    }
  }
  CHECK(count >= 2 * 8);
}

TEST(preset_levels_are_even) {
  struct Window { double low, high; };
  // By Kind, in LUFS at the default volume, one note. The 6581 gets 3 dB more
  // room below, because its low pass takes so much away from high notes.
  constexpr Window kWindows[] = {{-23.5, -15.0}, {-25.0, -18.0}, {-29.0, -19.0},
                                 {-32.0, -22.0}, {-28.0, -19.0}};
  for (uint8_t chip : {CHIP_8580, CHIP_6581}) {
    boot(chip);
    for (size_t i = 0; i < preset_count(); i++) {
      const Style *style = style_of(preset(i));
      if (style == nullptr) continue;
      const unsigned before = test::failures;
      midi(0xC0, int(i), 0);
      midi(0x90, style->key, 127);
      // Some swell for a second.
      const Sound sound =
          render(style->kind == STRUCK || style->kind == DRUM ? 600 : 1500);
      const double level = loudness(sound);
      const Window &window = kWindows[style->kind];
      CHECK(level >= window.low - (chip == CHIP_6581 ? 3 : 0));
      CHECK(level <= window.high);
      if (test::failures != before) {
        printf("    %s on chip %d: %.1f LUFS\n", preset(i).instrument.name, chip, level);
      }
      hush();
    }
  }
}

TEST(preset_velocity_suits_the_sound) {
  for (uint8_t chip : {CHIP_8580, CHIP_6581}) {
    boot(chip);
    for (size_t i = 0; i < preset_count(); i++) {
      const Style *style = style_of(preset(i));
      if (style == nullptr) continue;
      const unsigned before = test::failures;
      midi(0xC0, int(i), 0);
      const int ms = style->kind == STRUCK || style->kind == DRUM ? 600 : 1500;
      double level[2];
      for (int soft : {0, 1}) {
        midi(0x90, style->key, soft ? 40 : 127);
        level[soft] = loudness(render(ms));
        hush();
      }
      const double drop = level[0] - level[1];
      CHECK(level[1] >= (chip == CHIP_6581 ? -45.0 : -42.0));
      CHECK(drop <= 18);
      const Instrument &p = preset(i).instrument;
      if (ignores_speed(preset(i))) {
        CHECK(fabs(drop) < 1);
      } else if (style->kind == STRUCK || style->kind == DRUM) {
        CHECK(drop >= 6);  // what is hit or plucked answers to the hand
      } else if ((style->kind == HELD || style->kind == BASS) &&
                 strcmp(preset(i).category, "Leads") != 0) {
        // What is bowed, blown or sung answers to touch or breath, if only a little.
        CHECK(drop >= 2);
      }
      // With a high pass a lower cutoff makes a soft note fuller, not darker.
      if (p.velocity_brightness != 0) CHECK((p.filter_mode & FILTER_HIGH) == 0);
      if (test::failures != before) {
        printf("    %s on chip %d: %.1f LUFS, soft %.1f\n", preset(i).instrument.name,
               chip, level[0], level[1]);
      }
    }
  }
}

TEST(preset_chords_do_not_clip) {
  for (uint8_t chip : {CHIP_8580, CHIP_6581}) {
    boot(chip);
    for (size_t i = 0; i < preset_count(); i++) {
      const Style *style = style_of(preset(i));
      if (style == nullptr) continue;
      const unsigned before = test::failures;
      midi(0xC0, int(i), 0);
      for (int step : {0, 4, 7}) midi(0x90, style->key + step, 127);
      // Pads and sweeps are loudest after a second or two.
      CHECK(peak(render(style->kind == HELD ? 2500 : 500)) < 32000);
      if (test::failures != before) {
        printf("    %s on chip %d\n", preset(i).instrument.name, chip);
      }
      hush();
    }
  }
}

TEST(preset_pitch_follows_the_key) {
  boot(CHIP_8580);
  for (size_t i = 0; i < preset_count(); i++) {
    const Style *style = style_of(preset(i));
    if (style == nullptr || !style->tuned) continue;
    const unsigned before = test::failures;
    Instrument p = preset(i).instrument;
    p.vibrato_depth = 0;
    uint8_t payload[1 + kInstrumentSize] = {kInstrumentSlots - 1};
    memcpy(payload + 1, &p, kInstrumentSize);
    uint8_t kind = 0;
    uint8_t reply[kMaxPayload];
    size_t reply_len = 0;
    engine::command(CMD_INSTR_WRITE, payload, sizeof(payload), &kind, reply, &reply_len);
    CHECK_EQ(reply[0], RES_OK);
    // Voices that are detuned on purpose widen the window.
    int detune = 0;
    for (int o = 0; o <= p.mode; o++) {
      const int cents = abs(int(p.osc[o].cents));
      if (p.osc[o].wave != WAVE_SILENT && cents > detune && cents <= 20) detune = cents;
    }
    midi(0xC0, kInstrumentSlots - 1, 0);
    midi(0x90, style->key, 127);
    render(20 + p.attack_steps * p.attack_step_ms);  // scoops are over
    const int off = cents_off(render(style->kind == STRUCK ? 400 : 1000), style->key);
    CHECK(abs(off) <= 4 + detune);
    if (test::failures != before) printf("    %s: %d cents\n", p.name, off);
    hush();
  }
}

TEST(preset_notes_end) {
  boot(CHIP_8580);
  for (size_t i = 0; i < preset_count(); i++) {
    const Style *style = style_of(preset(i));
    if (style == nullptr) continue;
    const unsigned before = test::failures;
    const Instrument &p = preset(i).instrument;
    int longest = 0;
    for (int o = 0; o <= p.mode; o++) {
      const int ms = decay_time_ms(p.osc[o].release);
      longest = ms > longest ? ms : longest;
    }
    CHECK(longest <= 3000);  // a longer tail gets in the way of the next notes
    midi(0xC0, int(i), 0);
    midi(0x90, style->key, 127);
    render(300);
    midi(0x80, style->key, 0);
    render(longest * 1.1 + 20);
    CHECK_EQ(engine::state(), STATE_IDLE);
    render(80);  // the output capacitor settles
    CHECK(swing(render(20)) < 20);
    if (test::failures != before) printf("    preset %s\n", p.name);
    hush();
  }
}
