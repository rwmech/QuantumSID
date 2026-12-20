/*
 * band_outbox.h
 * Description: what waits to go out over ESP-NOW. One message is in the air at a time, and the
 *              next one goes once the radio has said how that one went
 * Status: complete, tested on a PC by tests/radio_test.cpp
 * Required: common/band_protocol.h. No ESP-IDF, so that the PC can test it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "band_protocol.h"

namespace band_radio {

constexpr uint8_t kEverybody[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

// Not safe for two tasks at once
class Outbox {
public:
    static constexpr int kRoom = 40;  // 4 for each of 8 units, and some for all
    // The radio always says how it went, says ESP-IDF. Should it not, nothing else would ever
    // go out, so after this long it counts as lost.
    static constexpr int64_t kOverdueUs = 100000;

    struct Item {
        uint8_t to[6];
        uint8_t len;
        uint8_t frame[band::kMaxFrame];
        bool to_all() const { return memcmp(to, kEverybody, 6) == 0; }
    };

    // False if there is no room, or the length is wrong
    bool add(const uint8_t to[6], const uint8_t *frame, size_t len)
    {
        if (count_ >= kRoom || len == 0 || len > band::kMaxFrame) {
            return false;
        }
        Item &i = item_[(first_ + count_++) % kRoom];
        memcpy(i.to, to, 6);
        i.len = static_cast<uint8_t>(len);
        memcpy(i.frame, frame, len);
        return true;
    }

    // The one to give to the radio now, or null
    const Item *take(int64_t now)
    {
        if (flying_ || count_ == 0) {
            return nullptr;
        }
        flying_ = true;
        since_ = now;
        return &item_[first_];
    }

    bool flying() const { return flying_; }
    const Item &current() const { return item_[first_]; }
    bool overdue(int64_t now) const { return flying_ && now - since_ >= kOverdueUs; }

    // Whether what the radio says is about the one in the air. It is not if that one was given
    // up and the word about it came after all.
    bool about(const uint8_t to[6]) const { return flying_ && memcmp(item_[first_].to, to, 6) == 0; }

    void done()  // whatever became of it
    {
        if (flying_) {
            flying_ = false;
            first_ = (first_ + 1) % kRoom;
            count_--;
        }
    }

    int waiting() const { return count_ - flying_; }
    void clear()
    {
        count_ = 0;
        flying_ = false;
    }

private:
    Item item_[kRoom];
    int first_ = 0, count_ = 0;
    bool flying_ = false;
    int64_t since_ = 0;
};

// Whom the radio knows. ESP-NOW has room for 20 in all. Anybody can send us something that we
// answer, so the one that was not spoken to for the longest time makes room.
class Peers {
public:
    static constexpr int kRoom = 16;

    // True if it is known. If not it is now, and `gone` is the one that had to go for it.
    bool use(const uint8_t to[6], uint8_t gone[6], bool &full)
    {
        int at = 0;
        full = false;
        while (at < count_ && memcmp(peer_[at], to, 6) != 0) {
            at++;
        }
        const bool known = at < count_;
        if (!known && count_ == kRoom) {
            full = true;
            at = kRoom - 1;
            memcpy(gone, peer_[at], 6);
        } else if (!known) {
            count_++;
        }
        memmove(peer_[1], peer_[0], static_cast<size_t>(at) * 6);
        memcpy(peer_[0], to, 6);
        return known;
    }
    void forget(const uint8_t who[6])
    {
        for (int i = 0; i < count_; i++) {
            if (memcmp(peer_[i], who, 6) == 0) {
                memmove(peer_[i], peer_[i + 1], static_cast<size_t>(count_ - i - 1) * 6);
                count_--;
                return;
            }
        }
    }
    void clear() { count_ = 0; }

private:
    uint8_t peer_[kRoom][6];  // the one used last comes first
    int count_ = 0;
};

}  // namespace band_radio
