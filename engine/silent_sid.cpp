/*
 * File: silent_sid.cpp
 * Description: Stands in for SidChip without sound, see silent_sid.h.
 * Status: complete for tune_length.h
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "silent_sid.h"

#include <string.h>

namespace qsid {

namespace {

// Cycles for one step of the envelope, for the 16 values of a rate.
constexpr uint16_t kRateCycles[16] = {9,   32,  63,   95,   149,  220,   267,   313,
                                      392, 977, 1954, 3126, 3907, 11720, 19532, 31251};

// On the way down the steps get longer the lower the level is.
struct Slope {
  uint8_t above;
  uint8_t periods;
};
constexpr Slope kSlopes[] = {{93, 1}, {54, 2}, {26, 4}, {14, 8}, {6, 16}, {0, 30}};

uint8_t fall(uint8_t from, uint8_t to, uint32_t periods) {
  unsigned level = from;
  for (const Slope &slope : kSlopes) {
    if (level <= to) break;
    if (level <= slope.above) continue;
    const unsigned stop = slope.above > to ? slope.above : to;
    const uint32_t steps = periods / slope.periods;
    if (steps < level - stop) return static_cast<uint8_t>(level - steps);
    periods -= (level - stop) * slope.periods;
    level = stop;
  }
  return static_cast<uint8_t>(level);
}

}  // namespace

void SilentSid::reset() {
  now_ = phase3_ = 0;
  noise_ = 0x7FFFF8;
  memset(envelopes_, 0, sizeof(envelopes_));
  memset(regs_, 0, sizeof(regs_));
  activity_ = Activity{};
  volume_moved_ = last_values_ = chunk_writes_ = 0;
  chunk_ = Chunk{};
  chunk_count_ = 0;
}

SilentSid::Envelope SilentSid::settled(int voice) const {
  const uint8_t *r = regs_ + voice * 7;
  Envelope e = envelopes_[voice];
  uint32_t passed = now_ - e.since;
  e.since = now_;
  if ((r[4] & 1) == 0) {
    e.level = fall(e.level, 0, passed / kRateCycles[r[6] & 15]);
    return e;
  }
  if (e.attack) {
    const uint32_t step = kRateCycles[r[5] >> 4];
    const uint32_t left = 255u - e.level;
    if (passed / step < left) {
      e.level = static_cast<uint8_t>(e.level + passed / step);
      return e;
    }
    passed -= left * step;
    e.level = 255;
    e.attack = false;
  }
  const uint8_t sustain = static_cast<uint8_t>((r[6] >> 4) * 17);
  e.level = fall(e.level, sustain, passed / kRateCycles[r[5] & 15]);
  return e;
}

uint8_t SilentSid::envelope(int voice) const { return settled(voice).level; }

void SilentSid::write(uint8_t reg, uint8_t value) {
  if (reg >= kRegisters) return;
  if (reg == 24) {
    const int step = (value & 15) - (regs_[24] & 15);
    count_volume(value, static_cast<uint32_t>(step < 0 ? -step : step));
  } else if (reg < 21 && reg % 7 >= 4 && value != regs_[reg]) {
    const int voice = reg / 7;
    envelopes_[voice] = settled(voice);
    if (reg % 7 == 4 && ((value ^ regs_[reg]) & 1) != 0) {
      envelopes_[voice].attack = (value & 1) != 0;
      if ((value & 1) != 0) {
        activity_.gate_ons = static_cast<uint8_t>(activity_.gate_ons | 1 << voice);
      }
    }
  }
  regs_[reg] = value;
}

uint8_t SilentSid::oscillator3() {
  const uint8_t control = regs_[18];
  const unsigned top = phase3_ >> 12 & 0xFFF;
  unsigned out = 0xFFF;
  if ((control & 0x10) != 0) {
    out &= ((phase3_ & 0x800000) != 0 ? ~top << 1 : top << 1) & 0xFFF;
  }
  if ((control & 0x20) != 0) out &= top;
  if ((control & 0x40) != 0) {
    const unsigned width = regs_[16] | (regs_[17] & 15u) << 8;
    out &= top >= width ? 0xFFF : 0;
  }
  if ((control & 0x80) != 0) {
    // Tunes take this as a random number. One step for each read is enough.
    for (int i = 0; i < 8; i++) {
      noise_ = (noise_ << 1 | ((noise_ >> 22 ^ noise_ >> 17) & 1)) & 0x7FFFFF;
    }
    out &= noise_ >> 4 & 0xFFF;
  }
  return (control & 0xF0) == 0 ? 0 : static_cast<uint8_t>(out >> 4);
}

uint8_t SilentSid::read(uint8_t reg) {
  if (reg == 0x1B) return oscillator3();
  if (reg == 0x1C) return envelope(2);
  return 0;
}

void SilentSid::count_volume(uint8_t value, uint32_t step) {
  activity_.volume_writes++;
  activity_.volume_travel += step;
  if (step != 0) volume_moved_ = now_;
  chunk_.travel += step;
  chunk_.hash = (chunk_.hash ^ value) * 0x01000193u;
  chunk_writes_++;
  // The last 8 volumes.
  last_values_ = last_values_ << 4 | (value & 15);
  if (chunk_writes_ < kChunkLeast) return;
  const bool cut = (last_values_ * 0x9E3779B1u) >> 24 == 0;
  if (!cut && chunk_writes_ < kChunkMost) return;
  if (chunk_count_ < kChunks) chunks_[chunk_count_++] = chunk_;
  chunk_ = Chunk{};
  chunk_writes_ = 0;
}

bool SilentSid::take_chunk(Chunk &out) {
  if (chunk_count_ == 0) return false;
  out = chunks_[0];
  chunk_count_--;
  memmove(chunks_, chunks_ + 1, chunk_count_ * sizeof(Chunk));
  return true;
}

SilentSid::Activity SilentSid::take_activity() {
  const Activity done = activity_;
  activity_ = Activity{};
  return done;
}

}  // namespace qsid
