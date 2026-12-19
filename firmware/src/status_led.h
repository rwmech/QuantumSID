// status_led.h
// The WS2812 on GP16: idle, playing, and error colours.
// Status: complete
// Required libraries: pico-sdk 2.1.1
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace status_led {

void init();

// Call often from core 0; it paces itself to 50 updates a second.
// levels: envelope level of each voice, 0 to 255. active: a tune or keys sound.
void update(bool active, const uint8_t levels[3]);

// Red for this long, over everything else.
void show_error(uint32_t milliseconds);

// Red, green, then blue, one second each, to check the byte order.
void start_colour_test();

// For the fault path: red now, from either core, with interrupts off.
void show_fault();

}  // namespace status_led
