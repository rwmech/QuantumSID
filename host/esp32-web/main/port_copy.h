/*
 * port_copy.h
 * Description: what the keyboard on the USB port of this board plays, for the main board of the
 *              band when it asks for it with PORT
 * Status: complete, tested on a PC by tests/port_copy_test.cpp
 * Required: common/band_protocol.h. No ESP-IDF, so that the PC can test it. Times are in us
 *
 * One task puts in, the USB task, and one takes out, the task of the radio. Neither waits.
 * The USB task lets go of what it plays here when the use changes, as it owns that.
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
    // A power of two. 128 messages are 0.4 s of fast aftertouch, while the radio task writes to
    // flash, say
    static constexpr int kRoom = 128;

    enum class Next : uint8_t { Nothing, Message, LetGo };

    // USB task: a message as it came in. False if it is not to be played here. learning() is
    // asked only where it decides that: whether the page waits for a knob to map
    template <typename Learning>
    bool heard(const uint8_t *msg, int len, int64_t at, Learning learning)
    {
        const uint8_t use = use_.load(std::memory_order_acquire);
        if (use == band::PORT_KEEP || len < 1 || msg[0] < 0x80 || msg[0] >= 0xf0) {
            return true;  // clock, active sensing and exclusive messages stay here
        }
        const uint8_t m[3] = {msg[0], static_cast<uint8_t>(len > 1 ? msg[1] & 0x7f : 0),
                              static_cast<uint8_t>(len > 2 ? msg[2] & 0x7f : 0)};
        put(m, at);
        // While the page waits for a knob to map, it gets there with 2 as well. An end of a note
        // always does, as the note may have started while it was learning
        const uint8_t kind = msg[0] & 0xf0;
        const bool ends = kind == 0x80 || (kind == 0x90 && (len < 3 || (msg[2] & 0x7f) == 0));
        return use == band::PORT_COPY || ends || learning();
    }
    bool heard(const uint8_t *msg, int len, int64_t at, bool learning)
    {
        return heard(msg, len, at, [learning] { return learning; });
    }

    // USB task: the keyboard is gone, or what it sent was lost. Comes in its place among the rest
    void let_go()
    {
        if (use_.load(std::memory_order_acquire) != band::PORT_KEEP) {
            const uint8_t m[3] = {0, 0, 0};
            put(m, 0);
        }
    }

    // USB task: true once after each change of use, so that it lets go of what it plays here
    bool changed()
    {
        const uint8_t use = use_.load(std::memory_order_acquire);
        if (use == seen_) {
            return false;
        }
        seen_ = use;
        return true;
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
            // What waits is dropped too: had it gone out after the let-go, a note whose end was
            // lost would start again and hang
            out_.store(in_.load(std::memory_order_acquire), std::memory_order_release);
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
        return i.msg[0] ? Next::Message : Next::LetGo;
    }

private:
    struct Item {
        uint8_t msg[3];  // 0 first for a let-go
        int64_t at;
    };
    void put(const uint8_t m[3], int64_t at)
    {
        const uint32_t in = in_.load(std::memory_order_relaxed);
        if (in - out_.load(std::memory_order_acquire) >= kRoom) {
            full_.store(true, std::memory_order_release);  // it was lost, so everything rests
            return;
        }
        Item &i = items_[in % kRoom];
        memcpy(i.msg, m, 3);
        i.at = at;
        in_.store(in + 1, std::memory_order_release);
    }

    Item items_[kRoom] = {};
    std::atomic<uint32_t> in_{0}, out_{0};
    std::atomic<uint8_t> use_{band::PORT_KEEP};
    std::atomic<bool> full_{false};
    uint8_t seen_ = band::PORT_KEEP;  // USB task only
};
