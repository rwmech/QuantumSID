/*
 * File: test_golden.cpp
 * Description: Hashes of the sound itself. Fixed seconds of silence, the demo
 *   tune, every factory sound, filter sweeps on every chip and curve, register
 *   noise and small tunes are rendered and hashed, sample for sample. A change
 *   that is meant to make the engine faster must leave every hash as it is.
 *   QSID_GOLDEN_PRINT=1 prints the table again, for a change of sound that was
 *   meant. QSID_GOLDEN_SIDS=folder also hashes every .sid there, which is not
 *   checked against anything: compare the lines before and after.
 * Status: complete
 * Required libraries: third_party/resid16
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "engine.h"
#include "qsid_crc.h"
#include "qsid_presets.h"
#include "qsid_protocol.h"
#include "sid_chip.h"
#include "test.h"
#include "tune_builder.h"

using namespace qsid;

namespace {

// The rate the board's I2S clock really gives, see firmware/README.md.
constexpr uint32_t kRate = 44101;
constexpr size_t kBlock = 64;

// FNV-1a over the samples, low byte first.
// Also keeps the loudest and softest sample, to see that something sounded.
struct Hash {
  uint64_t value = 1469598103934665603ull;
  int low = 0;
  int high = 0;
  void add(int16_t sample) {
    if (sample < low) low = sample;
    if (sample > high) high = sample;
    const uint16_t s = static_cast<uint16_t>(sample);
    value = (value ^ (s & 0xFF)) * 1099511628211ull;
    value = (value ^ (s >> 8)) * 1099511628211ull;
  }
};

uint8_t reply[kMaxPayload];
void send(uint8_t type, const uint8_t *payload, size_t len) {
  uint8_t reply_type = 0;
  size_t reply_len = 0;
  engine::command(type, payload, len, &reply_type, reply, &reply_len);
}
void send(uint8_t type, std::initializer_list<int> bytes = {}) {
  uint8_t payload[kMaxPayload];
  size_t len = 0;
  for (int byte : bytes) payload[len++] = static_cast<uint8_t>(byte);
  send(type, payload, len);
}
void config(int id, int value) { send(CMD_CONFIG, {id, value & 255, value >> 8}); }
void midi(int status, int a, int b) { send(CMD_MIDI, {0, status, a, b}); }

// Full volume: the gain is then above 1, so no step of the SID is lost.
void boot(int chip, int curve) {
  engine::init(kRate);
  uint8_t code;
  while (engine::poll_event(&code)) {
  }
  config(CFG_VOLUME, 255);
  config(CFG_CHIP_MODEL, chip);
  config(CFG_6581_CURVE, curve);
}

void render(Hash &hash, double seconds) {
  int16_t block[kBlock];
  size_t left = static_cast<size_t>(seconds * kRate);
  while (left != 0) {
    const size_t n = left < kBlock ? left : kBlock;
    engine::render(block, n);
    for (size_t i = 0; i < n; i++) hash.add(block[i]);
    left -= n;
  }
}

struct Golden {
  const char *name;
  uint64_t hash;
};

// The table. Made with QSID_GOLDEN_PRINT=1 on 1b0f39d, before any of the
// changes for speed.
const Golden kGolden[] = {
#include "golden_hashes.inc"
};

bool print_mode() {
  const char *env = getenv("QSID_GOLDEN_PRINT");
  return env != nullptr && env[0] == '1';
}

void expect(const std::string &name, const Hash &hash) {
  // A case that makes no sound would prove nothing. Silence is the one that may
  // be still.
  const bool idle = name.compare(0, 4, "idle") == 0;
  if (!test::check(idle || hash.high - hash.low > 1000, ("too quiet: " + name).c_str(),
                   __FILE__, __LINE__)) {
    printf("      swing %d\n", hash.high - hash.low);
  }
  if (print_mode()) {
    printf("    {\"%s\", 0x%016llxull},\n", name.c_str(),
           static_cast<unsigned long long>(hash.value));
    return;
  }
  for (const Golden &g : kGolden) {
    if (name == g.name) {
      if (!test::check(g.hash == hash.value, name.c_str(), __FILE__, __LINE__)) {
        printf("      got 0x%016llx\n", static_cast<unsigned long long>(hash.value));
      }
      return;
    }
  }
  test::check(false, ("no hash for " + name).c_str(), __FILE__, __LINE__);
}

const char *chip_name(int chip) { return chip == CHIP_6581 ? "6581" : "8580"; }

// Two saws and a pulse through the filter, the cutoff swept up and down with
// RAW every block, for each mode and two resonances.
void sweep(Hash &hash, int resonance) {
  send(CMD_RAW, {0, 0x00, 0x00, 0x01, 0x08, 0x05, 0x09, 0x06, 0xF0, 0x04, 0x21,
                 0x07, 0x80, 0x08, 0x0C, 0x0C, 0x09, 0x0D, 0xF0, 0x0B, 0x21,
                 0x0E, 0x00, 0x0F, 0x10, 0x10, 0x00, 0x11, 0x06, 0x13, 0x09,
                 0x14, 0xF0, 0x12, 0x41});
  const int modes[] = {0x1, 0x2, 0x4, 0x5, 0x3, 0x7};
  int16_t block[kBlock];
  for (int mode : modes) {
    send(CMD_RAW, {0, 0x17, resonance << 4 | 7, 0x18, mode << 4 | 15});
    const int steps = 400;  // about 0.58 s
    for (int i = 0; i < steps; i++) {
      const int up = i < steps / 2 ? i : steps - i;
      const int cutoff = up * 2047 / (steps / 2);
      send(CMD_RAW, {0, 0x15, cutoff & 7, 0x16, cutoff >> 3});
      engine::render(block, kBlock);
      for (int16_t s : block) hash.add(s);
    }
  }
  send(CMD_RAW, {0, 0x04, 0x20, 0x0B, 0x20, 0x12, 0x40});
  render(hash, 0.3);
}

// Random registers, weighted towards the control registers, with every
// waveform, sync, ring, test bit and gate: what tunes do to the chip.
void noise(Hash &hash, uint32_t seed, double seconds) {
  test::Random random(seed);
  int16_t block[kBlock];
  const size_t blocks = static_cast<size_t>(seconds * kRate / kBlock);
  for (size_t b = 0; b < blocks; b++) {
    const int writes = static_cast<int>(random.below(4));
    uint8_t payload[1 + 2 * 4];
    payload[0] = 0;
    for (int w = 0; w < writes; w++) {
      uint8_t reg = static_cast<uint8_t>(random.below(25));
      if (random.below(3) == 0) reg = static_cast<uint8_t>(random.below(3) * 7 + 4);
      payload[1 + 2 * w] = reg;
      payload[2 + 2 * w] = random.byte();
    }
    if (writes != 0) send(CMD_RAW, payload, 1 + 2 * static_cast<size_t>(writes));
    engine::render(block, kBlock);
    for (int16_t s : block) hash.add(s);
  }
}

// Song 0 is the start song of the file.
void play_file(const uint8_t *bytes, size_t size, int song) {
  uint8_t begin[4];
  put_u32(begin, static_cast<uint32_t>(size));
  send(CMD_TUNE_BEGIN, begin, 4);
  for (size_t at = 0; at < size; at += kMaxTuneChunk) {
    uint8_t payload[kMaxPayload];
    const size_t n = size - at < kMaxTuneChunk ? size - at : kMaxTuneChunk;
    put_u32(payload, static_cast<uint32_t>(at));
    memcpy(payload + 4, bytes + at, n);
    send(CMD_TUNE_DATA, payload, 4 + n);
  }
  uint8_t crc[4];
  put_u32(crc, crc32(bytes, size));
  send(CMD_TUNE_END, crc, 4);
  send(CMD_PLAY, {song});
}

// A digi: $D418 from a table at about 8 kHz on a CIA timer, with a voice in the
// filter. And a tune that writes the pulse width of a voice at the same rate.
test::TuneFile digi_tune(bool pulse) {
  test::TuneFile t;
  t.cia();
  // init: timer A of CIA 1 at 123 cycles, a pulse on voice 1 through the
  // filter, low pass at full volume.
  t.at(0x1000, {0xA9, 123, 0x8D, 0x04, 0xDC, 0xA9, 0x00, 0x8D, 0x05, 0xDC,  //
                0xA9, 0x11, 0x8D, 0x0E, 0xDC,                                //
                0xA9, 0x20, 0x8D, 0x01, 0xD4, 0xA9, 0x08, 0x8D, 0x03, 0xD4,  //
                0xA9, 0x0A, 0x8D, 0x05, 0xD4, 0xA9, 0xF8, 0x8D, 0x06, 0xD4,  //
                0xA9, 0x41, 0x8D, 0x04, 0xD4, 0xA9, 0xF1, 0x8D, 0x17, 0xD4,  //
                0xA9, 0x40, 0x8D, 0x16, 0xD4, 0xA9, 0x1F, 0x8D, 0x18, 0xD4,  //
                0x60});
  // play, once per timer period: the next byte of a table built from the low
  // byte of a counter, to $D418 or to the pulse width.
  if (pulse) {
    t.at(0x1040, {0xE6, 0xFB, 0xA5, 0xFB, 0x4A, 0x8D, 0x02, 0xD4, 0x4A, 0x4A,
                  0x4A, 0x4A, 0x8D, 0x03, 0xD4, 0x60});
  } else {
    t.at(0x1040, {0xE6, 0xFB, 0xA5, 0xFB, 0x4A, 0x4A, 0x4A, 0x4A, 0x29, 0x0F,
                  0x09, 0x10, 0x8D, 0x18, 0xD4, 0x60});
  }
  return t;
}

}  // namespace

TEST(golden_idle_and_demo) {
  for (int chip : {CHIP_8580, CHIP_6581}) {
    boot(chip, 0);
    Hash idle;
    render(idle, 2.0);
    expect(std::string("idle ") + chip_name(chip), idle);

    boot(chip, 3);
    send(CMD_PLAY_DEMO);
    Hash demo;
    render(demo, 60.0);
    expect(std::string("demo ") + chip_name(chip), demo);
  }
}

TEST(golden_factory_sounds) {
  for (int chip : {CHIP_8580, CHIP_6581}) {
    Hash all_notes, all_triads;
    for (size_t i = 0; i < preset_count(); i++) {
      const int curve = static_cast<int>(i % kFilterCurves);
      for (int triad = 0; triad < 2; triad++) {
        boot(chip, curve);
        midi(0xC0, static_cast<int>(i), 0);
        Hash &hash = triad != 0 ? all_triads : all_notes;
        render(hash, 0.05);  // silence before the note, from a fresh start
        const int keys[] = {60, 64, 67};
        const int count = triad != 0 ? 3 : 1;
        for (int k = 0; k < count; k++) midi(0x90, keys[k], k == 1 ? 60 : 110);
        render(hash, 0.5);
        for (int k = 0; k < count; k++) midi(0x80, keys[k], 0);
        render(hash, 0.4);
      }
    }
    expect(std::string("notes ") + chip_name(chip), all_notes);
    expect(std::string("triads ") + chip_name(chip), all_triads);
  }
}

TEST(golden_filter_sweeps) {
  for (int resonance : {15, 8, 0}) {
    boot(CHIP_8580, 0);
    Hash hash;
    sweep(hash, resonance);
    expect("sweep 8580 res " + std::to_string(resonance), hash);
  }
  for (int curve = 0; curve < kFilterCurves; curve++) {
    for (int resonance : {15, 8}) {
      boot(CHIP_6581, curve);
      Hash hash;
      sweep(hash, resonance);
      expect("sweep 6581 curve " + std::to_string(curve) + " res " +
                 std::to_string(resonance),
             hash);
    }
  }
}

TEST(golden_register_noise) {
  for (int chip : {CHIP_8580, CHIP_6581}) {
    for (uint32_t seed : {1u, 2u, 3u}) {
      boot(chip, static_cast<int>(seed * 5));
      if (seed == 3) config(CFG_8580_DIGI_BOOST, 1);
      Hash hash;
      noise(hash, seed, 6.0);
      expect(std::string("noise ") + chip_name(chip) + " " + std::to_string(seed), hash);
    }
  }
}

TEST(golden_small_tunes) {
  for (int chip : {CHIP_8580, CHIP_6581}) {
    for (int pulse = 0; pulse < 2; pulse++) {
      boot(chip, 7);
      const test::TuneFile tune = digi_tune(pulse != 0);
      play_file(tune.bytes, tune.size, 0);
      Hash hash;
      render(hash, 4.0);
      expect(std::string(pulse != 0 ? "pulse tune " : "digi tune ") + chip_name(chip), hash);
    }
  }
}

// Not checked: a folder of real tunes, which cannot be in the repo.
TEST(golden_local_tunes) {
  const char *folder = getenv("QSID_GOLDEN_SIDS");
  if (folder == nullptr) return;
  static uint8_t bytes[kMaxTuneSize + 1];
  for (int n = 0; n < 1000; n++) {
    char path[512];
    snprintf(path, sizeof path, "%s/%03d.sid", folder, n);
    FILE *file = fopen(path, "rb");
    if (file == nullptr) continue;
    const size_t size = fread(bytes, 1, sizeof bytes, file);
    fclose(file);
    if (size == 0 || size > kMaxTuneSize) continue;
    for (int chip : {CHIP_8580, CHIP_6581}) {
      boot(chip, n % kFilterCurves);
      play_file(bytes, size, 0);
      Hash hash;
      render(hash, 20.0);
      printf("    local %03d chip %d: 0x%016llx\n", n, chip,
             static_cast<unsigned long long>(hash.value));
    }
  }
}
