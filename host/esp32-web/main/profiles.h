/*
 * profiles.h
 * Description: a profile for each MIDI keyboard: found when it is plugged in, saved by itself
 * Status: complete, not yet run on hardware
 * Required: profile.h, midi.h, sound.h, settings.h, usb_midi.h, storage.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "util.h"

struct cJSON;

namespace profiles {

void start();  // after storage::start() and sound::load_saved(). Uses the last one again
void tick();   // housekeeping task: looks for a new keyboard and saves what has changed
// The keyboard at the main board of a band plays this one, or none does. With none plugged in here
// it gets its profile as if it were. From the housekeeping task, as often as wanted.
void far_keyboard(bool plugged, uint16_t vendor, uint16_t product, const char *name);
void save_all();     // everything again, after the storage was erased
void save_at_once();  // before a restart

// What /api/midi takes and midi::action() does not. Returns null, or what is wrong in words.
const char *action(const cJSON *body);
void to_json(Json &j);

}  // namespace profiles
