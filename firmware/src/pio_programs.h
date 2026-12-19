// pio_programs.h
// The two PIO programs, assembled by hand because this build has no pioasm.
// Status: complete. tools/check_pio.py assembles the text beside each word,
// compares it with the word and simulates both programs; the build runs it.
// Required libraries: pico-sdk 2.1.1 (hardware_pio)
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Both programs come from Raspberry Pi and keep their own license, quoted above
// each one. The license text is in third_party/pico-sdk/LICENSE.TXT. The line above
// covers the rest of this file.
//
// Instruction layout (RP2350 datasheet, PIO chapter, "Instruction Set"):
//   bits 15:13  opcode: 000 JMP, 011 OUT, 101 MOV, 111 SET
//   bits 12:8   side-set bits from the top, the rest is the delay
//   bits 7:5    JMP condition (001 !X, 010 X--), or OUT/SET/MOV destination
//               (000 PINS, 001 X, 010 Y)
//   bits 4:0    JMP address, OUT bit count, SET value, or MOV operation and source
#pragma once

#include "hardware/pio.h"

// I2S, 16 bits per channel. Two PIO cycles per bit, so 64 cycles per frame.
// Side-set bit 1 is LRCLK and bit 0 is BCLK. One FIFO word is one frame:
// the top half goes out first, as the right channel (LRCLK high), then the bottom
// half as the left (LRCLK low), most significant bit first. LRCLK changes one bit
// early, which is what I2S asks for. The comment in audio_i2s.pio has the halves
// the other way round; the model in check_pio.py shows this order.
//
// From audio_i2s.pio in pico-extras, whose license lines are:
//
// Copyright (c) 2020 Raspberry Pi (Trading) Ltd.
//
// SPDX-License-Identifier: BSD-3-Clause
//
// .program audio_i2s
// .side_set 2
static const uint16_t kI2sInstructions[] = {
    //                                        opcode side delay arg1 arg2
    0x7001,  // 0: out pins, 1     side 2     011    10   000   000  00001
    0x1840,  // 1: jmp x--, 0      side 3     000    11   000   010  00000
    0x6001,  // 2: out pins, 1     side 0     011    00   000   000  00001
    0xe82e,  // 3: set x, 14       side 1     111    01   000   001  01110
    0x6001,  // 4: out pins, 1     side 0     011    00   000   000  00001
    0x0844,  // 5: jmp x--, 4      side 1     000    01   000   010  00100
    0x7001,  // 6: out pins, 1     side 2     011    10   000   000  00001
    0xf82e,  // 7: set x, 14       side 3     111    11   000   001  01110
};
constexpr uint kI2sEntryPoint = 7;  // start on the set, so X is loaded first
constexpr uint kI2sSideSetBits = 2;
constexpr uint kI2sCyclesPerFrame = 64;

static const pio_program_t kI2sProgram = {
    .instructions = kI2sInstructions,
    .length = count_of(kI2sInstructions),
    .origin = -1,
    .pio_version = 0,
    .used_gpio_ranges = 0x0,
};

// WS2812 LED. Ten PIO cycles per bit at 8 MHz gives 800 kbit/s:
// a 0 is high for 3 cycles (375 ns), a 1 is high for 6 cycles (750 ns).
//
// From ws2812.pio in pico-examples, whose license lines are:
//
// Copyright (c) 2020 Raspberry Pi (Trading) Ltd.
//
// SPDX-License-Identifier: BSD-3-Clause
//
// .program ws2812
// .side_set 1
static const uint16_t kWs2812Instructions[] = {
    //                                        opcode side delay arg1 arg2
    0x6321,  // 0: out x, 1        side 0 [3] 011    0    0011  001  00001
    0x1223,  // 1: jmp !x, 3       side 1 [2] 000    1    0010  001  00011
    0x1200,  // 2: jmp 0           side 1 [2] 000    1    0010  000  00000
    0xa242,  // 3: mov y, y        side 0 [2] 101    0    0010  010  00010
};
constexpr uint kWs2812SideSetBits = 1;
constexpr uint kWs2812CyclesPerBit = 10;

static const pio_program_t kWs2812Program = {
    .instructions = kWs2812Instructions,
    .length = count_of(kWs2812Instructions),
    .origin = -1,
    .pio_version = 0,
    .used_gpio_ranges = 0x0,
};
