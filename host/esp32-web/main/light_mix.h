/*
 * light_mix.h
 * Description: what colour the status light has, from what is going on. No hardware in here
 * Status: complete, tested on a PC by tests/light_test.cpp
 * Required: none
 *
 * The same language as the light of the sound module, see firmware/src/status_led.cpp. Idle is
 * blue, notes move colours, and red alone is only for errors.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include <algorithm>
#include <atomic>

namespace light {

struct Colour {
    uint8_t red, green, blue;
    bool operator==(const Colour &o) const { return red == o.red && green == o.green && blue == o.blue; }
};

// The setting is 0 to 100 percent as the eye sees it, 0 is off. Full hurts the eyes, so it
// starts low: 25 is 15 of 255.
constexpr int kStartPercent = 25;

// The most any of the three colours may have, of 255
constexpr int most(int percent)
{
    return percent <= 0 ? 0 : percent >= 100 ? 255 : std::max(1, 255 * percent * percent / 10000);
}

constexpr uint32_t kFlashMs = 120;
constexpr uint32_t kBeatMs = 60;
constexpr uint32_t kPulseMs = 3000;
constexpr uint32_t kLevelsMs = 500;  // after that nobody knows them any more

// Times are milliseconds since something happened. Never is what never did.
constexpr uint32_t kNever = UINT32_MAX;

// Moments are milliseconds in 32 bits, 0 for never. The clock comes round after 49.7 days, and half
// of that after a moment it would seem to be still to come. So one that is over is forgotten.
inline uint32_t ago(uint32_t now, std::atomic<uint32_t> &moment)
{
    uint32_t then = moment;
    if (then == 0) {
        return kNever;
    }
    const uint32_t passed = now - then;
    if (passed > UINT32_MAX / 2) {
        return 0;  // it may have happened just after `now`
    }
    if (passed >= kLevelsMs) {  // the longest that anything shows
        moment.compare_exchange_strong(then, 0);
        return kNever;
    }
    return passed;
}

inline bool lasts(uint32_t now, std::atomic<uint32_t> &until)
{
    uint32_t end = until;
    if (end != 0 && static_cast<int32_t>(end - now) <= 0) {
        until.compare_exchange_strong(end, 0);
        return false;
    }
    return end != 0;
}

struct Now {
    int percent = kStartPercent;
    bool error = false;
    bool looking = false;
    uint8_t level[3] = {};
    uint32_t levels_ago = kNever, flash_ago = kNever, beat_ago = kNever;
    bool bar = false;    // that beat was the first of a bar
    uint32_t clock = 0;  // for the slow pulse
};

inline Colour mix(const Now &n)
{
    constexpr int kFull = 255, kIdle = 32;
    int c[3] = {};  // red, green, blue, as for the highest setting
    if (n.error) {
        c[0] = kFull;
    } else {
        // Squared, because the eye sees the lower levels as brighter than they are
        const auto bright = [&](int i) { return n.level[i] * n.level[i] / kFull; };
        const bool live = n.levels_ago < kLevelsMs && (n.level[0] || n.level[1] || n.level[2]);
        if (live) {
            const int amber = bright(2);
            c[0] = amber;
            c[1] = bright(0) + amber / 2;
            c[2] = bright(1) + kIdle / 3;
        } else if (n.looking) {
            const int at = static_cast<int>(n.clock % kPulseMs), half = kPulseMs / 2;
            c[2] = kFull / 3 * (at < half ? at : 2 * half - at) / half;
        } else {
            c[2] = kIdle;
        }
        const auto fading = [](uint32_t ago, uint32_t length, int top) {
            return ago < length ? static_cast<int>(top * (length - ago) / length) : 0;
        };
        const int white = fading(n.flash_ago, kFlashMs, kFull / 2);
        const int beat = fading(n.beat_ago, kBeatMs, n.bar ? kFull / 2 : kFull / 6);
        c[0] += white;
        c[1] += white + beat;
        c[2] += white + beat;
    }
    const int top = most(n.percent);
    int out[3];
    for (int i = 0; i < 3; i++) {
        out[i] = (std::min(c[i], kFull) * top + kFull / 2) / kFull;
    }
    // Low settings have few steps. What should show a colour shows at least its strongest.
    const int strongest = static_cast<int>(std::max_element(c, c + 3) - c);
    if (top && c[strongest] && !n.looking) {
        out[strongest] = std::max(out[strongest], 1);
    }
    return {static_cast<uint8_t>(out[0]), static_cast<uint8_t>(out[1]), static_cast<uint8_t>(out[2])};
}

}  // namespace light
