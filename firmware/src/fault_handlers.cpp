// fault_handlers.cpp
// Where the processor and the SDK arrive when something has broken. Both ways
// lead to fault::stop().
// Status: complete, not yet run on hardware
// Required libraries: pico-sdk 2.1.1
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cstdint>

#include "fault.h"
#include "hardware/regs/addressmap.h"
#include "hardware/structs/m33.h"
#include "pico/platform.h"

extern "C" {

[[noreturn]] void qs_panic_from(uint32_t caller) { fault::stop(fault::Cause::panic, caller); }

// The SDK's panic() and hard_assert() end here (PICO_PANIC_FUNCTION). panic() has
// just pushed its own return address, which is the place worth reporting.
void __attribute__((naked)) qs_panic(const char*, ...) {
    __asm volatile(
        "ldr r0, [sp]\n"
        "b qs_panic_from\n");
}

// One stack for each core, because both may fail at once. The assembly below
// relies on the size of 1 KB.
extern uint32_t qs_fault_stacks[2][256];
alignas(8) uint32_t qs_fault_stacks[2][256];

// frame is where the processor stacked r0-r3, r12, lr, pc and psr.
[[noreturn]] void qs_crash(const uint32_t* frame) {
    // At the stack guard the processor does not store a frame, so whatever is in
    // that place is not an address.
    if (m33_hw->cfsr & M33_CFSR_UFSR_STKOF_BITS) fault::stop(fault::Cause::stack_overflow, 0);
    const uint32_t start = reinterpret_cast<uint32_t>(frame);
    const bool readable = start >= SRAM_BASE && start <= SRAM_END - 32 && (start & 3) == 0;
    fault::stop(fault::Cause::crash, readable ? frame[6] : 0);
}

// Every processor fault arrives here. The stack may be the thing that broke, so
// move to one of our own before calling anything. 0xd0000000 is SIO CPUID, which
// reads as the number of this core.
void __attribute__((naked)) isr_hardfault() {
    __asm volatile(
        "mrs r0, msp\n"
        "movs r1, #0\n"
        "msr msplim, r1\n"
        "ldr r1, =0xd0000000\n"
        "ldr r1, [r1]\n"
        "adds r1, #1\n"
        "lsls r1, r1, #10\n"
        "ldr r2, =qs_fault_stacks\n"
        "add r2, r1\n"
        "msr msp, r2\n"
        "b qs_crash\n"
        ".ltorg\n");
}
}

void fault::break_here(Breakage how) {
    switch (how) {
        case Breakage::none: return;
        case Breakage::crash: __asm volatile("udf #0"); return;
        case Breakage::hang: while (true) tight_loop_contents();
        case Breakage::stack: __asm volatile("1: push {r0-r3}\n b 1b");
    }
}
