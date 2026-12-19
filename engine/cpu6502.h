/*
 * File: cpu6502.h
 * Description: NMOS 6502/6510 core with the undocumented opcodes, decimal mode
 *   and cycle counts. It is a base class: `Bus` derives from Cpu6502<Bus> and
 *   provides read(address) and write(address, value).
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_CPU6502_H
#define QSID_CPU6502_H

#include <stdint.h>

namespace qsid {

// Cycles per opcode without the page crossing and branch extras.
constexpr uint8_t kOpcodeCycles[256] = {
    7, 6, 2, 8, 3, 3, 5, 5, 3, 2, 2, 2, 4, 4, 6, 6,  // 00
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // 10
    6, 6, 2, 8, 3, 3, 5, 5, 4, 2, 2, 2, 4, 4, 6, 6,  // 20
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // 30
    6, 6, 2, 8, 3, 3, 5, 5, 3, 2, 2, 2, 3, 4, 6, 6,  // 40
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // 50
    6, 6, 2, 8, 3, 3, 5, 5, 4, 2, 2, 2, 5, 4, 6, 6,  // 60
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // 70
    2, 6, 2, 6, 3, 3, 3, 3, 2, 2, 2, 2, 4, 4, 4, 4,  // 80
    2, 6, 2, 6, 4, 4, 4, 4, 2, 5, 2, 5, 5, 5, 5, 5,  // 90
    2, 6, 2, 6, 3, 3, 3, 3, 2, 2, 2, 2, 4, 4, 4, 4,  // A0
    2, 5, 2, 5, 4, 4, 4, 4, 2, 4, 2, 4, 4, 4, 4, 4,  // B0
    2, 6, 2, 8, 3, 3, 5, 5, 2, 2, 2, 2, 4, 4, 6, 6,  // C0
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // D0
    2, 6, 2, 8, 3, 3, 5, 5, 2, 2, 2, 2, 4, 4, 6, 6,  // E0
    2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,  // F0
};

template <class Bus>
class Cpu6502 {
 public:
  enum Flag : uint8_t {
    C = 0x01,
    Z = 0x02,
    I = 0x04,
    D = 0x08,
    B = 0x10,
    U = 0x20,  // always reads as 1
    V = 0x40,
    N = 0x80,
  };

  uint16_t pc = 0;
  uint8_t a = 0;
  uint8_t x = 0;
  uint8_t y = 0;
  uint8_t s = 0;  // the owner sets s and p before the first step
  uint8_t p = 0;
  bool jammed = false;  // hit an opcode that stops the chip

  // Runs forever upwards and wraps. It is moved to the end of an instruction
  // before that instruction touches memory, so the bus sees the same offset for
  // every access and the time between two accesses is right.
  uint32_t cycles = 0;

  void push(uint8_t v) {
    wr(static_cast<uint16_t>(0x100 | s), v);
    s--;
  }
  uint8_t pull() {
    s++;
    return rd(static_cast<uint16_t>(0x100 | s));
  }

  // Takes an IRQ or NMI. The caller checks the I flag.
  void interrupt(uint16_t vector) {
    cycles += 7;
    push(static_cast<uint8_t>(pc >> 8));
    push(static_cast<uint8_t>(pc));
    push(static_cast<uint8_t>((p & ~B) | U));
    p |= I;
    pc = rd16(vector);
  }

  // Runs one instruction.
  void step();

 private:
  Bus &bus() { return *static_cast<Bus *>(this); }
  uint8_t rd(uint16_t address) { return bus().read(address); }
  void wr(uint16_t address, uint8_t v) { bus().write(address, v); }
  uint8_t fetch() { return rd(pc++); }
  uint16_t rd16(uint16_t address) {
    const uint8_t low = rd(address);
    return static_cast<uint16_t>(low | rd(static_cast<uint16_t>(address + 1)) << 8);
  }
  uint16_t rd16_zero_page(uint8_t address) {
    const uint8_t low = rd(address);
    return static_cast<uint16_t>(low | rd(static_cast<uint8_t>(address + 1)) << 8);
  }

  // Addressing modes. The _r forms are for instructions that only read, which
  // take one cycle more when the index crosses a page.
  uint16_t zp() { return fetch(); }
  uint16_t zpx() { return static_cast<uint8_t>(fetch() + x); }
  uint16_t zpy() { return static_cast<uint8_t>(fetch() + y); }
  uint16_t ab() {
    const uint8_t low = fetch();
    return static_cast<uint16_t>(low | fetch() << 8);
  }
  uint16_t indexed(uint16_t base, uint8_t index) {
    return static_cast<uint16_t>(base + index);
  }
  uint16_t indexed_r(uint16_t base, uint8_t index) {
    const uint16_t address = static_cast<uint16_t>(base + index);
    if (((address ^ base) & 0xFF00) != 0) cycles++;
    return address;
  }
  uint16_t abx() { return indexed(ab(), x); }
  uint16_t aby() { return indexed(ab(), y); }
  uint16_t abx_r() { return indexed_r(ab(), x); }
  uint16_t aby_r() { return indexed_r(ab(), y); }
  uint16_t izx() { return rd16_zero_page(static_cast<uint8_t>(fetch() + x)); }
  uint16_t izy() { return indexed(rd16_zero_page(fetch()), y); }
  uint16_t izy_r() { return indexed_r(rd16_zero_page(fetch()), y); }

  void flag(uint8_t mask, bool on) {
    p = static_cast<uint8_t>(on ? p | mask : p & ~mask);
  }
  uint8_t nz(uint8_t v) {
    p = static_cast<uint8_t>((p & ~(N | Z)) | (v & N) | (v == 0 ? Z : 0));
    return v;
  }

  void adc(uint8_t v);
  void sbc(uint8_t v);
  void compare(uint8_t reg, uint8_t v) {
    flag(C, reg >= v);
    nz(static_cast<uint8_t>(reg - v));
  }
  uint8_t asl(uint8_t v) {
    flag(C, (v & 0x80) != 0);
    return nz(static_cast<uint8_t>(v << 1));
  }
  uint8_t lsr(uint8_t v) {
    flag(C, (v & 1) != 0);
    return nz(static_cast<uint8_t>(v >> 1));
  }
  uint8_t rol(uint8_t v) {
    const uint8_t carry = p & C;
    flag(C, (v & 0x80) != 0);
    return nz(static_cast<uint8_t>(v << 1 | carry));
  }
  uint8_t ror(uint8_t v) {
    const uint8_t carry = p & C;
    flag(C, (v & 1) != 0);
    return nz(static_cast<uint8_t>(v >> 1 | carry << 7));
  }
  uint8_t inc(uint8_t v) { return nz(static_cast<uint8_t>(v + 1)); }
  uint8_t dec(uint8_t v) { return nz(static_cast<uint8_t>(v - 1)); }
  void bit(uint8_t v) {
    p = static_cast<uint8_t>((p & ~(N | V | Z)) | (v & (N | V)) |
                             ((a & v) == 0 ? Z : 0));
  }
  void arr(uint8_t v);

  // Read, modify, write. The real chip writes the old value back first, and
  // tunes use that to clear interrupt flags with one INC or ASL.
  template <uint8_t (Cpu6502::*Op)(uint8_t)>
  uint8_t modify(uint16_t address) {
    const uint8_t old = rd(address);
    wr(address, old);
    const uint8_t v = (this->*Op)(old);
    wr(address, v);
    return v;
  }

  void branch(bool taken) {
    const int8_t offset = static_cast<int8_t>(fetch());
    if (!taken) return;
    const uint16_t target = static_cast<uint16_t>(pc + offset);
    cycles += ((target ^ pc) & 0xFF00) != 0 ? 2 : 1;
    pc = target;
  }

  // SHA, SHX, SHY and TAS store the register ANDed with the high byte of the
  // base address plus 1, and a page crossing puts that value into the address.
  void store_high(uint16_t base, uint8_t index, uint8_t reg) {
    uint16_t address = static_cast<uint16_t>(base + index);
    const uint8_t v = static_cast<uint8_t>(reg & ((base >> 8) + 1));
    if (((address ^ base) & 0xFF00) != 0) {
      address = static_cast<uint16_t>(v << 8 | (address & 0xFF));
    }
    wr(address, v);
  }
};

template <class Bus>
void Cpu6502<Bus>::adc(uint8_t v) {
  const unsigned carry = p & C;
  const unsigned sum = a + v + carry;
  if ((p & D) == 0) {
    flag(C, sum > 0xFF);
    flag(V, (~(a ^ v) & (a ^ sum) & 0x80) != 0);
    a = nz(static_cast<uint8_t>(sum));
    return;
  }
  // NMOS decimal mode: Z comes from the binary sum, N and V from the result
  // before the high digit is corrected.
  unsigned low = (a & 0x0Fu) + (v & 0x0Fu) + carry;
  if (low > 9) low += 6;
  unsigned high = (a >> 4) + (v >> 4) + (low > 0x0F ? 1u : 0u);
  flag(Z, (sum & 0xFF) == 0);
  flag(N, (high & 8) != 0);
  flag(V, (~(a ^ v) & (a ^ (high << 4)) & 0x80) != 0);
  if (high > 9) high += 6;
  flag(C, high > 0x0F);
  a = static_cast<uint8_t>(high << 4 | (low & 0x0F));
}

template <class Bus>
void Cpu6502<Bus>::sbc(uint8_t v) {
  const int borrow = (p & C) != 0 ? 0 : 1;
  const int diff = a - v - borrow;
  const uint8_t before = a;
  flag(C, diff >= 0);
  flag(V, ((before ^ v) & (before ^ diff) & 0x80) != 0);
  a = nz(static_cast<uint8_t>(diff));
  if ((p & D) == 0) return;
  int low = (before & 0x0F) - (v & 0x0F) - borrow;
  int high = (before >> 4) - (v >> 4);
  if (low < 0) {
    low -= 6;
    high--;
  }
  if (high < 0) high -= 6;
  a = static_cast<uint8_t>((high & 0x0F) << 4 | (low & 0x0F));
}

template <class Bus>
void Cpu6502<Bus>::arr(uint8_t v) {
  const uint8_t t = a & v;
  const uint8_t carry = p & C;
  a = static_cast<uint8_t>(t >> 1 | carry << 7);
  if ((p & D) == 0) {
    nz(a);
    flag(C, (a & 0x40) != 0);
    flag(V, ((a >> 6 ^ a >> 5) & 1) != 0);
    return;
  }
  flag(N, carry != 0);
  flag(Z, a == 0);
  flag(V, ((t ^ a) & 0x40) != 0);
  if ((t & 0x0F) + (t & 0x01) > 5) {
    a = static_cast<uint8_t>((a & 0xF0) | ((a + 6) & 0x0F));
  }
  if ((t & 0xF0) + (t & 0x10) > 0x50) {
    a = static_cast<uint8_t>(a + 0x60);
    flag(C, true);
  } else {
    flag(C, false);
  }
}

template <class Bus>
void Cpu6502<Bus>::step() {
  const uint8_t opcode = fetch();
  cycles += kOpcodeCycles[opcode];
  switch (opcode) {
    // Load and store
    case 0xA9: a = nz(fetch()); break;
    case 0xA5: a = nz(rd(zp())); break;
    case 0xB5: a = nz(rd(zpx())); break;
    case 0xAD: a = nz(rd(ab())); break;
    case 0xBD: a = nz(rd(abx_r())); break;
    case 0xB9: a = nz(rd(aby_r())); break;
    case 0xA1: a = nz(rd(izx())); break;
    case 0xB1: a = nz(rd(izy_r())); break;
    case 0xA2: x = nz(fetch()); break;
    case 0xA6: x = nz(rd(zp())); break;
    case 0xB6: x = nz(rd(zpy())); break;
    case 0xAE: x = nz(rd(ab())); break;
    case 0xBE: x = nz(rd(aby_r())); break;
    case 0xA0: y = nz(fetch()); break;
    case 0xA4: y = nz(rd(zp())); break;
    case 0xB4: y = nz(rd(zpx())); break;
    case 0xAC: y = nz(rd(ab())); break;
    case 0xBC: y = nz(rd(abx_r())); break;
    case 0x85: wr(zp(), a); break;
    case 0x95: wr(zpx(), a); break;
    case 0x8D: wr(ab(), a); break;
    case 0x9D: wr(abx(), a); break;
    case 0x99: wr(aby(), a); break;
    case 0x81: wr(izx(), a); break;
    case 0x91: wr(izy(), a); break;
    case 0x86: wr(zp(), x); break;
    case 0x96: wr(zpy(), x); break;
    case 0x8E: wr(ab(), x); break;
    case 0x84: wr(zp(), y); break;
    case 0x94: wr(zpx(), y); break;
    case 0x8C: wr(ab(), y); break;

    // Moves and stack
    case 0xAA: x = nz(a); break;
    case 0xA8: y = nz(a); break;
    case 0x8A: a = nz(x); break;
    case 0x98: a = nz(y); break;
    case 0xBA: x = nz(s); break;
    case 0x9A: s = x; break;
    case 0x48: push(a); break;
    case 0x68: a = nz(pull()); break;
    case 0x08: push(static_cast<uint8_t>(p | B | U)); break;
    case 0x28: p = static_cast<uint8_t>((pull() & ~B) | U); break;

    // Logic
    case 0x09: a = nz(a | fetch()); break;
    case 0x05: a = nz(a | rd(zp())); break;
    case 0x15: a = nz(a | rd(zpx())); break;
    case 0x0D: a = nz(a | rd(ab())); break;
    case 0x1D: a = nz(a | rd(abx_r())); break;
    case 0x19: a = nz(a | rd(aby_r())); break;
    case 0x01: a = nz(a | rd(izx())); break;
    case 0x11: a = nz(a | rd(izy_r())); break;
    case 0x29: a = nz(a & fetch()); break;
    case 0x25: a = nz(a & rd(zp())); break;
    case 0x35: a = nz(a & rd(zpx())); break;
    case 0x2D: a = nz(a & rd(ab())); break;
    case 0x3D: a = nz(a & rd(abx_r())); break;
    case 0x39: a = nz(a & rd(aby_r())); break;
    case 0x21: a = nz(a & rd(izx())); break;
    case 0x31: a = nz(a & rd(izy_r())); break;
    case 0x49: a = nz(a ^ fetch()); break;
    case 0x45: a = nz(a ^ rd(zp())); break;
    case 0x55: a = nz(a ^ rd(zpx())); break;
    case 0x4D: a = nz(a ^ rd(ab())); break;
    case 0x5D: a = nz(a ^ rd(abx_r())); break;
    case 0x59: a = nz(a ^ rd(aby_r())); break;
    case 0x41: a = nz(a ^ rd(izx())); break;
    case 0x51: a = nz(a ^ rd(izy_r())); break;
    case 0x24: bit(rd(zp())); break;
    case 0x2C: bit(rd(ab())); break;

    // Arithmetic
    case 0x69: adc(fetch()); break;
    case 0x65: adc(rd(zp())); break;
    case 0x75: adc(rd(zpx())); break;
    case 0x6D: adc(rd(ab())); break;
    case 0x7D: adc(rd(abx_r())); break;
    case 0x79: adc(rd(aby_r())); break;
    case 0x61: adc(rd(izx())); break;
    case 0x71: adc(rd(izy_r())); break;
    case 0xE9: case 0xEB: sbc(fetch()); break;
    case 0xE5: sbc(rd(zp())); break;
    case 0xF5: sbc(rd(zpx())); break;
    case 0xED: sbc(rd(ab())); break;
    case 0xFD: sbc(rd(abx_r())); break;
    case 0xF9: sbc(rd(aby_r())); break;
    case 0xE1: sbc(rd(izx())); break;
    case 0xF1: sbc(rd(izy_r())); break;
    case 0xC9: compare(a, fetch()); break;
    case 0xC5: compare(a, rd(zp())); break;
    case 0xD5: compare(a, rd(zpx())); break;
    case 0xCD: compare(a, rd(ab())); break;
    case 0xDD: compare(a, rd(abx_r())); break;
    case 0xD9: compare(a, rd(aby_r())); break;
    case 0xC1: compare(a, rd(izx())); break;
    case 0xD1: compare(a, rd(izy_r())); break;
    case 0xE0: compare(x, fetch()); break;
    case 0xE4: compare(x, rd(zp())); break;
    case 0xEC: compare(x, rd(ab())); break;
    case 0xC0: compare(y, fetch()); break;
    case 0xC4: compare(y, rd(zp())); break;
    case 0xCC: compare(y, rd(ab())); break;

    // Count and shift
    case 0xE8: x = inc(x); break;
    case 0xC8: y = inc(y); break;
    case 0xCA: x = dec(x); break;
    case 0x88: y = dec(y); break;
    case 0xE6: modify<&Cpu6502::inc>(zp()); break;
    case 0xF6: modify<&Cpu6502::inc>(zpx()); break;
    case 0xEE: modify<&Cpu6502::inc>(ab()); break;
    case 0xFE: modify<&Cpu6502::inc>(abx()); break;
    case 0xC6: modify<&Cpu6502::dec>(zp()); break;
    case 0xD6: modify<&Cpu6502::dec>(zpx()); break;
    case 0xCE: modify<&Cpu6502::dec>(ab()); break;
    case 0xDE: modify<&Cpu6502::dec>(abx()); break;
    case 0x0A: a = asl(a); break;
    case 0x06: modify<&Cpu6502::asl>(zp()); break;
    case 0x16: modify<&Cpu6502::asl>(zpx()); break;
    case 0x0E: modify<&Cpu6502::asl>(ab()); break;
    case 0x1E: modify<&Cpu6502::asl>(abx()); break;
    case 0x4A: a = lsr(a); break;
    case 0x46: modify<&Cpu6502::lsr>(zp()); break;
    case 0x56: modify<&Cpu6502::lsr>(zpx()); break;
    case 0x4E: modify<&Cpu6502::lsr>(ab()); break;
    case 0x5E: modify<&Cpu6502::lsr>(abx()); break;
    case 0x2A: a = rol(a); break;
    case 0x26: modify<&Cpu6502::rol>(zp()); break;
    case 0x36: modify<&Cpu6502::rol>(zpx()); break;
    case 0x2E: modify<&Cpu6502::rol>(ab()); break;
    case 0x3E: modify<&Cpu6502::rol>(abx()); break;
    case 0x6A: a = ror(a); break;
    case 0x66: modify<&Cpu6502::ror>(zp()); break;
    case 0x76: modify<&Cpu6502::ror>(zpx()); break;
    case 0x6E: modify<&Cpu6502::ror>(ab()); break;
    case 0x7E: modify<&Cpu6502::ror>(abx()); break;

    // Jumps and branches
    case 0x4C: pc = ab(); break;
    case 0x6C: {
      // The high byte comes from the same page, a bug of the NMOS chip.
      const uint16_t at = ab();
      const uint8_t low = rd(at);
      pc = static_cast<uint16_t>(
          low | rd(static_cast<uint16_t>((at & 0xFF00) | ((at + 1) & 0xFF))) << 8);
      break;
    }
    case 0x20: {
      const uint8_t low = fetch();
      push(static_cast<uint8_t>(pc >> 8));
      push(static_cast<uint8_t>(pc));
      pc = static_cast<uint16_t>(low | rd(pc) << 8);
      break;
    }
    case 0x60: {
      const uint8_t low = pull();
      pc = static_cast<uint16_t>((low | pull() << 8) + 1);
      break;
    }
    case 0x40: {
      p = static_cast<uint8_t>((pull() & ~B) | U);
      const uint8_t low = pull();
      pc = static_cast<uint16_t>(low | pull() << 8);
      break;
    }
    case 0x00:
      pc++;
      push(static_cast<uint8_t>(pc >> 8));
      push(static_cast<uint8_t>(pc));
      push(static_cast<uint8_t>(p | B | U));
      p |= I;
      pc = rd16(0xFFFE);
      break;
    case 0x10: branch((p & N) == 0); break;
    case 0x30: branch((p & N) != 0); break;
    case 0x50: branch((p & V) == 0); break;
    case 0x70: branch((p & V) != 0); break;
    case 0x90: branch((p & C) == 0); break;
    case 0xB0: branch((p & C) != 0); break;
    case 0xD0: branch((p & Z) == 0); break;
    case 0xF0: branch((p & Z) != 0); break;

    // Flags
    case 0x18: flag(C, false); break;
    case 0x38: flag(C, true); break;
    case 0x58: flag(I, false); break;
    case 0x78: flag(I, true); break;
    case 0xB8: flag(V, false); break;
    case 0xD8: flag(D, false); break;
    case 0xF8: flag(D, true); break;

    // NOP and its undocumented forms, which still read their operand
    case 0xEA: case 0x1A: case 0x3A: case 0x5A: case 0x7A: case 0xDA: case 0xFA:
      break;
    case 0x80: case 0x82: case 0x89: case 0xC2: case 0xE2: fetch(); break;
    case 0x04: case 0x44: case 0x64: rd(zp()); break;
    case 0x14: case 0x34: case 0x54: case 0x74: case 0xD4: case 0xF4:
      rd(zpx());
      break;
    case 0x0C: rd(ab()); break;
    case 0x1C: case 0x3C: case 0x5C: case 0x7C: case 0xDC: case 0xFC:
      rd(abx_r());
      break;

    // Undocumented: read, modify, write, then combine with A
    case 0x07: a = nz(a | modify<&Cpu6502::asl>(zp())); break;  // SLO
    case 0x17: a = nz(a | modify<&Cpu6502::asl>(zpx())); break;
    case 0x0F: a = nz(a | modify<&Cpu6502::asl>(ab())); break;
    case 0x1F: a = nz(a | modify<&Cpu6502::asl>(abx())); break;
    case 0x1B: a = nz(a | modify<&Cpu6502::asl>(aby())); break;
    case 0x03: a = nz(a | modify<&Cpu6502::asl>(izx())); break;
    case 0x13: a = nz(a | modify<&Cpu6502::asl>(izy())); break;
    case 0x27: a = nz(a & modify<&Cpu6502::rol>(zp())); break;  // RLA
    case 0x37: a = nz(a & modify<&Cpu6502::rol>(zpx())); break;
    case 0x2F: a = nz(a & modify<&Cpu6502::rol>(ab())); break;
    case 0x3F: a = nz(a & modify<&Cpu6502::rol>(abx())); break;
    case 0x3B: a = nz(a & modify<&Cpu6502::rol>(aby())); break;
    case 0x23: a = nz(a & modify<&Cpu6502::rol>(izx())); break;
    case 0x33: a = nz(a & modify<&Cpu6502::rol>(izy())); break;
    case 0x47: a = nz(a ^ modify<&Cpu6502::lsr>(zp())); break;  // SRE
    case 0x57: a = nz(a ^ modify<&Cpu6502::lsr>(zpx())); break;
    case 0x4F: a = nz(a ^ modify<&Cpu6502::lsr>(ab())); break;
    case 0x5F: a = nz(a ^ modify<&Cpu6502::lsr>(abx())); break;
    case 0x5B: a = nz(a ^ modify<&Cpu6502::lsr>(aby())); break;
    case 0x43: a = nz(a ^ modify<&Cpu6502::lsr>(izx())); break;
    case 0x53: a = nz(a ^ modify<&Cpu6502::lsr>(izy())); break;
    case 0x67: adc(modify<&Cpu6502::ror>(zp())); break;  // RRA
    case 0x77: adc(modify<&Cpu6502::ror>(zpx())); break;
    case 0x6F: adc(modify<&Cpu6502::ror>(ab())); break;
    case 0x7F: adc(modify<&Cpu6502::ror>(abx())); break;
    case 0x7B: adc(modify<&Cpu6502::ror>(aby())); break;
    case 0x63: adc(modify<&Cpu6502::ror>(izx())); break;
    case 0x73: adc(modify<&Cpu6502::ror>(izy())); break;
    case 0xC7: compare(a, modify<&Cpu6502::dec>(zp())); break;  // DCP
    case 0xD7: compare(a, modify<&Cpu6502::dec>(zpx())); break;
    case 0xCF: compare(a, modify<&Cpu6502::dec>(ab())); break;
    case 0xDF: compare(a, modify<&Cpu6502::dec>(abx())); break;
    case 0xDB: compare(a, modify<&Cpu6502::dec>(aby())); break;
    case 0xC3: compare(a, modify<&Cpu6502::dec>(izx())); break;
    case 0xD3: compare(a, modify<&Cpu6502::dec>(izy())); break;
    case 0xE7: sbc(modify<&Cpu6502::inc>(zp())); break;  // ISC
    case 0xF7: sbc(modify<&Cpu6502::inc>(zpx())); break;
    case 0xEF: sbc(modify<&Cpu6502::inc>(ab())); break;
    case 0xFF: sbc(modify<&Cpu6502::inc>(abx())); break;
    case 0xFB: sbc(modify<&Cpu6502::inc>(aby())); break;
    case 0xE3: sbc(modify<&Cpu6502::inc>(izx())); break;
    case 0xF3: sbc(modify<&Cpu6502::inc>(izy())); break;

    // Undocumented: load and store pairs
    case 0xA7: a = x = nz(rd(zp())); break;  // LAX
    case 0xB7: a = x = nz(rd(zpy())); break;
    case 0xAF: a = x = nz(rd(ab())); break;
    case 0xBF: a = x = nz(rd(aby_r())); break;
    case 0xA3: a = x = nz(rd(izx())); break;
    case 0xB3: a = x = nz(rd(izy_r())); break;
    case 0x87: wr(zp(), a & x); break;  // SAX
    case 0x97: wr(zpy(), a & x); break;
    case 0x8F: wr(ab(), a & x); break;
    case 0x83: wr(izx(), a & x); break;

    // Undocumented: immediate. ANE and LXA depend on the chip and its
    // temperature; 0xEE is the value most real machines show.
    case 0x0B: case 0x2B:  // ANC
      a = nz(a & fetch());
      flag(C, (a & 0x80) != 0);
      break;
    case 0x4B: a = lsr(a & fetch()); break;  // ALR
    case 0x6B: arr(fetch()); break;
    case 0x8B: a = nz((a | 0xEE) & x & fetch()); break;       // ANE
    case 0xAB: a = x = nz((a | 0xEE) & fetch()); break;       // LXA
    case 0xCB: {                                              // SBX
      const uint8_t v = fetch();
      const uint8_t both = a & x;
      flag(C, both >= v);
      x = nz(static_cast<uint8_t>(both - v));
      break;
    }

    // Undocumented: the unstable stores
    case 0x9F: store_high(ab(), y, a & x); break;                     // SHA
    case 0x93: store_high(rd16_zero_page(fetch()), y, a & x); break;
    case 0x9E: store_high(ab(), y, x); break;                         // SHX
    case 0x9C: store_high(ab(), x, y); break;                         // SHY
    case 0x9B: s = a & x; store_high(ab(), y, s); break;              // TAS
    case 0xBB: a = x = s = nz(rd(aby_r()) & s); break;                // LAS

    // 02 12 22 32 42 52 62 72 92 B2 D2 F2: the chip stops until reset
    default:
      pc--;
      jammed = true;
      break;
  }
}

}  // namespace qsid

#endif  // QSID_CPU6502_H
