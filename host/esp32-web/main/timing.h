/*
 * timing.h
 * Description: two small clocks: how much is still waiting for the serial wire, and how long a
 *              request may take to arrive
 * Status: complete, tested on a PC by tests/timing_test.cpp
 * Required: none. No ESP-IDF, so that the PC can test it. Times are in microseconds
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <algorithm>

// What waits in front of the wire, counted from what was sent and how fast it leaves.
// uart_get_tx_buffer_free_size() of ESP-IDF 5.4 takes off only the piece being sent now, so
// it says there is room when there is none.
class Wire {
public:
    // How many bytes may be in front of a message
    static constexpr size_t kCanWait = 64;
    static constexpr size_t kKey = 600;    // 6 ms. A note of 10 bytes takes 40 in the driver's buffer
    static constexpr size_t kKeyUp = 800;  // a lost note is better than one that stays. PANIC too
    static constexpr size_t kMust = kKeyUp + 40;  // a PANIC, and then the volume for three parts

    explicit constexpr Wire(int64_t byte_us) : byte_us_(byte_us) {}

    size_t waiting(int64_t now) const
    {
        return free_at_ > now ? static_cast<size_t>((free_at_ - now + byte_us_ - 1) / byte_us_) : 0;
    }

    // Takes a place for n bytes if at most `ahead` bytes are in front of them. done is the
    // time the last bit leaves.
    bool take(int64_t now, size_t n, size_t ahead, int64_t &done)
    {
        if (waiting(now) > ahead) {
            return false;
        }
        free_at_ = std::max(free_at_, now) + static_cast<int64_t>(n) * byte_us_;
        done = free_at_;
        return true;
    }

private:
    int64_t byte_us_;
    int64_t free_at_ = 0;
};

// A new firmware is kept once it has run this long and can be reached. One that nobody can
// reach any more could not be replaced from the page either.
class Proof {
public:
    static constexpr int64_t kNeeds = 30000000;

    // True once, when this firmware may be marked as good
    bool given(int64_t now, bool reachable)
    {
        if (done_ || !reachable || now <= kNeeds) {
            return false;
        }
        done_ = true;
        return true;
    }
    // Another one starts next. From here on the mark would go to that one, untried.
    void replaced() { done_ = true; }

private:
    bool done_ = false;
};

// How long one request may take to arrive. A sender that drips one byte now and then would
// otherwise hold the only server task for as long as it likes.
class Patience {
public:
    static constexpr int64_t kStart = 15000000;
    static constexpr int64_t kPause = 3000000;       // a longer gap between reads is a new request
    static constexpr int64_t kBytesPerSecond = 20000;  // slower than any usable Wi-Fi

    // Before each read. False once the time is up.
    bool wait(int64_t now)
    {
        if (until_ == 0 || now - last_ > kPause) {
            until_ = now + kStart;
        }
        last_ = now;
        return now < until_;
    }
    void arrived(int64_t now) { last_ = now; }  // after each read
    void expect(int64_t now, size_t bytes)
    {
        until_ = now + kStart + static_cast<int64_t>(bytes) * 1000000 / kBytesPerSecond;
        last_ = now;
    }
    void done() { until_ = 0; }  // the request is in, the next one starts afresh

private:
    int64_t until_ = 0;
    int64_t last_ = 0;
};
