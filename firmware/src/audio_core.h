// audio_core.h
// Core 1: renders audio, runs commands between blocks, and passes back replies
// and events. Nothing here ever waits for core 0.
// Status: complete
// Required libraries: pico-sdk 2.1.1, common/, engine/
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>

#include "board_config.h"
#include "qsid_protocol.h"

namespace audio_core {

// Who sent a command, so that its reply goes back there.
enum class Port : uint8_t { uart, console };

struct Message {
    Port port;
    uint8_t type;
    uint8_t seq;
    uint8_t length;
    uint8_t payload[qsid::kMaxPayload];
};

// All of these are for core 0.
void launch(bool chirp);

Message* command_slot();  // nullptr while the queue is full
void send_command();      // hands over the slot that was filled

const Message* reply();  // nullptr when there is none
void reply_done();

void set_tone(bool on);
bool tone_on();
void mute();  // fades the output out for good, before a reset

// 0 until the engine has started, then goes up with every block.
uint32_t heartbeat();

// For STATUS: the link's count of dropped frames, which lives on core 0.
void set_dropped_frames(uint32_t count);

// Time spent in the engine, in microseconds, since start or clear_timing().
constexpr uint32_t kBlockUs = board::kBlockFrames * 1'000'000 / board::kSampleRate;
struct Timing {
    uint32_t average_x10;  // tenths of a microsecond
    uint32_t worst;
    uint32_t count;
};
Timing render_timing();              // engine::render(), per block
Timing command_timing();             // engine::command(), per command
uint8_t worst_command();             // the type that took the longest
void clear_timing();
uint32_t engine_start_ms();          // how long engine::init() took
uint32_t load_permille();            // all work per block over the last second
uint32_t stack_free_bytes();         // never used so far

}  // namespace audio_core
