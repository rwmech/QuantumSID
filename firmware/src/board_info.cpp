// board_info.cpp
// Reads the flash chip's ID and measures core 0's stack, see board_info.h.
// Status: complete, first run on hardware 2026-12-19
// Required libraries: pico-sdk 2.1.1 (hardware_flash, hardware_sync)
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include "board_info.h"

#include "hardware/flash.h"
#include "hardware/sync.h"

extern "C" {
extern uint32_t __StackBottom;  // from the linker script
extern uint32_t __StackTop;
}

namespace board_info {
namespace {

constexpr uint32_t kPaint = 0xa5a5a5a5;
constexpr uint8_t kReadJedecId = 0x9f;

uint32_t id;

}  // namespace

void init() {
    // Paint the unused part of the stack, staying clear of the part in use now.
    const uint32_t* const in_use = static_cast<uint32_t*>(__builtin_frame_address(0)) - 32;
    for (volatile uint32_t* p = &__StackBottom; p < in_use; ++p) *p = kPaint;

    const uint8_t request[4] = {kReadJedecId};
    uint8_t answer[4] = {};
    const uint32_t interrupts = save_and_disable_interrupts();
    flash_do_cmd(request, answer, sizeof request);
    restore_interrupts(interrupts);
    id = uint32_t{answer[1]} << 16 | uint32_t{answer[2]} << 8 | answer[3];
}

uint32_t flash_id() { return id; }

uint32_t flash_bytes() {
    const uint32_t capacity = id & 0xff;  // a power of two: 0x15 is 2 MB, 0x16 is 4 MB
    return capacity >= 0x10 && capacity <= 0x18 ? 1u << capacity : 0;
}

StackUse stack_use() {
    const uint32_t* p = &__StackBottom;
    while (p < &__StackTop && *p == kPaint) ++p;
    return {static_cast<uint32_t>(&__StackTop - p) * sizeof(uint32_t),
            static_cast<uint32_t>(&__StackTop - &__StackBottom) * sizeof(uint32_t)};
}

}  // namespace board_info
