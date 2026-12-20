/*
 * unit.h
 * Description: this board as a unit of a band: found, played and asked by a main board over radio
 * Status: complete for live playing, without loops. Not run between two boards
 * Required: band_unit.h, band_radio.h, wifi.h, midi.h, player.h
 *
 * With the setting on Solo, which it is from the factory, nothing in here runs and the radio is
 * the one of the Wi-Fi alone.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "util.h"
#include "wifi.h"

struct cJSON;

namespace unit {

wifi::Band network();  // what was stored, for wifi::start()
void start();          // after that, midi and player. The task runs once there is a main board
void tick();           // housekeeping task, before wifi::tick()

// What /api/band takes. Returns null, or what is wrong in words.
const char *action(const cJSON *body);
void to_json(Json &j, const char *key);
void stats_json(Json &j, const char *key);  // nothing while it is not in a band
bool in_band();  // set to Band, with a main board. The home network rests then

}  // namespace unit
