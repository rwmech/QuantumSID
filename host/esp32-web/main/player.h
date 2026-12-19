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

namespace player {

enum class Cmd : uint8_t {
    Play,      // id and song, song 0 for the file's own first song
    Song,      // another song of the tune that is loaded
    Pause,
    Resume,
    Stop,
    Next,
    Previous,
    Demo,      // the tune built into the module
    KeyStop,   // module: a key stopped the tune
    Error,     // module: the tune failed
    Lost       // module restarted or went away
};

void start();
void send(Cmd cmd, uint32_t id = 0, uint16_t song = 0);
void forget(uint32_t id);  // the tune was deleted
void to_json(Json &j, const char *key);

}  // namespace player
