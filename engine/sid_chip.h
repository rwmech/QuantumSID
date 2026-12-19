/*
 * File: sid_chip.h
 * Description: One emulated SID: reSID 0.16 as SIDKick-pico changed it, with a
 *   register shadow, voice muting and a clean reset.
 * Status: complete
 * Required libraries: third_party/resid16
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_SID_CHIP_H
#define QSID_SID_CHIP_H

#include <stdint.h>

#include "qsid_protocol.h"
#include "sid.h"

namespace qsid {

constexpr uint32_t kPalClock = 985248;
constexpr uint32_t kNtscClock = 1022727;

class SidChip {
 public:
  // Builds the filter tables. Call once, before anything else.
  void init();

  // All registers 0, silent, with `volume` already in $D418 so that its DC
  // offset does not click when sound starts.
  void reset(uint8_t volume);

  void set_model(uint8_t model);  // CHIP_6581 or CHIP_8580, keeps registers
  uint8_t model() const { return model_; }
  void set_curve(uint8_t curve);  // 6581 filter curve, 0 to 19
  void set_digi_boost(bool on);   // only matters on the 8580
  void set_mute(uint8_t voices);  // bit mask, bit 0 is voice 1

  void write(uint8_t reg, uint8_t value);
  uint8_t read(uint8_t reg) { return static_cast<uint8_t>(sid_.read(reg)); }
  const uint8_t *regs() const { return regs_; }

  // Keep `cycles` to one audio sample, about 22. Longer steps skip waveform
  // changes.
  void clock(int cycles) { sid_.clock(cycles); }
  int output() { return sid_.output(); }

  uint8_t envelope(int voice) const {
    return static_cast<uint8_t>(sid_.envelopeLevel(voice));
  }
  bool waveform_on(int voice) const { return sid_.waveformOn(voice); }
  // Call these when the gate opens or closes, and the envelope starts to move at
  // once. Without them it does what a real SID does: it can be 33 ms late, and
  // it can jump between 0 and full.
  void prepare_attack(int voice) { sid_.prepareAttack(voice); }
  void prepare_release(int voice) { sid_.prepareRelease(voice); }

 private:
  uint8_t control_to_chip(int voice) const;

  SID16 sid_;
  uint8_t regs_[kSidRegisters] = {};
  uint8_t model_ = CHIP_8580;
  uint8_t mute_ = 0;
  bool digi_boost_ = false;
};

}  // namespace qsid

#endif  // QSID_SID_CHIP_H
