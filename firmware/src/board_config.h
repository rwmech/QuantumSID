// board_config.h
// Pins, clock and fixed settings of the QuantumSID module (Waveshare RP2350-Zero
// or a clone, with a MAX98357A amp).
// Status: complete
// Required libraries: none
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace board {

constexpr uint8_t kVersionMajor = 0;
constexpr uint8_t kVersionMinor = 1;
constexpr uint8_t kVersionPatch = 0;

// The one clock setting. 150 MHz is stock. Up to 300 MHz is accepted if the load
// figures in `status` show it is needed; main.cpp raises the core voltage above 150.
constexpr uint32_t kSysClockHz = 150'000'000;

// The WS2812 on these boards may take its bytes as red, green, blue or as green,
// red, blue. Type `led` on the console: it shows red first. If the LED turns green
// instead, flip this one constant.
constexpr bool kLedOrderIsRgb = true;

constexpr unsigned kPinUartTx = 0;   // to ESP32 pin 16
constexpr unsigned kPinUartRx = 1;   // from ESP32 pin 17
constexpr unsigned kPinBusy = 2;     // high while a tune plays or is paused
constexpr unsigned kPinI2sBclk = 9;  // LRCLK must be the next pin up
constexpr unsigned kPinI2sLrclk = 10;
constexpr unsigned kPinI2sDin = 11;
constexpr unsigned kPinLed = 16;
static_assert(kPinI2sLrclk == kPinI2sBclk + 1, "the PIO program drives both clocks as one pair");

// The amp does not support 11.025, 12, 22.05 or 24 kHz.
constexpr uint32_t kSampleRate = 44'100;
// Output volume after power-up, 0 to 255. 96 was very quiet on the first real
// speaker, 180 was loud enough. At 180 the demo tune peaks 3.4 dB below full scale
// and averages 19 dB below it, and no factory sound clips (measured on a PC). 255 is
// 6 dB louder and clips. The host or `vol` sets it. host/esp32-web/main/settings.h
// has the same number.
constexpr uint8_t kStartVolume = 180;

constexpr uint32_t kBlockFrames = 64;  // 1.45 ms
constexpr uint32_t kBlockCount = 4;    // one playing, three waiting: 5.8 ms at most

}  // namespace board
