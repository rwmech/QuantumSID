/*
 * loop_turns.h
 * Description: tells what somebody has turned at an instrument from what the loop of that track has
 *              turned there itself, by a knob, pedal, wheel, pressure or program that is in it
 * Status: complete
 * Required: conductor.h. No ESP-IDF, so that the PC can test it
 *
 * An instrument only says that a setting has another value now, and its map of knobs is its own. So
 * nobody here knows which controller moves what. But a loop sends the same again each round. Once
 * bars of a pattern have been played and a setting has stayed as it was, nothing in those bars moves
 * the setting from there. If it moves while no other bars have just been played, somebody has turned
 * it. The Conductor decides with that when a CHANGED comes, see Conductor::by_loop().
 *
 * By bars and not by whole patterns, because a song can cut a pattern off each time, long before its
 * end. What is learnt goes to the Conductor in spans of bars that were played in one go.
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

    // A controller goes out. in_pattern: not if it is in none, as a pedal that is let go because the
    // pattern is cut off. In which bar it is says the played() after it
    void sent(bool in_pattern, int64_t now)
    {
        if (in_pattern) {
            sent_ = true;
        } else {
            beside_until_ = now + kAnswerUs;
        }
    }

    // After each run of the track. slot, changed: of the pattern that plays, or slot -1.
    // bar, length: ticks of a bar and of the pattern
    void played(const band::Part &part, int slot, uint32_t changed, int64_t bar, int64_t length, int64_t now)
    {
        const int64_t before = tick_, after = part.tick();
        const bool heard = part.jumps() == jumps_ && !part.is_silent();
        jumps_ = part.jumps();
        tick_ = after;
        if (bar != bar_) {  // the bars are others now
            bar_ = bar;
            forget_ = 0xffff;
            lives_ = runs_ = 0;
            round_.slot = -1;
            beside_until_ = now + kAnswerUs;
        }
        if (sent_ && (!heard || (round_.slot < 0 && slot < 0))) {
            beside_until_ = now + kAnswerUs;
            sent_ = false;
        }
        const bool same = round_.slot >= 0 && round_.slot == slot && round_.origin == part.origin();
        // Up to there the pattern of before has played, and from there this one
        const int64_t turned = same || part.change_at() < before || part.change_at() > after ? before : part.change_at();
        const int64_t from = heard && was_heard_ ? turned : after;
        was_heard_ = heard;
        if (round_.slot >= 0) {
            const int64_t end = !heard ? before : same ? after : turned;
            if (sent_) {
                live(round_, before, end, now);
            }
            if (!same || !heard || end >= round_.start + round_.length) {
                ends(end, now);
            }
        }
        if (slot < 0 || length <= 0 || !heard) {
            sent_ = false;
            round_.slot = -1;
            return;
        }
        const int64_t gone = after - part.origin();
        const int64_t start = part.origin() + (gone > 0 ? gone / length * length : 0);
        const Round next = {slot, part.origin(), start, length, std::max(start, from), now};
        if (sent_ && !same) {
            live(next, turned, after, now);
        }
        sent_ = false;
        if (!same || start != round_.start) {
            round_ = next;
        }
        round_.length = length;
        if (!(known_ >> slot & 1) || changed_[slot] != changed) {
            known_ = static_cast<uint16_t>(known_ | 1u << slot);
            changed_[slot] = changed;
            forget_ = static_cast<uint16_t>(forget_ | 1u << slot);
            runs_ = static_cast<int>(std::remove_if(run_, run_ + runs_, [&](const Run &r) { return r.slot == slot; }) - run_);
            if (same) {  // what has been played of this round was not all in it yet
                round_.begin = after;
                round_.from = now;
            }
        }
    }

    // The clock was started or has jumped: what the track plays from here on is another round
    void look_again(const band::Part &part)
    {
        if (part.tick() != tick_) {
            tick_ = part.tick();
            round_.slot = -1;
        }
    }

    // For the Conductor, which has to get each of them, since what is learnt is said once
    Conductor::Turns now_is(int64_t now)
    {
        Conductor::Turns t;
        t.unsure = sent_ || now < beside_until_;
        lives_ = static_cast<int>(std::remove_if(live_, live_ + lives_, [&](const Live &l) { return now >= l.until; }) - live_);
        for (; t.lives < lives_; t.lives++) {
            t.live[t.lives] = live_[t.lives].at;
        }
        t.forget = forget_;
        forget_ = 0;
        int left = 0;
        for (int i = 0; i < runs_; i++) {
            if (now >= run_[i].ready) {
                t.learnt[t.learns++] = {run_[i].slot, run_[i].span};
            } else {
                run_[left++] = run_[i];
            }
        }
        runs_ = left;
        return t;
    }

private:
    static constexpr int kMost = Conductor::Turns::kMost;
    struct Round {
        int slot = -1;
        int64_t origin = 0, start = 0, length = 0;  // ticks
        int64_t begin = 0;                          // the tick from which it is heard
        int64_t from = 0;                           // the time when that was
    };
    struct Live {
        Conductor::Turns::Bar at;
        int64_t until;
    };
    struct Run {
        uint8_t slot;
        Conductor::Span span;
        int64_t ready;  // its last answers have come by then
    };

    // Something in these ticks of the round, or of the ones after it, was sent just now
    void live(const Round &r, int64_t from, int64_t to, int64_t now)
    {
        const int bars = static_cast<int>(r.length / bar_);
        for (int64_t at = std::max(from, r.origin); at < to; at += bar_ - (at - r.origin) % bar_) {
            const Conductor::Turns::Bar b = {static_cast<uint8_t>(r.slot), static_cast<uint8_t>((at - r.origin) / bar_ % bars)};
            int i = 0;
            while (i < lives_ && (live_[i].at.slot != b.slot || live_[i].at.bar != b.bar)) {
                i++;
            }
            if (i == kMost) {
                beside_until_ = now + kAnswerUs;
                return;
            }
            lives_ = std::max(lives_, i + 1);
            live_[i] = {b, now + kAnswerUs};
        }
    }

    // The round that plays has come to its end there, or is cut off
    void ends(int64_t tick, int64_t now)
    {
        const int64_t first = (round_.begin - round_.start + bar_ - 1) / bar_;
        const int64_t end = std::min(tick - round_.start, round_.length) / bar_;
        if (end > first && runs_ < kMost) {
            run_[runs_++] = {static_cast<uint8_t>(round_.slot), {Conductor::Span::time(round_.from), static_cast<uint8_t>(first), static_cast<uint8_t>(end)}, now + kAnswerUs};
        }
    }

    uint32_t changed_[band::kSlots] = {};
    Round round_;
    Live live_[kMost];  // bars that have just sent something
    Run run_[kMost];    // bars that were played, but their last answers may still come
    int lives_ = 0, runs_ = 0;
    int64_t tick_ = 0, bar_ = 0;
    int64_t beside_until_ = 0;
    uint32_t jumps_ = 0;
    uint16_t known_ = 0, forget_ = 0;  // a bit for each pattern
    bool sent_ = false, was_heard_ = true;
};
