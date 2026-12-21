/*
 * inbox.h
 * Description: what the keyboard plays, on its way to the task of the loops. The task of the
 *              keyboard only ever puts something in here, so a key waits for nothing
 * Status: complete, tested on a PC by main_board/tests/looping_test.cpp
 * Required: conductor.h. No ESP-IDF
 *
 * Both sides are called inside the lock of the Conductor.
 *
 * If it is full, the start of a note is what gets lost, and steps of a knob. A start only gets in
 * while there is room for the end of every note that is in here or down, so an end always fits.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include <algorithm>

#include "conductor.h"

class Inbox : public Conductor::Ear {
public:
    static constexpr int kRoom = 128;
    static constexpr int kSpare = 16;  // of it for what is neither the start of a note nor a step of a knob

    struct Item {
        enum class What : uint8_t { Key, Order, Panic } what;
        uint8_t place;  // in the band, from 1
        uint8_t msg[3];
        knobs::Target order;
        int64_t at;
    };

    void key(int place, const uint8_t msg[3], int64_t at) override
    {
        const uint8_t kind = msg[0] & 0xf0;
        const bool starts = kind == 0x90 && msg[2], ends = kind == 0x80 || (kind == 0x90 && !msg[2]);
        uint8_t &byte = down_[msg[0] & 15][(msg[1] & 127) >> 3];
        const uint8_t bit = static_cast<uint8_t>(1 << (msg[1] & 7));
        const bool was = byte & bit;
        // Pedal and wheels back to where they rest are ends too
        const bool back = (kind == 0xb0 && (msg[1] == 64 || msg[1] == 1) && !msg[2]) || (kind == 0xd0 && !msg[1]) ||
                          (kind == 0xe0 && !msg[1] && msg[2] == 64);
        if (ends && !was) {
            return;  // its start did not get in
        }
        const int keep_free = ends ? 0 : back ? open_ : open_ + starts + kSpare;
        if (kRoom - count_ <= keep_free) {
            dropped_++;
            return;
        }
        if (starts || ends) {
            byte = static_cast<uint8_t>(starts ? byte | bit : byte & ~bit);
            open_ += static_cast<int>(starts) - static_cast<int>(was);
        }
        put({Item::What::Key, static_cast<uint8_t>(place), {msg[0], msg[1], msg[2]}, {}, at});
    }
    void order(knobs::Target what, int place) override { command({Item::What::Order, static_cast<uint8_t>(place), {}, what, 0}); }
    void panic() override { command({Item::What::Panic, 0, {}, {}, 0}); }

    // All there is, the oldest first. to: kRoom of them
    int take(Item *to)
    {
        const int n = count_;
        std::copy(item_, item_ + n, to);
        count_ = 0;
        return n;
    }
    uint32_t dropped() const { return dropped_; }

private:
    void command(const Item &i)
    {
        if (kRoom - count_ > open_) {
            put(i);
        } else {
            dropped_++;
        }
    }
    void put(const Item &i) { item_[count_++] = i; }

    Item item_[kRoom] = {};
    int count_ = 0;
    uint8_t down_[16][16] = {};  // notes whose start got in and whose end is still to come
    int open_ = 0;               // how many
    uint32_t dropped_ = 0;
};
