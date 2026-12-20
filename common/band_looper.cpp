/*
 * File: band_looper.cpp
 * Description: Plays and records patterns, see band_looper.h
 * Status: complete for loops. Scenes and songs are not in here
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "band_looper.h"

#include <algorithm>

namespace band {

namespace {

constexpr uint8_t kPedal = 64;
constexpr int64_t kFar = INT64_MAX;

int64_t floor_div(int64_t a, int64_t b) { return a / b - (a % b < 0); }
int64_t floor_mod(int64_t a, int64_t b) { return a % b + (a % b < 0 ? b : 0); }

bool starts_note(const uint8_t msg[3]) { return (msg[0] & 0xF0) == 0x90 && msg[2] != 0; }
bool ends_note(const uint8_t msg[3]) {
  return (msg[0] & 0xF0) == 0x80 || ((msg[0] & 0xF0) == 0x90 && msg[2] == 0);
}

}  // namespace

// One track --------------------------------------------------------------------------

void Part::play(const Pattern *pattern, int64_t at) {
  next_ = pattern;
  change_ = pattern ? Change::Play : Change::Stop;
  change_at_ = at;
}

void Part::stop(int64_t at) {
  change_ = Change::Stop;
  change_at_ = at;
}

void Part::drop() {
  pattern_ = next_ = nullptr;
  change_ = Change::None;
}

void Part::stop_now(uint64_t now, Out &out) {
  silence(now, out);
  drop();
}

void Part::silent(bool on, uint64_t now, Out &out) {
  if (on && !silent_) silence(now, out);
  silent_ = on;
  wakes_ = false;
}

void Part::wake(int64_t at) {
  wakes_ = silent_;
  wake_at_ = at;
}

void Part::silence(uint64_t now, Out &out) { rest(now, out); }

// Times never go back within a track. If the clock gets faster while notes are on their way
// with a time of their own, the end of one could otherwise be due before its start.
void Part::hand_out(uint8_t status, uint8_t a, uint8_t b, uint64_t when, Out &out) {
  sent_until_ = std::max(sent_until_, when);
  const uint8_t msg[3] = {static_cast<uint8_t>(status | (channel & 15)), a, b};
  out.send(msg, sent_until_);
}

void Part::rest(uint64_t when, Out &out) {
  while (sounding_) end(0, when, out);
  if (pedal_) hand_out(0xB0, kPedal, 0, when, out);
  if (bent_) hand_out(0xE0, 0, 64, when, out);
  pedal_ = bent_ = false;
}

void Part::end(int i, uint64_t when, Out &out) {
  hand_out(0x80, note_[i].key, 0, when, out);
  sounding_--;
  for (; i < sounding_; i++) note_[i] = note_[i + 1];  // the oldest stays first
}

int Part::first_end() const {
  int first = -1;
  for (int i = 0; i < sounding_; i++) {
    if (first < 0 || note_[i].end < note_[first].end) first = i;
  }
  return first;
}

void Part::start(const BarClock &clock, const Event &e, int64_t tick, Out &out) {
  const uint64_t when = time_of(clock, tick);
  uint8_t msg[3];
  message_of(e, msg);
  if (e.kind == EVENT_NOTE) {
    for (int i = 0; i < sounding_; i++) {
      if (note_[i].key == e.a) {
        end(i, when, out);
        break;
      }
    }
    const int most = voices && voices < kSounding ? voices : kSounding;
    while (sounding_ >= most) end(0, when, out);
    note_[sounding_++] = {tick, tick + static_cast<int64_t>(e.length), static_cast<uint8_t>(e.a)};
  } else if (e.kind == EVENT_CONTROL && e.a == kPedal) {
    pedal_ = e.b != 0;
  } else if (e.kind == EVENT_BEND) {
    bent_ = e.a != 0 || e.b != 64;
  }
  hand_out(msg[0], msg[1], msg[2], when, out);
}

int64_t Part::horizon(const BarClock &clock, uint64_t now) const {
  return clock.ticks_at(now + static_cast<uint64_t>(int64_t{lead} + early)) + 1;
}

uint64_t Part::time_of(const BarClock &clock, int64_t tick) const {
  const int64_t at = static_cast<int64_t>(clock.clock_at(tick)) - early;
  return at > 0 ? static_cast<uint64_t>(at) : 0;
}

// All that is due in [done_, until), in the order of time. An end comes before a start.
void Part::window(const BarClock &clock, int64_t until, Out &out) {
  if (done_ >= until) return;
  int count = 0, i = 0;
  int64_t round = origin_, length = 0;
  if (pattern_ && !silent_) {
    length = pattern_->bars() * clock.ticks_in_bar();
    count = pattern_->lower(static_cast<uint32_t>(length));
    if (done_ > origin_) {
      round += (done_ - origin_) / length * length;
      i = pattern_->lower(static_cast<uint32_t>(done_ - round));
    }
  }
  for (;;) {
    if (count && i >= count) {
      round += length;
      i = 0;
    }
    const int64_t starts = count ? round + static_cast<int64_t>(pattern_->at(i).at) : kFar;
    const int e = first_end();
    if (e >= 0 && note_[e].end <= starts && note_[e].end < until) {
      end(e, time_of(clock, note_[e].end), out);
      continue;
    }
    if (starts >= until) break;
    start(clock, pattern_->at(i), starts, out);
    i++;
  }
  done_ = until;
}

void Part::run(const BarClock &clock, uint64_t now, Out &out) {
  if (!clock.running()) return;
  sent_until_ = std::min(sent_until_, now + kMostLead);
  const int64_t until = horizon(clock, now);
  if (until - done_ > kJump || done_ - until > kJump) {
    silence(now, out);
    done_ = until;
    jumps_++;
  }
  for (;;) {
    const int64_t change = change_ != Change::None ? change_at_ : kFar;
    const int64_t waking = wakes_ ? wake_at_ : kFar;
    const int64_t at = std::min(change, waking);
    if (at >= until) break;
    window(clock, at, out);
    if (waking == at) {
      silent_ = wakes_ = false;
      continue;
    }
    rest(time_of(clock, at), out);
    pattern_ = change_ == Change::Play ? next_ : nullptr;
    origin_ = change_at_;
    next_ = nullptr;
    change_ = Change::None;
  }
  window(clock, until, out);
}

uint64_t Part::next(const BarClock &clock, uint64_t latest) const {
  if (!clock.running()) return latest;
  int64_t tick = change_ != Change::None ? change_at_ : kFar;
  if (wakes_) tick = std::min(tick, wake_at_);
  const int e = first_end();
  if (e >= 0) tick = std::min(tick, note_[e].end);
  if (pattern_ && !silent_) {
    const int64_t length = pattern_->bars() * clock.ticks_in_bar();
    const int count = pattern_->lower(static_cast<uint32_t>(length));
    if (count) {
      int64_t round = origin_;
      if (done_ > origin_) round += (done_ - origin_) / length * length;
      int i = done_ > round ? pattern_->lower(static_cast<uint32_t>(done_ - round)) : 0;
      if (i >= count) {
        round += length;
        i = 0;
      }
      tick = std::min(tick, round + static_cast<int64_t>(pattern_->at(i).at));
    }
  }
  if (tick == kFar) return latest;
  const int64_t at = static_cast<int64_t>(clock.clock_at(tick)) - lead - early;
  return std::min(latest, at > 0 ? static_cast<uint64_t>(at) : 0);
}

// The clock -------------------------------------------------------------------------------

void Looper::beat(const Beat &beat, uint64_t now, Host &host) {
  const bool was = clock_.running();
  const int64_t before = clock_.ticks_at(now);
  const auto put_down = [&] {
    for (int i = 0; i < kTracks; i++) {
      if (recording(i)) finish(i, before);
      settle(i, true);
    }
    silence(now, host);
  };
  if (was && !beat.running) put_down();
  if (!was && !beat.running) {
    clock_.take(beat);
    return;
  }
  BarClock after = clock_;
  after.take(beat);
  int64_t tick = after.ticks_at(now);
  const bool again = was && ((tick < 0 && before >= 0) || tick < before - kTicks);
  if (again) put_down();
  clock_.take(beat);
  if (!beat.running || (was && !again)) return;
  // It starts, or we come in later: every loop is where it would be if it ran since beat 0
  if (tick >= 0 && tick < kTicks) tick = 0;
  for (Track &t : track_) {
    const Pattern *const p = t.part.coming() ? t.part.coming() : t.part.changes() ? nullptr : t.part.pattern();
    t.part.drop();
    t.part.set_tick(tick);
    if (p) t.part.play(p, 0);
  }
}

void Looper::tick(uint64_t now, Host &host) {
  if (!clock_.running()) return;
  const int64_t tick = clock_.ticks_at(now), bar = clock_.ticks_in_bar();
  for (int i = 0; i < kTracks; i++) {
    Take &take = store_.take[i];
    if (take.on && !take.armed) {
      Pattern &p = mine(i, track_[i].slot);
      if (take.open) {
        // It always ends behind what is played next, so it does not start over
        const int64_t far = clock_.ticks_at(now + Part::kMostEarly + Part::kMostLead) - take.origin;
        const int64_t bars = floor_div(far, bar) + 1;
        if (bars > p.bars()) {
          p.set_bars(static_cast<int>(std::min<int64_t>(bars, kMaxPatternBars)));
          change(i, track_[i].slot);
        }
        if (bars > kMaxPatternBars) take.open = false;
      }
      if (!take.open && !take.over && tick >= take.origin + ticks(p)) take.over = true;
      if (tick >= take.until) finish(i, take.until);
    }
    settle(i, false);
  }
  for (int i = 0; i < kTracks; i++) {
    Wire wire(host, i);
    track_[i].part.run(clock_, now, wire);
  }
}

uint64_t Looper::next(uint64_t now) const {
  uint64_t at = now + 10000;
  for (const Track &t : track_) at = t.part.next(clock_, at);
  return std::max(at, now);
}

int64_t Looper::next_bar(uint64_t now) const {
  int64_t tick = clock_.ticks_at(now);
  for (const Track &t : track_) tick = std::max(tick, t.part.tick());
  const int64_t bar = clock_.ticks_in_bar();
  return -floor_div(-tick, bar) * bar;
}

// Recording ---------------------------------------------------------------------------------

// `over`: what is there goes on
void Looper::begin(int track, int64_t origin, bool over) {
  Track &t = track_[track];
  Take &take = store_.take[track];
  Pattern &p = mine(track, t.slot);
  take.origin = origin;
  take.from = origin - kTicks / 2;
  take.over = over;
  if (!over && !take.open && !stay) take.until = origin + ticks(p);
  t.part.play(&p, origin);
}

void Looper::record(int track, uint64_t now, Host &host) {
  if (!valid(track)) return;
  if (recording(track)) {
    stop_recording(track, now);
    return;
  }
  settle(track, true);
  Track &t = track_[track];
  Take &take = store_.take[track];
  Pattern &p = mine(track, t.slot);
  const bool over = !p.empty();
  take = Take();
  take.on = true;
  take.over = over;
  take.open = !over && new_bars == 0;
  std::fill(take.moved, take.moved + Take::kMoving, Take::kNever);
  if (!over) {
    p.set_bars(new_bars ? new_bars : 1);
    change(track, t.slot);
  }
  if (t.taken) take_over(track, false, now, host);
  if (clock_.running()) {
    const int64_t tick = clock_.ticks_at(now), bar = clock_.ticks_in_bar();
    if (over && t.part.playing() && !t.part.changes()) {
      take.origin = t.part.origin();
      take.from = tick;
    } else if (start == Start::FirstKey) {
      take.armed = true;
    } else {
      int64_t at = next_bar(now);
      if (at - tick < kTicks) at += bar;  // too soon to get ready
      begin(track, at + std::max(count_in - 1, 0) * bar, over);
    }
  } else if (start == Start::FirstKey) {
    take.armed = true;
  } else {
    begin(track, 0, over);
    const Beat &b = clock_.last();
    const uint64_t in = uint64_t{count_in} * b.beats_in_bar * 6000000000ULL / b.tempo;
    host.run_clock(now + 50000 + in);
  }
}

void Looper::call_off(int track) {
  Take &take = store_.take[track];
  take.on = take.armed = take.open = false;
  for (Finger &f : take.finger) f.used = false;
  take.fingers = 0;
}

void Looper::stop_recording(int track, uint64_t now) {
  if (!valid(track) || !recording(track)) return;
  Take &take = store_.take[track];
  const int64_t tick = clock_.ticks_at(now);
  if (take.armed || !clock_.running() || tick < take.from) {
    if (!take.armed) track_[track].part.cancel();
    call_off(track);
  } else if (take.open) {
    close(track, tick);
  } else {
    finish(track, tick);
  }
}

void Looper::end_recording(int track, uint64_t now) {
  stop_recording(track, now);
  if (recording(track)) finish(track, clock_.ticks_at(now));
}

// The end of a loop without a set length: the nearest bar line that the player can have meant
void Looper::close(int track, int64_t tick) {
  Track &t = track_[track];
  Take &take = store_.take[track];
  Pattern &p = mine(track, t.slot);
  const int64_t bar = clock_.ticks_in_bar();
  const int64_t played = std::max<int64_t>(tick - take.origin, 0);
  const int64_t bars = played / bar;
  take.open = false;
  change(track, t.slot);
  if (bars >= 1 && played % bar * 4 < bar) {  // a little late. It has started over already
    p.set_bars(static_cast<int>(bars));
    t.part.set_tick(std::min(t.part.tick(), tick));  // nothing of that has been played yet
    finish(track, tick);
  } else {
    p.set_bars(static_cast<int>(bars + 1));
    take.until = take.origin + (bars + 1) * bar;
  }
}

void Looper::finish(int track, int64_t at) {
  Take &take = store_.take[track];
  const auto add = [&](uint8_t status, uint8_t a, uint8_t b) {
    const uint8_t msg[3] = {status, a, b};
    Finger &f = new_finger(track);
    f.ready = true;
    f.start = f.end = at - 1;
    make_event(msg, 0, f.event);
  };
  for (Finger &f : take.finger) {
    if (!f.used || f.ready) continue;
    f.end = std::max(at, f.start + 1);
    f.ready = true;
  }
  if (take.pedal_down) add(0xB0, kPedal, 0);
  if (take.bent) add(0xE0, 0, 64);
  take.pedal_down = take.bent = false;
  take.on = take.armed = take.open = false;
}

Looper::Finger &Looper::new_finger(int track) {
  Take &take = store_.take[track];
  if (take.fingers == Take::kFingers) settle(track, true);
  for (Finger &f : take.finger) {
    if (f.used) continue;
    f.used = true;
    take.fingers++;
    return f;
  }
  take.lost = true;  // 64 keys are down
  return take.finger[0];
}

void Looper::key(int track, const uint8_t msg[3], uint64_t at, Host &host) {
  if (!valid(track) || !recording(track)) return;
  Take &take = store_.take[track];
  at -= static_cast<uint64_t>(int64_t{heard_late});
  const bool starts = starts_note(msg);
  if (take.armed) {
    if (!starts) return;
    take.armed = false;
    if (!clock_.running()) {
      begin(track, 0, take.over);
      host.run_clock(at);
    } else {
      // The bar it is in, or the next one if that is about to begin
      const int64_t bar = clock_.ticks_in_bar();
      begin(track, floor_div(clock_.ticks_at(at) + kTicks / 2, bar) * bar, take.over);
    }
  }
  if (!clock_.running()) return;
  const int64_t tick = clock_.ticks_at(at);
  if (starts || ends_note(msg)) {
    for (Finger &f : take.finger) {
      if (f.used && !f.ready && f.event.a == msg[1]) {
        f.end = std::max(tick, f.start + 1);
        f.ready = true;
      }
    }
  }
  Event e;
  if (starts) {
    e = make_note(0, 1, msg[1], msg[2]);
  } else if (!make_event(msg, 0, e) || (e.kind == EVENT_CONTROL && e.a >= 120)) {
    settle(track, false);
    return;
  }
  if (tick < take.from) return;
  if (e.kind == EVENT_CONTROL && e.a == kPedal) take.pedal_down = e.b != 0;
  if (e.kind == EVENT_BEND) take.bent = e.a != 0 || e.b != 64;
  Finger &f = new_finger(track);
  f.ready = !starts;
  f.start = f.end = tick;
  f.event = e;
  settle(track, false);
}

// What is ready goes in once the track has played past its time, or it would be heard again
// right behind the key. `all`: whatever the track plays.
void Looper::settle(int track, bool all) {
  Take &take = store_.take[track];
  while (take.fingers) {
    Finger *first = nullptr;
    for (Finger &f : take.finger) {
      if (f.used && f.ready && (!first || f.start < first->start)) first = &f;
    }
    if (!first) return;
    // Before the start of a loop whose length is not known, nobody can say where that is
    if (take.open && first->start < take.origin && !all) return;
    if (!all && clock_.running() && first->start >= track_[track].part.tick()) return;
    put(track, *first);
    first->used = false;
    take.fingers--;
  }
}

void Looper::put(int track, const Finger &f) {
  const int slot = track_[track].slot;
  Take &take = store_.take[track];
  Pattern &p = mine(track, slot);
  const int64_t length = ticks(p);
  const int64_t round = std::max<int64_t>(floor_div(f.start - take.origin, length), 0);
  if (round > take.kept_round) {
    keep(track, slot);
    take.kept_round = round;
  }
  const uint32_t at = static_cast<uint32_t>(floor_mod(f.start - take.origin, length));
  if (f.event.kind == EVENT_NOTE) {
    Event e = f.event;
    e.at = at & 0x1FFFFF;
    e.length = static_cast<uint32_t>(std::min(f.end - f.start, length)) & 0x1FFFFF;
    e.column = static_cast<unsigned>(p.free_column(e, static_cast<uint32_t>(length))) & 7;
    if (p.insert(e) < 0) take.lost = true;
  } else {
    put_control(track, f, at, length);
  }
  change(track, slot);
}

// While a knob moves, what it did here before goes. Steps closer than 1/96 of a beat become one.
void Looper::put_control(int track, const Finger &f, uint32_t at, int64_t length) {
  constexpr int64_t kFine = 10;
  Take &take = store_.take[track];
  Pattern &p = mine(track, track_[track].slot);
  Event e = f.event;
  e.at = at & 0x1FFFFF;
  const int id = e.kind == EVENT_CONTROL ? static_cast<int>(e.a) : e.kind == EVENT_BEND ? 128 : e.kind == EVENT_PRESSURE ? 129 : -1;
  const bool pedal = e.kind == EVENT_CONTROL && e.a >= 64 && e.a <= 69;
  if (id >= 0 && !pedal) {
    const int64_t last = take.moved[id], since = last == Take::kNever ? kTicks : f.start - last;
    if (since >= 0 && since < kTicks) {
      const uint32_t from = static_cast<uint32_t>(floor_mod(last - take.origin, length));
      if (since < kFine) {
        for (int i = p.lower(from + 1) - 1; i >= 0 && p.at(i).at == from; i--) {
          if (same_control(p.at(i), e)) {
            p.set_value(i, e.a, e.b);
            return;
          }
        }
      }
      for (int i = p.count() - 1; i >= 0; i--) {
        const uint32_t there = static_cast<uint32_t>(p.at(i).at);
        const bool between = from <= at ? there > from && there <= at : there > from || there <= at;
        if (between && same_control(p.at(i), e)) p.remove(i);
      }
    }
    take.moved[id] = f.start;
  }
  if (p.insert(e) < 0) take.lost = true;
}

// Playing -------------------------------------------------------------------------------------

void Looper::play(int track, int slot, uint64_t now) {
  if (!valid(track, slot)) return;
  end_recording(track, now);
  settle(track, true);
  Track &t = track_[track];
  const int64_t at = clock_.running() ? next_bar(now) : 0;
  t.slot = static_cast<uint8_t>(slot);
  t.part.play(&mine(track, slot), at);
  if (t.taken) {
    t.taken = false;
    if (audible(track)) t.part.wake(at);
  }
}

void Looper::stop(int track, uint64_t now) {
  if (!valid(track)) return;
  end_recording(track, now);
  Part &p = track_[track].part;
  if (!clock_.running() || !p.playing()) {
    p.drop();  // nothing of it sounds
  } else {
    p.stop(next_bar(now));
  }
}

void Looper::stop_at_once(int track, uint64_t now, Host &host) {
  if (!valid(track)) return;
  end_recording(track, now);
  Wire wire(host, track);
  track_[track].part.stop_now(now, wire);
}

bool Looper::audible(int track) const {
  bool any = false;
  for (const Track &t : track_) any = any || t.solo;
  return !track_[track].mute && (!any || track_[track].solo);
}

void Looper::refresh(uint64_t now, Host &host) {
  for (int i = 0; i < kTracks; i++) {
    Track &t = track_[i];
    const bool silent = !audible(i) || t.taken;
    if (silent == t.part.is_silent() && !(silent && t.part.wakes())) continue;
    if (!silent && t.part.wakes()) continue;  // on the bar line
    Wire wire(host, i);
    t.part.silent(silent, now, wire);
  }
}

void Looper::take_over(int track, bool on, uint64_t now, Host &host) {
  if (!valid(track) || track_[track].taken == on) return;
  Track &t = track_[track];
  t.taken = on;
  if (!on && clock_.running() && audible(track)) t.part.wake(next_bar(now));
  refresh(now, host);
}

void Looper::mute(int track, bool on, uint64_t now, Host &host) {
  if (!valid(track)) return;
  track_[track].mute = on;
  refresh(now, host);
}

void Looper::solo(int track, bool on, uint64_t now, Host &host) {
  if (!valid(track)) return;
  track_[track].solo = on;
  refresh(now, host);
}

void Looper::set(int track, const Settings &s, uint64_t now, Host &host) {
  if (!valid(track)) return;
  Part &p = track_[track].part;
  Wire wire(host, track);
  p.silence(now, wire);
  p.channel = s.channel & 15;
  p.voices = s.voices;
  p.early = std::clamp(s.early, -Part::kMostEarly, Part::kMostEarly);
  p.lead = std::clamp<int32_t>(s.lead, 0, Part::kMostLead);
}

Looper::Settings Looper::settings(int track) const {
  const Part &p = track_[track].part;
  Settings s;
  s.channel = p.channel;
  s.voices = p.voices;
  s.early = p.early;
  s.lead = p.lead;
  return s;
}

void Looper::silence(uint64_t now, Host &host) {
  for (int i = 0; i < kTracks; i++) {
    Wire wire(host, i);
    track_[i].part.silence(now, wire);
  }
}

Looper::State Looper::state(int track, uint64_t now) const {
  const Track &t = track_[track];
  if (recording(track)) {
    const Take &take = store_.take[track];
    if (take.armed || !clock_.running() || clock_.ticks_at(now) < take.origin) return State::Armed;
    return take.over ? State::Over : State::Recording;
  }
  if (store_.pattern[track][t.slot].empty()) return State::Empty;
  if (!t.part.playing() && !t.part.coming()) return State::Stopped;
  if (t.taken) return State::Taken;
  return clock_.running() && t.part.playing() ? State::Playing : State::Waiting;
}

int64_t Looper::ticks_of(int track, int slot) const { return ticks(store_.pattern[track][slot]); }

// Editing ----------------------------------------------------------------------------------------

bool Looper::edit(int track, int slot, const Edit *list, int count) {
  if (!valid(track, slot) || count < 1 || count > kMostEdits) return false;
  Pattern &p = mine(track, slot);
  // First see that all of it can be done, so that a refusal costs no step of the past
  int events = p.count();
  for (int i = 0; i < count; i++) {
    if (list[i].puts) {
      if (!is_good(list[i].in) || static_cast<int64_t>(list[i].in.at) >= ticks(p)) return false;
      events++;
    }
    if (list[i].takes) {
      int like = 1;
      for (int k = 0; k < i; k++) like += list[k].takes && same(list[k].out, list[i].out);
      if (p.count(list[i].out) < like) return false;
      events--;
    }
  }
  if (events > kMaxEvents) return false;
  keep(track, slot);
  for (int i = 0; i < count; i++) {
    if (list[i].takes) p.remove(list[i].out);
  }
  for (int i = 0; i < count; i++) {
    if (list[i].puts) p.insert(list[i].in);
  }
  change(track, slot);
  return true;
}

int Looper::quantise(int track, int slot, uint32_t step) {
  if (!valid(track, slot) || step == 0) return -1;
  Pattern &p = mine(track, slot);
  const uint32_t length = static_cast<uint32_t>(ticks(p));
  if (p.off_step(step, length) == 0) return 0;
  keep(track, slot);
  change(track, slot);
  return p.quantise(step, length);
}

int Looper::transpose(int track, int slot, int by) {
  if (!valid(track, slot) || by < -127 || by > 127) return -1;
  Pattern &p = mine(track, slot);
  if (by == 0 || p.empty()) return 0;
  for (int i = 0; i < p.count(); i++) {
    const int key = static_cast<int>(p.at(i).a) + by;
    if (p.at(i).kind == EVENT_NOTE && (key < 0 || key > 127)) return -1;
  }
  keep(track, slot);
  change(track, slot);
  return p.transpose(by);
}

bool Looper::set_length(int track, int slot, int bars) {
  if (!valid(track, slot) || bars < 1 || bars > kMaxPatternBars) return false;
  if (recording(track) && slot == track_[track].slot && !store_.take[track].over) return false;
  Pattern &p = mine(track, slot);
  if (bars == p.bars()) return true;
  keep(track, slot);
  change(track, slot);
  if (bars > p.bars()) {
    p.set_bars(bars);
  } else {
    p.cut(bars, static_cast<uint32_t>(bars * clock_.ticks_in_bar()));
  }
  return true;
}

bool Looper::twice(int track, int slot) {
  if (!valid(track, slot)) return false;
  if (recording(track) && slot == track_[track].slot && !store_.take[track].over) return false;
  Pattern &p = mine(track, slot);
  const uint32_t length = static_cast<uint32_t>(ticks(p));
  if (p.bars() * 2 > kMaxPatternBars || p.lower(length) * 2 > kMaxEvents) return false;
  keep(track, slot);
  change(track, slot);
  return p.repeat(length) >= 0;
}

int Looper::copy_bars(int track, int slot, int from, int to, int bars) {
  if (!valid(track, slot) || bars < 1) return -1;
  Pattern &p = mine(track, slot);
  if (from < 0 || to < 0 || bars > p.bars() || from > p.bars() - bars || to > p.bars() - bars ||
      (from < to + bars && to < from + bars)) {
    return -1;
  }
  const uint32_t bar = static_cast<uint32_t>(clock_.ticks_in_bar());
  const auto at = [&](int b) { return static_cast<uint32_t>(b) * bar; };
  const int take = p.lower(at(from + bars)) - p.lower(at(from));
  const int gone = p.lower(at(to + bars)) - p.lower(at(to));
  if (p.count() - gone + take > kMaxEvents) return -1;
  keep(track, slot);
  change(track, slot);
  return p.copy(at(from), at(to), at(bars));
}

void Looper::clear(int track, int slot, uint64_t now, Host &host) {
  if (!valid(track, slot)) return;
  if (slot == track_[track].slot) {
    call_off(track);
    Wire wire(host, track);
    track_[track].part.stop_now(now, wire);
  }
  Pattern &p = mine(track, slot);
  if (p.empty()) return;
  keep(track, slot);
  p.clear();
  change(track, slot);
}

// The past --------------------------------------------------------------------------------------

// The change of this track that undo or redo has to take next, or -1
int Looper::find_past(int track, bool undone) const {
  int best = -1;
  for (int i = 0; i < LoopStore::kPast; i++) {
    const Past &p = past_[i];
    if (!p.used || p.undone != undone || p.track != track) continue;
    if (best < 0 || (p.order > past_[best].order) != undone) best = i;
  }
  return best;
}

int Looper::count_past(int track, bool undone) const {
  return static_cast<int>(std::count_if(past_, past_ + LoopStore::kPast, [&](const Past &p) {
    return p.used && p.undone == undone && p.track == track;
  }));
}

int Looper::undos(int track) const { return count_past(track, false); }
int Looper::redos(int track) const { return count_past(track, true); }

void Looper::keep(int track, int slot) {
  if (!valid(track, slot)) return;
  int place = -1;
  for (int i = 0; i < LoopStore::kPast; i++) {
    Past &p = past_[i];
    if (p.used && p.undone && p.track == track) p.used = false;  // another future begins
    if (!p.used) {
      place = i;
    } else if (place < 0 || (past_[place].used && p.order < past_[place].order)) {
      place = i;
    }
  }
  store_.past[place].copy_from(mine(track, slot));
  Past &p = past_[place];
  p.used = true;
  p.undone = false;
  p.track = static_cast<uint8_t>(track);
  p.slot = static_cast<uint8_t>(slot);
  p.order = ++order_;
}

void Looper::forget_past() {
  for (Past &p : past_) p.used = false;
}

bool Looper::step(int track, bool forward) {
  if (!valid(track)) return false;
  // What was played so far goes along, and the next note begins another step
  Take &take = store_.take[track];
  settle(track, true);
  for (Finger &f : take.finger) f.used = false;
  take.fingers = 0;
  take.kept_round = Take::kNever;
  const int i = find_past(track, forward);
  if (i < 0) return false;
  Past &p = past_[i];
  const int bars = mine(track, p.slot).bars();
  mine(track, p.slot).swap(store_.past[i]);
  if (take.on && p.slot == track_[track].slot && !take.over) {
    mine(track, p.slot).set_bars(bars);  // it is still being recorded
  }
  p.undone = !forward;
  change(track, p.slot);
  return true;
}

}  // namespace band
