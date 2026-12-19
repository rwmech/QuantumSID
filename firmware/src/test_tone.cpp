// test_tone.cpp
// Sine tones for bring-up, see test_tone.h.
// Status: complete
// Required libraries: C math library (table setup only)
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include "test_tone.h"

#include <cmath>

namespace {

constexpr int32_t kQuiet = 2000;     // peak, of 32767: 24 dB below full output
constexpr int32_t kLevelSteps = 16;  // fraction bits of level_
constexpr uint32_t kFadeMs = 8;
constexpr uint32_t kToneHz = 440;

// The chirp: a pause so the amp has locked to the clocks, then two notes.
constexpr uint32_t kPauseMs = 150;
constexpr uint32_t kNoteMs = 110;
constexpr uint32_t kGapMs = 20;
constexpr uint32_t kFirstHz = 523;
constexpr uint32_t kSecondHz = 784;
constexpr uint32_t kChirpMs = kPauseMs + kNoteMs + kGapMs + kNoteMs;

}  // namespace

void TestTone::init(uint32_t sample_rate) {
    rate_ = sample_rate;
    constexpr uint32_t kSize = 1u << kTableBits;
    for (uint32_t i = 0; i <= kSize; ++i) {
        table_[i] = static_cast<int16_t>(
            lroundf(32767.0f * sinf(6.2831853f * static_cast<float>(i) / static_cast<float>(kSize))));
    }
}

void TestTone::set_frequency(uint32_t hertz) {
    step_ = static_cast<uint32_t>((uint64_t{hertz} << 32) / rate_);
}

void TestTone::start_chirp() { chirp_left_ = rate_ * kChirpMs / 1000; }

void TestTone::set_steady(bool on) {
    steady_ = on;
    chirp_left_ = 0;
    if (on) set_frequency(kToneHz);
}

void TestTone::mix(int32_t* samples, size_t frames) {
    if (level_ == 0 && chirp_left_ == 0 && !steady_) return;
    const int32_t full = kQuiet << kLevelSteps;
    const int32_t fade_step = full / static_cast<int32_t>(rate_ * kFadeMs / 1000);
    for (size_t i = 0; i < frames; ++i) {
        int32_t target = steady_ ? full : 0;
        if (chirp_left_ != 0) {
            const uint32_t at_ms = kChirpMs - chirp_left_ * 1000 / rate_;
            const uint32_t second = kPauseMs + kNoteMs + kGapMs;
            const bool first_note = at_ms >= kPauseMs && at_ms < kPauseMs + kNoteMs;
            const bool second_note = at_ms >= second && at_ms + kFadeMs < kChirpMs;
            if (first_note || second_note) {
                set_frequency(second_note ? kSecondHz : kFirstHz);
                target = full;
            }
            --chirp_left_;
        }
        if (level_ < target) {
            level_ = target - level_ < fade_step ? target : level_ + fade_step;
        } else if (level_ > target) {
            level_ = level_ - target < fade_step ? target : level_ - fade_step;
        }
        const uint32_t index = phase_ >> (32 - kTableBits);
        const int32_t fraction = static_cast<int32_t>(phase_ >> (16 - kTableBits) & 0xffff);
        const int32_t sine = table_[index] + ((table_[index + 1] - table_[index]) * fraction >> 16);
        samples[i] += sine * (level_ >> kLevelSteps) / 32768;
        phase_ += step_;
    }
}
