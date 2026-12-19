// tune_watch.h
// Decides when a tune has to be stopped because it renders slower than real time.
// Status: complete, tested in firmware/tests
// Required libraries: engine/
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

#include "engine.h"
#include "overload_guard.h"

// A tune that plays is stopped after a second without catching up, because all that
// anyone hears by then is gaps.
//
// Until the tune's init routine has returned, being late only makes the wait longer.
// A tune that unpacks itself keeps its code running without a pause then, so its
// blocks cost more than most that follow. It gets 20 seconds: enough to write all
// 64 KB of the C64's memory at 150 cycles a byte, which takes 10 s there, on a board
// that runs at half speed. Some tunes, mostly RSID, play from inside init and never
// return. If one is too slow it stutters for those 20 seconds and is then stopped.
//
// Late blocks hold up neither the commands nor the other core, so STOP, the host
// link and the console work all the while.
class TuneWatch {
public:
    static constexpr uint32_t kInitLimitUs = 20'000'000;
    static constexpr uint32_t kPlayLimitUs = 1'000'000;

    constexpr TuneWatch(uint32_t block_us, uint32_t slack_us) : guard_(block_us, slack_us) {}

    // Call after a command that started a tune, also in place of another one.
    void tune_started() {
        init_done_ = false;
        guard_.reset();
    }

    // Takes the time one block took, right after that block, on the core that renders.
    // True means stop the tune.
    bool too_slow(uint32_t work_us) {
        if (!qsid::engine::busy()) return false;
        if (!init_done_ && qsid::engine::tune_init_done()) {
            init_done_ = true;
            guard_.reset();  // what init was late by does not count against the music
        }
        return guard_.add(work_us, init_done_ ? kPlayLimitUs : kInitLimitUs);
    }

private:
    OverloadGuard guard_;
    bool init_done_ = false;
};
