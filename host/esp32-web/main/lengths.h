/*
 * lengths.h
 * Description: works out how long the tunes are, in the background, and keeps the results
 * Status: complete, tested on a PC by tests/board_test.cpp, not yet run on the board
 * Required: library.h, length.h, engine/tune_length.h, PSRAM
 *
 * A .sid file does not say how long it plays. So each song is run once without sound, see
 * engine/README.md. That takes seconds, and a minute at most, so a task does it whenever the
 * board has nothing else to do.
 *
 * If the board crashes meanwhile, the song in work counts as crashed and is not tried again by
 * itself. After the second such restart nothing is worked out, and no file read for it, until the
 * board starts normally.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "length.h"
#include "util.h"

namespace lengths {

void start();  // once the library is ready

// Of one song, from any task. The first time for a tune this reads its files.
Length of(uint32_t id, int song);

// What somebody typed for a song, in seconds. 0 goes back to what was worked out. Returns
// null, or what is wrong in words for the page.
// 0 also lets a song that ran out of time, or crashed the board, have another try with more time.
const char *type(uint32_t id, int song, int seconds);

// While one of these exists nothing is worked out, and its memory is free. What was found so
// far is saved. The song that was cut off starts again later.
class Hold {
public:
    Hold();
    ~Hold();
    void keep() { kept_ = true; }  // until the board restarts
    Hold(const Hold &) = delete;
    Hold &operator=(const Hold &) = delete;

private:
    bool kept_ = false;
};

bool songs_json(Json &j, uint32_t id);  // for the dialog, false if there is no such tune
void stats_json(Json &j, const char *key);
uint32_t run_time();  // of the task in us. It only takes time nobody wants, so it is no load

uint32_t files_serial();  // goes up when the space in the storage should be counted again

// For a tune that the main board of a band starts, and before that while it waits for its time:
// nothing is worked out for the next second, as after a key. From any task, and it never waits.
void stand_back();

int turn();  // what the task does all the time: a little work, and then how many ms to rest

}  // namespace lengths
