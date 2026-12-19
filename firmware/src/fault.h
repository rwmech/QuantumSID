// fault.h
// What happens when something goes wrong: silence, a red LED, a note of the cause
// that survives the reset, and a restart.
// Status: complete
// Required libraries: pico-sdk 2.1.1
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace fault {

enum class Cause : uint8_t {
    none = 0,       // power-up, reset button or reflash
    crash = 1,      // processor fault, address is the instruction
    panic = 2,      // the SDK or our code gave up, address is the caller
    audio_hang = 3, // core 1 stopped answering
    watchdog = 4,   // core 0 stopped feeding the watchdog
    stack_overflow = 5,  // processor fault at the stack guard, no address
};

struct Report {
    Cause cause;
    uint8_t core;
    uint32_t address;  // 0 if it is not known
    uint32_t count;  // resets in a row, cleared by healthy()
};

// Call once at start, before anything that can fail. Reads the last run's note.
void init();
const Report& last_reset();
const char* name(Cause cause);

// After this many bad starts in a row the sound engine stays off, so that the USB
// console and its `boot` command can always be reached.
constexpr uint32_t kMaxBadStarts = 3;
bool safe_mode();

// Call when the firmware has run well for a while.
void healthy();

// Silences the output, notes the cause and resets. Either core, any context. Only
// the first call counts: a core that comes second, because the first one's crash
// looks like a hang to it, leaves the note alone and waits for the reset.
[[noreturn]] void stop(Cause cause, uint32_t address);

// True once either core is in stop(). Core 0 must then call wait_for_reset()
// instead of feeding the watchdog or driving the LED.
bool stopping();
[[noreturn]] void wait_for_reset();

// Breaks the core that calls it on purpose, to see all of this work.
enum class Breakage : uint8_t { none, crash, hang, stack };
void break_here(Breakage how);

}  // namespace fault
