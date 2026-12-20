/*
 * band_ear.h
 * Description: the radio of a unit that works alone: hears which main boards look for units, and
 *              nothing else. Without a task and almost without memory
 * Status: complete, not yet run on hardware
 * Required: band_free.h, ESP-IDF 5.4 (esp_wifi). Not while band_radio.h runs
 *
 * All of it from one task. What ESP-NOW tells from inside the Wi-Fi task is only copied there.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "band_free.h"

namespace band_ear {

bool open();  // after esp_wifi_start(). Again is fine
void close();

void listen(FreeUnit &unit, int64_t now);  // gives it what has come in since the last time
void say(const uint8_t to[6], const uint8_t *frame, size_t len);  // one at a time, see FreeUnit::kEvery

}  // namespace band_ear
