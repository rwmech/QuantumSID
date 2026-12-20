/*
 * band_search.h
 * Description: when a unit that nobody has looks for main boards on the other Wi-Fi channels
 * Status: complete, tested on a PC by tests/band_free_test.cpp
 * Required: none. No ESP-IDF, so that the PC can test it. Times are in microseconds
 *
 * A unit on its own hotspot hears only the channel of that one. A main board that is on a home
 * network is where that network is. Its hotspot shows in a scan, whose name is a hint where to
 * listen and nothing more. So the own hotspot goes there for a while, and stays if a CALL comes.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include <algorithm>

class BandSearch {
public:
    static constexpr int64_t kListen = 10000000;  // for a CALL, on each channel
    static constexpr int64_t kEvery = 30000000;   // between two scans
    static constexpr int64_t kEager = 300000000;  // for so long. Then this board is just played alone
    static constexpr int64_t kLater = 120000000;  // and looks less often
    static constexpr int kMost = 4;

    struct Found {
        uint8_t channel;
        int8_t rssi;
    };
    struct Out {
        bool scan;       // start one now. found() is to follow
        bool stop;       // end the one that runs
        uint8_t listen;  // the channel for the own hotspot, 0 for the usual one
    };

    // may: nobody has this unit, plays it or is on its hotspot, and that one is on. called: when
    // the last CALL came, 0 for never
    Out step(int64_t now, bool may, int64_t called)
    {
        if (!begun_) {
            begun_ = true;
            since_ = alone_ = now;
        }
        Out out = {false, false, listen_};
        if (!may) {
            out.stop = scans_;
            scans_ = false;
            count_ = 0;
            since_ = now;
            return out;
        }
        if (called > called_) {
            called_ = alone_ = called;
            count_ = 0;
        }
        if (scans_ || now - std::max(since_, called_) < kListen) {
            return out;
        }
        if (count_) {
            listen_ = list_[0].channel;
            std::copy(list_ + 1, list_ + count_, list_);
            count_--;
            since_ = now;
        } else if (listen_) {
            listen_ = 0;  // nobody calls there, or not any more
            since_ = now;
        } else if (now >= next_) {
            out.scan = scans_ = true;
            next_ = now + (now - alone_ < kEager ? kEvery : kLater);
        }
        out.listen = listen_;
        return out;
    }

    // What the scan has seen, in any order. here: the channel the radio is on, where it has
    // just listened for long enough
    void found(const Found *f, int n, uint8_t here)
    {
        if (!scans_) {
            return;
        }
        scans_ = false;
        count_ = 0;
        for (; n > 0; n--, f++) {
            int at = 0;
            while (at < count_ && list_[at].channel != f->channel) {
                at++;
            }
            if (f->channel == here || f->channel == 0 || at == kMost) {
                continue;
            }
            list_[at] = {f->channel, at < count_ ? std::max(list_[at].rssi, f->rssi) : f->rssi};
            count_ = std::max(count_, at + 1);
        }
        std::stable_sort(list_, list_ + count_, [](const Found &a, const Found &b) { return a.rssi > b.rssi; });
    }
    // The unit is in its band again
    void home()
    {
        listen_ = 0;
        count_ = 0;
    }
    bool scans() const { return scans_; }

private:
    bool begun_ = false;
    bool scans_ = false;
    uint8_t listen_ = 0;
    Found list_[kMost] = {};
    int count_ = 0;
    int64_t since_ = 0, called_ = 0, alone_ = 0, next_ = 0;
};
