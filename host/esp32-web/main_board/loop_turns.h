/*
 * loop_turns.h
 * Description: tells what somebody has turned at an instrument from what the loop of that track has
 *              turned there itself, by a knob, pedal, wheel, pressure or program that is in it
 * Status: complete
 * Required: conductor.h. No ESP-IDF, so that the PC can test it
 *
 * An instrument only says that a setting has another value now, and its map of knobs is its own. So
 * nobody here knows which controller moves what. But a loop sends the same again each round. Once a
 * pattern has gone round from its start to its end and a setting has stayed as it was, nothing in
 * that pattern moves the setting from there. If it moves after that, somebody has turned it. The
 * Conductor decides with that when a CHANGED comes, see Conductor::by_loop().
 *
 * One for each track. All of it under the lock of the loops.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include <algorithm>

#include "band_looper.h"
#include "conductor.h"

class LoopTurns {
public:
    // What a controller has moved is told within this time. Paced by the instrument and the radio
    static constexpr int64_t kAnswerUs = 1000000;

    // A controller goes out. slot: of the pattern it is in, -1 if it is in none: a pedal that is let
    // go because the pattern is cut off
    void sent(int slot, int64_t now)
    {
        if (slot < 0) {
            beside_until_ = now + kAnswerUs;
            return;
        }
        live_ = static_cast<uint16_t>(live_ | 1u << slot);
        slot_[slot].sent_at = now;
    }

    // After each run of the track. slot, changed: of the pattern that plays, or slot -1
    void played(const band::Part &part, int slot, uint32_t changed, int64_t length, int64_t now)
    {
        const bool whole = part.jumps() == jumps_ && !part.is_silent();
        const int64_t before = tick_;
        jumps_ = part.jumps();
        tick_ = part.tick();
        if (slot < 0 || length <= 0) {
            ends(part.change_at(), now);
            round_.slot = -1;
            return;
        }
        Slot &s = slot_[slot];
        round_.whole = round_.whole && whole;
        if (s.changed != changed || !s.known) {
            const int64_t sent_at = s.sent_at;
            s = Slot();
            s.known = true;
            s.changed = changed;
            s.sent_at = sent_at;
            era_ += era_ == UINT32_MAX ? 2 : 1;  // never 0
            round_.whole = round_.whole && round_.slot != slot;
        }
        const int64_t gone = part.tick() - part.origin();
        const int64_t start = part.origin() + (gone > 0 ? gone / length * length : 0);
        if (round_.slot == slot && round_.start == start) {
            return;
        }
        ends(start, now);
        round_ = {slot, start, length, now, whole && start >= before};
    }

    // The clock was started or has jumped: what the track plays from here on is another round
    void look_again(const band::Part &part)
    {
        if (part.tick() != tick_) {
            tick_ = part.tick();
            round_.slot = -1;
        }
    }

    Conductor::Turns now_is(int64_t now)
    {
        Conductor::Turns t;
        for (int i = 0; live_ >> i; i++) {
            if (!(live_ >> i & 1)) {
                continue;
            }
            Slot &s = slot_[i];
            if (now - s.sent_at >= kAnswerUs) {
                live_ = static_cast<uint16_t>(live_ & ~(1u << i));
                continue;
            }
            if (s.next_from && now >= s.ready) {
                s.from = s.next_from;
                s.next_from = 0;
            }
            t.since = std::min(t.since, s.from ? s.from : INT64_MIN);
        }
        t.slots = live_;
        t.era = era_;
        if (now < beside_until_) {
            t.since = INT64_MIN;
            t.era = 0;
        }
        return t;
    }

private:
    struct Slot {
        uint32_t changed = 0;
        bool known = false;
        int64_t sent_at = 0;    // its last controller
        int64_t from = 0;       // when the last whole round began whose answers have all come, 0 for none
        int64_t next_from = 0;  // the same of a round that is over, but its last answers may still come
        int64_t ready = 0;      // until then
    };
    struct Round {
        int slot = -1;
        int64_t start = 0, length = 0;  // ticks
        int64_t from = 0;               // when it began
        bool whole = false;             // from its very start, and heard
    };
    // The round that plays is over if the track has come to its end
    void ends(int64_t tick, int64_t now)
    {
        if (round_.slot < 0 || !round_.whole || tick - round_.start < round_.length) {
            return;
        }
        Slot &s = slot_[round_.slot];
        if (!s.next_from) {
            s.next_from = round_.from;
            s.ready = now + kAnswerUs;
        }
    }

    Slot slot_[band::kSlots];
    Round round_;
    int64_t tick_ = 0;
    int64_t beside_until_ = 0;
    uint32_t jumps_ = 0;
    uint32_t era_ = 1;   // another one when a pattern is not what it was
    uint16_t live_ = 0;  // a bit for each pattern that has sent one a moment ago
};
