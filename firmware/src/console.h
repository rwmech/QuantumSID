// console.h
// Text commands over USB serial, for bring-up without the ESP32.
// Status: complete
// Required libraries: pico-sdk 2.1.1 with TinyUSB
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "audio_core.h"

namespace console {

// All for core 0.
void init();

// Reads typed characters, runs finished lines, and sends waiting text. Never blocks.
void poll();

// Shows the audio core's answer to a command typed here.
void show_reply(const audio_core::Message& message);

// Tells that the module would not take a tune which the host has sent, and why.
void show_refused_file(qsid::FileFault fault);

// Tells of a module event that matters to whoever is at the terminal.
void show_event(uint8_t code);

}  // namespace console
