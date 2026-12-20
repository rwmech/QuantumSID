/*
 * File: player.cpp
 * Description: Plays a tune on the emulated C64, see player.h.
 * Status: complete
 * Required libraries: third_party/resid16 through sid_chip.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "player.h"

#include <string.h>

namespace qsid {

namespace {

constexpr uint32_t kMemory = 0x10000;
constexpr uint32_t kSlice = 256;  // bytes of C64 memory per sample

// A play routine that has not returned for this long, without a single write to
// the SID, is stuck.
constexpr uint32_t kStuckCycles = 3 * kPalClock;

// The $01 value for a routine at this address, as libsidplayfp documents it:
// the ROMs are switched off only as far as the routine needs.
uint8_t bank_for(uint16_t address) {
  if (address < 0xA000) return 0x37;
  if (address < 0xD000) return 0x36;
  if (address >= 0xE000) return 0x35;
  return 0x34;
}

}  // namespace

void Player::start(const Tune &tune, unsigned song, SidChip *sid,
                   SilentSid *silent) {
  tune_ = tune;
  song_ = song;
  ntsc_ = tune.clock == CLOCK_NTSC;
  sid_ = sid;
  silent_ = silent;
  play_calls_ = 0;
  load_at_ = 0;
  phase_ = LOADING;
}

void Player::load_slice() {
  uint8_t *const ram = c64_.ram();
  const uint32_t from = load_at_;
  const uint32_t to = from + kSlice;
  memset(ram + from, 0, kSlice);
  const uint32_t data_end = tune_.load + tune_.length;
  const uint32_t copy_from = tune_.load > from ? tune_.load : from;
  const uint32_t copy_to = data_end < to ? data_end : to;
  if (copy_from < copy_to) {
    memcpy(ram + copy_from, tune_.data + (copy_from - tune_.load),
           copy_to - copy_from);
  }
  load_at_ = to;
}

void Player::begin_init() {
  C64Setup setup;
  // An RSID finds the machine as the KERNAL leaves it: timer interrupt on,
  // raster interrupt off.
  const bool cia = tune_.rsid || tune_.cia_timed(song_);
  setup.ntsc = ntsc_;
  setup.own_interrupts = tune_.play == 0;
  setup.play_by_raster = !cia;
  setup.raster_irq = !cia;
  setup.timer_irq = cia;
  setup.raster_line = tune_.rsid ? 311 : 0;
  setup.sid2 = tune_.sid2;
  setup.sid3 = tune_.sid3;
  c64_.reset(sid_, setup, silent_);
  c64_.call(tune_.init, static_cast<uint8_t>(song_ - 1),
            tune_.rsid ? 0x37 : bank_for(tune_.init));
  if (tune_.rsid) c64_.p = static_cast<uint8_t>(c64_.p & ~C64::I);
  quiet_cycles_ = 0;
  last_writes_ = 0;
  phase_ = INIT;
}

void Player::on_idle() {
  if (phase_ == INIT) {
    phase_ = PLAYING;
    c64_.clear_play_due();
    if (!tune_.rsid) c64_.p = static_cast<uint8_t>(c64_.p & ~C64::I);
    if (tune_.play != 0) c64_.set_bank(0x37);
  }
  if (tune_.play == 0 || !c64_.play_due()) return;
  // A period that passes during a long play call is made up for right after it,
  // so a tune that is slow now and then keeps its tempo.
  c64_.clear_play_due();
  c64_.p = static_cast<uint8_t>((c64_.p | C64::I) & ~C64::D);
  c64_.call(tune_.play, 0, bank_for(tune_.play));
  play_calls_++;
}

bool Player::run(int cycles) {
  if (phase_ == LOADING) {
    if (load_at_ < kMemory) {
      load_slice();
      return true;
    }
    begin_init();
  }

  c64_.run(cycles, [this] { on_idle(); });
  if (c64_.jammed) return false;

  if (phase_ == PLAYING && tune_.play != 0) {
    if (c64_.idle() || c64_.sid_writes() != last_writes_) {
      last_writes_ = c64_.sid_writes();
      quiet_cycles_ = 0;
    } else {
      quiet_cycles_ += static_cast<uint32_t>(cycles);
      if (quiet_cycles_ > kStuckCycles) return false;
    }
  }
  return true;
}

}  // namespace qsid
