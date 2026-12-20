/*
 * packets.h
 * Description: MIDI messages in and out of the 4-byte packets of USB MIDI 1.0, and the answer to
 *              the question who the gear is
 * Status: complete, tested on a PC by tests/port_test.cpp
 * Required: port.h for Message. No ESP-IDF in here
 *
 * Universal Serial Bus Device Class Definition for MIDI Devices, release 1.0, chapter 4:
 * https://www.usb.org/sites/default/files/midi10.pdf
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "port.h"

namespace packets {

// Returns the bytes written, 4 or 8. Both halves of a question stay together
int pack(const Message &m, uint8_t out[8]);

// What comes in, from every cable. One object for each device
class Reader {
public:
    class Out {
    public:
        virtual void message(const uint8_t *data, int length) = 0;  // whole, with its status byte
        virtual void identity(const uint8_t *data, int length) = 0;  // answer() is true for it
    };
    void read(const uint8_t *packets, int length, Out &out);
    void reset() { length_ = 0; }

private:
    static constexpr int kMost = 17;  // the longest answer
    uint8_t exclusive_[kMost] = {};
    int length_ = 0;  // 0: none has begun. More than kMost: too long, its rest is skipped
    uint8_t cable_ = 0;
};

// F0 7E device 06 02 maker ... F7. With 01 in place of 02 it is the question itself, that came
// back through a cable
bool is_answer(const uint8_t *data, int length);
bool is_question(const uint8_t *data, int length);

}  // namespace packets
