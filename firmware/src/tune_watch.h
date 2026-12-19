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

// A tune that unpacks itself keeps its code running without a pause, so its blocks
// cost more than any that follow, for seconds. Being late is harmless then, because
// nothing sounds yet. So blocks count only once a voice has been heard.
//
// What should count is whether the tune's init routine has returned, but the engine
// does not tell. Two kinds of tune are therefore judged wrongly: one that sounds
// before it has finished unpacking counts too early, and one that makes all its
// sound with the volume register never counts. The second can still be stopped by
// hand, as can an init that never ends: late blocks do not hold up the commands.
class TuneWatch {
public:
    constexpr TuneWatch(uint32_t block_us, uint32_t slack_us) : guard_(block_us, slack_us) {}

    // Call after a command that started a tune, also in place of another one.
    void tune_started() {
        heard_ = false;
        guard_.reset();
    }

    // Takes the time one block took, right after that block. True means stop the tune.
    bool too_slow(uint32_t work_us) {
        if (!qsid::engine::busy()) return false;
        for (uint8_t voice = 0; voice < qsid::kSidCount * qsid::kVoicesPerSid; ++voice) {
            heard_ = heard_ || qsid::engine::light(voice) != 0;
        }
        return heard_ && guard_.add(work_us);
    }

private:
    OverloadGuard guard_;
    bool heard_ = false;
};
