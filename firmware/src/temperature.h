// temperature.h
// The temperature of the chip, from the sensor in it.
// Status: complete, not yet run on hardware
// Required libraries: pico-sdk 2.1.1 (hardware_adc)
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace temperature {

// Call once on core 0, after the clocks are set.
void init();

// Call often on core 0. Takes a few samples once a second, one in each call, and never
// waits for the converter. GP26 to GP29, the other inputs of the converter, stay free.
void poll();

// In tenths of a degree Celsius, or qsid::kNoTemperature before the first reading and for
// one that makes no sense.
int16_t celsius_x10();

}  // namespace temperature
