/*
 * band_net.h
 * Description: which network a unit is on while it belongs to a band: the main board's hotspot,
 *              or its own one when there is no main board
 * Status: complete, tested on a PC by tests/band_net_test.cpp
 * Required: common/band_protocol.h. No ESP-IDF, so that the PC can test it. Times are in us
 *
 * What it is for above all: nobody may be locked out. Either the board has an address on the
 * main board's network and hears the main board, or its own hotspot is on. The only exceptions
 * are the kJoin after power-up, the kSilent after it last heard the main board, and kHeardAlone
 * while it hears the main board without being on its network.
 *
 * Keys come by ESP-NOW and need no connection. A try to join that does not find the hotspot looks
 * on all channels and is deaf for about 2 s, so while the main board is heard the tries get rarer
 * and wait for the keys to be let go. A main board on another channel is found by the same look.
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
    static constexpr int64_t kNear = 5000000;    // and one this old that it has not gone to another channel
    static constexpr int64_t kSoon = 2000000;    // after the main board was lost
    static constexpr int64_t kFirstWait = 1000000;  // after a second try near it, then twice as long each time
    static constexpr int64_t kMostWait = 8000000;
    static constexpr int64_t kRetry = 60000000;  // after joining failed though it is there
    static constexpr int64_t kMostRetry = 300000000;
    static constexpr int64_t kSteady = 60000000;  // in the band this long, and earlier failures do not count
    // Without the network of a main board that is heard. Then the own one comes all the same, as
    // nobody could open the page otherwise
    static constexpr int64_t kHeardAlone = 45000000;

    enum class State : uint8_t { Off, Joining, Joined, Alone };

    struct In {
        int64_t now;
        bool associated;  // with the main board's hotspot
        bool address;     // and has an address there
        bool dropped;     // a try to join ended, or the connection did, since the last call
        int64_t heard;    // the last HERE of our main board, 0 for never
        bool busy;        // a key is held, a tune plays, a file comes in
        bool holding;     // a key is held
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
        expect(now);
        lost_ = true;
        tried_ = false;
        linked_ = now;
    }
    void stop() { state_ = State::Off; }
    State state() const { return state_; }

    Out step(const In &in)
    {
        Out out = {};
        const bool there = in.heard != 0 && in.now - in.heard < kFresh;
        // Right after a try that found nothing the last HERE is older than that
        const bool near = in.heard != 0 && in.now - in.heard < kNear;
        lost_ = lost_ && !in.associated;
        if (in.dropped) {
            lost_ = true;
            try_at_ = in.now + wait_;
            wait_ = std::clamp(2 * wait_, kFirstWait, kMostWait);
        }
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
            } else if (in.now - since_ >= kJoin || (in.dropped && !near && !patient_)) {
                if (!tried_ && near && in.now - linked_ + kJoin <= kHeardAlone) {
                    since_ = in.now;  // a key was held all the time, so it was no try
                } else {
                    // Joining failed though the main board is there
                    const bool refused = tried_ && near;
                    fail(in.now, refused ? retry_ : 0);
                    retry_ = refused ? std::min(2 * retry_, kMostRetry) : retry_;
                    out.leave = true;
                }
            } else {
                out.connect = try_now(in, near);
            }
            break;
        case State::Joined:
            if (in.associated && in.address) {
                linked_ = in.now;
                expect(in.now);
            }
            if (in.now - since_ >= kSteady) {
                retry_ = kRetry;
            }
            if (in.now - std::max(in.heard, since_) >= kSilent || in.now - linked_ >= (near ? kHeardAlone : kSilent)) {
                fail(in.now, kSoon);
                out.leave = true;
            } else {
                out.connect = try_now(in, near);
            }
            break;
        case State::Alone:
            if (!in.busy && in.now >= next_ && (there || in.search)) {
                state_ = State::Joining;
                since_ = in.now;
                patient_ = false;
                tried_ = false;
                expect(in.now);
                lost_ = true;
                out.connect = try_now(in, near);
            }
            break;
        }
        out.hotspot = hotspot_;
        return out;
    }

private:
    // The next try may come at once
    void expect(int64_t now)
    {
        try_at_ = now;
        wait_ = 0;
    }
    bool try_now(const In &in, bool near)
    {
        if (!lost_ || (near && (in.holding || in.now < try_at_))) {
            return false;
        }
        lost_ = false;
        tried_ = tried_ || near;  // one that the main board could have taken
        return true;
    }
    void fail(int64_t now, int64_t wait)
    {
        state_ = State::Alone;
        hotspot_ = true;
        next_ = now + wait;
    }

    State state_ = State::Off;
    bool hotspot_ = false;
    bool lost_ = false;     // no connection, and no try either
    bool patient_ = false;  // at power-up the main board may be slower than this one
    bool tried_ = false;    // in this Joining, while the main board was heard
    int64_t since_ = 0;     // the state began
    int64_t linked_ = 0;    // last time there was a connection, or the start
    int64_t next_ = 0;      // not before that, when alone
    int64_t try_at_ = 0;
    int64_t wait_ = 0;  // after the next one that fails
    int64_t retry_ = kRetry;
};
