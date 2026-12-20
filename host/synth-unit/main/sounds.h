/*
 * sounds.h
 * Description: the list of sounds and what the engine has to know about each
 * Status: complete
 * Required: demo.h. The table itself is sound_table.cpp, written by tools/gen_sounds.py
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "demo.h"

namespace sounds {

struct Sound {
    const char *name;
    const char *group;
    const char *patch;     // AMY patch string, or null for one of AMY's own
    uint16_t amy_patch;    // its number then, bench image only
    uint8_t oscs;          // oscillators of one voice
    uint8_t voices;        // notes at once after choosing it
    float level;           // evens out the loudness between sounds
    uint16_t vibrato_oscs; // bit n: oscillator n of a voice takes the mod wheel
    float vibrato;         // octaves of vibrato with the wheel down
    uint16_t cutoff;       // Hz, for the brightness controller. 0: the sound has no filter for it
    uint8_t lowest;        // lowest key it can play
    demo::Style demo;
};

extern const Sound kTable[];
extern const int kCount;

}  // namespace sounds
