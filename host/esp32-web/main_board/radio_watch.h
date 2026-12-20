/*
 * radio_watch.h
 * Description: finds out from the figures of the radio that ESP-NOW does not work any more, and
 *              when it is to be started anew
 * Status: complete, tested on a PC by main_board/tests
 * Required: nothing. No ESP-IDF, so that the PC can test it
 *
 * A message that did not arrive is no reason: then the radio works and the other side is away.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

class RadioWatch {
public:
    static constexpr int64_t kLook = 1000000;   // the figures are compared that often
    static constexpr int kBadLooks = 3;         // in a row
    static constexpr int64_t kEvery = 10000000;  // between two starts

    // All since power-up. tried: handed to the radio. told: it said how it went, good or bad.
    // trouble: it did not take it, or never said. True if it is to be stopped and started now
    bool sick(int64_t now, uint32_t tried, uint32_t told, uint32_t trouble)
    {
        if (now - looked_at_ < kLook) {
            return false;
        }
        looked_at_ = now;
        const uint32_t more = trouble - trouble_;
        const bool bad = told == told_ && more >= 2 && more >= (tried - tried_) / 2;
        tried_ = tried;
        told_ = told;
        trouble_ = trouble;
        bad_ = bad ? bad_ + 1 : 0;
        if (bad_ < kBadLooks || (started_at_ && now - started_at_ < kEvery)) {
            return false;
        }
        bad_ = 0;
        started_at_ = now;
        return true;
    }

private:
    int64_t looked_at_ = 0, started_at_ = 0;
    uint32_t tried_ = 0, told_ = 0, trouble_ = 0;
    int bad_ = 0;
};
