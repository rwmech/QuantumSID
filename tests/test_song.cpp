/*
 * File: test_song.cpp
 * Description: Songs and MIDI files: the order of scenes, the looper playing a song against the
 *   same song written out, files written and read again, files from elsewhere, broken files
 * Status: complete
 * Required libraries: none, test.h. The Windows API or POSIX mmap, for memory that cannot be read
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "band_looper.h"
#include "band_midi_file.h"
#include "band_song.h"
#include "qsid_crc.h"
#include "test.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

using band::Event;
using band::Looper;
using band::LoopStore;
using band::make_note;
using band::MidiReader;
using band::Pattern;
using band::Song;

namespace {

constexpr int kTempo = 12000;

// Tick, status, and what follows it
using Note = std::tuple<int64_t, int, int, int>;

struct Heard : band::MidiOut {
  std::vector<Note> all;
  bool send(uint32_t tick, const uint8_t msg[3]) override {
    all.push_back({tick, msg[0] & 0xF0, msg[1], msg[2]});
    return true;
  }
};

struct Rig : Looper::Host {
  std::unique_ptr<LoopStore> store{new LoopStore};
  Looper looper{*store};
  Song song;
  uint64_t now = 1000000, zero = 0;
  bool running = false;
  int beats = 4;
  std::vector<std::pair<int, Note>> sent;

  Rig() {
    band::make_empty(song);
    tell();
  }
  void send(int track, const uint8_t msg[3], uint64_t at) override {
    const int64_t early = looper.settings(track).early;
    const double tick = (static_cast<double>(at) + static_cast<double>(early) - static_cast<double>(zero)) * 960 / 500000;
    sent.push_back({track, {static_cast<int64_t>(tick + 0.01), msg[0] & 0xF0, msg[1], msg[2]}});
  }
  void run_clock(uint64_t beat_0) override {
    zero = beat_0;
    running = true;
    tell();
  }
  void tell() {
    const uint64_t n = running && now > zero ? (now - zero) / 500000 : 0;
    looper.beat({running, zero + n * 500000, static_cast<uint32_t>(n), kTempo, static_cast<uint8_t>(beats)}, now, *this);
  }
  void halt() {
    running = false;
    tell();
  }
  void until(uint64_t to, uint64_t step = 4000) {
    while (now < to) {
      now = std::min(now + step, to);
      looper.tick(now, *this);
    }
  }
  std::vector<Note> of(int track) const {
    std::vector<Note> v;
    for (const auto &s : sent) {
      if (s.first == track) v.push_back(s.second);
    }
    return v;
  }
};

void fill(Pattern &p, test::Random &random, int notes, int bars, int beats) {
  const uint32_t length = static_cast<uint32_t>(bars * beats * 960);
  p.clear();
  p.set_bars(bars);
  for (int i = 0; i < notes; i++) {
    const uint32_t long_one = random.below(6) ? 900 : length;
    p.insert(make_note(random.below(length), 1 + random.below(long_one), 36 + static_cast<int>(random.below(48)), 1 + static_cast<int>(random.below(127))));
  }
  for (int i = 0; i < notes / 3; i++) {
    const uint8_t kinds[4][3] = {{0xB0, 64, static_cast<uint8_t>(random.below(2) * 127)}, {0xE0, static_cast<uint8_t>(random.below(128)), static_cast<uint8_t>(random.below(128))},
                                 {0xB0, 74, static_cast<uint8_t>(random.below(128))}, {0xD0, static_cast<uint8_t>(random.below(128)), 0}};
    Event e;
    band::make_event(kinds[random.below(4)], random.below(4) ? random.below(length) : 0, e);
    p.insert(e);
  }
  p.give_columns();
}

void random_song(Rig &rig, test::Random &random, int tracks, int entries) {
  Song &s = rig.song;
  band::make_empty(s);
  s.beats = static_cast<uint8_t>(rig.beats);
  s.scenes = static_cast<uint8_t>(1 + random.below(5));
  s.entries = static_cast<uint8_t>(entries);
  for (int t = 0; t < tracks; t++) {
    for (int slot = 0; slot < 4; slot++) fill(rig.store->pattern[t][slot], random, 6 + static_cast<int>(random.below(14)), 1 + static_cast<int>(random.below(4)), rig.beats);
    for (int i = 0; i < s.scenes; i++) {
      const uint32_t what = random.below(6);
      s.scene[i][t] = what < 4 ? static_cast<uint8_t>(what) : what == 4 ? band::kNothing : band::kGoesOn;
    }
  }
  for (int i = 0; i < entries; i++) s.order[i] = {static_cast<uint8_t>(random.below(s.scenes)), static_cast<uint8_t>(1 + random.below(5))};
  const char *const names[5] = {"Intro", "", "Stro\xC3\xB6mung 2", "12345678901234567890123", "Outro"};
  for (int i = 0; i < s.scenes; i++) strcpy(s.scene_name[i], names[i]);
}

// As an edit that leaves every entry where it is
Looper::Moved all_stay(int count) {
  Looper::Moved m;
  m.count = count;
  for (int i = 0; i < band::kMostEntries; i++) m.to[i] = i < count ? static_cast<uint8_t>(i) : band::kNothing;
  return m;
}

// What an order is changed to, with where each entry came from. -1: it is new
struct Order {
  std::vector<Song::Entry> entry;
  std::vector<int> from;

  explicit Order(const Song &s) : entry(s.order, s.order + s.entries) {
    for (int i = 0; i < s.entries; i++) from.push_back(i);
  }
  void insert(int at, Song::Entry e) {
    entry.insert(entry.begin() + at, e);
    from.insert(from.begin() + at, -1);
  }
  void erase(int at) {
    entry.erase(entry.begin() + at);
    from.erase(from.begin() + at);
  }
  Looper::Moved write(Song &s) const {
    Looper::Moved m = all_stay(0);
    m.count = s.entries;
    for (size_t i = 0; i < entry.size(); i++) {
      s.order[i] = entry[i];
      if (from[i] >= 0) m.to[from[i]] = static_cast<uint8_t>(i);
    }
    s.entries = static_cast<uint8_t>(entry.size());
    return m;
  }
};

// In the order of time, and what is on one tick in an order that does not matter
void sort_ticks(std::vector<Note> &v) { std::sort(v.begin(), v.end()); }

}  // namespace

TEST(song_finds_its_place) {
  // Against a walk from bar to bar
  for (uint32_t seed = 1; seed <= 200; seed++) {
    test::Random random(seed);
    Song s;
    band::make_empty(s);
    s.scenes = 4;
    s.repeat = random.below(2);
    s.entries = static_cast<uint8_t>(1 + random.below(6));
    for (int i = 0; i < 4; i++) s.scene[i][0] = random.below(2) ? static_cast<uint8_t>(random.below(16)) : random.below(3) ? band::kGoesOn : band::kNothing;
    for (int i = 0; i < s.entries; i++) s.order[i] = {static_cast<uint8_t>(random.below(4)), static_cast<uint8_t>(1 + random.below(3))};
    const int first = static_cast<int>(random.below(s.entries));
    struct Step {
      int entry;
      int64_t began;
    };
    std::vector<Step> bars;  // for each bar
    for (int e = first; bars.size() < 100;) {
      if (e == s.entries) {
        if (!s.repeat) break;
        e = 0;
      }
      const int64_t began = static_cast<int64_t>(bars.size());
      for (int i = 0; i < s.order[e].bars; i++) bars.push_back({e, began});
      e++;
    }
    const int64_t all = static_cast<int64_t>(bars.size());
    const auto slot_of = [&](int e) { return s.scene[s.order[e].scene][0]; };
    band::Cue holds;
    int64_t back = 0;
    for (int e = first - 1; e >= 0 && holds.entry < 0; e--) {
      back -= s.order[e].bars;
      if (slot_of(e) != band::kGoesOn) holds = {e, back, slot_of(e)};
    }
    int64_t began = 0;
    CHECK_EQ(band::entry_at(s, first, -1, began), -1);
    for (int64_t b = 0; b < (s.repeat ? 60 : all + 3); b++) {
      const bool there = b < all;
      if (there && bars[static_cast<size_t>(b)].began == b && slot_of(bars[static_cast<size_t>(b)].entry) != band::kGoesOn) {
        holds = {bars[static_cast<size_t>(b)].entry, b, slot_of(bars[static_cast<size_t>(b)].entry)};
      }
      if (b == all) holds = {s.entries, b, band::kNothing};
      const band::Cue got = band::cue_at(s, first, 0, b);
      CHECK(got.entry == holds.entry && (got.entry < 0 || (got.bar == holds.bar && got.slot == holds.slot)));
      CHECK_EQ(band::entry_at(s, first, b, began), there ? bars[static_cast<size_t>(b)].entry : -1);
      if (there) CHECK_EQ(began, bars[static_cast<size_t>(b)].began);
      band::Cue next;
      for (int64_t k = b + 1; k < all && next.entry < 0; k++) {
        const Step &x = bars[static_cast<size_t>(k)];
        if (x.began == k && slot_of(x.entry) != band::kGoesOn) next = {x.entry, k, slot_of(x.entry)};
      }
      if (next.entry < 0 && !s.repeat && b < all) next = {s.entries, all, band::kNothing};
      const band::Cue after = band::cue_after(s, first, 0, b);
      CHECK(after.entry == next.entry && (after.entry < 0 || (after.bar == next.bar && after.slot == next.slot)));
    }
  }
}

TEST(song_names_from_outside) {
  char name[8];
  const auto is = [&](const char *from, const char *wanted) {
    band::copy_text(name, sizeof(name), from, static_cast<int>(strlen(from)));
    return strcmp(name, wanted) == 0;
  };
  CHECK(is("Bass", "Bass"));
  CHECK(is("A longer one", "A longe"));
  CHECK(is("B\xC3\xA4\xC3\xA4\xC3\xA4\xC3\xA4", "B\xC3\xA4\xC3\xA4\xC3\xA4"));  // no half of one at the end
  CHECK(is("\x01" "a\x7F" "b\n  ", "ab"));
  CHECK(is("a\xE4" "b\xC3", "ab"));          // not UTF-8
  CHECK(is("a\xC0\xAF" "b\xED\xA0\x80" "c", "abc"));  // a second way to write /, and half of a pair
  band::copy_text(name, sizeof(name), "ab\0cd", 5);
  CHECK(strcmp(name, "ab") == 0);
}

TEST(song_plays_as_it_is_written) {
  // The looper against play_through(), which has no clock, no lead and no limits
  for (uint32_t seed = 1; seed <= 40; seed++) {
    test::Random random(seed * 77);
    Rig rig;
    rig.beats = seed % 3 == 0 ? 3 : 4;
    rig.tell();
    random_song(rig, random, 4, 1 + static_cast<int>(random.below(8)));
    const int32_t early[4] = {0, 120000, -90000, 500000};
    for (int t = 0; t < 4; t++) {
      Looper::Settings s;
      s.early = early[t];
      s.lead = t * 10000;
      rig.looper.set(t, s, rig.now, rig);
    }
    rig.looper.play_song(&rig.song, 0, rig.now);
    rig.run_clock(rig.now + 700000);
    const int bars = band::bars_of(rig.song);
    rig.until(rig.zero + static_cast<uint64_t>(bars * rig.beats) * 500000 - 1000000, 3000 + random.below(9000));
    CHECK(rig.looper.song() != nullptr);
    rig.until(rig.zero + static_cast<uint64_t>(bars * rig.beats) * 500000 + 1000000);
    CHECK(rig.looper.song() == nullptr);
    for (int t = 0; t < 4; t++) {
      Heard want;
      band::play_through(rig.looper, rig.song, t, bars, want);
      std::vector<Note> got = rig.of(t);
      sort_ticks(got);
      sort_ticks(want.all);
      CHECK_EQ(got.size(), want.all.size());
      CHECK(got == want.all);
      CHECK_EQ(rig.looper.part(t).sounding(), 0);
      CHECK_EQ(rig.looper.part(t).jumps(), 0);
    }
  }
}

TEST(song_rings_over_the_line) {
  // A note that is longer than its scene ends where it should, and a pattern cut off leaves nothing
  for (const int bars : {1, 2, 3}) {
    Rig rig;
    rig.store->pattern[0][0].set_bars(2);
    rig.store->pattern[0][0].insert(make_note(0, 100, 50, 90));
    rig.store->pattern[0][0].insert(make_note(2880, 2880, 60, 90));
    rig.store->pattern[0][0].insert(make_note(7200, 1440, 62, 90));
    Song &s = rig.song;
    s.scenes = 2;
    s.entries = 2;
    s.scene[0][0] = 0;
    s.order[0] = {0, static_cast<uint8_t>(bars)};
    s.order[1] = {1, 2};
    rig.looper.play_song(&s, 0, rig.now);
    rig.run_clock(rig.now + 50000);
    rig.until(rig.zero + 12000000);
    const std::vector<Note> got = rig.of(0);
    const Note end = got.back();
    if (bars == 2) CHECK(end == Note(8640, 0x80, 62, 0)); else CHECK(std::get<0>(end) == bars * 3840 && std::get<2>(end) == 60);
  }
}

TEST(song_keeps_the_pedal_only_if_asked) {
  for (const bool asked : {true, false}) {
    Rig rig;
    const uint8_t down[3] = {0xB0, 64, 127};
    Event e;
    band::make_event(down, 0, e);
    rig.store->pattern[0][0].insert(e);
    rig.store->pattern[0][1].insert(make_note(960, 100, 60, 90));
    if (asked) rig.store->pattern[0][1].insert(e);
    Song &s = rig.song;
    s.scenes = s.entries = 2;
    s.scene[0][0] = 0;
    s.scene[1][0] = 1;
    s.order[0] = {0, 1};
    s.order[1] = {1, 1};
    rig.looper.play_song(&s, 0, rig.now);
    rig.run_clock(rig.now + 50000);
    rig.until(rig.zero + 3000000);
    int ups = 0;
    for (const Note &n : rig.of(0)) ups += n == Note(3840, 0xB0, 64, 0);
    CHECK_EQ(ups, asked ? 0 : 1);
  }
}

// A take ends around the bar line where the song goes to another pattern. An instrument that needs
// its notes early is there already, so the last key and the pedal go in after that. They belong to
// the pattern they were played over, and undo takes them back
TEST(song_goes_on_while_a_key_waits) {
  int waited = 0;
  for (const int early : {0, -100000, -500000}) {
    for (int off = -400; off <= 600; off += 40) {
      for (int clears = -1; clears < 2; clears++) {  // which pattern somebody clears meanwhile
        Rig rig;
        Looper &l = rig.looper;
        const Pattern &first = rig.store->pattern[0][0], &second = rig.store->pattern[0][1];
        for (int slot : {0, 1}) rig.store->pattern[0][slot].insert(make_note(100, 100, 40 + slot, 90));
        Looper::Settings set;
        set.early = early;
        l.set(0, set, rig.now, rig);
        Song &s = rig.song;
        s.scenes = s.entries = 2;
        s.scene[1][0] = 1;
        s.scene[0][0] = 0;
        s.order[0] = {0, 3};
        s.order[1] = {1, 3};
        rig.run_clock(rig.now + 50000);
        l.play_song(&s, 0, rig.now);
        rig.until(rig.zero + 2500000);
        l.record(0, rig.now, rig);
        rig.until(rig.now + 100000);
        const uint8_t pedal[3] = {0xB0, 64, 127}, key[3] = {0x90, 60, 90};
        l.key(0, pedal, rig.now, rig);
        rig.until(rig.zero + static_cast<uint64_t>(6000000 + off * 1000 - 60000));
        l.key(0, key, rig.now, rig);
        rig.until(rig.now + 60000);
        l.record(0, rig.now, rig);
        for (int i = 0; i < 200 && l.slot(0) != 1; i++) rig.until(rig.now + 4000);
        waited += l.slot(0) == 1 && first.count() < 4;
        const bool waits = first.count() < 4;
        if (clears >= 0) l.clear(0, clears, rig.now, rig);
        rig.until(rig.now + 1500000);
        // The note that was there, the pedal down and up, and the key
        CHECK_EQ(first.count(), clears == 0 ? 0 : 4);
        CHECK_EQ(second.count(), clears == 1 ? 0 : 1);
        if (clears == 0 && !waits) CHECK(l.undo(rig.now, rig) && first.count() == 4);
        const int steps = l.undos();
        int back = 0;
        while (back < 100 && l.undo(rig.now, rig)) back++;
        CHECK_EQ(back, steps);
        CHECK(first.count() == 1 && first.at(0).a == 40 && second.count() == 1 && second.at(0).a == 41);
      }
    }
  }
  CHECK(waited > 20);
}

TEST(song_starts_anywhere) {
  // At entry 2, where track 0 goes on with what began in entry 0, in the second of its two bars
  Rig rig;
  for (int b = 0; b < 2; b++) rig.store->pattern[0][3].insert(make_note(static_cast<uint32_t>(b) * 3840, 100, 60 + b, 90));
  rig.store->pattern[0][3].set_bars(2);
  rig.store->pattern[1][0].insert(make_note(0, 100, 70, 90));
  Song &s = rig.song;
  s.scenes = 2;
  s.entries = 3;
  s.scene[0][0] = 3;
  s.scene[1][0] = band::kGoesOn;
  s.scene[1][1] = 0;
  s.order[0] = {0, 1};
  s.order[1] = {1, 2};
  s.order[2] = {1, 2};
  rig.looper.play_song(&s, 2, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.until(rig.zero + 1000000);
  CHECK(rig.of(0)[0] == Note(0, 0x90, 61, 90));
  CHECK(rig.of(1)[0] == Note(0, 0x90, 70, 90));
  CHECK_EQ(rig.looper.song_place(rig.now).entry, 2);
  CHECK_EQ(rig.looper.slot(0), 3);
  // Stopped and started: from that entry again
  rig.halt();
  rig.now += 300000;
  rig.sent.clear();
  rig.run_clock(rig.now + 50000);
  rig.until(rig.zero + 1000000);
  CHECK(rig.of(0)[0] == Note(0, 0x90, 61, 90));
  // Started while the band plays: on the next bar line, all together
  rig.sent.clear();
  rig.looper.play_song(&s, 0, rig.now);
  rig.until(rig.zero + 3900000);
  CHECK(rig.of(0).size() == 2 && rig.of(0)[0] == Note(3840, 0x90, 60, 90));
  CHECK_EQ(rig.looper.song_place(rig.now).entry, 0);
  CHECK_EQ(rig.looper.song_place(rig.now).began, 3840);
}

TEST(song_repeats_for_long) {
  Rig rig;
  test::Random random(5);
  random_song(rig, random, 2, 5);
  rig.song.repeat = true;
  const int bars = band::bars_of(rig.song);
  rig.looper.play_song(&rig.song, 0, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.until(rig.zero + static_cast<uint64_t>(bars) * 2000000 * 50);
  CHECK(rig.looper.song() != nullptr);
  // From the second round on they are all alike
  for (int t = 0; t < 2; t++) {
    std::vector<Note> round[2];
    for (const Note &n : rig.of(t)) {
      const int64_t length = bars * 3840, r = std::get<0>(n) / length;
      for (int i = 0; i < 2; i++) {
        if (r == (i ? 47 : 1)) round[i].push_back({std::get<0>(n) % length, std::get<1>(n), std::get<2>(n), std::get<3>(n)});
      }
    }
    sort_ticks(round[0]);
    sort_ticks(round[1]);
    CHECK(round[0] == round[1]);
  }
}

TEST(song_gives_a_track_to_whoever_takes_it) {
  Rig rig;
  for (int slot = 0; slot < 3; slot++) rig.store->pattern[0][slot].insert(make_note(0, 100, 60 + slot, 90));
  Song &s = rig.song;
  s.scenes = s.entries = 2;
  s.scene[0][0] = 0;
  s.scene[1][0] = 1;
  s.order[0] = {0, 4};
  s.order[1] = {1, 2};
  const auto bar = [&](double b) { return rig.zero + static_cast<uint64_t>(b * 2000000); };
  const auto played = [&](int64_t b) {
    int key = 0;
    for (const Note &n : rig.of(0)) {
      if (std::get<1>(n) == 0x90 && std::get<0>(n) == b * 3840) key = std::get<2>(n);
    }
    return key;
  };
  rig.looper.play_song(&s, 0, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.until(bar(0.5));
  rig.looper.play(0, 2, rig.now);
  rig.until(bar(2.5));
  rig.looper.stop(0, rig.now);
  rig.until(bar(7));
  const int wanted[] = {60, 62, 62, 0, 61, 61};
  for (int b = 0; b < 6; b++) CHECK_EQ(played(b), wanted[b]);
  CHECK(rig.looper.song() == nullptr);
  // Recording keeps the track over the line between two scenes
  rig.sent.clear();
  rig.looper.play_song(&s, 0, rig.now);  // from bar 7 or 8
  rig.until(rig.now + 2100000);
  const int64_t from = rig.looper.song_place(rig.now).began / 3840;
  rig.looper.record(0, rig.now, rig);
  rig.until(bar(static_cast<double>(from) + 4.5));
  CHECK(rig.looper.recording(0));
  CHECK_EQ(played(from + 4), 60);
  rig.looper.leave_song();
  rig.until(bar(static_cast<double>(from) + 8.5));
  CHECK_EQ(played(from + 8), 60);  // it goes on as a loop
}

TEST(song_with_numbers_out_of_range) {
  Song s;
  const auto bad = [&](const std::function<void(Song &)> &change) {
    band::make_empty(s);
    s.scenes = s.entries = 1;
    s.scene[0][0] = 0;
    s.order[0] = {0, 4};
    if (!CHECK(band::is_good(s))) return false;
    change(s);
    return !band::is_good(s);
  };
  CHECK(bad([](Song &x) { x.tempo = band::kSlowest - 1; }));
  CHECK(bad([](Song &x) { x.tempo = band::kFastest + 1; }));
  CHECK(bad([](Song &x) { x.beats = 0; }));
  CHECK(bad([](Song &x) { x.order[0].scene = 1; }));
  CHECK(bad([](Song &x) { x.order[0].bars = 0; }));
  CHECK(bad([](Song &x) { x.scene[0][3] = band::kSlots; }));
  CHECK(!bad([](Song &x) { x.scene[0][3] = band::kGoesOn; }));
  CHECK(!bad([](Song &x) { x.scene[0][3] = band::kNothing; }));
  CHECK(bad([](Song &x) { memset(x.scene_name[0], 'x', sizeof(x.scene_name[0])); }));
}

TEST(song_stops_and_starts_where_it_can) {
  Rig rig;
  for (int slot = 0; slot < 2; slot++) rig.store->pattern[0][slot].insert(make_note(0, 100, 60 + slot, 90));
  Song &s = rig.song;
  s.scenes = s.entries = 2;
  s.scene[0][0] = 0;
  s.scene[1][0] = 1;
  s.order[0] = {0, 2};
  s.order[1] = {1, 2};
  rig.run_clock(rig.now + 50000);
  rig.looper.record(0, rig.now, rig);
  rig.until(rig.now + 300000);
  CHECK(rig.looper.recording(0));
  rig.looper.play_song(&s, 1, rig.now);  // a song ends what is recorded
  CHECK(!rig.looper.recording(0));
  rig.until(rig.now + 2100000);
  CHECK(rig.looper.part(0).pattern() == &rig.store->pattern[0][1]);
  rig.looper.stop_song(rig.now);
  CHECK(rig.looper.song() == nullptr);
  rig.until(rig.now + 2100000);
  CHECK(!rig.looper.part(0).playing() && !rig.looper.part(0).coming());
  // Started at the second entry, which is then taken away: it starts at the first
  rig.looper.play_song(&s, 1, rig.now);
  rig.until(rig.now + 2100000);
  const Looper::Was was = rig.looper.song_was(rig.now);
  Order one(s);
  one.erase(1);
  rig.looper.song_changed(was, one.write(s), rig.now);
  rig.halt();
  rig.until(rig.now + 100000);
  rig.run_clock(rig.now + 50000);
  rig.until(rig.now + 1000000);
  CHECK(rig.looper.part(0).pattern() == &rig.store->pattern[0][0]);
}

TEST(song_changed_while_it_plays) {
  // Scenes and order are changed at random all the time. The entry that plays goes on. If it is
  // gone or was cut off, the one behind it starts on the next bar line. What plays is always what
  // the song says by then, and a track that it does not concern is not touched
  int gone = 0, cut = 0, ended = 0, touched = 0;
  for (uint32_t seed = 1; seed <= 60; seed++) {
    test::Random random(seed * 13);
    Rig rig;
    random_song(rig, random, 3, 6);
    Song &s = rig.song;
    s.repeat = seed % 3 != 0;
    // One track that needs its notes early, one that wants them late
    if (seed % 2) rig.looper.set(0, {0, 0, 300000, 20000}, rig.now, rig);
    if (seed % 4 == 1) rig.looper.set(1, {0, 0, -100000, 0}, rig.now, rig);
    rig.looper.play_song(&s, 0, rig.now);
    rig.run_clock(rig.now + 400000);
    rig.until(rig.zero + 1000);
    for (int i = 0; i < 60; i++) {
      rig.until(rig.now + 700000 + random.below(1500000));
      const Looper::Was was = rig.looper.song_was(rig.now);
      if (was.place.entry < 0) {
        CHECK(!s.repeat);
        break;
      }
      const int playing = was.place.entry;
      int64_t line = 0;  // the next bar line that every track can take
      for (int t = 0; t < band::kTracks; t++) line = std::max(line, rig.looper.next_bar(t, rig.now));
      Order o(s);
      const uint32_t what = random.below(5);
      const int at = static_cast<int>(random.below(3) ? static_cast<uint32_t>(playing) : random.below(s.entries));
      const Song::Entry fresh = {static_cast<uint8_t>(random.below(s.scenes)), static_cast<uint8_t>(1 + random.below(4))};
      if (what == 0 && s.entries > 1) o.erase(at);
      if (what == 1 && s.entries < 12) o.insert(static_cast<int>(random.below(s.entries + 1u)), fresh);
      if (what == 2) o.entry[at].bars = fresh.bars;
      if (what == 3) o.entry[at].scene = fresh.scene;
      uint8_t before[3];
      const Pattern *plays[3];
      int sounds[3];
      for (int t = 0; t < 3; t++) {
        before[t] = s.scene[s.order[playing].scene][t];
        plays[t] = rig.looper.part(t).pattern();
        sounds[t] = rig.looper.part(t).sounding();
      }
      if (what == 4) s.scene[random.below(s.scenes)][random.below(3)] = random.below(5) ? static_cast<uint8_t>(random.below(4)) : band::kNothing;
      const Looper::Moved moved = o.write(s);
      rig.looper.song_changed(was, moved, rig.now);
      CHECK(rig.looper.song() == &s);
      // Where it has to be
      int to = band::kNothing;
      int64_t from = was.place.began;
      if (moved.to[playing] != band::kNothing) to = moved.to[playing];
      const bool there = to != band::kNothing;
      const bool shorter = there && was.place.began + s.order[to].bars * 3840 < std::min(line, was.ends);
      if (!there || shorter) {
        from = line;
        gone += !there;
        cut += shorter;
        int next = shorter ? to + 1 : s.entries;
        for (int k = playing + 1; !there && k < moved.count; k++) {
          if (moved.to[k] != band::kNothing) {
            next = moved.to[k];
            break;
          }
        }
        to = next < s.entries ? next : s.repeat ? 0 : -1;
        ended += to < 0;
      }
      // Up to the bar line what played goes on
      if (from == line) {
        CHECK_EQ(rig.looper.song_place(rig.now).entry, -1);
        for (int t = 0; t < 3; t++) {
          if (rig.looper.part(t).tick() < line) CHECK(rig.looper.part(t).pattern() == plays[t]);
        }
        rig.until(rig.zero + static_cast<uint64_t>(line) * 500000 / 960 + 110000);
      } else {
        rig.looper.tick(rig.now, rig);
        for (int t = 0; t < 3; t++) {
          if (rig.looper.part(t).tick() >= was.ends || s.scene[s.order[to].scene][t] != before[t] || before[t] == band::kGoesOn) continue;
          CHECK(rig.looper.part(t).pattern() == plays[t]);
          if (sounds[t] && rig.looper.part(t).sounding() == 0) touched++;
        }
        rig.until(rig.now + 20000);
      }
      const Looper::Place is = rig.looper.song_place(rig.now);
      if (static_cast<int64_t>((rig.now - rig.zero) * 960 / 500000) >= from + (to < 0 ? 1 : s.order[to].bars) * 3840) continue;
      CHECK_EQ(is.entry, to);
      if (to < 0) break;
      CHECK_EQ(is.began, from);
      for (int t = 0; t < 3; t++) {
        const uint8_t slot = s.scene[s.order[to].scene][t];
        const Pattern *const wanted = slot < band::kSlots ? &rig.store->pattern[t][slot] : nullptr;
        if (slot == band::kGoesOn || rig.looper.part(t).tick() >= from + s.order[to].bars * 3840 || rig.looper.part(t).tick() <= from) continue;
        CHECK(rig.looper.part(t).pattern() == wanted);
        if (from == line && wanted) CHECK_EQ(rig.looper.part(t).origin(), from);
      }
    }
    rig.halt();
    for (int t = 0; t < 3; t++) CHECK_EQ(rig.looper.part(t).sounding(), 0);
  }
  CHECK(gone > 60 && cut > 30 && ended > 3);
  CHECK(touched < 30);  // notes that came to their own end just then
}

TEST(song_changed_leaves_no_note_and_no_place_behind) {
  Rig rig;
  for (int t = 0; t < 2; t++) {
    for (int slot = 0; slot < 3; slot++) {
      rig.store->pattern[t][slot].set_bars(2);
      rig.store->pattern[t][slot].insert(make_note(0, 2 * 3840, 60 + slot, 90));  // sounds all the time
    }
  }
  Song &s = rig.song;
  s.scenes = 2;
  s.entries = 2;
  s.scene[0][0] = 0, s.scene[0][1] = 0;
  s.scene[1][0] = 1, s.scene[1][1] = 1;
  s.order[0] = {0, 8};
  s.order[1] = {1, 8};
  rig.looper.play_song(&s, 0, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.until(rig.zero + 3000000);
  const auto holds = [&](int track, int key) { return rig.looper.part(track).holds(static_cast<uint8_t>(key)); };
  CHECK(holds(0, 60) && holds(1, 60));
  // Silent, in the middle of a note: it ends at once, the other track does not notice
  rig.sent.clear();
  Looper::Was was = rig.looper.song_was(rig.now);
  s.scene[0][0] = band::kNothing;
  rig.looper.song_changed(was, all_stay(2), rig.now);
  rig.until(rig.now + 8000);
  CHECK(!holds(0, 60) && !rig.looper.part(0).playing());
  CHECK_EQ(rig.of(0).size(), size_t{1});
  CHECK(rig.of(1).empty() && holds(1, 60));
  // Another pattern: from the next note on in its own place, not from its start
  was = rig.looper.song_was(rig.now);
  s.scene[0][0] = 2;
  rig.looper.song_changed(was, all_stay(2), rig.now);
  rig.until(rig.now + 8000);
  CHECK(rig.looper.part(0).pattern() == &rig.store->pattern[0][2] && rig.looper.part(0).origin() == 0);
  // Somebody has the track: it stays with him
  rig.looper.play(1, 2, rig.now);
  rig.until(rig.zero + 5000000);
  CHECK(holds(1, 62));
  was = rig.looper.song_was(rig.now);
  s.scene[0][1] = 1;
  rig.looper.song_changed(was, all_stay(2), rig.now);
  rig.until(rig.now + 3000000);
  CHECK(rig.looper.part(1).pattern() == &rig.store->pattern[1][2]);
  // And if he has only just asked for it
  rig.looper.play(1, 0, rig.now);
  was = rig.looper.song_was(rig.now);
  s.scene[0][1] = 0;
  rig.looper.song_changed(was, all_stay(2), rig.now);
  CHECK(rig.looper.part(1).coming() == &rig.store->pattern[1][0]);
  rig.looper.stop(0, rig.now);
  was = rig.looper.song_was(rig.now);
  s.scene[0][0] = 1;
  rig.looper.song_changed(was, all_stay(2), rig.now);
  rig.until(rig.now + 2100000);
  CHECK(!rig.looper.part(0).playing());
  rig.looper.play(0, 1, rig.now);
  // No entry is left: all of it stops on the next bar line, and what is recorded goes on
  rig.until(rig.now + 2100000);
  rig.looper.record(1, rig.now, rig);
  CHECK(rig.looper.recording(1));
  was = rig.looper.song_was(rig.now);
  Order none(s);
  none.erase(0);
  none.erase(0);
  rig.looper.song_changed(was, none.write(s), rig.now);
  CHECK(rig.looper.song() == nullptr && rig.looper.recording(1));
  rig.until(rig.now + 2100000);
  CHECK(!rig.looper.part(0).playing() && rig.looper.part(0).sounding() == 0);
  CHECK(rig.looper.recording(1) && rig.looper.part(1).playing());
  rig.looper.stop_recording(1, rig.now);
  rig.halt();
}

TEST(song_changed_lets_what_goes_on_go_on) {
  // The entry behind the one that is gone only says that the track goes on: it does, in its place
  Rig rig;
  rig.store->pattern[0][0].set_bars(4);
  rig.store->pattern[0][0].insert(make_note(0, 4 * 3840, 60, 90));
  Song &s = rig.song;
  s.scenes = 2;
  s.entries = 3;
  s.scene[0][0] = 0;
  s.scene[1][0] = band::kGoesOn;
  s.order[0] = {0, 4};
  s.order[1] = {1, 8};
  s.order[2] = {1, 8};
  rig.looper.play_song(&s, 0, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.until(rig.zero + 11000000);  // a bar and a half into the second one
  rig.sent.clear();
  const Looper::Was was = rig.looper.song_was(rig.now);
  Order o(s);
  o.erase(1);
  rig.looper.song_changed(was, o.write(s), rig.now);
  rig.until(rig.zero + 13000000);
  CHECK_EQ(rig.looper.song_place(rig.now).entry, 1);
  CHECK_EQ(rig.looper.song_place(rig.now).began, 6 * 3840);
  CHECK(rig.looper.part(0).pattern() == &rig.store->pattern[0][0] && rig.looper.part(0).origin() == 0);
  CHECK(rig.sent.empty());
}

TEST(song_changed_before_it_begins_and_after_its_end) {
  Rig rig;
  for (int slot = 0; slot < 3; slot++) rig.store->pattern[0][slot].insert(make_note(0, 100, 60 + slot, 90));
  Song &s = rig.song;
  const auto fresh = [&] {
    s.scenes = s.entries = 3;
    s.repeat = false;
    for (int i = 0; i < 3; i++) s.scene[i][0] = static_cast<uint8_t>(i), s.order[i] = {static_cast<uint8_t>(i), 2};
  };
  const auto erase = [&](int entry) {
    const Looper::Was was = rig.looper.song_was(rig.now);
    Order o(s);
    o.erase(entry);
    rig.looper.song_changed(was, o.write(s), rig.now);
  };
  // With the clock standing still
  fresh();
  rig.looper.play_song(&s, 1, rig.now);
  erase(0);
  erase(0);
  rig.run_clock(rig.now + 50000);
  rig.until(rig.zero + 100000);
  CHECK(rig.looper.part(0).pattern() == &rig.store->pattern[0][2]);
  // It waits for the bar line: the next one takes its place, at the same time
  fresh();
  rig.looper.play_song(&s, 0, rig.now);
  rig.until(rig.now + 200000);
  CHECK_EQ(rig.looper.song_place(rig.now).entry, -1);
  erase(0);
  rig.until(rig.zero + 2100000);
  CHECK_EQ(rig.looper.song_place(rig.now).entry, 0);
  CHECK_EQ(rig.looper.song_place(rig.now).began, 3840);
  CHECK(rig.looper.part(0).pattern() == &rig.store->pattern[0][1]);
  // The one it is to begin with is called something else by then
  rig.looper.stop_song(rig.now);
  rig.until(rig.zero + 4100000);
  fresh();
  rig.looper.play_song(&s, 1, rig.now);
  rig.until(rig.now + 200000);
  erase(0);
  rig.until(rig.zero + 6100000);
  CHECK(rig.looper.song_place(rig.now).entry == 0 && rig.looper.song_place(rig.now).began == 3 * 3840);
  CHECK(rig.looper.part(0).pattern() == &rig.store->pattern[0][1]);
  // Over, but a take holds the song: nothing begins again, and with the take it is gone
  rig.looper.record(1, rig.now, rig);
  rig.until(rig.zero + 16100000);
  CHECK(rig.looper.song() && rig.looper.song_place(rig.now).entry == -1);
  const Looper::Was was = rig.looper.song_was(rig.now);
  s.repeat = true;
  rig.looper.song_changed(was, all_stay(2), rig.now);
  rig.until(rig.now + 4000000);
  CHECK(!rig.looper.part(0).playing());
  rig.looper.record(1, rig.now, rig);
  rig.until(rig.now + 100000);
  CHECK(rig.looper.song() == nullptr && !rig.looper.part(0).playing());
}

TEST(song_opens_another_pattern) {
  Rig rig;
  for (int slot = 0; slot < 3; slot++) rig.store->pattern[0][slot].insert(make_note(0, 100, 60 + slot, 90));
  Looper &l = rig.looper;
  Looper::Step step;
  CHECK(l.choose(0, 2, rig.now) && l.slot(0) == 2 && !l.part(0).playing() && !l.part(0).coming());
  CHECK(l.next_undo(step) && step.what == Looper::What::Slot && step.track == 0);
  CHECK(l.choose(0, 2, rig.now) && l.undos() == 1);  // it is open: no step
  CHECK(!l.choose(0, band::kSlots, rig.now) && !l.choose(0, -1, rig.now) && !l.choose(band::kTracks, 0, rig.now) && !l.choose(-1, 0, rig.now));
  CHECK(l.undo(rig.now, rig) && l.slot(0) == 0);
  CHECK(l.redo(rig.now, rig) && l.slot(0) == 2);
  // One that plays makes room on the bar line, one that is about to stop still stops
  l.play(0, 1, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.until(rig.zero + 1000000);
  CHECK(l.choose(0, 0, rig.now) && l.slot(0) == 0 && l.part(0).pattern() == &rig.store->pattern[0][1]);
  rig.until(rig.zero + 2100000);
  CHECK(l.part(0).pattern() == &rig.store->pattern[0][0] && l.part(0).origin() == 3840);
  l.stop(0, rig.now);
  CHECK(l.choose(0, 1, rig.now));
  rig.until(rig.now + 2100000);
  CHECK(!l.part(0).playing() && l.slot(0) == 1);
  // Not while it records. What was played before goes into the pattern that was open then, also
  // while it still waits for an instrument that wants its notes late
  l.set(0, {0, 0, -400000, 0}, rig.now, rig);
  l.play(0, 1, rig.now);
  rig.until(rig.now + 4100000);
  l.record(0, rig.now, rig);
  CHECK(!l.choose(0, 2, rig.now) && l.slot(0) == 1);
  CHECK(!l.undo(rig.now, rig) && l.slot(0) == 1);  // the step is still there after it
  const uint8_t on[3] = {0x90, 72, 100}, off[3] = {0x80, 72, 0};
  rig.until(rig.now + 700000);
  l.key(0, on, rig.now, rig);
  rig.until(rig.now + 50000);
  l.key(0, off, rig.now, rig);
  l.stop_recording(0, rig.now);
  const int count = l.pattern(0, 2).count();
  CHECK(l.choose(0, 2, rig.now) && l.slot(0) == 2);
  CHECK_EQ(l.pattern(0, 1).count(), 2);
  CHECK_EQ(l.pattern(0, 2).count(), count);
  CHECK(l.next_undo(step) && step.what == Looper::What::Slot);
  CHECK(l.undo(rig.now, rig) && l.slot(0) == 1 && l.pattern(0, 1).count() == 2);
  CHECK(l.next_undo(step) && step.what == Looper::What::Take);
  rig.halt();
}

// The next pattern of the song waits in a silent part too. It is not about to play what is opened
TEST(song_opens_a_pattern_of_a_silent_track) {
  Rig rig;
  for (int slot = 0; slot < 4; slot++) rig.store->pattern[0][slot].insert(make_note(0, 100, 60 + slot, 90));
  Looper &l = rig.looper;
  rig.song.scenes = rig.song.entries = 2;
  rig.song.scene[0][0] = band::kNothing;
  rig.song.scene[1][0] = 1;
  rig.song.order[0] = {0, 4};
  rig.song.order[1] = {1, 4};
  l.play_song(&rig.song, 0, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.until(rig.zero + 2500000);
  const auto silent = [&](int slot) {
    rig.until(rig.now + 1000000);
    return !l.part(0).pattern() && l.part(0).coming() == &rig.store->pattern[0][1] && l.slot(0) == slot;
  };
  CHECK(l.choose(0, 3, rig.now) && silent(3));
  CHECK(l.undo(rig.now, rig) && silent(0));
  CHECK(l.redo(rig.now, rig) && silent(3));
  CHECK(l.undo(rig.now, rig) && silent(0));
  CHECK(rig.of(0).empty());
  rig.until(rig.zero + 8500000);
  CHECK(l.part(0).pattern() == &rig.store->pattern[0][1] && l.slot(0) == 1);
}

// Undo of an opened pattern goes from the one to the other. If the song or somebody has turned the
// track to a third one since, that stays
TEST(song_undo_of_an_opened_pattern_leaves_another_alone) {
  Rig rig;
  for (int slot = 0; slot < 4; slot++) rig.store->pattern[0][slot].insert(make_note(0, 100, 60 + slot, 90));
  Looper &l = rig.looper;
  rig.song.scenes = rig.song.entries = 2;
  rig.song.scene[0][0] = 1;
  rig.song.scene[1][0] = 2;
  rig.song.order[0] = {0, 4};
  rig.song.order[1] = {1, 40};
  l.play_song(&rig.song, 0, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.until(rig.zero + 1000000);
  const auto plays = [&](int slot) {
    rig.until(rig.now + 2100000);
    return l.part(0).pattern() == &rig.store->pattern[0][slot] && l.slot(0) == slot;
  };
  CHECK(l.choose(0, 3, rig.now) && plays(3));
  CHECK(l.undo(rig.now, rig) && plays(1));
  CHECK(l.redo(rig.now, rig) && plays(3));
  rig.until(rig.zero + 9000000);
  CHECK(plays(2));
  CHECK(l.undo(rig.now, rig) && l.undos() == 0 && plays(2));
  CHECK(l.redo(rig.now, rig) && l.undos() == 1 && plays(2));
  // Nothing plays: then it only says which one is open, and goes where the step says
  l.stop_song(rig.now);
  rig.until(rig.now + 2100000);
  CHECK(l.undo(rig.now, rig) && l.slot(0) == 1);
  CHECK(l.redo(rig.now, rig) && l.slot(0) == 3);
}

// Started at a bar inside an entry it plays what is heard from there on when it is started at the
// beginning of that entry, at the same places of all patterns. Only the notes that would have
// begun before are missing
TEST(song_from_a_bar_of_an_entry) {
  int inside = 0, earlier = 0;
  for (uint32_t seed = 1; seed <= 60; seed++) {
    test::Random random(seed * 97);
    const auto below = [&](int n) { return static_cast<int>(random.below(static_cast<uint32_t>(n))); };
    Rig whole, part;
    Song &song = whole.song;
    song.scenes = 4;
    song.entries = static_cast<uint8_t>(1 + below(5));
    song.repeat = below(2);
    for (int t = 0; t < 4; t++) {
      for (int slot = 0; slot < 3; slot++) fill(whole.store->pattern[t][slot], random, 6, 1 + below(5), 4);
      for (int s = 0; s < 4; s++) {
        const int x = below(6);
        song.scene[s][t] = x < 3 ? static_cast<uint8_t>(x) : x == 3 ? band::kNothing : band::kGoesOn;
      }
      for (int slot = 0; slot < 3; slot++) part.store->pattern[t][slot].copy_from(whole.store->pattern[t][slot]);
    }
    for (int i = 0; i < song.entries; i++) song.order[i] = {static_cast<uint8_t>(below(4)), static_cast<uint8_t>(1 + below(6))};
    part.song = song;
    const int entry = below(song.entries), bar = below(song.order[entry].bars);
    inside += bar > 0;
    for (int t = 0; t < 4; t++) earlier += bar > 0 && entry > 0 && song.scene[song.order[entry].scene][t] == band::kGoesOn;
    whole.looper.play_song(&whole.song, entry, whole.now);
    whole.run_clock(whole.now + 50000);
    // Half of them while the clock runs already: on the next bar line
    int line = 0;
    if (below(2)) {
      part.run_clock(part.now + 50000);
      part.until(part.zero + 3000000);
      line = 2;
    }
    part.looper.play_song(&part.song, entry, part.now, bar);
    if (!line) part.run_clock(part.now + 50000);
    CHECK_EQ(part.looper.song_place(part.now).entry, -1);
    // To and fro once more: a clock that starts again begins at that bar again
    if (below(3) == 0) {
      part.until(part.now + 1500000);  // before a short song is over
      part.halt();
      part.sent.clear();
      part.run_clock(part.now + 50000);
      line = 0;
    }
    const uint64_t length = 30000000;
    whole.until(whole.zero + static_cast<uint64_t>(bar) * 2000000 + length);
    part.until(part.zero + static_cast<uint64_t>(line) * 2000000 + length - 500000);
    const Looper::Place a = whole.looper.song_place(whole.now - 500000), b = part.looper.song_place(part.now);
    CHECK_EQ(a.entry, b.entry);
    if (a.entry >= 0) CHECK_EQ(a.began - bar * 3840, b.began - line * 3840);
    for (int t = 0; t < 4; t++) {
      const int64_t end = 14 * 3840;
      std::vector<Note> x, y;
      for (Note n : whole.of(t)) {
        std::get<0>(n) -= bar * 3840;
        if (std::get<1>(n) == 0x90 && std::get<0>(n) >= 0 && std::get<0>(n) < end) x.push_back(n);
      }
      for (Note n : part.of(t)) {
        std::get<0>(n) -= line * 3840;
        if (std::get<1>(n) == 0x90 && std::get<0>(n) < end) y.push_back(n);
      }
      std::sort(x.begin(), x.end());
      std::sort(y.begin(), y.end());
      if (!CHECK(x == y)) printf("    seed %u track %d entry %d bar %d: %zu and %zu\n", static_cast<unsigned>(seed), t, entry, bar, x.size(), y.size());
    }
  }
  CHECK(inside > 20 && earlier > 5);
  Rig rig;
  rig.song.scenes = rig.song.entries = 1;
  rig.song.order[0] = {0, 3};
  rig.looper.play_song(&rig.song, 0, rig.now, 3);
  CHECK(rig.looper.song() == nullptr);
  rig.looper.play_song(&rig.song, 0, rig.now, -1);
  CHECK(rig.looper.song() == nullptr);
  rig.looper.play_song(&rig.song, 0, rig.now, 2);
  CHECK(rig.looper.song() == &rig.song);
}

// The same so late that an instrument which gets its notes early has begun with it already
TEST(song_from_a_bar_that_goes_away_with_an_early_instrument) {
  for (int before : {90, 40, 10}) {
    for (int gone = 0; gone < 2; gone++) {
      Rig rig;
      Looper &l = rig.looper;
      Song &song = rig.song;
      for (int track = 0; track < 2; track++) {
        Pattern &p = rig.store->pattern[track][0];
        p.set_bars(4);
        p.insert(make_note(10, 100, 40, 90));
        song.scene[0][track] = 0;
      }
      Looper::Settings early;
      early.early = 60000;
      l.set(1, early, rig.now, rig);
      song.scenes = 1;
      song.entries = 2;
      song.order[0] = {0, 8};
      song.order[1] = {0, 4};
      rig.run_clock(rig.now + 1000);
      rig.until(rig.zero + 1000000);
      l.play_song(&song, 0, rig.now, 5);
      const uint64_t opens = l.clock().clock_at(3840);
      rig.until(opens - static_cast<uint64_t>(before) * 1000);
      const Looper::Was was = l.song_was(rig.now);
      CHECK_EQ(was.place.entry, -1);
      CHECK_EQ(l.part(1).tick() > 3840, before < 60);
      Looper::Moved moved;
      moved.count = 2;
      moved.to[0] = gone ? band::kNothing : 0;
      moved.to[1] = gone ? 0 : 1;
      if (gone) {
        song.order[0] = song.order[1];
        song.entries = 1;
      } else {
        song.order[0].bars = 3;
      }
      l.song_changed(was, moved, rig.now);
      rig.until(opens + 3000000);
      CHECK_EQ(l.song_place(rig.now).began, 3840);
      for (int track = 0; track < 2; track++) CHECK_EQ((l.part(track).origin() - 3840) % (4 * 3840), 0);
    }
  }
}

// The same, with a change that leaves that bar where it is: a note that sounds already is not cut
TEST(song_from_a_bar_that_stays_with_an_early_instrument) {
  for (int before : {90, 40, 10}) {
    for (int kind = 0; kind < 2; kind++) {
      Rig rig;
      Looper &l = rig.looper;
      Song &song = rig.song;
      for (int track = 0; track < 2; track++) {
        Pattern &p = rig.store->pattern[track][0];
        p.set_bars(4);
        p.insert(make_note(3840, 1920, 40, 90));  // bar 5 of the entry is bar 1 of the pattern
        song.scene[0][track] = 0;
      }
      Looper::Settings early;
      early.early = 60000;
      l.set(1, early, rig.now, rig);
      song.scenes = 1;
      song.entries = 2;
      song.order[0] = {0, 8};
      song.order[1] = {0, 4};
      rig.run_clock(rig.now + 1000);
      rig.until(rig.zero + 1000000);
      l.play_song(&song, 0, rig.now, 5);
      const uint64_t opens = l.clock().clock_at(3840);
      rig.until(opens - static_cast<uint64_t>(before) * 1000);
      CHECK_EQ(l.part(1).tick() > 3840, before < 60);
      CHECK_EQ(rig.of(1).size(), before < 60 ? 1u : 0u);
      const Looper::Was was = l.song_was(rig.now);
      Looper::Moved moved;
      moved.count = 2;
      moved.to[0] = 0;
      moved.to[1] = 1;
      song.order[kind].bars = kind ? 2 : 9;
      l.song_changed(was, moved, rig.now);
      rig.until(opens + 3000000);
      for (int track = 0; track < 2; track++) {
        CHECK_EQ(l.part(track).origin() % (4 * 3840), 0);  // bar 0 of the entry would be 4 bars before 0
        const std::vector<Note> notes = rig.of(track);
        CHECK_EQ(notes.size(), 2u);
        if (notes.size() != 2) continue;
        CHECK_EQ(std::get<1>(notes[0]), 0x90);
        CHECK_NEAR(static_cast<double>(std::get<0>(notes[0])), 3840, 2);
        CHECK_EQ(std::get<1>(notes[1]), 0x80);
        CHECK_NEAR(static_cast<double>(std::get<0>(notes[1])), 3840 + 1920, 2);
      }
    }
  }
}

// The song changes between "play from there" and the bar line
TEST(song_from_a_bar_that_goes_away_before_it_starts) {
  for (int kind = 0; kind < 4; kind++) {
    Rig rig;
    Looper &l = rig.looper;
    Song &song = rig.song;
    for (int slot = 0; slot < 2; slot++) {
      Pattern &p = rig.store->pattern[0][slot];
      p.set_bars(4);
      for (int i = 0; i < 4; i++) p.insert(make_note(static_cast<uint32_t>(i * 3840 + 10), 100, 40 + 10 * slot + i, 90));
    }
    song.scenes = 3;
    song.entries = 3;
    song.scene[0][0] = 0;
    song.scene[1][0] = band::kGoesOn;
    song.scene[2][0] = 1;
    song.order[0] = {0, 5};
    song.order[1] = {1, 4};
    song.order[2] = {2, 4};
    l.play(0, 0, rig.now);  // the pattern that goes on there plays already, at another place
    rig.run_clock(rig.now + 50000);
    rig.until(rig.zero + 1000000);
    l.play_song(&song, 1, rig.now, 2);
    rig.until(rig.now + 100000);
    const Looper::Was was = l.song_was(rig.now);
    CHECK_EQ(was.place.entry, -1);
    Looper::Moved moved;
    moved.count = 3;
    for (int i = 0; i < 3; i++) moved.to[i] = static_cast<uint8_t>(i);
    if (kind == 1) song.order[1].bars = 2;  // cut shorter: from its start
    if (kind == 2) {                        // gone: the next one, from its start
      song.order[1] = song.order[2];
      song.entries = 2;
      moved.to[1] = band::kNothing;
      moved.to[2] = 1;
    }
    if (kind == 3) {  // one before it is gone: it is the same
      song.order[0] = song.order[1];
      song.order[1] = song.order[2];
      song.entries = 2;
      song.scene[1][0] = 0;  // nothing before it that could go on
      moved.to[0] = band::kNothing;
      moved.to[1] = 0;
      moved.to[2] = 1;
    }
    l.song_changed(was, moved, rig.now);
    rig.sent.clear();
    rig.until(rig.zero + 4000000 - 1000);
    const Looper::Place p = l.song_place(rig.now);
    // Bars since the start of the entry, and the note: the bar 2 + 5 of the pattern of 4 is 3
    const int bars[] = {2, 0, 0, 2}, first[] = {43, 41, 50, 42};
    CHECK_EQ(p.entry, kind == 3 ? 0 : 1);
    CHECK_EQ((3840 - p.began) / 3840, bars[kind]);
    const std::vector<Note> notes = rig.of(0);
    CHECK(notes.size() == 2 && std::get<2>(notes[0]) == first[kind]);
    // And with the clock from there
    rig.halt();
    rig.sent.clear();
    rig.run_clock(rig.now + 50000);
    rig.until(rig.zero + 1000000);
    CHECK_EQ(-l.song_place(rig.now).began / 3840, bars[kind]);
    CHECK(!rig.of(0).empty() && std::get<2>(rig.of(0)[0]) == first[kind]);
  }
}

// Files -------------------------------------------------------------------------------------

namespace {

struct File {
  std::vector<uint8_t> bytes = std::vector<uint8_t>(band::kMostFile);
  std::unique_ptr<MidiReader> reader{new MidiReader};
  std::unique_ptr<MidiReader::Work> work{new MidiReader::Work};
  int bars = 0;

  bool write(const Looper &l, const Song &s, size_t room = band::kMostFile, const band::Sets *sets = nullptr) {
    bytes.resize(room);
    const size_t size = band::write_midi(l, s, *reader, bytes.data(), room, bars, sets);
    bytes.resize(size);
    return size > 0;
  }
  const char *open() { return reader->open(bytes.data(), bytes.size()); }
};

bool same_song(const Song &a, const Song &b) {
  bool same = strcmp(a.title, b.title) == 0 && a.date == b.date && a.tempo == b.tempo && a.beats == b.beats && a.repeat == b.repeat &&
              a.scenes == b.scenes && a.entries == b.entries && memcmp(a.scene, b.scene, size_t{a.scenes} * band::kTracks) == 0 &&
              memcmp(a.scene_name, b.scene_name, sizeof(a.scene_name)) == 0;
  for (int i = 0; i < a.entries; i++) same = same && a.order[i].scene == b.order[i].scene && a.order[i].bars == b.order[i].bars;
  for (int i = 0; i < band::kTracks; i++) {
    const Song::Track &x = a.track[i], &y = b.track[i];
    same = same && strcmp(x.name, y.name) == 0 && x.voices == y.voices && x.early == y.early && x.slot == y.slot && x.drums == y.drums;
  }
  return same;
}

bool same_patterns(const LoopStore &a, const LoopStore &b) {
  for (int t = 0; t < band::kTracks; t++) {
    for (int slot = 0; slot < band::kSlots; slot++) {
      const Pattern &p = a.pattern[t][slot], &q = b.pattern[t][slot];
      if (p.count() != q.count() || (p.count() && p.bars() != q.bars())) return false;
      for (int i = 0; i < p.count(); i++) {
        if (!band::same(p.at(i), q.at(i))) return false;
      }
    }
  }
  return true;
}

// A file by hand
struct Made {
  std::vector<uint8_t> all;
  size_t from = 0;

  Made(int type, int chunks, int division) {
    text("MThd");
    number(6, 4);
    number(static_cast<uint32_t>(type), 2);
    number(static_cast<uint32_t>(chunks), 2);
    number(static_cast<uint32_t>(division), 2);
  }
  void byte(int v) { all.push_back(static_cast<uint8_t>(v)); }
  void text(const char *s) {
    while (*s) byte(*s++);
  }
  void number(uint32_t v, int bytes) {
    while (bytes--) byte(static_cast<int>(v >> (8 * bytes) & 255));
  }
  void length(uint32_t v) {
    for (int i = 4; i > 0; i--) {
      if (v >> (7 * i)) byte(static_cast<int>((v >> (7 * i) & 127) | 128));
    }
    byte(static_cast<int>(v & 127));
  }
  void begin() {
    text("MTrk");
    number(0, 4);
    from = all.size();
  }
  void add(uint32_t wait, std::vector<int> what) {
    length(wait);
    for (const int v : what) byte(v);
  }
  void name(const char *s) {
    add(0, {0xFF, 3, static_cast<int>(strlen(s))});
    text(s);
  }
  void end() {
    add(0, {0xFF, 0x2F, 0});
    const size_t n = all.size() - from;
    for (size_t i = 0; i < 4; i++) all[from - 4 + i] = static_cast<uint8_t>(n >> (24 - 8 * i));
  }
};

// All notes of a track of a loaded song: start, length, key and velocity
std::vector<Note> notes_of(const Looper &l, const Song &s, int track) {
  Heard heard;
  band::play_through(l, s, track, band::bars_of(s), heard);
  std::vector<Note> v;
  for (size_t i = 0; i < heard.all.size(); i++) {
    const auto [at, status, a, b] = heard.all[i];
    if (status != 0x90) continue;
    size_t k = i + 1;
    while (k < heard.all.size() && !(std::get<1>(heard.all[k]) == 0x80 && std::get<2>(heard.all[k]) == a)) k++;
    v.push_back({at, static_cast<int>(std::get<0>(heard.all[k]) - at), a, b});
  }
  std::sort(v.begin(), v.end());
  return v;
}

int count_notes(const Looper &l, const Song &s) {
  size_t n = 0;
  for (int t = 0; t < band::kTracks; t++) n += notes_of(l, s, t).size();
  return static_cast<int>(n);
}

void everything_to(int8_t to[MidiReader::kParts], const MidiReader &r) {
  std::fill(to, to + MidiReader::kParts, int8_t{-1});
  for (int i = 0; i < r.parts(); i++) to[i] = static_cast<int8_t>(i % band::kTracks);
}

const uint8_t kAnyVoices[band::kTracks] = {};

uint32_t big4(const std::vector<uint8_t> &b, size_t at) { return uint32_t{b[at]} << 24 | uint32_t{b[at + 1]} << 16 | uint32_t{b[at + 2]} << 8 | b[at + 3]; }

// Where our own records are in one of ours, as write_midi() puts them in the chunk QBnd
struct Own {
  size_t head = 0, head_size = 0, end = 0;
  std::vector<std::pair<size_t, size_t>> patterns, tracks, sets, all;  // all: each record with its length in front
};
Own find_own(const std::vector<uint8_t> &b) {
  Own o;
  for (size_t at = 14; at + 8 <= b.size(); at += 8 + big4(b, at + 4)) {
    if (memcmp(&b[at], "QBnd", 4) != 0) continue;
    const size_t end = at + 8 + big4(b, at + 4);
    for (size_t r = at + 9; r + 4 < end; r += 4 + big4(b, r)) {
      const size_t p = r + 4, size = big4(b, r);
      o.all.push_back({r, 4 + size});
      if (b[p] == 'H') o.head = p, o.head_size = size;
      if (b[p] == 'P') o.patterns.push_back({p, size});
      if (b[p] == 'T') o.tracks.push_back({p, size});
      if (b[p] == 'E') o.end = p;
      if (b[p] == 'S') o.sets.push_back({p, size});
    }
  }
  return o;
}

// One of ours as it was written before 2026-12-21: the records as FF 7F events behind 7D QBand 1,
// those of the tracks in their chunks, the rest in the first one, and no chunk of our own
std::vector<uint8_t> old_style(const std::vector<uint8_t> &b) {
  const Own o = find_own(b);
  const auto meta = [&](const uint8_t *data, size_t size) {
    std::vector<uint8_t> m = {0, 0xFF, 0x7F};
    const size_t n = size + sizeof(band::kOwnMark);
    for (int shift = 21; shift > 0; shift -= 7) {
      if (n >> shift) m.push_back(static_cast<uint8_t>((n >> shift & 127) | 128));
    }
    m.push_back(static_cast<uint8_t>(n & 127));
    m.insert(m.end(), band::kOwnMark, band::kOwnMark + sizeof(band::kOwnMark));
    m.insert(m.end(), data, data + size);
    return m;
  };
  std::vector<uint8_t> out(b.begin(), b.begin() + 14);
  int chunk = 0;
  for (size_t at = 14; at + 8 <= b.size(); at += 8 + big4(b, at + 4)) {
    if (memcmp(&b[at], "MTrk", 4) != 0) continue;
    std::vector<uint8_t> body;
    for (const auto &r : o.all) {
      const size_t p = r.first + 4, size = r.second - 4;
      const bool mine = b[p] == 'T' ? (b[p + 1] << 8 | b[p + 2]) == chunk : chunk == 0;
      if (!mine) continue;
      const uint8_t whose[2] = {'T', b[p + 3]};  // without the number of the chunk
      const std::vector<uint8_t> m = b[p] == 'T' ? meta(whose, 2) : meta(&b[p], size);
      body.insert(body.end(), m.begin(), m.end());
    }
    body.insert(body.end(), b.begin() + static_cast<long>(at + 8), b.begin() + static_cast<long>(at + 8 + big4(b, at + 4)));
    out.insert(out.end(), {'M', 'T', 'r', 'k'});
    for (int i = 3; i >= 0; i--) out.push_back(static_cast<uint8_t>(body.size() >> (8 * i)));
    out.insert(out.end(), body.begin(), body.end());
    chunk++;
  }
  return out;
}


}  // namespace

// The settings of three instruments: a SID as host/esp32-web/main/offers.cpp has them, a synth and
// a MIDI bridge, with lowest values below 0
void some_sets(band::Sets &s, test::Random &random) {
  band::clear(s);
  band::Sets::Track &sid = s.track[0];
  sid.kind = band::UNIT_SID;
  const uint16_t fixed[] = {1, 16, 17, 18, 19, 20, 21, 22, 23, 24};
  for (const uint16_t n : fixed) sid.at[sid.count++] = {n, static_cast<int16_t>(n == 18 ? -36 : 0), static_cast<uint16_t>(random.below(20))};
  for (int part = 0; part < 3; part++) {
    for (int i = 0; i < 77; i++) sid.at[sid.count++] = {static_cast<uint16_t>(0x1000 + part * 0x100 + i), static_cast<int16_t>(-static_cast<int>(random.below(3))), static_cast<uint16_t>(random.below(256))};
  }
  band::Sets::Track &synth = s.track[2];
  synth.kind = band::UNIT_SYNTH;
  synth.at[synth.count++] = {1, 0, 80};
  synth.at[synth.count++] = {16, 0, 12};
  synth.at[synth.count++] = {17, 1, 7};
  band::Sets::Track &gear = s.track[11];
  gear.kind = band::UNIT_GEAR;
  gear.at[gear.count++] = {17, -48, static_cast<uint16_t>(band::kFullValue)};
}

bool same_sets(const band::Sets &a, const band::Sets &b) {
  for (int t = 0; t < band::kTracks; t++) {
    const band::Sets::Track &x = a.track[t], &y = b.track[t];
    if (x.count != y.count || (x.count && x.kind != y.kind)) return false;
    for (int i = 0; i < x.count; i++) {
      if (x.at[i].number != y.at[i].number || x.at[i].low != y.at[i].low || x.at[i].value != y.at[i].value) return false;
    }
  }
  return true;
}

TEST(midi_file_round_trip) {
  for (uint32_t seed = 1; seed <= 25; seed++) {
    test::Random random(seed * 31);
    Rig rig;
    rig.beats = 1 + static_cast<int>(random.below(9));
    rig.tell();
    random_song(rig, random, 1 + static_cast<int>(random.below(12)), static_cast<int>(random.below(10)));
    Song &s = rig.song;
    s.tempo = static_cast<uint16_t>(3000 + random.below(27001));
    s.repeat = random.below(2);
    s.date = 1797724800 + static_cast<int64_t>(random.below(100000));
    strcpy(s.title, "S\xC3\xA4ntis 3");
    for (int t = 0; t < band::kTracks; t++) {
      snprintf(s.track[t].name, Song::kName, "Instrument %d", t);
      s.track[t].early = static_cast<int16_t>(static_cast<int>(random.below(1001)) - 500);
      s.track[t].voices = static_cast<uint8_t>(random.below(9));
      s.track[t].slot = static_cast<uint8_t>(random.below(4));
      s.track[t].drums = random.below(4) == 0;
    }
    File f;
    if (!CHECK(f.write(rig.looper, s))) continue;
    CHECK_EQ(f.bars, band::bars_to_play(rig.looper, s));
    CHECK(f.open() == nullptr);
    CHECK(f.reader->ours() && !f.reader->changed() && !f.reader->cut_short());
    CHECK_EQ(f.reader->date(), s.date);
    CHECK_EQ(f.reader->beats(), s.beats);
    Rig other;
    MidiReader::Left left;
    f.reader->load(other.looper, other, other.now, other.song, left);
    CHECK(same_song(s, other.song));
    CHECK(same_patterns(*rig.store, *other.store));
    CHECK_EQ(left.notes + left.values + left.bars + left.parts, 0);

    // Other programs do not know our events. Read as they do, the same is heard
    std::vector<uint8_t> plain = f.bytes;
    for (size_t i = 0; i + 4 < plain.size(); i++) {
      if (memcmp(&plain[i], "QBnd", 4) == 0) plain[i] = 'q';  // a chunk they do not know
    }
    CHECK(f.reader->open(plain.data(), plain.size()) == nullptr || f.reader->parts() == 0);
    CHECK(!f.reader->ours());
    for (int p = 0; p < f.reader->parts(); p++) {
      CHECK(std::abs(f.reader->tempo() - s.tempo) <= 1);
      int track = 0;
      while (track < band::kTracks && strcmp(f.reader->part(p).name, s.track[track].name) != 0) track++;
      if (!CHECK(track < band::kTracks)) continue;
      CHECK_EQ(f.reader->part(p).channel == 9, s.track[track].drums);
      Heard want;
      band::play_through(rig.looper, s, track, f.bars, want);
      CHECK_EQ(f.reader->part(p).notes, static_cast<uint32_t>(std::count_if(want.all.begin(), want.all.end(), [](const Note &n) { return std::get<1>(n) == 0x90; })));
    }
  }
}

TEST(midi_file_staged_while_the_loops_play) {
  // Read into a looper that nothing plays, then taken over at once: the same as load(). Tracks
  // without an instrument are left out and counted
  test::Random random(77);
  Rig rig;
  random_song(rig, random, 12, 4);
  for (int t = 0; t < band::kTracks; t++) rig.store->pattern[t][1].insert(make_note(0, 100, 40 + t, 90));
  File f;
  if (!CHECK(f.write(rig.looper, rig.song)) || !CHECK(f.open() == nullptr && f.reader->ours())) return;
  Rig playing, staging;
  playing.store->pattern[3][0].insert(make_note(0, 100, 30, 90));
  MidiReader::Left left;
  Song staged;
  uint16_t used[band::kTracks];
  CHECK(f.reader->stage(staging.looper, staged, left, used));
  CHECK_EQ(playing.store->pattern[3][0].count(), 1);  // nothing changed yet
  CHECK(playing.sent.empty());
  for (int t = 0; t < band::kTracks; t++) CHECK(used[t] >> 1 & 1);
  const uint16_t all = (1u << band::kTracks) - 1;
  MidiReader::swap_in(staging.looper, used, all, staged, playing.looper, playing, playing.now, playing.song, left);
  CHECK(same_song(rig.song, playing.song) && same_patterns(*rig.store, *playing.store));
  CHECK_EQ(left.parts, 0);
  // Without the instruments of tracks 2 and 9
  Rig some;
  CHECK(f.reader->stage(staging.looper, staged, left, used));
  MidiReader::swap_in(staging.looper, used, static_cast<uint16_t>(all & ~(1u << 2) & ~(1u << 9)), staged, some.looper, some, some.now, some.song, left);
  CHECK_EQ(left.parts, 2);
  for (int t = 0; t < band::kTracks; t++) {
    for (int slot = 0; slot < band::kSlots; slot++) {
      const bool gone = t == 2 || t == 9;
      CHECK_EQ(some.store->pattern[t][slot].count(), gone ? 0 : rig.store->pattern[t][slot].count());
    }
  }
  // From another program, as load() does it
  std::vector<uint8_t> plain = f.bytes;
  for (size_t i = 0; i + 4 < plain.size(); i++) {
    if (memcmp(&plain[i], "QBnd", 4) == 0) plain[i] = 'q';
  }
  if (!CHECK(f.reader->open(plain.data(), plain.size()) == nullptr && !f.reader->ours())) return;
  int8_t to[MidiReader::kParts];
  for (int p = 0; p < MidiReader::kParts; p++) to[p] = static_cast<int8_t>(p < f.reader->parts() ? p % band::kTracks : -1);
  Rig loaded, swapped;
  MidiReader::Left by_load, by_swap;
  f.reader->load(to, false, kAnyVoices, *f.work, loaded.looper, loaded, loaded.now, loaded.song, by_load);
  Rig fresh;  // a stage with patterns of before in it, which must not come along
  for (int t = 0; t < band::kTracks; t++) fresh.store->pattern[t][15].insert(make_note(0, 100, 99, 90));
  f.reader->stage(to, false, kAnyVoices, *f.work, fresh.looper, staged, by_swap, used);
  MidiReader::swap_in(fresh.looper, used, all, staged, swapped.looper, swapped, swapped.now, swapped.song, by_swap);
  CHECK(same_song(loaded.song, swapped.song) && same_patterns(*loaded.store, *swapped.store));
  CHECK_EQ(by_load.notes + by_load.values + by_load.parts, by_swap.notes + by_swap.values + by_swap.parts);
}

TEST(midi_file_changed_elsewhere) {
  // One note has another pitch. Then the notes of the file count, and each track finds its place
  Rig rig;
  for (int t : {2, 5}) {
    for (int i = 0; i < 4; i++) rig.store->pattern[t][0].insert(make_note(static_cast<uint32_t>(i) * 960, 480, 60 + i, 100));
  }
  rig.song.track[2].slot = rig.song.track[5].slot = 0;
  strcpy(rig.song.track[2].name, "Lead");
  File f;
  CHECK(f.write(rig.looper, rig.song));
  size_t at = f.bytes.size() - 1;
  while (!(f.bytes[at] == 62 && f.bytes[at + 1] == 100)) at--;
  f.bytes[at] = 50;
  while (!(f.bytes[at] == 62 && f.bytes[at + 1] == 0)) at++;
  f.bytes[at] = 50;
  CHECK(f.open() == nullptr);
  CHECK(!f.reader->ours() && f.reader->changed());
  const MidiReader::Instrument have[] = {{0, false, "Other"}, {2, false, "Lead"}, {5, false, "More"}};
  int8_t to[MidiReader::kParts];
  f.reader->propose(have, 3, to);
  CHECK_EQ(f.reader->parts(), 2);
  CHECK_EQ(to[0], 2);
  CHECK_EQ(to[1], 5);
  Rig other;
  MidiReader::Left left;
  f.reader->load(to, false, kAnyVoices, *f.work, other.looper, other, other.now, other.song, left);
  CHECK_EQ(notes_of(other.looper, other.song, 2).size(), 4);
  CHECK(notes_of(other.looper, other.song, 5)[2] == Note(1920, 480, 50, 100));
  // A broken pattern of ours is no reason not to play the notes
  Rig third;
  CHECK(f.write(rig.looper, rig.song));
  const Own written = find_own(f.bytes);
  if (!CHECK(!written.patterns.empty())) return;
  f.bytes[written.patterns[0].first + 8] ^= 1;
  CHECK(f.open() == nullptr);
  CHECK(!f.reader->ours() && !f.reader->changed());
  CHECK_EQ(f.reader->parts(), 2);
}

TEST(midi_file_too_long_to_write_out) {
  // The loops are short and the song is very long: what others hear is cut, here nothing is
  Rig rig;
  for (int t = 0; t < 12; t++) {
    for (int i = 0; i < 200; i++) rig.store->pattern[t][0].insert(make_note(static_cast<uint32_t>(i) * 19, 10, 40 + i % 50, 100));
    rig.song.scene[0][t] = 0;
  }
  rig.song.scenes = 1;
  rig.song.entries = 4;
  for (int i = 0; i < 4; i++) rig.song.order[i] = {0, 255};
  File f;
  CHECK(f.write(rig.looper, rig.song));
  CHECK(f.bars > 10 && f.bars < 1020);
  CHECK(f.open() == nullptr && f.reader->ours());
  Rig other;
  MidiReader::Left left;
  f.reader->load(other.looper, other, other.now, other.song, left);
  CHECK(same_song(rig.song, other.song) && same_patterns(*rig.store, *other.store));
  CHECK(!f.write(rig.looper, rig.song, 10000));  // not even the patterns fit
}

TEST(midi_file_from_elsewhere) {
  // Type 1, 480 in a beat, names, running status, ends as starts with 0, sysex in between
  Made m(1, 4, 480);
  m.begin();
  m.name("A Song");
  m.add(0, {0xFF, 0x51, 3, 0x06, 0x1A, 0x80});  // 150 beats a minute
  m.add(0, {0xFF, 0x58, 4, 3, 2, 24, 8});       // 3/4
  m.add(5000, {0xFF, 0x51, 3, 0x07, 0xA1, 0x20});
  m.add(0, {0xFF, 0x58, 4, 4, 2, 24, 8});
  m.end();
  m.begin();
  m.name("Bass");
  m.add(0, {0xC0, 33});
  m.add(0, {0xB0, 7, 100});
  m.add(0, {0x90, 40, 90});
  m.add(240, {40, 0});
  m.add(0, {0xF0, 3, 1, 2, 0xF7});
  m.add(80, {0x90, 43, 91});
  m.add(160, {43, 0});
  m.add(0, {0xB0, 123, 0});
  m.add(0, {0xC0, 34});
  m.end();
  m.text("XFIH");
  m.number(3, 4);
  m.text("abc");
  m.begin();
  m.name("Kit");
  m.add(480, {0x99, 36, 120});
  m.add(0, {0x99, 42, 80});
  m.add(60, {0x89, 36, 64});
  m.add(0, {0x89, 42, 64});
  m.end();
  m.begin();
  m.name("Chords");
  m.add(0, {0x92, 60, 70});
  m.add(0, {64, 70});
  m.add(0, {67, 70});
  m.add(1440, {60, 0});
  m.add(0, {64, 0});
  m.add(0, {67, 0});
  m.end();
  std::unique_ptr<MidiReader> r(new MidiReader);
  CHECK(r->open(m.all.data(), m.all.size()) == nullptr);
  CHECK(strcmp(r->title(), "A Song") == 0);
  CHECK_EQ(r->tempo(), 15000);
  CHECK_EQ(r->beats(), 3);
  CHECK(!r->cut_short());
  if (!CHECK_EQ(r->parts(), 3)) return;
  CHECK(strcmp(r->part(0).name, "Bass") == 0 && r->part(0).program == 33 && r->part(0).notes == 2 && r->part(0).at_once == 1);
  CHECK(r->part(1).channel == 9 && r->part(1).at_once == 2);
  CHECK(r->part(2).at_once == 3 && r->part(2).lowest == 60 && r->part(2).highest == 67);

  const MidiReader::Instrument have[] = {{0, false, "SID"}, {1, true, "Drums"}, {3, false, "bass"}};
  int8_t to[MidiReader::kParts];
  r->propose(have, 3, to);
  CHECK_EQ(to[0], 3);  // by its name
  CHECK_EQ(to[1], 1);
  CHECK_EQ(to[2], 0);
  const MidiReader::Instrument tunes[] = {{0, false, "SID"}, {1, false, "Synth"}, {2, false, "Bridge"}};
  int8_t nowhere[MidiReader::kParts];
  r->propose(tunes, 3, nowhere);
  CHECK_EQ(nowhere[1], -1);
  Rig rig;
  std::unique_ptr<MidiReader::Work> work(new MidiReader::Work);
  MidiReader::Left left;
  const uint8_t voices[band::kTracks] = {2};
  r->load(to, false, voices, *work, rig.looper, rig, rig.now, rig.song, left);
  CHECK(band::is_good(rig.song));
  CHECK_EQ(rig.song.tempo, 15000);
  CHECK_EQ(left.tempos, 1);
  CHECK_EQ(left.beats, 1);
  CHECK(left.programs);
  CHECK_EQ(left.crowded, 1);
  CHECK(notes_of(rig.looper, rig.song, 3) == (std::vector<Note>{{0, 480, 40, 90}, {640, 320, 43, 91}}));
  CHECK(notes_of(rig.looper, rig.song, 1) == (std::vector<Note>{{960, 120, 36, 120}, {960, 120, 42, 80}}));
  CHECK(notes_of(rig.looper, rig.song, 0) == (std::vector<Note>{{0, 2880, 60, 70}, {0, 2880, 64, 70}, {0, 2880, 67, 70}}));
  bool volume = false, program = false;
  const auto look = [&] {
    for (int i = 0; i < rig.store->pattern[3][0].count(); i++) {
      const Event &e = rig.store->pattern[3][0].at(i);
      volume = volume || (e.kind == band::EVENT_CONTROL && e.a == 7 && e.b == 100);
      program = program || (e.kind == band::EVENT_PROGRAM && e.a == 33);
    }
  };
  look();
  CHECK(volume && !program);
  for (int i = 0; i < rig.store->pattern[3][0].count(); i++) {
    const Event &e = rig.store->pattern[3][0].at(i);
    CHECK(!(e.kind == band::EVENT_CONTROL && e.a == 123));
  }
  r->load(to, true, voices, *work, rig.looper, rig, rig.now, rig.song, left);
  look();
  CHECK(program && !left.programs);
}

TEST(midi_file_ends_where_its_tracks_say) {
  Made m(1, 1, 480);
  m.begin();
  m.add(0, {0x90, 40, 90});
  m.add(240, {0x80, 40, 0});
  m.add(0, {0xFF, 0x2F, 0});
  m.add(0, {0x90, 50, 90});  // after the end of the track, in its chunk
  m.add(240, {0x80, 50, 0});
  const size_t n = m.all.size() - m.from;
  for (size_t i = 0; i < 4; i++) m.all[m.from - 4 + i] = static_cast<uint8_t>(n >> (24 - 8 * i));
  std::unique_ptr<MidiReader> r(new MidiReader);
  CHECK(r->open(m.all.data(), m.all.size()) == nullptr);
  CHECK(r->parts() == 1 && r->part(0).notes == 1);
  Made zero(1, 1, 0);  // no ticks in a beat
  zero.begin();
  zero.add(0, {0x90, 40, 90});
  zero.add(240, {0x80, 40, 0});
  zero.end();
  const char *const said = r->open(zero.all.data(), zero.all.size());
  CHECK(said && strcmp(said, "This is not a MIDI file") == 0);
}

TEST(midi_file_of_type_0_and_film) {
  // All channels in one track
  Made m(0, 1, 96);
  m.begin();
  m.add(0, {0x90, 60, 70});
  m.add(0, {0x91, 48, 71});
  m.add(96, {0x80, 60, 0});
  m.add(96, {0x81, 48, 0});
  m.end();
  std::unique_ptr<MidiReader> r(new MidiReader);
  CHECK(r->open(m.all.data(), m.all.size()) == nullptr);
  CHECK_EQ(r->parts(), 2);
  CHECK_EQ(r->part(1).notes, 1);
  // 25 pictures a second with 40 parts: a thousandth of a second, 1.92 ticks at 120
  Made film(1, 1, 0xE728);
  film.begin();
  film.add(1000, {0x90, 60, 70});
  film.add(500, {0x80, 60, 0});
  film.end();
  CHECK(r->open(film.all.data(), film.all.size()) == nullptr);
  int8_t to[MidiReader::kParts];
  everything_to(to, *r);
  Rig rig;
  std::unique_ptr<MidiReader::Work> work(new MidiReader::Work);
  MidiReader::Left left;
  r->load(to, false, kAnyVoices, *work, rig.looper, rig, rig.now, rig.song, left);
  CHECK(notes_of(rig.looper, rig.song, 0) == (std::vector<Note>{{1920, 960, 60, 70}}));
  // What is refused
  CHECK(r->open(m.all.data(), 13) != nullptr);
  for (const auto &[place, value] : {std::pair<size_t, int>{0, 'X'}, {9, 2}, {13, 0}}) {
    std::vector<uint8_t> bad = m.all;
    bad[place] = static_cast<uint8_t>(value);
    CHECK(r->open(bad.data(), bad.size()) != nullptr);
  }
  Made silent(1, 1, 96);
  silent.begin();
  silent.end();
  CHECK(r->open(silent.all.data(), silent.all.size()) != nullptr);
}

TEST(midi_file_bars_of_all_kinds) {
  const int table[][3] = {{4, 2, 4}, {6, 3, 3}, {7, 3, 7}, {12, 3, 6}, {2, 1, 4}, {12, 2, 6}, {5, 4, 5}, {0, 2, 4}, {1, 7, 4}};
  for (const auto &t : table) {
    Made m(1, 1, 96);
    m.begin();
    m.add(0, {0xFF, 0x58, 4, t[0], t[1], 24, 8});
    m.add(0, {0x90, 60, 70});
    m.add(96, {0x80, 60, 0});
    m.end();
    std::unique_ptr<MidiReader> r(new MidiReader);
    CHECK(r->open(m.all.data(), m.all.size()) == nullptr);
    CHECK_EQ(r->beats(), t[2]);
  }
}

TEST(midi_file_long_and_full) {
  // Songs of any length and density from elsewhere: each note is there, or counted
  struct Case {
    int bars, every, at_once, differ;  // bars, ticks between notes, how many together, when they repeat
  };
  for (const Case c : {Case{90, 240, 3, 8}, Case{300, 120, 1, 4}, Case{700, 960, 2, 1000}, Case{1500, 3840, 1, 5000}, Case{40, 240, 30, 2},
                       Case{60, 30, 4, 100}, Case{300, 60, 5, 1000}}) {
    Made m(1, 1, 960);
    m.begin();
    int notes = 0;
    uint32_t wait = 0;
    for (int t = 0; t < c.bars * 3840; t += c.every) {
      for (int k = 0; k < c.at_once; k++) {
        m.add(wait, {0x90, 20 + (t / 3840 % c.differ * 7 + k) % 100, 90});
        wait = 0;
        notes++;
      }
      for (int k = 0; k < c.at_once; k++) m.add(k ? 0 : static_cast<uint32_t>(c.every - 5), {0x80, 20 + (t / 3840 % c.differ * 7 + k) % 100, 0});
      wait = 5;
    }
    m.end();
    std::unique_ptr<MidiReader> r(new MidiReader);
    if (m.all.size() > band::kMostFile) {
      CHECK(r->open(m.all.data(), m.all.size()) != nullptr);
      continue;
    }
    CHECK(r->open(m.all.data(), m.all.size()) == nullptr);
    CHECK_EQ(r->bars(), c.bars);
    int8_t to[MidiReader::kParts];
    everything_to(to, *r);
    Rig rig;
    std::unique_ptr<MidiReader::Work> work(new MidiReader::Work);
    MidiReader::Left left;
    r->load(to, false, kAnyVoices, *work, rig.looper, rig, rig.now, rig.song, left);
    CHECK(band::is_good(rig.song));
    CHECK_EQ(band::bars_of(rig.song) + static_cast<int>(left.bars), c.bars);
    CHECK_EQ(count_notes(rig.looper, rig.song) + static_cast<int>(left.notes), notes);
    if (c.bars <= 700 && c.at_once <= 24 && c.every >= 120) CHECK_EQ(left.notes, 0);
    if (c.at_once > 24) CHECK_EQ(left.notes, notes / c.at_once * (c.at_once - 24));
  }
}

TEST(midi_file_knows_the_knobs_before) {
  // A knob that is moved once at the start holds in each scene, also when the song starts there
  Made m(1, 1, 960);
  m.begin();
  m.add(0, {0xB0, 74, 33});
  m.add(0, {0xE0, 0, 80});
  for (int b = 0; b < 16; b++) {
    m.add(0, {0x90, 40 + b, 90});
    m.add(3840, {0x80, 40 + b, 0});
  }
  m.end();
  std::unique_ptr<MidiReader> r(new MidiReader);
  CHECK(r->open(m.all.data(), m.all.size()) == nullptr);
  int8_t to[MidiReader::kParts];
  everything_to(to, *r);
  Rig rig;
  std::unique_ptr<MidiReader::Work> work(new MidiReader::Work);
  MidiReader::Left left;
  r->load(to, false, kAnyVoices, *work, rig.looper, rig, rig.now, rig.song, left);
  if (!CHECK(rig.song.entries > 1)) return;
  for (int i = 0; i < rig.song.entries; i++) {
    const Pattern &p = rig.store->pattern[0][rig.song.scene[rig.song.order[i].scene][0]];
    bool filter = false, bend = false;
    for (int k = 0; k < p.count() && p.at(k).at == 0; k++) {
      filter = filter || (p.at(k).kind == band::EVENT_CONTROL && p.at(k).a == 74 && p.at(k).b == 33);
      bend = bend || (p.at(k).kind == band::EVENT_BEND && p.at(k).b == 80);
    }
    CHECK(filter && bend);
  }
}

TEST(midi_file_that_is_broken) {
  // Cut off, and with bytes that are not what they were. Whatever comes out is in range
  test::Random random(99);
  Rig rig;
  random_song(rig, random, 5, 6);
  File good;
  CHECK(good.write(rig.looper, rig.song));
  Made small(1, 2, 480);
  small.begin();
  small.name("x");
  small.add(0, {0xFF, 0x51, 3, 0x06, 0x1A, 0x80});
  small.end();
  small.begin();
  for (int i = 0; i < 40; i++) {
    small.add(0, {0x90, 40 + i, 90});
    small.add(100, {0xB0, 64, i});
    small.add(0, {0x80, 40 + i, 0});
  }
  small.end();
  File f;
  Rig other;
  int opened = 0, ours = 0;
  for (int i = 0; i < 1500; i++) {
    f.bytes = i % 2 ? small.all : good.bytes;
    if (random.below(3) == 0) f.bytes.resize(random.below(static_cast<uint32_t>(f.bytes.size()) + 1));
    for (uint32_t k = random.below(12); k > 0 && !f.bytes.empty(); k--) {
      f.bytes[random.below(random.below(2) ? 600 : static_cast<uint32_t>(f.bytes.size())) % f.bytes.size()] = static_cast<uint8_t>(random.below(4) ? random.below(256) : 255);
    }
    if (f.open()) continue;
    opened++;
    MidiReader::Left left;
    if (f.reader->ours()) {
      ours++;
      f.reader->load(other.looper, other, other.now, other.song, left);
    } else {
      int8_t to[MidiReader::kParts];
      for (int8_t &t : to) t = static_cast<int8_t>(random.below(256));
      f.reader->load(to, random.below(2), kAnyVoices, *f.work, other.looper, other, other.now, other.song, left);
    }
    CHECK(band::is_good(other.song));
    for (int t = 0; t < band::kTracks; t++) {
      for (int slot = 0; slot < band::kSlots; slot++) {
        const Pattern &p = other.store->pattern[t][slot];
        for (int k = 0; k < p.count(); k++) {
          if (!band::is_good(p.at(k)) || (k && p.at(k).at < p.at(k - 1).at)) CHECK(false);
        }
      }
    }
  }
  CHECK(opened > 300);
  CHECK(ours > 5);
  // One bit of what the checksum is about, nothing else. Most of these would still make sense, so
  // only the checksum can tell: a note with another velocity, a knob with another value, a date
  const Own own = find_own(good.bytes);
  std::vector<std::pair<size_t, size_t>> parts = own.patterns;
  parts.push_back({own.head, own.head_size});
  for (int i = 0; i < 300; i++) {
    const auto &part = parts[random.below(static_cast<uint32_t>(parts.size()))];
    f.bytes = good.bytes;
    f.bytes[part.first + random.below(static_cast<uint32_t>(part.second))] ^= static_cast<uint8_t>(1u << random.below(8));
    f.open();
    if (!CHECK(!f.reader->ours())) break;
  }
  f.bytes = good.bytes;
  CHECK(f.open() == nullptr && f.reader->ours());
}

namespace {

// Its sum made right again, as somebody who knows how would do it
void sign(std::vector<uint8_t> &b, const Own &o) {
  uint32_t crc = qsid::crc32(&b[o.head], o.head_size);
  for (const auto &p : o.patterns) crc = qsid::crc32(&b[p.first], p.second, crc);
  for (int i = 0; i < 4; i++) b[o.end + 1 + i] = static_cast<uint8_t>(crc >> (8 * i));
}

struct Enough : band::MidiOut {  // says it is enough after so many
  size_t most;
  std::vector<Note> all;
  explicit Enough(size_t most) : most(most) {}
  bool send(uint32_t tick, const uint8_t msg[3]) override {
    all.push_back({tick, msg[0] & 0xF0, msg[1], msg[2]});
    return all.size() < most;
  }
};

}  // namespace

TEST(midi_file_of_ours_in_the_old_way) {
  // Written before our data had a chunk of its own: still ours, and loaded the same
  test::Random random(41);
  Rig rig;
  random_song(rig, random, 6, 5);
  File f;
  if (!CHECK(f.write(rig.looper, rig.song))) return;
  const Own own = find_own(f.bytes);
  CHECK(own.head && own.end && !own.patterns.empty() && !own.tracks.empty());
  CHECK_EQ(f.bytes[8] << 8 | f.bytes[9], 1);
  CHECK_EQ(static_cast<int>(f.bytes[10] << 8 | f.bytes[11]), static_cast<int>(own.tracks.size()) + 1);  // MTrk only
  CHECK(f.open() == nullptr && f.reader->ours());
  for (int p = 0; p < f.reader->parts(); p++) CHECK(f.reader->part(p).own >= 0);
  f.bytes = old_style(f.bytes);
  CHECK(find_own(f.bytes).all.empty());
  CHECK(f.open() == nullptr);
  CHECK(f.reader->ours() && !f.reader->changed());
  Rig other;
  MidiReader::Left left;
  CHECK(f.reader->load(other.looper, other, other.now, other.song, left));
  CHECK(same_song(rig.song, other.song) && same_patterns(*rig.store, *other.store));
  for (int p = 0; p < f.reader->parts(); p++) CHECK(f.reader->part(p).own >= 0);
  // A record that does not fit, or a version that comes later: read as a file of another program
  File g;
  CHECK(g.write(rig.looper, rig.song));
  const Own mine = find_own(g.bytes);
  std::vector<uint8_t> good = g.bytes;
  g.bytes[mine.all.back().first + 3] ^= 0x40;
  CHECK(g.open() == nullptr && !g.reader->ours());
  g.bytes = good;
  g.bytes[mine.all.front().first - 1] = band::kOwnVersion + 1;
  CHECK(g.open() == nullptr && !g.reader->ours());
  g.bytes = good;
  CHECK(g.open() == nullptr && g.reader->ours());
}

TEST(midi_file_with_a_track_past_the_chunks) {
  // A record says that chunk 256 or 65535 has a track. No more chunks than 256 are kept, so the
  // file is not taken as ours, and nothing is written past what the reader has
  test::Random random(43);
  Rig rig;
  random_song(rig, random, 4, 4);
  File f;
  if (!CHECK(f.write(rig.looper, rig.song))) return;
  const Own own = find_own(f.bytes);
  if (!CHECK(!own.tracks.empty())) return;
  struct Guarded {
    MidiReader reader;
    uint8_t after[1 << 17];
  };
  std::unique_ptr<Guarded> g(new Guarded);
  for (const uint32_t chunk : {256u, 65535u}) {
    std::vector<uint8_t> b = f.bytes;
    b[own.tracks[0].first + 1] = static_cast<uint8_t>(chunk >> 8);
    b[own.tracks[0].first + 2] = static_cast<uint8_t>(chunk);
    memset(g->after, 0x5A, sizeof(g->after));
    CHECK(g->reader.open(b.data(), b.size()) == nullptr);
    CHECK(!g->reader.ours());
    CHECK(std::all_of(g->after, g->after + sizeof(g->after), [](uint8_t v) { return v == 0x5A; }));
  }
  CHECK(g->reader.open(f.bytes.data(), f.bytes.size()) == nullptr && g->reader.ours());
}

// A copy of the bytes that ends where memory begins that cannot be read, so that a read past the
// end of a file stops the tests at once. The bytes themselves cannot be written either
class Fenced {
 public:
  explicit Fenced(const std::vector<uint8_t> &bytes) {
#ifdef _WIN32
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    const size_t page = info.dwPageSize;
#else
    const size_t page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
#endif
    const size_t pages = (bytes.size() + page - 1) / page + 1;
    total_ = (pages + 1) * page;
#ifdef _WIN32
    base_ = static_cast<uint8_t *>(VirtualAlloc(nullptr, total_, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
#else
    void *m = mmap(nullptr, total_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    base_ = m == MAP_FAILED ? nullptr : static_cast<uint8_t *>(m);
#endif
    if (!base_) return;
    uint8_t *const at = base_ + pages * page - bytes.size();
    if (!bytes.empty()) memcpy(at, bytes.data(), bytes.size());
#ifdef _WIN32
    DWORD was;
    ok_ = VirtualProtect(base_ + pages * page, page, PAGE_NOACCESS, &was) && VirtualProtect(base_, pages * page, PAGE_READONLY, &was);
#else
    ok_ = mprotect(base_ + pages * page, page, PROT_NONE) == 0 && mprotect(base_, pages * page, PROT_READ) == 0;
#endif
    at_ = at;
  }
  ~Fenced() {
#ifdef _WIN32
    if (base_) VirtualFree(base_, 0, MEM_RELEASE);
#else
    if (base_) munmap(base_, total_);
#endif
  }
  Fenced(const Fenced &) = delete;
  Fenced &operator=(const Fenced &) = delete;
  bool ok() const { return ok_; }
  const uint8_t *data() const { return at_; }

 private:
  uint8_t *base_ = nullptr;
  size_t total_ = 0;
  const uint8_t *at_ = nullptr;
  bool ok_ = false;
};

TEST(midi_file_with_a_record_cut_at_the_end) {
  // A file from outside whose last bytes are a record of a track, 1 to 3 bytes long, at the end of
  // our chunk. Nothing past the file is read. With a letter that we do not know in place of the T it is still ours
  test::Random random(47);
  Rig rig;
  random_song(rig, random, 3, 3);
  File f;
  if (!CHECK(f.write(rig.looper, rig.song))) return;
  const std::vector<uint8_t> &good = f.bytes;
  size_t own = 0;
  for (size_t i = 14; i + 8 <= good.size(); i++) {
    if (memcmp(&good[i], "QBnd", 4) == 0) own = i;
  }
  if (!CHECK(own > 0)) return;
  const uint32_t n = static_cast<uint32_t>(good[own + 4]) << 24 | good[own + 5] << 16 | good[own + 6] << 8 | good[own + 7];
  if (!CHECK_EQ(own + 8 + n, good.size())) return;  // ours is the last chunk
  std::unique_ptr<MidiReader> reader(new MidiReader);
  for (const char letter : {'T', 'Z'}) {
    for (uint8_t length = 1; length <= 3; length++) {
      std::vector<uint8_t> b = good;
      const uint8_t record[5] = {0, 0, 0, length, static_cast<uint8_t>(letter)};
      b.insert(b.end(), record, record + 5);
      b.resize(b.size() + length - 1, 0);
      const uint32_t m = n + 4 + length;
      for (int i = 0; i < 4; i++) b[own + 4 + i] = static_cast<uint8_t>(m >> (24 - 8 * i));
      const Fenced fenced(b);
      if (!CHECK(fenced.ok())) return;
      CHECK(reader->open(fenced.data(), b.size()) == nullptr);
      CHECK_EQ(reader->ours(), letter != 'T');  // a record that we do not know is passed over
    }
  }
  const Fenced fenced(good);
  CHECK(reader->open(fenced.data(), good.size()) == nullptr && reader->ours());
}

TEST(midi_file_signed_again_after_a_change) {
  // The head of one of ours is changed and its sum made right: it is ours only if all of the head
  // is in range, and a load that is refused changes nothing
  test::Random random(31);
  Rig rig;
  random_song(rig, random, 5, 6);
  File good;
  CHECK(good.write(rig.looper, rig.song));
  const Own own = find_own(good.bytes);
  if (!CHECK(own.head && own.end && !own.patterns.empty())) return;
  File f;
  Rig other;
  int ours = 0, not_ours = 0;
  for (int i = 0; i < 3000; i++) {
    f.bytes = good.bytes;
    for (uint32_t k = 1 + random.below(3); k > 0; k--) {
      // Mostly what says how much is in it: tempo, beats, repeat, scenes, entries, patterns
      const size_t at = random.below(2) ? 9 + random.below(7) : 24 + random.below(static_cast<uint32_t>(own.head_size - 24));
      f.bytes[own.head + at] = static_cast<uint8_t>(random.below(4) ? random.below(256) : f.bytes[own.head + at] + 1);
    }
    if (i == 0) f.bytes[own.head + 14] = 199;  // the entries of the review
    sign(f.bytes, own);
    if (f.open()) continue;
    other.song.tempo = 777;  // not a tempo a song can have
    const Song before = other.song;
    MidiReader::Left left;
    const bool loaded = f.reader->load(other.looper, other, other.now, other.song, left);
    CHECK_EQ(loaded, f.reader->ours());
    if (loaded) {
      ours++;
      CHECK(band::is_good(other.song));
      CHECK(band::bars_of(other.song) >= 0);
    } else {
      not_ours++;
      CHECK(memcmp(&before, &other.song, sizeof(Song)) == 0);
    }
    if (i == 0) CHECK(!loaded);
  }
  CHECK(ours > 20);
  CHECK(not_ours > 20);
}

TEST(midi_file_running_status_over_meta_and_sysex) {
  // It goes on over a meta event, as in many files, but not over a sysex. And a meta event that
  // says it is longer than its chunk ends the chunk there
  {
    Made m(1, 1, 480);
    m.begin();
    m.add(0, {0x90, 60, 90});
    m.add(0, {0xFF, 0x01, 1, 'x'});
    m.add(240, {60, 0});
    m.add(0, {62, 90});
    m.add(240, {62, 0});
    m.end();
    std::unique_ptr<MidiReader> r(new MidiReader);
    CHECK(r->open(m.all.data(), m.all.size()) == nullptr);
    CHECK(!r->cut_short());
    if (CHECK_EQ(r->parts(), 1)) CHECK_EQ(r->part(0).notes, 2);
  }
  {
    Made m(1, 1, 480);
    m.begin();
    m.add(0, {0x90, 60, 90});
    m.add(0, {0xF0, 1, 0xF7});
    m.add(240, {60, 0});
    m.add(0, {62, 90});
    m.end();
    std::unique_ptr<MidiReader> r(new MidiReader);
    CHECK(r->open(m.all.data(), m.all.size()) == nullptr);
    CHECK(r->cut_short());
    if (CHECK_EQ(r->parts(), 1)) CHECK_EQ(r->part(0).notes, 1);
  }
  {
    Made m(1, 2, 480);
    m.begin();
    m.add(0, {0xFF, 0x03, 100, 'A', 'B'});
    m.end();
    m.begin();
    m.name("Real");
    for (int i = 0; i < 40; i++) {
      m.add(0, {0x90, 40 + i, 90});
      m.add(100, {0x80, 40 + i, 0});
    }
    m.end();
    std::unique_ptr<MidiReader> r(new MidiReader);
    CHECK(r->open(m.all.data(), m.all.size()) == nullptr);
    CHECK(r->cut_short());
    CHECK_EQ(strlen(r->title()), 0u);
    if (CHECK_EQ(r->parts(), 1)) CHECK_EQ(r->part(0).notes, 40);
  }
}

TEST(midi_file_with_many_tracks) {
  // A key held at the end of a track is let go there, and not by the next track or file. Tracks
  // after 256 are left out, and said to be
  Made m(1, 300, 480);
  m.begin();
  m.add(0, {0x90, 60, 90});  // never let go, below 64 and above
  m.add(0, {0x90, 100, 90});
  m.end();
  m.begin();
  m.add(100, {0x80, 60, 0});  // ends without a start
  m.add(0, {0x80, 100, 0});
  m.add(0, {0x90, 62, 90});
  m.add(100, {0x80, 62, 0});
  m.end();
  for (int i = 2; i < 300; i++) {
    m.begin();
    if (i == 256) {  // the first that is left out
      m.add(0, {0x93, 70, 90});
      m.add(100, {0x83, 70, 0});
    }
    m.end();
  }
  std::unique_ptr<MidiReader> r(new MidiReader);
  CHECK(r->open(m.all.data(), m.all.size()) == nullptr);
  CHECK(r->cut_short());
  if (!CHECK_EQ(r->parts(), 2)) return;
  CHECK(r->part(0).chunk == 0 && r->part(0).notes == 2 && r->part(0).lowest == 60 && r->part(0).highest == 100);
  CHECK(r->part(1).chunk == 1 && r->part(1).notes == 1 && r->part(1).lowest == 62);
  // A file whose track stops without an end, with a key held
  Made cut(1, 1, 480);
  cut.begin();
  cut.add(0, {0x90, 101, 90});
  cut.all[cut.from - 1] = static_cast<uint8_t>(cut.all.size() - cut.from);
  CHECK(r->open(cut.all.data(), cut.all.size()) == nullptr);
  Made next(1, 1, 480);
  next.begin();
  next.add(100, {0x80, 101, 0});
  next.add(0, {0x90, 50, 90});
  next.add(100, {0x80, 50, 0});
  next.end();
  CHECK(r->open(next.all.data(), next.all.size()) == nullptr);
  if (CHECK_EQ(r->parts(), 1)) CHECK(r->part(0).notes == 1 && r->part(0).lowest == 50);
}

TEST(midi_file_with_a_long_silence) {
  // Longer than the 4 bytes of a wait can say: it goes as several, and every time is right
  Rig rig;
  rig.beats = 9;
  rig.tell();
  Song &s = rig.song;
  s.beats = 9;
  s.scenes = 2;
  for (int t = 0; t < band::kTracks; t++) s.scene[0][t] = s.scene[1][t] = band::kNothing;
  s.scene[0][0] = 0;
  s.entries = band::kMostEntries;
  for (int i = 0; i < s.entries; i++) s.order[i] = {1, 255};
  s.order[0] = {0, 1};
  s.order[s.entries - 1] = {0, 1};
  rig.store->pattern[0][0].insert(make_note(0, 100, 64, 90));
  s.scene[0][1] = 0;  // and a knob alone, the same message on both sides of the silence
  Event knob = {};
  knob.kind = band::EVENT_CONTROL;
  knob.a = 7;
  knob.b = 100;
  rig.store->pattern[1][0].insert(knob);
  CHECK(band::is_good(s));
  const int bars = band::bars_of(s);
  CHECK(int64_t{bars} * 9 * 960 > (1 << 28));
  File f;
  if (!CHECK(f.write(rig.looper, s))) return;
  CHECK_EQ(f.bars, bars);
  CHECK(f.open() == nullptr);
  CHECK(f.reader->ours());
  CHECK(!f.reader->cut_short());
  CHECK_EQ(f.reader->bars(), bars);
  if (CHECK_EQ(f.reader->parts(), 1)) CHECK_EQ(f.reader->part(0).notes, 2);
  // Other programs end running status at a meta event, so there is a status after each
  int splits = 0;
  for (size_t i = 0; i + 4 < f.bytes.size(); i++) {
    if (f.bytes[i] != 0xFF || f.bytes[i + 1] != 0x01 || f.bytes[i + 2] != 0) continue;
    splits++;
    size_t k = i + 3;
    while (f.bytes[k] & 0x80) k++;
    CHECK(f.bytes[k + 1] & 0x80);
  }
  CHECK(splits >= 2);
}

TEST(midi_file_play_through_that_is_told_it_is_enough) {
  // What was struck still ends, with the pedal and the bend
  test::Random random(12);
  for (int round = 0; round < 40; round++) {
    Rig rig;
    random_song(rig, random, 3, 4);
    for (int t = 0; t < 3; t++) {
      Pattern &p = rig.store->pattern[t][rig.song.track[t].slot];
      Event pedal = {};
      pedal.kind = band::EVENT_CONTROL;
      pedal.a = 64;
      pedal.b = 127;
      p.insert(pedal);
      Event bend = {};
      bend.kind = band::EVENT_BEND;
      bend.a = 10;
      bend.b = 80;
      p.insert(bend);
    }
    for (int t = 0; t < 3; t++) {
      Enough out(1 + random.below(40));
      band::play_through(rig.looper, rig.song, t, band::bars_of(rig.song), out);
      for (size_t i = out.most; i < out.all.size(); i++) {  // what ends it, where it stopped
        CHECK_EQ(std::get<0>(out.all[i]), std::get<0>(out.all[out.most - 1]));
      }
      int down[128] = {};
      bool pedal = false, bent = false;
      for (const auto &[at, status, a, b] : out.all) {
        if (status == 0x90 && b) down[a]++;
        if (status == 0x80 || (status == 0x90 && !b)) {
          CHECK(down[a] > 0);  // only what was struck
          down[a] = 0;
        }
        if (status == 0xB0 && a == 64) pedal = b != 0;
        if (status == 0xE0) bent = a != 0 || b != 64;
      }
      CHECK(std::all_of(down, down + 128, [](int n) { return n == 0; }));
      CHECK(!pedal && !bent);
    }
  }
}

TEST(song_keeps_the_sounds_and_not_the_device) {
  // What band::in_song() says, for the numbers of every kind of unit
  using band::in_song;
  for (const uint8_t unit : {band::UNIT_SID, band::UNIT_SYNTH, band::UNIT_GEAR, band::UNIT_OTHER}) {
    CHECK(in_song(unit, band::SET_VOLUME, band::SETTING_VALUE));
    for (uint16_t n = 2; n < band::SET_OWN; n++) CHECK(!in_song(unit, n, band::SETTING_SWITCH));
    CHECK(!in_song(unit, 4096, band::SETTING_PRESS));
    CHECK(!in_song(unit, 18, band::SETTING_LEVEL));
    CHECK(in_song(unit, 17, band::SETTING_VALUE) && in_song(unit, 4096, band::SETTING_CHOICE) && in_song(unit, 19, band::SETTING_SWITCH));
  }
  CHECK(!in_song(band::UNIT_GEAR, band::kGearChannel, band::SETTING_VALUE));
  CHECK(!in_song(band::UNIT_GEAR, band::kGearCable, band::SETTING_VALUE));
  CHECK(in_song(band::UNIT_SID, band::kGearChannel, band::SETTING_CHOICE));  // the chip model of a SID
  CHECK(in_song(band::UNIT_GEAR, 21, band::SETTING_VALUE));                  // the sound of the gear
}

TEST(midi_file_keeps_the_sounds_of_the_instruments) {
  // Written and read again, exactly. Firmware of before passes over them and still reads all of the
  // rest as ours. A file without them, and one that is not ours, have none
  test::Random random(53);
  Rig rig;
  random_song(rig, random, 3, 4);
  std::unique_ptr<band::Sets> sets(new band::Sets), read(new band::Sets);
  some_sets(*sets, random);
  File f;
  if (!CHECK(f.write(rig.looper, rig.song, band::kMostFile, sets.get()))) return;
  CHECK(f.open() == nullptr && f.reader->ours());
  CHECK(f.reader->sets(*read));
  CHECK(same_sets(*sets, *read));
  CHECK_EQ(band::tracks_of(*read), 1 << 0 | 1 << 2 | 1 << 11);
  Rig other;
  MidiReader::Left left;
  CHECK(f.reader->load(other.looper, other, other.now, other.song, left));
  CHECK(same_patterns(*rig.store, *other.store));

  const Own own = find_own(f.bytes);
  if (!CHECK_EQ(own.sets.size(), size_t{3})) return;
  CHECK_EQ(own.sets[0].second, size_t{5 + 241 * 6});  // the SID's: 10 of its own and 3 sounds of 77
  std::vector<uint8_t> unknown = f.bytes;
  for (const auto &r : own.sets) unknown[r.first] = 'Z';  // as firmware of before sees them
  CHECK(f.reader->open(unknown.data(), unknown.size()) == nullptr && f.reader->ours());
  CHECK(f.reader->sets(*read) && band::tracks_of(*read) == 0);

  std::vector<uint8_t> old = old_style(f.bytes);
  CHECK(f.reader->open(old.data(), old.size()) == nullptr && f.reader->ours());
  CHECK(f.reader->sets(*read) && same_sets(*sets, *read));

  File none;
  if (!CHECK(none.write(rig.looper, rig.song))) return;
  CHECK(none.open() == nullptr && none.reader->ours());
  CHECK(none.reader->sets(*read) && band::tracks_of(*read) == 0);
  CHECK(none.bytes.size() < f.bytes.size());

  std::vector<uint8_t> changed = f.bytes;  // a note changed by another program
  if (!CHECK(!own.patterns.empty())) return;
  changed[own.patterns[0].first + 8] ^= 1;
  CHECK(f.reader->open(changed.data(), changed.size()) == nullptr && !f.reader->ours());
  CHECK(!f.reader->sets(*read) && band::tracks_of(*read) == 0);
}

TEST(midi_file_with_sounds_that_make_no_sense) {
  // A record of them that is too short, too long, for a track that is not there, twice for one
  // track, with a value out of range, number 0, none or too many: no settings at all, the rest is
  // still ours. One cut at the very end of the file is not read past
  test::Random random(59);
  Rig rig;
  random_song(rig, random, 3, 3);
  std::unique_ptr<band::Sets> sets(new band::Sets), read(new band::Sets);
  some_sets(*sets, random);
  File f;
  if (!CHECK(f.write(rig.looper, rig.song, band::kMostFile, sets.get()))) return;
  const Own own = find_own(f.bytes);
  if (!CHECK_EQ(own.sets.size(), size_t{3})) return;
  const size_t synth = own.sets[1].first;  // of track 2, 3 values
  const auto spoilt = [&](const std::function<void(std::vector<uint8_t> &)> &spoil) {
    std::vector<uint8_t> b = f.bytes;
    spoil(b);
    const Fenced fenced(b);
    if (!CHECK(fenced.ok())) return;
    CHECK(f.reader->open(fenced.data(), b.size()) == nullptr);
    CHECK(f.reader->ours());
    CHECK(!f.reader->sets(*read));
    CHECK_EQ(band::tracks_of(*read), 0);
  };
  spoilt([&](std::vector<uint8_t> &b) { b[synth + 3] = 4; });                 // says 4 values, has 3
  spoilt([&](std::vector<uint8_t> &b) { b[synth + 3] = 2; });                 // says 2
  spoilt([&](std::vector<uint8_t> &b) { b[synth + 3] = 0; });                 // none
  spoilt([&](std::vector<uint8_t> &b) { b[synth + 1] = band::kTracks; });     // no such track
  spoilt([&](std::vector<uint8_t> &b) { b[synth + 1] = 0; });                 // a second one for the SID
  spoilt([&](std::vector<uint8_t> &b) { b[synth + 5] = 0, b[synth + 6] = 0; });  // number 0
  spoilt([&](std::vector<uint8_t> &b) { b[synth + 9] = 0, b[synth + 10] = 0x40; });  // value 16384, little end first
  // Too many: 513 values, all of them there, in place of the 3 of the synth
  spoilt([&](std::vector<uint8_t> &b) {
    std::vector<uint8_t> more(4 + 5 + 513 * 6, 1);
    const uint32_t n = 5 + 513 * 6;
    for (int i = 0; i < 4; i++) more[i] = static_cast<uint8_t>(n >> (24 - 8 * i));
    more[4] = 'S', more[5] = 2, more[6] = band::UNIT_SYNTH, more[7] = 513 & 255, more[8] = 513 >> 8;
    const size_t at = synth - 4, old = 4 + own.sets[1].second;
    b.erase(b.begin() + static_cast<long>(at), b.begin() + static_cast<long>(at + old));
    b.insert(b.begin() + static_cast<long>(at), more.begin(), more.end());
    size_t chunk = 0;
    for (size_t i = 14; i + 8 <= b.size(); i++) {
      if (memcmp(&b[i], "QBnd", 4) == 0) chunk = i;
    }
    const uint32_t size = static_cast<uint32_t>(b.size() - chunk - 8);
    for (int i = 0; i < 4; i++) b[chunk + 4 + static_cast<size_t>(i)] = static_cast<uint8_t>(size >> (24 - 8 * i));
  });
  // A record of 1 to 4 bytes at the very end of the file
  for (uint8_t length = 1; length <= 4; length++) {
    spoilt([&](std::vector<uint8_t> &b) {
      size_t chunk = 0;
      for (size_t i = 14; i + 8 <= b.size(); i++) {
        if (memcmp(&b[i], "QBnd", 4) == 0) chunk = i;
      }
      const uint8_t record[5] = {0, 0, 0, length, 'S'};
      b.insert(b.end(), record, record + 5);
      b.resize(b.size() + length - 1, 1);
      const uint32_t size = static_cast<uint32_t>(b.size() - chunk - 8);
      for (int i = 0; i < 4; i++) b[chunk + 4 + static_cast<size_t>(i)] = static_cast<uint8_t>(size >> (24 - 8 * i));
    });
  }
}

namespace {

void big4_at(std::vector<uint8_t> &b, size_t at, size_t n) {
  for (int i = 0; i < 4; i++) b[at + static_cast<size_t>(i)] = static_cast<uint8_t>(n >> (24 - 8 * i));
}

// Another record with the names of the scenes in place of the one there is
std::vector<uint8_t> with_names(const std::vector<uint8_t> &file, const std::vector<std::vector<uint8_t>> &records) {
  std::vector<uint8_t> b = file;
  size_t at = 0, old = 0, chunk = 0;
  for (const auto &r : find_own(b).all) {
    if (b[r.first + 4] == 'N') at = r.first, old = r.second;
  }
  for (size_t i = 14; i + 8 <= b.size(); i += 8 + big4(b, i + 4)) {
    if (memcmp(&b[i], "QBnd", 4) == 0) chunk = i;
  }
  const size_t size = big4(b, chunk + 4);
  std::vector<uint8_t> more;
  for (const auto &r : records) {
    more.insert(more.end(), 4, 0);
    big4_at(more, more.size() - 4, r.size());
    more.insert(more.end(), r.begin(), r.end());
  }
  b.erase(b.begin() + static_cast<long>(at), b.begin() + static_cast<long>(at + old));
  b.insert(b.begin() + static_cast<long>(at), more.begin(), more.end());
  big4_at(b, chunk + 4, size - old + more.size());
  return b;
}

}  // namespace

TEST(midi_file_keeps_the_names_of_the_scenes) {
  test::Random random(67);
  Rig rig;
  random_song(rig, random, 3, 4);
  Song &s = rig.song;
  s.scenes = 3;
  for (int i = 0; i < s.entries; i++) s.order[i].scene = static_cast<uint8_t>(i % 3);
  for (int i = 3; i < band::kScenes; i++) memset(s.scene_name[i], 0, band::Song::kName);
  strcpy(s.scene_name[0], "Intro");
  strcpy(s.scene_name[1], "");
  strcpy(s.scene_name[2], "12345678901234567890123");
  File f;
  if (!CHECK(f.write(rig.looper, s))) return;
  Rig other;
  MidiReader::Left left;
  const auto load = [&](const std::vector<uint8_t> &b) {
    const Fenced fenced(b);
    if (!CHECK(fenced.ok())) return false;
    return CHECK(f.reader->open(fenced.data(), b.size()) == nullptr) && CHECK(f.reader->ours()) &&
           CHECK(f.reader->load(other.looper, other, other.now, other.song, left));
  };
  const auto named = [&] {
    int n = 0;
    for (const auto &name : other.song.scene_name) n += name[0] != 0;
    return n;
  };
  CHECK(load(f.bytes) && same_song(s, other.song));
  // Firmware of before passes over the record, as over every one it does not know, and still has
  // all of the rest as ours: the sum is not over the names
  size_t at = 0;
  for (const auto &r : find_own(f.bytes).all) at = f.bytes[r.first + 4] == 'N' ? r.first + 4 : at;
  if (!CHECK(at > 0)) return;
  std::vector<uint8_t> b = f.bytes;
  b[at] = 'Z';
  CHECK(load(b) && named() == 0 && same_patterns(*rig.store, *other.store));
  CHECK_EQ(other.song.entries, s.entries);
  // Without a name the file is byte for byte what it was before there were names
  CHECK(with_names(f.bytes, {}).size() + 4 + 2 + 3 + 5 + 23 == f.bytes.size());
  Song plain = s;
  memset(plain.scene_name, 0, sizeof(plain.scene_name));
  File g;
  CHECK(g.write(rig.looper, plain) && g.bytes == with_names(f.bytes, {}));
  CHECK(load(g.bytes) && named() == 0);
  // What makes no sense: no names, and the song is there
  const std::vector<uint8_t> good = {'N', 3, 1, 'a', 0, 2, 'b', 'c'};
  CHECK(load(with_names(f.bytes, {good})) && named() == 2 && strcmp(other.song.scene_name[2], "bc") == 0);
  const std::vector<std::vector<uint8_t>> odd = {
      {'N'}, {'N', 3}, {'N', 2, 1, 'a', 0}, {'N', 4, 1, 'a', 0, 0, 0}, {'N', 3, 1, 'a', 0}, {'N', 3, 1, 'a', 0, 3, 'b', 'c'},
      {'N', 3, 1, 'a', 0, 1, 'b', 'c'}, {'N', 3, 1, 'a', 0, 255, 'b', 'c'}, {'N', 255, 1, 'a'}, {'N', 4, 1, 'a', 0, 0}};
  for (const auto &r : odd) CHECK(load(with_names(f.bytes, {r})) && named() == 0);
  std::vector<uint8_t> too_long = {'N', 3, 0, 0, 24};
  too_long.insert(too_long.end(), 24, 'x');
  CHECK(load(with_names(f.bytes, {too_long})) && named() == 0);
  CHECK(load(with_names(f.bytes, {good, good})) && named() == 0);
  // As the last but one record of the file, with a length that is past the end of the file
  b = with_names(f.bytes, {});
  const size_t end = find_own(b).end - 4, length = big4(b, end) + 4;
  CHECK_EQ(end + length, b.size());
  const std::vector<uint8_t> last = {0, 0, 0, 5, 'N', 3, 0, 0, 23};
  b.insert(b.begin() + static_cast<long>(end), last.begin(), last.end());
  for (size_t i = 14; i + 8 <= f.bytes.size(); i += 8 + big4(f.bytes, i + 4)) {
    if (memcmp(&b[i], "QBnd", 4) == 0) big4_at(b, i + 4, b.size() - i - 8);
  }
  CHECK(load(b) && named() == 0);
  // Broken characters are left out
  CHECK(load(with_names(f.bytes, {{'N', 3, 4, 'a', 0xC3, 7, 'b', 0, 0}})) && strcmp(other.song.scene_name[0], "ab") == 0);
  // Any bytes at all in it
  for (int i = 0; i < 2000; i++) {
    std::vector<uint8_t> r(1 + random.below(80));  // one without a byte is not a record of ours
    for (uint8_t &c : r) c = static_cast<uint8_t>(random.below(2) ? random.below(6) : random.below(256));
    r[0] = 'N';
    if (r.size() > 1 && random.below(4)) r[1] = 3;
    if (!load(with_names(f.bytes, {r}))) break;
    CHECK(band::is_good(other.song));
  }
}

// Scenes before there is a note in them, or a loop of knobs only: a song all the same. Nothing at
// all is none
TEST(midi_file_of_a_song_that_is_silent) {
  Rig rig, other;
  MidiReader::Left left;
  File f;
  CHECK(!f.write(rig.looper, rig.song));
  Song &s = rig.song;
  s.scenes = 1;
  memset(s.scene[0], band::kNothing, sizeof(s.scene[0]));
  s.entries = 1;
  s.order[0] = {0, 4};
  strcpy(s.scene_name[0], "Intro");
  const auto comes_back = [&] {
    return CHECK(f.write(rig.looper, s)) && CHECK(f.reader->ours()) && CHECK(f.reader->load(other.looper, other, other.now, other.song, left)) &&
           CHECK(same_song(s, other.song)) && CHECK(same_patterns(*rig.store, *other.store));
  };
  CHECK(comes_back());
  rig.store->pattern[0][0].insert(make_note(0, 100, 60, 90));  // a loop, but the scene does not play it
  CHECK(comes_back());
  Rig knobs;
  Event e;
  const uint8_t turn[3] = {0xB0, 74, 99};
  CHECK(band::make_event(turn, 960, e));
  knobs.store->pattern[0][0].insert(e);
  CHECK(f.write(knobs.looper, knobs.song) && f.reader->ours());
}

TEST(midi_file_with_sounds_that_is_broken) {
  // Bytes changed, mostly in our chunk, and cut off. Settings that come out fit in a record, and the
  // rest is read as before
  test::Random random(61);
  Rig rig;
  random_song(rig, random, 3, 3);
  std::unique_ptr<band::Sets> sets(new band::Sets), read(new band::Sets);
  some_sets(*sets, random);
  File good;
  if (!CHECK(good.write(rig.looper, rig.song, band::kMostFile, sets.get()))) return;
  const Own own = find_own(good.bytes);
  if (!CHECK(!own.sets.empty())) return;
  const size_t from = own.sets[0].first - 4, size = good.bytes.size() - from;
  File f;
  int ours = 0, with = 0, without = 0;
  for (int i = 0; i < 3000; i++) {
    f.bytes = good.bytes;
    if (random.below(4) == 0) f.bytes.resize(from + random.below(static_cast<uint32_t>(size)));
    for (uint32_t k = 1 + random.below(4); k > 0; k--) {
      const size_t at = from + random.below(static_cast<uint32_t>(f.bytes.size() - from));
      f.bytes[at] = static_cast<uint8_t>(random.below(3) ? random.below(256) : f.bytes[at] ^ 0x40);
    }
    if (f.open() || !f.reader->ours()) continue;
    ours++;
    if (!f.reader->sets(*read)) {
      CHECK_EQ(band::tracks_of(*read), 0);
      without++;
      continue;
    }
    with++;
    for (const band::Sets::Track &t : read->track) {
      if (t.count > band::kMostSet) CHECK(false);
      for (int k = 0; k < t.count; k++) {
        if (t.at[k].number == 0 || t.at[k].value > band::kFullValue) CHECK(false);
      }
    }
  }
  CHECK(ours > 500);  // 641 when it was written
  CHECK(with > 300 && without > 100);  // 477 and 164
}
