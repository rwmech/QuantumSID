/*
 * port_copy.h
 * Description: what the keyboard on the USB port of this board plays, for the main board of the
 *              band when it asks for it with PORT
 * Status: complete, tested on a PC by tests/port_copy_test.cpp
 * Required: common/band_protocol.h. No ESP-IDF, so that the PC can test it. Times are in us
 *
 * One task puts in, the USB task, and one takes out, the task of the radio. Neither waits.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>
#include <string.h>

#include <atomic>

#include "band_protocol.h"

class PortCopy {
public:
    static constexpr int kRoom = 64;  // a power of two

    enum class Next : uint8_t { Nothing, Message, LetGo };

    // USB task: a message as it came in. False if it is not to be played here
    bool heard(const uint8_t *msg, int len, int64_t at, bool learning)
    {
        const uint8_t use = use_.load(std::memory_order_acquire);
        if (use == band::PORT_KEEP || len < 1 || msg[0] < 0x80 || msg[0] >= 0xf0) {
            return true;  // clock, active sensing and exclusive messages stay here
        }
        const uint32_t in = in_.load(std::memory_order_relaxed);
        if (in - out_.load(std::memory_order_acquire) >= kRoom) {
            full_.store(true, std::memory_order_release);  // it was lost, so everything rests
        } else {
            Item &i = items_[in % kRoom];
            i.msg[0] = msg[0];
            i.msg[1] = len > 1 ? msg[1] & 0x7f : 0;
            i.msg[2] = len > 2 ? msg[2] & 0x7f : 0;
            i.at = at;
            in_.store(in + 1, std::memory_order_release);
        }
        // While the page waits for a knob to map, it gets there with 2 as well. An end of a note
        // always does, as the note may have started while it was learning
        const uint8_t kind = msg[0] & 0xf0;
        const bool ends = kind == 0x80 || (kind == 0x90 && (len < 3 || (msg[2] & 0x7f) == 0));
        return use == band::PORT_COPY || learning || ends;
    }

    // Radio task. What waits from before is dropped: BandUnit lets go of it
    void use(uint8_t use)
    {
        if (use == use_.load(std::memory_order_relaxed)) {
            return;
        }
        use_.store(use, std::memory_order_release);
        out_.store(in_.load(std::memory_order_acquire), std::memory_order_release);
        full_.store(false, std::memory_order_relaxed);
    }
    uint8_t use() const { return use_.load(std::memory_order_relaxed); }

    // Radio task: the oldest first
    Next next(uint8_t msg[3], int64_t &at)
    {
        if (full_.exchange(false, std::memory_order_acq_rel)) {
            return Next::LetGo;
        }
        const uint32_t out = out_.load(std::memory_order_relaxed);
        if (out == in_.load(std::memory_order_acquire)) {
            return Next::Nothing;
        }
        const Item &i = items_[out % kRoom];
        memcpy(msg, i.msg, 3);
        at = i.at;
        out_.store(out + 1, std::memory_order_release);
        return Next::Message;
    }

private:
    struct Item {
        uint8_t msg[3];
        int64_t at;
    };
    Item items_[kRoom] = {};
    std::atomic<uint32_t> in_{0}, out_{0};
    std::atomic<uint8_t> use_{band::PORT_KEEP};
    std::atomic<bool> full_{false};
};
