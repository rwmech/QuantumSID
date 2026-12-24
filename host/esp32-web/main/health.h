/*
 * health.h
 * Description: why this board started the last time, and what a crash before that left, for /api/stats
 *              of every firmware here
 * Status: complete, not yet run on the boards
 * Required: ESP-IDF 5.4.0, crash_trace.h, text.h, and chip_sensor.h on an ESP32-S3
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

class Json;

namespace health {

// Into the object that is open: restart, reset, sensor and trace, see tools/crash/README.md
void json(Json &j);

}  // namespace health
