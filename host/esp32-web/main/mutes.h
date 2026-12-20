/*
 * mutes.h
 * Description: which of the three voices of a tune are switched off, remembered for each of its songs
 * Status: complete, tested on a PC by tests/board_test.cpp. Not run on hardware
 * Required: library.h, settings.h, link.h
 *
 * Set::Mute is what counts now. Whoever moves it, the page, a knob or a main board, moves it for
 * the song that is chosen. Only for the player task.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

namespace mutes {

// Another tune comes. crc: of its whole file, so that a file that is left over from another tune
// is not used. 0 for one that has no file, like the demo: all its voices are on.
void tune(uint32_t id, uint32_t crc);
// Before that song starts. The module hears of it before this returns.
void song(uint16_t number);
// Now and then. Stores a change after two seconds without another one. False once for each that
// cannot be stored.
bool tick();

}  // namespace mutes
