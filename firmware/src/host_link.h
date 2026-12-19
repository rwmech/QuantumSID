// host_link.h
// UART link to the ESP32 (docs/protocol.md): bytes, frames and their counters.
// Status: complete
// Required libraries: pico-sdk 2.1.1
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

#include "audio_core.h"

namespace host_link {

// All for core 0.
void init();

// Turns received bytes into commands for the audio core. Call often.
void poll();

// Queues one message. False means there is no room yet: try again later.
bool send(const audio_core::Message& message);

struct Counters {
    uint32_t baud;         // the true rate
    uint32_t frames;       // good frames received
    uint32_t dropped;      // frames thrown away: too long, bad COBS, bad CRC or cut off
    uint32_t line_errors;  // bytes with framing errors, and breaks
    uint32_t lost_bytes;   // the UART or the ring was full
};
Counters counters();

}  // namespace host_link
