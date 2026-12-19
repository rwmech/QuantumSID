/*
 * sound.h
 * Description: the three parts being played and edited, the presets and the user's own sounds
 * Status: complete, not yet run against a module
 * Required: common/ instrument tables and presets, link.h, storage.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "util.h"

struct cJSON;

namespace sound {

constexpr int kFirstSavedId = 1000;  // below are the built-in presets
constexpr int kMaxSaved = 200;

void start();           // loads what was last played from NVS
void load_saved();      // reads the user's sounds, after storage::start() or an erase
void save_if_needed();  // housekeeping task

// Everything to the module again, after it started
void push_all();
void wake();

// From the web server task -------------------------------------------------

// One change from the editor. False if there is no such part or field.
bool set_field(int part, const char *key, int value);

// What /api/sound takes. Returns null, or what is wrong in words for the page.
const char *action(const cJSON *body);

uint32_t serial();          // goes up when the page needs to_json() again
uint32_t presets_serial();  // goes up when the list of presets changed
bool take_changes(Json &j);  // single fields changed since the last call, false if none

void fields_json(Json &j);
void presets_json(Json &j);
void to_json(Json &j);

// Factory sounds are numbered by their place in the list, and that moves when a later
// firmware has more of them. So what is stored is the name, and these translate.
// Saved sounds keep their number for good.
bool factory_name(int id, char *out, size_t size);  // false for a saved sound
int factory_id(const char *name);                   // -1 if there is none

// From the MIDI path. These only leave a message for the sound task ---------

bool has_field(const char *key);
void control_field(int part, const char *key, uint8_t value, bool flip);
void control_step(int part, int by);
void control_preset(int part, int preset);
void control_program(int channel, int program);

}  // namespace sound
