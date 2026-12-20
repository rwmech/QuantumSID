/*
 * File: c64.cpp
 * Description: The parts of a C64 that tunes use, see c64.h.
 * Status: complete
 * Required libraries: third_party/resid16 through sid_chip.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "c64.h"

#include <string.h>

#include <initializer_list>

namespace qsid {

namespace {

// The KERNAL stub. Only the interrupt path exists. Every other address holds an
// RTS, so a tune that calls a KERNAL routine just gets control back.
//
// The addresses are the documented ones that tunes jump to:
//   $EA31 end of a handler at $0314, $EA7E and $EA81 the same later on
//   $FE43 NMI entry, $FEBC and $FEC1 end of a handler at $0318
//   $FF48 IRQ and BRK entry
constexpr uint8_t kIrqTail[] = {
    0xAD, 0x0D, 0xDC,  // EA7E LDA $DC0D  clear the timer interrupt
    0x68, 0xA8,        // EA81 PLA TAY
    0x68, 0xAA,        //      PLA TAX
    0x68, 0x40,        //      PLA RTI
};
constexpr uint8_t kIrqStart[] = {0x4C, 0x7E, 0xEA};  // EA31 JMP $EA7E
constexpr uint8_t kNmiEntry[] = {
    0x78, 0x6C, 0x18, 0x03,  // FE43 SEI, JMP ($0318)
    0x48, 0xAD, 0x0D, 0xDD,  // FE47 PHA, LDA $DD0D
    0x68, 0x40,              //      PLA, RTI
};
constexpr uint8_t kNmiTail[] = {
    0x68, 0xA8, 0x68, 0xAA, 0x68, 0x40,  // FEBC PLA TAY PLA TAX PLA RTI
};
// The real machine restarts BASIC after a BRK. A tune that gets here has
// crashed, so the CPU is stopped and the player reports an error.
constexpr uint8_t kBrk[] = {0x02};  // FE66
constexpr uint8_t kIrqEntry[] = {
    0x48, 0x8A, 0x48, 0x98, 0x48,  // FF48 PHA TXA PHA TYA PHA
    0xBA, 0xBD, 0x04, 0x01,        //      TSX, LDA $0104,X  the pushed flags
    0x29, 0x10, 0xD0, 0x03,        //      AND #$10, BNE +3  set for a BRK
    0x6C, 0x14, 0x03,              //      JMP ($0314)
    0x6C, 0x16, 0x03,              //      JMP ($0316)
};
constexpr uint8_t kVectors[] = {0x43, 0xFE, 0xE2, 0xFC, 0x48, 0xFF};  // FFFA

struct StubPart {
  uint16_t address;
  uint16_t length;
  const uint8_t *bytes;
};
constexpr StubPart kStub[] = {
    {0xFF48, sizeof(kIrqEntry), kIrqEntry},
    {0xEA7E, sizeof(kIrqTail), kIrqTail},
    {0xEA31, sizeof(kIrqStart), kIrqStart},
    {0xFFFA, sizeof(kVectors), kVectors},
    {0xFE43, sizeof(kNmiEntry), kNmiEntry},
    {0xFEBC, sizeof(kNmiTail), kNmiTail},
    {0xFE66, sizeof(kBrk), kBrk},
};


uint8_t read_kernal(uint16_t address) {
  for (const StubPart &part : kStub) {
    if (address < part.address) continue;
    const unsigned at = static_cast<unsigned>(address - part.address);
    if (at < part.length) return part.bytes[at];
  }
  return 0x60;  // RTS
}

// The vectors the KERNAL puts at $0314: IRQ, BRK and NMI.
constexpr uint8_t kRamVectors[] = {0x31, 0xEA, 0x66, 0xFE, 0x47, 0xFE};

// The KERNAL's timer values for a 60 Hz interrupt.
constexpr uint16_t kPalTimer = 0x4025;
constexpr uint16_t kNtscTimer = 0x4295;
}  // namespace

void C64::clear_cia(Cia &cia) {
  memset(&cia, 0, sizeof(cia));
  cia.a.latch = cia.a.counter = 0xFFFF;
  cia.b.latch = cia.b.counter = 0xFFFF;
}

void C64::reset(SidChip *sid, const C64Setup &setup, SilentSid *silent) {
  sid_ = sid;
  silent_ = silent;
  setup_ = setup;

  a = x = y = 0;
  s = 0xFF;
  p = U | I;
  pc = 0;
  jammed = false;
  cycles = target_ = sid_time_ = 0;
  sid_writes_ = 0;
  work_ = Work{};
  sid_credits_ = kFullCredit;
  late_count_ = 0;
  irq_line_ = nmi_pending_ = nmi_level_ = play_due_ = false;

  line_cycles_ = setup.ntsc ? 65 : 63;
  frame_cycles_ = line_cycles_ * (setup.ntsc ? 263u : 312u);
  frame_start_ = 0;
  vic_flags_ = 0;
  vic_mask_ = setup.raster_irq ? 1 : 0;
  memset(vic_, 0, sizeof(vic_));
  vic_[0x11] = static_cast<uint8_t>(0x1B | (setup.raster_line >> 1 & 0x80));
  vic_[0x12] = static_cast<uint8_t>(setup.raster_line);
  set_raster_compare();

  clear_cia(cia1_);
  clear_cia(cia2_);
  cia2_.regs[0] = 0x97;
  cia1_.a.latch = setup.ntsc ? kNtscTimer : kPalTimer;
  control_timer(cia1_.a, 0x11, false);
  cia1_.regs[14] = 0x01;
  cia1_.mask = setup.timer_irq ? 1 : 0;

  // What the KERNAL would have left in RAM.
  ram_[0x0000] = 0x2F;
  ram_[0x0001] = 0x37;
  ram_[0x02A6] = setup.ntsc ? 0 : 1;
  memcpy(&ram_[0x0314], kRamVectors, sizeof(kRamVectors));
  update_banks();
  schedule();
}

void C64::call(uint16_t address, uint8_t accumulator, uint8_t bank) {
  set_bank(bank);
  a = accumulator;
  x = y = 0;
  s = 0xFF;
  push(0xFF);  // RTS adds 1 to the pushed address, which gives 0
  push(0xFF);
  pc = address;
}

void C64::update_banks() {
  // Port pins set as inputs read as 1.
  const unsigned lines = (ram_[1] | ~static_cast<unsigned>(ram_[0])) & 7;
  kernal_visible_ = (lines & 2) != 0;
  io_visible_ = (lines & 4) != 0 && (lines & 3) != 0;
}

// ---------------------------------------------------------------------------
// Events: timers and raster
// ---------------------------------------------------------------------------

// A timer needs an event only if it is about to raise an interrupt or a play
// call that is not already waiting. Everything else about it can be worked out
// later, when the tune reads it. Without this a timer with a short period costs
// several events a sample, for nothing.
void C64::schedule_cia(const Cia &cia) {
  const bool heard = &cia != &cia1_ || setup_.own_interrupts;
  const unsigned wanted =
      heard && (cia.flags & cia.mask) == 0 ? cia.mask & 3u : 0u;
  const Timer &ta = cia.a;
  const Timer &tb = cia.b;
  if (ta.counting && ((wanted & 1) != 0 || (drives_play(cia) && !play_due_)) &&
      reached(next_event_, ta.next)) {
    next_event_ = ta.next;
  }
  if ((wanted & 2) == 0) return;
  if (tb.counting && reached(next_event_, tb.next)) next_event_ = tb.next;
  if (tb.chained && ta.counting && (!ta.one_shot || tb.counter == 0)) {
    // The run of timer A that takes B past zero. The frame comes first if that
    // is far off, and then this is worked out again. A may have passed zero
    // without being brought up to date yet, so the first part can be negative.
    const int64_t wait = int64_t{static_cast<int32_t>(ta.next - cycles)} +
                         int64_t{tb.counter} * (int64_t{ta.latch} + 1);
    if (wait < int64_t{frame_cycles_}) {
      const uint32_t when = cycles + static_cast<uint32_t>(wait);
      if (reached(next_event_, when)) next_event_ = when;
    }
  }
}

void C64::schedule() {
  next_event_ = frame_start_ + frame_cycles_;
  if (raster_possible_ && reached(next_event_, raster_next_)) {
    next_event_ = raster_next_;
  }
  schedule_cia(cia1_);
  schedule_cia(cia2_);
}

void C64::clear_play_due() {
  service();  // a period that is over by now belongs to the call that starts
  play_due_ = false;
  schedule();
}

void C64::update_irq() {
  irq_line_ = setup_.own_interrupts && ((cia1_.flags & cia1_.mask) != 0 ||
                                        (vic_flags_ & vic_mask_) != 0);
  const bool nmi = (cia2_.flags & cia2_.mask) != 0;
  if (nmi && !nmi_level_) nmi_pending_ = true;
  nmi_level_ = nmi;
}

// Returns how often the timer has passed zero by now. Short periods are counted
// in one step, so this takes the same time whatever the latch holds.
unsigned C64::run_timer(Timer &timer) {
  if (!timer.counting || !reached(cycles, timer.next)) return 0;
  if (timer.one_shot) {
    timer.counting = false;
    timer.counter = timer.latch;
    return 1;
  }
  const uint32_t period = static_cast<uint32_t>(timer.latch) + 1;
  const uint32_t times = (cycles - timer.next) / period + 1;
  timer.next += times * period;
  return times;
}

void C64::run_cia(Cia &cia) {
  const unsigned a_times = run_timer(cia.a);
  if (a_times != 0) {
    cia.flags |= 1;
    if (cia.a.one_shot) cia.regs[14] &= 0xFE;
    Timer &b = cia.b;
    if (b.chained && a_times <= b.counter) {
      b.counter = static_cast<uint16_t>(b.counter - a_times);
    } else if (b.chained) {
      cia.flags |= 2;
      const uint32_t period = static_cast<uint32_t>(b.latch) + 1;
      const uint32_t past = (a_times - b.counter - 1) % period;
      b.counter = static_cast<uint16_t>(b.latch - past);
      if (b.one_shot) {
        b.chained = false;
        b.counter = b.latch;
        cia.regs[15] &= 0xFE;
      }
    }
    if (drives_play(cia)) play_due_ = true;
  }
  if (run_timer(cia.b) != 0) {
    cia.flags |= 2;
    if (cia.b.one_shot) cia.regs[15] &= 0xFE;
  }
}

// Brings the timers of one CIA up to the present cycle, so that they can be
// read or changed. No interrupt can come out of it, since that is an event.
void C64::catch_up(Cia &cia) {
  work_.events++;
  run_cia(cia);
}

// Brings everything up to the present cycle. It runs at least once a frame,
// which keeps the differences between cycle counts small.
void C64::service() {
  catch_up(cia1_);
  run_cia(cia2_);
  if (raster_possible_ && reached(cycles, raster_next_)) {
    vic_flags_ |= 1;
    raster_next_ += frame_cycles_;
  }
  if (reached(cycles, frame_start_ + frame_cycles_)) {
    frame_start_ += frame_cycles_;
    if (setup_.play_by_raster && !setup_.own_interrupts) play_due_ = true;
  }
  update_irq();
  schedule();
}

void C64::set_raster_compare() {
  const uint32_t line = (vic_[0x11] & 0x80u) << 1 | vic_[0x12];
  raster_possible_ = line * line_cycles_ < frame_cycles_;
  if (!raster_possible_) return;
  raster_next_ = frame_start_ + line * line_cycles_;
  if (reached(cycles, raster_next_)) raster_next_ += frame_cycles_;
}

// ---------------------------------------------------------------------------
// Memory
// ---------------------------------------------------------------------------

uint8_t C64::read_high(uint16_t address) {
  if (address >= 0xE000) {
    return kernal_visible_ ? read_kernal(address) : ram_[address];
  }
  // There is no character ROM: a read from it gives the RAM at that address.
  return io_visible_ ? read_io(address) : ram_[address];
}

bool C64::other_sid(uint16_t address) const {
  const uint8_t page = static_cast<uint8_t>(address >> 4 & 0xFE);
  return page == setup_.sid2 || page == setup_.sid3;
}

uint8_t C64::read_io(uint16_t address) {
  // The instruction may have run past an event that is not handled yet.
  if (reached(cycles, next_event_)) service();
  if (address >= 0xDC00 && address < 0xDE00) {
    Cia &cia = address < 0xDD00 ? cia1_ : cia2_;
    catch_up(cia);
    return read_cia(cia, address & 15);
  }
  if (address < 0xD400) return read_vic(address & 0x3F);
  if (address < 0xD800 && !other_sid(address)) return read_sid(address & 0x1F);
  return 0;  // the color RAM is not kept
}

void C64::write_io(uint16_t address, uint8_t value) {
  if (reached(cycles, next_event_)) service();
  if (address >= 0xDC00 && address < 0xDE00) {
    Cia &cia = address < 0xDD00 ? cia1_ : cia2_;
    catch_up(cia);
    write_cia(cia, address & 15, value);
    schedule();
  } else if (address < 0xD400) {
    write_vic(address & 0x3F, value);
  } else if (address < 0xD800) {
    if (!other_sid(address)) write_sid(address & 0x1F, value);
  }
}

uint8_t C64::read_vic(uint8_t reg) {
  switch (reg) {
    case 0x11:
      return static_cast<uint8_t>((vic_[0x11] & 0x7F) |
                                  (raster_line() >> 1 & 0x80));
    case 0x12:
      return static_cast<uint8_t>(raster_line());
    case 0x19:
      return static_cast<uint8_t>(
          vic_flags_ | 0x70 | ((vic_flags_ & vic_mask_) != 0 ? 0x80 : 0));
    case 0x1A:
      return static_cast<uint8_t>(vic_mask_ | 0xF0);
    default:
      return vic_[reg];
  }
}

void C64::write_vic(uint8_t reg, uint8_t value) {
  switch (reg) {
    case 0x11:
    case 0x12:
      vic_[reg] = value;
      set_raster_compare();
      schedule();
      break;
    case 0x19:
      vic_flags_ = static_cast<uint8_t>(vic_flags_ & ~value);
      update_irq();
      break;
    case 0x1A:
      vic_mask_ = value & 0x0F;
      update_irq();
      break;
    default:
      vic_[reg] = value;
      break;
  }
}

// ---------------------------------------------------------------------------
// CIA
// ---------------------------------------------------------------------------

uint16_t C64::timer_value(const Timer &timer) const {
  if (!timer.counting) return timer.counter;
  const uint32_t left = timer.next - cycles;
  return static_cast<uint16_t>(left == 0 ? 0 : left - 1);
}

// Bits: 0 start, 3 one shot, 4 load now, 5 count the CNT pin, which never moves
// here. `chained` is timer B counting timer A.
void C64::control_timer(Timer &timer, uint8_t value, bool chained) {
  const uint16_t now = timer_value(timer);
  timer.counter = (value & 0x10) != 0 ? timer.latch : now;
  timer.one_shot = (value & 0x08) != 0;
  const bool on = (value & 0x01) != 0;
  timer.chained = on && chained;
  timer.counting = on && !chained && (value & 0x20) == 0;
  if (timer.counting) timer.next = cycles + timer.counter + 1;
}

uint8_t C64::read_cia(Cia &cia, uint8_t reg) {
  switch (reg) {
    case 0:
      return &cia == &cia2_ ? cia.regs[0] : 0xFF;  // no joystick
    case 1:
      return 0xFF;  // no key is down
    case 4:
      return static_cast<uint8_t>(timer_value(cia.a));
    case 5:
      return static_cast<uint8_t>(timer_value(cia.a) >> 8);
    case 6:
      return static_cast<uint8_t>(timer_value(cia.b));
    case 7:
      return static_cast<uint8_t>(timer_value(cia.b) >> 8);
    case 13: {
      const uint8_t value = static_cast<uint8_t>(
          cia.flags | ((cia.flags & cia.mask) != 0 ? 0x80 : 0));
      cia.flags = 0;
      update_irq();
      schedule();
      return value;
    }
    default:
      return cia.regs[reg];
  }
}

void C64::write_cia(Cia &cia, uint8_t reg, uint8_t value) {
  Timer &timer = reg == 6 || reg == 7 ? cia.b : cia.a;
  switch (reg) {
    case 4:
    case 6:
      timer.latch = static_cast<uint16_t>((timer.latch & 0xFF00) | value);
      break;
    case 5:
    case 7:
      timer.latch = static_cast<uint16_t>((timer.latch & 0x00FF) | value << 8);
      if (!timer.counting && !timer.chained) timer.counter = timer.latch;
      break;
    case 13:
      if ((value & 0x80) != 0) {
        cia.mask = static_cast<uint8_t>(cia.mask | (value & 0x1F));
      } else {
        cia.mask = static_cast<uint8_t>(cia.mask & ~value);
      }
      update_irq();
      break;
    case 14:
      cia.regs[14] = value & 0xEF;  // the load bit is not kept
      control_timer(cia.a, value, false);
      break;
    case 15:
      cia.regs[15] = value & 0xEF;
      control_timer(cia.b, value, (value & 0x40) != 0);
      break;
    default:
      cia.regs[reg] = value;
      break;
  }
}

void C64::chip_state(ChipState &out) {
  service();
  memcpy(out.vic, vic_, sizeof(out.vic));
  out.vic_mask = vic_mask_;
  const Cia *const cias[] = {&cia1_, &cia2_};
  for (int i = 0; i < 2; i++) {
    const Cia &cia = *cias[i];
    uint8_t *to = out.cia[i];
    memcpy(to, cia.regs, sizeof(cia.regs));
    to += sizeof(cia.regs);
    *to++ = cia.mask;
    for (const Timer *timer : {&cia.a, &cia.b}) {
      // A counter that stands still or counts the other timer can hold a number
      // for the tune. One that counts cycles is in another place every time.
      const uint16_t counter = timer->counting ? 0 : timer->counter;
      *to++ = static_cast<uint8_t>(timer->latch);
      *to++ = static_cast<uint8_t>(timer->latch >> 8);
      *to++ = static_cast<uint8_t>(counter);
      *to++ = static_cast<uint8_t>(counter >> 8);
      *to++ = static_cast<uint8_t>(timer->counting | timer->one_shot << 1 |
                                   timer->chained << 2);
    }
  }
}

// ---------------------------------------------------------------------------
// SID
// ---------------------------------------------------------------------------

void C64::sid_sync(uint32_t when) {
  const int32_t behind = static_cast<int32_t>(when - sid_time_);
  if (behind <= 0) return;
  work_.sid_steps++;
  if (sid_ != nullptr) {
    sid_->clock(static_cast<int>(behind));
  } else {
    silent_->clock(static_cast<uint32_t>(behind));
  }
  sid_time_ = when;
}

void C64::chip_write(uint8_t reg, uint8_t value) {
  if (sid_ != nullptr) {
    sid_->write(reg, value);
  } else {
    silent_->write(reg, value);
  }
}

// Every stop in the middle of a sample costs about as much as a whole sample.
// A burst covers a play routine that writes every register, and the rate in
// kExactPer64Samples covers fast play routines and sample players that write once
// a sample. A tune that goes on faster than that, such as one that plays samples
// with three writes each, gets the accesses it has no credit for at the start of
// the sample instead. They keep their order.
bool C64::take_credit() {
  if (sid_credits_ < kCreditCost) {
    work_.rounded++;
    return false;
  }
  sid_credits_ -= kCreditCost;
  return true;
}

void C64::flush_sid_writes() {
  for (unsigned i = 0; i < late_count_; i++) {
    sid_sync(late_[i].when);
    chip_write(late_[i].reg, late_[i].value);
  }
  late_count_ = 0;
}

void C64::write_sid(uint8_t reg, uint8_t value) {
  sid_writes_++;
  if (!reached(target_, cycles) && late_count_ < 2) {
    // Done at the start of the next sample, or inside it if there is a credit.
    late_[late_count_] = LateWrite{take_credit() ? cycles : target_, reg, value};
    late_count_++;
    return;
  }
  if (take_credit()) sid_sync(cycles);
  chip_write(reg, value);
}

uint8_t C64::read_sid(uint8_t reg) {
  if (reg == 0x19 || reg == 0x1A) return 0xFF;  // no paddles
  if (sid_ == nullptr) {
    if (reg == 0x1B || reg == 0x1C) {
      flush_sid_writes();
      sid_sync(cycles);
    }
    return silent_->read(reg);
  }
  if (reg != 0x1B && reg != 0x1C) return sid_->read(reg);
  flush_sid_writes();
  if (!take_credit()) return sid_->read(reg);
  if (reg == 0x1C || sid_->model() == CHIP_6581) {
    sid_sync(cycles);
    return sid_->read(reg);
  }
  // On the 8580 OSC3 shows the value of one cycle earlier. Tunes measure that
  // to tell the two chips apart.
  sid_sync(cycles - 1);
  return sid_->read(reg);
}

}  // namespace qsid
