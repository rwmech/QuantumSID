/*
 * unit.h
 * Description: this board as a unit of a band: found, played and asked by a main board over radio
 * Status: complete for live playing, without loops.
 * Required: instrument.h, wifi.h
 *
 *     wifi::start(unit::network(sid_unit::instrument(), sid_unit::keeper()));
 *     unit::start();
 *     for (;;) {  // every 200 ms
 *         unit::tick();
 *         wifi::tick();
 *     }
 *
 * With the setting on Solo, which it is from the factory, nothing in here runs and the radio is
 * the one of the Wi-Fi alone.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "instrument.h"
#include "util.h"
#include "wifi.h"

struct cJSON;

namespace unit {

// First of all: what was stored, for wifi::start(). Both have to stay
wifi::Band network(Instrument &instrument, Keeper &keeper);
void start();  // after that, and after what the instrument needs. The task runs once there is a main board
void tick();   // housekeeping task, before wifi::tick()

void introduce();  // Instrument::about() says something else now. From any task
// The skin the band has given this instrument, for skin in /api/state. 0 for none. From any task
uint8_t skin();

// What /api/band takes. Returns null, or what is wrong in words.
const char *action(const cJSON *body);
void to_json(Json &j, const char *key);
void stats_json(Json &j, const char *key);  // nothing while it is not in a band
bool in_band();  // set to Band, with a main board. The home network rests then

}  // namespace unit
