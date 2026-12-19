// board_info.h
// Facts read from the board at run time: flash chip and core 0 stack use.
// Status: complete
// Required libraries: pico-sdk 2.1.1
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace board_info {

// Call once at the top of main(), before core 1 and USB run.
void init();

// The flash chip's JEDEC ID: manufacturer, type and capacity byte, top to bottom.
uint32_t flash_id();

// Size from the capacity byte, or 0 if that byte makes no sense.
uint32_t flash_bytes();

// Core 0 stack never used so far.
uint32_t stack_free_bytes();

}  // namespace board_info
