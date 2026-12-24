/*
 * song_json.h
 * Description: the song of the main board for the page: a MIDI file that comes in, which part
 *              goes to which instrument, what was left out, the file that goes out, play and stop
 * Status: complete for loading, saving, editing, playing and stopping a song
 * Required: song_edit.h, common/band_midi_file.h, common/band_song.h, main/text.h, cJSON
 *
 * No hardware and no lock in here, as in loop_json.h. Every call that takes a Looper is made
 * inside its lock, and all of them only from one task, because what they work in is there once.
 * open() and stage() take no Looper and are made outside the lock, they can take a while.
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
#include "song_edit.h"
#include "text.h"

namespace song_json {

// A number for the notes and knobs of all patterns of a track, the same for the same ones. 0: there
// are none. Pattern by pattern, in the order of their slots: sum is that of those before, 0 for the
// first. A full track takes long, so not all of it under a lock
uint32_t loops_sum(const band::Pattern &p, int slot, uint32_t sum);
uint32_t loops_sum(const band::Looper &l, int track, uint16_t slots = UINT16_MAX);
// How the file has the sound of a loop: the notes at once and how early it gets them
uint32_t sound_of(uint8_t voices, int16_t early);
uint32_t sound_of(const band::Looper::Settings &s);  // as Save would write it

// About 3.5 MB, so PSRAM on an ESP32
struct Room {
    Room() : copy(store) {}
    band::Song song;
    song_edit::Ids ids;       // of the entries of its order
    band::MidiReader reader;  // of the file that came in
    band::MidiReader::Work work;
    static constexpr size_t kMore = 64;  // for what a recovery copy has in front of its MIDI file
    uint8_t file[band::kMostFile + kMore];
    // What a file is written from, and what one that comes in is read into, so that the loops do
    // not wait for either. Nothing in there plays, and only its patterns are used. Each request
    // uses it from start to end, and the web server has one task
    band::LoopRoom store;  // no past: this one has no undo
    band::Looper copy;
    band::Song out, staged;
    // The file that goes out apart from the one that came in, so that a download between sending
    // a file and loading it changes nothing
    band::MidiReader check;
    uint8_t written[band::kMostFile + kMore];
    // The settings of the instruments, see band::in_song(): those of the song that is open, from
    // the file it came from or from its last save, and those that go into a file that is written.
    // Whoever owns this keeps them up to date, see Looping. 37 KB each
    band::Sets sets, sets_out;
};

class Songs {
public:
    using Instrument = band::MidiReader::Instrument;

    explicit Songs(Room &room) : room_(room) { clear(); }

    // Where a file that comes in is put. What was there is forgotten, it is written over now
    uint8_t *file();

    // A file of `size` bytes is in file(). Null, or what is wrong in words. Then offer() says what
    // is in it, which part would go to which of those instruments, and its "serial", which load
    // has to name, so that two people who send a file each never load the other one's
    const char *open(size_t size, const Instrument *list, int count);
    void offer(Json &j) const;

    // {"serial": n, "to": [the track for each part, -1 for none], "programs": true to take its
    // sounds too}. Our own files go back where they were, and "to" is not looked at. In two steps:
    // stage() outside the lock of the looper reads it all, swap_in() inside it stops all that
    // plays and replaces all patterns and the song. voices: of each track, 0 for as many as it
    // likes. ready: a bit for each track that has an instrument now. A part can only go to one of
    // those, and what a file of ours has for the others is left out, so that it never mixes with
    // the loops an instrument brings along when it comes
    const char *stage(const cJSON *body, const uint8_t voices[band::kTracks], uint16_t ready);
    void swap_in(uint16_t ready, band::Looper &l, band::Looper::Host &host, uint64_t now);  // and the settings of the instruments
    // Between the two: loops_sum() of what the file has for a track
    uint32_t staged_sum(int track) const { return staged_ && used_[track] ? loops_sum(room_.copy, track, used_[track]) : 0; }
    // The file of `size` bytes in file() is one of ours, and it is read for staged_sum() and the next
    // one. Then nothing is staged any more
    bool peek(size_t size);
    uint32_t peeked_sum(int track) const { return used_[track] ? loops_sum(room_.copy, track, used_[track]) : 0; }
    uint32_t peeked_sound(int track) const { return sound_of(room_.staged.track[track].voices, room_.staged.track[track].early); }
    // All of that file but its loops, which are here already: scenes, order, tempo, settings of the
    // instruments and which patterns are open. Under the lock
    void take_song(band::Looper &l);
    void left(Json &j) const;  // what was left out
    bool left_out() const { return left_.parts > 0; }  // whole parts, whose instruments are not there

    // The song as a MIDI file in written(), in three steps. The first two inside the lock of the
    // looper, the second once for each pattern, so that a note waits for no more than one of them.
    // The last outside it. date: seconds since 1970, 0 to keep the one it has. names: of the
    // instrument of each track, null for none. 0 if not even the patterns fit. Only the file
    // changes: the song keeps its date, names and settings. tempo and beats: of the band, 0 to
    // keep those of the song
    void prepare(const band::Looper &l, int64_t date, const char *const names[band::kTracks], int tempo = 0, int beats = 0);
    void copy(const band::Looper &l, int track, int slot);
    size_t write();
    const uint8_t *written() const { return room_.written; }
    uint8_t *written() { return room_.written; }
    // The settings of the instruments that write() puts into the file. prepare() makes them those
    // of the song, and whoever knows the instruments puts in what they are set to now, between
    // prepare() and write(). keep_sets() makes them those of the song, after it was saved
    band::Sets &sets_out() { return room_.sets_out; }
    void keep_sets() { room_.sets = room_.sets_out; }
    const band::Sets &sets() const { return room_.sets; }  // of the song

    // {"do": "song", "play": entry, "bar": n, "changed": n}, bar and changed only if wanted, or
    // {"do": "song", "stop": true} or {"do": "song", "title": "..."}
    const char *change(const cJSON *body, band::Looper &l, uint64_t now);

    // Its scenes and its order, see song_edit.h, each change a step of the past. "changed" has to
    // be changed(), so that nobody changes what he has not seen. Null, or what is wrong in words.
    // A song that plays goes on, see Looper::song_changed()
    const char *edit(const cJSON *body, band::Looper &l, uint64_t now);
    // Another number after each change of them, by whoever. touch(): a place of the band has another
    // instrument now, so a cell of that track is not what the page showed
    uint32_t changed() const { return changed_; }
    void touch() { changed_++; }
    // It and serial() begin here, for each start of the board somewhere else, see Looper::count_from()
    void count_from(uint32_t n);
    // For the Keeper of the looper: all that edit() changes, and back
    size_t keep(uint8_t *out, size_t room) const { return song_edit::keep(room_.song, room_.ids, out, room); }
    void restore(const uint8_t *in, size_t size, band::Looper &l, uint64_t now);

    void look(const band::Looper &l, uint64_t now, loop_json::View &v) const;
    char *title() { return room_.song.title; }  // of band::Song::kTitle bytes
    const char *title() const { return room_.song.title; }
    const band::Song &song() const { return room_.song; }  // with the tempo and beats it came with
    uint32_t serial() const { return serial_; }  // of the last file that was opened
    void clear()  // a new song: no scenes, no order, no name, no settings
    {
        band::make_empty(room_.song);
        band::clear(room_.sets);
        renumber();
    }

private:
    void renumber()
    {
        song_edit::number(room_.song, room_.ids);
        changed_++;
    }
    template <typename Change>
    void rearrange(band::Looper &l, uint64_t now, Change change);

    Room &room_;
    uint32_t changed_ = 0;
    bool open_ = false;    // file() holds a file that open() has read, and stage() may take it
    bool staged_ = false;  // and stage() has made it ready for swap_in()
    uint32_t serial_ = 0;  // of the last file that was opened
    uint16_t used_[band::kTracks] = {};
    band::MidiReader::Left left_ = {};
    int8_t to_[band::MidiReader::kParts] = {};
};

}  // namespace song_json
