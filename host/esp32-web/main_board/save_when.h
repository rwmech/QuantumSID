/*
 * save_when.h
 * Description: when what has changed is written to the flash
 * Status: complete, tested on a PC by main_board/tests
 * Required: nothing. No ESP-IDF, so that the PC can test it
 *
 * A fader changes things all the time and would wear out the flash, so they are written when
 * they have rested. Who is in the band cannot wait: the instrument stores it too, and a main board
 * that loses its power in between would not know it. But writing stops both cores for a moment,
 * so while somebody plays that waits as well.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

class SaveWhen {
public:
    static constexpr int64_t kRest = 2000000;

    void start(uint32_t changes, uint32_t urgent) { changes_ = changes, urgent_ = urgent; }

    // Both go up with each change, `changes` also with each urgent one. True if it is to be written now
    bool due(int64_t now, uint32_t changes, uint32_t urgent, bool playing)
    {
        if (changes != changes_) {
            changes_ = changes;
            changed_at_ = now;
            waits_ = true;
        }
        hurry_ = hurry_ || urgent != urgent_;
        urgent_ = urgent;
        const bool rested = now - changed_at_ > kRest;
        const bool at_once = hurry_ && !playing && now - written_at_ >= kRest;
        if (!waits_ || !(rested || at_once)) {
            return false;
        }
        waits_ = hurry_ = false;
        written_at_ = now;
        return true;
    }

private:
    uint32_t changes_ = 0, urgent_ = 0;
    int64_t changed_at_ = 0, written_at_ = -kRest;
    bool waits_ = false, hurry_ = false;
};
