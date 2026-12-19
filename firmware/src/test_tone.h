// test_tone.h
// Sine tones that need nothing but the I2S output: the power-up chirp and the
// 440 Hz bring-up tone. They stay out of the engine so that they prove the amp
// and wiring by themselves.
// Status: complete
// Required libraries: none
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>

class TestTone {
public:
    // Fills the sine table. Call before the audio starts.
    void init(uint32_t sample_rate);

    void start_chirp();
    void set_steady(bool on);

    // Adds the tone to the block. Call on the audio core only.
    void mix(int32_t* samples, size_t frames);

private:
    void set_frequency(uint32_t hertz);

    static constexpr uint32_t kTableBits = 8;
    int16_t table_[(1u << kTableBits) + 1] = {};
    uint32_t rate_ = 1;
    uint32_t phase_ = 0;
    uint32_t step_ = 0;
    int32_t level_ = 0;         // moves toward the target a little each sample
    uint32_t chirp_left_ = 0;   // samples
    bool steady_ = false;
};
