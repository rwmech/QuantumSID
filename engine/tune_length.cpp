/*
 * File: tune_length.cpp
 * Description: Finds out how long a tune is, see tune_length.h.
 * Status: prototype
 * Required libraries: third_party/resid16 through sid_chip.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "tune_length.h"

#include <string.h>

#include <new>

namespace qsid {

namespace {

constexpr uint32_t kMemory = 0x10000;
constexpr unsigned kMaxSeconds = 3600;       // cycle counts must not wrap
constexpr unsigned kMomentsPerSecond = 75;   // about, less time is run if more come
constexpr uint32_t kLoadRuns = 256;          // Player fills the memory first

constexpr uint32_t kSilenceMs = 20000;       // quiet for this long: it has ended
constexpr uint32_t kNoSoundMs = 40000;       // the same before the first sound
constexpr uint32_t kRepeatMs = 90000;        // a repeat must hold for this long
constexpr uint32_t kStateRepeatMs = 5000;    // the same if the memory repeats too
constexpr uint8_t kQuietLevel = 6;           // an envelope that is as good as over
constexpr uint32_t kSampleWrites = 24;       // volume writes in a moment
constexpr uint32_t kSampleTestMs = 8000;     // when to look for a sample player
constexpr uint32_t kPatienceMs = 2500;       // wrong notes allowed in the first pass
constexpr uint32_t kLeastAlikeMs = 1000;
constexpr uint32_t kLeastPartMs = 5000;      // the shortest loop in a longer one
constexpr uint32_t kNearbyMs = 1500;
constexpr uint32_t kMostParts = 8;
constexpr uint32_t kCompareCost = 10;        // in C64 cycles, for advance()

uint32_t mix(uint32_t hash, uint32_t value) {
  hash = (hash ^ value) * 0x9E3779B1u;
  return hash ^ hash >> 15;
}

// 24 steps an octave, 1 to 255.
uint8_t note_of(uint32_t frequency) {
  if (frequency == 0) return 0;
  int octave = 0;
  while (frequency < 0x8000) {
    frequency <<= 1;
    octave--;
  }
  // frequency is 1.0 to 2.0 in 1.15 now. A straight line between the octaves is
  // good enough, as long as it is always the same one.
  const int step = static_cast<int>((frequency - 0x8000) * 24 >> 15);
  const int note = 255 - 24 + step + octave * 24;
  return static_cast<uint8_t>(note < 1 ? 1 : note);
}

uint8_t loudness(uint32_t travel) {
  uint8_t out = 0;
  while (travel >= 8) {
    travel >>= 1;
    out = static_cast<uint8_t>(out + 8);
  }
  return static_cast<uint8_t>(out + travel);
}

int distance(int a, int b) { return a < b ? b - a : a - b; }

constexpr size_t round_up(size_t n) { return (n + 15) & ~size_t{15}; }

}  // namespace

const char *tune_end_text(TuneEnd end) {
  switch (end) {
    case TUNE_LOOPS: return "loops";
    case TUNE_STOPS: return "stops";
    case TUNE_NOT_FOUND: return "not found";
    case TUNE_FAILED: return "failed";
  }
  return "?";
}

size_t TuneLengthScan::area_size(unsigned seconds) {
  if (seconds > kMaxSeconds) seconds = kMaxSeconds;
  return 15 + round_up(sizeof(Player)) + kMemory +
         static_cast<size_t>(seconds) * kMomentsPerSecond * sizeof(Moment);
}

bool TuneLengthScan::begin(void *area, size_t area_bytes, unsigned seconds,
                           const uint8_t *file, size_t file_size, unsigned song) {
  *this = TuneLengthScan();
  if (seconds > kMaxSeconds) seconds = kMaxSeconds;
  if (area == nullptr || seconds == 0 || area_bytes < area_size(seconds)) {
    return false;
  }
  result_.end = TUNE_FAILED;
  if (!parse_tune(file, file_size, tune_)) return true;
  if (song < 1 || song > tune_.songs) return true;

  uint8_t *at = static_cast<uint8_t *>(area);
  at += (16 - (reinterpret_cast<uintptr_t>(at) & 15)) & 15;
  player_ = new (at) Player;
  at += round_up(sizeof(Player));
  snapshot_ = at;
  log_ = reinterpret_cast<Moment *>(at + kMemory);
  capacity_ = seconds * kMomentsPerSecond;

  song_ = song;
  const bool ntsc = tune_.clock == CLOCK_NTSC;
  // A whole number of slices makes a frame.
  slice_ = ntsc ? 263 : 273;
  frame_ = ntsc ? 65 * 263 : 63 * 312;
  start();
  return true;
}

void TuneLengthScan::start() {
  sid_.reset();
  player_->start(tune_, song_, nullptr, &sid_);
  for (uint32_t i = 0; i < kLoadRuns; i++) player_->run(1);
  now_ = moment_start_ = count_ = last_heard_ = 0;
  by_calls_ = false;
  limit_ = capacity_ / kMomentsPerSecond * player_->clock();
  search_left_ = limit_;
  next_search_ = static_cast<uint32_t>(uint64_t{kRepeatMs} * player_->clock() / 1000);
  snapshot_taken_ = false;
  snapshot_next_ = ticks(1000);
  phase_ = RUNNING;
}

// True if nearly all that was heard so far came from volume samples.
bool TuneLengthScan::only_samples() const {
  uint32_t samples = 0;
  uint32_t notes = 0;
  for (uint32_t i = 0; i < count_; i++) {
    const Moment &m = log_[i];
    if (m.samples != 0) samples++;
    if (m.wave[0] != 0 || m.wave[1] != 0 || m.wave[2] != 0) notes++;
  }
  return samples > count_ / 4 && notes < samples / 8;
}

uint32_t TuneLengthScan::to_ms(uint32_t cycles) const {
  return static_cast<uint32_t>(uint64_t{cycles} * 1000 / player_->clock());
}

// Moments in a time, from how long they have been so far.
uint32_t TuneLengthScan::ticks(uint32_t ms) const {
  const uint64_t cycles = uint64_t{ms} * player_->clock() / 1000;
  if (count_ < 64) return static_cast<uint32_t>(cycles / frame_);
  return static_cast<uint32_t>(cycles * 64 / (now_ - log_[count_ - 64].time + 1));
}

void TuneLengthScan::finish(TuneEnd end, uint32_t length, uint32_t loop) {
  result_.end = end;
  if (end != TUNE_LOOPS) result_.rough = false;
  result_.length_ms = to_ms(length);
  result_.loop_ms = to_ms(loop);
  result_.emulated_ms = to_ms(now_);
  phase_ = DONE;
}

void TuneLengthScan::stop(uint32_t last) {
  if (last == 0) {
    finish(TUNE_NOT_FOUND, 0, 0);
  } else if (by_chunks_) {
    finish(TUNE_STOPS, sid_.volume_moved(), 0);
  } else {
    finish(TUNE_STOPS, last < count_ ? log_[last].time : now_, 0);
  }
}

// From moment `from` on everything comes again after `period` moments.
void TuneLengthScan::found(uint32_t from, uint32_t period) {
  if (last_heard_ <= from + period) {
    stop(last_heard_);
    return;
  }
  from = first_alike(from, period);
  from_ = from;
  period_ = period;
  parts_ = kMostParts;
  phase_ = DIVIDING;
}

bool TuneLengthScan::heard(const Moment &m) const {
  return m.samples != 0 || m.wave[0] != 0 || m.wave[1] != 0 || m.wave[2] != 0;
}

// ---------------------------------------------------------------------------
// Running the tune
// ---------------------------------------------------------------------------

// A moment is one call of the play routine, or several if they come faster than
// frames. So a tune that changes its own tempo still repeats exactly. A tune
// with its own interrupts is looked at once a frame.
bool TuneLengthScan::moment_over() {
  if (!by_calls_) {
    if (now_ - moment_start_ < frame_) return false;
    if (tune_.play != 0 && player_->init_done()) {
      by_calls_ = true;
      first_call_ = now_;
      last_calls_ = player_->play_calls();
    }
    return true;
  }
  const uint32_t calls = player_->play_calls() - last_calls_;
  // A routine that never returns has its player inside.
  if (calls < calls_each_) return now_ - moment_start_ > 8 * frame_;
  if (calls == calls_each_ && !player_->c64().idle()) return false;
  last_calls_ += calls;
  if (calls_each_ == 1 && last_calls_ >= 32 && first_call_ != 0) {
    const uint32_t each = (now_ - first_call_) / last_calls_;
    calls_each_ = each == 0 ? frame_ : (frame_ * 8 / 10 + each - 1) / each;
    if (calls_each_ == 0) calls_each_ = 1;
    first_call_ = 0;
  }
  return true;
}

void TuneLengthScan::note_moment() {
  const SilentSid::Activity did = sid_.take_activity();
  const uint8_t *r = sid_.regs();
  Moment m = {};
  m.time = moment_start_;
  moment_start_ = now_;
  const bool samples = did.volume_writes >= kSampleWrites;
  if (samples) m.samples = loudness(did.volume_travel);
  m.volume = samples ? 0 : r[24];

  uint32_t hash = 1;
  const bool on = samples || (r[24] & 15) != 0;
  for (int v = 0; v < 3; v++) {
    const uint8_t *const voice = r + v * 7;
    const uint32_t frequency = voice[0] | static_cast<uint32_t>(voice[1]) << 8;
    const uint8_t control = voice[4];
    const bool cut = v == 2 && (r[24] & 0x80) != 0 && (r[23] & 4) == 0;
    if (!on || cut || (control & 0xF0) == 0 || (control & 8) != 0 ||
        frequency == 0 || sid_.envelope(v) <= kQuietLevel) {
      hash = mix(hash, 0);
      continue;
    }
    m.note[v] = note_of(frequency);
    m.wave[v] = static_cast<uint8_t>((control & 0xF6) | (did.gate_ons >> v & 1));
    const uint32_t width =
        (control & 0x40) != 0 ? voice[2] | (voice[3] & 15u) << 8 : 0;
    hash = mix(hash, frequency << 8 | control);
    hash = mix(hash, width << 16 | static_cast<uint32_t>(voice[5]) << 8 | voice[6]);
  }
  hash = mix(hash, m.volume);
  if ((r[23] & 7) != 0 && heard(m)) {
    hash = mix(hash, static_cast<uint32_t>(r[21] & 7) << 16 |
                         static_cast<uint32_t>(r[22]) << 8 | r[23]);
  }
  m.exact = mix(hash, m.samples);
  log_[count_++] = m;
  if (heard(m)) last_heard_ = count_;
}

// The memory and the SID as they were at an earlier call: from here on the tune
// can only do the same again. The stack is left out, since it holds old bytes.
void TuneLengthScan::check_state() {
  if (!by_calls_ || !player_->c64().idle()) return;
  const uint8_t *const ram = const_cast<C64 &>(player_->c64()).ram();
  const uint32_t at = count_ - 1;
  if (snapshot_taken_ && log_[at].exact == log_[snapshot_at_].exact &&
      ram[differs_at_] == snapshot_[differs_at_]) {
    uint32_t i = 0;
    while (i < kMemory && (ram[i] == snapshot_[i] || i >> 8 == 1)) i++;
    if (i < kMemory) {
      differs_at_ = i;
    } else {
      // Only the first time counts. Later ones are several loops in one.
      if (state_period_ == 0) state_period_ = at - snapshot_at_;
      const uint32_t period = state_period_;
      uint32_t from = snapshot_at_;
      while (from > 0 && log_[from - 1].exact == log_[from - 1 + period].exact) {
        from--;
      }
      if (at - from >= ticks(kStateRepeatMs)) {
        found(from, period);
        return;
      }
    }
  }
  if (at >= snapshot_next_) {
    memcpy(snapshot_, ram, kMemory);
    snapshot_taken_ = true;
    snapshot_at_ = at;
    state_period_ = 0;
    snapshot_next_ = 2 * at;
    differs_at_ = 0;
  }
}

void TuneLengthScan::note_chunks() {
  SilentSid::Chunk chunk;
  while (count_ < capacity_ && sid_.take_chunk(chunk)) {
    Moment m = {};
    m.time = moment_start_;
    m.exact = chunk.hash;
    m.samples = loudness(chunk.travel);
    moment_start_ = now_;
    log_[count_++] = m;
    if (heard(m)) last_heard_ = count_;
  }
}

void TuneLengthScan::run_slice() {
  const bool alive = player_->run(static_cast<int>(slice_));
  now_ += slice_;
  if (!alive) {
    finish(TUNE_FAILED, 0, 0);
    return;
  }
  const uint32_t before = count_;
  if (by_chunks_) {
    note_chunks();
  } else if (moment_over()) {
    note_moment();
    if (!samples_tested_ && count_ >= ticks(kSampleTestMs)) {
      samples_tested_ = true;
      by_chunks_ = only_samples();
      if (by_chunks_) {
        start();
        return;
      }
    }
    check_state();
    if (phase_ == DONE) return;
  }
  if (count_ != before || by_chunks_) {
    uint32_t quiet = now_;
    if (by_chunks_) {
      quiet -= sid_.volume_moved();
    } else if (last_heard_ != 0) {
      quiet -= log_[last_heard_ - 1].time;
    }
    if (to_ms(quiet) >= (last_heard_ == 0 ? kNoSoundMs : kSilenceMs)) {
      stop(last_heard_);
      return;
    }
    if (now_ >= next_search_) {
      next_search_ = now_ + now_ / 8;
      period_ = 1;
      phase_ = SEARCHING;
      return;
    }
  }
  if (now_ >= limit_ || count_ >= capacity_) {
    // Nothing repeats exactly. Maybe the notes do. Samples have none.
    if (by_chunks_) {
      finish(TUNE_NOT_FOUND, 0, 0);
      return;
    }
    result_.rough = true;
    period_ = ticks(kLeastPartMs);
    phase_ = SEARCHING;
  }
}

// ---------------------------------------------------------------------------
// Looking for the repeat
// ---------------------------------------------------------------------------

bool TuneLengthScan::alike(const Moment &a, const Moment &b) const {
  for (int v = 0; v < 3; v++) {
    if ((a.wave[v] & 0xF0) != (b.wave[v] & 0xF0)) return false;
    if ((a.wave[v] & 0x80) == 0 && distance(a.note[v], b.note[v]) > 1) return false;
  }
  return distance(a.samples, b.samples) <= 4;
}

// The play routine may fall on either side of the edge of a frame.
bool TuneLengthScan::alike_about(uint32_t i, uint32_t j) const {
  const Moment &a = log_[i];
  if (a.exact == log_[j].exact || alike(a, log_[j])) return true;
  return (j > 0 && alike(a, log_[j - 1])) || (j + 1 < count_ && alike(a, log_[j + 1]));
}

// Goes back from a repeat that is certain, as long as the notes are the same.
// The first pass often differs in registers that nobody hears the difference of.
uint32_t TuneLengthScan::first_alike(uint32_t from, uint32_t period) const {
  const int32_t allowed = static_cast<int32_t>(ticks(kPatienceMs)) * 4;
  int32_t wrong = 0;
  uint32_t best = from;
  // A slow sweep or a held note is like itself a moment later, which says nothing.
  if (period < ticks(kLeastAlikeMs)) return from;
  for (uint32_t i = from; i > 0; i--) {
    if (alike_about(i - 1, i - 1 + period)) {
      if (wrong > 0) wrong--;
      if (wrong == 0) best = i - 1;
    } else {
      wrong += 4;
      if (wrong > allowed) break;
    }
  }
  return best;
}

// Returns the work done. Calls found() if this period fits.
uint32_t TuneLengthScan::search(uint32_t period) {
  const uint32_t least = ticks(kRepeatMs);
  const uint32_t need = period > least ? period : least;
  uint32_t i = count_ - period;  // compares i - 1 with i - 1 + period
  while (i > 0 && log_[i - 1].exact == log_[i - 1 + period].exact) i--;
  const uint32_t same = count_ - period - i;
  if (same >= need) found(i, period);
  return same + 1;
}

// For tunes in which something runs on for ever, such as the pulse width. Looks at
// some moments of the last two thirds, so an intro does not matter. A sound that
// hardly changes is like itself after any time, and is no loop.
uint32_t TuneLengthScan::search_notes(uint32_t period) {
  constexpr uint32_t kStep = 13;
  const uint32_t start = count_ / 3;
  // Periods that are nearly right fit as well, so the best one nearby is taken.
  if (period_found_ != 0 && period > period_found_ + ticks(kNearbyMs)) {
    found(start, period_found_);
    return 1;
  }
  const uint32_t pairs = (count_ - period - start) / kStep;
  uint32_t wrong = 0;
  uint32_t uneven = 0;
  uint32_t other = 0;
  uint32_t done = 1;
  for (uint32_t i = start; i + period < count_; i += kStep, done++) {
    if (!alike_about(i, i + period) && ++wrong > pairs / 100 * 3) return done * 3;
    if (!alike(log_[i], log_[i + period])) uneven++;
    if (!alike_about(i, i + period * 3 / 8)) other++;
  }
  if (other > pairs / 4 && (period_found_ == 0 || uneven < least_uneven_)) {
    period_found_ = period;
    least_uneven_ = uneven;
  }
  return done * 6;
}

// Many tunes play the same notes several times before every register is the same
// again, because the pulse width or a vibrato runs on. What one hears then is the
// shorter loop. The notes must fit nearly everywhere: a verse with another ending
// is not the same. Returns the work done.
uint32_t TuneLengthScan::divide(uint32_t parts) {
  uint32_t part = period_;
  uint32_t done = 1;
  if (parts > 1) {
    part = period_ / parts;
    if (period_ % parts != 0 || part < ticks(kLeastPartMs)) return 1;
    const uint32_t pairs = count_ - from_ - part;
    uint32_t wrong = 0;
    for (uint32_t i = from_; i + part < count_; i++, done++) {
      if (!alike_about(i, i + part) && ++wrong > pairs / 100 * 3) return done * 3;
    }
  }
  // The loop is measured at its last pass, since the first moments of a tune have
  // init in them.
  finish(TUNE_LOOPS, log_[from_ + part].time,
         log_[count_ - 1].time - log_[count_ - 1 - part].time);
  return done * 3;
}

bool TuneLengthScan::advance(uint32_t cycles) {
  uint32_t done = 0;
  while (phase_ != DONE && done < cycles) {
    uint32_t work = 0;
    if (phase_ == RUNNING) {
      run_slice();
      work = slice_;
    } else if (phase_ == DIVIDING) {
      work = kCompareCost * divide(parts_--);
    } else if (period_ + ticks(kRepeatMs) > count_ || period_ * 2 > count_) {
      phase_ = RUNNING;
      if (period_found_ != 0) {
        found(count_ / 3, period_found_);
      } else if (result_.rough) {
        finish(TUNE_NOT_FOUND, 0, 0);
      }
    } else {
      // Counted up first, since a find puts its own period there.
      period_++;
      work = kCompareCost * (result_.rough ? search_notes(period_ - 1)
                                           : search(period_ - 1));
    }
    done += work;
    if (phase_ == SEARCHING) {
      // A log made to look alike nearly everywhere could keep this busy for long.
      if (work > search_left_) {
        finish(TUNE_NOT_FOUND, 0, 0);
      } else {
        search_left_ -= work;
      }
    }
  }
  return phase_ == DONE;
}

}  // namespace qsid
