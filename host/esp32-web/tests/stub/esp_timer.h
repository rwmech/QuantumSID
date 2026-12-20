/*
 * esp_timer.h
 * Description: the clock of the PC tests, which stands still until a test moves it
 * Status: complete, only what main/midi.cpp and main/util.h use
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

extern int64_t fake_time;
inline int64_t fake_tick = 0;  // or until somebody looks at it
inline int64_t esp_timer_get_time() { return fake_time += fake_tick; }
