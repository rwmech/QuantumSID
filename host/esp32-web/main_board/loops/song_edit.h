/*
 * song_edit.h
 * Description: changes of the scenes and the order of a song as the page asks for them, the song as
 *              the page gets it, and what undo keeps of it
 * Status: complete
 * Required: common/band_looper.h, common/band_song.h, main/text.h, cJSON
 *
 * Only a song and numbers in here, no Looper that plays and no lock. song_json.h does both. The
 * requests are written down in README.md in this folder, for whoever builds a page.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "band_looper.h"
#include "band_song.h"
#include "cJSON.h"
#include "text.h"

namespace song_edit {

// Tells the entries of the order apart, so that the one that plays is found again after any change,
// undo and redo too. Each has a number that no other one in the order has, and never 0
struct Ids {
    uint16_t last = 0;
    uint16_t at[band::kMostEntries] = {};
};
void number(const band::Song &s, Ids &ids);  // another song: all of them anew
// Where the entries went, from what they were called before and are now
band::Looper::Moved moved(const Ids &before, int entries_before, const Ids &now, int entries);

struct Edit {
    band::Looper::What what = band::Looper::What::Cell;
    bool same = false;  // the song has it like that already
    int scene = 0, track = 0, entry = 0, to = 0, bars = 0;
    uint8_t play = band::kNothing;
    bool on = false;
    bool named = false;  // name counts
    char name[band::Song::kName] = {};
    bool filled = false;  // cells counts: what a new scene plays, else it is silent
    uint8_t cells[band::kTracks] = {};
};

bool is_edit(const cJSON *body);  // "do" is one of the words of read()
// What it asks for, checked against the song. Null, or what is wrong in words. Nothing is changed
const char *read(const cJSON *body, const band::Song &s, Edit &e);
void apply(const Edit &e, band::Song &s, Ids &ids);  // only what read() has let through for that song

// The song without its loops: {"changed": n, "repeat": true, "scenes": [{"name": "Intro", "cells":
// [0, -1, -2, ...]}], "order": [[scene, bars], ...]}. A cell is a pattern, -1 for silent, -2 for goes on
void json(Json &j, const band::Song &s, uint32_t changed);

// All that the edits above change, for undo: at most kKept bytes. 0 if there is no room
constexpr size_t kKept = 3 + band::kScenes * (band::kTracks + band::Song::kName) + band::kMostEntries * 4;
size_t keep(const band::Song &s, const Ids &ids, uint8_t *out, size_t room);
bool restore(const uint8_t *in, size_t size, band::Song &s, Ids &ids);  // false: it is not whole, nothing is changed

}  // namespace song_edit
