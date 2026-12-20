/*
 * turns.h
 * Description: work that waits for a few workers, and never more than one of them for the same
 *              customer, so that one who takes long does not hold up the others
 * Status: complete, tested on a PC by main_board/tests
 * Required: nothing. No ESP-IDF, so that the PC can test it
 *
 * Nothing in here locks.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

template <typename Work, int kRoom>
class Turns {
public:
    // False if there is no room, or only for another customer: one alone may not take all of it
    bool add(uint32_t who, const Work &work)
    {
        int his = 0;
        for (int i = 0; i < count_; i++) {
            his += item_[i].who == who;
        }
        if (count_ == kRoom || his >= kRoom / 2) {
            return false;
        }
        item_[count_++] = {who, false, work};
        return true;
    }

    // The oldest whose customer is not being served. It keeps its room until done()
    bool next(uint32_t &who, Work &work)
    {
        for (int i = 0; i < count_; i++) {
            if (!item_[i].begun && !served(item_[i].who)) {
                item_[i].begun = true;
                who = item_[i].who;
                work = item_[i].work;
                return true;
            }
        }
        return false;
    }

    // Its work that was begun is the first in the list, because it is taken in this order
    void done(uint32_t who)
    {
        for (int i = 0; i < count_; i++) {
            if (item_[i].who == who) {
                for (count_--; i < count_; i++) {
                    item_[i] = item_[i + 1];
                }
                return;
            }
        }
    }

private:
    struct Item {
        uint32_t who;
        bool begun;
        Work work;
    };

    bool served(uint32_t who) const
    {
        for (int i = 0; i < count_; i++) {
            if (item_[i].begun && item_[i].who == who) {
                return true;
            }
        }
        return false;
    }

    Item item_[kRoom] = {};
    int count_ = 0;
};
