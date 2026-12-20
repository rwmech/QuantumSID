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
    rig.run_clock(rig.now + 50000);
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
    rig.looper.start = seed % 2 ? Looper::Start::CountIn : Looper::Start::FirstKey;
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
        case 8: l.undo(t); break;
        case 9: l.redo(t); break;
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
          Looper::Edit e[3] = {};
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
    CHECK_EQ(zero, rig.now + 50000 + 2000000);  // one bar of 2 s ahead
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
      rig.looper.start = seed % 2 ? Looper::Start::CountIn : Looper::Start::FirstKey;
      rig.run_clock(rig.now + 50000);
      rig.wait(1000000);
      for (int i = 0; i < 3000; i++) {
        const int who = i < 2 ? i : static_cast<int>(random.below(2));
        const int what = i < 2 ? 0 : i < 10 ? 50 : static_cast<int>(random.below(100));
        const int key = 60 + static_cast<int>(random.below(6)), value = 1 + static_cast<int>(random.below(127));
        const uint64_t at = rig.now - random.below(9000);
        rig.hands = who ? 7 : 2;
        if (r == 2 || r == who) {
          if (what == 0) rig.looper.record(rig.hands, rig.now, rig);
          else if (what == 1) rig.looper.undo(rig.hands);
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
  // A moment before the line it is the next bar, and the note comes before it
  rig.looper.record(5, rig.now, rig);
  rig.until(key + 7990000);
  rig.hands = 5;
  rig.press(62, 90, key + 7990000);
  rig.until(key + 8100000);
  rig.let_go(62, key + 8050000);
  rig.until(key + 8200000);
  CHECK_EQ(rig.looper.part(5).origin(), 4 * 3840);
  CHECK_EQ(rig.looper.pattern(5, 0).at(0).at, 2 * 3840 - 20);
}

TEST(looper_open_length) {
  // Ended a little after a bar line, and well before one. `beats` after the start
  struct { double beats; int bars; bool at_once; } cases[] = {{8.3, 2, true}, {8.9, 2, true}, {9.2, 3, false}, {7.6, 2, false}, {0.5, 1, false}, {3.9, 1, false}};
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
    if (c.at_once) {
      CHECK_EQ(rig.count_on(0), 0);  // that time is over
      rig.until(zero + 4000000 * static_cast<uint64_t>(c.bars) + 100000);
      CHECK_EQ(rig.count_on(0), 1);
    } else {
      CHECK_EQ(rig.count_on(0), 1);
      CHECK_EQ(rig.sent[0].clock, zero + 2000000 * static_cast<uint64_t>(c.bars));
    }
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
      Looper::Edit e = {};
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
      oldest = std::max(oldest, at > LoopStore::kPast ? at - LoopStore::kPast : 0);
    } else if (what == 4) {
      Looper::Edit e[2] = {};  // one that cannot be done leaves everything as it was
      e[0].puts = e[1].takes = true;
      e[0].in = random_event(random, 3840);
      e[1].out = make_note(5000, 1, 1, 1);
      CHECK(!rig.looper.edit(2, 0, e, 2));
      if (copy().size() > 0 && rig.looper.pattern(2, 0).count(copy()[0]) == 1) {
        e[0].takes = true;  // one event cannot be taken twice
        e[0].out = e[1].out = copy()[0];
        CHECK(!rig.looper.edit(2, 0, e, 2));
      }
    } else if (what % 2) {
      CHECK_EQ(rig.looper.undo(2), at > oldest);
      at -= at > oldest;
    } else {
      CHECK_EQ(rig.looper.redo(2), at + 1 < all.size());
      at += at + 1 < all.size();
    }
    CHECK(equal(copy(), all[at]));
    CHECK_EQ(rig.looper.undos(2), at - oldest);
    CHECK_EQ(rig.looper.redos(2), all.size() - 1 - at);
  }
  CHECK(oldest > 0);
  // The past of one track is none of the others' business
  CHECK(!rig.looper.undo(3));
  Looper::Edit e = {};
  e.puts = true;
  e.in = make_note(0, 1, 1, 1);
  const auto before = copy();
  CHECK(rig.looper.edit(3, 0, &e, 1));
  CHECK(rig.looper.undo(3));
  CHECK(equal(copy(), before));
  CHECK(rig.looper.pattern(3, 0).empty());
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
    CHECK(rig.looper.undo(0));
    CHECK_EQ(rig.looper.pattern(0, 0).count(), left);
  }
  CHECK(!rig.looper.undo(0));
  CHECK_EQ(rig.looper.pattern(0, 0).bars(), 1);
  for (int i = 0; i < 4; i++) CHECK(rig.looper.redo(0));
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
  CHECK(rig.looper.undo(0));
  CHECK_EQ(rig.looper.pattern(0, 0).count(), 8);
  tap(71);
  CHECK_EQ(rig.looper.pattern(0, 0).count(), 9);
  CHECK(rig.looper.undo(0));
  CHECK_EQ(rig.looper.pattern(0, 0).count(), 8);
  // Clear can be taken back too, and it ends the recording
  rig.looper.clear(0, 0, rig.now, rig);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Empty);
  CHECK(!rig.looper.recording(0));
  CHECK(rig.looper.undo(0));
  CHECK_EQ(rig.looper.pattern(0, 0).count(), 8);
  CHECK(rig.looper.state(0, rig.now) == Looper::State::Stopped);
}
