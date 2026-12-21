/*
 * clock.h
 * Description: the clock of the band: running or not, tempo, tapped tempo, and the BEAT that
 *              tells the units about it
 * Status: complete, tested on a PC by main_board/tests/clock_test.cpp
 * Required: common/band_protocol.h. No ESP-IDF. Times are in microseconds of this board's timer
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include <algorithm>

#include "band_protocol.h"

class Clock {
public:
    static constexpr int kSlowest = 3000, kFastest = 30000;  // in 1/100 beats a minute
    static constexpr int kMostBeats = 9;                     // in a bar
    static constexpr int64_t kLead = 50000;  // beat 0 comes this much after Run, so that the units hear of it first
    static constexpr int64_t kTapGap = 2500000;  // longer than the slowest beat
    static constexpr int kTaps = 5;
    static constexpr int64_t kIdle = 1000000;  // between two BEATs while it stands still
    static constexpr int kAgain = 3;           // a change is said so often more, nobody confirms a BEAT
    static constexpr int64_t kAgainEvery = 30000;

    bool running() const { return running_; }
    uint32_t changes() const { return changes_; }  // another number when it was started, stopped or set
    int tempo() const { return tempo_; }
    int beats() const { return beats_; }

    void restore(int tempo, int beats)
    {
        tempo_ = std::clamp(tempo, kSlowest, kFastest);
        beats_ = std::clamp(beats, 1, kMostBeats);
    }

    void run(int64_t now) { start(now + kLead); }
    void start(int64_t beat_0)  // that can be a moment ago, if a key that was pressed then starts it
    {
        running_ = true;
        number_ = 0;
        at_ = beat_0;
        changed();
    }
    void stop()
    {
        running_ = false;
        changed();
    }

    // Goes on from where it is in the beat, only faster or slower
    void set_tempo(int tempo, int64_t now)
    {
        tempo = std::clamp(tempo, kSlowest, kFastest);
        if (tempo == tempo_) {
            return;
        }
        if (running_) {
            int64_t start;
            number_ = beat(now, start);
            at_ = now >= start ? now - (now - start) * tempo_ / tempo : start;  // before beat 0 that stays
        }
        tempo_ = tempo;
        changed();
    }

    // Bars are counted from beat 0, so this only goes while stopped
    bool set_beats(int beats)
    {
        if (running_ || beats < 1 || beats > kMostBeats) {
            return false;
        }
        beats_ = beats;
        changed();
        return true;
    }

    void tap(int64_t now)
    {
        if (taps_ && now - tap_[taps_ - 1] > kTapGap) {
            taps_ = 0;
        }
        if (taps_ == kTaps) {
            std::copy(tap_ + 1, tap_ + kTaps, tap_);
            taps_--;
        }
        tap_[taps_++] = now;
        const int64_t took = now - tap_[0];
        if (taps_ > 1 && took > 0) {
            set_tempo(static_cast<int>(std::min<int64_t>((6000000000LL * (taps_ - 1) + took / 2) / took, kFastest)), now);
        }
    }

    // The beat at this moment and when it started. Before beat 0 that one, which is to come.
    uint32_t beat(int64_t now, int64_t &start) const
    {
        const int64_t n = now > at_ ? (now - at_) * tempo_ / 6000000000LL : 0;
        start = at_ + n * 6000000000LL / tempo_;
        return number_ + static_cast<uint32_t>(n);
    }

    // When the next BEAT is to go out, and that it did
    bool due(int64_t now) const
    {
        return now >= next_ || (again_ && now >= said_ + kAgainEvery);
    }
    void said(int64_t now)
    {
        said_ = now;
        again_ -= again_ > 0;
        next_ = now + (running_ ? 1500000000LL / tempo_ : kIdle);  // four times a beat
    }
    // shared: what the clock of the hotspot is ahead of this board's timer
    band::Beat message(int64_t now, int64_t shared) const
    {
        band::Beat b = {};
        int64_t start = now;
        b.number = running_ ? beat(now, start) : 0;
        b.running = running_;
        b.clock = static_cast<uint64_t>(start + shared);
        b.tempo = static_cast<uint16_t>(tempo_);
        b.beats_in_bar = static_cast<uint8_t>(beats_);
        return b;
    }

private:
    void changed()
    {
        changes_++;
        next_ = 0;  // at once
        again_ = kAgain + 1;
    }

    bool running_ = false;
    int tempo_ = 12000;
    int beats_ = 4;
    uint32_t number_ = 0;  // this beat was at at_, and all others follow from it
    int64_t at_ = 0;
    int64_t next_ = 0, said_ = 0;
    int again_ = 0;
    uint32_t changes_ = 0;
    int64_t tap_[kTaps] = {};
    int taps_ = 0;
};
