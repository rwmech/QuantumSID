// fault.cpp
// Fault path, see fault.h. fault_handlers.cpp has the processor's entry points.
// firmware/tests runs this file on a PC with stand-ins for the hardware.
// Status: complete, not yet run on hardware
// Required libraries: pico-sdk 2.1.1 (hardware_watchdog, hardware_sync)
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include "fault.h"

#include <atomic>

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
constexpr uint32_t kRedRepeatMs = 20;
enum { kNote = 0, kAddress = 1, kCount = 2 };

Report report;
std::atomic<bool> claimed{false};  // one core has taken the note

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
        case Cause::stack_overflow: return "stack overflow";
    }
    return "unknown";
}

bool stopping() { return claimed.load(std::memory_order_acquire); }

void wait_for_reset() {
    (void)save_and_disable_interrupts();
    while (true) tight_loop_contents();  // stop() or the unfed watchdog ends this
}

void stop(Cause cause, uint32_t address) {
    (void)save_and_disable_interrupts();
    if (claimed.exchange(true, std::memory_order_acq_rel)) wait_for_reset();
    // The note comes first: the steps after it may fail too.
    watchdog_hw->scratch[kAddress] = address;
    watchdog_hw->scratch[kNote] = kMagic | get_core_num() << 4 | static_cast<uint32_t>(cause);
    audio_out::kill();
    // Long enough to see. Repeated, because core 0 may be sending a colour right now.
    for (uint32_t ms = 0; ms < kRedLedMs; ms += kRedRepeatMs) {
        status_led::show_fault();
        busy_wait_ms(kRedRepeatMs);
    }
    watchdog_reboot(0, 0, 1);
    while (true) tight_loop_contents();
}

}  // namespace fault
