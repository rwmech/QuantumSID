/*
 * File: band_pattern.h
 * Description: A pattern: notes, knobs and wheels with their times, in a length
 *   of whole bars. The looper writes patterns by playing, the tracker shows and
 *   edits the same ones as rows.
 * Status: complete
 * Required libraries: none
 *
 * Nothing in here allocates, waits or knows about a radio or a file.
 *
 * A note is one event with a length, not a start and an end. So whatever is cut,
 * moved or deleted, there is never an end without its start, and no note hangs.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef BAND_PATTERN_H
#define BAND_PATTERN_H

#include <stddef.h>
#include <stdint.h>

#include "band_protocol.h"

namespace band {

constexpr int kMaxEvents = 1024;  // in a pattern, 8 bytes each
constexpr int kMaxPatternBars = 64;
constexpr int kMaxBeatsInBar = 32;  // as in BEAT
constexpr uint32_t kMaxPatternTicks = uint32_t{kMaxPatternBars} * kMaxBeatsInBar * kTicks;
constexpr int kColumns = 8;  // notes side by side in one row of the tracker

enum EventKind : uint8_t {
  EVENT_NOTE = 0,          // a: key, b: velocity 1 to 127
  EVENT_CONTROL = 1,       // a: controller, b: value
  EVENT_BEND = 2,          // a: low 7 bits, b: high 7 bits, as in MIDI
  EVENT_PRESSURE = 3,      // a: value
  EVENT_PROGRAM = 4,       // a: number
  EVENT_KEY_PRESSURE = 5,  // a: key, b: value
  EVENT_KINDS
};

struct Event {
  uint64_t at : 21;      // in 1/960 of a beat from the start of the pattern
  uint64_t length : 21;  // of a note, 1 at least. 0 for anything else
  uint64_t kind : 3;     // EventKind
  uint64_t column : 3;   // where the tracker shows a note. It changes nothing in the sound
  uint64_t a : 7;
  uint64_t b : 7;
};
static_assert(sizeof(Event) == 8, "kMaxEvents of them are 8 KB");

constexpr size_t kEventSize = 8;  // in a file and on the radio, little endian
void put_event(const Event &e, uint8_t *out);
// False if it makes no sense. Any 8 bytes can come in.
bool get_event(const uint8_t *p, Event &out);
bool is_good(const Event &e);
bool same(const Event &x, const Event &y);

Event make_note(uint32_t at, uint32_t length, int key, int velocity, int column = 0);
// From a channel message that is not a note. False if it is none, or a note.
bool make_event(const uint8_t msg[3], uint32_t at, Event &out);
// The message it sends, without the channel. A note sends its start.
void message_of(const Event &e, uint8_t msg[3]);
// Two that set the same thing, so that the later one counts
bool same_control(const Event &x, const Event &y);

// One event out, one in, or both
struct Edit {
  bool takes, puts;
  Event out, in;
};
constexpr int kMostEdits = 256;  // at once

// A stretch of a pattern in ticks, such as some of its bars. An event is in it when it starts in
// it, or up to kEarly before it, as a note that was played a little early. One that starts that
// little before the end of the pattern is in a span that begins at 0, as it sounds before the
// first beat of the next round. So it goes along when that bar is moved or nudged. The clips of
// audio on a track of the recorder are to be edited by spans the same way, see docs/recorder.md
struct Span {
  uint32_t from, length;
};
constexpr uint32_t kEarly = kTicks / 8;
// ticks: the length of the pattern. False also for an event behind its end
bool in_span(uint32_t at, const Span &s, uint32_t ticks);
bool fits(const Span &s, uint32_t ticks);  // not empty, and not past the end

class Pattern;
// What Pattern::lay() does: a pattern becomes `base` without the events in the spans `gone`, and
// with the events in the spans `take` of `from`, laid one after the other from `to` on: what is in
// take[0] begins at `to`, what is in take[1] right behind it, and so on. An event keeps the place
// it has in its span, so one that was early is early there too, and one that comes before 0 goes
// to the end, where it sounds before the first beat. Notes keep their length, at most `ticks`.
// When the length changes, what sounds a little before the first beat stays there, and what is
// behind the new end goes
struct Laying {
  const Pattern *base = nullptr;
  uint32_t base_ticks = 0;  // the length it has now, for the spans that go
  const Span *gone = nullptr;
  int gones = 0;
  const Pattern *from = nullptr;
  uint32_t from_ticks = 0;  // its length, for the spans that are taken
  const Span *take = nullptr;
  int takes = 0;
  uint32_t to = 0;
  uint32_t ticks = 0;  // the length it has after it, and the spans laid in it must fit
};
constexpr int kMostSpans = 64;  // in one Laying, of each kind

class Pattern {
 public:
  int count() const { return count_; }
  const Event &at(int i) const { return event_[i]; }
  int bars() const { return bars_; }
  void set_bars(int bars);  // 1 to kMaxPatternBars. Events behind the end stay
  bool empty() const { return count_ == 0; }
  bool full() const { return count_ == kMaxEvents; }

  int lower(uint32_t at) const;  // the first event at or after that time, count() if none
  // In order of time, behind those of the same time. -1: full, or it makes no sense
  int insert(const Event &e);
  void remove(int i);
  bool remove(const Event &e);  // exactly this one. False if it is not there
  // All of it or nothing, in one pass. False: an event is not there, makes no sense or lies
  // at or behind `ticks`, or there is no room
  bool can(const Edit *list, int count, uint32_t ticks) const;
  bool edit(const Edit *list, int count, uint32_t ticks);
  void set_value(int i, uint8_t a, uint8_t b) {
    event_[i].a = a & 127;
    event_[i].b = b & 127;
  }
  void clear();  // and one bar long
  void copy_from(const Pattern &other);
  void swap(Pattern &other);
  // The room of the events as bytes, for a copy in the past that is not a pattern. Its events
  // are then never looked at, and count() is 0
  static constexpr size_t kRawBytes = sizeof(Event) * kMaxEvents;
  uint8_t *raw() { return reinterpret_cast<uint8_t *>(event_); }

  // Editing --------------------------------------------------------------------
  // `ticks` is the length of the whole pattern. All return how many notes changed,
  // or -1 if it cannot be done, and then nothing has.

  // The first column where nothing sounds while this note does
  int free_column(const Event &note, uint32_t ticks) const;
  // Every note that is not on a step to the nearest one
  int quantise(uint32_t step, uint32_t ticks);
  int off_step(uint32_t step, uint32_t ticks) const;  // how many that would move
  int transpose(int by);               // with the pressure on its keys. Not if one would leave 0 to 127
  int repeat(uint32_t ticks);          // twice as long, the second half like the first
  int cut(int bars, uint32_t ticks);   // ticks: of the new, shorter length
  // What is in [from, from + length) goes to `to`, in place of what is there
  int copy(uint32_t from, uint32_t to, uint32_t length);
  void give_columns();  // to all notes, for a pattern that comes from elsewhere

  // Spans. As above, -1 if it cannot be done, and then nothing has changed
  int in(const Span &s, uint32_t ticks) const;  // how many events are in it
  // As Laying says. base and from must be other patterns than this one, and may be the same.
  // The bars stay as they are. How many events it has then, or -1: no room, or a span is outside
  int lay(const Laying &how);
  static int laid(const Laying &how);  // the same, without doing it
  // The notes in it, `strength` percent of the way to the nearest step (1 to 100). Lengths stay
  int quantise(const Span &s, uint32_t step, int strength, uint32_t ticks);
  int off_step(const Span &s, uint32_t step, int strength, uint32_t ticks) const;  // how many would move
  // All events in it, by `by` ticks, round the end. Less than a beat each way
  int nudge(const Span &s, int by, uint32_t ticks);

 private:
  struct Gone {  // a bit for each event
    uint32_t bit[kMaxEvents / 32] = {};
  };
  bool check(const Edit *list, int count, uint32_t ticks, Gone &gone) const;
  void sort();

  uint16_t count_ = 0;
  uint8_t bars_ = 1;
  Event event_[kMaxEvents] = {};
};

}  // namespace band

#endif  // BAND_PATTERN_H
