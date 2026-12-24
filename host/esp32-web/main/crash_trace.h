/*
 * crash_trace.h
 * Description: keeps where the board was when it crashed or got stuck, over the restart, see
 *              crash_trace.cpp. tools/crash/crash.py turns it into functions and lines
 * Status: complete, not yet run on the boards
 * Required: ESP-IDF 5.4.0, an ESP32-S3 or an ESP32, and -Wl,--wrap=esp_panic_handler in CMakeLists.txt
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "crash_record.h"

namespace crash_trace {

// First thing in app_main(). build is the commit this firmware was built from
void start(const char *build);

// What the start before this one left, or null. Stays the same until the next restart
const CrashRecord *found();

#ifdef QSID_FAULT_TEST
enum class Fault { None, Inside, Stuck };
void test(Fault f);  // what goes wrong in the panic handler at the next crash
#endif

}  // namespace crash_trace

// Called first in a crash, before anything is stored. Does nothing unless a firmware has one of its
// own, as the synth does to stop its sound. Has to be IRAM_ATTR, and may not wait, log or lock
extern "C" void qsid_before_panic();
