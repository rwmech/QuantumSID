/*
 * File: band_song.cpp
 * Description: Songs: what is in range, and which scene holds at which bar. See band_song.h
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "band_song.h"

#include <string.h>

namespace band {

namespace {

// Goes through the entries as they are played. With repeat it goes round, so that is taken out
// first: `round` is how many bars were left out
struct Walk {
  const Song &s;
  int entry;
  int64_t bar = 0;  // at which this entry begins

  Walk(const Song &song, int first, int64_t target) : s(song), entry(first) {
    const int64_t all = bars_of(s);
    // One round early, so that what holds from the round before is seen too
    if (s.repeat && all && target >= 2 * all) bar = (target / all - 1) * all;
  }
  bool there() const { return entry >= 0 && entry < s.entries; }
  void next() {
    bar += s.order[entry].bars;
    if (++entry == s.entries && s.repeat) entry = 0;
  }
};

uint8_t slot_in(const Song &s, int entry, int track) { return s.scene[s.order[entry].scene][track]; }

}  // namespace

void make_empty(Song &s) {
  memset(&s, 0, sizeof(s));
  s.tempo = 12000;
  s.beats = 4;
  memset(s.scene, kNothing, sizeof(s.scene));
}

void clear(Sets &s) {
  for (Sets::Track &t : s.track) {
    t.kind = 0;
    t.count = 0;
  }
}

uint16_t tracks_of(const Sets &s) {
  uint16_t bits = 0;
  for (int i = 0; i < kTracks; i++) bits = static_cast<uint16_t>(bits | (s.track[i].count ? 1u << i : 0u));
  return bits;
}

bool is_good(const Song &s) {
  if (s.tempo < kSlowest || s.tempo > kFastest || s.beats < 1 || s.beats > kSongBeats) return false;
  if (s.scenes > kScenes || s.entries > kMostEntries) return false;
  if (memchr(s.title, 0, sizeof(s.title)) == nullptr) return false;
  for (const Song::Track &t : s.track) {
    if (memchr(t.name, 0, sizeof(t.name)) == nullptr) return false;
    if (t.voices > 24 || t.early < -500 || t.early > 500 || t.slot >= kSlots) return false;
  }
  for (int i = 0; i < s.scenes; i++) {
    for (const uint8_t slot : s.scene[i]) {
      if (slot >= kSlots && slot != kNothing && slot != kGoesOn) return false;
    }
    if (memchr(s.scene_name[i], 0, sizeof(s.scene_name[i])) == nullptr) return false;
  }
  for (int i = 0; i < s.entries; i++) {
    if (s.order[i].scene >= s.scenes || s.order[i].bars == 0) return false;
  }
  return true;
}

int bars_of(const Song &s) {
  int bars = 0;
  for (int i = 0; i < s.entries; i++) bars += s.order[i].bars;
  return bars;
}

void copy_text(char *to, int room, const char *from, int length) {
  int n = 0;
  for (int i = 0; i < length && from[i];) {
    const uint8_t c = static_cast<uint8_t>(from[i]);
    // How many bytes this character should have. One that is broken or not UTF-8 is left out
    int size = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
    if (size == 0 || i + size > length) {
      i++;
      continue;
    }
    bool whole = true;
    for (int k = 1; k < size; k++) whole = whole && (static_cast<uint8_t>(from[i + k]) & 0xC0) == 0x80;
    if (whole && size == 3) {  // no second way to write a shorter one, and no half of a pair
      const uint8_t next = static_cast<uint8_t>(from[i + 1]);
      whole = !(c == 0xE0 && next < 0xA0) && !(c == 0xED && next >= 0xA0);
    }
    if (whole && size == 4) {
      const uint8_t next = static_cast<uint8_t>(from[i + 1]);
      whole = !(c == 0xF0 && next < 0x90) && !(c == 0xF4 && next >= 0x90);
    }
    if (!whole || c < 0x20 || c == 0x7F) {
      i++;
      continue;
    }
    if (n + size >= room) break;
    for (int k = 0; k < size; k++) to[n++] = from[i + k];
    i += size;
  }
  while (n && to[n - 1] == ' ') n--;
  memset(to + n, 0, static_cast<size_t>(room - n));
}

Cue cue_at(const Song &s, int first, int track, int64_t bar) {
  Cue found;
  if (bar < 0) return found;
  Walk w(s, first, bar);
  for (; w.there() && w.bar <= bar; w.next()) {
    const uint8_t slot = slot_in(s, w.entry, track);
    if (slot != kGoesOn) found = {w.entry, w.bar, slot};
  }
  if (!w.there() && s.entries && w.bar <= bar) found = {s.entries, w.bar, kNothing};
  if (found.entry >= 0) return found;
  // Started in the middle of the song, at an entry where it goes on: with what it would play by then
  int64_t before = 0;
  for (int i = first - 1; i >= 0 && i < s.entries; i--) {
    before -= s.order[i].bars;
    const uint8_t slot = slot_in(s, i, track);
    if (slot != kGoesOn) return {i, before, slot};
  }
  return found;
}

Cue cue_after(const Song &s, int first, int track, int64_t bar) {
  Walk w(s, first, bar);
  // Past that bar, a round in which the track only goes on says that it always will
  for (int past = 0; w.there() && past <= s.entries; w.next()) {
    if (w.bar <= bar) continue;
    past++;
    const uint8_t slot = slot_in(s, w.entry, track);
    if (slot != kGoesOn) return {w.entry, w.bar, slot};
  }
  if (!w.there() && s.entries && w.bar > bar) return {s.entries, w.bar, kNothing};
  return {};
}

int entry_at(const Song &s, int first, int64_t bar, int64_t &began) {
  if (bar < 0) return -1;
  for (Walk w(s, first, bar); w.there() && w.bar <= bar; w.next()) {
    if (bar < w.bar + s.order[w.entry].bars) {
      began = w.bar;
      return w.entry;
    }
  }
  return -1;
}

}  // namespace band
