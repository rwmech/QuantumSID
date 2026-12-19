// board.h
// The few SDK calls that fault.cpp makes, played by test_firmware.cpp.
// Status: complete for firmware/tests
// Required libraries: none
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

using uint = unsigned int;

struct WatchdogRegisters {
    uint32_t scratch[8];
};
extern WatchdogRegisters fake_watchdog;
#define watchdog_hw (&fake_watchdog)

uint32_t save_and_disable_interrupts();
uint get_core_num();
void busy_wait_ms(uint32_t milliseconds);
bool watchdog_caused_reboot();
bool watchdog_enable_caused_reboot();
void watchdog_reboot(uint32_t pc, uint32_t sp, uint32_t delay_ms);
void tight_loop_contents();
