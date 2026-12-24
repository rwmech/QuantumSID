/*
 * loop_task.h
 * Description: runs the loops on the main board: their task, their memory and their files
 * Status: complete for loops and for a song as a MIDI file, not yet run on hardware
 * Required: looping.h, main/storage.h, ESP-IDF 5.4
 *
 * Their task is next in line after the one of the radio, on the same core. It sleeps until a note
 * of a loop is due, until somebody has played, or for 20 ms.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "cJSON.h"
#include "looping.h"

class Json;

namespace loops {

// Before the keyboard and the radio. gate: the lock of the Conductor
void start(Conductor &band, Looping::Gate &gate);
void wake();          // something was played or the clock was changed. From any task
void tick();          // housekeeping task, a few times a second: stores what has changed
void save_at_once();  // the same task, before a restart
bool playing();       // a loop plays or records

// For the web server
void state_json(Json &j);  // "loops"
size_t pattern(int track, int slot, uint8_t *out, size_t room);  // as in loops/loop_json.h
bool song_json(Json &j);      // the scenes and the order. False: no memory for it
void patterns_json(Json &j);  // which patterns of each track have notes
// Null, or what is wrong in words. changed: the number the loop has now
const char *change(const cJSON *body, uint32_t &changed, uint32_t &song);
// After a change of the clock from the page that was accepted, with the tempo and beats from
// before it, so that undo can take it back. Not with the lock of the band
void keep_clock(const cJSON *body, int tempo, int beats);
const char *edit(const uint8_t *data, size_t size, uint32_t &changed);
// A song as a MIDI file, see loops/song_json.h. A file that comes in is put at song_file(), which
// forgets the one before
uint8_t *song_file();
const char *open_song(size_t size, Json &offer);
const char *load_song(const cJSON *body, Json &left);
size_t write_song(int64_t date);  // into song_written(), 0 if it does not fit
const char *why_not_written();   // then, in words
// Songs kept on the board, see Looping::shelf(). All of the songs above and these only between
// hold_file() and let_file(), which a recovery copy may keep for a moment
void hold_file();
void let_file();
const char *shelf(const cJSON *body, Json &out);
void shelf_list(Json &j);  // "songs", "free"
size_t read_size();        // of the song that {"do": "read"} put at song_file()
const uint8_t *song_written();
int latest_us();   // the longest time a note of a loop was late so far
int stack_left();  // of its task, at the tightest moment so far

}  // namespace loops
