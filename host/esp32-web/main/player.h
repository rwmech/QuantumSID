/*
 * player.h
 * Description: plays tunes from the library on the module, with playlist, shuffle and repeat
 * Status: complete, not yet run against a module
 * Required: library.h, link.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "util.h"

namespace band {
struct TuneState;
}

namespace player {

enum class Cmd : uint8_t {
    Play,      // id and song, song 0 for the file's own first song
    Song,      // another song of the tune that is loaded
    Pause,
    Resume,
    PlayPause,  // whichever fits, the first tune if none was chosen yet
    Stop,
    Next,
    Previous,
    NextSong,  // of the same tune, the first one after the last
    Demo,      // the tune built into the module
    KeyStop,   // module: a key stopped the tune
    Error,     // module: the tune failed
    Lost       // module restarted or went away
};

void start();
bool send(Cmd cmd, uint32_t id = 0, uint16_t song = 0);  // never waits, false if there was no room
uint32_t stops();  // goes up whenever somebody asks for Stop
void forget(uint32_t id);  // the tune was deleted
void chosen(uint32_t &id, uint16_t &song);  // what plays or played last, 0 for nothing or the demo
void to_json(Json &j, const char *key);
void describe(band::TuneState &out);  // the same for the main board of a band. May wait for storage

}  // namespace player
