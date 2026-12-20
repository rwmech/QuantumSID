/*
 * link.h
 * Description: UART link to the sound module, protocol 1 (docs/protocol.md)
 * Status: complete, first run against a module 2026-12-19
 * Required: ESP-IDF 5.4 (esp_driver_uart), common/ frame codec
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "stats.h"
#include "util.h"

namespace modlink {

// Results of command(). 0 and up are the module's own codes.
constexpr int kOk = 0;
constexpr int kRejected = 5;
constexpr int kTimeout = -1;
constexpr int kOffline = -2;
constexpr int kBadReply = -3;
constexpr int kMismatch = -4;  // the module's firmware speaks another version

struct Module {
    bool connected;
    bool matches;    // same protocol and blob sizes as this firmware
    bool sound_off;  // it failed to start three times and waits for its power to be cut
    uint8_t protocol, major, minor, patch;
    uint8_t sids, slots, parts;
    uint32_t max_tune, flash;
};

struct Status {
    uint8_t state;  // 0 idle, 1 tune, 2 paused, 3 keyboard
    uint8_t song, songs, chip;
    uint32_t ms;
    uint8_t cpu;
    uint32_t underruns, dropped;
    uint32_t serial;  // goes up with every answer
};

struct Stats {
    uint32_t bad_frames, timeouts, restarts;
    uint32_t worst_us;  // longest time from a key arriving to its last bit on the wire
};

void start();

// A key must not wait, and is left out if 60 others are in front of it. What comes from a
// page can wait, and then never has more than a few notes in front of a key. Must is for what
// follows a PANIC: wherever that still fits, this does too.
enum class Hurry : uint8_t { Key, CanWait, Must };

// Notes and controllers. No reply, never waits for one. Safe from any task. False if the line was
// too busy for it. CanWait never gives that, it waits for its turn instead.
bool midi(uint8_t status, uint8_t data1, uint8_t data2, int64_t t0, Hurry hurry = Hurry::Key);
void panic();

// Sends one command and waits for its ACK. Tries three times, 200 ms each.
int command(uint8_t type, const void *payload, size_t len);

// Asks for a STATUS soon, after something that changes it.
void poll_now();

void want_monitor(bool on);  // register view, on while a page is open
bool take_monitor(uint8_t out[29]);  // sid, 25 registers, 3 envelopes. False if nothing new

// What the module says about its own chip. Each call keeps it being asked for the next few seconds.
ModuleFigures::State figures(qsid::Board &out);

bool ready();  // connected, matching and with its sound on
Module module();
Status status();
Stats stats();
const char *result_text(int result);

}  // namespace modlink
