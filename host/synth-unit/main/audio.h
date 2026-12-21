/*
 * audio.h
 * Description: renders AMY on both cores and sends it to the amplifier over I2S
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4 (driver/i2s_std.h), AMY, started by engine::start()
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

namespace audio {

constexpr int kRate = 44100;
constexpr int kBlock = 256;                                 // frames, AMY's block
constexpr uint32_t kBlockUs = 1000000ull * kBlock / kRate;  // 5804

// What the time of one block went into, over the blocks since the last take()
struct Stats {
    uint32_t blocks;
    uint32_t core0_us, core1_us;  // average, the work of each core
    uint32_t average_us;          // average, from the start of a block until it is ready
    uint32_t worst_us;
    uint32_t missed;              // blocks the amplifier did not get in time
};

bool start();
void volume(int percent);  // 0 to 100, 0 is true silence
void mute(bool on);        // fades within one block. For a moment, while a sound loads
void quiet(bool on);       // the same, for as long as somebody wants. Apart from mute()
Stats take();              // one caller only
int level();               // how loud it is now, before the volume, 0 to 255

}  // namespace audio
