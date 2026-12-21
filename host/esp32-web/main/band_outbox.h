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
    // Of so many frames given to the radio it knows whom they were for, to know a late word.
    // 32 are 3.2 s of a radio that says nothing.
    static constexpr uint32_t kRemembered = 32;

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

    // The radio has taken the one in the air (esp_now_send() said ESP_OK)
    void took()
    {
        if (flying_ && !took_) {
            took_ = true;
            air_ = ++taken_;
            memcpy(to_[air_ % kRemembered], item_[first_].to, 6);
        }
    }

    // Whether word n from the radio, which came from `to`, is about the one in the air.
    //
    // The rule: ESP-IDF says how each frame went that esp_now_send() took, exactly once and in
    // the order it took them. sent() in band_radio.cpp numbers what it says, 1 for the first
    // after start(), and took() numbers the frames the same way. So a word that comes after the
    // frame it is about was given up as overdue is older than the one in the air, and is left
    // out instead of being taken as the word about the next one to the same peer. Out of
    // next() comes exactly one Sent for each frame to one peer, in the order of send(), and
    // only one of them is in the air at a time. main_board/stage.cpp counts on that.
    //
    // Should the radio ever skip words, against what ESP-IDF says, the numbers are behind from
    // then on, by as many as it skipped. That heals by itself:
    // - a word from another peer than the one its number says, from the peer in the air, is
    //   about the one in the air, and the count starts again from there
    // - on one peer only, as on a unit: the one in the air goes overdue, and the only word heard
    //   meanwhile came from that peer and was k frames late. After one skip (k is 1) that word
    //   was the one about the frame in the air, and the count moves by 1 at once. A word k late
    //   for k of 2 or more moves it only when the frame before it went the same way, see done().
    //   So a run of k skips costs k + 1 frames that wait 100 ms, k + 2 from 2 on. Also for k of
    //   kRemembered and more, when nobody knows any more whom the word was for.
    // The guess is wrong if the radio was really that slow: with two frames in a row for k of 1,
    // and for more with k + 1 frames in a row and then one more whose word is just as late. Then
    // the count is ahead, and each word lands a
    // frame after its own while frames follow back to back. After the first pause the word
    // about the next frame is one about a frame that comes after the one in the air, and the
    // count starts again from there.
    bool about(uint32_t n, const uint8_t to[6])
    {
        const uint32_t at = n + skew_;
        const bool air = flying_ && took_;
        const bool from_air = air && memcmp(item_[first_].to, to, 6) == 0;
        if (from_air && at == air_) {
            // Without this, done() would take a late word heard before for a skip. Two tests see
            // that: radio_leaves_out_a_late_word_to_the_same_peer and
            // radio_puts_right_a_wrong_guess_about_a_skip
            landed_ = true;
            return true;
        }
        const uint32_t older = taken_ - at;  // 0 is the last one it took
        if (older < kRemembered && memcmp(to_[at % kRemembered], to, 6) == 0) {
            if (from_air) {
                late_++;
                lag_ = older;
            } else if (air) {
                others_++;  // about a frame to another peer, given up
            }
            return false;  // late: that one was given up
        }
        if (older < UINT32_MAX / 2 && older >= kRemembered) {
            // So late that it is not known whom it was for. From the peer in the air it counts as
            // late all the same, so that a run of kRemembered skips or more heals as well, by the
            // rule for k of 2 or more in done(). Else every word would be given up as this late,
            // for ever: the review of d14251f
            if (from_air) {
                late_++;
                lag_ = older;
            } else if (air) {
                others_++;
            }
            return false;
        }
        if (air) {
            others_++;
        }
        if (from_air) {
            skew_ = air_ - n;
            // others_ is counted just above, so done() would not guess after this one anyway,
            // and no test can see this line go. It stays so that done() never depends on that.
            landed_ = true;
            return true;
        }
        return false;
    }

    void done()  // whatever became of it
    {
        if (flying_) {
            // One word only, from the peer in the air and late by lag_: see about()
            const uint32_t lag = took_ && !landed_ && late_ == 1 && others_ == 0 ? lag_ : 0;
            if (lag != 0 && (lag == 1 || lag == suspect_)) {
                skew_ += lag;  // the radio skipped words
                suspect_ = 0;
            } else {
                suspect_ = lag;
            }
            flying_ = false;
            took_ = false;
            landed_ = false;
            late_ = others_ = 0;
            first_ = (first_ + 1) % kRoom;
            count_--;
        }
    }

    int waiting() const { return count_ - flying_; }
    void clear()
    {
        count_ = 0;
        flying_ = false;
        took_ = false;
        landed_ = false;
        late_ = others_ = 0;
        suspect_ = 0;
        taken_ = 0;
        skew_ = 0;
        memset(to_, 0, sizeof to_);
    }

private:
    Item item_[kRoom];
    int first_ = 0, count_ = 0;
    bool flying_ = false, took_ = false, landed_ = false;
    // Words heard while the one in the air was there: late ones from its peer, the last of
    // them so many frames late, and all others
    int late_ = 0, others_ = 0;
    uint32_t lag_ = 0;
    uint32_t suspect_ = 0;  // the frame before went as after a run of so many skips, 0 for not
    int64_t since_ = 0;
    uint32_t taken_ = 0, air_ = 0;  // how many the radio took since clear(), and which one is in the air
    uint32_t skew_ = 0;             // added to the number of a word, if the radio ever skipped one
    uint8_t to_[kRemembered][6] = {};  // whom frame n went to, at n % kRemembered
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
