/*
 * status_light.h
 * Description: the RGB light on the board: idle, notes, a beat, looking for the band, errors
 * Status: complete, not yet run on hardware
 * Required: light_mix.h, ESP-IDF 5.4 (esp_driver_rmt)
 *
 * Nothing in here belongs to one kind of unit. Every call only writes down what happened and
 * returns at once, from any task. A task of its own shows it, 50 times a second.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

namespace status_light {

// Dark at once, then idle and dim. First thing in app_main: after a crash the light still shows
// what it had. Without a light on that pin nothing else changes.
void start(int pin);

void brightness(int percent);  // 0 is off, 100 is as bright as it gets. At once
bool on();                     // false at 0, and if the light does not work

// 0 to 255 for what shows as green, blue and amber. Call it again at least twice a second, or
// the light goes back to idle. All 0 is idle too.
void levels(uint8_t green, uint8_t blue, uint8_t amber);
void idle();
void note();              // a short flash
void beat(bool bar);      // a small one, stronger on the first of a bar
void looking(bool yes);   // a slow pulse until it is found
void error(uint32_t ms);  // red for that long, over everything else

}  // namespace status_light
