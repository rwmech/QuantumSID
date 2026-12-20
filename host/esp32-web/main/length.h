/*
 * length.h
 * Description: how long a song is, how that is kept in a file, and when the player goes on
 * Status: complete, tested on a PC by tests/length_test.cpp
 * Required: common/qsid_crc.h. No ESP-IDF, so that the PC can test it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

constexpr int kMaxSongs = 256;
constexpr int kLongestTyped = 3600;      // seconds
constexpr size_t kMaxLengthFile = 4096;  // both kinds are smaller

// Raise it when the scan gets better. What an older one found is then worked out again. What
// somebody typed is not touched by it.
constexpr uint8_t kScanVersion = 1;

// What the player and the page go by
struct Length {
    enum class How : uint8_t {
        Wait,   // not worked out yet
        Known,
        About,  // only the notes repeat, not every register
        None,   // it could not be worked out
        Typed   // by somebody on the page
    };
    How how = How::Wait;
    uint32_t ms = 0;
    uint32_t loop_ms = 0;  // how long the part is that comes again, 0 if it ends instead

    bool there() const { return ms != 0; }
    bool operator==(const Length &o) const { return how == o.how && ms == o.ms && loop_ms == o.loop_ms; }
};
const char *how_name(Length::How how);  // for the page

// What the scan said about one song
struct Found {
    enum End : uint8_t {
        NotYet,
        Loops,
        LoopsAbout,
        Stops,
        NotFound,
        Failed,
        OutOfTime,
        Crashed,  // the board did, while this song was in work
        Asked,    // not yet, and somebody asked for another try, so it gets more time
        kEnds
    };
    uint8_t end = NotYet;
    uint32_t ms = 0;
    uint32_t loop_ms = 0;

    bool waits() const { return end == NotYet || end == Asked; }
};
const char *end_name(uint8_t end);  // for the log and /api/stats

// All songs of one tune. Two files hold it, so that neither harms the other: one for what was
// worked out and one for what was typed. Both belong to a tune file with this size and checksum.
struct Record {
    uint32_t size;
    uint32_t crc;
    uint16_t songs;  // 1 to kMaxSongs
    Found found[kMaxSongs];
    uint16_t typed[kMaxSongs];  // seconds, 0 for none
    uint32_t spent_ms;          // of work on all of its songs so far

    Length worked_out(int song) const;  // songs count from 1
    Length of(int song) const;          // the same, or what was typed
    int next(int first) const;          // the song to work out next, `first` before all others, or 0
    bool any_typed() const;
    // After so much work. What is left then counts as not found, or a file made for it could
    // keep the board busy for half a day. What somebody asked for is left alone.
    void spend(uint32_t ms, uint32_t most);
};

std::string pack_found(const Record &r);
std::string pack_typed(const Record &r);
// Each takes a file only as a whole, and only if it is for this tune. Any byte in it may be
// wrong. If it is refused, the part of r that it is for is empty afterwards.
bool unpack_found(const std::string &file, Record &r);
bool unpack_typed(const std::string &file, Record &r);

// What is in work, for memory that a crash leaves as it was: a song that runs, or song 0 while the
// files of a tune are read or written. After power-on that memory holds anything, so there is no
// constructor, and restart() comes before everything else.
struct ScanMark {
    static constexpr uint32_t kMostCrashes = 2;
    uint32_t magic, id, song, crashes, check;

    void set(uint32_t id, int song);  // tune 0 for nothing
    // The board has started, after a crash or normally. Returns whether a tune was in work at a
    // crash. That one stays in here until the next set(), in case storing it is what crashes.
    bool restart(bool crash, uint32_t &id, int &song);
    bool too_many() const { return crashes >= kMostCrashes; }  // without a normal start in between
};

// When the player goes on to the next tune
class SongEnd {
public:
    static constexpr uint32_t kShortest = 1000;  // a click of a sound effect is no reason to race through the list

    void start() { *this = SongEnd(); }  // a song begins
    // ms is how long it has played. `go_on` is the setting, after_ms the time for tunes of
    // which the length is not known. Without go_on nothing ever ends a tune.
    bool reached(uint32_t ms, const Length &length, bool go_on, uint32_t after_ms);

private:
    bool set_ = false;
    Length length_;
    uint32_t end_ = 0;
};
