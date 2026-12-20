/*
 * File: c64.h
 * Description: The parts of a C64 that tunes use: 64 KB of RAM, the $01 bank
 *   register, both CIA timers, the VIC raster interrupt, a small KERNAL stub
 *   and the SID.
 * Status: complete
 * Required libraries: third_party/resid16 through sid_chip.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_C64_H
#define QSID_C64_H

#include <stdint.h>

#include "cpu6502.h"
#include "sid_chip.h"
#include "silent_sid.h"

namespace qsid {

// What a tune expects to find in the machine when its init routine runs.
struct C64Setup {
  bool ntsc = false;
  bool own_interrupts = false;  // play address 0: the tune handles interrupts
  bool play_by_raster = false;  // play() once a frame, else by CIA 1 timer A
  bool raster_irq = false;      // raster interrupt on at the start
  bool timer_irq = false;       // CIA 1 timer A interrupt on at the start
  uint16_t raster_line = 0;
  // Pages of a second and third SID, from the tune's header, 0 if none. Writes
  // there are dropped, since they would otherwise hit the first SID's mirrors.
  uint8_t sid2 = 0;
  uint8_t sid3 = 0;
};

class C64 : public Cpu6502<C64> {
 public:
  // Everything except the RAM, which the player fills beforehand. Without a chip
  // the writes go to `silent`, which costs next to nothing, see tune_length.h.
  void reset(SidChip *sid, const C64Setup &setup, SilentSid *silent = nullptr);

  // Starts a routine. When it returns, the program counter is at 0, which here
  // means idle: the CPU waits for the next interrupt.
  void call(uint16_t address, uint8_t accumulator, uint8_t bank);
  bool idle() const { return pc == 0; }

  void set_bank(uint8_t value) { write(1, value); }

  // Set once per frame or timer period if the tune has a play address.
  bool play_due() const { return play_due_; }
  void clear_play_due();

  // Runs the CPU for `n` cycles, one audio sample, and brings the SID to the
  // same point. The last instruction may end a few cycles late; the next call
  // runs shorter for it. Returns early only if the CPU has jammed. `on_idle` is
  // called when the CPU has nothing to do and may start a routine with call(),
  // once for each run(): a tune with a timer that never rests must not get more.
  template <class OnIdle>
  void run(int n, OnIdle on_idle);

  // Counts the CPU's writes to the SID.
  uint32_t sid_writes() const { return sid_writes_; }

  // The limit on what a tune may cost. This many SID accesses for every 64 samples
  // are done at their exact cycle, the others at the edge of a sample. The load
  // grows by one SID clock for each. 32 is half as many as samples, 22,050 a second
  // at 44.1 kHz. Raise this one number if the board has time to spare: 48 is enough
  // for pulse width samples at 11 kHz, which need three accesses each.
  static constexpr int kExactPer64Samples = 32;

  // What the tune has cost since reset(), apart from the CPU's instructions,
  // and what it had to give up. For the tests, all of these wrap.
  struct Work {
    uint32_t sid_steps;  // times the SID was clocked, at least 1 a sample
    uint32_t events;     // times the timers and the raster were brought up to date
    uint32_t rounded;    // SID accesses that were not done at their exact cycle
  };
  const Work &work() const { return work_; }

  uint8_t *ram() { return ram_; }

  // What a tune can have left in the chips apart from the SID, for a comparison
  // of two moments. Left out is what only tells the time: the timers that count
  // cycles, the raster line and the interrupt flags. All bytes, without gaps.
  struct ChipState {
    uint8_t vic[0x40];
    uint8_t vic_mask;
    uint8_t cia[2][27];
  };
  void chip_state(ChipState &out);

  // For the CPU core.
  uint8_t read(uint16_t address) {
    if (address < 0xD000) return ram_[address];  // also where BASIC would be
    return read_high(address);
  }
  void write(uint16_t address, uint8_t value) {
    if (address >= 0xD000 && address < 0xE000 && io_visible_) {
      write_io(address, value);
      return;
    }
    ram_[address] = value;
    if (address < 2) update_banks();
  }

 private:
  struct Timer {
    uint16_t latch;
    uint16_t counter;  // valid while it does not count cycles
    uint32_t next;     // the cycle it passes zero, while it counts cycles
    bool counting;
    bool one_shot;
    bool chained;  // timer B only: started, and counts timer A instead
  };
  struct Cia {
    Timer a;
    Timer b;
    uint8_t flags;
    uint8_t mask;
    uint8_t regs[16];
  };
  // A SID write of an instruction that ended past target_.
  struct LateWrite {
    uint32_t when;
    uint8_t reg;
    uint8_t value;
  };

  // How many exact accesses may come in a row, see take_credit(). This sets the
  // cost of the worst block, and changes nothing about a rate that is too high.
  static constexpr int kSidBurst = 32;
  static constexpr int kCreditCost = 64;
  static constexpr int kFullCredit = kSidBurst * kCreditCost;

  // Cycle counts wrap, so they are compared by their difference.
  static bool reached(uint32_t now, uint32_t when) {
    return static_cast<int32_t>(now - when) >= 0;
  }

  void clear_cia(Cia &cia);
  uint8_t read_high(uint16_t address);
  uint8_t read_io(uint16_t address);
  void write_io(uint16_t address, uint8_t value);
  uint8_t read_cia(Cia &cia, uint8_t reg);
  void write_cia(Cia &cia, uint8_t reg, uint8_t value);
  void control_timer(Timer &timer, uint8_t value, bool chained);
  uint16_t timer_value(const Timer &timer) const;
  uint8_t read_vic(uint8_t reg);
  void write_vic(uint8_t reg, uint8_t value);
  unsigned raster_line() const { return (cycles - frame_start_) / line_cycles_; }
  void set_raster_compare();
  void update_banks();
  void update_irq();
  bool drives_play(const Cia &cia) const {
    return &cia == &cia1_ && !setup_.own_interrupts && !setup_.play_by_raster;
  }
  void schedule_cia(const Cia &cia);
  void schedule();
  void service();
  void catch_up(Cia &cia);
  unsigned run_timer(Timer &timer);
  void run_cia(Cia &cia);
  bool other_sid(uint16_t address) const;
  void sid_sync(uint32_t when);
  void chip_write(uint8_t reg, uint8_t value);
  bool take_credit();
  void flush_sid_writes();
  uint8_t read_sid(uint8_t reg);
  void write_sid(uint8_t reg, uint8_t value);

  // All zero until reset(), see player.h.
  SidChip *sid_ = nullptr;
  SilentSid *silent_ = nullptr;  // used if there is no sid_
  C64Setup setup_;
  uint32_t target_ = 0;      // where the current run() ends
  uint32_t sid_time_ = 0;    // the SID has been clocked up to here
  // The next event that the CPU has to notice by itself. Timers that interrupt
  // nothing are not in it: they are brought up to date when they are looked at.
  uint32_t next_event_ = 0;
  uint32_t sid_writes_ = 0;
  Work work_ = {};
  int sid_credits_ = 0;  // see take_credit()
  LateWrite late_[2] = {};  // one instruction writes twice at most
  uint8_t late_count_ = 0;

  bool io_visible_ = false;
  bool kernal_visible_ = false;
  bool irq_line_ = false;
  bool nmi_pending_ = false;
  bool nmi_level_ = false;
  bool play_due_ = false;

  uint32_t frame_start_ = 0;
  uint32_t frame_cycles_ = 0;
  uint32_t line_cycles_ = 0;
  uint32_t raster_next_ = 0;
  bool raster_possible_ = false;
  uint8_t vic_flags_ = 0;
  uint8_t vic_mask_ = 0;
  uint8_t vic_[0x40] = {};

  Cia cia1_ = {};
  Cia cia2_ = {};
  uint8_t ram_[0x10000] = {};
};

template <class OnIdle>
void C64::run(int n, OnIdle on_idle) {
  target_ += static_cast<uint32_t>(n);
  if (late_count_ != 0) flush_sid_writes();
  sid_credits_ += kExactPer64Samples;
  if (sid_credits_ > kFullCredit) sid_credits_ = kFullCredit;
  bool may_start = true;
  while (!reached(cycles, target_)) {
    if (reached(cycles, next_event_)) service();
    if (nmi_pending_) {
      nmi_pending_ = false;
      interrupt(0xFFFA);
    } else if (irq_line_ && (p & I) == 0) {
      interrupt(0xFFFE);
    } else if (idle()) {
      if (may_start) {
        on_idle();
        may_start = idle();
      }
      if (idle()) cycles = reached(next_event_, target_) ? target_ : next_event_;
    } else {
      step();
      if (jammed) break;
    }
  }
  sid_sync(target_);
}

}  // namespace qsid

#endif  // QSID_C64_H
