/*
 * band_radio.h
 * Description: ESP-NOW for the band, beside the Wi-Fi that runs already. For main boards and units
 * Status: complete, not yet run on hardware
 * Required: band_outbox.h, common/band_protocol.h, ESP-IDF 5.4 (esp_wifi, esp_timer)
 *
 * One task owns the radio: it calls next() all the time, and send() and send_all() too. What
 * ESP-NOW tells from inside the Wi-Fi task is only copied into a queue there.
 *
 *     band_radio::start(band_radio::Role::Unit);
 *     band_radio::Event e;
 *     for (;;) {
 *         if (band_radio::next(e, 10)) { ... }  // a frame, or how a sent one went
 *         ...                                   // what has to be done now and then
 *     }
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "band_protocol.h"

namespace band_radio {

enum class Role : uint8_t {
    Main,  // sends from the address of its hotspot, so that has to be on
    Unit   // sends from its address as a station
};

struct Event {
    enum Kind : uint8_t {
        Frame,  // something came in. Nothing in it is checked but the length
        Sent,   // how the oldest send() went that has not been told yet. Exactly one for each
                // send(), in order, see Outbox::about(). None for send_all()
        Wake    // never leaves next()
    };
    Kind kind;
    bool to_all;   // Frame: it was not only for us
    bool arrived;  // Sent
    uint8_t peer[6];
    uint8_t len;
    int8_t rssi;
    int64_t at;  // esp_timer_get_time() of when it happened
    uint8_t data[band::kMaxFrame];
    uint32_t word;  // inside band_radio.cpp only: which word of the radio a Sent was, from 1
};

struct Figures {
    // send() only. confirmed and failed: what the radio said, also when that came late, for a frame
    // that is in silent already. What it did not take, or never said, is in neither
    uint32_t sent, confirmed, failed;
    uint32_t to_all;
    uint32_t received;
    uint32_t dropped;  // came in while the queue was full
    uint32_t refused;  // no room to send, or the radio did not take it
    uint32_t silent;   // the radio did not say in time how it went
    uint32_t full;     // of refused: the radio had no memory for it just then
};

// After esp_wifi_start(), and with power saving off. Again after stop() is fine.
bool start(Role role);
void stop();  // what waits is lost. From the same task as next()

bool on();    // it started, and was not stopped

bool next(Event &e, uint32_t wait_ms);  // false if nothing came in that time, or after wake()

// Makes next() return at once, for a task that has something for the owner of the radio to send.
// From any task, not from an interrupt, and it never waits. One that comes before next() begins
// to wait counts as well. Many in a row are one.
void wake();

// False if it cannot go out, and then no Sent follows. Otherwise exactly one does.
bool send(const uint8_t to[6], const uint8_t *frame, size_t len);
bool send_all(const uint8_t *frame, size_t len);

// The clock that the main board's hotspot and all its stations share, in microseconds. 0 for a
// unit that is not joined, and before the first beacon. From any task. A unit reads it through
// SharedClock in band_heal.h, which goes on without the network.
uint64_t clock();

Figures figures();  // from any task

}  // namespace band_radio
