// audio_core.h
// Core 1: renders audio, runs commands between blocks, and passes back replies
// and events. Nothing here ever waits for core 0.
// Status: complete
// Required libraries: pico-sdk 2.1.1
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>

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

// Goes up at least once per block time while core 1 is well.
uint32_t heartbeat();

struct Load {                 // in tenths of a percent of the block time
    uint32_t average;         // over the last second
    uint32_t worst;           // over the last second
    uint32_t worst_ever;      // since start
    uint32_t longest_command; // since start, in microseconds
};
Load load();

struct Voices {
    bool active;
    uint8_t levels[3];
};
Voices voices();

uint32_t lost_events();        // MONITOR and EVENT messages with no room in the queue
uint32_t stack_free_bytes();   // never used so far

}  // namespace audio_core
