/*
 * band_net.h
 * Description: which network a unit is on while it belongs to a band: the main board's hotspot,
 *              or its own one when there is no main board
 * Status: complete, tested on a PC by tests/band_net_test.cpp
 * Required: common/band_protocol.h. No ESP-IDF, so that the PC can test it. Times are in us
 *
 * What it is for above all: nobody may be locked out. Either the board has an address on the
 * main board's network and hears the main board, or its own hotspot is on. The only exceptions
 * are the kJoin after power-up and the kSilent after it last heard the main board.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include <algorithm>

#include "band_protocol.h"

class BandNet {
public:
    static constexpr int64_t kJoin = 15000000;  // to join and to get an address
    static constexpr int64_t kSilent = band::kMainGoneMs * 1000LL;
    static constexpr int64_t kFresh = 1000000;   // a HERE this old says that the main board is there
    static constexpr int64_t kSoon = 2000000;    // after the main board was lost
    static constexpr int64_t kRetry = 60000000;  // after joining failed though it is there
    static constexpr int64_t kMostRetry = 300000000;
    static constexpr int64_t kSteady = 60000000;  // in the band this long, and earlier failures do not count

    enum class State : uint8_t { Off, Joining, Joined, Alone };

    struct In {
        int64_t now;
        bool associated;  // with the main board's hotspot
        bool address;     // and has an address there
        bool dropped;     // a try to join ended, or the connection did, since the last call
        int64_t heard;    // the last HERE of our main board, 0 for never
        bool busy;        // a key is held, a tune plays, a file comes in
        bool search;      // now would be a good time to look on other channels
    };
    struct Out {
        bool hotspot;  // the own one is to be on
        bool connect;  // start a try now
        bool leave;    // give up the connection, or the try
    };

    // At power-up, or when somebody has chosen a main board. Who did that may be on the own
    // hotspot, which then stays on until the other one has taken us.
    void start(int64_t now, bool hotspot = false)
    {
        state_ = State::Joining;
        hotspot_ = hotspot;
        since_ = now;
        patient_ = true;
        retry_ = kRetry;
        begin_ = true;
    }
    void stop() { state_ = State::Off; }
    State state() const { return state_; }

    Out step(const In &in)
    {
        Out out = {};
        const bool there = in.heard != 0 && in.now - in.heard < kFresh;
        switch (state_) {
        case State::Off:
            break;
        case State::Joining:
            // Both networks use the same addresses, so the own one goes as soon as the other
            // one has taken us
            hotspot_ = hotspot_ && !in.associated;
            if (in.associated && in.address) {
                state_ = State::Joined;
                since_ = linked_ = in.now;
            } else if (in.now - since_ >= kJoin || (in.dropped && !there && !patient_)) {
                fail(in.now, there ? retry_ : 0);
                retry_ = there ? std::min(2 * retry_, kMostRetry) : retry_;
                out.leave = true;
            } else if (begin_ || in.dropped) {
                begin_ = false;
                out.connect = true;
            }
            break;
        case State::Joined:
            linked_ = in.associated && in.address ? in.now : linked_;
            if (in.now - since_ >= kSteady) {
                retry_ = kRetry;
            }
            if (in.now - std::max(in.heard, since_) >= kSilent || in.now - linked_ >= kSilent) {
                fail(in.now, kSoon);
                out.leave = true;
            } else if (in.dropped) {
                out.connect = true;
            }
            break;
        case State::Alone:
            if (!in.busy && in.now >= next_ && (there || in.search)) {
                state_ = State::Joining;
                since_ = in.now;
                patient_ = false;
                begin_ = false;
                out.connect = true;
            }
            break;
        }
        out.hotspot = hotspot_;
        return out;
    }

private:
    void fail(int64_t now, int64_t wait)
    {
        state_ = State::Alone;
        hotspot_ = true;
        next_ = now + wait;
    }

    State state_ = State::Off;
    bool hotspot_ = false;
    bool begin_ = false;
    bool patient_ = false;  // at power-up the main board may be slower than this one
    int64_t since_ = 0;     // the state began
    int64_t linked_ = 0;    // last time there was a connection
    int64_t next_ = 0;
    int64_t retry_ = kRetry;
};
