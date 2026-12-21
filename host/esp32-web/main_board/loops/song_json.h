/*
 * song_json.h
 * Description: the song of the main board for the page: a MIDI file that comes in, which part
 *              goes to which instrument, what was left out, the file that goes out, play and stop
 * Status: complete for loading, saving, playing and stopping a song. The scenes and the order
 *         are not edited here yet
 * Required: common/band_midi_file.h, common/band_song.h, main/text.h, cJSON
 *
 * No hardware and no lock in here, as in loop_json.h. Every call that takes a Looper is made
 * inside its lock, and only from one task, because the file is in one place for both ways.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "band_looper.h"
#include "band_midi_file.h"
#include "band_song.h"
#include "cJSON.h"
#include "loop_json.h"
#include "text.h"

namespace song_json {

// About 3 MB, so PSRAM on an ESP32
struct Room {
    Room() : copy(store) {}
    band::Song song;
    band::MidiReader reader;
    band::MidiReader::Work work;
    uint8_t file[band::kMostFile];
    // What a file is written from, so that the loops do not wait while it is made. Nothing in
    // there plays, and only its patterns are used
    band::LoopStore store;
    band::Looper copy;
    band::Song out;
};

class Songs {
public:
    using Instrument = band::MidiReader::Instrument;

    explicit Songs(Room &room) : room_(room) { band::make_empty(room_.song); }

    // Where a file that comes in is put, and where the one that goes out is made. What was there
    // is forgotten, it is written over now
    uint8_t *file();

    // A file of `size` bytes is in file(). Null, or what is wrong in words. Then offer() says what
    // is in it, and which part would go to which of those instruments
    const char *open(size_t size, const Instrument *list, int count);
    void offer(Json &j) const;

    // {"to": [the track for each part, -1 for none], "programs": true to take its sounds too}.
    // Our own files go back where they were, and "to" is not looked at. Stops all that plays and
    // replaces all patterns and the song. voices: of each track, 0 for as many as it likes
    const char *load(const cJSON *body, const uint8_t voices[band::kTracks], band::Looper &l, band::Looper::Host &host,
                     uint64_t now);
    void left(Json &j) const;  // what load() had to leave out

    // The song as a MIDI file in file(), in three steps. The first two inside the lock of the
    // looper, the second once for each pattern, so that a note waits for no more than one of them.
    // The last outside it. date: seconds since 1970, 0 to keep the one it has. names: of the
    // instrument of each track, null for none. 0 if not even the patterns fit
    void prepare(const band::Looper &l, int64_t date, const char *const names[band::kTracks]);
    void copy(const band::Looper &l, int track, int slot);
    size_t write();

    // {"do": "song", "play": entry} or {"do": "song", "stop": true} or {"do": "song", "title": "..."}
    const char *change(const cJSON *body, band::Looper &l, uint64_t now);

    void look(const band::Looper &l, uint64_t now, loop_json::View &v) const;

private:
    Room &room_;
    bool open_ = false;  // file() holds a file that open() has read, and load() may take it
    band::MidiReader::Left left_ = {};
    int8_t to_[band::MidiReader::kParts] = {};
};

}  // namespace song_json
