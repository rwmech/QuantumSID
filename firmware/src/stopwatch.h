// stopwatch.h
// How long something takes: the average, the longest and how often.
// Status: complete, tested in firmware/tests
// Required libraries: none
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstdint>

// Kept by core 1 and read by core 0. A reader may catch the three numbers one
// call apart, which does not matter on a display.
class Stopwatch {
public:
    struct Reading {
        uint32_t average_x10;  // tenths of a microsecond
        uint32_t worst;
        uint32_t count;
    };

    // After `most` calls the average and the count stay as they are, and only the worst
    // goes on. Blocks of sound get there after 72 days, and the count must not come round
    // to 0, because the total is divided by it.
    explicit constexpr Stopwatch(uint32_t most = UINT32_MAX) : most_(most) {}

    // Returns true if this call was the longest so far.
    bool add(uint32_t us) {
        uint32_t count = count_.load(kRelaxed);
        const bool first = count == 0;
        if (count != most_) {
            total_ += us;
            count_.store(++count, kRelaxed);
            average_x10_.store(static_cast<uint32_t>(total_ * 10 / count), kRelaxed);
        }
        if (!first && us <= worst_.load(kRelaxed)) return false;
        worst_.store(us, kRelaxed);
        return true;
    }
    void clear() {
        total_ = 0;
        count_.store(0, kRelaxed);
        average_x10_.store(0, kRelaxed);
        worst_.store(0, kRelaxed);
    }
    Reading read() const {
        return {average_x10_.load(kRelaxed), worst_.load(kRelaxed), count_.load(kRelaxed)};
    }

private:
    static constexpr auto kRelaxed = std::memory_order_relaxed;

    const uint32_t most_;
    uint64_t total_ = 0;
    std::atomic<uint32_t> average_x10_{0};
    std::atomic<uint32_t> worst_{0};
    std::atomic<uint32_t> count_{0};
};
