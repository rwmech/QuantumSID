/*
 * File: test_cpu.cpp
 * Description: Tests for the 6502: length and cycles of every opcode, flags,
 *   decimal mode, the undocumented opcodes against the documented ones they are
 *   made of, and Klaus Dormann's functional test if its binary is there.
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <initializer_list>

#include "cpu6502.h"
#include "test.h"

using namespace qsid;

namespace {

// 64 KB of RAM and nothing else.
struct FlatCpu : Cpu6502<FlatCpu> {
  uint8_t ram[0x10000] = {};
  unsigned writes = 0;
  uint8_t read(uint16_t address) { return ram[address]; }
  void write(uint16_t address, uint8_t v) {
    ram[address] = v;
    writes++;
  }
};

FlatCpu cpu;
FlatCpu other;

void clear(FlatCpu &c) {
  memset(c.ram, 0, sizeof(c.ram));
  c.pc = 0x1000;
  c.a = c.x = c.y = 0;
  c.s = 0xFD;
  c.p = 0x24;
  c.cycles = 0;
  c.writes = 0;
  c.jammed = false;
}

// Puts the bytes at `at` and returns the address after them.
uint16_t put(FlatCpu &c, uint16_t at, const uint8_t *bytes, size_t n) {
  memcpy(c.ram + at, bytes, n);
  return static_cast<uint16_t>(at + n);
}
#define PUT(c, at, ...)                                \
  [&](uint16_t to) {                                   \
    const uint8_t bytes[] = {__VA_ARGS__};             \
    return put(c, to, bytes, sizeof(bytes));           \
  }(static_cast<uint16_t>(at))

// Instruction and addressing mode of every opcode, from the published opcode
// matrix. Modes: i none or accumulator, # immediate, z zero page, zx, zy,
// a absolute, ax, ay, (x (zp,X), )y (zp),Y, r branch. K is a jam.
const char *const kMatrix[256] = {
    "BRK i", "ORA (x", "K", "SLO (x", "NOP z", "ORA z", "ASL z", "SLO z",
    "PHP i", "ORA #", "ASL i", "ANC #", "NOP a", "ORA a", "ASL a", "SLO a",
    "BPL r", "ORA )y", "K", "SLO )y", "NOP zx", "ORA zx", "ASL zx", "SLO zx",
    "CLC i", "ORA ay", "NOP i", "SLO ay", "NOP ax", "ORA ax", "ASL ax", "SLO ax",
    "JSR a", "AND (x", "K", "RLA (x", "BIT z", "AND z", "ROL z", "RLA z",
    "PLP i", "AND #", "ROL i", "ANC #", "BIT a", "AND a", "ROL a", "RLA a",
    "BMI r", "AND )y", "K", "RLA )y", "NOP zx", "AND zx", "ROL zx", "RLA zx",
    "SEC i", "AND ay", "NOP i", "RLA ay", "NOP ax", "AND ax", "ROL ax", "RLA ax",
    "RTI i", "EOR (x", "K", "SRE (x", "NOP z", "EOR z", "LSR z", "SRE z",
    "PHA i", "EOR #", "LSR i", "ALR #", "JMP a", "EOR a", "LSR a", "SRE a",
    "BVC r", "EOR )y", "K", "SRE )y", "NOP zx", "EOR zx", "LSR zx", "SRE zx",
    "CLI i", "EOR ay", "NOP i", "SRE ay", "NOP ax", "EOR ax", "LSR ax", "SRE ax",
    "RTS i", "ADC (x", "K", "RRA (x", "NOP z", "ADC z", "ROR z", "RRA z",
    "PLA i", "ADC #", "ROR i", "ARR #", "JMI a", "ADC a", "ROR a", "RRA a",
    "BVS r", "ADC )y", "K", "RRA )y", "NOP zx", "ADC zx", "ROR zx", "RRA zx",
    "SEI i", "ADC ay", "NOP i", "RRA ay", "NOP ax", "ADC ax", "ROR ax", "RRA ax",
    "NOP #", "STA (x", "NOP #", "SAX (x", "STY z", "STA z", "STX z", "SAX z",
    "DEY i", "NOP #", "TXA i", "ANE #", "STY a", "STA a", "STX a", "SAX a",
    "BCC r", "STA )y", "K", "SHA )y", "STY zx", "STA zx", "STX zy", "SAX zy",
    "TYA i", "STA ay", "TXS i", "TAS ay", "SHY ax", "STA ax", "SHX ay", "SHA ay",
    "LDY #", "LDA (x", "LDX #", "LAX (x", "LDY z", "LDA z", "LDX z", "LAX z",
    "TAY i", "LDA #", "TAX i", "LXA #", "LDY a", "LDA a", "LDX a", "LAX a",
    "BCS r", "LDA )y", "K", "LAX )y", "LDY zx", "LDA zx", "LDX zy", "LAX zy",
    "CLV i", "LDA ay", "TSX i", "LAS ay", "LDY ax", "LDA ax", "LDX ay", "LAX ay",
    "CPY #", "CMP (x", "NOP #", "DCP (x", "CPY z", "CMP z", "DEC z", "DCP z",
    "INY i", "CMP #", "DEX i", "SBX #", "CPY a", "CMP a", "DEC a", "DCP a",
    "BNE r", "CMP )y", "K", "DCP )y", "NOP zx", "CMP zx", "DEC zx", "DCP zx",
    "CLD i", "CMP ay", "NOP i", "DCP ay", "NOP ax", "CMP ax", "DEC ax", "DCP ax",
    "CPX #", "SBC (x", "NOP #", "ISC (x", "CPX z", "SBC z", "INC z", "ISC z",
    "INX i", "SBC #", "NOP i", "SBC #", "CPX a", "SBC a", "INC a", "ISC a",
    "BEQ r", "SBC )y", "K", "ISC )y", "NOP zx", "SBC zx", "INC zx", "ISC zx",
    "SED i", "SBC ay", "NOP i", "ISC ay", "NOP ax", "SBC ax", "INC ax", "ISC ax",
};

bool one_of(const char *name, const char *list) {
  for (const char *at = list; *at != 0; at += 4) {
    if (memcmp(name, at, 3) == 0) return true;
  }
  return false;
}
bool writes_only(const char *name) {
  return one_of(name, "STA STX STY SAX SHA SHX SHY TAS ");
}
bool modifies(const char *name) {
  return one_of(name, "ASL LSR ROL ROR INC DEC SLO RLA SRE RRA DCP ISC ");
}

// What the instruction takes by the rules of the chip: one cycle per memory
// access, two more for a read-modify-write, and the index fix-up.
unsigned expected_cycles(const char *name, const char *mode, bool crosses) {
  if (strcmp(mode, "i") == 0) {
    if (one_of(name, "PHA PHP ")) return 3;
    if (one_of(name, "PLA PLP ")) return 4;
    if (one_of(name, "RTS RTI ")) return 6;
    return memcmp(name, "BRK", 3) == 0 ? 7 : 2;
  }
  if (memcmp(name, "JMP", 3) == 0) return 3;
  if (memcmp(name, "JMI", 3) == 0) return 5;
  if (memcmp(name, "JSR", 3) == 0) return 6;
  const bool store = writes_only(name);
  const bool fixed = store || modifies(name);  // always pays the index cycle
  const unsigned extra = modifies(name) ? 2 : 0;
  const unsigned index = fixed || crosses ? 1 : 0;
  if (strcmp(mode, "#") == 0 || strcmp(mode, "r") == 0) return 2;
  if (strcmp(mode, "z") == 0) return 3 + extra;
  if (strcmp(mode, "zx") == 0 || strcmp(mode, "zy") == 0) return 4 + extra;
  if (strcmp(mode, "a") == 0) return 4 + extra;
  if (strcmp(mode, "ax") == 0 || strcmp(mode, "ay") == 0) return 4 + index + extra;
  if (strcmp(mode, "(x") == 0) return 6 + extra;
  return 5 + index + extra;  // )y
}

unsigned expected_length(const char *mode) {
  if (strcmp(mode, "i") == 0) return 1;
  if (mode[0] == 'a') return 3;
  return 2;
}

void set_registers(test::Random &random) {
  cpu.a = other.a = random.byte();
  cpu.x = other.x = random.byte();
  cpu.y = other.y = random.byte();
  cpu.s = other.s = 0xF0;
  cpu.p = other.p = static_cast<uint8_t>((random.byte() & 0xC3) | 0x24);
}

}  // namespace

TEST(cpu_length_and_cycles_of_every_opcode) {
  for (unsigned op = 0; op < 256; op++) {
    char name[4] = {};
    char mode[4] = {};
    if (kMatrix[op][0] == 'K') {
      clear(cpu);
      PUT(cpu, 0x1000, static_cast<uint8_t>(op));
      cpu.step();
      if (!CHECK(cpu.jammed)) printf("    opcode %02X should jam\n", op);
      continue;
    }
    sscanf(kMatrix[op], "%3s %3s", name, mode);
    for (int crosses = 0; crosses < 2; crosses++) {
      clear(cpu);
      // The operand $20F0 or ($F0) holding $20F0, with an index of 1 or $20.
      PUT(cpu, 0x1000, static_cast<uint8_t>(op), 0xF0, 0x20);
      PUT(cpu, 0xF0, 0xF0, 0x20);
      cpu.x = cpu.y = crosses != 0 ? 0x20 : 0x01;
      // Make every branch not taken.
      const uint8_t set[4] = {0x80, 0x40, 0x01, 0x02};  // N V C Z
      if (mode[0] == 'r') {
        cpu.p = static_cast<uint8_t>(0x24 | ((op & 0x20) == 0 ? set[op >> 6] : 0));
      }
      const unsigned want = expected_cycles(name, mode, crosses != 0);
      cpu.step();
      if (!CHECK_EQ(cpu.cycles, want)) {
        printf("    cycles of %02X %s, page cross %d\n", op, kMatrix[op], crosses);
      }
      const bool jumps = one_of(name, "BRK JSR RTI RTS JMP JMI ");
      if (!jumps && !CHECK_EQ(cpu.pc - 0x1000, expected_length(mode))) {
        printf("    length of %02X %s\n", op, kMatrix[op]);
      }
      if (!jumps && memcmp(name, "PH", 2) != 0) {
        const unsigned stores = writes_only(name) ? 1 : modifies(name) && mode[0] != 'i' ? 2 : 0;
        if (!CHECK_EQ(cpu.writes, stores)) {
          printf("    writes of %02X %s\n", op, kMatrix[op]);
        }
      }
    }
  }
}

TEST(cpu_branch_cycles) {
  clear(cpu);
  PUT(cpu, 0x1000, 0xD0, 0x10);  // taken, same page
  cpu.step();
  CHECK_EQ(cpu.pc, 0x1012);
  CHECK_EQ(cpu.cycles, 3);
  clear(cpu);
  PUT(cpu, 0x1000, 0xD0, 0xF0);  // taken, backwards into the page before
  cpu.step();
  CHECK_EQ(cpu.pc, 0x0FF2);
  CHECK_EQ(cpu.cycles, 4);
}

TEST(cpu_binary_arithmetic) {
  // Every operand, checked against plain integer arithmetic.
  unsigned wrong = 0;
  for (int a = 0; a < 256; a++) {
    for (int v = 0; v < 256; v++) {
      for (int c = 0; c < 2; c++) {
        for (int subtract = 0; subtract < 2; subtract++) {
          cpu.pc = 0x1000;
          PUT(cpu, 0x1000, static_cast<uint8_t>(subtract != 0 ? 0xE9 : 0x69),
              static_cast<uint8_t>(v));
          cpu.a = static_cast<uint8_t>(a);
          cpu.p = static_cast<uint8_t>(0x24 | c);
          cpu.step();
          const int sa = static_cast<int8_t>(a);
          const int sv = static_cast<int8_t>(v);
          const int full = subtract != 0 ? a - v - (1 - c) : a + v + c;
          const int sfull = subtract != 0 ? sa - sv - (1 - c) : sa + sv + c;
          const bool carry = subtract != 0 ? full >= 0 : full > 255;
          const bool ok = cpu.a == (full & 0xFF) && ((cpu.p & 1) != 0) == carry &&
                          ((cpu.p & 0x40) != 0) == (sfull < -128 || sfull > 127) &&
                          ((cpu.p & 0x80) != 0) == ((full & 0x80) != 0) &&
                          ((cpu.p & 0x02) != 0) == ((full & 0xFF) == 0);
          if (!ok) wrong++;
        }
      }
    }
  }
  CHECK_EQ(wrong, 0);
}

TEST(cpu_decimal_arithmetic) {
  unsigned wrong = 0;
  for (int a = 0; a < 100; a++) {
    for (int v = 0; v < 100; v++) {
      for (int c = 0; c < 2; c++) {
        for (int subtract = 0; subtract < 2; subtract++) {
          cpu.pc = 0x1000;
          PUT(cpu, 0x1000, static_cast<uint8_t>(subtract != 0 ? 0xE9 : 0x69),
              static_cast<uint8_t>(v / 10 << 4 | v % 10));
          cpu.a = static_cast<uint8_t>(a / 10 << 4 | a % 10);
          cpu.p = static_cast<uint8_t>(0x2C | c);
          cpu.step();
          const int full = subtract != 0 ? a - v - (1 - c) : a + v + c;
          const int want = (full + 100) % 100;
          const bool carry = subtract != 0 ? full >= 0 : full > 99;
          if (cpu.a != (want / 10 << 4 | want % 10) ||
              ((cpu.p & 1) != 0) != carry) {
            wrong++;
          }
        }
      }
    }
  }
  CHECK_EQ(wrong, 0);
  // On the NMOS chip Z and N do not follow the decimal result: 99 + 1 gives 00
  // but Z stays clear and N is set.
  clear(cpu);
  PUT(cpu, 0x1000, 0xF8, 0x18, 0xA9, 0x99, 0x69, 0x01);
  for (int i = 0; i < 4; i++) cpu.step();
  CHECK_EQ(cpu.a, 0x00);
  CHECK_EQ(cpu.p & 0x83, 0x81);
}

TEST(cpu_undocumented_pairs) {
  // Each of these does two documented things in one instruction. Both forms run
  // on the same random data and must end in the same state.
  struct Pair {
    uint8_t opcode, first, second;  // zero page opcodes
  };
  const Pair pairs[] = {
      {0x07, 0x06, 0x05},  // SLO = ASL, ORA
      {0x27, 0x26, 0x25},  // RLA = ROL, AND
      {0x47, 0x46, 0x45},  // SRE = LSR, EOR
      {0x67, 0x66, 0x65},  // RRA = ROR, ADC
      {0xC7, 0xC6, 0xC5},  // DCP = DEC, CMP
      {0xE7, 0xE6, 0xE5},  // ISC = INC, SBC
      {0xA7, 0xA5, 0xA6},  // LAX = LDA, LDX
  };
  // Distance of each addressing mode from the zero page opcode, and whether a
  // plain memory instruction exists in that mode for both halves.
  test::Random random(6502);
  for (const Pair &pair : pairs) {
    for (int round = 0; round < 400; round++) {
      clear(cpu);
      clear(other);
      set_registers(random);
      const uint8_t zp = static_cast<uint8_t>(0x10 + random.below(0x80));
      const uint8_t value = random.byte();
      // The documented pair always uses the zero page address; the combined
      // opcode reaches the same cell through each of its modes.
      for (int mode = 0; mode < 5; mode++) {
        clear(cpu);
        clear(other);
        test::Random again(static_cast<uint32_t>(round * 8 + 1));
        set_registers(again);
        const bool lax = pair.opcode == 0xA7;
        other.ram[zp] = value;
        PUT(other, 0x1000, pair.first, zp, pair.second, zp);
        other.step();
        other.step();
        cpu.ram[zp] = value;
        const uint8_t index = lax ? cpu.y : cpu.x;
        switch (mode) {
          case 0:
            PUT(cpu, 0x1000, pair.opcode, zp);
            break;
          case 1:  // zp,X or zp,Y, wrapping in the zero page
            PUT(cpu, 0x1000, static_cast<uint8_t>(pair.opcode + 0x10),
                static_cast<uint8_t>(zp - index));
            break;
          case 2:  // absolute
            PUT(cpu, 0x1000, static_cast<uint8_t>(pair.opcode + 8), zp, 0);
            break;
          case 3: {  // (zp,X)
            const uint8_t at = 0xF0;
            PUT(cpu, at, zp, 0);
            PUT(cpu, 0x1000, static_cast<uint8_t>(pair.opcode - 4),
                static_cast<uint8_t>(at - cpu.x));
            break;
          }
          default: {  // (zp),Y
            const uint16_t base = static_cast<uint16_t>(zp - cpu.y);
            PUT(cpu, 0xF0, static_cast<uint8_t>(base), static_cast<uint8_t>(base >> 8));
            PUT(cpu, 0x1000, static_cast<uint8_t>(pair.opcode + 12), 0xF0);
            break;
          }
        }
        cpu.step();
        const bool same = cpu.a == other.a && cpu.x == other.x &&
                          cpu.y == other.y && cpu.p == other.p &&
                          cpu.ram[zp] == other.ram[zp];
        if (!CHECK(same)) {
          printf("    opcode %02X mode %d value %02X\n", pair.opcode, mode, value);
          return;
        }
      }
    }
  }
}

TEST(cpu_undocumented_stores) {
  // SHA, SHX, SHY and TAS store a register AND the high byte of the address
  // they are given, plus 1. If the index crosses a page, that value is also the
  // high byte of the address they really write to.
  struct Store {
    uint8_t opcode;
    char reg;    // x, y, or b for A and X together
    char index;  // x or y
    bool indirect;
  };
  const Store stores[] = {{0x9F, 'b', 'y', false}, {0x93, 'b', 'y', true},
                          {0x9E, 'x', 'y', false}, {0x9C, 'y', 'x', false},
                          {0x9B, 'b', 'y', false}};
  test::Random random(88);
  for (const Store &store : stores) {
    for (int i = 0; i < 2000; i++) {
      clear(cpu);
      set_registers(random);
      const uint8_t a = cpu.a, x = cpu.x, y = cpu.y, p = cpu.p, s = cpu.s;
      const int high = 0x20 + static_cast<int>(random.below(0xC0));
      const int low = random.byte();
      if (store.indirect) {
        PUT(cpu, 0x80, static_cast<uint8_t>(low), static_cast<uint8_t>(high));
        PUT(cpu, 0x1000, store.opcode, 0x80);
      } else {
        PUT(cpu, 0x1000, store.opcode, static_cast<uint8_t>(low),
            static_cast<uint8_t>(high));
      }
      const int reg = store.reg == 'x' ? x : store.reg == 'y' ? y : a & x;
      const int value = reg & (high + 1);
      const int sum = low + (store.index == 'x' ? x : y);
      const int where = (sum > 255 ? value : high) << 8 | (sum & 255);
      // Not over the instruction itself or its pointer.
      if ((where & 0xFFF0) == 0x1000 || (where & 0xFFF0) == 0x80) continue;
      cpu.ram[where] = static_cast<uint8_t>(~value);
      const unsigned writes = cpu.writes;
      cpu.step();
      const uint8_t stack = store.opcode == 0x9B ? static_cast<uint8_t>(a & x) : s;
      if (!CHECK(cpu.ram[where] == value && cpu.writes == writes + 1 &&
                 cpu.a == a && cpu.x == x && cpu.y == y && cpu.p == p &&
                 cpu.s == stack)) {
        printf("    opcode %02X to %02X%02X\n", store.opcode, unsigned(high),
               unsigned(low));
        return;
      }
    }
  }
}

TEST(cpu_undocumented_loads) {
  test::Random random(77);
  const auto flags_of = [](int v) { return (v & 0x80) | (v == 0 ? 2 : 0); };
  for (int i = 0; i < 4000; i++) {
    // LAS: memory AND S goes to A, X and S.
    clear(cpu);
    set_registers(random);
    cpu.s = random.byte();
    const uint8_t value = random.byte();
    const int las = value & cpu.s;
    cpu.ram[0x3000 + cpu.y] = value;
    PUT(cpu, 0x1000, 0xBB, 0x00, 0x30);
    cpu.step();
    if (!CHECK(cpu.a == las && cpu.x == las && cpu.s == las &&
               (cpu.p & 0x82) == flags_of(las))) {
      return;
    }
    // ANE and LXA depend on the chip through a constant. $EE is the usual one.
    for (uint8_t opcode : {uint8_t{0x8B}, uint8_t{0xAB}}) {
      cpu.pc = 0x1000;
      const uint8_t a = cpu.a = random.byte();
      const uint8_t x = cpu.x = random.byte();
      PUT(cpu, 0x1000, opcode, value);
      cpu.step();
      const int want = (a | 0xEE) & value & (opcode == 0x8B ? x : 0xFF);
      if (!CHECK(cpu.a == want && cpu.x == (opcode == 0x8B ? x : want) &&
                 (cpu.p & 0x82) == flags_of(want))) {
        return;
      }
    }
  }
}

TEST(cpu_decimal_arr) {
  // AND and ROR as usual, and then each digit of A that came from a digit of 5
  // or more gets 6 added. That the rule counts a digit's lowest bit twice is
  // how the chip does it. N is the old carry, Z the value before the fix, V
  // tells if bit 6 changed, and C if the high digit was fixed.
  for (int carry = 0; carry < 2; carry++) {
    for (int value = 0; value < 256; value++) {
      clear(cpu);
      cpu.a = 0xFF;
      cpu.p = static_cast<uint8_t>(0x2C | carry);
      PUT(cpu, 0x1000, 0x6B, static_cast<uint8_t>(value));
      cpu.step();
      const int rotated = value >> 1 | carry << 7;
      int low = rotated & 15;
      int high = rotated >> 4;
      const int low_digit = value & 15;
      const int high_digit = value >> 4;
      const bool fix_low = low_digit + (low_digit & 1) >= 6;
      const bool fix_high = high_digit + (high_digit & 1) >= 6;
      if (fix_low) low = (low + 6) & 15;
      if (fix_high) high = (high + 6) & 15;
      const int flags = carry << 7 | ((value ^ rotated) & 0x40) |
                        (rotated == 0 ? 2 : 0) | (fix_high ? 1 : 0);
      if (!CHECK(cpu.a == (high << 4 | low) && (cpu.p & 0xC3) == flags)) {
        printf("    value %02X carry %d gives %02X, flags %02X\n", unsigned(value),
               carry, cpu.a, cpu.p);
        return;
      }
    }
  }
}

TEST(cpu_undocumented_immediate) {
  test::Random random(99);
  for (int i = 0; i < 2000; i++) {
    const uint8_t v = random.byte();
    // ALR = AND, LSR A
    clear(cpu);
    clear(other);
    set_registers(random);
    const uint8_t a = cpu.a;
    const uint8_t x = cpu.x;
    PUT(cpu, 0x1000, 0x4B, v);
    PUT(other, 0x1000, 0x29, v, 0x4A);
    cpu.step();
    other.step();
    other.step();
    if (!CHECK(cpu.a == other.a && cpu.p == other.p)) return;
    // ANC = AND, with N copied to C
    cpu.pc = 0x1000;
    cpu.a = a;
    PUT(cpu, 0x1000, 0x0B, v);
    cpu.step();
    if (!CHECK(cpu.a == (a & v) && (cpu.p & 1) == ((a & v) >> 7))) return;
    // ARR = AND, ROR A, with C from bit 6 and V from bits 6 and 5
    cpu.pc = 0x1000;
    cpu.a = a;
    cpu.p = 0x25;
    PUT(cpu, 0x1000, 0x6B, v);
    cpu.step();
    const uint8_t arr = static_cast<uint8_t>((a & v) >> 1 | 0x80);
    if (!CHECK(cpu.a == arr && (cpu.p & 1) == (arr >> 6 & 1) &&
               (cpu.p >> 6 & 1) == ((arr >> 6 ^ arr >> 5) & 1))) {
      return;
    }
    // SBX: X = (A and X) - value, the flags of a compare, V untouched
    cpu.pc = 0x1000;
    cpu.a = a;
    cpu.x = x;
    cpu.p = 0x64;
    PUT(cpu, 0x1000, 0xCB, v);
    cpu.step();
    if (!CHECK(cpu.x == static_cast<uint8_t>((a & x) - v) &&
               (cpu.p & 1) == ((a & x) >= v ? 1 : 0) && (cpu.p & 0x40) != 0)) {
      return;
    }
    // SAX stores A and X and changes no flag
    cpu.pc = 0x1000;
    cpu.a = a;
    cpu.x = x;
    cpu.p = 0x24;
    PUT(cpu, 0x1000, 0x87, 0x80);
    cpu.step();
    if (!CHECK(cpu.ram[0x80] == (a & x) && cpu.p == 0x24)) return;
  }
}

TEST(cpu_stack_and_interrupts) {
  clear(cpu);
  // JSR $2000; $2000: BRK; the handler at $3000 returns with RTI.
  PUT(cpu, 0x1000, 0x20, 0x00, 0x20, 0xEA);
  PUT(cpu, 0x2000, 0x00, 0xFF, 0x60);
  PUT(cpu, 0x3000, 0x68, 0x48, 0x40);  // PLA, PHA, RTI
  PUT(cpu, 0xFFFA, 0x00, 0x40, 0x00, 0x00, 0x00, 0x30);
  cpu.step();
  CHECK_EQ(cpu.pc, 0x2000);
  cpu.p = 0x20;
  cpu.step();  // BRK
  CHECK_EQ(cpu.pc, 0x3000);
  CHECK((cpu.p & 0x04) != 0);
  cpu.step();
  CHECK_EQ(cpu.a, 0x30);  // the pushed flags have B and bit 5 set
  cpu.step();
  cpu.step();
  CHECK_EQ(cpu.pc, 0x2002);  // BRK skips the byte after it
  CHECK_EQ(cpu.p, 0x20);
  cpu.step();
  CHECK_EQ(cpu.pc, 0x1003);
  CHECK_EQ(cpu.s, 0xFD);
  // A hardware interrupt pushes the flags without B.
  cpu.cycles = 0;
  cpu.interrupt(0xFFFA);
  CHECK_EQ(cpu.pc, 0x4000);
  CHECK_EQ(cpu.cycles, 7);
  CHECK_EQ(cpu.ram[0x1FB], 0x20);
}

TEST(cpu_indirect_jump_bug) {
  clear(cpu);
  PUT(cpu, 0x1000, 0x6C, 0xFF, 0x20);
  cpu.ram[0x20FF] = 0x34;
  cpu.ram[0x2000] = 0x12;
  cpu.ram[0x2100] = 0x56;
  cpu.step();
  CHECK_EQ(cpu.pc, 0x1234);
}

// Runs the binary that QSID_6502_TEST names, for example from
// https://github.com/Klaus2m5/6502_65C02_functional_tests. It loads at 0,
// starts at $0400 and ends in a jump to itself: at $3469 if all is well,
// elsewhere at the instruction that failed.
TEST(cpu_functional_test_binary) {
  const char *path = getenv("QSID_6502_TEST");
  FILE *file = path != nullptr ? fopen(path, "rb") : nullptr;
  if (file == nullptr) {
    printf("  note: QSID_6502_TEST is not set to a file, this test is skipped\n");
    return;
  }
  clear(cpu);
  const size_t size = fread(cpu.ram, 1, sizeof(cpu.ram), file);
  fclose(file);
  if (!CHECK_EQ(size, sizeof(cpu.ram))) return;
  cpu.pc = 0x0400;
  for (uint32_t i = 0; i < 100000000; i++) {
    const uint16_t before = cpu.pc;
    cpu.step();
    if (cpu.pc == before || cpu.jammed) break;
  }
  CHECK_EQ(cpu.pc, 0x3469);
}
