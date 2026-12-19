// audio_out.h
// I2S output to the MAX98357A through PIO and DMA.
// Status: complete
// Required libraries: pico-sdk 2.1.1
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace audio_out {

// Sample rate in Hz after the PIO divider, to two decimals (x100). Works before init().
uint32_t true_rate_x100();

// Call on the audio core. The DMA interrupt is served by the core that calls this.
// The clocks then run as long as that core serves interrupts, carrying silence when
// there is nothing to play.
void init();

// The next free block of board::kBlockFrames stereo frames, or nullptr while all
// blocks are waiting to play. Fill it, then call commit().
uint32_t* acquire();
void commit();

// Blocks of silence sent because no block was ready.
uint32_t underruns();

// For the fault path, from either core: stops the clocks, which puts the amp in
// standby, and holds the three pins low. Only a reset brings the output back.
void kill();

}  // namespace audio_out
