/*
 * File: test_looper.cpp
 * Description: Tests patterns, loops and recording: an hour against a plain reference,
 *   tempo changes, random edits while playing, and exact times of recorded notes.
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "band_looper.h"
#include "test.h"

using namespace band;

namespace {

struct Sent {
  int track;
  uint8_t msg[3];
  uint64_t clock;
  uint64_t now;  // when it was handed over
  bool on() const { return (msg[0] & 0xF0) == 0x90; }
  bool off() const { return (msg[0] & 0xF0) == 0x80; }
};

// A clock like the one of the main board: goes on from where it is when the tempo changes,
// and names the beat of the moment, rounded to a microsecond.
struct Metronome {
  bool running = false;
  int64_t at = 0;
  int64_t number = 0;
  int tempo = 12000, beats = 4;

  int64_t beat(int64_t now, int64_t &start) const {
    const int64_t n = now > at ? (now - at) * tempo / 6000000000LL : 0;
    start = at + n * 6000000000LL / tempo;
    return number + n;
  }
  void set_tempo(int to, int64_t now) {
    if (running) {
      int64_t start;
      number = beat(now, start);
      at = now >= start ? now - (now - start) * tempo / to : start;
    }
    tempo = to;
  }
  Beat message(int64_t now) const {
    int64_t start = now;
    const int64_t n = running ? beat(now, start) : 0;
    return {running, static_cast<uint64_t>(start), static_cast<uint32_t>(n), static_cast<uint16_t>(tempo),
            static_cast<uint8_t>(beats)};
  }
};

// A looper with its clock, and everything it sends
struct Rig : Looper::Host {
  std::unique_ptr<LoopStore> store{new LoopStore};
  Looper looper{*store};
  Metronome clock;
  uint64_t now = 1000000;
  int hands = 0;  // the track that press(), let_go() and knob() play
  std::vector<Sent> sent;

  Rig() { tell(); }
  void send(int track, const uint8_t msg[3], uint64_t at) override {
    sent.push_back({track, {msg[0], msg[1], msg[2]}, at, now});
  }
  void run_clock(uint64_t beat_0) override {
    clock.running = true;
    clock.number = 0;
    clock.at = static_cast<int64_t>(beat_0);
    tell();
  }
  void tell() { looper.beat(clock.message(static_cast<int64_t>(now)), now, *this); }
  void halt() {
    clock.running = false;
    tell();
  }
  void tempo(int to) {
    clock.set_tempo(to, static_cast<int64_t>(now));
    tell();
  }
  void until(uint64_t to, uint64_t step = 1000) {
    while (now < to) {
      now = std::min(now + step, to);
      looper.tick(now, *this);
    }
  }
  void wait(uint64_t us, uint64_t step = 1000) { until(now + us, step); }
  // As the task of the loops does it: it sleeps until next() says
  void sleep(uint64_t us) {
    const uint64_t to = now + us;
    while (now < to) {
      now = std::min(std::max(looper.next(now), now + 1), to);
      looper.tick(now, *this);
    }
  }
  void press(int key, int velocity, uint64_t at) {
    const uint8_t msg[3] = {0x90, static_cast<uint8_t>(key), static_cast<uint8_t>(velocity)};
    looper.key(hands, msg, at, *this);
  }
  void let_go(int key, uint64_t at) {
    const uint8_t msg[3] = {0x80, static_cast<uint8_t>(key), 0};
    looper.key(hands, msg, at, *this);
  }
  void knob(int number, int value, uint64_t at) {
    const uint8_t msg[3] = {0xB0, static_cast<uint8_t>(number), static_cast<uint8_t>(value)};
    looper.key(hands, msg, at, *this);
  }
  Pattern &pattern(int track, int slot = 0) { return store->pattern[track][slot]; }
  int count_on(int track) const {
    return static_cast<int>(std::count_if(sent.begin(), sent.end(), [&](const Sent &s) { return s.track == track && s.on(); }));
  }
  // No end without a start, none twice, times in order, and what still sounds
  int sounding(int track) const {
    bool down[128] = {};
    uint64_t last = 0;
    bool good = true;
    for (const Sent &s : sent) {
      if (s.track != track) continue;
      good = good && s.clock >= last;
      last = s.clock;
      if (s.on()) good = good && !down[s.msg[1]] && (down[s.msg[1]] = true);
      if (s.off()) {
        good = good && down[s.msg[1]];
        down[s.msg[1]] = false;
      }
    }
    CHECK(good);
    return static_cast<int>(std::count(down, down + 128, true));
  }
};

void random_pattern(Pattern &p, test::Random &random, int notes, int bars, uint32_t length) {
  p.clear();
  p.set_bars(bars);
  for (int i = 0; i < notes; i++) {
    p.insert(make_note(random.below(length), 1 + random.below(random.below(8) ? 900 : length), 40 + static_cast<int>(random.below(30)),
                       1 + static_cast<int>(random.below(127))));
  }
  for (int i = 0; i < notes / 3; i++) {
    Event e = {};
    e.kind = EVENT_CONTROL;
    e.at = random.below(length);
    e.a = 70 + random.below(8);
    e.b = random.below(128);
    p.insert(e);
  }
}

struct Wanted {
  int64_t tick;
  uint8_t status, a, b;
};

// What a track has to send from `from` to `until`, worked out one tick after the other
std::vector<Wanted> reference(const Pattern &p, int64_t length, int64_t origin, int64_t from, int64_t until,
                              int voices, int channel) {
  std::vector<std::vector<Event>> at(static_cast<size_t>(length));
  for (int i = 0; i < p.count(); i++) {
    if (p.at(i).at < length) at[p.at(i).at].push_back(p.at(i));
  }
  struct Held {
    int key;
    int64_t end;
  };
  std::vector<Held> held;
  std::vector<Wanted> out;
  const auto off = [&](int64_t t, size_t i) {
    out.push_back({t, static_cast<uint8_t>(0x80 | channel), static_cast<uint8_t>(held[i].key), 0});
    held.erase(held.begin() + static_cast<long>(i));
  };
  for (int64_t t = from; t < until; t++) {
    for (size_t i = 0; i < held.size();) {
      if (held[i].end == t) off(t, i); else i++;
    }
    if (t < origin) continue;
    for (const Event &e : at[static_cast<size_t>((t - origin) % length)]) {
      if (e.kind != EVENT_NOTE) {
        out.push_back({t, static_cast<uint8_t>(0xB0 | channel), static_cast<uint8_t>(e.a), static_cast<uint8_t>(e.b)});
        continue;
      }
      for (size_t i = 0; i < held.size(); i++) {
        if (held[i].key == e.a) {
          off(t, i);
          break;
        }
      }
      const size_t most = voices ? static_cast<size_t>(voices) : static_cast<size_t>(Part::kSounding);
      while (held.size() >= most) off(t, 0);
      held.push_back({static_cast<int>(e.a), t + static_cast<int64_t>(e.length)});
      out.push_back({t, static_cast<uint8_t>(0x90 | channel), static_cast<uint8_t>(e.a), static_cast<uint8_t>(e.b)});
    }
  }
  return out;
}

Event random_event(test::Random &random, uint32_t length) {
  return make_note(random.below(length), 1 + random.below(length), static_cast<int>(random.below(128)),
                   1 + static_cast<int>(random.below(127)), static_cast<int>(random.below(8)));
}

bool in_order(const Pattern &p) {
  for (int i = 1; i < p.count(); i++) {
    if (p.at(i - 1).at > p.at(i).at) return false;
  }
  return true;
}

}  // namespace

// Patterns --------------------------------------------------------------------------

TEST(pattern_event_bytes) {
  const Event note = make_note(0x12345, 0x6789, 60, 100, 5);
  uint8_t raw[8];
  put_event(note, raw);
  // at + length * 2^21 + kind * 2^42 + column * 2^45 + a * 2^48 + b * 2^55, worked out by hand
  const uint64_t want = 0x12345 + (uint64_t{0x6789} << 21) + (uint64_t{5} << 45) + (uint64_t{60} << 48) + (uint64_t{100} << 55);
  for (int i = 0; i < 8; i++) CHECK_EQ(raw[i], want >> (8 * i) & 255);
  Event back;
  CHECK(get_event(raw, back) && same(note, back));
  test::Random random(5);
  int good = 0;
  for (int i = 0; i < 200000; i++) {
    for (uint8_t &b : raw) b = random.byte();
    if (i % 4 == 0) raw[7] &= 0x3F, raw[5] &= 0x03;
    if (!get_event(raw, back)) continue;
    good++;
    uint8_t again[8];
    put_event(back, again);
    CHECK(memcmp(raw, again, 8) == 0);
    CHECK(back.at < kMaxPatternTicks && back.length <= kMaxPatternTicks);
    CHECK((back.kind == EVENT_NOTE) == (back.length > 0));
  }
  CHECK(good > 1000);
  CHECK(!is_good(make_note(0, 0, 60, 90)));
  CHECK(!is_good(make_note(0, 1, 60, 0)));
  uint8_t msg[3];
  for (int status = 0xA0; status < 0xF0; status += 0x10) {
    const uint8_t in[3] = {static_cast<uint8_t>(status), 11, 22};
    CHECK(make_event(in, 7, back) && is_good(back));
    message_of(back, msg);
    CHECK_EQ(msg[0], status);
    CHECK_EQ(msg[1], 11);
    CHECK_EQ(msg[2], status == 0xC0 || status == 0xD0 ? 0 : 22);
  }
}

TEST(pattern_random_edits) {
  // Against a list that is searched from end to end
  test::Random random(11);
  std::unique_ptr<Pattern> p(new Pattern);
  std::vector<Event> plain;
  for (int i = 0; i < 30000; i++) {
    if (random.below(100) < 60 || plain.empty()) {
      const Event e = random_event(random, 3840);
      if (plain.size() == static_cast<size_t>(kMaxEvents)) {
        CHECK_EQ(p->insert(e), -1);
      } else {
        size_t at = 0;
        while (at < plain.size() && plain[at].at <= e.at) at++;
        plain.insert(plain.begin() + static_cast<long>(at), e);
        CHECK_EQ(p->insert(e), at);
      }
    } else {
      const size_t at = random.below(static_cast<uint32_t>(plain.size()));
      const Event e = plain[at];
      size_t first = 0;
      while (!same(plain[first], e)) first++;
      plain.erase(plain.begin() + static_cast<long>(first));
      CHECK(p->remove(e));
    }
    if (!CHECK_EQ(p->count(), plain.size())) return;
    if (i % 50 == 0) {
      for (size_t k = 0; k < plain.size(); k++) CHECK(same(p->at(static_cast<int>(k)), plain[k]));
    }
  }
  CHECK(!p->remove(make_note(3839, 3, 1, 1, 7)));
  Event bad = make_note(0, 1, 1, 1);
  bad.length = 0;
  p->clear();
  CHECK_EQ(p->insert(bad), -1);
}

TEST(pattern_quantise) {
  std::unique_ptr<Pattern> p(new Pattern);
  p->insert(make_note(10, 100, 60, 90));     // late
  p->insert(make_note(230, 100, 61, 90));    // early
  p->insert(make_note(480, 100, 62, 90));    // on it
  p->insert(make_note(3800, 100, 63, 90));   // early for the next round
  CHECK_EQ(p->off_step(240, 3840), 3);
  CHECK_EQ(p->quantise(240, 3840), 3);
  CHECK_EQ(p->count(), 4);
  CHECK(in_order(*p));
  const int want[4][2] = {{0, 60}, {0, 63}, {240, 61}, {480, 62}};
  for (const auto &w : want) {
    CHECK(p->remove(make_note(static_cast<uint32_t>(w[0]), 100, w[1], 90)));
  }
  CHECK_EQ(p->quantise(0, 3840), -1);
  test::Random random(8);
  for (int i = 0; i < 1000; i++) p->insert(random_event(random, 3840));
  p->quantise(160, 3840);  // triplets
  CHECK(in_order(*p));
  CHECK_EQ(p->off_step(160, 3840), 0);
  CHECK_EQ(p->count(), 1000);
}

TEST(pattern_whole_bars) {
  std::unique_ptr<Pattern> p(new Pattern);
  p->set_bars(2);
  p->insert(make_note(0, 100, 60, 90));
  p->insert(make_note(3840, 7000, 61, 90));
  CHECK_EQ(p->repeat(7680), 2);
  CHECK_EQ(p->bars(), 4);
  CHECK_EQ(p->count(), 4);
  CHECK(same(p->at(3), make_note(11520, 7000, 61, 90)));
  CHECK_EQ(p->copy(0, 3840, 3840), 1);  // bar 1 over bar 2
  CHECK(same(p->at(1), make_note(3840, 100, 60, 90)));
  CHECK_EQ(p->count(), 4);
  CHECK_EQ(p->copy(0, 100, 3840), -1);  // it overlaps itself
  p->insert(make_note(5, 6000, 62, 90));  // longer than what will be left
  CHECK_EQ(p->cut(1, 3840), 3);
  CHECK_EQ(p->count(), 2);
  CHECK_EQ(p->at(1).length, 3840);
  // Copying against a plain list, both ways
  test::Random random(21);
  for (int round = 0; round < 300; round++) {
    p->clear();
    p->set_bars(4);
    for (int i = 0; i < 200; i++) p->insert(random_event(random, 15360));
    std::vector<Event> plain;
    const uint32_t from = random.below(4), to = (from + 1 + random.below(3)) % 4;
    for (int i = 0; i < p->count(); i++) {
      if (p->at(i).at / 3840 != to) plain.push_back(p->at(i));
    }
    for (int i = 0; i < p->count(); i++) {
      Event e = p->at(i);
      if (e.at / 3840 != from) continue;
      e.at = (static_cast<uint32_t>(e.at) - from * 3840 + to * 3840) & 0x1FFFFF;
      plain.push_back(e);
    }
    p->copy(from * 3840, to * 3840, 3840);
    CHECK(in_order(*p));
    CHECK_EQ(p->count(), plain.size());
    for (const Event &e : plain) CHECK(p->remove(e));
  }
}

TEST(pattern_columns) {
  std::unique_ptr<Pattern> p(new Pattern);
  const auto add = [&](uint32_t at, uint32_t length, int key) {
    Event e = make_note(at, length, key, 90);
    e.column = static_cast<unsigned>(p->free_column(e, 3840)) & 7;
    p->insert(e);
    return static_cast<int>(e.column);
  };
  CHECK_EQ(add(0, 480, 60), 0);
  CHECK_EQ(add(0, 480, 64), 1);
  CHECK_EQ(add(480, 100, 65), 0);      // the first two have just ended
  CHECK_EQ(add(3600, 480, 67), 2);     // goes on over the start, where the first two are
  CHECK_EQ(add(200, 10, 70), 3);       // three sound there by now
  CHECK_EQ(add(300, 10, 71), 2);       // and here two again
}

// Playing ------------------------------------------------------------------------------

TEST(looper_an_hour) {
  // Four tracks of different lengths for an hour, looked at in uneven steps. Every message,
  // in order, with its time to the microsecond.
  test::Random random(77);
  Rig rig;
  const int bars[4] = {1, 2, 3, 7};
  const int32_t early[4] = {0, 500000, -500000, 13000}, lead[4] = {0, 30000, 5000, 100000};
  rig.clock.tempo = 12345;
  rig.tell();
  for (int t = 0; t < 4; t++) {
    random_pattern(rig.pattern(t), random, 12 * bars[t], bars[t], static_cast<uint32_t>(bars[t] * 3840));
    for (int i = 0; i < 3; i++) {  // one ends where the next one starts
      rig.pattern(t).insert(make_note(static_cast<uint32_t>(960 + i * 240), 240, 90 + i, 90));
    }
    Looper::Settings s;
    s.channel = static_cast<uint8_t>(t);
    s.voices = t == 3 ? 3 : 0;
    s.early = early[t];
    s.lead = lead[t];
    rig.looper.set(t, s, rig.now, rig);
    rig.looper.play(t, 0, rig.now);
  }
  const uint64_t zero = rig.now + 600000;
  rig.run_clock(zero);
  const uint64_t end = zero + 3600000000ULL;
  uint64_t said = rig.now;
  while (rig.now < end) {
    rig.now = std::min(end, rig.now + 100 + random.below(9000));
    if (rig.now - said > 120000) {
      rig.tell();
      said = rig.now;
    }
    rig.looper.tick(rig.now, rig);
  }
  for (int t = 0; t < 4; t++) {
    const int64_t done = rig.looper.part(t).tick();
    // The length of an hour in ticks, not taken from the code that is tested
    CHECK_NEAR(static_cast<double>(done), 3600.0 * 123.45 / 60 * 960 + (early[t] + lead[t]) * 1e-6 * 123.45 / 60 * 960, 2);
    const auto want = reference(rig.pattern(t), bars[t] * 3840, 0, 0, done, t == 3 ? 3 : 0, t);
    std::vector<Sent> got;
    for (const Sent &s : rig.sent) {
      if (s.track == t) got.push_back(s);
    }
    CHECK_EQ(got.size(), want.size());
    CHECK(want.size() > 10000);
    int wrong = 0;
    double worst = 0, late = 0;
    for (size_t i = 0; i < std::min(got.size(), want.size()); i++) {
      wrong += got[i].msg[0] != want[i].status || got[i].msg[1] != want[i].a || got[i].msg[2] != want[i].b;
      const double at = static_cast<double>(zero) + static_cast<double>(want[i].tick) * 6250000.0 / 12345 - early[t];
      worst = std::max(worst, std::abs(static_cast<double>(got[i].clock) - at));
      late = std::max(late, static_cast<double>(got[i].now) - at + lead[t]);
    }
    CHECK_EQ(wrong, 0);
    CHECK(worst < 2.1);    // both are rounded to whole microseconds
    CHECK(late < 9200 || t == 1);  // handed over within one look of its time. Track 1 cannot be early at the start
  }
}

TEST(looper_tempo_changes) {
  // Whatever the tempo does, each note comes once and in order
  for (uint32_t seed = 1; seed <= 12; seed++) {
    test::Random random(seed * 991);
    Rig rig;
    random_pattern(rig.pattern(0), random, 40, 2, 7680);
    random_pattern(rig.pattern(1), random, 40, 2, 7680);
    Looper::Settings s;
    s.early = 500000;
    s.lead = 30000;
    rig.looper.set(1, s, rig.now, rig);
    rig.looper.play(0, 0, rig.now);
    rig.looper.play(1, 0, rig.now);
    rig.run_clock(rig.now + 600000);  // so that track 1 is in time from the start
    rig.wait(600000);
    for (int i = 0; i < 4000; i++) {
      rig.now += 500 + random.below(12000);
      if (random.below(20) == 0) rig.tempo(3000 + static_cast<int>(random.below(27001)));
      rig.looper.tick(rig.now, rig);
      if (random.below(10) == 0) rig.tell();
    }
    for (int t = 0; t < 2; t++) {
      CHECK_EQ(rig.looper.part(t).jumps(), 0);
      const auto want = reference(rig.pattern(t), 7680, 0, 0, rig.looper.part(t).tick(), 0, 0);
      size_t i = 0;
      int wrong = 0;
      for (const Sent &m : rig.sent) {
        if (m.track != t) continue;
        wrong += i >= want.size() || m.msg[0] != want[i].status || m.msg[1] != want[i].a || m.msg[2] != want[i].b;
        i++;
      }
      CHECK_EQ(wrong, 0);
      CHECK_EQ(i, want.size());
    }
    rig.halt();
    CHECK_EQ(rig.sounding(0), 0);
    CHECK_EQ(rig.sounding(1), 0);
  }
}

TEST(looper_random_everything) {
  // All keys of the page at random while it plays. Nothing hangs, ends twice or goes back in time.
  for (uint32_t seed = 1; seed <= 25; seed++) {
    test::Random random(seed * 7919);
    Rig rig;
    rig.looper.start = seed % 2 ? Looper::Start::NextBar : Looper::Start::FirstKey;
    rig.looper.new_bars = static_cast<uint8_t>(random.below(3));
    for (int t = 0; t < 4; t++) random_pattern(rig.pattern(t), random, 30, 1 + t, 3840);
    const auto any_time = [&] { return rig.now - random.below(20000); };
    for (int i = 0; i < 6000; i++) {
      const int t = static_cast<int>(random.below(4)), slot = static_cast<int>(random.below(2));
      Looper &l = rig.looper;
      rig.hands = static_cast<int>(random.below(4));
      switch (random.below(60)) {
        case 0: l.play(t, slot, rig.now); break;
        case 1: l.stop(t, rig.now); break;
        case 2: l.stop_at_once(t, rig.now, rig); CHECK_EQ(rig.sounding(t), 0); break;
        case 3: l.take_over(t, random.below(2), rig.now, rig); if (l.taken(t)) CHECK_EQ(rig.sounding(t), 0); break;
        case 4: l.mute(t, random.below(2), rig.now, rig); if (l.muted(t)) CHECK_EQ(rig.sounding(t), 0); break;
        case 5: l.solo(t, random.below(3) == 0, rig.now, rig); break;
        case 6: case 7: l.record(t, rig.now, rig); break;
        case 8: l.undo(rig.now, rig); break;
        case 9: l.redo(rig.now, rig); break;
        case 10: if (random.below(4) == 0) { l.clear(t, l.slot(t), rig.now, rig); CHECK_EQ(rig.sounding(t), 0); } break;
        case 11: l.quantise(t, slot, 240); break;
        case 12: l.transpose(t, slot, static_cast<int>(random.below(5)) - 2); break;
        case 13: l.set_length(t, slot, 1 + static_cast<int>(random.below(5))); break;
        case 14: l.twice(t, slot); break;
        case 15: l.copy_bars(t, slot, static_cast<int>(random.below(3)), static_cast<int>(random.below(3)), 1); break;
        case 16: {
          Looper::Settings s;
          s.early = static_cast<int32_t>(random.below(1000001)) - 500000;
          s.lead = static_cast<int32_t>(random.below(60000));
          s.voices = static_cast<uint8_t>(random.below(4));
          l.set(t, s, rig.now, rig);
          break;
        }
        case 17: rig.tempo(3000 + static_cast<int>(random.below(27001))); break;
        case 18: if (random.below(10) == 0) { rig.halt(); for (int k = 0; k < 4; k++) CHECK_EQ(rig.sounding(k), 0); } break;
        case 19: rig.run_clock(rig.now + 50000); break;
        case 20: case 21: case 22: {
          band::Edit e[3] = {};
          const Pattern &p = l.pattern(t, slot);
          for (auto &x : e) {
            x.takes = !p.empty() && random.below(2);
            if (x.takes) x.out = p.at(static_cast<int>(random.below(static_cast<uint32_t>(p.count()))));
            x.puts = random.below(2);
            x.in = random_event(random, 3840);
          }
          l.edit(t, slot, e, 3);
          break;
        }
        case 23: case 24: case 25: case 26: rig.press(30 + static_cast<int>(random.below(12)), 90, any_time()); break;
        case 27: case 28: case 29: case 30: rig.let_go(30 + static_cast<int>(random.below(12)), any_time()); break;
        case 31: rig.knob(74, static_cast<int>(random.below(128)), any_time()); break;
        case 32: rig.knob(64, random.below(2) ? 127 : 0, any_time()); break;
        case 33: l.move_bars(t, slot, static_cast<int>(random.below(3)), 1 + static_cast<int>(random.below(2)), static_cast<int>(random.below(4)), static_cast<int>(random.below(2)), static_cast<int>(random.below(4)), random.below(2)); break;
        case 34: l.quantise_bars(t, slot, static_cast<int>(random.below(3)), 1, 120 * (1 + random.below(4)), random.below(2) ? 50 : 100); break;
        case 35: l.nudge_bars(t, slot, static_cast<int>(random.below(3)), 1, static_cast<int>(random.below(61)) - 30, random.below(2)); break;
        case 36: l.resize_bars(t, slot, static_cast<int>(random.below(2)), 1 + static_cast<int>(random.below(2)), 1 + static_cast<int>(random.below(4)), 1); break;
        default: break;
      }
      rig.now += random.below(30000);
      l.tick(rig.now, rig);
      for (int k = 0; k < 4; k++) {
        CHECK(in_order(l.pattern(k, 0)) && in_order(l.pattern(k, 1)));
        CHECK(l.part(k).sounding() <= Part::kSounding);
      }
    }
    for (int k = 0; k < 4; k++) CHECK_EQ(rig.sounding(k), rig.looper.part(k).sounding());
    rig.halt();
    for (int k = 0; k < 4; k++) CHECK_EQ(rig.sounding(k), 0);
  }
}

TEST(looper_over_the_end) {
  // A note that starts in one round and ends in the next, and one that would meet itself
  Rig rig;
  rig.pattern(0).insert(make_note(3600, 480, 60, 90));
  rig.pattern(1).insert(make_note(0, 3840, 61, 90));
  rig.looper.play(0, 0, rig.now);
  rig.looper.play(1, 0, rig.now);
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 4200000);  // two bars of 2 s and a little
  std::vector<Sent> one, two;
  for (const Sent &s : rig.sent) (s.track ? two : one).push_back(s);
  CHECK_EQ(one.size(), 4);
  CHECK_EQ(one[0].clock, zero + 1875000);
  CHECK_EQ(one[1].clock, zero + 2125000);
  CHECK(one[1].off());
  CHECK_EQ(one[3].clock, zero + 4125000);
  CHECK_EQ(two.size(), 5);
  CHECK(two[1].off() && two[2].on());
  CHECK_EQ(two[1].clock, zero + 2000000);
  CHECK_EQ(two[2].clock, zero + 2000000);
}

TEST(looper_bar_lines) {
  Rig rig;
  for (int i = 0; i < 16; i++) {
    rig.pattern(0).insert(make_note(static_cast<uint32_t>(i * 240), 100, 60, 90));
    rig.pattern(0, 1).insert(make_note(static_cast<uint32_t>(i * 240), 100, 72, 90));
  }
  rig.pattern(0).insert(make_note(3800, 900, 40, 90));  // over the line
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 300000);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Stopped);
  rig.looper.play(0, 0, rig.now);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Waiting);
  rig.until(zero + 3000000);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Playing);
  CHECK_EQ(rig.sent.front().clock, zero + 2000000);
  rig.looper.play(0, 1, rig.now);  // another pattern, on the next line
  rig.until(zero + 4500000);
  int low = 0;
  uint64_t low_end = 0, high_start = 0;
  for (const Sent &s : rig.sent) {
    low += s.on() && s.msg[1] == 60;
    if (s.off() && s.msg[1] == 40) low_end = s.clock;
    if (s.on() && s.msg[1] == 72 && !high_start) high_start = s.clock;
  }
  CHECK_EQ(low, 16);
  CHECK_EQ(high_start, zero + 4000000);
  CHECK_EQ(low_end, zero + 4000000);  // the old one ends there
  // Taking over is at once, giving back on the line, in step with the others
  rig.looper.take_over(0, true, rig.now, rig);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Taken);
  CHECK_EQ(rig.sounding(0), 0);
  size_t before = rig.sent.size();
  rig.until(zero + 5100000);
  CHECK_EQ(rig.sent.size(), before);
  rig.looper.take_over(0, false, rig.now, rig);
  rig.until(zero + 6500000);
  CHECK(rig.sent.size() > before);
  CHECK_EQ(rig.sent[before].clock, zero + 6000000);
  // Mute while it waits for the line, and it stays quiet
  rig.looper.take_over(0, true, rig.now, rig);
  rig.looper.take_over(0, false, rig.now, rig);
  rig.looper.mute(0, true, rig.now, rig);
  before = rig.sent.size();
  rig.until(zero + 9000000);
  CHECK_EQ(rig.sent.size(), before);
  rig.looper.mute(0, false, rig.now, rig);
  rig.looper.solo(1, true, rig.now, rig);
  rig.until(zero + 9500000);
  CHECK_EQ(rig.sent.size(), before);
  rig.looper.solo(1, false, rig.now, rig);
  rig.until(zero + 9800000);
  CHECK(rig.sent.size() > before);
  rig.looper.stop(0, rig.now);
  rig.until(zero + 12000000);
  CHECK(rig.sent.back().clock <= zero + 10000000);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Stopped);
}

TEST(looper_pedal_and_wheel_rest) {
  Rig rig;
  Pattern &p = rig.pattern(0);
  Event e;
  const uint8_t pedal[3] = {0xB0, 64, 127}, wheel[3] = {0xE0, 0, 100};
  make_event(pedal, 10, e);
  p.insert(e);
  make_event(wheel, 20, e);
  p.insert(e);
  rig.looper.play(0, 0, rig.now);
  rig.run_clock(rig.now);
  rig.wait(200000);
  CHECK_EQ(rig.sent.size(), 2);
  rig.looper.mute(0, true, rig.now, rig);
  CHECK_EQ(rig.sent.size(), 4);
  CHECK(rig.sent[2].msg[0] == 0xB0 && rig.sent[2].msg[1] == 64 && rig.sent[2].msg[2] == 0);
  CHECK(rig.sent[3].msg[0] == 0xE0 && rig.sent[3].msg[1] == 0 && rig.sent[3].msg[2] == 64);
}

TEST(looper_clock_jumps) {
  // The clock of an instrument that loses and finds the main board
  Rig rig;
  test::Random random(3);
  random_pattern(rig.pattern(0), random, 60, 1, 3840);
  rig.looper.play(0, 0, rig.now);
  rig.run_clock(rig.now + 1000);
  rig.wait(3000000);
  const size_t before = rig.sent.size();
  rig.clock.at -= 500000000;  // it is 250 bars further
  rig.tell();
  rig.looper.tick(rig.now, rig);
  CHECK(rig.sent.size() < before + 40);  // and does not play what was in between
  CHECK_EQ(rig.looper.part(0).jumps(), 1);
  rig.wait(1000000);
  CHECK_EQ(rig.sounding(0), rig.looper.part(0).sounding());
  // Run while it runs starts the loop from its beginning
  rig.pattern(0).clear();
  rig.pattern(0).insert(make_note(0, 50, 100, 90));
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.sent.clear();
  rig.wait(100000);
  CHECK_EQ(rig.sent.size(), 2);
  CHECK_EQ(rig.sent[0].clock, zero);
  // Joining in the middle: in step with those that have played all the time
  Rig late;
  late.pattern(0).insert(make_note(960, 50, 100, 90));
  late.looper.play(0, 0, late.now);
  late.clock.running = true;
  late.clock.at = static_cast<int64_t>(late.now) - 3600000000LL - 123456;
  late.tell();
  late.wait(2000000);
  CHECK_EQ(late.count_on(0), 1);
  CHECK_EQ((late.sent[0].clock - static_cast<uint64_t>(late.clock.at)) % 2000000, 500000);
}

TEST(looper_next_is_not_late) {
  // Whoever sleeps until next() hands over everything in time
  Rig rig;
  test::Random random(9);
  random_pattern(rig.pattern(0), random, 60, 2, 7680);
  Looper::Settings s;
  s.lead = 5000;
  rig.looper.set(0, s, rig.now, rig);
  rig.looper.play(0, 0, rig.now);
  rig.run_clock(rig.now + 50000);
  for (int i = 0; i < 20000; i++) {
    rig.now = std::max(rig.looper.next(rig.now), rig.now + 1);
    rig.looper.tick(rig.now, rig);
  }
  CHECK(rig.sent.size() > 1000);
  uint64_t worst = 0;
  for (const Sent &m : rig.sent) worst = std::max(worst, m.now + 5000 - m.clock);
  CHECK(worst <= 1);
}

// Recording ------------------------------------------------------------------------------

TEST(looper_records_exact_times) {
  // With an instrument that needs its notes early, or late, and keys that are handled late
  for (const int32_t early : {0, 500000, -500000}) {
    Rig rig;
    Looper::Settings s;
    s.early = early;
    s.lead = 20000;
    rig.looper.set(0, s, rig.now, rig);
    rig.looper.new_bars = 1;
    rig.looper.record(0, rig.now, rig);
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Armed);
    const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
    CHECK_EQ(zero, rig.now + 300000 + 2000000);  // one bar of 2 s ahead, and time for a page to click it
    rig.until(zero - 1500000);
    rig.press(50, 90, rig.now);  // during the count-in, only to try
    rig.let_go(50, rig.now + 10000);
    rig.until(zero + 508000);
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Recording);
    rig.press(60, 100, zero + 500000);  // handled 8 ms late
    rig.until(zero + 757000);
    rig.let_go(60, zero + 750000);
    rig.until(zero + 1995000);
    rig.press(62, 80, zero + 1990000);  // and one over the end
    rig.until(zero + 2300000);
    rig.let_go(62, zero + 2250000);
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Over);
    const size_t heard = rig.sent.size();
    rig.until(zero + 4900000);
    const Pattern &p = rig.looper.pattern(0, 0);
    CHECK_EQ(p.count(), 2);
    CHECK_EQ(p.at(0).at, 960);
    CHECK_EQ(p.at(0).length, 480);
    CHECK_EQ(p.at(0).b, 100);
    CHECK_EQ(p.at(1).at, 3820);  // 1.99 s are 3820.8
    CHECK_EQ(p.at(1).length, 500);
    // Nothing comes right behind the key, only a round later
    CHECK_EQ(heard, early > 0 ? 2 : 0);  // half a second early that round has begun
    int own = 0;
    for (const Sent &m : rig.sent) own += m.on() && m.msg[1] == 60;
    CHECK_EQ(own, early < 0 ? 1 : 2);
    CHECK_EQ(rig.sent[0].clock, static_cast<uint64_t>(static_cast<int64_t>(zero) + 2500000 - early));
  }
}

TEST(looper_two_players) {
  // Two record on two instruments at once. Each gets what he would have got alone.
  for (uint32_t seed = 1; seed <= 20; seed++) {
    Rig rigs[3];  // only the first, only the second, both
    for (int r = 0; r < 3; r++) {
      Rig &rig = rigs[r];
      test::Random random(seed);
      rig.looper.new_bars = static_cast<uint8_t>(seed % 3);
      rig.looper.start = seed % 2 ? Looper::Start::NextBar : Looper::Start::FirstKey;
      rig.run_clock(rig.now + 50000);
      rig.wait(1000000);
      for (int i = 0; i < 3000; i++) {
        const int who = i < 2 ? i : static_cast<int>(random.below(2));
        const int what = i < 2 ? 0 : i < 10 ? 50 : static_cast<int>(random.below(100));
        const int key = 60 + static_cast<int>(random.below(6)), value = 1 + static_cast<int>(random.below(127));
        const uint64_t at = rig.now - random.below(9000);
        rig.hands = who ? 7 : 2;
        if (r == 2 || r == who) {
          // Undo is one for the whole song, so it takes back what the other did too: not in here
          if (what == 0) rig.looper.record(rig.hands, rig.now, rig);
          else if (what < 40) rig.press(key, value, at);
          else if (what < 80) rig.let_go(key, at);
          else if (what < 90) rig.knob(74, value, at);
          else if (what < 95) rig.knob(64, value < 64 ? 0 : 127, at);
        }
        rig.wait(random.below(40000));
        if (r == 2 && i > 0 && i < 10) CHECK(rig.looper.recording(2) && rig.looper.recording(7));
      }
    }
    const auto equal = [&](int alone, int track) {
      const Pattern &x = rigs[alone].looper.pattern(track, 0), &y = rigs[2].looper.pattern(track, 0);
      CHECK_EQ(x.count(), y.count());
      CHECK_EQ(x.bars(), y.bars());
      for (int i = 0; i < std::min(x.count(), y.count()); i++) CHECK(same(x.at(i), y.at(i)));
    };
    equal(0, 2);
    equal(1, 7);
    CHECK(!rigs[2].looper.pattern(2, 0).empty() || !rigs[2].looper.pattern(7, 0).empty());
  }
}

TEST(looper_first_key) {
  Rig rig;
  rig.hands = 3;
  rig.looper.start = Looper::Start::FirstKey;
  rig.looper.new_bars = 2;
  rig.looper.record(3, rig.now, rig);
  CHECK(rig.looper.state(3, rig.now) == Looper::State::Armed);
  rig.pattern(6).insert(make_note(0, 240, 40, 90));
  rig.looper.play(6, 0, rig.now);  // waits for the clock, and loses nothing of its start
  CHECK(rig.looper.state(6, rig.now) == Looper::State::Waiting);
  rig.wait(5000000);
  CHECK(!rig.clock.running);
  const uint64_t key = rig.now - 7000;
  rig.press(60, 90, key);  // it is beat 0
  CHECK_EQ(rig.clock.at, key);
  rig.until(key + 250000);
  CHECK_EQ(rig.count_on(6), 1);
  rig.let_go(60, key + 250000);
  rig.until(key + 300000);
  CHECK_EQ(rig.looper.pattern(3, 0).at(0).at, 0);
  CHECK_EQ(rig.looper.pattern(3, 0).at(0).length, 480);
  rig.looper.record(3, rig.now, rig);
  CHECK(rig.looper.state(3, rig.now) == Looper::State::Playing);
  // While the band plays: the bar that the key is in
  rig.looper.record(4, rig.now, rig);
  rig.until(key + 7500000);
  rig.hands = 4;
  rig.press(61, 90, key + 7500000);
  rig.until(key + 7600000);
  rig.let_go(61, key + 7600000);
  rig.until(key + 7700000);
  CHECK_EQ(rig.looper.part(4).origin(), 3 * 3840);
  CHECK_EQ(rig.looper.pattern(4, 0).at(0).at, 2880);
  rig.looper.record(4, rig.now, rig);
  // A moment before the line it is the next bar
  rig.looper.record(5, rig.now, rig);
  rig.until(key + 7990000);
  rig.hands = 5;
  rig.press(62, 90, key + 7990000);
  rig.until(key + 8100000);
  rig.let_go(62, key + 8050000);
  rig.until(key + 8200000);
  CHECK_EQ(rig.looper.part(5).origin(), 4 * 3840);
  CHECK_EQ(rig.looper.pattern(5, 0).at(0).at, 0);  // it was meant for the first beat
  CHECK_EQ(rig.looper.pattern(5, 0).at(0).length, 96);
  CHECK_EQ(rig.count_on(5), 0);  // and is not heard again at once
}

TEST(looper_open_length) {
  // Ended a little after a bar line, and well before one. `beats` after the start
  struct { double beats; int bars; bool at_once, left_out; } cases[] = {{8.2, 2, true, false}, {8.3, 2, true, true}, {8.9, 2, true, true}, {9.2, 3, false, false}, {7.6, 2, false, false}, {0.5, 1, false, false}, {3.9, 1, false, false}};
  for (const auto &c : cases) {
    Rig rig;
    rig.looper.new_bars = 0;
    rig.looper.record(0, rig.now, rig);
    const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
    rig.until(zero);
    rig.press(60, 90, zero);
    rig.until(zero + 100000);
    rig.let_go(60, zero + 100000);
    const uint64_t stop = zero + static_cast<uint64_t>(c.beats * 500000);
    rig.until(stop);
    CHECK_EQ(rig.count_on(0), 0);  // it does not start over by itself
    rig.looper.record(0, rig.now, rig);
    CHECK_EQ(rig.looper.pattern(0, 0).bars(), c.bars);
    CHECK(rig.looper.recording(0) == !c.at_once);
    rig.until(zero + 2000000 * static_cast<uint64_t>(c.bars) + 1900000);
    CHECK(!rig.looper.recording(0));
    CHECK_EQ(rig.looper.pattern(0, 0).count(), 1);
    // Heard in the first repeat. If that has begun already, late and at once, or only a round later
    // if it would come more than a sixteenth late
    CHECK_EQ(rig.count_on(0), c.left_out ? 0 : 1);
    if (c.left_out) {
      rig.until(zero + 4000000 * static_cast<uint64_t>(c.bars) + 100000);
      CHECK_EQ(rig.count_on(0), 1);
      continue;
    }
    CHECK_EQ(rig.sent[0].clock, zero + 2000000 * static_cast<uint64_t>(c.bars));
    CHECK(rig.sent[0].now <= (c.at_once ? stop + 1000 : rig.sent[0].clock + 1000));
  }
  // A note of the beginning of the next round is not lost when the end comes a little late
  Rig rig;
  rig.looper.new_bars = 0;
  rig.looper.record(0, rig.now, rig);
  const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
  rig.until(zero + 300000);
  rig.press(60, 90, zero + 300000);
  rig.until(zero + 400000);
  rig.let_go(60, zero + 400000);
  Looper::Settings s;
  s.lead = 100000;
  rig.looper.set(0, s, rig.now, rig);
  rig.until(zero + 2290000);
  rig.looper.record(0, rig.now, rig);
  rig.until(zero + 2350000);
  CHECK_EQ(rig.count_on(0), 1);
  // Sixteenths, ended 480 ms late: what was missed does not come as one chord
  Rig fast;
  fast.looper.new_bars = 0;
  fast.looper.record(0, fast.now, fast);
  const uint64_t first = static_cast<uint64_t>(fast.clock.at);
  for (int i = 0; i < 16; i++) {
    const uint64_t at = first + static_cast<uint64_t>(i) * 125000;
    fast.until(at);
    fast.press(40 + i, 90, at);
    fast.until(at + 60000);
    fast.let_go(40 + i, at + 60000);
  }
  fast.until(first + 2480000);
  fast.looper.record(0, fast.now, fast);
  fast.wait(10000);
  CHECK_EQ(fast.count_on(0), 1);
  CHECK_EQ(fast.sent[0].msg[1], 43);
  fast.until(first + 3990000);
  CHECK_EQ(fast.count_on(0), 13);  // and the rest at their time
  // And it ends by itself at the longest
  Rig longest;
  longest.looper.new_bars = 0;
  longest.clock.tempo = 30000;
  longest.tell();
  longest.looper.record(0, longest.now, longest);
  longest.wait(70 * 800000, 5000);
  CHECK_EQ(longest.looper.pattern(0, 0).bars(), kMaxPatternBars);
  CHECK(longest.looper.state(0, longest.now) == Looper::State::Over);
}

TEST(looper_records_knobs) {
  Rig rig;
  rig.looper.new_bars = 1;
  Pattern &p = rig.pattern(0);
  for (int i = 0; i < 8; i++) {
    const uint8_t old[3] = {0xB0, 74, 1};
    Event e;
    make_event(old, static_cast<uint32_t>(i * 480 + 5), e);
    p.insert(e);
  }
  rig.looper.play(0, 0, rig.now);
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 100000);
  rig.looper.record(0, rig.now, rig);  // over what is there, at once
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Over);
  for (int i = 0; i < 500; i++) {  // a turn of one second, faster than it has to be kept
    rig.until(zero + 200000 + static_cast<uint64_t>(i) * 2000);
    rig.knob(74, 20 + i / 5, rig.now);
  }
  rig.knob(64, 127, rig.now);  // the pedal stays down
  rig.looper.record(0, rig.now, rig);
  rig.wait(50000);
  int old = 0, fresh = 0, up = 0, last = 0;
  for (int i = 0; i < p.count(); i++) {
    const Event &e = p.at(i);
    if (e.a == 64) {
      up += e.b == 0;
      continue;
    }
    old += e.b == 1;
    fresh += e.b != 1;
    if (e.b != 1) {
      CHECK(static_cast<int>(e.b) >= last);
      last = static_cast<int>(e.b);
    }
  }
  CHECK_EQ(old, 4);  // those outside of 0.2 to 1.2 s
  CHECK_EQ(last, 119);
  CHECK(fresh >= 100 && fresh <= 200);
  CHECK_EQ(up, 1);
}

TEST(looper_full) {
  Rig rig;
  Pattern &p = rig.pattern(0);
  for (int i = 0; i < kMaxEvents - 1; i++) p.insert(make_note(static_cast<uint32_t>(i), 1, 10, 10));
  rig.looper.play(0, 0, rig.now);
  rig.run_clock(rig.now);
  rig.wait(100000);
  rig.looper.record(0, rig.now, rig);
  for (int i = 0; i < 3; i++) {
    rig.press(60, 90, rig.now);
    rig.wait(50000);
    rig.let_go(60, rig.now);
    rig.wait(50000);
    CHECK_EQ(p.count(), kMaxEvents);
    CHECK_EQ(rig.looper.lost_some(0), i > 0);
  }
  CHECK(!rig.looper.twice(0, 0));
}

TEST(looper_undo) {
  // Against a plain list of copies
  test::Random random(31);
  Rig rig;
  const auto copy = [&] {
    const Pattern &p = rig.looper.pattern(2, 0);
    std::vector<Event> v;
    for (int i = 0; i < p.count(); i++) v.push_back(p.at(i));
    return v;
  };
  const auto equal = [](const std::vector<Event> &x, const std::vector<Event> &y) {
    return x.size() == y.size() && std::equal(x.begin(), x.end(), y.begin(), same);
  };
  std::vector<std::vector<Event>> all = {copy()};
  size_t at = 0, oldest = 0;
  for (int i = 0; i < 5000; i++) {
    const uint32_t what = random.below(i / 100 % 2 ? 6 : 12);
    if (what < 4) {
      band::Edit e = {};
      e.puts = true;
      e.in = random_event(random, 3840);
      if (rig.looper.pattern(2, 0).full()) {
        e.takes = true;
        e.out = rig.looper.pattern(2, 0).at(static_cast<int>(random.below(kMaxEvents)));
      }
      CHECK(rig.looper.edit(2, 0, &e, 1));
      all.resize(at + 1);
      all.push_back(copy());
      at++;
      oldest = std::max(oldest, at > Looper::kSteps ? at - Looper::kSteps : 0);
    } else if (what == 4) {
      band::Edit e[2] = {};  // one that cannot be done leaves everything as it was
      e[0].puts = e[1].takes = true;
      e[0].in = random_event(random, 3840);
      e[1].out = make_note(5000, 1, 1, 1);
      CHECK(!rig.looper.edit(2, 0, e, 2));
      const std::vector<Event> now = copy();
      if (!now.empty() && std::count_if(now.begin(), now.end(), [&](const Event &x) { return same(x, now[0]); }) == 1) {
        e[0].takes = true;  // one event cannot be taken twice
        e[0].out = e[1].out = copy()[0];
        CHECK(!rig.looper.edit(2, 0, e, 2));
      }
    } else if (what % 2) {
      CHECK_EQ(rig.looper.undo(rig.now, rig), at > oldest);
      at -= at > oldest;
    } else {
      CHECK_EQ(rig.looper.redo(rig.now, rig), at + 1 < all.size());
      at += at + 1 < all.size();
    }
    CHECK(equal(copy(), all[at]));
    CHECK_EQ(rig.looper.undos(), at - oldest);
    CHECK_EQ(rig.looper.redos(), all.size() - 1 - at);
  }
  CHECK(oldest > 0);
  // One past for the whole song: the newest step goes first, whatever track it was on
  band::Edit e = {};
  e.puts = true;
  e.in = make_note(0, 1, 1, 1);
  const auto before = copy();
  CHECK(rig.looper.edit(3, 0, &e, 1));
  Looper::Step step;
  CHECK(rig.looper.next_undo(step) && step.track == 3 && step.what == Looper::What::Edit);
  CHECK(rig.looper.undo(rig.now, rig));
  CHECK(equal(copy(), before));
  CHECK(rig.looper.pattern(3, 0).empty());
  CHECK(rig.looper.next_redo(step) && step.track == 3);
  CHECK_EQ(rig.looper.next_undo(step) && step.track == 2, at > oldest);
}

TEST(looper_undo_rounds) {
  // Playing over: each round with a new note is one step back
  Rig rig;
  rig.looper.new_bars = 1;
  rig.looper.record(0, rig.now, rig);
  const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
  for (uint64_t round = 0; round < 5; round++) {
    if (round == 3) continue;
    const int key = 60 + static_cast<int>(round);
    for (uint64_t i = 0; i < 2; i++) {
      const uint64_t at = zero + round * 2000000 + 100000 + i * 300000;
      rig.until(at);
      rig.press(key, 90, at);
      rig.until(at + 100000);
      rig.let_go(key, at + 100000);
    }
  }
  rig.wait(200000);
  CHECK_EQ(rig.looper.pattern(0, 0).count(), 8);
  for (int left = 6; left >= 0; left -= 2) {
    CHECK(rig.looper.undo(rig.now, rig));
    CHECK_EQ(rig.looper.pattern(0, 0).count(), left);
  }
  CHECK(!rig.looper.undo(rig.now, rig));
  CHECK_EQ(rig.looper.pattern(0, 0).bars(), 1);
  for (int i = 0; i < 4; i++) CHECK(rig.looper.redo(rig.now, rig));
  CHECK_EQ(rig.looper.pattern(0, 0).count(), 8);
  // Taken back while it records: the next note of the same round is a step of its own
  rig.until(zero + 5 * 2000000 + 100000);
  const auto tap = [&](int key) {
    rig.press(key, 90, rig.now);
    rig.wait(100000);
    rig.let_go(key, rig.now);
    rig.wait(50000);
  };
  tap(70);
  CHECK(rig.looper.undo(rig.now, rig));
  CHECK_EQ(rig.looper.pattern(0, 0).count(), 8);
  tap(71);
  CHECK_EQ(rig.looper.pattern(0, 0).count(), 9);
  CHECK(rig.looper.undo(rig.now, rig));
  CHECK_EQ(rig.looper.pattern(0, 0).count(), 8);
  // Clear can be taken back too, and it ends the recording
  rig.looper.clear(0, 0, rig.now, rig);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Empty);
  CHECK(!rig.looper.recording(0));
  CHECK(rig.looper.undo(rig.now, rig));
  CHECK_EQ(rig.looper.pattern(0, 0).count(), 8);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Stopped);
}

// What a review found ---------------------------------------------------------------------

TEST(looper_open_end_loses_nothing) {
  // A note on each beat, the end a little before or after the line, and an instrument that needs
  // its notes early: the first repeat has all of them, in order and in time where that can be. Only
  // those that would come a sixteenth late or more are left out of it
  for (const int32_t early : {-200000, 0, 100000, 300000}) {
    for (const double stop : {7.5, 7.9, 7.99, 8.01, 8.1, 8.9}) {
      Rig rig;
      rig.looper.new_bars = 0;
      Looper::Settings s;
      s.early = early;
      s.lead = 30000;
      rig.looper.set(0, s, rig.now, rig);
      rig.looper.record(0, rig.now, rig);
      const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
      const uint64_t end = zero + static_cast<uint64_t>(stop * 500000);
      for (uint64_t i = 0; i < 9; i++) {  // the last one is the first beat again, played by hand
        const uint64_t at = zero + i * 500000;
        if (at + 60000 > end) break;
        rig.until(at);
        rig.press(60 + static_cast<int>(i), 90, at);
        rig.until(std::min(at + 200000, end));
        if (i < 8) rig.let_go(60 + static_cast<int>(i), at + 200000);
      }
      rig.until(end);
      rig.looper.record(0, rig.now, rig);
      rig.until(zero + 8000000 + 600000);
      const Pattern &p = rig.looper.pattern(0, 0);
      const int notes = 8;
      CHECK_EQ(p.bars(), 2);
      CHECK_EQ(p.count(), notes);  // what was played after the line is the next round, held or not
      if (!CHECK(rig.count_on(0) >= notes)) continue;
      const auto when = [&](int i) { return zero + 4000000 + static_cast<uint64_t>(i) * 500000 - static_cast<uint64_t>(int64_t{early}); };
      int n = 0;
      while (when(n) + 125000 <= end) n++;
      CHECK(n <= 2);
      for (const Sent &m : rig.sent) {
        if (!m.on() || n == notes) continue;
        const uint64_t due = when(n);
        CHECK_EQ(m.msg[1], 60 + n);
        CHECK_EQ(m.clock, due);
        CHECK(m.now <= std::max(due, end) + 1000);
        n++;
      }
      rig.sounding(0);
      rig.looper.set_length(0, 0, 4);
      CHECK_EQ(p.count(), notes);
      for (int i = 0; i < notes; i++) CHECK(p.at(i).at < 7680);
    }
  }
  // The pedal is up at the end of the loop, although it was lifted after the line only
  Rig rig;
  rig.looper.new_bars = 0;
  rig.looper.record(0, rig.now, rig);
  const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
  rig.until(zero + 100000);
  rig.knob(64, 127, rig.now);
  rig.until(zero + 2100000);
  rig.knob(64, 0, rig.now);
  rig.until(zero + 2300000);
  rig.looper.record(0, rig.now, rig);
  rig.wait(50000);
  const Pattern &p = rig.looper.pattern(0, 0);
  CHECK_EQ(p.count(), 2);
  CHECK(p.at(0).b == 127 && p.at(1).b == 0);
  CHECK_EQ(p.at(1).at, 3839);
  // And pressed after the line only, it is not in the loop at all
  Rig after;
  after.looper.new_bars = 0;
  after.looper.record(0, after.now, after);
  const uint64_t start = static_cast<uint64_t>(after.clock.at);
  after.until(start + 2100000);
  after.knob(64, 127, after.now);
  after.until(start + 2300000);
  after.looper.record(0, after.now, after);
  after.wait(50000);
  CHECK(after.looper.pattern(0, 0).empty());
}

TEST(looper_early_for_the_first_beat) {
  Rig rig;
  rig.looper.new_bars = 1;
  rig.looper.record(0, rig.now, rig);
  uint64_t zero = static_cast<uint64_t>(rig.clock.at);
  rig.until(zero - 20000);
  rig.press(60, 90, rig.now);
  rig.until(zero + 100000);
  rig.let_go(60, rig.now);
  rig.until(zero + 1000000);
  CHECK_EQ(rig.count_on(0), 0);  // not again behind the key
  CHECK_EQ(rig.looper.pattern(0, 0).at(0).at, 0);
  CHECK_EQ(rig.looper.pattern(0, 0).at(0).length, 192);
  rig.looper.record(0, rig.now, rig);
  // Playing over a loop it is the end of the round that is heard, so there it stays
  rig.until(zero + 1500000);
  rig.looper.record(0, rig.now, rig);
  rig.until(zero + 1980000);
  rig.press(62, 90, rig.now);
  rig.wait(10000);
  rig.let_go(62, rig.now);
  rig.wait(100000);
  CHECK_EQ(rig.looper.pattern(0, 0).at(1).at, 3801);
  // The same when recording over it begins with a count-in: exactly as it was played
  Rig in;
  in.pattern(0).insert(make_note(960, 200, 60, 90));
  in.looper.record(0, in.now, in);
  in.until(static_cast<uint64_t>(in.clock.at) - 20000);
  in.press(62, 90, in.now);
  in.wait(10000);
  in.let_go(62, in.now);
  in.wait(100000);
  CHECK_EQ(in.looper.pattern(0, 0).count(), 2);
  CHECK_EQ(in.looper.pattern(0, 0).at(1).at, 3801);
  // Let go before the line too: it waits until the loop is past its first beat
  Rig brief;
  brief.looper.new_bars = 1;
  brief.looper.record(0, brief.now, brief);
  const uint64_t line = static_cast<uint64_t>(brief.clock.at);
  brief.until(line - 20000);
  brief.press(60, 90, brief.now);
  brief.until(line - 10000);
  brief.let_go(60, brief.now);
  brief.until(line + 1900000);
  CHECK_EQ(brief.count_on(0), 0);
  CHECK_EQ(brief.looper.pattern(0, 0).at(0).at, 0);
  brief.until(line + 2100000);
  CHECK_EQ(brief.count_on(0), 1);
  // And the first round after a stop has that first beat
  rig.halt();
  rig.sent.clear();
  zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 100000);
  CHECK_EQ(rig.count_on(0), 1);
}

TEST(looper_given_back_while_the_clock_stops) {
  // Given back, and the bar line it waits for never comes
  for (const bool set_back : {false, true}) {
    Rig rig;
    for (int i = 0; i < 4; i++) rig.pattern(0).insert(make_note(static_cast<uint32_t>(i) * 960, 200, 60 + i, 90));
    rig.looper.play(0, 0, rig.now);
    rig.run_clock(rig.now + 50000);
    rig.wait(100150000);
    rig.looper.take_over(0, true, rig.now, rig);
    rig.wait(300000);
    rig.looper.take_over(0, false, rig.now, rig);
    rig.wait(100000);
    if (!set_back) rig.halt();
    rig.sent.clear();
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 1990000);
    CHECK_EQ(rig.count_on(0), 4);
    CHECK_EQ(rig.sent[0].clock, zero);
  }
}

TEST(looper_begin_together_after_a_stop) {
  // B began at bar 2 of A. After a stop and start of the clock both begin at their own start
  Rig rig;
  for (int t = 0; t < 2; t++) {
    rig.pattern(t).set_bars(4);
    for (int i = 0; i < 4; i++) rig.pattern(t).insert(make_note(static_cast<uint32_t>(i) * 3840, 200, 60 + 10 * t + i, 90));
  }
  uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 1000000);
  rig.looper.play(0, 0, rig.now);
  rig.until(zero + 3000000);
  rig.looper.play(1, 0, rig.now);
  rig.until(zero + 9000000);
  rig.halt();
  rig.sent.clear();
  rig.wait(300000);
  zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 2100000);
  std::vector<int> a, b;
  for (const Sent &m : rig.sent) {
    if (m.on()) (m.track ? b : a).push_back(m.msg[1]);
  }
  CHECK(a == (std::vector<int>{60, 61}));
  CHECK(b == (std::vector<int>{70, 71}));
  CHECK_EQ(rig.sent[0].clock, zero);
}

// The clock stops while something records: the same as the Record key a moment before it
TEST(looper_the_clock_stops_in_a_take) {
  // A new loop of open length gets the bars it would get from the key. Before, it could be one more
  for (const int ms : {300, 1750, 2100, 2500, 3750, 5000}) {
    int bars[2];
    for (const bool halt : {false, true}) {
      Rig rig;
      rig.looper.new_bars = 0;
      rig.looper.record(0, rig.now, rig);
      const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
      rig.until(zero + 100000);
      rig.press(60, 90, rig.now);
      rig.wait(100000);
      rig.let_go(60, rig.now);
      rig.until(zero + static_cast<uint64_t>(ms) * 1000);
      if (halt) rig.halt(); else rig.looper.record(0, rig.now, rig);
      CHECK(!halt || !rig.looper.recording(0));
      CHECK_EQ(rig.pattern(0).count(), 1);
      bars[halt] = rig.pattern(0).bars();
    }
    CHECK_EQ(bars[1], bars[0]);
  }
  // In the lead-in it is called off, and a loop that stood still does not play when the clock starts
  Rig rig;
  rig.pattern(0).insert(make_note(0, 100, 50, 90));
  rig.run_clock(rig.now + 50000);
  rig.wait(100000);
  rig.looper.record(0, rig.now, rig, true);
  rig.wait(1000000);
  rig.halt();
  CHECK(!rig.looper.recording(0));
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Stopped);
  rig.run_clock(rig.now + 50000);
  rig.wait(3000000);
  CHECK_EQ(rig.count_on(0), 0);
  CHECK_EQ(rig.pattern(0).count(), 1);
}

TEST(looper_bar_line_of_each_track) {
  // One that needs its notes half a second early does not move the bar line of the others
  Rig rig;
  rig.pattern(0).insert(make_note(0, 200, 60, 90));
  Looper::Settings s;
  s.early = 500000;
  rig.looper.set(5, s, rig.now, rig);
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 1600000);
  rig.looper.play(0, 0, rig.now);
  rig.until(zero + 2100000);
  CHECK_EQ(rig.count_on(0), 1);
  CHECK_EQ(rig.looper.next_bar(0, zero + 2600000), 2 * 3840);
  CHECK_EQ(rig.looper.next_bar(5, zero + 1600000), 2 * 3840);
}

TEST(looper_undo_for_the_song) {
  // Steps of all tracks and of the head in one past, the newest first, at most kSteps of them
  Rig rig;
  const auto bars_before = [](int i) { return i >= 3 ? 2 + (i - 3) % 60 : 1; };  // of the track of step i
  for (int i = 0; i < 150; i++) {
    rig.looper.keep(i % 3, 0);
    rig.pattern(i % 3).set_bars(2 + i % 60);
  }
  CHECK_EQ(rig.looper.undos(), Looper::kSteps);
  Looper::Step step;
  for (int i = 149; i > 139; i--) {
    CHECK(rig.looper.next_undo(step) && step.track == i % 3 && step.what == Looper::What::Edit);
    CHECK(rig.looper.undo(rig.now, rig));
    CHECK_EQ(rig.looper.pattern(i % 3, 0).bars(), bars_before(i));
  }
  int undone = 10;
  while (rig.looper.undo(rig.now, rig)) undone++;
  CHECK_EQ(undone, Looper::kSteps);
  CHECK_EQ(rig.looper.pattern(2, 0).bars(), bars_before(50));  // the oldest that was kept
  CHECK(!rig.looper.next_undo(step));
  int redone = 0;
  while (rig.looper.redo(rig.now, rig)) redone++;
  CHECK_EQ(redone, Looper::kSteps);
  CHECK_EQ(rig.looper.pattern(2, 0).bars(), 2 + 149 % 60);
  // Mute is a step of the head of the song, and only a change is one
  const uint32_t past = rig.looper.past_changes();
  rig.looper.mute(1, true, rig.now, rig);
  CHECK(rig.looper.past_changes() != past);
  rig.looper.mute(1, true, rig.now, rig);
  CHECK_EQ(rig.looper.undos(), Looper::kSteps);
  CHECK(rig.looper.next_undo(step) && step.track == 1 && step.what == Looper::What::Mute);
  const uint32_t before_undo = rig.looper.past_changes();
  CHECK(rig.looper.undo(rig.now, rig) && !rig.looper.muted(1));
  CHECK(rig.looper.past_changes() != before_undo);  // so that another page knows
  CHECK_EQ(rig.looper.pattern(1, 0).bars(), 2 + 148 % 60);  // the loops stay
  CHECK(rig.looper.redo(rig.now, rig) && rig.looper.muted(1));
  // What else the song has comes from its keeper, cut to the room there is
  struct Name : Looper::Keeper {
    std::string name = "one";
    size_t keep(uint8_t *out, size_t room) override {
      const size_t n = std::min(name.size(), room);
      memcpy(out, name.data(), n);
      return n;
    }
    void restore(const uint8_t *in, size_t size, Looper::What, uint64_t) override { name.assign(reinterpret_cast<const char *>(in), size); }
  } keeper;
  rig.looper.set_keeper(&keeper);
  rig.looper.keep_song(Looper::What::Title);
  keeper.name = "two";
  rig.looper.mute(1, false, rig.now, rig);
  CHECK(rig.looper.undo(rig.now, rig) && rig.looper.muted(1) && keeper.name == "two");
  CHECK(rig.looper.next_undo(step) && step.track == -1 && step.what == Looper::What::Title);
  CHECK(rig.looper.undo(rig.now, rig) && keeper.name == "one" && rig.looper.muted(1));
  CHECK(rig.looper.redo(rig.now, rig) && keeper.name == "two");
  keeper.name = std::string(LoopStore::kHeadBytes, 'x');
  rig.looper.keep_song(Looper::What::Title);
  keeper.name = "three";
  CHECK(rig.looper.undo(rig.now, rig));
  CHECK_EQ(keeper.name.size(), LoopStore::kHeadBytes - 8);
  // Emptied, a track loses the past of its loops and its mute, the rest of the head stays
  const int before = rig.looper.undos();
  int of_one = 1;  // the first mute of track 1
  for (int i = 150 - (before - 3); i < 150; i++) of_one += i % 3 == 1;
  rig.looper.empty(1, rig.now, rig);
  CHECK_EQ(rig.looper.undos(), before - of_one);
  CHECK(rig.looper.next_undo(step) && step.what == Looper::What::Title);
  // Only what the step is about goes back. What changed without a step since stays: the name, as
  // a knob turns the tempo, and the mute of a track that was emptied
  keeper.name = "five";
  rig.looper.mute(3, true, rig.now, rig);
  rig.looper.mute(2, true, rig.now, rig);
  keeper.name = "six";
  rig.looper.empty(3, rig.now, rig);
  CHECK(!rig.looper.muted(3));
  CHECK(rig.looper.undo(rig.now, rig) && !rig.looper.muted(2) && !rig.looper.muted(3) && keeper.name == "six");
  CHECK(rig.looper.redo(rig.now, rig) && rig.looper.muted(2) && !rig.looper.muted(3));
  rig.looper.set_keeper(nullptr);
}

TEST(looper_an_emptied_track_takes_its_mute_and_solo_along) {
  // An instrument leaves and another one takes its place: undo never sets the mute or solo of
  // the new one from steps of the one before
  Rig rig;
  rig.looper.mute(1, true, rig.now, rig);
  rig.looper.mute(1, false, rig.now, rig);
  rig.looper.solo(1, true, rig.now, rig);
  rig.looper.solo(1, false, rig.now, rig);
  rig.looper.mute(2, true, rig.now, rig);
  rig.looper.empty(1, rig.now, rig);
  CHECK_EQ(rig.looper.undos(), 1);
  CHECK(rig.looper.undo(rig.now, rig) && !rig.looper.muted(2));
  CHECK(!rig.looper.undo(rig.now, rig));
  CHECK(!rig.looper.muted(1) && !rig.looper.soloed(1));
}

TEST(looper_undo_after_another_length) {
  Rig rig;
  rig.pattern(0).insert(make_note(0, 200, 60, 90));
  rig.looper.play(0, 0, rig.now);
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 100000);
  rig.looper.record(0, rig.now, rig);
  const auto tap = [&](double at, int key) {
    rig.until(zero + static_cast<uint64_t>(at * 1e6));
    rig.press(key, 90, rig.now);
    rig.wait(50000);
    rig.let_go(key, rig.now);
    rig.wait(50000);
  };
  tap(12.5, 70);
  CHECK(rig.looper.set_length(0, 0, 4));
  tap(16.5, 71);
  tap(24.5, 72);
  CHECK_EQ(rig.looper.undos(), 4);
}

TEST(looper_moved_notes_play_once) {
  // Just heard a little early, then quantised to where the loop has not been yet
  Rig rig;
  rig.pattern(0).insert(make_note(950, 10, 60, 90));
  rig.pattern(0).insert(make_note(1900, 10, 61, 90));
  rig.pattern(0).insert(make_note(1990, 10, 61, 90));  // a fast one of the same key stays
  rig.looper.play(0, 0, rig.now);
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 497000, 500);
  CHECK_EQ(rig.looper.quantise(0, 0, 10), 0);
  CHECK_EQ(rig.looper.quantise(0, 0, 80), 3);
  rig.until(zero + 992000);
  CHECK_EQ(rig.count_on(0), 1);
  band::Edit e = {};  // something else is edited right before the fast ones
  e.puts = true;
  e.in = make_note(3000, 10, 80, 90);
  CHECK(rig.looper.edit(0, 0, &e, 1));
  rig.until(zero + 1500000);
  CHECK_EQ(rig.count_on(0), 3);
  rig.until(zero + 2600000);
  CHECK_EQ(rig.count_on(0), 5);
}

TEST(looper_calls_off) {
  // Recording called off before it begins leaves the track as it was
  Rig rig;
  rig.pattern(0).insert(make_note(0, 200, 60, 90));
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 300000);
  rig.looper.play(0, 0, rig.now);
  rig.wait(100000);
  rig.looper.record(0, rig.now, rig);
  rig.wait(100000);
  rig.looper.record(0, rig.now, rig);
  CHECK(!rig.looper.recording(0));
  rig.until(zero + 2100000);
  CHECK_EQ(rig.count_on(0), 1);
  // Stop was asked for
  rig.looper.stop(0, rig.now);
  rig.looper.record(0, rig.now, rig);
  rig.looper.record(0, rig.now, rig);
  rig.until(zero + 4100000);
  CHECK_EQ(rig.count_on(0), 1);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Stopped);
  // Nothing was there
  rig.looper.record(1, rig.now, rig);
  rig.looper.record(1, rig.now, rig);
  rig.until(zero + 8100000);
  CHECK(!rig.looper.part(1).playing());
}

TEST(looper_numbers_out_of_range) {
  Rig rig;
  CHECK(!Looper::valid(kTracks) && Looper::valid(kTracks - 1) && !Looper::valid(0, kSlots) && Looper::valid(0, kSlots - 1));
  for (const int bad : {-1, kSlots, 1 << 30}) {
    CHECK(!rig.looper.recording(bad) && !rig.looper.lost_some(bad) && !rig.looper.muted(bad) && !rig.looper.soloed(bad) && !rig.looper.taken(bad));
    CHECK(rig.looper.state(bad, rig.now) == Looper::State::Empty);
    CHECK_EQ(rig.looper.slot(bad), 0);
    CHECK_EQ(rig.looper.settings(bad).voices, 0);
    CHECK(&rig.looper.part(bad) == &rig.looper.part(0));
    CHECK(&rig.looper.pattern(bad, bad) == &rig.looper.pattern(0, 0));
    CHECK(&rig.looper.pattern(2, bad) == &rig.looper.pattern(2, 0));
    CHECK_EQ(rig.looper.changed(bad, bad), 0);
    CHECK_EQ(rig.looper.ticks_of(bad, bad), 3840);
    rig.looper.record(bad, rig.now, rig);
    rig.looper.stop_recording(bad, rig.now);
    rig.looper.play(0, bad, rig.now);
    rig.looper.clear(bad, 0, rig.now, rig);
    const uint8_t msg[3] = {0x90, 60, 90};
    rig.looper.key(bad, msg, rig.now, rig);
    rig.looper.keep(bad, 0);
    rig.looper.mute(bad, true, rig.now, rig);
    CHECK(!rig.looper.edit(bad, 0, nullptr, 1));
  }
  rig.looper.keep_song(Looper::What::Mute, kTracks);
  CHECK_EQ(rig.looper.undos(), 0);
  CHECK(!rig.clock.running);
}

TEST(looper_hostile_patterns) {
  // As many notes and values on one tick as there is room for, in all tracks
  Rig rig;
  for (int t = 0; t < kTracks; t++) {
    for (int i = 0; i < 700; i++) rig.pattern(t).insert(make_note(960, 100, i % 128, 90));
    const uint8_t knob[3] = {0xB0, 74, 5};
    Event e;
    make_event(knob, 960, e);
    while (rig.pattern(t).insert(e) >= 0) {}
    rig.looper.play(t, 0, rig.now);
  }
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  size_t most = 0;
  while (rig.now < zero + 1900000) {
    const size_t before = rig.sent.size();
    rig.wait(1000);
    most = std::max(most, rig.sent.size() - before);
  }
  CHECK_EQ(rig.count_on(3), Part::kMostNotes);
  CHECK(most <= static_cast<size_t>(kTracks * (Part::kMostMessages + 2 * Part::kMostNotes + Part::kMostValues)));
  CHECK_EQ(rig.sounding(3), 0);
  // A note on every tick, and a call that comes half a second late: in pieces, and all of them
  Rig dense;
  for (uint32_t i = 0; i < 1000; i++) dense.pattern(0).insert(make_note(i, 1, static_cast<int>(i % 128), 90));
  dense.looper.play(0, 0, dense.now);
  const uint64_t start = dense.now + 50000;
  dense.run_clock(start);
  dense.now = start + 600000;
  size_t piece = 0;
  int calls = 0;
  for (; calls < 200 && dense.count_on(0) < 1000; calls++) {
    const size_t before = dense.sent.size();
    dense.looper.tick(dense.now, dense);
    piece = std::max(piece, dense.sent.size() - before);
    CHECK(dense.count_on(0) == 1000 || dense.looper.next(dense.now) == dense.now);  // there is more to do
  }
  CHECK_EQ(dense.count_on(0), 1000);
  CHECK(piece <= static_cast<size_t>(Part::kMostMessages + 2));
  for (size_t i = 0; i < 1000; i++) CHECK_EQ(dense.sent[i * 2].msg[1], i % 128);
  dense.sounding(0);
}

TEST(looper_settings_of_recording) {
  // heard_late: what the player hears is 30 ms late, and so are his keys
  Rig rig;
  rig.looper.new_bars = 1;
  rig.looper.heard_late = 30000;
  rig.looper.record(0, rig.now, rig);
  uint64_t zero = static_cast<uint64_t>(rig.clock.at);
  rig.until(zero + 530000);
  rig.press(60, 90, rig.now);
  rig.wait(100000);
  rig.let_go(60, rig.now);
  rig.wait(10000);
  CHECK_EQ(rig.looper.pattern(0, 0).at(0).at, 960);
  CHECK_EQ(rig.looper.pattern(0, 0).at(0).length, 192);

  // Two bars of lead-in after the next bar line, while the band plays
  Rig in;
  in.looper.new_bars = 1;
  in.looper.lead_in = 2;
  zero = in.now + 50000;
  in.run_clock(zero);
  in.until(zero + 2500000);
  in.looper.record(0, in.now, in, true);
  in.until(zero + 7900000);
  CHECK(in.looper.state(0, in.now) == Looper::State::Armed);
  in.until(zero + 8100000);
  CHECK(in.looper.state(0, in.now) == Looper::State::Recording);
  // Less than a beat before the line nobody is ready: it is the one after
  Rig near;
  near.looper.new_bars = 1;
  zero = near.now + 50000;
  near.run_clock(zero);
  near.until(zero + 1700000);
  near.looper.record(0, near.now, near);
  near.until(zero + 3900000);
  CHECK(near.looper.state(0, near.now) == Looper::State::Armed);

  // stay off: after its length the loop plays, and keys are only played
  for (const uint8_t bars : {uint8_t{1}, uint8_t{0}}) {
    Rig once;
    once.looper.new_bars = bars;
    once.looper.stay = false;
    once.looper.record(0, once.now, once);
    zero = static_cast<uint64_t>(once.clock.at);
    once.until(zero + 100000);
    once.press(60, 90, once.now);
    once.wait(100000);
    once.let_go(60, once.now);
    const uint64_t full = bars ? 2000000 : 128000000;
    once.until(zero + full - 100000, 5000);
    CHECK(once.looper.recording(0));
    once.until(zero + full + 100000);
    CHECK(!once.looper.recording(0));
    once.press(61, 90, once.now);
    once.wait(100000);
    once.let_go(61, once.now);
    once.wait(100000);
    CHECK_EQ(once.looper.pattern(0, 0).count(), 1);
  }
}

TEST(looper_end_of_a_recording) {
  // Keys, pedal and wheel that are still down when it stops
  Rig rig;
  rig.looper.new_bars = 2;
  rig.looper.record(0, rig.now, rig);
  const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
  rig.until(zero + 500000);
  rig.press(60, 90, rig.now);
  rig.knob(64, 127, rig.now);
  const uint8_t bend[3] = {0xE0, 0, 100}, quiet[3] = {0xB0, 123, 0};
  rig.looper.key(0, bend, rig.now, rig);
  rig.looper.key(0, quiet, rig.now, rig);  // all notes off is not music
  rig.until(zero + 1500000);
  CHECK(!rig.looper.set_length(0, 0, 4));  // it is being recorded
  CHECK(!rig.looper.twice(0, 0));
  rig.looper.record(0, rig.now, rig);
  rig.wait(50000);
  const Pattern &p = rig.looper.pattern(0, 0);
  CHECK_EQ(p.count(), 5);
  int bends = 0, pedals = 0;
  for (int i = 0; i < p.count(); i++) {
    if (p.at(i).kind == EVENT_NOTE) CHECK_EQ(p.at(i).length, 1920);
    if (p.at(i).kind == EVENT_BEND) bends += p.at(i).at == 2879 && p.at(i).a == 0 && p.at(i).b == 64;
    if (p.at(i).kind == EVENT_CONTROL) pedals += p.at(i).at == 2879 && p.at(i).b == 0;
  }
  CHECK_EQ(bends, 1);
  CHECK_EQ(pedals, 1);
  // Longer than the loop: as long as that
  Rig held;
  held.pattern(0).insert(make_note(0, 100, 50, 90));
  held.looper.play(0, 0, held.now);
  held.run_clock(held.now + 50000);
  held.wait(500000);
  held.looper.record(0, held.now, held);
  held.press(70, 90, held.now);
  held.wait(5000000);
  held.let_go(70, held.now);
  held.wait(50000);
  CHECK_EQ(held.looper.pattern(0, 0).count(), 2);
  CHECK_EQ(held.looper.pattern(0, 0).at(1).length, 3840);
  // Playing another pattern ends the recording, and nothing of it goes there
  held.press(71, 90, held.now);
  held.looper.play(0, 3, held.now);
  CHECK(!held.looper.recording(0));
  CHECK_EQ(held.looper.pattern(0, 0).count(), 3);
  held.wait(3000000);
  CHECK(held.looper.pattern(0, 3).empty());
}

// The first beat of the next round, played right behind the end of a take that stops there. The key
// comes in before tick() has seen the end. It is not in the loop, nor is anything that goes with it
TEST(looper_a_key_right_behind_the_end) {
  for (const bool open : {false, true}) {
    Rig rig;
    Looper &l = rig.looper;
    l.stay = false;
    l.new_bars = open ? 0 : 1;
    l.record(0, rig.now, rig);
    const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
    rig.until(zero + 500000);
    rig.press(60, 90, rig.now);
    rig.wait(100000);
    rig.let_go(60, rig.now);
    rig.until(zero + 1500000);
    rig.press(61, 90, rig.now);  // held over the end
    if (open) {
      rig.until(zero + 1900000);
      l.record(0, rig.now, rig);
    }
    rig.until(zero + 1998000);
    rig.now = zero + 2004000;
    rig.press(72, 90, rig.now);
    rig.knob(64, 127, rig.now);
    l.tick(rig.now, rig);
    rig.wait(100000);
    rig.let_go(72, rig.now);
    rig.let_go(61, rig.now);
    rig.knob(64, 0, rig.now);
    rig.wait(100000);
    CHECK(!l.recording(0));
    const Pattern &p = rig.pattern(0);
    if (CHECK_EQ(p.count(), 2)) CHECK(p.at(0).a == 60 && p.at(1).a == 61 && p.at(1).length == 960);
  }
}

TEST(looper_taken_then_recorded) {
  for (const int what : {0, 1, 2, 3}) {
    const bool record = what & 1, solo = what & 2;
    Rig rig;
    rig.pattern(0).insert(make_note(0, 200, 60, 90));
    rig.pattern(0).insert(make_note(1920, 200, 61, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 500000);
    rig.looper.take_over(0, true, rig.now, rig);
    rig.until(zero + 2500000);
    CHECK_EQ(rig.count_on(0), 1);
    if (record) rig.looper.record(0, rig.now, rig);
    else rig.looper.play(0, 0, rig.now);
    CHECK(!rig.looper.taken(0));
    if (solo) rig.looper.solo(0, true, rig.now, rig);  // is no reason to be heard before the line
    rig.until(zero + 3900000);
    CHECK_EQ(rig.count_on(0), 1);
    rig.until(zero + 4100000);
    CHECK_EQ(rig.count_on(0), 2);
    CHECK_EQ(rig.looper.recording(0), record);
  }
}

TEST(looper_other_settings) {
  // What sounds ends before the channel changes, and a far too early instrument is limited
  Rig rig;
  rig.pattern(0).insert(make_note(0, 900, 60, 90));
  rig.pattern(1).insert(make_note(0, 900, 61, 90));
  rig.looper.play(0, 0, rig.now);
  rig.looper.play(1, 0, rig.now);
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 100000);
  Looper::Settings s;
  s.channel = 5;
  s.early = 900000;
  rig.looper.set(0, s, rig.now, rig);
  CHECK(rig.sent.back().off());
  CHECK_EQ(rig.sent.back().msg[0] & 15, 0);
  CHECK_EQ(rig.looper.settings(0).early, 500000);
  // One alone is heard
  rig.looper.solo(0, true, rig.now, rig);
  CHECK_EQ(rig.looper.part(1).sounding(), 0);
  rig.until(zero + 1990000);
  rig.sent.clear();
  rig.until(zero + 3000000);
  CHECK_EQ(rig.count_on(1), 0);
}

TEST(looper_more_undo) {
  Rig rig;
  rig.pattern(0).insert(make_note(0, 200, 60, 90));
  Event press = {};
  press.kind = EVENT_KEY_PRESSURE;
  press.at = 10;
  press.a = 60;
  press.b = 50;
  rig.pattern(0).insert(press);
  CHECK_EQ(rig.looper.transpose(0, 0, 5), 1);
  CHECK(rig.looper.pattern(0, 0).at(0).a == 65 && rig.looper.pattern(0, 0).at(1).a == 65);  // the pressure goes along
  CHECK(rig.looper.undo(rig.now, rig));
  CHECK(rig.looper.pattern(0, 0).at(0).a == 60 && rig.looper.pattern(0, 0).at(1).a == 60);
  // A full pattern takes one for one and not one more
  Pattern &full = rig.pattern(1);
  while (full.insert(make_note(7, 1, 1, 1)) >= 0) {}
  band::Edit e[2] = {};
  e[0].puts = true;
  e[0].in = make_note(9, 1, 2, 2);
  CHECK(!rig.looper.edit(1, 0, e, 1));
  CHECK_EQ(rig.looper.undos(), 0);
  e[1].takes = true;
  e[1].out = make_note(7, 1, 1, 1);
  CHECK(rig.looper.edit(1, 0, e, 2));
  CHECK(full.full() && same(full.at(kMaxEvents - 1), e[0].in));
  // Taken back while a loop is recorded for the first time: it stays as long as it was to be
  rig.looper.new_bars = 3;
  rig.looper.record(2, rig.now, rig);
  const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
  rig.hands = 2;
  rig.until(zero + 100000);
  rig.press(60, 90, rig.now);
  rig.wait(100000);
  rig.let_go(60, rig.now);
  rig.wait(100000);
  rig.looper.clear(3, 0, rig.now, rig);
  rig.pattern(2).set_bars(5);  // as if it had grown since
  CHECK(rig.looper.undo(rig.now, rig));
  CHECK(rig.looper.pattern(2, 0).empty());
  CHECK_EQ(rig.looper.pattern(2, 0).bars(), 5);
}

TEST(looper_many_keys_and_pedals) {
  // A pedal that is pressed fast loses nothing, other than a knob
  Rig rig;
  rig.looper.new_bars = 1;
  rig.looper.record(0, rig.now, rig);
  const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
  rig.until(zero + 100000);
  for (int i = 0; i < 6; i++) {
    rig.knob(64, i % 2 ? 0 : 127, rig.now);
    rig.wait(4000);
  }
  rig.wait(50000);
  CHECK_EQ(rig.looper.pattern(0, 0).count(), 6);
  // 64 keys are remembered while they are down. More than that is said to be lost
  for (int i = 0; i < 64; i++) rig.press(i, 90, rig.now);
  CHECK(!rig.looper.lost_some(0));
  rig.press(64, 90, rig.now);
  CHECK(rig.looper.lost_some(0));
}

TEST(looper_waiting_events_in_order) {
  // With an instrument that plays late, all that was recorded waits a while. Then it is the same
  std::vector<Event> want;
  for (const int32_t early : {0, -400000}) {
    Rig rig;
    rig.looper.new_bars = 1;
    Looper::Settings s;
    s.early = early;
    rig.looper.set(0, s, rig.now, rig);
    rig.looper.record(0, rig.now, rig);
    rig.until(static_cast<uint64_t>(rig.clock.at) + 1000000);
    for (int i = 0; i < 40; i++) {
      rig.knob(74, i, rig.now);
      rig.wait(2000);
    }
    rig.looper.record(0, rig.now, rig);
    rig.wait(1000000);
    const Pattern &p = rig.looper.pattern(0, 0);
    if (early == 0) {
      for (int i = 0; i < p.count(); i++) want.push_back(p.at(i));
      CHECK(p.count() > 5 && p.count() < 20);  // 80 ms, steps of at least 5
    }
    if (!CHECK_EQ(p.count(), want.size())) continue;
    for (int i = 0; i < p.count(); i++) CHECK(same(p.at(i), want[static_cast<size_t>(i)]));
  }
}

TEST(looper_shared_clock_set_back) {
  // An instrument that meets another main board: its time goes back, and the notes are for now
  Rig rig;
  rig.now = 100000000;
  for (int i = 0; i < 4; i++) rig.pattern(0).insert(make_note(static_cast<uint32_t>(i) * 960, 200, 60, 90));
  rig.looper.play(0, 0, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.wait(3000000);
  rig.now -= 60000000;
  rig.sent.clear();
  rig.run_clock(rig.now + 50000);
  rig.looper.play(0, 0, rig.now);
  rig.wait(4000000);
  CHECK(rig.count_on(0) >= 4);
  for (const Sent &m : rig.sent) CHECK(m.clock <= m.now + Part::kMostLead);
}

TEST(looper_forgets_the_old_clock) {
  // Quantised or edited at 100 s, then the clock starts from 0 again: every note is there
  for (const bool halt : {true, false}) {
    for (const bool quantise : {true, false}) {
      Rig rig;
      for (int i = 0; i < 4; i++) rig.pattern(0).insert(make_note(static_cast<uint32_t>(i) * 960 + 7, 200, 60 + i, 90));
      rig.looper.play(0, 0, rig.now);
      uint64_t zero = rig.now + 50000;
      rig.run_clock(zero);
      rig.until(zero + 100100000, 5000);
      if (quantise) {
        CHECK_EQ(rig.looper.quantise(0, 0, 240), 4);
      } else {
        band::Edit e = {};
        e.puts = true;
        e.in = make_note(3000, 10, 80, 90);
        CHECK(rig.looper.edit(0, 0, &e, 1));
      }
      if (halt) rig.halt();
      rig.sent.clear();
      rig.wait(300000);
      zero = rig.now + 50000;
      rig.run_clock(zero);
      rig.until(zero + 1990000);
      CHECK_EQ(rig.count_on(0), quantise ? 4 : 5);
    }
  }
  // And the first loop of the new run goes past the tick of the edit
  Rig rig;
  rig.pattern(0).insert(make_note(0, 200, 60, 90));
  rig.looper.play(0, 0, rig.now);
  uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 2005000);
  CHECK_EQ(rig.count_on(0), 2);
  band::Edit move = {true, true, make_note(0, 200, 60, 90), make_note(40, 200, 60, 90)};
  CHECK(rig.looper.edit(0, 0, &move, 1));
  rig.until(zero + 2500000);
  CHECK_EQ(rig.count_on(0), 2);  // it was just heard
  rig.halt();
  rig.sent.clear();
  rig.wait(300000);
  zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 2500000);
  CHECK_EQ(rig.count_on(0), 2);
}

TEST(looper_ends_for_now_when_the_time_goes_back) {
  for (const bool halt : {true, false}) {
    Rig rig;
    rig.now = 100000000;
    rig.pattern(0).insert(make_note(0, 3000, 60, 90));
    rig.looper.play(0, 0, rig.now);
    rig.run_clock(rig.now + 50000);
    rig.wait(500000);
    rig.now -= 50000000;
    rig.clock.at -= 50000000;
    rig.sent.clear();
    if (halt) rig.halt();
    else rig.looper.mute(0, true, rig.now, rig);
    if (!CHECK_EQ(rig.sent.size(), 1)) continue;
    CHECK(rig.sent[0].off() && rig.sent[0].clock <= rig.now + Part::kMostLead);
  }
}

TEST(looper_shared_clock_goes_back_with_the_beats) {
  // The time goes back and the beats with it: the same tick as before, and nothing stops. The
  // notes have to be for now all the same
  Rig rig;
  rig.now = 100000000;
  for (int i = 0; i < 4; i++) rig.pattern(0).insert(make_note(static_cast<uint32_t>(i) * 960, 200, 60, 90));
  rig.looper.play(0, 0, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.wait(3000000);
  rig.now -= 50000000;
  rig.clock.at -= 50000000;
  rig.sent.clear();
  rig.tell();
  rig.wait(4000000);
  CHECK_EQ(rig.count_on(0), 8);
  for (const Sent &m : rig.sent) CHECK(m.clock <= m.now + Part::kMostLead);
}

TEST(looper_starts_late) {
  // Beat 1 is 60 ms ago, as after a first key, or the instrument needs its notes earlier than the
  // clock gives time for. Whatever is late comes at once and is as long as it should be
  for (const int32_t early : {0, 30000, 100000, 200000}) {
    for (const int64_t start : {-60000, -5000, 50000}) {
      Rig rig;
      Looper::Settings s;
      s.early = early;
      rig.looper.set(0, s, rig.now, rig);
      const Event notes[] = {make_note(0, 8, 60, 90), make_note(0, 960, 61, 90), make_note(200, 48, 62, 90), make_note(1920, 48, 63, 90)};
      for (const Event &e : notes) rig.pattern(0).insert(e);
      rig.looper.play(0, 0, rig.now);
      const uint64_t from = rig.now, zero = from + static_cast<uint64_t>(start);
      rig.run_clock(zero);
      rig.until(zero + 1700000);
      if (!CHECK_EQ(rig.sent.size(), 8)) continue;
      for (const Event &e : notes) {
        const auto find = [&](bool on) {
          return *std::find_if(rig.sent.begin(), rig.sent.end(), [&](const Sent &m) { return m.msg[1] == e.a && m.on() == on; });
        };
        const Sent on = find(true), off = find(false);
        const uint64_t due = zero + e.at * 3125 / 6 - static_cast<uint64_t>(int64_t{early});
        CHECK(on.now <= std::max(from, due) + 1001);
        CHECK_NEAR(static_cast<double>(off.clock - std::max(on.clock, due < from ? on.now : 0)), e.length * 3125 / 6.0, 600);
      }
    }
  }
}

TEST(looper_stopped_at_once_and_played) {
  // Right before the bar line: beat 1 is there, and nothing looks like a jump of the clock
  for (const bool playing : {true, false}) {
    for (const int32_t early : {0, 100000}) {
      for (const uint64_t ms : {300, 100, 20}) {
        Rig rig;
        Looper::Settings s;
        s.early = early;
        rig.looper.set(0, s, rig.now, rig);
        for (int i = 0; i < 4; i++) rig.pattern(0).insert(make_note(static_cast<uint32_t>(i) * 960, 200, 60 + i, 90));
        const uint64_t zero = rig.now + 50000;
        rig.run_clock(zero);
        if (playing) rig.looper.play(0, 0, rig.now);
        rig.until(zero + 20000000 - ms * 1000);
        rig.sent.clear();
        if (playing) rig.looper.stop_at_once(0, rig.now, rig); else rig.looper.stop(0, rig.now);
        rig.looper.play(0, 0, rig.now);
        rig.until(zero + 23000000);
        const auto first = std::find_if(rig.sent.begin(), rig.sent.end(), [](const Sent &m) { return m.on(); });
        if (!CHECK(first != rig.sent.end())) continue;
        CHECK_EQ(first->msg[1], 60);
        CHECK_EQ(first->clock, zero + (ms * 1000 > static_cast<uint64_t>(early) ? 20000000 : 22000000) - static_cast<uint64_t>(early));
        CHECK_EQ(rig.looper.part(0).jumps(), 0);
      }
    }
  }
}

TEST(looper_pedal_comes_up) {
  // More values on a tick than it takes, and the pedal is the last of them
  Rig rig;
  const uint8_t down[3] = {0xB0, 64, 127}, up[3] = {0xB0, 64, 0};
  Event e;
  make_event(down, 50, e);
  rig.pattern(0).insert(e);
  for (uint8_t i = 0; i < 40; i++) {
    const uint8_t knob[3] = {0xB0, static_cast<uint8_t>(70 + i), 1};
    make_event(knob, 100, e);
    rig.pattern(0).insert(e);
  }
  make_event(up, 100, e);
  for (int i = 0; i < 500; i++) rig.pattern(0).insert(e);  // once is enough
  rig.looper.play(0, 0, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.wait(1000000);
  CHECK_EQ(rig.sent.size(), 1 + Part::kMostValues + 1);
  CHECK(rig.sent.back().msg[1] == 64 && rig.sent.back().msg[2] == 0);
}

// Held down, a key of the page changes the loop many times a second. That is one step back
TEST(looper_one_step_for_a_held_key) {
  Rig rig;
  Pattern &p = rig.pattern(0);
  p.insert(make_note(0, 100, 60, 90));
  const auto shift = [&](int by, bool more) {
    const Event from = p.at(0);
    Event to = from;
    to.a = static_cast<unsigned>(static_cast<int>(from.a) + by) & 127;
    const Edit e = {true, true, from, to};
    return rig.looper.edit(0, 0, &e, 1, more);
  };
  CHECK(shift(1, true));  // the first one, whatever it says
  CHECK_EQ(rig.looper.undos(), 1);
  for (int i = 0; i < 50; i++) CHECK(shift(1, true));
  CHECK_EQ(rig.looper.undos(), 1);
  CHECK(shift(-1, false));
  CHECK_EQ(rig.looper.undos(), 2);
  CHECK(rig.looper.undo(rig.now, rig));
  CHECK(shift(1, true));  // after an undo it is another future
  CHECK_EQ(rig.looper.undos(), 2);
  CHECK_EQ(rig.looper.redos(), 0);
  CHECK(rig.looper.undo(rig.now, rig) && rig.looper.undo(rig.now, rig));
  CHECK_EQ(p.at(0).a, 60);
  // Another step meanwhile, of the song: what the key does after it is a step of its own
  CHECK(shift(1, true));
  rig.looper.mute(1, true, rig.now, rig);
  CHECK(shift(1, true));
  CHECK_EQ(rig.looper.undos(), 3);
  CHECK(rig.looper.undo(rig.now, rig) && p.at(0).a == 61 && rig.looper.muted(1));
  // The loop changed meanwhile without a step, as put() does: the key begins another step
  Pattern loaded;
  loaded.insert(make_note(0, 100, 70, 90));
  CHECK(shift(1, true));
  const int before = rig.looper.undos();
  rig.looper.put(0, 0, loaded);
  CHECK(shift(1, true));
  CHECK_EQ(rig.looper.undos(), before + 1);
  CHECK(rig.looper.undo(rig.now, rig));
  CHECK_EQ(p.at(0).a, 70);
}

TEST(looper_another_instrument) {
  Rig rig;
  Pattern p;
  p.insert(make_note(0, 3000, 60, 90));
  p.set_bars(2);
  rig.looper.put(3, 0, p);
  rig.looper.put(3, 9, p);
  rig.looper.put(4, 0, p);
  CHECK_EQ(rig.looper.undos(), 0);
  CHECK(rig.looper.changes(3) != rig.looper.changes(5));
  CHECK(rig.looper.transpose(3, 0, 1) == 1 && rig.looper.transpose(4, 0, 1) == 1);
  Looper::Settings s;
  s.channel = 5;
  s.voices = 2;
  rig.looper.set(3, s, rig.now, rig);
  rig.looper.play(3, 0, rig.now);
  rig.looper.play(4, 0, rig.now);
  rig.run_clock(rig.now + 50000);
  rig.wait(300000);
  rig.looper.record(3, rig.now, rig);
  rig.hands = 3;
  rig.press(70, 90, rig.now);
  rig.looper.solo(3, true, rig.now, rig);
  CHECK_EQ(rig.looper.part(3).sounding(), 1);
  const uint32_t before = rig.looper.changes(3);
  rig.looper.empty(3, rig.now, rig);
  CHECK_EQ(rig.looper.part(3).sounding(), 0);
  CHECK(!rig.looper.recording(3) && !rig.looper.part(3).playing() && !rig.looper.soloed(3));
  CHECK(rig.looper.state(3, rig.now) == Looper::State::Empty);
  CHECK(rig.looper.pattern(3, 0).empty() && rig.looper.pattern(3, 9).empty());
  CHECK(rig.looper.changes(3) != before);
  CHECK_EQ(rig.looper.undos(), 1);  // the transposed loop of 4. The solo of 3 went with it
  Looper::Step step;
  CHECK(rig.looper.next_undo(step) && step.track == 4 && step.what == Looper::What::Edit);
  CHECK_EQ(rig.looper.settings(3).channel, 0);
  CHECK_EQ(rig.looper.settings(3).voices, 0);
  rig.wait(100000);
  CHECK(rig.looper.pattern(3, 0).empty());  // nothing of the recording comes later
  CHECK(!rig.looper.part(4).is_silent());
  // What was recorded up to a stop at once is in the loop at once
  rig.looper.record(4, rig.now, rig);
  rig.hands = 4;
  rig.press(72, 90, rig.now);
  rig.looper.stop_at_once(4, rig.now, rig);
  CHECK_EQ(rig.looper.pattern(4, 0).count(), 2);
}

// Lead-in record: whole bars after the next bar line, also over a loop that plays and with the
// first key set, and with the clock stopped. Without one, a stopped clock gives a bar to get ready
TEST(looper_lead_in) {
  {
    Rig rig;
    rig.looper.lead_in = 2;
    rig.looper.start = Looper::Start::FirstKey;  // not for a lead-in
    rig.looper.record(0, rig.now, rig, true);
    const uint64_t zero = static_cast<uint64_t>(rig.clock.at);
    CHECK(rig.clock.running);
    CHECK_EQ(zero, rig.now + 300000 + 4000000);  // two bars at 120, after time for a page to click the first
    CHECK_EQ(rig.looper.take_lead(0), 2);
    CHECK_EQ(rig.looper.take_starts(0), 0);
    CHECK(!rig.looper.waits_for_key(0));
    rig.until(zero - 10000);
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Armed);
    rig.until(zero + 10000);
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Recording);
  }
  {
    Rig rig;
    rig.looper.record(0, rig.now, rig);
    CHECK_EQ(rig.looper.take_lead(0), 1);
    CHECK_EQ(static_cast<uint64_t>(rig.clock.at), rig.now + 300000 + 2000000);
  }
  {
    Rig rig;
    rig.looper.lead_in = 9;  // more is 4
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 2500000);
    rig.looper.record(0, rig.now, rig, true);
    CHECK_EQ(rig.looper.take_lead(0), 4);
    CHECK_EQ(rig.looper.take_starts(0), 2 * 3840 + 4 * 3840);
  }
  // Over a loop that plays: it goes on as it is, keys before the start are not recorded
  Rig rig;
  rig.pattern(0).insert(make_note(0, 100, 50, 90));
  rig.looper.play(0, 0, rig.now);
  rig.looper.lead_in = 1;
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 300000);
  rig.looper.record(0, rig.now, rig, true);
  CHECK_EQ(rig.looper.take_starts(0), 2 * 3840);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Armed);
  rig.sent.clear();
  rig.until(zero + 2700000);
  rig.press(60, 90, rig.now);
  rig.wait(100000);
  rig.let_go(60, rig.now);
  rig.until(zero + 3990000);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Armed);
  CHECK(rig.count_on(0) >= 1);  // the loop played on
  rig.until(zero + 4010000);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Over);
  rig.until(zero + 4500000);
  rig.press(62, 90, rig.now);
  rig.wait(100000);
  rig.let_go(62, rig.now);
  rig.looper.record(0, rig.now, rig);
  rig.wait(10000);
  CHECK_EQ(rig.pattern(0).count(), 2);
  bool sixty = false;
  for (int i = 0; i < rig.pattern(0).count(); i++) sixty = sixty || rig.pattern(0).at(i).a == 60;
  CHECK(!sixty);
}

std::vector<int> keys_of(const Pattern &p) {
  std::vector<int> out;
  for (int i = 0; i < p.count(); i++) {
    if (p.at(i).kind == EVENT_NOTE) out.push_back(p.at(i).a);
  }
  std::sort(out.begin(), out.end());
  return out;
}

// Retry throws the take away, the loop is as it was, and it records again from the same bar of the
// loop. Nothing of the take that was thrown away is in the past: a take and its retries are one step
TEST(looper_retry) {
  {  // a take longer than the past: its oldest steps go, and the loop still comes back as it was
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.pattern(0).insert(make_note(1920, 100, 52, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 300000);
    rig.looper.record(0, rig.now, rig);
    for (int round = 0; round < 110; round++) {  // a key in each round, one step each
      rig.until(zero + static_cast<uint64_t>(round) * 2000000 + 700000);
      rig.press(60 + round % 20, 90, rig.now);
      rig.wait(100000);
      rig.let_go(60 + round % 20, rig.now);
    }
    rig.until(rig.now + 2000000);
    CHECK(rig.pattern(0).count() > 20);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 52}));
    rig.until(rig.now + 3000000);
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Over);
    rig.press(71, 90, rig.now);  // and a second try goes back to the same
    rig.wait(100000);
    rig.let_go(71, rig.now);
    rig.until(rig.now + 2000000);
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 52, 71}));
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 52}));
    rig.looper.record(0, rig.now, rig);
    rig.wait(10000);
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 52}));
  }
  {  // a new loop of 2 bars
    Rig rig;
    rig.looper.new_bars = 2;
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    CHECK(!rig.looper.retry(0, rig.now, rig));  // nothing records
    rig.looper.record(0, rig.now, rig);
    CHECK_EQ(rig.looper.take_starts(0), 3840);
    CHECK(!rig.looper.retry(0, rig.now, rig));  // nothing is recorded yet
    rig.until(zero + 2600000);
    rig.press(60, 90, rig.now);
    rig.wait(100000);
    rig.let_go(60, rig.now);
    rig.until(zero + 5000000);
    CHECK_EQ(rig.looper.undos(), 1);
    const uint32_t past = rig.looper.past_changes();
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(rig.looper.past_changes() != past);
    CHECK(rig.pattern(0).empty());
    CHECK_EQ(rig.pattern(0).bars(), 2);
    CHECK_EQ(rig.looper.undos() + rig.looper.redos(), 0);
    CHECK(rig.looper.recording(0));
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Armed);
    CHECK_EQ(rig.looper.take_starts(0), 3840 + 7680);  // the same bar of the loop, 6 s
    rig.until(zero + 6600000);
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Recording);
    rig.press(62, 90, rig.now);
    rig.wait(100000);
    rig.let_go(62, rig.now);
    rig.until(zero + 9000000);
    rig.looper.record(0, rig.now, rig);
    rig.wait(10000);
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{62});
    CHECK(rig.pattern(0).at(0).at > 1000 && rig.pattern(0).at(0).at < 1300);
    while (rig.looper.undo(rig.now, rig)) {
    }
    CHECK(rig.pattern(0).empty());
    while (rig.looper.redo(rig.now, rig)) {
    }
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{62});
  }
  {  // over a loop that plays, two rounds of it, a key still held, and Stop while it waits
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 300000);
    rig.looper.record(0, rig.now, rig);
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Over);
    rig.until(zero + 700000);
    rig.press(64, 90, rig.now);
    rig.wait(100000);
    rig.let_go(64, rig.now);
    rig.until(zero + 2700000);
    rig.press(65, 90, rig.now);
    rig.wait(100000);
    rig.let_go(65, rig.now);
    rig.until(zero + 3400000);
    rig.press(67, 90, rig.now);
    rig.until(zero + 3500000);
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 64, 65}));
    CHECK_EQ(rig.looper.undos(), 2);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    CHECK_EQ(rig.looper.undos(), 0);
    CHECK_EQ(rig.looper.take_starts(0), 2 * 3840);
    rig.let_go(67, rig.now);
    rig.sent.clear();
    rig.until(zero + 4100000);
    CHECK(rig.count_on(0) >= 1);  // the loop goes on
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Over);
    rig.until(zero + 4500000);
    rig.press(66, 90, rig.now);
    rig.wait(100000);
    rig.let_go(66, rig.now);
    rig.until(zero + 5500000);
    rig.looper.record(0, rig.now, rig);
    rig.wait(10000);
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 66}));
    CHECK(rig.looper.undo(rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    CHECK_EQ(rig.looper.undos(), 0);
    CHECK_EQ(rig.sounding(0), 0);
  }
  {  // with a lead-in it has the lead-in again, and Stop while it waits leaves the loop as it was
    Rig rig;
    rig.looper.new_bars = 1;
    rig.looper.lead_in = 2;
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    rig.looper.record(0, rig.now, rig, true);
    CHECK_EQ(rig.looper.take_starts(0), 3 * 3840);
    rig.until(zero + 6500000);
    rig.press(60, 90, rig.now);
    rig.wait(100000);
    rig.let_go(60, rig.now);
    rig.until(zero + 7500000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK_EQ(rig.looper.take_lead(0), 2);
    CHECK_EQ(rig.looper.take_starts(0), 4 * 3840 + 2 * 3840);
    CHECK(rig.pattern(0).empty());
    rig.until(zero + 9000000);
    rig.looper.stop_recording(0, rig.now);
    CHECK(!rig.looper.recording(0));
    rig.until(zero + 13000000);
    CHECK(rig.pattern(0).empty());
    CHECK_EQ(rig.looper.undos(), 0);
  }
  {  // waiting for the first key there is nothing to throw away
    Rig rig;
    rig.looper.start = Looper::Start::FirstKey;
    rig.run_clock(rig.now + 50000);
    rig.looper.record(0, rig.now, rig);
    CHECK(rig.looper.waits_for_key(0));
    CHECK(!rig.looper.retry(0, rig.now, rig));
    CHECK(rig.looper.waits_for_key(0));
  }
}

// A key of the hands of the rig, a tenth of a second long
static void key_once(Rig &rig, int k) {
  rig.press(k, 90, rig.now);
  rig.wait(100000);
  rig.let_go(k, rig.now);
}

// A take begins as new, and a retry keeps of the old one only what it needs
TEST(looper_take_as_new) {
  {  // more keys than it can hold in one take, and the next one knows nothing of it
    Rig rig;
    rig.looper.new_bars = 4;
    rig.run_clock(rig.now + 50000);
    rig.looper.record(0, rig.now, rig);
    rig.wait(3000000);
    for (int key = 0; key < 70; key++) rig.press(20 + key, 90, rig.now);
    CHECK(rig.looper.lost_some(0));
    rig.wait(100000);
    for (int key = 0; key < 70; key++) rig.let_go(20 + key, rig.now);
    rig.looper.record(0, rig.now, rig);
    CHECK(!rig.looper.recording(0));
    rig.looper.record(0, rig.now, rig);
    CHECK(rig.looper.recording(0));
    CHECK(!rig.looper.lost_some(0));
  }
  {  // stopped before the second try begins: the track does what it was about to before the first one
    Rig rig;
    rig.looper.new_bars = 2;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.looper.play(0, 0, rig.now);
    rig.run_clock(rig.now + 50000);
    rig.wait(300000);
    rig.pattern(0).clear();
    rig.looper.stop(0, rig.now);
    CHECK(rig.looper.part(0).playing() && rig.looper.part(0).changes());
    rig.looper.record(0, rig.now, rig);
    rig.wait(3000000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Armed);
    rig.looper.record(0, rig.now, rig);
    rig.wait(5000000);
    CHECK(!rig.looper.part(0).playing());
  }
  {  // a retry of a retry: still a new loop of 2 bars
    Rig rig;
    rig.looper.new_bars = 2;
    rig.run_clock(rig.now + 50000);
    rig.looper.record(0, rig.now, rig);
    rig.wait(3000000);
    for (int i = 0; i < 2; i++) {
      CHECK(rig.looper.retry(0, rig.now, rig));
      CHECK_EQ(rig.pattern(0).bars(), 2);
      while (rig.looper.state(0, rig.now) == Looper::State::Armed) rig.wait(1000);
      rig.wait(1000000);
      CHECK(rig.looper.state(0, rig.now) == Looper::State::Recording);
    }
  }
  {  // a clear before the first try is still older than the take: the loop comes back under it
    Rig rig;
    rig.looper.new_bars = 4;  // the second try begins 10 s after the clock and would be new for 8 s
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.run_clock(rig.now + 50000);
    rig.wait(100000);
    rig.looper.clear(0, 0, rig.now, rig);
    rig.looper.record(0, rig.now, rig);
    rig.wait(3000000);
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Recording);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(rig.looper.undo(rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    rig.wait(9000000);
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Over);
  }
}

// Retry goes back to the loop as it was when the take began, after its lead-in, with what was
// changed and taken back before that. Five cases a review found (rv-looper3)
TEST(looper_retry_and_the_past) {
  {  // taken back in the lead-in, then a key and retry: the loop as the player had it
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    CHECK(rig.looper.transpose(0, 0, 2) > 0);
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{52});
    rig.looper.lead_in = 2;
    rig.looper.record(0, rig.now, rig, true);
    rig.until(zero + 1500000);
    CHECK(rig.looper.undo(rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    rig.until(static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero + 300000);
    key_once(rig, 70);
    rig.wait(500000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    while (rig.looper.undo(rig.now, rig)) {
    }
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
  }
  {  // taken back during the take, past where it began: retry keeps that, redo brings it again
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    CHECK(rig.looper.transpose(0, 0, 2) > 0);
    rig.until(zero + 300000);
    rig.looper.record(0, rig.now, rig);
    rig.until(zero + 700000);
    key_once(rig, 70);
    rig.until(zero + 2500000);
    while (rig.looper.undo(rig.now, rig)) {
    }
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    while (rig.looper.redo(rig.now, rig)) {
    }
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{52});
  }
  {  // two tracks, each tried again, one twice
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.pattern(1).insert(make_note(0, 100, 40, 90));
    rig.looper.play(0, 0, rig.now);
    rig.looper.play(1, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 300000);
    rig.looper.record(0, rig.now, rig);
    rig.looper.record(1, rig.now, rig);
    rig.until(zero + 700000);
    rig.hands = 0;
    key_once(rig, 70);
    rig.hands = 1;
    key_once(rig, 30);
    rig.until(zero + 2500000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    CHECK(keys_of(rig.pattern(1)) == (std::vector<int>{30, 40}));
    rig.until(rig.now + 2500000);
    rig.hands = 0;
    key_once(rig, 72);
    rig.until(rig.now + 2000000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(rig.looper.retry(1, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    CHECK(keys_of(rig.pattern(1)) == std::vector<int>{40});
    rig.until(rig.now + 2500000);
    rig.hands = 0;
    key_once(rig, 74);
    rig.until(rig.now + 2000000);
    rig.looper.record(0, rig.now, rig);
    rig.looper.record(1, rig.now, rig);
    rig.wait(10000);
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 74}));
    while (rig.looper.undo(rig.now, rig)) {
    }
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    CHECK(keys_of(rig.pattern(1)) == std::vector<int>{40});
  }
  {  // a length changed during the take goes with it
    Rig rig;
    rig.pattern(0).set_bars(2);
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.pattern(0).insert(make_note(3840, 100, 52, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 300000);
    rig.looper.record(0, rig.now, rig);
    rig.until(zero + 700000);
    key_once(rig, 70);
    CHECK(rig.looper.set_length(0, 0, 1));
    rig.until(zero + 2500000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK_EQ(rig.pattern(0).bars(), 2);
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 52}));
  }
  {  // changed in the lead-in: that stays, with its step
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    rig.looper.lead_in = 2;
    rig.looper.record(0, rig.now, rig, true);
    rig.until(zero + 1500000);
    CHECK(rig.looper.transpose(0, 0, 2) > 0);
    rig.until(static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero + 300000);
    key_once(rig, 70);
    rig.wait(500000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{52});
    CHECK_EQ(rig.looper.undos(), 1);
    // and in the lead-in of the next try too
    rig.until(rig.now + 500000);
    CHECK(rig.looper.state(0, rig.now) == Looper::State::Armed);
    CHECK(rig.looper.transpose(0, 0, 2) > 0);
    rig.until(static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero + 300000);
    key_once(rig, 71);
    rig.wait(500000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{54});
    CHECK_EQ(rig.looper.undos(), 2);
    CHECK(rig.looper.undo(rig.now, rig));
    CHECK(rig.looper.undo(rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
  }
  {  // a take without a key: retry still has the loop as the take began
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    rig.looper.lead_in = 1;
    rig.looper.record(0, rig.now, rig, true);
    rig.until(zero + 1000000);
    CHECK(rig.looper.transpose(0, 0, 2) > 0);
    rig.until(static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero + 500000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{52});
  }
  {  // a key a little before the take begins is the take's, and goes with it
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    rig.looper.lead_in = 1;
    rig.looper.record(0, rig.now, rig, true);
    const uint64_t begins = static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero;
    rig.until(begins - 120000);  // a quarter of a beat early
    key_once(rig, 70);
    rig.until(begins + 1000000);
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 70}));
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
  }
  {  // a round of the take taken back, then retry: none of the take stays
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 300000);
    rig.looper.record(0, rig.now, rig);
    rig.until(zero + 700000);
    key_once(rig, 70);
    rig.until(zero + 2700000);
    key_once(rig, 72);
    rig.until(zero + 4500000);
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 70, 72}));
    CHECK(rig.looper.undo(rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 70}));
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
  }
}

// The loop is kept when the take begins, by tick() or by retry() if no tick() came since. Each
// alone is seen to fail without its call (rv-looper4)
TEST(looper_retry_keeps_the_loop_as_the_take_begins) {
  {  // changed in the take without a key: that goes, with its step
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    rig.looper.lead_in = 1;
    rig.looper.record(0, rig.now, rig, true);
    const uint64_t begins = static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero;
    rig.until(begins + 300000);
    CHECK(rig.looper.transpose(0, 0, 2) > 0);
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{52});
    rig.until(begins + 600000);
    CHECK(rig.looper.retry(0, rig.now + 3000, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    CHECK_EQ(rig.looper.undos(), 0);
  }
  {  // retry a moment after the take begins, before a tick() came: the loop as it was
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.looper.play(0, 0, rig.now);
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    rig.looper.lead_in = 1;
    rig.looper.record(0, rig.now, rig, true);
    const uint64_t begins = static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero;
    rig.until(begins - 1000);
    CHECK(rig.looper.transpose(0, 0, 2) > 0);  // in the lead-in, so it stays
    CHECK(rig.looper.retry(0, begins + 3000, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{52});
    CHECK_EQ(rig.looper.undos(), 1);
  }
}

// Retry of a take over a new loop: the loop as it was when the take began. That is empty, unless
// the clear before it was taken back in the lead-in (rv-undofix)
TEST(looper_retry_of_a_new_loop) {
  {  // the clear and a key taken back in the lead-in
    Rig rig;
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    rig.looper.clear(0, 0, rig.now, rig);
    rig.looper.lead_in = 1;
    rig.looper.record(0, rig.now, rig, true);
    const uint64_t begins = static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero;
    rig.until(begins - 200000);
    key_once(rig, 70);
    CHECK(rig.looper.undo(rig.now, rig));
    CHECK(rig.looper.undo(rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
    rig.until(begins + 300000);
    key_once(rig, 72);
    rig.until(begins + 600000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
  }
  {  // the clear of two bars taken back
    Rig rig;
    rig.pattern(0).set_bars(2);
    rig.pattern(0).insert(make_note(0, 100, 50, 90));
    rig.pattern(0).insert(make_note(3840, 100, 52, 90));
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    rig.looper.clear(0, 0, rig.now, rig);
    rig.looper.lead_in = 1;
    rig.looper.record(0, rig.now, rig, true);
    const uint64_t begins = static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero;
    rig.until(begins - 400000);
    CHECK(rig.looper.undo(rig.now, rig));
    rig.until(begins + 300000);
    key_once(rig, 70);
    rig.until(begins + 900000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{50, 52}));
  }
  {  // the same for a note that the page has put in during the lead-in
    Rig rig;
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    rig.looper.lead_in = 1;
    rig.looper.record(0, rig.now, rig, true);
    const uint64_t begins = static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero;
    rig.until(begins - 400000);
    band::Edit e{};
    e.puts = true;
    e.in = make_note(1000, 100, 55, 90);
    CHECK(rig.looper.edit(0, 0, &e, 1));
    rig.until(begins + 300000);
    key_once(rig, 70);
    rig.until(begins + 900000);
    CHECK(rig.looper.retry(0, rig.now, rig));
    CHECK(keys_of(rig.pattern(0)) == std::vector<int>{55});
  }
  // Nothing taken back: empty again, with the length it began with, also after a key a little
  // early and with a length that grows while it records
  for (int bars : {0, 2}) {
    for (bool lead : {false, true}) {
      Rig rig;
      const uint64_t zero = rig.now + 50000;
      rig.run_clock(zero);
      rig.until(zero + 100000);
      rig.looper.new_bars = static_cast<uint8_t>(bars);
      rig.looper.lead_in = 1;
      rig.looper.record(0, rig.now, rig, lead);
      const uint64_t begins = static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero;
      rig.until(begins - 100000);
      key_once(rig, 69);
      rig.until(begins + 300000);
      key_once(rig, 70);
      rig.until(begins + 4500000);
      key_once(rig, 72);
      rig.until(begins + 5000000);
      CHECK(keys_of(rig.pattern(0)) == (std::vector<int>{69, 70, 72}));
      CHECK(rig.looper.retry(0, rig.now, rig));
      CHECK(rig.pattern(0).empty());
      CHECK_EQ(rig.pattern(0).bars(), bars ? bars : 1);
      CHECK_EQ(rig.looper.undos(), 0);
    }
  }
}

// Undo while a key of a take is still waiting to go in: it goes in first, as the newest step,
// so undo takes back that one, and redo brings it back. Before, the key's step took the place
// of the step being taken back (rv-looper4)
TEST(looper_undo_with_a_key_waiting) {
  Rig rig;
  rig.pattern(0).insert(make_note(0, 100, 50, 90));
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 100000);
  rig.looper.clear(0, 0, rig.now, rig);
  CHECK(rig.pattern(0).empty());
  CHECK_EQ(rig.looper.undos(), 1);
  rig.looper.lead_in = 1;
  rig.looper.record(0, rig.now, rig, true);
  const uint64_t begins = static_cast<uint64_t>(rig.looper.take_starts(0)) * 2000000 / 3840 + zero;
  rig.until(begins - 200000);
  key_once(rig, 70);
  CHECK(rig.pattern(0).empty());  // it waits for the take to begin
  CHECK(rig.looper.undo(rig.now, rig));
  CHECK(rig.pattern(0).empty());
  CHECK_EQ(rig.looper.undos(), 1);
  CHECK_EQ(rig.looper.redos(), 1);
  CHECK(rig.looper.undo(rig.now, rig));
  CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
  CHECK_EQ(rig.looper.undos(), 0);
  CHECK_EQ(rig.looper.redos(), 2);
  CHECK(rig.looper.redo(rig.now, rig));
  CHECK(rig.pattern(0).empty());
  CHECK(rig.looper.redo(rig.now, rig));
  CHECK(keys_of(rig.pattern(0)) == std::vector<int>{70});
  CHECK(!rig.looper.redo(rig.now, rig));
  CHECK_EQ(rig.looper.undos(), 2);
  // A key waiting when redo comes is a change after the undo: what was taken back is gone
  CHECK(rig.looper.undo(rig.now, rig));
  rig.press(72, 90, rig.now);
  rig.wait(20000);
  rig.let_go(72, rig.now);
  CHECK(rig.pattern(0).empty());
  CHECK(!rig.looper.redo(rig.now, rig));
  CHECK_EQ(rig.looper.redos(), 0);
  // Thrown away before it went in, it leaves no step
  const int steps = rig.looper.undos();
  Looper::Step what;
  CHECK(rig.looper.next_undo(what) && what.what == Looper::What::Take && what.track == 0);
  rig.looper.clear(0, 0, rig.now, rig);
  CHECK_EQ(rig.looper.undos(), steps - 1);
  // The same when a loop of open length is ended a little late
  Rig open;
  open.looper.new_bars = 0;
  open.looper.record(0, open.now, open);
  open.until(static_cast<uint64_t>(open.clock.at) + 2100000);
  open.press(61, 90, open.now);
  open.wait(20000);
  open.looper.record(0, open.now, open);
  CHECK(open.pattern(0).empty() && !open.looper.recording(0));
  CHECK_EQ(open.looper.undos(), 0);
}

// Undo takes back what was done last, on any track, and next_undo() names it. A key that waits, or is
// still held, is a step from the moment it was pressed. It is not lost and costs no redo
TEST(looper_undo_with_a_key_waiting_on_another_track) {
  using What = Looper::What;
  // The key before or after the mute of another track, let go before undo or behind it
  for (int how = 0; how < 4; how++) {
    const bool key_last = how & 1, held = how & 2;
    Rig rig;
    Looper &l = rig.looper;
    const uint64_t zero = rig.now + 50000;
    rig.run_clock(zero);
    rig.until(zero + 100000);
    l.lead_in = 1;
    l.record(0, rig.now, rig, true);
    const uint64_t begins = static_cast<uint64_t>(l.take_starts(0)) * 2000000 / 3840 + zero;
    rig.until(begins - 200000);
    if (key_last) l.mute(2, true, rig.now, rig);
    rig.press(70, 90, rig.now);
    rig.wait(20000);
    if (!held) rig.let_go(70, rig.now);
    rig.wait(20000);
    if (!key_last) l.mute(2, true, rig.now, rig);
    Looper::Step step;
    CHECK(l.next_undo(step) && step.what == (key_last ? What::Take : What::Mute) && step.track == (key_last ? 0 : 2));
    CHECK(l.undo(rig.now, rig));
    CHECK(l.muted(2) == key_last && l.undos() == 1 && l.redos() == 1);
    rig.wait(10000);
    rig.let_go(70, rig.now);
    rig.until(begins + 500000);  // where a key that waits goes in
    CHECK_EQ(rig.pattern(0).count(), key_last ? 0 : 1);
    CHECK_EQ(rig.count_on(0), 0);  // and it was not heard once more
    CHECK_EQ(l.redos(), 1);
    CHECK(l.redo(rig.now, rig) && l.muted(2) && keys_of(rig.pattern(0)) == std::vector<int>{70});
    CHECK(l.undo(rig.now, rig) && l.undo(rig.now, rig) && !l.muted(2) && rig.pattern(0).empty());
  }
  // A newer edit of the same loop goes: the key still waits, or the loop would play it once more
  Rig rig;
  Looper &l = rig.looper;
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 100000);
  l.record(0, rig.now, rig, true);
  const uint64_t begins = static_cast<uint64_t>(l.take_starts(0)) * 2000000 / 3840 + zero;
  rig.until(begins - 200000);
  key_once(rig, 70);
  Edit e = {};
  e.puts = true;
  e.in = make_note(3000, 100, 50, 90);
  CHECK(l.edit(0, 0, &e, 1) && l.undo(rig.now, rig));
  rig.until(begins + 500000);
  CHECK(keys_of(rig.pattern(0)) == std::vector<int>{70});
  CHECK_EQ(rig.count_on(0), 0);
  CHECK(l.redo(rig.now, rig) && keys_of(rig.pattern(0)) == (std::vector<int>{50, 70}));
}

// Anything in any order, with keys that wait and keys that are held on two tracks: each note has a
// key of its own, so what has to be there follows from the steps that are done
TEST(looper_undo_random_with_keys_waiting) {
  using What = Looper::What;
  struct Did {
    What what;
    int track;
    std::vector<int> keys;
  };
  long undone = 0, redone = 0, waited = 0;
  for (uint32_t seed = 1; seed <= 400; seed++) {
    test::Random random(seed * 97 + 5);
    const auto R = [&](int n) { return static_cast<int>(random.below(static_cast<uint32_t>(n))); };
    Rig rig;
    Looper &l = rig.looper;
    std::vector<Did> steps;
    size_t done = 0;
    size_t round[2] = {};  // the step that the keys of a track go into
    int down[2] = {-1, -1}, next = 1;
    bool ok = true;
    for (int t : {0, 1}) {
      if (R(2)) rig.pattern(t).insert(make_note(static_cast<uint32_t>(R(3000)), 100, 120 + t, 90));
      Looper::Settings set;
      set.early = R(3) ? 0 : R(200000) - 100000;
      set.lead = R(2) ? R(80000) : 0;
      l.set(t, set, rig.now, rig);
    }
    const std::vector<int> first[2] = {keys_of(rig.pattern(0)), keys_of(rig.pattern(1))};
    l.new_bars = static_cast<uint8_t>(1 + R(3));
    rig.run_clock(rig.now + 50000);
    const auto add = [&](What what, int track, int key) {
      steps.resize(done);
      steps.push_back({what, track, {}});
      if (key) steps.back().keys.push_back(key);
      done++;
    };
    const auto let_go = [&](int t) {
      rig.hands = t;
      if (down[t] >= 0) rig.let_go(down[t], rig.now);
      down[t] = -1;
    };
    // all: nothing waits any more. If not, what is missing is only what still can
    const auto check = [&](bool all) {
      bool mute[3] = {};
      std::vector<int> want[2] = {first[0], first[1]};
      for (size_t i = 0; i < done; i++) {
        if (steps[i].what == What::Mute) mute[steps[i].track] = !mute[steps[i].track]; else want[steps[i].track].insert(want[steps[i].track].end(), steps[i].keys.begin(), steps[i].keys.end());
      }
      for (int t = 0; t < 3; t++) ok = CHECK(l.muted(t) == mute[t]) && ok;
      for (int t : {0, 1}) {
        std::vector<int> is = keys_of(rig.pattern(t));
        std::sort(is.begin(), is.end());
        std::sort(want[t].begin(), want[t].end());
        waited += is.size() < want[t].size();
        ok = CHECK(all ? is == want[t] : std::includes(want[t].begin(), want[t].end(), is.begin(), is.end())) && ok;
      }
      ok = CHECK(l.undos() == static_cast<int>(done) && l.redos() == static_cast<int>(steps.size() - done)) && ok;
      Looper::Step s;
      ok = CHECK(l.next_undo(s) == (done > 0) && (!done || (s.what == steps[done - 1].what && s.track == steps[done - 1].track))) && ok;
      ok = CHECK(l.next_redo(s) == (done < steps.size()) && (done == steps.size() || (s.what == steps[done].what && s.track == steps[done].track))) && ok;
    };
    for (int act = 0; act < 70 && ok && done < 90 && next < 115; act++) {
      const int t = R(2);
      rig.hands = t;
      switch (R(10)) {
        case 0:
          if (!l.recording(t) || !R(3)) {
            let_go(t);
            l.record(t, rig.now, rig, R(4) != 0);
          }
          break;
        case 1: {
          const int m = R(3);
          l.mute(m, !l.muted(m), rig.now, rig);
          add(What::Mute, m, 0);
          break;
        }
        case 2: {
          Edit e = {};
          e.puts = true;
          e.in = make_note(static_cast<uint32_t>(R(3000)), 100, next, 90);
          if (CHECK(l.edit(t, 0, &e, 1))) add(What::Edit, t, next++);
          break;
        }
        case 3: case 4: case 5: case 6: {
          let_go(t);
          if (!l.recording(t)) break;
          const uint64_t begins = static_cast<uint64_t>(rig.clock.at) + static_cast<uint64_t>(std::max<int64_t>(l.take_starts(t), 0)) * 2000000 / 3840;
          if (rig.now + 240000 < begins) rig.until(begins - 1000 - static_cast<uint64_t>(R(230000)));  // early, in the lead-in
          if (rig.now < begins && l.take_lead(t) == 0) rig.until(begins + 1000);
          const uint32_t past = l.past_changes();
          rig.press(next, 90, rig.now);
          if (l.past_changes() != past) {
            add(What::Take, t, next);
            round[t] = done - 1;
          } else if (CHECK(round[t] < done && steps[round[t]].what == What::Take && steps[round[t]].track == t)) {
            steps[round[t]].keys.push_back(next);
          }
          down[t] = next++;
          rig.wait(static_cast<uint64_t>(R(20000)));
          if (R(4)) let_go(t);
          break;
        }
        case 7: case 8:
          ok = CHECK(l.undo(rig.now, rig) == (done > 0));
          undone += done > 0;
          done -= done > 0;
          break;
        default:
          ok = CHECK(l.redo(rig.now, rig) == (done < steps.size()));
          redone += done < steps.size();
          done += done < steps.size();
          break;
      }
      check(false);
      if (R(2)) rig.wait(static_cast<uint64_t>(R(3) ? R(100000) : R(3000000)), 5000);
      check(false);
    }
    for (int t : {0, 1}) {
      let_go(t);
      if (l.recording(t)) l.record(t, rig.now, rig);
    }
    rig.wait(9000000, 5000);
    check(true);
    while (ok && done) {
      ok = CHECK(l.undo(rig.now, rig));
      done--;
      check(true);
    }
    while (ok && done < steps.size()) {
      ok = CHECK(l.redo(rig.now, rig));
      done++;
      check(true);
    }
    if (!ok) {
      printf("    seed %u\n", static_cast<unsigned>(seed));
      break;
    }
  }
  CHECK(undone > 2000 && redone > 500 && waited > 1000);
}

// A loop is cleared and a new one begins. If undo brings the old one back under it, that keeps its
// own length and the take goes on over it, and redo makes it the new loop again
TEST(looper_undo_of_a_clear_in_a_new_take) {
  for (int bars : {0, 1, 8}) {
    for (int again : {0, 1, 2}) {  // redo, and a retry after that
      Rig rig;
      Looper &l = rig.looper;
      rig.pattern(0).set_bars(3);
      rig.pattern(0).insert(make_note(8000, 100, 50, 90));
      rig.run_clock(rig.now + 50000);
      rig.wait(100000);
      l.clear(0, 0, rig.now, rig);
      l.new_bars = static_cast<uint8_t>(bars);
      l.record(0, rig.now, rig);
      rig.wait(3000000);
      CHECK(l.state(0, rig.now) == Looper::State::Recording);
      CHECK(l.undo(rig.now, rig));
      CHECK_EQ(rig.pattern(0).bars(), 3);
      CHECK(l.state(0, rig.now) == Looper::State::Over);
      rig.wait(500000);
      CHECK_EQ(rig.pattern(0).bars(), 3);
      if (again) {
        CHECK(l.redo(rig.now, rig) && rig.pattern(0).empty());
        rig.wait(4300000);
        if (bars != 1) CHECK(l.state(0, rig.now) == Looper::State::Recording);
      }
      key_once(rig, 70);
      rig.wait(100000);
      if (again == 2 && bars != 1) {
        CHECK(l.retry(0, rig.now, rig));
        CHECK(rig.pattern(0).empty());
        while (l.state(0, rig.now) == Looper::State::Armed && l.clock().ticks_at(rig.now) < 40 * 3840) rig.wait(100000);
        rig.wait(500000);
        CHECK(l.state(0, rig.now) == Looper::State::Recording);
        key_once(rig, 70);
      }
      l.record(0, rig.now, rig);
      rig.wait(9000000);
      CHECK(!l.recording(0));
      std::vector<int> keys = keys_of(rig.pattern(0));
      std::sort(keys.begin(), keys.end());
      CHECK(keys == (again ? std::vector<int>{70} : std::vector<int>{50, 70}));
      if (again == 1 && bars == 0) CHECK_EQ(rig.pattern(0).bars(), 3);  // from 2 s to a little after 8 s
      if (again && bars) CHECK_EQ(rig.pattern(0).bars(), bars);
      while (l.undo(rig.now, rig)) {
      }
      CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
      CHECK_EQ(rig.pattern(0).bars(), 3);
    }
  }
}

// The numbers that tell a page of a change begin where the caller says
TEST(looper_counts_from_a_number) {
  Rig rig;
  Looper &l = rig.looper;
  l.count_from(1000);
  CHECK(l.changes() == 1000 && l.past_changes() == 1000 && l.changed(0, 0) == 1000 && l.changed(band::kTracks - 1, band::kSlots - 1) == 1000);
  rig.pattern(0).insert(make_note(0, 100, 50, 90));
  l.clear(0, 0, rig.now, rig);
  CHECK(l.changes() == 1001 && l.past_changes() == 1001 && l.changed(0, 0) == 1001 && l.changed(0, 1) == 1000);
}

// Bars, as the page drags and edits them -------------------------------------------------------

namespace {

// What in_span() says, worked out another way: the event, or its time one round earlier, starts
// in the span or up to kEarly before it. Where it is from the start of the span, or false
bool plain_in(uint32_t at, const Span &s, uint32_t ticks, int64_t &where) {
  if (at >= ticks) return false;
  for (const int64_t t : {int64_t{at}, int64_t{at} - ticks}) {
    if (t >= int64_t{s.from} - kEarly && t < int64_t{s.from} + s.length - kEarly) {
      where = t - s.from;
      return true;
    }
  }
  return false;
}

// What Pattern::lay() makes, the slow way, in no order
std::vector<Event> plain_lay(const Laying &l) {
  std::vector<Event> out;
  const bool resized = l.ticks != l.base_ticks;
  int64_t where;
  for (int i = 0; i < l.base->count(); i++) {
    Event e = l.base->at(i);
    const uint32_t at = static_cast<uint32_t>(e.at);
    if (resized && at >= l.base_ticks) continue;
    bool gone = false;
    for (int k = 0; k < l.gones; k++) gone = gone || plain_in(at, l.gone[k], l.base_ticks, where);
    if (gone) continue;
    if (resized && at >= l.base_ticks - kEarly) e.at = (at + l.ticks - l.base_ticks) & 0x1FFFFF;
    else if (resized && at >= l.ticks) continue;
    e.length = std::min<uint32_t>(static_cast<uint32_t>(e.length), l.ticks) & 0x1FFFFF;
    out.push_back(e);
  }
  int64_t offset = l.to;
  for (int k = 0; k < l.takes; k++) {
    for (int i = 0; i < l.from->count(); i++) {
      Event e = l.from->at(i);
      if (!plain_in(static_cast<uint32_t>(e.at), l.take[k], l.from_ticks, where)) continue;
      const int64_t at = offset + where;
      e.at = static_cast<uint32_t>(at < 0 ? at + l.ticks : at) & 0x1FFFFF;
      e.length = std::min<uint32_t>(static_cast<uint32_t>(e.length), l.ticks) & 0x1FFFFF;
      out.push_back(e);
    }
    offset += l.take[k].length;
  }
  return out;
}

bool same_events(const Pattern &p, std::vector<Event> want) {
  if (static_cast<size_t>(p.count()) != want.size() || !in_order(p)) return false;
  for (int i = 0; i < p.count(); i++) {
    const auto at = std::find_if(want.begin(), want.end(), [&](const Event &e) { return same(e, p.at(i)); });
    if (at == want.end()) return false;
    want.erase(at);
  }
  return true;
}

std::vector<Event> events_of(const Pattern &p) {
  std::vector<Event> v;
  for (int i = 0; i < p.count(); i++) v.push_back(p.at(i));
  return v;
}

bool same_list(const std::vector<Event> &x, const std::vector<Event> &y) {
  return x.size() == y.size() && std::equal(x.begin(), x.end(), y.begin(), same);
}

bool same_lists(const std::vector<std::vector<Event>> &x, const std::vector<std::vector<Event>> &y) {
  return x.size() == y.size() && std::equal(x.begin(), x.end(), y.begin(), same_list);
}

bool same_loop(const Pattern &p, const std::vector<Event> &events, int bars) {
  return p.bars() == bars && events_of(p).size() == events.size() && std::equal(events.begin(), events.end(), events_of(p).begin(), same);
}

}  // namespace

TEST(pattern_spans) {
  const Span bar2 = {3840, 3840};
  CHECK(in_span(3840, bar2, 15360) && in_span(3840 - kEarly, bar2, 15360) && !in_span(3839 - kEarly, bar2, 15360));
  CHECK(in_span(7679 - kEarly, bar2, 15360) && !in_span(7680 - kEarly, bar2, 15360));
  const Span bar1 = {0, 3840};  // a note a little before the end is early for the first beat
  CHECK(in_span(15360 - 1, bar1, 15360) && in_span(15360 - kEarly, bar1, 15360) && !in_span(15360 - kEarly - 1, bar1, 15360));
  CHECK(!in_span(15360, bar1, 15360));  // behind the end
  CHECK(fits(bar2, 7680) && !fits(bar2, 7679) && !fits({0, 0}, 3840) && !fits({4000, 0xFFFFFFFFu}, 7680));
  // Against the slow way, with patterns that are longer or shorter after it
  test::Random random(77);
  std::unique_ptr<Pattern> base(new Pattern), from(new Pattern), out(new Pattern);
  int laid = 0, refused = 0;
  for (int round = 0; round < 3000; round++) {
    const uint32_t bar = 960 * (1 + random.below(6));
    const int base_bars = 1 + static_cast<int>(random.below(8)), from_bars = 1 + static_cast<int>(random.below(8));
    const int bars = random.below(3) ? base_bars : 1 + static_cast<int>(random.below(10));
    const uint32_t base_ticks = base_bars * bar, from_ticks = from_bars * bar, ticks = bars * bar;
    const bool itself = random.below(3) == 0;  // a move inside one loop reads both from its copy
    base->clear();
    from->clear();
    for (int i = 0; i < static_cast<int>(random.below(300)); i++) base->insert(random_event(random, base_ticks + 2000));
    for (int i = 0; i < static_cast<int>(random.below(300)); i++) from->insert(random_event(random, from_ticks + 2000));
    for (int i = 0; i < 20; i++) base->insert(make_note(base_ticks - 1 - random.below(kEarly + 5), 10, 1, 1));  // early, round the end
    Span gone[3], take[5];
    Laying l;
    l.base = base.get();
    l.from = itself ? base.get() : from.get();
    l.base_ticks = base_ticks;
    l.from_ticks = itself ? base_ticks : from_ticks;
    l.ticks = ticks;
    l.gones = static_cast<int>(random.below(4));
    l.takes = static_cast<int>(random.below(6));
    const auto span = [&](uint32_t ticks_of) {
      const uint32_t first = random.below(ticks_of / bar), length = 1 + random.below(ticks_of / bar - first);
      return random.below(8) ? Span{first * bar, length * bar} : Span{random.below(ticks_of), 1 + random.below(ticks_of)};
    };
    for (int k = 0; k < l.gones; k++) gone[k] = span(base_ticks);
    for (int k = 0; k < l.takes; k++) take[k] = span(l.from_ticks);
    l.gone = gone;
    l.take = take;
    l.to = random.below(4) ? random.below(ticks / bar) * bar : random.below(ticks);
    out->clear();
    out->insert(make_note(5, 5, 5, 5));
    const int n = Pattern::laid(l);
    bool good = true;
    uint64_t total = l.to;
    for (int k = 0; k < l.takes; k++) {
      good = good && fits(take[k], l.from_ticks);
      total += take[k].length;
    }
    for (int k = 0; k < l.gones; k++) good = good && fits(gone[k], base_ticks);
    const std::vector<Event> want = plain_lay(l);
    good = good && total <= ticks && want.size() <= static_cast<size_t>(kMaxEvents);
    CHECK_EQ(n >= 0, good);
    CHECK_EQ(out->lay(l), n);
    if (n < 0) {
      CHECK_EQ(out->count(), 1);  // nothing changed
      refused++;
      continue;
    }
    laid++;
    CHECK_EQ(static_cast<size_t>(n), want.size());
    CHECK(same_events(*out, want));
  }
  CHECK(laid > 1000 && refused > 200);
  CHECK_EQ(out->lay(Laying()), -1);
  Laying self;  // never into itself
  self.base = self.from = out.get();
  self.base_ticks = self.from_ticks = self.ticks = 3840;
  CHECK_EQ(out->lay(self), -1);
  // Full
  base->clear();
  for (int i = 0; i < kMaxEvents; i++) base->insert(make_note(static_cast<uint32_t>(i) * 3, 1, 60, 90));
  Span all = {0, 3840};
  Laying full;
  full.base = full.from = base.get();
  full.base_ticks = full.from_ticks = full.ticks = 3840;
  full.take = &all;
  full.takes = 1;
  CHECK_EQ(Pattern::laid(full), -1);
  from->clear();
  from->insert(make_note(10, 1, 60, 90));  // one more than there is room for
  full.from = from.get();
  CHECK_EQ(Pattern::laid(full), -1);
  CHECK_EQ(out->lay(full), -1);
  full.from = base.get();
  full.gone = &all;
  full.gones = 1;
  CHECK_EQ(Pattern::laid(full), kMaxEvents);
}

TEST(pattern_spans_quantise_and_nudge) {
  std::unique_ptr<Pattern> p(new Pattern);
  p->insert(make_note(3840 + 10, 500, 60, 90));       // bar 2, late
  p->insert(make_note(3840 - 30, 500, 61, 90));       // early for bar 2
  p->insert(make_note(100, 500, 62, 90));             // bar 1
  p->insert(make_note(15360 - 20, 500, 63, 90));      // early for bar 1, at the end
  Event knob = {};
  knob.kind = EVENT_CONTROL;
  knob.at = 3840 + 50;
  knob.a = 74;
  p->insert(knob);
  const Span bar2 = {3840, 3840}, bar1 = {0, 3840};
  CHECK_EQ(p->off_step(bar2, 240, 100, 15360), 2);
  CHECK_EQ(p->quantise(bar2, 240, 50, 15360), 2);  // half way
  CHECK(in_order(*p));
  CHECK_EQ(p->at(1).at, 3840 - 15);
  CHECK_EQ(p->at(2).at, 3840 + 5);
  CHECK_EQ(p->at(3).at, 3840 + 50);  // knobs stay
  CHECK_EQ(p->quantise(bar2, 240, 100, 15360), 2);
  CHECK_EQ(p->at(1).at, 3840);
  CHECK_EQ(p->at(2).at, 3840);
  CHECK_EQ(p->at(1).length, 500);
  CHECK_EQ(p->quantise(bar1, 960, 100, 15360), 2);  // the one at the end goes to 0, as it is heard there
  CHECK_EQ(p->at(0).at, 0);
  CHECK_EQ(p->at(1).at, 0);
  CHECK_EQ(p->quantise(bar1, 0, 100, 15360), -1);
  CHECK_EQ(p->quantise(bar1, 240, 0, 15360), -1);
  CHECK_EQ(p->quantise(bar1, 240, 101, 15360), -1);
  CHECK_EQ(p->quantise({15000, 3840}, 240, 100, 15360), -1);
  // Nudged before the start, it comes at the end and is still in the first bar
  CHECK_EQ(p->nudge(bar1, -10, 15360), 2);
  CHECK(in_order(*p));
  CHECK_EQ(p->at(p->count() - 1).at, 15360 - 10);
  CHECK(in_span(15360 - 10, bar1, 15360));
  CHECK_EQ(p->nudge(bar1, 10, 15360), 2);
  CHECK_EQ(p->at(0).at, 0);
  CHECK_EQ(p->at(1).at, 0);
  CHECK_EQ(p->nudge(bar2, 30, 15360), 3);  // with the knob
  CHECK_EQ(p->at(4).at, 3840 + 80);
  CHECK_EQ(p->nudge(bar2, 960, 15360), -1);
  CHECK_EQ(p->nudge(bar2, -960, 15360), -1);
  CHECK_EQ(p->nudge({0, 20000}, 1, 15360), -1);
}

TEST(looper_move_bars) {
  Rig rig;
  Looper &l = rig.looper;
  Pattern &a = rig.pattern(0), &b = rig.pattern(1);
  a.set_bars(4);
  b.set_bars(2);
  for (int bar = 0; bar < 4; bar++) a.insert(make_note(bar * 3840 + 100, 200, 60 + bar, 90));
  a.insert(make_note(2 * 3840 - 20, 100, 70, 90));  // early for bar 3
  b.insert(make_note(3840 + 5, 100, 40, 90));
  const std::vector<Event> a0 = events_of(a), b0 = events_of(b);
  // Within a loop: bar 3 onto bar 1, with what was early for it
  CHECK_EQ(l.move_bars(0, 0, 2, 1, 0, 0, 0, false), 3);  // two come, one goes
  CHECK_EQ(l.undos(), 1);
  CHECK(keys_of(a) == (std::vector<int>{61, 62, 63, 70}));  // the early one is now before the first beat, at the end
  CHECK_EQ(a.at(3).at, 4 * 3840 - 20);
  CHECK(a.count() == 4 && a.at(0).at == 100);
  Looper::Step step;
  CHECK(l.next_undo(step) && step.what == Looper::What::Move && step.track == 0);
  CHECK(l.undo(rig.now, rig));
  CHECK(same_loop(a, a0, 4));
  CHECK(l.redo(rig.now, rig));
  CHECK(keys_of(a) == (std::vector<int>{61, 62, 63, 70}));
  CHECK(l.undo(rig.now, rig));
  // Overlapping itself: bars 1 and 2 one bar later
  CHECK_EQ(l.move_bars(0, 0, 0, 2, 0, 0, 1, false), 5);
  CHECK(keys_of(a) == (std::vector<int>{60, 61, 63}));
  CHECK_EQ(a.at(0).at, 3840 + 100);
  CHECK(l.undo(rig.now, rig));
  // Copied, overlapping: bar 1 stays, bars 2 and 3 are what 1 and 2 were
  CHECK_EQ(l.move_bars(0, 0, 0, 2, 0, 0, 1, true), 5);
  CHECK(keys_of(a) == (std::vector<int>{60, 60, 61, 63}));
  CHECK(l.next_undo(step) && step.what == Looper::What::Copy);
  CHECK(l.undo(rig.now, rig));
  CHECK(same_loop(a, a0, 4));
  // To another loop, in place of what is there, which gets longer: one step for both
  const int undos = l.undos();
  const uint32_t changes = l.past_changes();
  CHECK_EQ(l.move_bars(0, 0, 1, 2, 1, 0, 1, false), 4);
  CHECK_EQ(l.undos(), undos + 1);
  CHECK_EQ(l.past_changes(), changes + 1);  // one step, so a page counts one
  CHECK_EQ(b.bars(), 3);
  CHECK(keys_of(b) == (std::vector<int>{61, 62, 70}));  // the one of bar 2 of b is gone
  CHECK_EQ(b.at(1).at, 2 * 3840 - 20);
  CHECK(keys_of(a) == (std::vector<int>{60, 63}));
  CHECK_EQ(a.bars(), 4);
  CHECK(l.undo(rig.now, rig));
  CHECK(same_loop(a, a0, 4) && same_loop(b, b0, 2));
  CHECK_EQ(l.undos(), undos);
  CHECK(l.redo(rig.now, rig));
  CHECK(keys_of(b) == (std::vector<int>{61, 62, 70}) && keys_of(a) == (std::vector<int>{60, 63}));
  CHECK(l.undo(rig.now, rig));
  // Copied to another loop: the first stays as it is
  CHECK(l.move_bars(0, 0, 3, 1, 1, 0, 0, true) == 1 && same_loop(a, a0, 4));
  CHECK(keys_of(b) == (std::vector<int>{40, 63}));
  CHECK(l.undo(rig.now, rig));
  // Nothing to do, and what cannot be done: nothing changes and there is no step
  const int steps = l.undos();
  CHECK_EQ(l.move_bars(0, 0, 1, 1, 0, 0, 1, false), 0);
  CHECK_EQ(l.move_bars(2, 0, 0, 1, 3, 0, 0, false), 0);  // empty onto empty
  for (const auto &bad : std::vector<std::vector<int>>{{-1, 0, 0, 1, 1, 0, 0}, {0, 16, 0, 1, 1, 0, 0}, {0, 0, -1, 1, 1, 0, 0}, {0, 0, 0, 0, 1, 0, 0},
                                                       {0, 0, 3, 2, 1, 0, 0}, {0, 0, 0, 5, 1, 0, 0}, {0, 0, 0, 1, 12, 0, 0}, {0, 0, 0, 1, 1, -1, 0},
                                                       {0, 0, 0, 1, 1, 0, -1}, {0, 0, 0, 2, 1, 0, 63}, {0, 0, 0, 1, 1, 0, 64}}) {
    CHECK_EQ(l.move_bars(bad[0], bad[1], bad[2], bad[3], bad[4], bad[5], bad[6], false), -1);
  }
  CHECK(same_loop(a, a0, 4) && same_loop(b, b0, 2));
  CHECK_EQ(l.undos(), steps);
  CHECK_EQ(l.move_bars(0, 0, 0, 1, 1, 0, 63, false), 1);  // as far as a loop goes
  CHECK_EQ(b.bars(), 64);
  CHECK(l.undo(rig.now, rig));
  CHECK(same_loop(b, b0, 2));
  // No room where they go
  Pattern &c = rig.pattern(2);
  c.set_bars(2);
  for (int i = 0; i < kMaxEvents; i++) c.insert(make_note(3840 + static_cast<uint32_t>(i), 1, 60, 90));
  CHECK_EQ(l.move_bars(0, 0, 0, 1, 2, 0, 0, false), -1);
  CHECK(same_loop(a, a0, 4) && c.count() == kMaxEvents && l.undos() == steps);
  CHECK_EQ(l.move_bars(0, 0, 0, 1, 2, 0, 1, false), 1 + kMaxEvents);  // in place of all of it there is
  CHECK_EQ(c.count(), 1);
  CHECK(l.undo(rig.now, rig) && c.count() == kMaxEvents);
  {  // A full past: the oldest steps go whole, and one of two loops is never cut in two
    Rig full;
    Pattern &x = full.pattern(0), &y = full.pattern(1);
    x.set_bars(2);
    y.set_bars(2);
    x.insert(make_note(100, 100, 60, 90));
    y.insert(make_note(200, 100, 70, 90));
    std::vector<std::vector<std::vector<Event>>> was;
    const auto both = [&] { return std::vector<std::vector<Event>>{events_of(x), events_of(y)}; };
    for (int i = 0; i < 150; i++) {
      was.push_back(both());
      CHECK(i % 3 ? full.looper.move_bars(i % 2, 0, 0, 1, 1 - i % 2, 0, 1, true) > 0 : full.looper.nudge_bars(0, 0, 0, 2, 1) > 0);
    }
    const int left = full.looper.undos();
    CHECK(left > 50 && left < Looper::kSteps);
    for (int i = 0; i < left; i++) {
      CHECK(full.looper.undo(full.now, full));
      CHECK(same_lists(both(), was[was.size() - 1 - static_cast<size_t>(i)]));
    }
    CHECK(!full.looper.undo(full.now, full));
  }
  // Without a past there is nothing to read what was there from
  std::unique_ptr<LoopRoom> room(new LoopRoom);
  Looper bare(*room);
  room->pattern[0][0].copy_from(a);
  CHECK_EQ(bare.move_bars(0, 0, 0, 1, 0, 0, 1, false), -1);
  CHECK_EQ(bare.resize_bars(0, 0, 0, 1, 2, 1), -1);
}

TEST(looper_bars_while_recording) {
  Rig rig;
  Looper &l = rig.looper;
  for (int t = 0; t < 3; t++) {
    rig.pattern(t).set_bars(2);
    rig.pattern(t).insert(make_note(100, 100, 50 + t, 90));
  }
  const uint64_t zero = rig.now + 50000;
  rig.run_clock(zero);
  rig.until(zero + 100000);
  l.lead_in = 1;
  l.record(0, rig.now, rig, true);  // in its lead-in
  const auto all = [&] { return std::vector<std::vector<Event>>{events_of(rig.pattern(0)), events_of(rig.pattern(1)), events_of(rig.pattern(2))}; };
  const auto before = all();
  const int steps = l.undos();
  const auto refused = [&] {
    return l.move_bars(0, 0, 0, 1, 1, 0, 1, false) == -1 && l.move_bars(1, 0, 0, 1, 0, 0, 1, true) == -1 &&
           l.quantise_bars(0, 0, 0, 1, 240, 100) == -1 && l.nudge_bars(0, 0, 0, 1, 10) == -1 && l.resize_bars(0, 0, 0, 2, 3, 2) == -1;
  };
  CHECK(refused());
  CHECK(same_lists(all(), before));
  CHECK_EQ(l.undos(), steps);
  // Others can, and a retry of the take has the loop as it began
  CHECK_EQ(l.move_bars(1, 0, 0, 1, 2, 0, 1, false), 1);
  const uint64_t begins = static_cast<uint64_t>(l.take_starts(0)) * 2000000 / 3840 + zero;
  rig.until(begins + 100000);
  CHECK(refused());
  key_once(rig, 80);
  rig.wait(300000);
  CHECK(keys_of(rig.pattern(0)).size() == 2);
  CHECK(l.retry(0, rig.now, rig));
  CHECK(keys_of(rig.pattern(0)) == std::vector<int>{50});
  l.stop_recording(0, rig.now);  // in the lead-in again: nothing was recorded
  CHECK(!l.recording(0));
  CHECK(l.undo(rig.now, rig));  // the move, both loops
  CHECK(keys_of(rig.pattern(1)) == std::vector<int>{51} && keys_of(rig.pattern(2)) == std::vector<int>{52});
  CHECK_EQ(rig.pattern(2).at(0).at, 100);
}

TEST(looper_quantise_and_nudge_bars) {
  Rig rig;
  Looper &l = rig.looper;
  Pattern &p = rig.pattern(0);
  p.set_bars(2);
  p.insert(make_note(30, 100, 60, 90));
  p.insert(make_note(3840 + 30, 100, 61, 90));
  CHECK_EQ(l.quantise_bars(0, 0, 1, 1, 240, 100), 1);
  CHECK(p.at(0).at == 30 && p.at(1).at == 3840);
  CHECK_EQ(l.undos(), 1);
  CHECK_EQ(l.quantise_bars(0, 0, 1, 1, 240, 100), 0);  // nothing to do, no step
  CHECK_EQ(l.undos(), 1);
  CHECK_EQ(l.quantise_bars(0, 0, 1, 2, 240, 100), -1);
  CHECK_EQ(l.quantise_bars(0, 0, 0, 1, 240, 0), -1);
  // A run of nudges is one step, as long as nothing else comes between
  CHECK_EQ(l.nudge_bars(0, 0, 0, 1, -10, true), 1);
  for (int i = 0; i < 5; i++) CHECK_EQ(l.nudge_bars(0, 0, 0, 1, -10, true), 1);
  CHECK_EQ(l.undos(), 2);
  CHECK_EQ(p.at(1).at, 2 * 3840 - 30);  // before the start: round the end, and still the first bar
  CHECK_EQ(l.nudge_bars(0, 0, 0, 1, 30, true), 1);
  CHECK_EQ(p.at(0).at, 0);
  CHECK_EQ(l.nudge_bars(0, 0, 0, 1, 1, false), 1);  // another step
  CHECK_EQ(l.undos(), 3);
  // An edit with more and then a nudge with more are two steps
  const Edit e = {true, true, p.at(0), make_note(500, 100, 60, 90)};
  CHECK(l.edit(0, 0, &e, 1, true));
  CHECK_EQ(l.nudge_bars(0, 0, 0, 1, 1, true), 1);
  CHECK_EQ(l.undos(), 5);
  Looper::Step step;
  CHECK(l.next_undo(step) && step.what == Looper::What::Nudge);
  CHECK(l.undo(rig.now, rig) && p.at(0).at == 500);
  CHECK(l.undo(rig.now, rig) && l.undo(rig.now, rig) && p.at(0).at == 0);
  CHECK(l.undo(rig.now, rig) && p.at(0).at == 30);
  CHECK_EQ(l.nudge_bars(0, 0, 0, 1, 0), 0);
  CHECK_EQ(l.nudge_bars(0, 0, 0, 1, 960), -1);
  CHECK_EQ(l.nudge_bars(0, 0, 0, 1, -960), -1);
  CHECK_EQ(l.nudge_bars(0, 0, 2, 1, 10), -1);
  CHECK_EQ(l.nudge_bars(0, 0, 1, 1, 10), 1);  // bar 2
  CHECK_EQ(p.at(1).at, 3850);
}

TEST(looper_resize_bars) {
  Rig rig;
  Looper &l = rig.looper;
  Pattern &p = rig.pattern(0);
  p.set_bars(2);
  p.insert(make_note(100, 100, 60, 90));          // A
  p.insert(make_note(3840 + 100, 100, 61, 90));   // B
  p.insert(make_note(2 * 3840 - 20, 100, 59, 90));  // early for A, at the end
  // Longer, as a clip that repeats: A B, then A B A, then A B A B
  CHECK_EQ(l.resize_bars(0, 0, 0, 2, 3, 2), 1);
  CHECK_EQ(p.bars(), 3);
  CHECK(keys_of(p) == (std::vector<int>{59, 59, 60, 60, 61}));  // before A on both of its beats
  CHECK_EQ(p.at(2).at, 2 * 3840 - 20);
  CHECK_EQ(p.at(4).at, 3 * 3840 - 20);
  CHECK_EQ(l.resize_bars(0, 0, 0, 3, 4, 2), 1);
  CHECK(keys_of(p) == (std::vector<int>{59, 59, 60, 60, 61, 61}));
  CHECK_EQ(p.bars(), 4);
  CHECK_EQ(l.undos(), 2);
  // Shorter at the end: the loop with it, and what is early for A stays before A
  CHECK_EQ(l.resize_bars(0, 0, 0, 4, 1, 2), 3);
  CHECK_EQ(p.bars(), 1);
  CHECK(keys_of(p) == (std::vector<int>{59, 60}));
  CHECK_EQ(p.at(1).at, 3840 - 20);
  CHECK(l.undo(rig.now, rig) && p.bars() == 4 && p.count() == 6);
  // Not at the end: the bars behind it are emptied and the loop stays as long
  CHECK_EQ(l.resize_bars(0, 0, 0, 2, 1, 1), 1);  // B. What is early for the third bar is of that one
  CHECK_EQ(p.bars(), 4);
  CHECK(keys_of(p) == (std::vector<int>{59, 59, 60, 60, 61}));
  CHECK(l.undo(rig.now, rig));
  CHECK_EQ(l.resize_bars(0, 0, 1, 1, 2, 1), 1);  // B over the A behind it
  CHECK(keys_of(p) == (std::vector<int>{59, 60, 61, 61, 61}));  // and what was early for it
  CHECK_EQ(p.bars(), 4);
  // Beyond the end of a loop that it reaches into
  CHECK(l.undo(rig.now, rig) && l.undo(rig.now, rig) && l.undo(rig.now, rig));
  CHECK_EQ(p.bars(), 2);
  CHECK_EQ(l.resize_bars(0, 0, 1, 1, 3, 1), 2);
  CHECK_EQ(p.bars(), 4);
  CHECK(keys_of(p) == (std::vector<int>{59, 60, 61, 61, 61}));
  // What cannot be
  const int steps = l.undos();
  for (const auto &bad : std::vector<std::vector<int>>{{-1, 1, 2, 1}, {0, 0, 2, 1}, {0, 5, 6, 1}, {0, 2, 3, 0}, {0, 2, 3, 3}, {0, 2, 0, 1}, {0, 2, 65, 1}, {60, 1, 5, 1}}) {
    CHECK_EQ(l.resize_bars(0, 0, bad[0], bad[1], bad[2], bad[3]), -1);
  }
  CHECK_EQ(l.resize_bars(0, 0, 0, 2, 2, 1), 0);
  CHECK_EQ(l.undos(), steps);
  CHECK_EQ(l.resize_bars(0, 0, 0, 4, 64, 4), 60);  // as far as a loop goes
  CHECK_EQ(p.count(), 5 + 15 * 5);
  // Not at the end, but longer than the loop
  Rig other;
  Pattern &q = other.pattern(0);
  q.set_bars(2);
  q.insert(make_note(100, 100, 60, 90));
  q.insert(make_note(3840 + 100, 100, 61, 90));
  CHECK_EQ(other.looper.resize_bars(0, 0, 0, 1, 3, 1), 2);
  CHECK_EQ(q.bars(), 3);
  CHECK(keys_of(q) == (std::vector<int>{60, 60, 60}));
  CHECK_EQ(p.bars(), 64);
}

// All the edits of bars at random, against plain copies of three loops: undo and redo bring back
// exactly what was, one step at a time
TEST(looper_bars_undo) {
  test::Random random(4242);
  Rig rig;
  Looper &l = rig.looper;
  for (int t = 0; t < 3; t++) random_pattern(rig.pattern(t), random, 60, 2 + t, (2 + t) * 3840);
  const auto all = [&] {
    std::vector<std::vector<Event>> v;
    for (int t = 0; t < 3; t++) {
      v.push_back(events_of(rig.pattern(t)));
      v.back().push_back(make_note(0, 1, rig.pattern(t).bars(), 1));  // and the length
    }
    return v;
  };
  std::vector<std::vector<std::vector<Event>>> was = {all()};
  size_t at = 0;
  int changed = 0;
  for (int i = 0; i < 3000; i++) {
    const int t = static_cast<int>(random.below(3)), bars = rig.pattern(t).bars();
    const int from = static_cast<int>(random.below(static_cast<uint32_t>(bars))), n = 1 + static_cast<int>(random.below(static_cast<uint32_t>(bars - from)));
    int done = -2;
    const uint32_t kind = random.below(8);
    switch (kind) {
      case 0: case 1: {
        const int to_track = static_cast<int>(random.below(3));
        done = l.move_bars(t, 0, from, n, to_track, 0, static_cast<int>(random.below(static_cast<uint32_t>(std::min(rig.pattern(to_track).bars() + 1, 10)))), random.below(2));
        break;
      }
      case 2: done = l.quantise_bars(t, 0, from, n, 120 + 120 * random.below(4), random.below(2) ? 100 : 50); break;
      case 3: done = l.nudge_bars(t, 0, from, n, static_cast<int>(random.below(61)) - 30); break;
      case 4: {
        const int to = 1 + static_cast<int>(random.below(static_cast<uint32_t>(std::min(n + 3, 12))));
        done = l.resize_bars(t, 0, from, n, to, 1 + static_cast<int>(random.below(static_cast<uint32_t>(n))));
        break;
      }
      case 5: case 6:
        if (l.undo(rig.now, rig)) at--;
        else CHECK_EQ(at, 0);
        break;
      default:
        if (l.redo(rig.now, rig)) at++;
        else CHECK_EQ(at + 1, was.size());
        break;
    }
    const auto now = all();
    if (done >= 0 && l.undos() == static_cast<int>(at) + 1) {  // a new step
      was.resize(at + 1);
      was.push_back(now);
      at++;
      changed++;
    }
    CHECK(done != 0 || l.undos() == static_cast<int>(at));  // nothing to do is no step
    for (int k = 0; k < 3; k++) CHECK(in_order(rig.pattern(k)));
    CHECK(same_lists(now, was[at]));
    CHECK_EQ(l.undos(), static_cast<int>(at));
    if (at > 60) {  // inside the past: a step of two loops has two of its LoopStore::kPast copies
      while (l.undos() > 0) CHECK(l.undo(rig.now, rig));
      was.erase(was.begin() + 1, was.end());
      at = 0;
      CHECK(same_lists(all(), was[0]));
      l.forget_past();
      for (int t = 0; t < 3; t++) random_pattern(rig.pattern(t), random, 60, 2 + t, (2 + t) * 3840);
      was[0] = all();
    }
  }
  CHECK(changed > 1000);
}
