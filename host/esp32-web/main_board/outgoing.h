/*
 * outgoing.h
 * Description: what the main board has to send and the radio has not taken yet. Keys go first
 *              and always find room
 * Status: complete, tested on a PC by main_board/tests/outgoing_test.cpp
 * Required: conductor.h. No ESP-IDF, so that the PC can test it
 *
 * The radio sends in the order it gets things, so it is given one message at a time and the
 * rest waits here. To one unit nothing overtakes anything: it drops a message with an older
 * number than the last one, and how they went is told in the order they were sent.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "band_protocol.h"
#include "conductor.h"

// Not safe for two tasks at once
class Outgoing : public Conductor::Radio {
public:
    static constexpr int kForKeys = 2 * Conductor::kPlaces;  // a unit has one message with keys on its way at a time
    static constexpr int kRoom = 48;                         // with these
    struct Item {
        uint8_t to[6];
        bool to_all;
        uint8_t len;
        int64_t key_at;  // a key that came in then is in here, or 0
        uint8_t frame[band::kMaxFrame];
        bool keys() const { return !to_all && frame[3] == band::MSG_MIDI; }
    };

    Outgoing()
    {
        for (int i = 0; i < kRoom; i++) {
            order_[i] = static_cast<uint8_t>(i);
        }
    }

    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override { return add(to, frame, len); }
    void send_all(const uint8_t *frame, size_t len) override { add(nullptr, frame, len); }

    bool take(Item &out)
    {
        if (!count_) {
            return false;
        }
        int n = 0;
        while (n < count_ && !item_[order_[n]].keys()) {
            n++;
        }
        if (n == count_) {
            n = 0;
        } else {  // what that unit was to get before goes with them
            const uint8_t *const to = item_[order_[n]].to;
            n = 0;
            while (item_[order_[n]].to_all || memcmp(item_[order_[n]].to, to, 6) != 0) {
                n++;
            }
        }
        const uint8_t slot = order_[n];
        out = item_[slot];
        count_--;
        memmove(order_ + n, order_ + n + 1, static_cast<size_t>(count_ - n));
        order_[count_] = slot;
        return true;
    }
    int waiting() const { return count_; }

    int forget(const uint8_t to[6]) override
    {
        uint8_t order[kRoom];
        int kept = 0, gone = 0;
        for (int n = 0; n < count_; n++) {
            const Item &i = item_[order_[n]];
            if (i.to_all || memcmp(i.to, to, 6) != 0) {
                order[kept++] = order_[n];
            }
        }
        for (int n = 0; n < count_; n++) {  // their room is free
            const Item &i = item_[order_[n]];
            if (!i.to_all && memcmp(i.to, to, 6) == 0) {
                order[kept + gone++] = order_[n];
            }
        }
        memcpy(order_, order, static_cast<size_t>(count_));
        count_ = kept;
        return gone;
    }
    int waiting_to(const uint8_t to[6]) const
    {
        int n = 0;
        for (int i = 0; i < count_; i++) {
            n += !item_[order_[i]].to_all && memcmp(item_[order_[i]].to, to, 6) == 0;
        }
        return n;
    }

    // Nothing that waits goes out any more. See radio_gone()
    void clear()
    {
        count_ = 0;
        for (int i = 0; i < kRoom; i++) {
            order_[i] = static_cast<uint8_t>(i);
        }
    }

    int64_t key_at = 0;  // the key that is being worked on

private:
    bool add(const uint8_t *to, const uint8_t *frame, size_t len)
    {
        if (len < band::kHeaderSize || len > band::kMaxFrame) {
            return false;
        }
        const bool keys = to && frame[3] == band::MSG_MIDI;
        if (count_ >= (keys ? kRoom : kRoom - kForKeys)) {
            return false;
        }
        Item &i = item_[order_[count_++]];
        i.to_all = !to;
        if (to) {
            memcpy(i.to, to, sizeof i.to);
        }
        i.len = static_cast<uint8_t>(len);
        i.key_at = keys ? key_at : 0;
        memcpy(i.frame, frame, len);
        return true;
    }

    Item item_[kRoom];
    uint8_t order_[kRoom];  // slots of item_: those in use, the oldest first, then the free ones
    int count_ = 0;
};

// The radio was stopped, or could not be started, or has just started after that. Nothing that
// was in the air is told about any more, and what waits here would go out late: a start of a
// note later than it was played is worse than a lost one. So all of it counts as lost, at once
// and for every unit, and the Conductor sends again what it sends again.
inline void radio_gone(Outgoing &out, Conductor &band, int64_t now)
{
    out.clear();
    band.radio_lost(now);
}
