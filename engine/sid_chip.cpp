/*
 * File: sid_chip.cpp
 * Description: One emulated SID, see sid_chip.h.
 * Status: complete
 * Required libraries: third_party/resid16
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "sid_chip.h"

#include <string.h>

// The table header places its data with a pico-sdk macro. A const table ends up
// in flash without it.
#ifndef __in_flash
#define __in_flash(group)
#endif
#include "filterLUTs.h"

namespace qsid {

namespace {

// The cutoff range in Hz of each measured 6581, from the table of measurements
// in third_party/resid16/filter.cc. The curves themselves are scaled to 0 to 1.
struct Range {
  uint16_t low;
  uint16_t high;
};
constexpr Range kCurveRange[kFilterCurves] = {
    {220, 18000}, {216, 23318}, {182, 16611}, {261, 18547}, {185, 11299},
    {326, 23063}, {205, 5261},  {198, 19348}, {266, 25378}, {227, 18721},
    {219, 16993}, {257, 16533}, {578, 23191}, {316, 26354}, {255, 11301},
    {262, 18799}, {350, 20002}, {261, 17879}, {341, 26248}, {235, 26480}};

// The rest are SIDKick-pico's defaults (reSIDWrapper.cc).
constexpr int kExtHighPassHz = 10;
constexpr int kExtLowPassHz = 17000;
constexpr int k8580LowHz = 0;
constexpr int k8580CenterHz = 6200;
constexpr int k6581Distortion = 0;
constexpr int kDigiBoostLevel = -(1 << 12);

}  // namespace

void SidChip::init() {
  sid_.set_chip_model(MOS8580);
  sid_.reset();
  sid_.enable_external_filter(true);
  sid_.extfilt.setCutoffFrequencies(kExtHighPassHz, kExtLowPassHz);
  sid_.filter.set8580FilterCoeffs(k8580LowHz, k8580CenterHz);
  set_curve(0);
  mute_ = 0;
  digi_boost_ = false;
  voice_offset_ = true;
  set_model(CHIP_8580);
  reset(0);
}

void SidChip::reset(uint8_t volume) {
  memset(regs_, 0, sizeof(regs_));
  for (int v = 0; v < kVoicesPerSid; v++) set_voice_gain(v, kFullGain);
  sid_.reset();
  sid_.startFresh();
  write(0x18, volume);
  sid_.settleOutput();
}

void SidChip::set_model(uint8_t model) {
  model_ = model == CHIP_6581 ? CHIP_6581 : CHIP_8580;
  sid_.set_chip_model(model_ == CHIP_6581 ? MOS6581 : MOS8580);
  if (!voice_offset_) sid_.setVoiceOffset(false, false);
  set_digi_boost(digi_boost_);
}

void SidChip::set_voice_offset(bool on) {
  voice_offset_ = on;
  sid_.setVoiceOffset(on, true);
}

void SidChip::set_curve(uint8_t curve) {
  if (curve >= kFilterCurves) curve = 0;
  // reSID takes a plain pointer and only reads from it.
  const signed short *table =
      const_cast<const signed short *>(&filterLUT6581[curve * 2048]);
  sid_.filter.set6581FilterCoeffs(table, kCurveRange[curve].low,
                                  kCurveRange[curve].high, k6581Distortion);
}

void SidChip::set_digi_boost(bool on) {
  digi_boost_ = on;
  sid_.input(on && model_ == CHIP_8580 ? kDigiBoostLevel : 0);
}

// A muted voice keeps its pitch, sync and ring bits, because other voices may
// depend on them, but gets no waveform and no gate.
uint8_t SidChip::control_to_chip(int voice) const {
  const uint8_t control = regs_[voice * 7 + 4];
  return (mute_ >> voice & 1) != 0 ? static_cast<uint8_t>(control & 0x0E)
                                   : control;
}

void SidChip::set_mute(uint8_t voices) {
  const uint8_t changed = static_cast<uint8_t>((mute_ ^ voices) & 7);
  mute_ = voices & 7;
  for (int v = 0; v < kVoicesPerSid; v++) {
    if ((changed >> v & 1) != 0) {
      sid_.write(static_cast<reg8>(v * 7 + 4), control_to_chip(v));
    }
  }
}

void SidChip::write(uint8_t reg, uint8_t value) {
  if (reg >= kSidRegisters) return;
  regs_[reg] = value;
  if (mute_ != 0 && reg <= 18 && reg % 7 == 4) value = control_to_chip(reg / 7);
  sid_.write(reg, value);
}

}  // namespace qsid
