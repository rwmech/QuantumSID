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

#include "link.h"
#include "mapping.h"
#include "profile.h"
#include "util.h"

struct cJSON;

namespace sound {

using profile::kFirstSavedId;  // below are the built-in presets
constexpr int kMaxSaved = 200;
// The module's last slots: the three parts and the demo. The built-in sounds have the rest.
constexpr int kOwnSlots = profile::kParts + 1;

void start();
void load_saved();  // reads the user's sounds, after storage::start() or an erase

// The sounds being played and how they share the keyboard, as a keyboard's profile keeps them
void use(const profile::Play &play);
void snapshot(profile::Play &play);
bool take_dirty();  // true once after something of it changed

// Everything to the module again, after it started
void push_all();
void wake();

// From the web server task -------------------------------------------------

// One change from the editor. False if there is no such part or field.
bool set_field(int part, const char *key, int value);

// What /api/sound takes. Returns null, or what is wrong in words for the page. page: who asks,
// as midi.h counts them.
const char *action(const cJSON *body, int page = 0);
void page_closed(int page);  // ends the demo it asked for
int playing_demo();          // the sound whose demo plays, or -1

uint32_t serial();          // goes up when the page needs to_json() again
uint32_t presets_serial();  // goes up when the list of presets changed
bool take_changes(Json &j);  // single fields changed since the last call, false if none

void fields_json(Json &j);
void presets_json(Json &j);
void to_json(Json &j);

// Built-in sounds are numbered by their place in the list, and that moves when a later
// firmware has more of them. So a button for one also keeps its name and how it sounds,
// and this finds it again. Saved sounds keep their number for good, but only on this board:
// with foreign, for a file from somewhere else, they go by their name. A sound that is not
// here gets the number -1 and is looked for again the next time.
void refer(mapping::Map &m, bool foreign = false);

// Ends a demo, and one that waits for its turn. For a tune that starts, or Stop all sound. From any task.
void stop_demo();

// From the MIDI path. These only leave a message for the sound task ---------

// A key is pressed. False: send it. True: a demo has the module's parts. It ends, and the key is
// played with midi::play_late() once they are back. Two atomic reads while there is no demo.
bool key_waits(uint8_t channel, uint8_t note, uint8_t velocity);

// The volume moves during a demo. Its part has a channel of its own and would not hear of it.
void demo_volume(int value, modlink::Hurry hurry);

// What a main board is told, see offers.h. In the order of the list on the page: built-in sounds,
// then saved ones.
constexpr int kMaxFields = 128;
struct Now {
    int sounds;                           // in that list
    int which[profile::kParts];           // the place in it of the sound of each part
    uint8_t on;                           // parts, a bit for each
    int16_t field[profile::kParts][kMaxFields];  // in the order of instrument_fields()
};
// False, with nothing in out, if somebody else has the sounds at this moment. Without `wait` it
// never waits.
bool look(Now &out, bool wait = false);
// Left for the sound task, the newest value for each. field: a place in instrument_fields(), or
// one of these two
constexpr int kWhich = -1;  // the place of another sound in the list
constexpr int kOn = -2;
void control_set(int part, int field, int value);

void lifted(int part);  // midi::lift() has something new for this part
void control_step(int part, int by);
void control_preset(int part, int preset);
void control_program(int channel, int program);

}  // namespace sound
