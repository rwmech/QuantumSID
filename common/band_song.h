/*
 * File: band_song.h
 * Description: A song: scenes, the order they are played in, tempo, and what each track is
 *   called and may do. The notes are in the patterns of the looper.
 * Status: complete
 * Required libraries: none, band_pattern.h
 *
 * A scene says for each track which of its patterns plays, that it is silent, or that it goes
 * on with what it plays. The order is a list of scenes, each with a length in bars. A pattern
 * that is shorter than that is repeated, a longer one is cut off there.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef BAND_SONG_H
#define BAND_SONG_H

#include <stdint.h>

#include "band_pattern.h"

namespace band {

constexpr int kTracks = 12;
constexpr int kSlots = 16;  // patterns of each track
constexpr int kScenes = 32;
constexpr int kMostEntries = 128;  // in the order
constexpr int kSongBeats = 9;      // in a bar at most, as the clock of the main board has it
constexpr int kSlowest = 3000, kFastest = 30000;  // tempo in 1/100 of a beat a minute, the same

// In a scene, instead of a number of a pattern
constexpr uint8_t kNothing = 0xFF;  // the track is silent
constexpr uint8_t kGoesOn = 0xFE;   // it plays on, from where it is

struct Song {
  static constexpr int kTitle = 48, kName = 24;  // bytes of UTF-8 with the 0 at the end

  struct Track {
    char name[kName];  // of the instrument it was made with
    uint8_t voices;    // notes at once, 0 for all
    int16_t early;     // ms
    uint8_t slot;      // the pattern that is open
    bool drums;        // in the file it is on channel 10 then
  };
  struct Entry {
    uint8_t scene;
    uint8_t bars;  // 1 to 255
  };

  char title[kTitle];
  int64_t date;    // seconds since 1970, from the clock of a browser. 0: not known
  uint16_t tempo;  // 1/100 of a beat a minute
  uint8_t beats;   // in a bar
  bool repeat;     // starts over at the end
  uint8_t scenes, entries;
  Track track[kTracks];
  uint8_t scene[kScenes][kTracks];
  Entry order[kMostEntries];
};

void make_empty(Song &s);  // 120 beats a minute, 4 in a bar, no scenes
// False if a number in it is out of range. Anything can come out of a file
bool is_good(const Song &s);
int bars_of(const Song &s);  // all entries together
// For a name from outside: cut at whole characters, without control characters
void copy_text(char *to, int room, const char *from, int length);

// Where a track is in a song, entry by entry
struct Cue {
  int entry = -1;       // -1: there is none
  int64_t bar = 0;      // at which it starts, counted from where the song was started
  uint8_t slot = kNothing;  // never kGoesOn
};
// The song is started at `first` at bar 0. The cue that holds for a track at that bar: the last
// entry up to there in which it does not just go on. If that is before `first`, its bar is below 0
Cue cue_at(const Song &s, int first, int track, int64_t bar);
// The next one after that bar. At the end of a song that does not repeat it is silence with
// entry = entries, after that there is none
Cue cue_after(const Song &s, int first, int track, int64_t bar);
// Which entry plays at that bar, and at which bar that began. -1 before the start and after the end
int entry_at(const Song &s, int first, int64_t bar, int64_t &began);

}  // namespace band

#endif  // BAND_SONG_H
