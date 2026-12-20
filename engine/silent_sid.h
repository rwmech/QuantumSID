/*
 * File: silent_sid.h
 * Description: Stands in for SidChip where a tune runs without sound. It keeps
 *   the registers, works out the envelopes only when somebody asks, and answers
 *   OSC3 and ENV3 about as a SID would.
 * Status: complete for tune_length.h. It makes no sound and has no filter, no
 *   sync, no ring modulation and none of the envelope's faults.
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_SILENT_SID_H
#define QSID_SILENT_SID_H

#include <stdint.h>

namespace qsid {

class SilentSid {
 public:
  static constexpr int kVoices = 3;
  static constexpr int kRegisters = 25;

  // What the tune did since the last take_activity().
  struct Activity {
    uint32_t volume_writes;  // writes to $D418
    uint32_t volume_travel;  // sum of the steps of the volume, for samples
    uint8_t gate_ons;        // a bit for each voice that started a note
  };

  void reset();
  void clock(uint32_t cycles) {
    now_ += cycles;
    phase3_ += cycles * (regs_[14] | static_cast<uint32_t>(regs_[15]) << 8);
  }
  void write(uint8_t reg, uint8_t value);
  uint8_t read(uint8_t reg);
  const uint8_t *regs() const { return regs_; }
  uint8_t envelope(int voice) const;  // 0 to 255
  Activity take_activity();

  // A tune that plays samples through the volume has no calls or frames that
  // its repeats line up with. Its writes to $D418 are therefore cut into chunks
  // where the last few values say so: the same samples then always give the same
  // chunks, whenever they are played.
  struct Chunk {
    uint32_t hash;    // of all volume values in it
    uint32_t travel;  // sum of the steps
  };
  bool take_chunk(Chunk &out);
  // When the volume last changed, in cycles since reset().
  uint32_t volume_moved() const { return volume_moved_; }

 private:
  static constexpr unsigned kChunks = 8;
  static constexpr uint32_t kChunkLeast = 64;   // writes in a chunk
  static constexpr uint32_t kChunkMost = 2048;  // 256 + 64 on average
  void count_volume(uint8_t value, uint32_t step);
  struct Envelope {
    uint32_t since;  // when `level` was right
    uint8_t level;
    bool attack;     // on the way up, then down to the sustain level
  };
  Envelope settled(int voice) const;
  uint8_t oscillator3();

  uint32_t now_ = 0;
  uint32_t phase3_ = 0;
  uint32_t noise_ = 0;
  Envelope envelopes_[kVoices] = {};
  Activity activity_ = {};
  uint32_t volume_moved_ = 0;
  uint32_t last_values_ = 0;
  uint32_t chunk_writes_ = 0;
  Chunk chunk_ = {};
  Chunk chunks_[kChunks] = {};
  unsigned chunk_count_ = 0;
  uint8_t regs_[kRegisters] = {};
};

}  // namespace qsid

#endif  // QSID_SILENT_SID_H
