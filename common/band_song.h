/*
 * File: band_song.h
 * Description: A song: scenes, the order they are played in, tempo, and what each track is
 *   called and may do. The notes are in the patterns of the looper. And the settings of the
 *   instrument of each track, its sounds, so that the song sounds as it did
 * Status: complete
 * Required libraries: none, band_pattern.h and band_protocol.h
 *
 * A scene says for each track which of its patterns plays, that it is silent, or that it goes
 * on with what it plays. The order is a list of scenes, each with a length in bars. A pattern
 * that is shorter than that is repeated, a longer one is cut off there. A scene can have a name,
 * such as Intro.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef BAND_SONG_H
#define BAND_SONG_H

#include <stdint.h>

#include "band_pattern.h"
#include "band_protocol.h"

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
  char scene_name[kScenes][kName];  // empty for none. Those behind `scenes` are empty
};

void make_empty(Song &s);  // 120 beats a minute, 4 in a bar, no scenes
// False if a number in it is out of range. Anything can come out of a file
bool is_good(const Song &s);
int bars_of(const Song &s);  // all entries together
// For a name from outside: cut at whole characters, without control characters
void copy_text(char *to, int room, const char *from, int length);

// The settings of an instrument that belong to a song: what makes the music sound as it did, and
// not what belongs to the device. Volume, and every setting of its own that keeps a value
// (SETTING_VALUE, CHOICE, SWITCH). Never one that is pressed or moved like a wheel, nor the other
// numbers below SET_OWN: silent, the voices of a SID tune (the SID keeps those with the tune), the
// switch of its USB port and the skin. Of a MIDI bridge (UNIT_GEAR) not the channel of the gear
// and the port of its adapter either, which say how it is wired. For the SID this keeps 241 of
// its 254: volume, chip model, 6581 filter curve, transpose, the three sounds on or off and which
// they are, and all 231 settings of the three sounds. The one place where this is decided. Inline,
// so that the tests of the synth and the MIDI bridge, which build the conductor, need no more files
constexpr uint16_t kGearChannel = 16, kGearCable = 20;  // of host/midi-unit/main/member.cpp, which checks it
inline bool in_song(uint8_t unit_kind, uint16_t number, uint8_t setting_kind) {
  if (setting_kind != SETTING_VALUE && setting_kind != SETTING_CHOICE && setting_kind != SETTING_SWITCH) return false;
  if (number < SET_OWN) return number == SET_VOLUME;
  return unit_kind != UNIT_GEAR || (number != kGearChannel && number != kGearCable);
}

// What the instrument of each track was set to when the song was saved. A value is in steps above
// the lowest, as on the radio, and the lowest is kept with it, so that it means the same later
constexpr int kMostSet = 512;  // as Conductor::kMostRows on the main board
struct SetValue {
  uint16_t number;
  int16_t low;
  uint16_t value;
};
static_assert(kTracks <= 16, "tracks_of() has a bit for each");
struct Sets {
  struct Track {
    uint8_t kind;    // band::UnitKind of the instrument
    uint16_t count;  // 0: none for this track
    SetValue at[kMostSet];
  } track[kTracks];
};
void clear(Sets &s);
uint16_t tracks_of(const Sets &s);  // a bit for each track that has some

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
