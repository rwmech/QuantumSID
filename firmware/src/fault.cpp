// fault.cpp
// Fault path, see fault.h. All of it runs from RAM like the rest of the image.
// Status: complete, not yet run on hardware
// Required libraries: pico-sdk 2.1.1 (hardware_watchdog, hardware_sync)
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fault.h"

#include "audio_out.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "hardware/watchdog.h"
#include "pico/platform.h"
#include "status_led.h"

namespace fault {
namespace {

// Watchdog scratch registers 0 to 3 keep their value through a reset and the SDK
// uses only 4 to 7.
constexpr uint32_t kMagic = 0x51534600;  // the low byte carries cause and core
constexpr uint32_t kRedLedMs = 1000;
enum { kNote = 0, kAddress = 1, kCount = 2 };

Report report;

}  // namespace

void init() {
    const uint32_t note = watchdog_hw->scratch[kNote];
    if ((note & 0xffffff00) == kMagic) {
        report.cause = static_cast<Cause>(note & 0xf);
        report.core = static_cast<uint8_t>(note >> 4 & 0xf);
        report.address = watchdog_hw->scratch[kAddress];
    } else if (watchdog_caused_reboot() && watchdog_enable_caused_reboot()) {
        // The second test alone stays true after a reflash through the bootloader.
        report.cause = Cause::watchdog;
    }
    watchdog_hw->scratch[kNote] = 0;
    if (report.cause != Cause::none) {
        report.count = watchdog_hw->scratch[kCount] + 1;
    }
    watchdog_hw->scratch[kCount] = report.count;
}

const Report& last_reset() { return report; }

bool safe_mode() { return report.count >= kMaxBadStarts; }

void healthy() { watchdog_hw->scratch[kCount] = 0; }

const char* name(Cause cause) {
    switch (cause) {
        case Cause::none: return "normal start";
        case Cause::crash: return "crash";
        case Cause::panic: return "panic";
        case Cause::audio_hang: return "audio core hung";
        case Cause::watchdog: return "watchdog";
    }
    return "unknown";
}

void stop(Cause cause, uint32_t address) {
    (void)save_and_disable_interrupts();
    audio_out::kill();
    status_led::show_fault();
    watchdog_hw->scratch[kNote] = kMagic | get_core_num() << 4 | static_cast<uint32_t>(cause);
    watchdog_hw->scratch[kAddress] = address;
    busy_wait_ms(kRedLedMs);  // long enough to see; the running watchdog may cut it short
    watchdog_reboot(0, 0, 1);
    while (true) tight_loop_contents();
}

}  // namespace fault

extern "C" {

[[noreturn]] void qs_panic_from(uint32_t caller) { fault::stop(fault::Cause::panic, caller); }

// The SDK's panic() and hard_assert() end here (PICO_PANIC_FUNCTION). panic() has
// just pushed its own return address, which is the place worth reporting.
void __attribute__((naked)) qs_panic(const char*, ...) {
    __asm volatile(
        "ldr r0, [sp]\n"
        "b qs_panic_from\n");
}

alignas(8) static uint32_t fault_stack[256];
extern uint32_t* const qs_fault_stack_top;  // the assembly below needs the symbol
uint32_t* const qs_fault_stack_top = fault_stack + count_of(fault_stack);

// frame is where the processor stacked r0-r3, r12, lr, pc and psr.
[[noreturn]] void qs_crash(const uint32_t* frame) {
    const uint32_t start = reinterpret_cast<uint32_t>(frame);
    const bool readable = start >= SRAM_BASE && start <= SRAM_END - 32 && (start & 3) == 0;
    fault::stop(fault::Cause::crash, readable ? frame[6] : 0);
}

// Every processor fault arrives here. The stack may be the thing that broke, so
// move to one of our own before calling anything.
void __attribute__((naked)) isr_hardfault() {
    __asm volatile(
        "mrs r0, msp\n"
        "movs r1, #0\n"
        "msr msplim, r1\n"
        "ldr r1, =qs_fault_stack_top\n"
        "ldr r1, [r1]\n"
        "msr msp, r1\n"
        "b qs_crash\n"
        ".ltorg\n");
}
}
