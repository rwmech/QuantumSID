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

#include <string.h>

#include <algorithm>

#include "band_renew.h"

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
  change_at_ = cue_origin_ = at;
  rings_ = false;
}

void Part::cue(const Pattern *pattern, int64_t at, int64_t origin) {
  play(pattern, at);
  cue_origin_ = origin;
  rings_ = true;
}

void Part::put_back(const Later &l, int64_t earliest) {
  change_ = Change::None;
  if (!l.any) return;
  const int64_t at = std::max(l.at, earliest);
  if (l.pattern) play(l.pattern, at); else stop(at);
}

void Part::stop(int64_t at) {
  change_ = Change::Stop;
  change_at_ = at;
  rings_ = false;
}

void Part::drop() {
  pattern_ = next_ = nullptr;
  change_ = Change::None;
  if (wakes_) silent_ = wakes_ = false;  // the tick it waited for may never come
  set_tick(done_);
}

void Part::set_tick(int64_t tick, int64_t late) {
  done_ = tick;
  lately_ = Lately();
  lately_.late = late;
}

void Part::go_back(int64_t tick) {
  if (tick >= done_) return;
  set_tick(tick, done_);
  lately_.skips = true;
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

void Part::silence(uint64_t now, Out &out) {
  sent_until_ = std::min(sent_until_, now + kMostLead);  // the shared time can have gone back
  rest(now, out);
}

// Times never go back within a track. If the clock gets faster while notes are on their way
// with a time of their own, the end of one could otherwise be due before its start.
void Part::hand_out(uint8_t status, uint8_t a, uint8_t b, uint64_t when, Out &out) {
  sent_until_ = std::max(sent_until_, when);
  const uint8_t msg[3] = {static_cast<uint8_t>(status | (channel & 15)), a, b};
  messages_++;
  out.send(msg, sent_until_);
}

void Part::rest(uint64_t when, Out &out) {
  while (sounding_) end(0, when, out);
  if (pedal_) hand_out(0xB0, kPedal, 0, when, out);
  if (bent_) hand_out(0xE0, 0, 64, when, out);
  pedal_ = bent_ = false;
}

void Part::carry_on(uint64_t when, Out &out) {
  bool pedal = false, bend = false;
  for (int i = 0; next_ && change_at_ == cue_origin_ && i < next_->count() && next_->at(i).at == 0; i++) {
    const Event &e = next_->at(i);
    pedal = pedal || (e.kind == EVENT_CONTROL && e.a == kPedal);
    bend = bend || e.kind == EVENT_BEND;
  }
  if (pedal_ && !pedal) {
    hand_out(0xB0, kPedal, 0, when, out);
    pedal_ = false;
  }
  if (bent_ && !bend) {
    hand_out(0xE0, 0, 64, when, out);
    bent_ = false;
  }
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

bool Part::holds(uint8_t key) const {
  for (int i = 0; i < sounding_; i++) {
    if (note_[i].key == key) return true;
  }
  return false;
}

bool Part::just_heard(int key, int64_t tick) const {
  const auto soon = [&](int64_t after) { return tick >= after && tick - after < kSoon; };
  if (lately_.edited == INT64_MIN || !soon(lately_.edited)) return false;
  return std::any_of(lately_.heard, lately_.heard + Lately::kHeard, [&](const Note &n) {
    return n.end && n.key == key && n.start < lately_.edited && soon(n.start);
  });
}

void Part::start(const BarClock &clock, const Event &e, int64_t tick, Out &out) {
  if (e.kind == EVENT_NOTE && just_heard(static_cast<int>(e.a), tick)) return;
  const uint64_t when = time_of(clock, tick);
  uint8_t msg[3];
  message_of(e, msg);
  if (e.kind == EVENT_NOTE) {
    // Catching up, it starts only now. The end moves with it, so that it keeps its length
    const int64_t delay = tick < lately_.late && when < now_ ? clock.ticks_at(now_ + static_cast<uint64_t>(int64_t{early})) - tick : 0;
    if (lately_.skips && delay >= kTicks / 4) return;
    for (int i = 0; i < sounding_; i++) {
      if (note_[i].key == e.a) {
        end(i, when, out);
        break;
      }
    }
    const int most = voices && voices < kSounding ? voices : kSounding;
    while (sounding_ >= most) end(0, when, out);
    note_[sounding_++] = {tick, tick + static_cast<int64_t>(e.length) + std::max<int64_t>(delay, 0), static_cast<uint8_t>(e.a)};
    lately_.heard[lately_.next++ % Lately::kHeard] = {tick, 1, static_cast<uint8_t>(e.a)};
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
// False if it was too much for one go. Then done_ says how far it came.
bool Part::window(const BarClock &clock, int64_t until, Out &out) {
  if (done_ >= until) return true;
  int count = 0, i = 0, notes = 0, values = 0;
  int64_t last = done_;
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
    const bool ends = e >= 0 && note_[e].end <= starts;
    const int64_t tick = ends ? note_[e].end : starts;
    if (tick >= until) break;
    if (tick > last) {
      if (messages_ >= kMostMessages) {
        done_ = tick;
        return false;
      }
      last = tick;
      notes = values = 0;
    }
    if (ends) {
      end(e, time_of(clock, tick), out);
      continue;
    }
    const Event &event = pattern_->at(i++);
    // A pedal that is down always comes up, whatever else is on that tick
    const bool lifts = pedal_ && event.kind == EVENT_CONTROL && event.a == kPedal && event.b == 0;
    if (event.kind == EVENT_NOTE ? notes++ < kMostNotes : values++ < kMostValues || lifts) start(clock, event, tick, out);
  }
  done_ = until;
  return true;
}

void Part::run(const BarClock &clock, uint64_t now, Out &out) {
  if (!clock.running()) return;
  sent_until_ = std::min(sent_until_, now + kMostLead);
  messages_ = 0;
  now_ = now;
  const int64_t until = horizon(clock, now);
  if (until - done_ > kJump || done_ - until > kJump) {
    silence(now, out);
    set_tick(until);
    jumps_++;
  }
  for (;;) {
    const int64_t change = change_ != Change::None ? change_at_ : kFar;
    const int64_t waking = wakes_ ? wake_at_ : kFar;
    const int64_t at = std::min(change, waking);
    if (at >= until) break;
    if (!window(clock, at, out)) return;
    if (waking == at) {
      silent_ = wakes_ = false;
      continue;
    }
    // A pattern that is cut off in the middle leaves nothing behind
    const bool whole = !pattern_ || floor_mod(at - origin_, pattern_->bars() * clock.ticks_in_bar()) == 0;
    if (rings_ && whole) carry_on(time_of(clock, at), out); else rest(time_of(clock, at), out);
    pattern_ = change_ == Change::Play ? next_ : nullptr;
    origin_ = change_ == Change::Play ? cue_origin_ : at;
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
  const uint64_t last = std::max(now, seen_);  // the shared time itself can go back
  const int64_t before = clock_.ticks_at(last);
  seen_ = now;
  const auto put_down = [&] {
    for (int i = 0; i < kTracks; i++) {
      end_recording(i, last);  // as with the key: an open loop gets its length, a lead-in is called off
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
  // It starts, or we come in later: every loop is where it would be if it ran since beat 0.
  // So after a stop all of them begin at their own start, together
  if (tick >= 0 && tick < kTicks) tick = 0;
  for (Track &t : track_) {
    const Pattern *const coming = t.part.coming();
    const Pattern *const p = coming ? coming : t.part.changes() ? nullptr : t.part.pattern();
    t.part.drop();
    t.part.set_tick(tick, t.part.horizon(clock_, now));
    if (p) t.part.play(p, 0);
    t.cued = false;
    t.aim = song_ != nullptr;
  }
  song_first_ = song_start_;
  song_opens_ = 0;
  song_from_ = -song_bar_ * clock_.ticks_in_bar();
  song_new_ = true;
}

void Looper::tick(uint64_t now, Host &host) {
  if (!clock_.running()) return;
  seen_ = now;
  const int64_t tick = clock_.ticks_at(now), bar = clock_.ticks_in_bar();
  for (int i = 0; i < kTracks; i++) {
    Take &take = store_.take[i];
    if (take.on && !take.armed) {
      if (!take.kept && tick >= take.starts) keep_before(i);
      Pattern &p = mine(i, track_[i].slot);
      if (take.open) {
        // It always ends behind what is played next, so it does not start over
        const int64_t far = clock_.ticks_at(now + Part::kMostEarly + Part::kMostLead) - take.origin;
        const int64_t bars = floor_div(far, bar) + 1;
        if (bars > p.bars()) {
          p.set_bars(static_cast<int>(std::min<int64_t>(bars, kMaxPatternBars)));
          change(i, track_[i].slot);
        }
        if (bars > kMaxPatternBars) {  // that is as long as it gets
          take.open = false;
          if (!stay) take.until = take.origin + ticks(p);
        }
      }
      if (!take.open && !take.over && tick >= take.origin + ticks(p)) take.over = true;
      if (tick >= take.until) finish(i, take.until);
    }
    settle(i, false);
  }
  arrange(now);
  for (int i = 0; i < kTracks; i++) {
    Track &t = track_[i];
    Wire wire(host, i);
    t.part.run(clock_, now, wire);
    if (!t.cued || t.part.changes()) continue;
    t.cued = false;
    if (t.part.pattern()) t.slot = static_cast<uint8_t>(t.part.pattern() - store_.pattern[i]);
  }
}

uint64_t Looper::next(uint64_t now) const {
  uint64_t at = now + 10000;
  for (const Track &t : track_) at = t.part.next(clock_, at);
  return std::max(at, now);
}

int64_t Looper::next_bar(int track, uint64_t now) const {
  const int64_t tick = std::max(clock_.ticks_at(now), track_[real(track)].part.tick());
  const int64_t bar = clock_.ticks_in_bar();
  return -floor_div(-tick, bar) * bar;
}

// Recording ---------------------------------------------------------------------------------

// `over`: what is there goes on
void Looper::begin(int track, int64_t origin, bool over) {
  Track &t = track_[track];
  Take &take = store_.take[track];
  Pattern &p = mine(track, t.slot);
  take.origin = take.starts = take.began = origin;
  take.from = origin - kTicks / 2;
  take.over = over;
  if (!over && !take.open && !stay) take.until = origin + ticks(p);
  take.before = t.part.later();
  t.part.play(&p, origin);
}

void Looper::record(int track, uint64_t now, Host &host, bool lead) {
  if (!valid(track)) return;
  if (recording(track)) {
    stop_recording(track, now);
    return;
  }
  settle(track, true);
  uncue(track);
  Track &t = track_[track];
  Take &take = store_.take[track];
  Pattern &p = mine(track, t.slot);
  const bool over = !p.empty();
  renew(take);
  take.on = true;
  take.over = over;
  take.fresh = !over;
  take.open = !over && new_bars == 0;
  take.bars = over ? 0 : new_bars;
  take.first_order = take.asked_order = order_;
  std::fill(take.moved, take.moved + Take::kMoving, Take::kNever);
  if (!over) {
    p.set_bars(new_bars ? new_bars : 1);
    change(track, t.slot);
  }
  if (t.taken) take_over(track, false, now, host);
  const uint8_t bars = lead ? std::clamp<uint8_t>(lead_in, 1, kMostLeadIn) : 0;
  take.lead = bars;
  const bool along = over && t.part.playing() && !t.part.changes();  // over a loop that plays
  if (clock_.running()) {
    const int64_t tick = clock_.ticks_at(now), bar = clock_.ticks_in_bar();
    if (lead) {
      const int64_t at = next_bar(track, now) + bars * bar;
      if (along) {
        take.origin = t.part.origin();
        take.from = at - kTicks / 2;
        take.starts = take.began = at;
      } else {
        begin(track, at, over);
      }
    } else if (along) {
      take.origin = t.part.origin();
      take.from = take.starts = tick;
      take.began = floor_div(tick, bar) * bar;
    } else if (start == Start::FirstKey) {
      take.armed = true;
    } else {
      int64_t at = next_bar(track, now);
      if (at - tick < kTicks) at += bar;  // too soon to get ready
      begin(track, at, over);
    }
  } else if (!lead && start == Start::FirstKey) {
    take.armed = true;
  } else {
    take.lead = lead ? bars : 1;  // one bar to get ready is a lead-in too
    begin(track, 0, over);
    const Beat &b = clock_.last();
    const uint64_t in = uint64_t{take.lead} * b.beats_in_bar * 6000000000ULL / b.tempo;
    host.run_clock(now + kGetReadyUs + in);
  }
}

// The loop as it is when the take begins, for a retry: after the lead-in, and with what was
// changed or taken back in it. The steps of the past after this one are those of the take
void Looper::keep_before(int track) {
  Take &take = store_.take[track];
  if (!before_ || !take.on || take.armed || take.kept) return;
  const int slot = track_[track].slot;
  before_[track].copy_from(mine(track, slot));
  take.kept = true;
  take.kept_slot = static_cast<uint8_t>(slot);
  take.first_order = order_;
}

bool Looper::retry(int track, uint64_t now, Host &host) {
  (void)host;
  if (!valid(track) || !recording(track) || !clock_.running() || !before_) return false;
  Take &take = store_.take[track];
  const int64_t tick = clock_.ticks_at(now), bar = clock_.ticks_in_bar();
  if (take.armed || tick < take.starts) return false;  // nothing is recorded yet
  keep_before(track);  // if no tick() came since it began
  Track &t = track_[track];
  const int slot = t.slot;
  Pattern &p = mine(track, slot);
  // The loop as it was when the take began was kept for this. The past is no help: during a long
  // take its oldest steps go, those of the take first among them, and a later copy has some of it.
  // The steps of the take go, as it is thrown away
  mine(track, take.kept_slot).copy_from(before_[track]);
  const auto its = [&](const Past &q) { return q.used && !q.head && q.track == track && q.slot == slot && q.order > take.first_order; };
  for (Past &q : past_) q.used = q.used && !its(q);
  past_changes_++;
  // A new loop was empty when the take began, unless it was changed or taken back in the lead-in,
  // and that stays. Its length is the one it starts with again
  if (take.fresh) p.set_bars(take.bars ? take.bars : 1);
  moved(track, slot);
  // The same bar of the loop, as soon as there is time for the lead-in, or for a beat without one
  const int64_t length = take.fresh && !take.bars ? bar : std::max<int64_t>(ticks(p), bar);
  const int64_t earliest = take.lead ? next_bar(track, now) + take.lead * bar : tick + kTicks;
  const int64_t at = take.began - floor_div(take.began - earliest, length) * length;
  // Only what the next try needs of the old one. A whole Take is 3.2 KB, too much for the stack
  const struct {
    bool fresh;
    uint8_t bars, lead;
    uint32_t first_order, asked_order;
    Part::Later before;
  } was = {take.fresh, take.bars, take.lead, take.first_order, take.asked_order, take.before};
  const bool fresh = was.fresh;
  renew(take);  // and what was played and is not in the loop yet goes with it
  take.on = true;
  take.over = !fresh;
  take.fresh = fresh;
  take.open = fresh && !was.bars;
  take.bars = was.bars;
  take.lead = was.lead;
  take.first_order = was.first_order;  // kept is false: the next try keeps the loop when it begins
  take.asked_order = was.asked_order;
  std::fill(take.moved, take.moved + Take::kMoving, Take::kNever);
  if (!fresh && t.part.playing() && !t.part.changes()) {
    take.origin = t.part.origin();
    take.from = at - kTicks / 2;
    take.starts = take.began = at;
  } else {
    begin(track, at, !fresh);
    take.before = was.before;  // what the track was about to do before the first try
  }
  return true;
}

void Looper::call_off(int track) {
  Take &take = store_.take[track];
  take.on = take.armed = take.open = false;
  throw_away(track, -1);
}

void Looper::throw_away(int track, int slot) {
  Take &take = store_.take[track];
  for (Finger &f : take.finger) {
    if (!f.used || (slot >= 0 && f.slot != slot)) continue;
    f.used = false;
    take.fingers--;
  }
  drop_unused_steps(track);
}

void Looper::stop_recording(int track, uint64_t now) {
  if (!valid(track) || !recording(track)) return;
  Take &take = store_.take[track];
  const int64_t tick = clock_.ticks_at(now);
  if (take.armed || !clock_.running() || tick < take.from) {
    if (!take.armed) track_[track].part.put_back(take.before, next_bar(track, now));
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
  const bool late = played >= bar && played % bar * 4 < bar;
  const int64_t bars = played / bar + !late, end = take.origin + bars * bar;
  if (late) {
    // It has started over already. What was played since is the next round and not in here
    settle(track, true);
    for (Finger &f : take.finger) {
      if (!f.used || f.start < end) continue;
      f.used = false;
      take.fingers--;
    }
    drop_unused_steps(track);
    p.cut(static_cast<int>(bars), static_cast<uint32_t>(bars * bar));
    take.pedal_down = take.bent = false;  // as they are at the end that it has now
    for (int i = 0; i < p.count(); i++) {
      const Event &e = p.at(i);
      if (e.kind == EVENT_CONTROL && e.a == kPedal) take.pedal_down = e.b != 0;
      if (e.kind == EVENT_BEND) take.bent = e.a != 0 || e.b != 64;
    }
    finish(track, end);
  } else {
    p.set_bars(static_cast<int>(bars));
    take.until = end;
  }
  take.open = false;
  change(track, t.slot);
  // The track may have run past that end, with nothing to play there. Late is better than never
  t.part.go_back(end);
}

void Looper::finish(int track, int64_t at) {
  Take &take = store_.take[track];
  const auto add = [&](uint8_t status, uint8_t a, uint8_t b) {
    const uint8_t msg[3] = {status, a, b};
    Finger &f = new_finger(track);
    f.ready = true;
    f.start = f.end = at - 1;
    make_event(msg, 0, f.event);
    f.slot = track_[track].slot;
    f.order = step_of(track, f.start);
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
  if (tick >= take.until) {  // played after the end, and tick() has not seen that yet
    finish(track, take.until);
    return;
  }
  if (!take.kept && tick >= take.from) keep_before(track);  // before a key of the take is in it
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
  f.slot = track_[track].slot;
  f.order = step_of(track, tick);
  settle(track, false);
}

// What is ready goes in once the track has played past its time, or it would be heard again
// right behind the key. `all`: whatever the track plays.
void Looper::settle(int track, bool all, uint32_t order) {
  Take &take = store_.take[track];
  while (take.fingers) {
    Finger *first = nullptr;
    for (Finger &f : take.finger) {
      if (f.used && f.ready && (!order || f.order == order) && (!first || f.start < first->start)) first = &f;
    }
    if (!first) return;
    const int64_t at = take.fresh ? std::max(first->start, take.origin) : first->start;  // as put() does
    if (!all && clock_.running() && at >= track_[track].part.tick()) return;
    put(track, *first);
    first->used = false;
    take.fingers--;
  }
}

// Each round of the loop is a step of the past. It begins when the first key of it is played, not
// when that key goes in, so that the steps of all tracks and of the song stand in the order in which
// things were done
uint32_t Looper::step_of(int track, int64_t start) {
  const int slot = track_[track].slot;
  Take &take = store_.take[track];
  const int64_t round = std::max<int64_t>(floor_div(start - take.origin, ticks(mine(track, slot))), 0);
  if (round > take.kept_round) {
    const int place = keep_copy(track, slot, What::Take, false);
    if (place >= 0) {
      past_[place].unused = true;
      unused_changes_++;
    }
    take.kept_round = round;
    take.kept_order = order_;
  }
  return take.kept_order;
}

// What was played has been thrown away before it went in, so there is nothing to take back
void Looper::drop_unused_steps(int track) {
  const Take &take = store_.take[track];
  for (Past &p : past_) {
    if (!p.used || !p.unused || p.track != track) continue;
    const auto its = [&](const Finger &f) { return f.used && f.order == p.order; };
    if (std::any_of(take.finger, take.finger + Take::kFingers, its)) continue;
    p.used = false;
    past_changes_++;
    unused_changes_++;
    if (take.kept_order == p.order) store_.take[track].kept_round = Take::kNever;
  }
}

// Into the loop, and into each copy of it that belongs to a newer step. Those were made while this
// one was still waiting or held down, and are the loop as it was, or will be again, after it
void Looper::put(int track, const Finger &f) {
  const int slot = f.slot;
  for (int i = 0; i < copies_n_; i++) {
    Past &p = past_[i];
    if (!p.used || p.head || p.what == What::Slot || p.track != track || p.slot != slot) continue;
    if (p.order == f.order) p.unused = false;
    if (p.order > f.order) put_into(copies_[i], track, f, false);
  }
  if (!put_into(mine(track, slot), track, f, true)) store_.take[track].lost = true;
  change(track, slot);
}

// own: the loop itself, not a copy. False if it is full
bool Looper::put_into(Pattern &p, int track, const Finger &finger, bool own) {
  const Take &take = store_.take[track];
  Finger f = finger;
  if (take.fresh && f.start < take.origin) {  // a little early for the first beat, not at the very end
    f.start = take.origin;
    f.end = std::max(f.end, f.start + 1);
  }
  const int64_t length = ticks(p);
  const uint32_t at = static_cast<uint32_t>(floor_mod(f.start - take.origin, length));
  if (f.event.kind != EVENT_NOTE) return put_control(p, track, f, at, length, own);
  Event e = f.event;
  e.at = at & 0x1FFFFF;
  e.length = static_cast<uint32_t>(std::min(f.end - f.start, length)) & 0x1FFFFF;
  e.column = static_cast<unsigned>(p.free_column(e, static_cast<uint32_t>(length))) & 7;
  return p.insert(e) >= 0;
}

// While a knob moves, what it did here before goes. Steps closer than 1/96 of a beat become one.
bool Looper::put_control(Pattern &p, int track, const Finger &f, uint32_t at, int64_t length, bool own) {
  constexpr int64_t kFine = 10;
  Take &take = store_.take[track];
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
            return true;
          }
        }
      }
      for (int i = p.count() - 1; i >= 0; i--) {
        const uint32_t there = static_cast<uint32_t>(p.at(i).at);
        const bool between = from <= at ? there > from && there <= at : there > from || there <= at;
        if (between && same_control(p.at(i), e)) p.remove(i);
      }
    }
    if (own) take.moved[id] = f.start;
  }
  return p.insert(e) >= 0;
}

// Playing -------------------------------------------------------------------------------------

void Looper::play(int track, int slot, uint64_t now) {
  if (!valid(track, slot)) return;
  end_recording(track, now);
  settle(track, true);
  Track &t = track_[track];
  const int64_t at = clock_.running() ? next_bar(track, now) : 0;
  t.slot = static_cast<uint8_t>(slot);
  t.cued = false;
  t.part.play(&mine(track, slot), at);
  if (t.taken) {
    t.taken = false;
    if (audible(track)) t.part.wake(at);
  }
}

void Looper::stop(int track, uint64_t now) {
  if (!valid(track)) return;
  end_recording(track, now);
  uncue(track);
  Part &p = track_[track].part;
  if (!clock_.running() || (!p.playing() && !p.sounding())) {
    p.drop();
  } else {
    p.stop(next_bar(track, now));
  }
}

void Looper::stop_at_once(int track, uint64_t now, Host &host) {
  if (!valid(track)) return;
  end_recording(track, now);
  uncue(track);
  Wire wire(host, track);
  track_[track].part.stop_now(now, wire);
  settle(track, true);  // nothing plays that it could be heard twice in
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
  if (!on && clock_.running() && audible(track)) t.part.wake(next_bar(track, now));
  refresh(now, host);
}

void Looper::mute(int track, bool on, uint64_t now, Host &host) {
  if (!valid(track)) return;
  if (track_[track].mute != on) keep_song(What::Mute, track);
  track_[track].mute = on;
  refresh(now, host);
}

void Looper::solo(int track, bool on, uint64_t now, Host &host) {
  if (!valid(track)) return;
  if (track_[track].solo != on) keep_song(What::Solo, track);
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
  const Part &p = part(track);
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
  if (!valid(track)) return State::Empty;
  const Track &t = track_[track];
  if (recording(track)) {
    const Take &take = store_.take[track];
    if (take.armed || !clock_.running() || clock_.ticks_at(now) < take.starts) return State::Armed;
    return take.over ? State::Over : State::Recording;
  }
  if (store_.pattern[track][t.slot].empty()) return State::Empty;
  if (!t.part.playing() && !t.part.coming()) return State::Stopped;
  if (t.taken) return State::Taken;
  return clock_.running() && t.part.playing() ? State::Playing : State::Waiting;
}

int64_t Looper::ticks_of(int track, int slot) const { return ticks(pattern(track, slot)); }

// A song -------------------------------------------------------------------------------------------

void Looper::uncue(int track) {
  Track &t = track_[track];
  if (t.cued) t.part.put_back(Part::Later(), 0);
  t.cued = false;
}

void Looper::arrange(uint64_t now) {
  if (!song_) return;
  const int64_t bar = clock_.ticks_in_bar();
  bool over = (!song_->repeat || song_first_ >= song_->entries) && clock_.ticks_at(now) >= song_opens_;
  for (int i = 0; i < kTracks; i++) {
    Track &t = track_[i];
    if (recording(i) || (t.part.changes() && !t.aim)) {
      over = false;
      continue;
    }
    const int64_t done = t.part.tick() - song_from_;  // what is at that tick is still to come
    Cue c;
    int64_t earliest = song_opens_;
    if (t.aim) {
      t.aim = false;
      c = cue_at(*song_, song_first_, i, std::max(floor_div(done, bar), first_bar()));
      earliest = std::max(earliest, t.part.tick());  // what is on its way is cut off there
    }
    if (c.entry < 0) c = cue_after(*song_, song_first_, i, std::max(-floor_div(-done, bar), first_bar()) - 1);
    if (c.entry < 0) continue;
    over = false;
    const int64_t origin = song_from_ + c.bar * bar, at = std::max(origin, earliest);
    if (c.entry == song_->entries) {
      t.part.stop(at);
    } else {
      t.part.cue(c.slot < kSlots ? &mine(i, c.slot) : nullptr, at, origin);
    }
    t.cued = true;
  }
  if (over) song_ = nullptr;
}

void Looper::play_song(const Song *song, int entry, uint64_t now, int bar) {
  if (!song || entry < 0 || entry >= song->entries || bar < 0 || bar >= song->order[entry].bars) return;
  leave_song();
  song_ = song;
  song_start_ = song_first_ = entry;
  song_bar_ = bar;
  song_opens_ = 0;
  for (int i = 0; i < kTracks; i++) {
    end_recording(i, now);
    track_[i].aim = true;
    if (clock_.running()) song_opens_ = std::max(song_opens_, next_bar(i, now));  // the same for all
  }
  song_from_ = song_opens_ - bar * clock_.ticks_in_bar();
  song_new_ = true;
}

void Looper::leave_song() {
  song_ = nullptr;
  for (int i = 0; i < kTracks; i++) {
    uncue(i);
    track_[i].aim = false;
  }
}

void Looper::stop_song(uint64_t now) {
  if (!song_) return;
  leave_song();
  for (int i = 0; i < kTracks; i++) stop(i, now);
}

Looper::Place Looper::song_place(uint64_t now) const {
  Place p;
  if (!song_ || !clock_.running() || clock_.ticks_at(now) < song_opens_) return p;
  const int64_t bar = clock_.ticks_in_bar();
  int64_t began = 0;
  p.entry = entry_at(*song_, song_first_, floor_div(clock_.ticks_at(now) - song_from_, bar), began);
  p.began = song_from_ + began * bar;
  return p;
}

// What the song says for the tick up to which that track has been sent
int Looper::song_wants(int track) const {
  if (track_[track].part.tick() < song_opens_) return kAny;
  const Cue c = cue_at(*song_, song_first_, track, floor_div(track_[track].part.tick() - song_from_, clock_.ticks_in_bar()));
  return c.entry < 0 ? kAny : c.slot < kSlots ? c.slot : kSilent;
}

Looper::Was Looper::song_was(uint64_t now) const {
  Was w;
  if (!song_) return w;
  w.place = song_place(now);
  if (w.place.entry >= 0) w.ends = w.place.began + song_->order[w.place.entry].bars * clock_.ticks_in_bar();
  for (int i = 0; i < kTracks; i++) w.wants[i] = static_cast<int8_t>(song_wants(i));
  return w;
}

// Where an entry of before is now. If it is gone, the next one behind it that is still there
int Looper::entry_now(const Moved &moved, int entry) const {
  for (int i = entry; i >= 0 && i < std::min(moved.count, kMostEntries); i++) {
    if (moved.to[i] < song_->entries) return moved.to[i];
  }
  return song_->repeat ? 0 : song_->entries;
}

void Looper::song_changed(const Was &was, const Moved &moved, uint64_t now) {
  if (!song_) return;
  if (song_->entries == 0) {
    leave_song();
    for (int i = 0; i < kTracks; i++) {
      if (!recording(i)) stop(i, now);
    }
    return;
  }
  // The bar counts as long as that entry is there and has it
  const auto stays = [&](int entry, int64_t at) {
    return at > 0 && entry >= 0 && entry < std::min(moved.count, kMostEntries) && moved.to[entry] < song_->entries &&
           at < song_->order[moved.to[entry]].bars;
  };
  if (!stays(song_start_, song_bar_)) song_bar_ = 0;
  song_start_ = std::min<int>(entry_now(moved, song_start_), song_->entries - 1);
  const int64_t bar = clock_.ticks_in_bar(), tick = clock_.ticks_at(now);
  const int playing = was.place.entry;
  if (!clock_.running()) return;  // it begins with song_start_, see beat()
  const bool begins = playing < 0 && tick < song_opens_;
  if (begins) {  // it is still to
    if (!stays(song_first_, first_bar())) song_from_ = song_opens_;
    song_first_ = entry_now(moved, song_first_);
  } else if (playing < 0) {  // it is over, only a take goes on
    song_first_ = song_->entries;
    song_from_ = floor_div(tick, bar) * bar;
  } else {
    const bool there = playing < moved.count && playing < kMostEntries && moved.to[playing] < song_->entries;
    int64_t next = 0;  // the bar line that all tracks can still take
    for (int i = 0; i < kTracks; i++) next = std::max(next, next_bar(i, now));
    song_first_ = entry_now(moved, playing);
    song_from_ = next;
    if (there) {
      const int64_t ends = was.place.began + song_->order[song_first_].bars * bar;
      if (ends >= was.ends || ends >= next) {
        song_from_ = was.place.began;
      } else if (++song_first_ == song_->entries && song_->repeat) {
        song_first_ = 0;
      }
    }
  }
  song_new_ = song_new_ && begins;
  song_opens_ = std::max(song_opens_, song_from_);
  for (int i = 0; i < kTracks; i++) {
    Track &t = track_[i];
    const bool theirs = t.part.changes() && !t.cued && !t.aim;  // somebody has the track
    uncue(i);
    if (recording(i)) t.aim = false;
    if (recording(i) || theirs || t.aim) continue;
    if (t.part.tick() <= song_opens_) {
      // Unless the entry only says that it goes on, and that is what plays
      const Cue c = cue_at(*song_, song_first_, i, first_bar());
      t.aim = song_new_ || c.bar >= 0 || t.part.pattern() != (c.slot < kSlots ? &mine(i, c.slot) : nullptr);
      continue;
    }
    // It has the track if that plays what it wanted
    const int before = was.wants[i], wants = song_wants(i);
    const Pattern *const had = before >= 0 ? &mine(i, before) : nullptr;
    t.aim = wants != kAny && wants != before && (before == kAny || t.part.pattern() == had);
    // An early instrument is past the line at which the song only begins. If that is another bar now,
    // it has the right pattern at the wrong place
    if (begins && wants >= 0 && wants == before && t.part.pattern() == had) {
      const Cue c = cue_at(*song_, song_first_, i, floor_div(t.part.tick() - song_from_, bar));
      t.aim = floor_mod(t.part.origin() - song_from_ - c.bar * bar, ticks(*had)) != 0;
    }
  }
}

// Editing ----------------------------------------------------------------------------------------

bool Looper::edit(int track, int slot, const Edit *list, int count, bool more) {
  if (!valid(track, slot)) return false;
  Pattern &p = mine(track, slot);
  const uint32_t length = static_cast<uint32_t>(ticks(p));
  if (!p.can(list, count, length)) return false;  // before keep(), so that a refusal costs no step of the past
  keep_once(track, slot, more);
  moved(track, slot);
  edited_[track] = {slot, changed_[track][slot], newest_done()};
  return p.edit(list, count, length);
}

int Looper::quantise(int track, int slot, uint32_t step) {
  if (!valid(track, slot) || step == 0) return -1;
  Pattern &p = mine(track, slot);
  const uint32_t length = static_cast<uint32_t>(ticks(p));
  if (p.off_step(step, length) == 0) return 0;
  keep(track, slot, What::Quantise);
  moved(track, slot);
  return p.quantise(step, length);
}

int Looper::transpose(int track, int slot, int by, bool more) {
  if (!valid(track, slot) || by < -127 || by > 127) return -1;
  Pattern &p = mine(track, slot);
  if (by == 0 || p.empty()) return 0;
  for (int i = 0; i < p.count(); i++) {
    const int key = static_cast<int>(p.at(i).a) + by;
    if ((p.at(i).kind == EVENT_NOTE || p.at(i).kind == EVENT_KEY_PRESSURE) && (key < 0 || key > 127)) return -1;
  }
  keep_once(track, slot, more);
  change(track, slot);
  edited_[track] = {slot, changed_[track][slot], newest_done()};
  return p.transpose(by);
}

bool Looper::set_length(int track, int slot, int bars) {
  if (!valid(track, slot) || bars < 1 || bars > kMaxPatternBars) return false;
  if (recording(track) && slot == track_[track].slot && !store_.take[track].over) return false;
  Pattern &p = mine(track, slot);
  if (bars == p.bars()) return true;
  keep(track, slot, What::Length);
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
  keep(track, slot, What::Twice);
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
  keep(track, slot, What::Copy);
  change(track, slot);
  return p.copy(at(from), at(to), at(bars));
}

bool Looper::bars_can(int track, int slot, int from, int bars) const {
  if (!valid(track, slot) || recording(track) || bars < 1 || from < 0) return false;
  return from <= store_.pattern[track][slot].bars() - bars;
}

int Looper::move_bars(int track, int slot, int from, int bars, int to_track, int to_slot, int to, bool copy) {
  if (!bars_can(track, slot, from, bars) || !valid(to_track, to_slot) || recording(to_track) || to < 0 ||
      to > kMaxPatternBars - bars) {
    return -1;
  }
  Pattern &src = mine(track, slot), &dst = mine(to_track, to_slot);
  const bool one = &src == &dst;
  if (one && from == to) return 0;
  const uint32_t bar = static_cast<uint32_t>(clock_.ticks_in_bar());
  const int grown = std::max(dst.bars(), to + bars);
  const uint32_t src_ticks = static_cast<uint32_t>(src.bars()) * bar, dst_ticks = static_cast<uint32_t>(dst.bars()) * bar;
  const Span take = {static_cast<uint32_t>(from) * bar, static_cast<uint32_t>(bars) * bar};
  const uint32_t at = static_cast<uint32_t>(to) * bar;
  Span gone[2] = {};  // what is there now of the bars where they go, and where they were
  int gones = 0;
  if (at < dst_ticks) gone[gones++] = {at, std::min(take.length, dst_ticks - at)};
  const int replaced = gones ? dst.in(gone[0], dst_ticks) : 0;
  if (one && !copy) gone[gones++] = take;
  Laying there;  // what the loop where they go becomes. Here with itself, for the room
  there.base = &dst;
  there.base_ticks = dst_ticks;
  there.gone = gone;
  there.gones = gones;
  there.from = &src;
  there.from_ticks = src_ticks;
  there.take = &take;
  there.takes = 1;
  there.to = at;
  there.ticks = static_cast<uint32_t>(grown) * bar;
  if (Pattern::laid(there) < 0) return -1;
  const int taken = src.in(take, src_ticks);
  if (!taken && !replaced) return 0;  // empty bars onto empty bars, also behind the end
  const What what = copy ? What::Copy : What::Move;
  const int a = keep_copy(track, slot, what, false);
  const int b = one ? a : a < 0 ? -1 : keep_copy(to_track, to_slot, what, true);
  if (b < 0) {  // no past, or no room for the second copy: nothing happens, as nothing can be taken back
    if (a >= 0) {
      past_[a].used = false;
      past_changes_++;
    }
    return -1;
  }
  there.base = &copies_[b];
  there.from = &copies_[a];
  if (!one && !copy) {  // what is left where they were
    Laying left;
    left.base = left.from = &copies_[a];
    left.base_ticks = left.from_ticks = left.ticks = src_ticks;
    left.gone = &take;
    left.gones = 1;
    src.lay(left);
    moved(track, slot);
  }
  dst.set_bars(grown);
  dst.lay(there);
  moved(to_track, to_slot);
  return taken + replaced;
}

int Looper::quantise_bars(int track, int slot, int from, int bars, uint32_t step, int strength) {
  if (!bars_can(track, slot, from, bars)) return -1;
  Pattern &p = mine(track, slot);
  const uint32_t bar = static_cast<uint32_t>(clock_.ticks_in_bar()), ticks = static_cast<uint32_t>(p.bars()) * bar;
  const Span s = {static_cast<uint32_t>(from) * bar, static_cast<uint32_t>(bars) * bar};
  const int off = p.off_step(s, step, strength, ticks);
  if (off <= 0) return off;
  keep(track, slot, What::Quantise);
  moved(track, slot);
  return p.quantise(s, step, strength, ticks);
}

int Looper::nudge_bars(int track, int slot, int from, int bars, int by, bool more) {
  if (!bars_can(track, slot, from, bars) || by <= -static_cast<int>(kTicks) || by >= static_cast<int>(kTicks)) return -1;
  Pattern &p = mine(track, slot);
  const uint32_t bar = static_cast<uint32_t>(clock_.ticks_in_bar()), ticks = static_cast<uint32_t>(p.bars()) * bar;
  const Span s = {static_cast<uint32_t>(from) * bar, static_cast<uint32_t>(bars) * bar};
  if (by == 0 || p.in(s, ticks) == 0) return 0;
  keep_once(track, slot, more, What::Nudge);
  moved(track, slot);
  edited_[track] = {slot, changed_[track][slot], newest_done(), What::Nudge};
  return p.nudge(s, by, ticks);
}

int Looper::resize_bars(int track, int slot, int from, int was, int bars, int period) {
  if (!bars_can(track, slot, from, was) || bars < 1 || bars > kMaxPatternBars - from || period < 1 || period > was) {
    return -1;
  }
  if (bars == was) return 0;
  Pattern &p = mine(track, slot);
  const uint32_t bar = static_cast<uint32_t>(clock_.ticks_in_bar()), ticks = static_cast<uint32_t>(p.bars()) * bar;
  const bool end = from + was == p.bars();
  const int length = end ? from + bars : std::max(p.bars(), from + bars);
  const int first = std::min(was, bars), more = bars > was ? bars - was : was - bars;
  Span take[kMaxPatternBars];
  for (int k = 0; bars > was && k < more; k++) take[k] = {static_cast<uint32_t>(from + (was + k) % period) * bar, bar};
  // The bars that go or are written over, as far as the loop has them now
  const uint32_t at = static_cast<uint32_t>(from + first) * bar;
  const Span gone = {at, at < ticks ? std::min(static_cast<uint32_t>(more) * bar, ticks - at) : 0};
  Laying how;
  how.base = how.from = &p;  // for the room, then the copy
  how.base_ticks = how.from_ticks = ticks;
  how.gone = &gone;
  how.gones = gone.length ? 1 : 0;
  how.take = take;
  how.takes = bars > was ? more : 0;
  how.to = at;
  how.ticks = static_cast<uint32_t>(length) * bar;
  if (Pattern::laid(how) < 0) return -1;
  const int place = keep_copy(track, slot, What::Length, false);
  if (place < 0) return -1;
  how.base = how.from = &copies_[place];
  p.set_bars(length);
  p.lay(how);
  moved(track, slot);
  return more;
}

void Looper::clear(int track, int slot, uint64_t now, Host &host) {
  if (!valid(track, slot)) return;
  throw_away(track, slot);  // what was played over another pattern stays
  if (slot == track_[track].slot) {
    if (recording(track)) call_off(track);
    stop_at_once(track, now, host);
  }
  Pattern &p = mine(track, slot);
  if (p.empty()) return;
  keep(track, slot, What::Clear);
  p.clear();
  change(track, slot);
}

void Looper::clear_all(uint64_t now, Host &host) {
  leave_song();
  for (int i = 0; i < kTracks; i++) {
    call_off(i);
    stop_at_once(i, now, host);
    track_[i].slot = 0;
    for (int slot = 0; slot < kSlots; slot++) {
      mine(i, slot).clear();
      change(i, slot);
    }
  }
  forget_past();
}

void Looper::put(int track, int slot, const Pattern &p) {
  if (!valid(track, slot)) return;
  mine(track, slot).copy_from(p);
  change(track, slot);
}

void Looper::open(int track, int slot) {
  if (!valid(track, slot) || recording(track)) return;
  Track &t = track_[track];
  if (!t.part.playing() && !t.part.coming()) t.slot = static_cast<uint8_t>(slot);
}

// While a song plays, its next pattern waits in nearly every part, also in one that is silent now
bool Looper::in_play(int track) const {
  const Track &t = track_[track];
  return t.part.changes() && !t.cued ? t.part.coming() != nullptr : t.part.playing();
}

void Looper::turn_to(int track, int slot, uint64_t now) {
  Track &t = track_[track];
  const bool plays = in_play(track);
  t.slot = static_cast<uint8_t>(slot);
  if (!plays) return;
  t.cued = false;
  t.part.play(&mine(track, slot), clock_.running() ? next_bar(track, now) : 0);
}

bool Looper::choose(int track, int slot, uint64_t now) {
  if (!valid(track, slot) || recording(track)) return false;
  if (track_[track].slot == slot) return true;
  settle(track, true);  // what was played so far belongs to the one that was open
  const int place = new_step(What::Slot, track);
  if (place >= 0) {
    past_[place].slot = track_[track].slot;
    past_[place].to = static_cast<uint8_t>(slot);
  }
  turn_to(track, slot, now);
  return true;
}

void Looper::moved(int track, int slot) {
  change(track, slot);
  if (slot == track_[track].slot) track_[track].part.edited();
}

// The past --------------------------------------------------------------------------------------

// Steps are told apart by `order`, which goes up with each new one. All that are taken back are
// newer than all that are not, because a new step drops those that are taken back
uint32_t Looper::newest_done() const {
  uint32_t best = 0;
  for (const Past &p : past_) {
    if (p.used && !p.undone && p.order > best) best = p.order;
  }
  return best;
}

uint32_t Looper::oldest_undone() const {
  uint32_t best = 0;
  for (const Past &p : past_) {
    if (p.used && p.undone && (best == 0 || p.order < best)) best = p.order;
  }
  return best;
}

int Looper::count_steps(bool undone) const {
  int n = 0;
  for (int i = 0; i < copies_n_; i++) {
    const Past &p = past_[i];
    if (!p.used || p.undone != undone) continue;
    bool first = true;  // of its step in the list
    for (int k = 0; k < i && first; k++) first = !(past_[k].used && past_[k].order == p.order);
    n += first;
  }
  return n;
}

bool Looper::about(uint32_t order, Step &out) const {
  if (order == 0) return false;
  for (const Past &p : past_) {
    if (!p.used || p.order != order) continue;
    out = {p.what, p.track};
    return true;
  }
  return false;
}

void Looper::drop_oldest() {
  uint32_t oldest = 0;
  for (const Past &p : past_) {
    if (p.used && (oldest == 0 || p.order < oldest)) oldest = p.order;
  }
  for (Past &p : past_) p.used = p.used && p.order != oldest;
}

// Another future begins: what was taken back is gone. Then room for one more step
int Looper::new_step(What what, int track) {
  for (Past &p : past_) p.used = p.used && !p.undone;
  while (count_steps(false) >= kSteps) drop_oldest();
  int place = -1;
  for (int i = 0; i < copies_n_ && place < 0; i++) place = past_[i].used ? -1 : i;
  if (place < 0) {
    drop_oldest();
    for (int i = 0; i < copies_n_ && place < 0; i++) place = past_[i].used ? -1 : i;
  }
  if (place < 0) return -1;  // a looper without undo
  Past &p = past_[place];
  p = Past();
  p.used = true;
  p.what = what;
  p.track = static_cast<int8_t>(track);
  p.order = ++order_;
  past_changes_++;
  return place;
}

void Looper::keep(int track, int slot, What what) {
  if (valid(track, slot)) keep_copy(track, slot, what, false);
}

int Looper::keep_copy(int track, int slot, What what, bool same_step) {
  store_.take[track].kept_round = Take::kNever;  // the next note is a step of its own
  int place = -1;
  if (!same_step) {
    place = new_step(what, track);
  } else if (order_ && newest_done() == order_) {
    // If all are used, the oldest step goes. That is another one: this one has a copy, and is newer
    for (int i = 0; i < copies_n_ && place < 0; i++) place = past_[i].used ? -1 : i;
    if (place < 0 && copies_n_ > 1) {
      drop_oldest();
      for (int i = 0; i < copies_n_ && place < 0; i++) place = past_[i].used ? -1 : i;
    }
    if (place >= 0) {
      past_[place] = Past();
      past_[place].used = true;
      past_[place].what = what;
      past_[place].track = static_cast<int8_t>(track);
      past_[place].order = order_;  // the same step, so past_changes() stays
    }
  }
  if (place < 0) return -1;
  copies_[place].copy_from(mine(track, slot));
  past_[place].slot = static_cast<uint8_t>(slot);
  return place;
}

void Looper::keep_song(What what, int track) {
  if (track < -1 || track >= kTracks) return;
  const int place = new_step(what, track);
  if (place < 0) return;
  past_[place].head = true;
  Pattern &copy = copies_[place];
  copy.clear();
  memcpy(copy.raw(), store_.head, head(store_.head));
}

// The head: its size (2), mute and solo with a bit for each track (2 and 2), 2 free, then what
// the keeper keeps
size_t Looper::head(uint8_t *out) const {
  uint32_t mute = 0, solo = 0;
  for (int i = 0; i < kTracks; i++) {
    mute |= uint32_t{track_[i].mute} << i;
    solo |= uint32_t{track_[i].solo} << i;
  }
  const size_t more = keeper_ ? std::min(keeper_->keep(out + 8, LoopStore::kHeadBytes - 8), LoopStore::kHeadBytes - 8) : 0;
  const size_t size = 8 + more;
  const uint8_t start[8] = {static_cast<uint8_t>(size), static_cast<uint8_t>(size >> 8), static_cast<uint8_t>(mute), static_cast<uint8_t>(mute >> 8),
                            static_cast<uint8_t>(solo), static_cast<uint8_t>(solo >> 8), 0, 0};
  memcpy(out, start, sizeof start);
  return size;
}

// Only what the step is about goes back. What changed without a step since stays as it is: the
// tempo turned by a knob, the mute of a track that was emptied
void Looper::set_head(const uint8_t *in, const Past &p, uint64_t now, Host &host) {
  const size_t size = std::min<size_t>(in[0] | in[1] << 8, LoopStore::kHeadBytes);
  const uint32_t mute = in[2] | in[3] << 8, solo = in[4] | in[5] << 8;
  const int track = p.track;
  if (p.what == What::Mute || p.what == What::Solo) {
    if (track < 0 || track >= kTracks) return;
    if (p.what == What::Mute) {
      track_[track].mute = mute >> track & 1;
    } else {
      track_[track].solo = solo >> track & 1;
    }
    refresh(now, host);
  } else if (keeper_ && size > 8) {
    keeper_->restore(in + 8, size - 8, p.what, now);
  }
}

void Looper::keep_once(int track, int slot, bool more, What what) {
  const Edited &e = edited_[track];
  if (!more || e.slot != slot || e.what != what || e.changed != changed_[track][slot] || e.order == 0 || e.order != newest_done()) {
    keep(track, slot, what);
  }
}

void Looper::forget_past() {
  for (Past &p : past_) p.used = false;
  past_changes_++;
}

void Looper::empty(int track, uint64_t now, Host &host) {
  if (!valid(track)) return;
  stop_at_once(track, now, host);  // and the recording with it
  for (int slot = 0; slot < kSlots; slot++) {
    Pattern &p = mine(track, slot);
    if (p.empty() && p.bars() == 1) continue;
    p.clear();
    change(track, slot);
  }
  // Mute and solo of the track go too: undo would set them for whoever has the place next
  for (Past &p : past_) p.used = p.used && p.track != track;
  past_changes_++;
  track_[track].slot = 0;
  track_[track].mute = track_[track].solo = track_[track].taken = false;
  refresh(now, host);
  set(track, Settings(), now, host);
}

void Looper::count_from(uint32_t n) {
  for (uint32_t(&track)[kSlots] : changed_) std::fill(track, track + kSlots, n);
  changes_ = past_changes_ = n;
}

uint32_t Looper::changes(int track) const {
  uint32_t sum = 0;
  for (const uint32_t n : changed_[real(track)]) sum += n;
  return sum;
}

// A copy and what is there now change places, so redo is the same as undo
bool Looper::step(bool forward, uint64_t now, Host &host) {
  const uint32_t order = forward ? oldest_undone() : newest_done();
  if (order == 0) return false;
  Step what;
  if (about(order, what) && what.what == What::Slot && recording(what.track)) return false;
  for (int i = 0; i < copies_n_; i++) {
    Past &p = past_[i];
    if (!p.used || p.order != order) continue;
    p.undone = !forward;
    if (p.what == What::Slot) {
      const int from = forward ? p.slot : p.to, to = forward ? p.to : p.slot;
      if (track_[p.track].slot == from || !in_play(p.track)) turn_to(p.track, to, now);
      continue;
    }
    if (p.head) {
      head(store_.head);
      set_head(copies_[i].raw(), p, now, host);
      memcpy(copies_[i].raw(), store_.head, LoopStore::kHeadBytes);
      continue;
    }
    // What was played in this step goes in first, a key still held as long as it is by now, so that
    // redo brings all of it back. What waits of older steps stays. The next note begins another step
    const int track = p.track;
    Take &take = store_.take[track];
    if (!forward) {
      for (Finger &f : take.finger) {
        if (!f.used || f.ready || f.order != order) continue;
        f.end = std::max(clock_.ticks_at(now), f.start + 1);
        f.ready = true;
      }
      settle(track, true, order);
    }
    take.kept_round = Take::kNever;
    const int bars = mine(track, p.slot).bars();
    mine(track, p.slot).swap(copies_[i]);
    if (take.on && p.slot == track_[track].slot) {
      const bool older = p.order <= take.asked_order, empty = mine(track, p.slot).empty();
      if (older && !empty && !take.over) {
        // The loop that was there before the new one is back, as long as it was. So the take goes on
        // over that one: with the length of the new one it would stay so, and no step could undo it
        take.turned = true;
        take.was_fresh = take.fresh;
        take.was_open = take.open;
        take.over = true;
        take.fresh = take.open = false;
      } else if (older && empty && take.turned) {  // and gone again: the new loop as it was
        take.over = take.turned = false;
        take.fresh = take.was_fresh;
        take.open = take.was_open;
      } else if (!take.over) {
        mine(track, p.slot).set_bars(bars);  // it is still being recorded
      }
    }
    // A step from before the take changes the loop as it was then, so a retry goes back to that
    if (before_ && take.on && take.kept && p.slot == take.kept_slot && p.order <= take.first_order) {
      before_[track].copy_from(mine(track, p.slot));
    }
    change(track, p.slot);
  }
  past_changes_++;
  return true;
}

}  // namespace band
