/*
 * band_heal.h
 * Description: what keeps a unit playing while parts of the radio fail: the shared clock goes on
 *              by itself, and ESP-NOW starts again when nothing gets through any more
 * Status: complete, tested on a PC by tests/band_heal_test.cpp
 * Required: nothing. No ESP-IDF, so that the PC can test it. Times are in us
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include <algorithm>

// The clock of the main board's hotspot, which a unit reads only while it is joined. Without the
// connection it goes on with this board's own timer. Two crystals are 40 ppm apart at most, so
// that is 2.4 ms after a minute and 12 ms when it gives up.
class SharedClock {
public:
    static constexpr int64_t kGoesOn = 300000000;
    static constexpr int64_t kJump = 5000;       // further off than this is another clock, or a wrong reading
    static constexpr int64_t kSettle = 300000;   // and it has to stay there this long to be believed
    static constexpr int64_t kOld = 10000000;    // after restart() the driver may still tell the old one

    // raw: what the driver says, 0 for nothing. 0 is also the answer while nobody knows the time
    uint64_t at(uint64_t raw, int64_t now)
    {
        if (raw) {
            read(static_cast<int64_t>(raw) - now, now);
        }
        return known_ && now - read_at_ < kGoesOn && now + offset_ > 0 ? static_cast<uint64_t>(now + offset_) : 0;
    }

    // The main board has started again, and its clock with it. The radio may have seen that first
    void restart(int64_t now)
    {
        if (jumped_ && now - jumped_at_ < kOld) {
            return;
        }
        old_ = known_;
        old_offset_ = offset_;
        old_until_ = now + kOld;
        known_ = doubt_ = false;
    }

private:
    static bool near(int64_t a, int64_t b) { return a - b <= kJump && b - a <= kJump; }

    void read(int64_t offset, int64_t now)
    {
        if (old_ && now < old_until_ && near(offset, old_offset_)) {
            return;
        }
        if (known_ && !near(offset, offset_)) {
            if (!doubt_ || !near(offset, other_)) {
                doubt_ = true;
                doubt_at_ = now;
            }
            other_ = offset;
            if (now - doubt_at_ < kSettle) {
                return;
            }
            jumped_ = true;
            jumped_at_ = now;
        }
        known_ = true;
        doubt_ = false;
        offset_ = offset;
        read_at_ = now;
    }

    bool known_ = false, doubt_ = false, old_ = false;
    int64_t offset_ = 0, read_at_ = 0;
    int64_t other_ = 0, doubt_at_ = 0;
    int64_t old_offset_ = 0, old_until_ = 0;
    bool jumped_ = false;
    int64_t jumped_at_ = 0;
};

// Says when ESP-NOW has to be started again
class RadioHealth {
public:
    static constexpr int64_t kPatience = 5000000;  // nothing gets through for this long
    static constexpr int64_t kEvery = 10000000;    // between two restarts
    static constexpr int64_t kAgain = 1000000;     // after one that failed
    static constexpr uint32_t kMany = 3;           // messages that the radio did not take

    struct In {
        int64_t now;
        bool runs;         // it did start
        bool linked;       // on the hotspot of the main board, whose HERE must come in then
        int64_t heard;     // the last HERE, 0 for never
        uint32_t through;  // messages that came in or were confirmed, ever
        uint32_t stuck;    // that the radio refused or said nothing about, ever
    };

    void start(int64_t now, uint32_t through, uint32_t stuck)
    {
        through_ = through;
        stuck_ = stuck;
        good_ = linked_ = restarted_ = now;
    }

    bool restart(const In &in)
    {
        if (in.through != through_) {
            through_ = in.through;
            stuck_ = in.stuck;
            good_ = in.now;
        }
        linked_ = in.linked ? linked_ : in.now;
        const bool deaf = in.now - std::max(linked_, in.heard) >= kPatience;
        const bool mute = in.stuck - stuck_ >= kMany && in.now - good_ >= kPatience;
        if (in.now - restarted_ < (in.runs ? kEvery : kAgain) || !(deaf || mute || !in.runs)) {
            return false;
        }
        start(in.now, in.through, in.stuck);
        count_++;
        return true;
    }
    uint32_t count() const { return count_; }

private:
    uint32_t through_ = 0, stuck_ = 0;
    int64_t good_ = 0, linked_ = 0, restarted_ = 0;
    uint32_t count_ = 0;
};
