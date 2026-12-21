/*
 * loop_task.h
 * Description: runs the loops on the main board: their task, their memory and their files
 * Status: complete for loops, not yet run on hardware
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
// Null, or what is wrong in words. changed: the number the loop has now
const char *change(const cJSON *body, uint32_t &changed);
const char *edit(const uint8_t *data, size_t size, uint32_t &changed);
int latest_us();   // the longest time a note of a loop was late so far
int stack_left();  // of its task, at the tightest moment so far

}  // namespace loops
