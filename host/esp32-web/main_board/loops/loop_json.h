/*
 * loop_json.h
 * Description: the loops of the main board as the page gets them, and what the page asks for
 * Status: complete for loops. The song is in song_json.h, which fills in View::song
 * Required: common/band_looper.h, main/text.h, cJSON
 *
 * No hardware and no lock in here, as in band_json.h. Whoever calls what takes a Looper holds
 * its lock. state() works on a copy, because building text takes too long to hold up a note.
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

namespace loop_json {

struct View {
    struct Track {
        band::Looper::State state;
        uint8_t slot, bars, voices;
        bool mute, solo, taken, lost;
        int events;
        uint32_t changed;  // another number whenever the page has to ask for the pattern again
        int64_t origin;    // the tick of the band at which the loop started, or the take starts
        uint8_t lead;      // bars of lead-in of the take, 0 for none
        bool key;          // the take waits for the first key
        int32_t early;
        bool ready = true;  // false while what is kept of it is still to be read
        bool there = true;  // somebody to play it
    };
    Track track[band::kTracks];
    bool first_key, stay;
    uint8_t lead_in, new_bars;
    bool metronome = false;  // the page clicks whenever the clock runs
    bool kept = true;   // over a restart
    uint32_t patterns = 0;  // another number after any change of any pattern, see patterns()
    struct Past {       // of the whole song, for undo and redo
        int undos = 0, redos = 0;
        uint32_t changes = 0;  // another number after each change of it
        bool has_undo = false, has_redo = false;
        band::Looper::Step undo, redo;  // what they would do
    } past;
    struct Song {       // filled in by song_json.h
        bool playing = false, repeat = false;
        uint32_t changed = 0;  // another number after each change of its scenes and its order
        int scenes = 0, entries = 0, bars = 0;
        int entry = -1;      // that plays now, -1 for none
        int64_t began = 0;   // the tick of the band at which that entry began
        char title[band::Song::kTitle] = {};
        // Of the songs kept on the board: the name of the one that is open, "" for a new one, and
        // the recovery copies that wait for an answer, the newest first: from before a restart, or of
        // what was dropped without saving it. The copy of what is open is not among them
        char name[band::Song::kTitle] = {};
        bool unsaved = false;
        struct Copy {
            uint32_t id = 0;  // 0: none
            bool dropped = false;
            char name[band::Song::kTitle] = {};
        } copies[2];
        bool keeps = true;    // the storage has room for a copy of what is open
        uint32_t over = 0;    // the waiting copy that the next one takes the place of, 0 while there is a free place
        uint32_t opened = 0;  // another number once another song is open
        int missings = 0;     // instruments whose loops the song has and that are not here
        char missing[band::kTracks][band::Song::kName] = {};
        uint16_t sounds = 0;  // a bit for each track whose instrument has its settings kept in the song
    } song;
};

void look(const band::Looper &l, uint64_t now, View &v);
void state(Json &j, const char *key, const View &v);

// A pattern as bytes: changed (4), events (2), bars (1), beats in a bar (1), then 8 for each
// event, see put_event(). Little endian. 0 if there is no such pattern or no room for it.
constexpr size_t kHead = 8;
constexpr size_t kMostBytes = kHead + band::kMaxEvents * band::kEventSize;
size_t pattern(const band::Looper &l, int track, int slot, uint8_t *out, size_t room);

// Which patterns of a track have notes: [[slot, bars, events, changed], ...]. For all tracks one
// after the other, each inside the lock for a moment, and the text is built outside it
struct Filled {
    struct Row {
        uint8_t slot, bars;
        uint16_t events;
        uint32_t changed;
    } row[band::kSlots];
    int count = 0;
};
void filled(const band::Looper &l, int track, Filled &out);
void state(Json &j, const Filled &f);

// What the page asks for. Null, or what is wrong in words. {"do": "undo"} and {"do": "redo"} are of
// the whole song and name no track. They name the number of the past that the page has seen
// ("past"), and are refused if it has changed since, so that nobody takes back what he has not seen
const char *change(band::Looper &l, band::Looper::Host &host, const cJSON *body, uint64_t now);
// {"do": "hear", "track", "key", "velocity"}: a page wants to hear a note, on the channel of that loop. Only
// while the band stands still and nothing records or waits to, and it changes no loop. msg: the note, which
// whoever asks this also ends, kHeardUs later. Null, or why not in words
constexpr int64_t kHeardUs = 300000;
const char *hear(const band::Looper &l, const cJSON *body, uint8_t msg[3]);
// The number for the answer to that request: of the pattern that it names as "slot", or of the open
// one. The track has to be one there is. The page edits patterns that are not open, and its next
// edit of the same one needs this number
uint32_t answer(const band::Looper &l, const cJSON *body, int track);

// Events to take out and to put in, all of them or none: track (1), slot (1), how many (2), the
// number the loop had when they were made (4), the id of the instrument (6, not looked at here),
// 1 if the last edit goes on, as while a key is held down (1), song_byte() or 0 (1), then for each one flags
// (1: takes one out, 2: puts one in) and both events (8 and 8).
constexpr size_t kEditHead = 16, kEditUnit = 8, kEditSize = 1 + 2 * band::kEventSize;
constexpr size_t kMostEditBytes = kEditHead + band::kMostEdits * kEditSize;
const char *edit(band::Looper &l, const uint8_t *data, size_t size);

// A page may be a moment behind when another page opens another song. So a request can name the song it
// was made for, by the number the state has as "opened": as "opened" in the body, and in the head of an
// edit, where there is one byte left, as this. Without it, or with 0, it is for whatever is open
constexpr size_t kEditSong = 15;
constexpr uint8_t song_byte(uint32_t opened) { return static_cast<uint8_t>(opened % 255 + 1); }
const char *other_song(const cJSON *body, uint32_t opened);
const char *other_song(const uint8_t *head, uint32_t opened);

}  // namespace loop_json
