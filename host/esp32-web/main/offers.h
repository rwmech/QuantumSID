/*
 * offers.h
 * Description: the settings of this board that a main board can see and move
 * Status: complete, tested on a PC by tests/board_test.cpp. Not run between two boards
 * Required: settings.h, sound.h, player.h, midi.h, common/band_protocol.h
 *
 * Only for the task of the band, and nothing in here waits but start(). tick() is the exception.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "band_protocol.h"

namespace offers {

void start();  // before the rest, each time the band begins

// Always the same rows in the same order. A main board stores the numbers, so one never gets
// another meaning. Rows can be added.
int rows();
void row(int index, band::SettingRow &out);  // with the value of the last values()
void values(uint16_t *out);                  // of all rows, in steps above the lowest, 0xffff for a press
void set(uint16_t number, uint16_t value);   // what is not there or out of range does nothing
// From the housekeeping task, all the time. in: a main board plays this one. What it has made
// silent is heard again a minute after it is gone, because it cannot do that itself any more.
void tick(bool in, bool wanted);
int sounds();  // in the list on the page, as of the last values()

}  // namespace offers
