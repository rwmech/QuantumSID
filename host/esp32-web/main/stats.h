/*
 * stats.h
 * Description: the Stats tab: load, temperature and memory of both boards. What has to be
 *              decided is here, where the PC can test it, and the reading is in stats.cpp
 * Status: complete, tested on a PC by tests/stats_test.cpp, not yet run on the boards
 * Required: common/qsid_protocol.h. Times are in microseconds
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "qsid_protocol.h"

class Json;

// The module is asked for its own figures only while somebody looks at them, and never again
// once it has said that it does not know the question. Firmware from before 2026-12-19 does not.
class ModuleFigures {
public:
    static constexpr int64_t kWatched = 3000000;  // a page asks once a second
    static constexpr int64_t kEvery = 900000;
    static constexpr int64_t kStale = 5000000;

    enum class State : uint8_t { Waiting, TooOld, Known };

    void watch(int64_t now) { watched_until_ = now + kWatched; }
    bool due(int64_t now) const { return !too_old_ && now < watched_until_ && now >= next_; }
    void asked(int64_t now) { next_ = now + kEvery; }
    // It answered with this
    void board(int64_t now, const qsid::Board &b)
    {
        board_ = b;
        stale_at_ = now + kStale;
    }
    // It answered, but not with its figures. No answer at all is not a refusal.
    void refused() { too_old_ = true; }
    void forget() { *this = ModuleFigures(watched_until_); }  // it is gone, the next may be another one

    State state(int64_t now) const
    {
        return too_old_ ? State::TooOld : now < stale_at_ ? State::Known : State::Waiting;
    }
    const qsid::Board &board() const { return board_; }

    ModuleFigures() = default;

private:
    explicit ModuleFigures(int64_t watched_until) : watched_until_(watched_until) {}
    int64_t watched_until_ = 0;
    int64_t next_ = 0;
    int64_t stale_at_ = 0;
    bool too_old_ = false;
    qsid::Board board_ = {};
};

// How busy a core is, from the time that its idle task has had. FreeRTOS counts that in
// microseconds and in 32 bits, which come round after 71 minutes.
class CoreLoad {
public:
    static constexpr int64_t kShortest = 500000;  // or a second page would see the noise of a moment
    static constexpr int64_t kLongest = 5000000;  // nobody has asked for a while, so start afresh

    // Percent, or -1 until there is something to compare with
    int percent(int64_t now, uint32_t idle)
    {
        const int64_t passed = now - at_;
        if (at_ && passed < kShortest) {
            return percent_;
        }
        if (at_ == 0 || passed > kLongest) {
            percent_ = -1;
        } else {
            const int64_t rested = static_cast<uint32_t>(idle - idle_);
            percent_ = rested >= passed ? 0 : static_cast<int>((passed - rested) * 100 / passed);
        }
        at_ = now;
        idle_ = idle;
        return percent_;
    }

private:
    int64_t at_ = 0;
    uint32_t idle_ = 0;
    int percent_ = -1;
};

namespace stats {

void start();
void to_json(Json &j);  // also keeps the module answering for the next seconds

}  // namespace stats
