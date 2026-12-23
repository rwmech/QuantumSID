/*
 * File: band_midi_file.h
 * Description: A song as a standard MIDI file, and any other MIDI file as a song
 * Status: complete
 * Required libraries: none, band_looper.h and band_song.h
 *
 * What is written is a file of type 1 with 960 ticks in a beat: one track with the tempo, then
 * one for each instrument with all that it plays from the first bar to the last. Any program can
 * open it. What MIDI has no words for, the patterns, scenes and their order, goes into the first
 * track as events that other programs skip (FF 7F). There is no second format, the board keeps
 * its songs like this too.
 *
 * Read again, the patterns come back as they were, if the notes are still those that were
 * written. A number made from all notes tells. If another program has changed them, the notes
 * count, and the file is read like one from anywhere else.
 *
 * The settings of the instrument of each track (band::Sets, what band::in_song() keeps) go into
 * that chunk too, one record for each track. They are read back only with the patterns, from a
 * file that is ours(). A file without them, or one of before, has none, and nothing is set.
 *
 * The names of the scenes go into it too, in one record, and are left out the same way.
 *
 * A file from anywhere else is a list of parts, one for each channel of each of its tracks.
 * Somebody says which part goes to which instrument, or takes what propose() says. It is cut
 * into pieces of 4 to 64 bars, and pieces that are the same become one pattern. What does not
 * fit is counted, so that it can be said.
 *
 * Nothing in a file is trusted. Nothing in here allocates. The large pieces are handed in.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef BAND_MIDI_FILE_H
#define BAND_MIDI_FILE_H

#include <stddef.h>
#include <stdint.h>

#include "band_looper.h"
#include "band_song.h"

namespace band {

// Our own data is in a chunk of its own type at the end of the file: QBnd, a version byte, then
// records of a length in 4 bytes (big end first) and as many bytes, the first of them a letter.
// The Standard MIDI File text says readers must skip chunk types they do not know: "Your programs
// should EXPECT alien chunks and treat them as if they weren't there." Checked in a transcription
// of it (David Back's SMF 1.1 text, midimusic.github.io/tech/midispec.html), because the original
// of the MIDI Association is behind a login.
constexpr uint8_t kOwnChunk[4] = {'Q', 'B', 'n', 'd'};
constexpr uint8_t kOwnVersion = 1;
// Files written before 2026-12-21 had the same records as FF 7F events, which want the number of
// a manufacturer first. 7D is meant for non-commercial use that is not made public, so it is only
// read now, never written
constexpr uint8_t kOwnMark[] = {0x7D, 'Q', 'B', 'a', 'n', 'd', 1};  // the last one is the version

constexpr size_t kMostFile = 512 * 1024;

// What a track sends from the start of a song to its end, in order, an end before a start. The
// same that the looper plays, but for its limits on one tick and on notes at once. A song without
// an order is the loops that are open, once as long as the longest.
class MidiOut {
 public:
  virtual ~MidiOut() = default;
  virtual bool send(uint32_t tick, const uint8_t msg[3]) = 0;  // false: enough
};
int bars_to_play(const Looper &l, const Song &s);
void play_through(const Looper &l, const Song &s, int track, int bars, MidiOut &out);

// The size, or 0 if the patterns alone are more than fits. If there is no room for all the song
// written out, other programs get the first `bars` of it, and here nothing is lost. sets: of the
// instruments, null for none
size_t write_midi(const Looper &l, const Song &s, class MidiReader &reader, uint8_t *out, size_t room, int &bars,
                  const Sets *sets = nullptr);

class MidiReader {
 public:
  static constexpr int kParts = 48;
  struct Part {
    char name[Song::kName];
    uint16_t chunk;
    uint8_t channel;    // from 0. 9 are drums
    int8_t own;         // the track it was written for, if we wrote it. -1 if not
    uint32_t notes;
    uint8_t lowest, highest;
    uint8_t at_once;    // notes
    int16_t program;    // the first one, -1 if none
  };

  // What was left out, or is played in another way
  struct Left {
    uint32_t notes;     // no room for them
    uint32_t values;    // of knobs, the same
    uint32_t bars;      // at the end
    uint32_t parts;     // with notes, that went to no instrument
    uint32_t crowded;   // notes that end early because the instrument has only so many voices
    uint32_t tempos;    // changes of tempo. The whole song has the one of its first note
    uint32_t beats;     // changes of the beats in a bar, the same
    bool programs;      // the file chooses sounds, and they were not asked for
  };

  // An instrument that a part can go to
  struct Instrument {
    uint8_t track;
    bool drums;
    const char *name;
  };

  // Room for load(), 481 KB
  struct Work {
    static constexpr int kMostRaw = 40000;
    struct Raw {
      uint32_t at, length;
      uint8_t track, kind, a, b;
    };
    Raw raw[kMostRaw];
    int count;
    uint8_t row[kMostEntries][kTracks];  // which piece each track plays in each section
  };

  // The data has to stay until the last call. Null, or what is wrong in words
  const char *open(const uint8_t *data, size_t size);

  bool ours() const { return ours_; }        // as it was written here, with all patterns
  bool changed() const { return changed_; }  // written here, but the notes are others now
  bool cut_short() const { return cut_; }    // the file ends in the middle, or a part of it makes no sense
  int parts() const { return parts_; }
  const Part &part(int i) const { return part_[i]; }
  const char *title() const { return title_; }
  int tempo() const { return tempo_; }  // 1/100 of a beat a minute
  int beats() const { return beats_; }
  int bars() const { return bars_; }
  int64_t date() const { return date_; }  // only of our own ones, 0 if it is not known
  // The settings of the instruments, of a file that is ours(). False, and none, if it is not, or
  // one of its records of them makes no sense. Their numbers and values are only checked for what
  // fits in a record: the main board checks them against what each instrument offers
  bool sets(Sets &out) const;

  // Which part goes where: -1 for nowhere. One of ours to its own track, channel 10 to the drums,
  // then by name, then the parts with the most notes first
  void propose(const Instrument *list, int count, int8_t to[kParts]) const;

  // Stops all that plays and replaces all patterns and the song. Only after open() went well.
  // voices: how many each instrument can play at once, 0 if that is enough for anything
  // If ours(). False, and nothing is changed, if it is not
  bool load(Looper &l, Looper::Host &host, uint64_t now, Song &s, Left &left);
  void load(const int8_t to[kParts], bool programs, const uint8_t voices[kTracks], Work &work, Looper &l,
            Looper::Host &host, uint64_t now, Song &s, Left &left);

  // The same in two steps, so that the long one needs no lock of the looper that plays. stage()
  // reads the file and puts its patterns into `into`, which nothing plays, and says which slots of
  // each track it used. Patterns of `into` that are not used stay as they were. Then swap_in(),
  // inside the lock, stops all, takes those patterns and the song. Tracks not in `ready` (a bit
  // for each) are left out and counted as parts
  bool stage(Looper &into, Song &s, Left &left, uint16_t used[kTracks]);
  void stage(const int8_t to[kParts], bool programs, const uint8_t voices[kTracks], Work &work, Looper &into, Song &s,
             Left &left, uint16_t used[kTracks]);
  static void swap_in(const Looper &from, const uint16_t used[kTracks], uint16_t ready, const Song &staged, Looper &l,
                      Looper::Host &host, uint64_t now, Song &s, Left &left);

 private:
  friend size_t write_midi(const Looper &, const Song &, MidiReader &, uint8_t *, size_t, int &, const Sets *);
  struct Found {  // one event, with the time in our ticks
    uint16_t chunk;
    uint8_t channel, kind, a, b;
    uint32_t at, length;
  };
  template <typename OnEvent, typename OnMeta>
  void walk(OnEvent &&on_event, OnMeta &&on_meta);
  template <typename OnEvent, typename OnMeta>
  void walk_chunk(const uint8_t *p, const uint8_t *end, int chunk, OnEvent &&on_event, OnMeta &&on_meta);
  int find_part(int chunk, int channel) const;
  void own_event(const uint8_t *p, size_t size);   // FF 7F, as files before 2026-12-21 have them
  void own_record(const uint8_t *p, size_t size);  // without the mark, from its letter on
  void own_chunks();
  uint32_t own_crc() const;
  bool own_is_whole();
  bool read_head(Song &s) const;
  void read_names(Song &s) const;
  bool read_pattern(int i, int &track, int &slot);
  uint64_t piece(const Work &w, int track, uint32_t from, uint32_t until, int bars, int &next, Left &left);
  bool cut_up(Work &w, int bars, int sections, Left &left, Looper *l);

  const uint8_t *data_ = nullptr;
  size_t size_ = 0;
  size_t first_chunk_ = 0;
  int64_t mul_ = 1, div_ = 1;  // from ticks of the file to ours
  bool ours_ = false, changed_ = false, cut_ = false;
  int parts_ = 0, tempo_ = 12000, beats_ = 4, bars_ = 0;
  uint32_t tempos_ = 0, beat_changes_ = 0, more_parts_ = 0;
  int64_t date_ = 0;
  uint64_t sum_ = 0;  // of all notes and knobs
  char title_[Song::kTitle] = {};
  Part part_[kParts] = {};

  // Our own events
  size_t head_ = 0, head_size_ = 0, end_ = 0;  // where in the file, 0 if not there
  int8_t chunk_track_[256] = {};  // for each MTrk chunk, as kMostChunks: the track it was written for, -1 if none
  int patterns_ = 0;
  struct Place {
    size_t at, size;
  } place_[kTracks * kSlots] = {};
  bool odd_ = false;  // one of them makes no sense
  struct Place set_place_[kTracks] = {};  // the record of the settings of each track, at 0 if none
  bool sets_odd_ = false;  // one of those makes no sense, or there are two for one track
  struct Place names_ = {};  // the record of the names of the scenes, at 0 if none
  bool names_odd_ = false;   // there are two
  uint32_t crc_ = 0;  // as the file says

  // While a chunk is read: the keys that are down
  struct Down {
    uint32_t at;
    uint8_t velocity;
    bool on;
  } down_[16][128] = {};
  int16_t last_[128] = {};  // the value each knob had, while a song is put together
  Pattern piece_;
  Song head_song_;  // our own head as open() found it, for load()
  uint64_t held_[16][2] = {};  // a bit for each key of down_ that was struck in this chunk
};

}  // namespace band

#endif  // BAND_MIDI_FILE_H
