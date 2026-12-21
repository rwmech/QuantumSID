/*
 * File: band_pattern.cpp
 * Description: Patterns and how they are edited, see band_pattern.h
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "band_pattern.h"

#include <string.h>

#include <utility>

namespace band {

namespace {

// Where a note belongs that is to stand on a step. The last one may be the end,
// which is the start of the next round.
uint32_t on_step(uint32_t at, uint32_t step, uint32_t ticks) {
  const uint32_t to = (at + step / 2) / step * step;
  return to >= ticks ? 0 : to;
}

bool overlaps(uint32_t start, uint32_t length, uint32_t from, uint32_t until) {
  return start < until && start + length > from;
}

}  // namespace

// Events ------------------------------------------------------------------------

void put_event(const Event &e, uint8_t *out) {
  const uint64_t v = uint64_t{e.at} | uint64_t{e.length} << 21 | uint64_t{e.kind} << 42 |
                     uint64_t{e.column} << 45 | uint64_t{e.a} << 48 | uint64_t{e.b} << 55;
  for (int i = 0; i < 8; i++) out[i] = static_cast<uint8_t>(v >> (8 * i));
}

bool get_event(const uint8_t *p, Event &out) {
  uint64_t v = 0;
  for (int i = 0; i < 8; i++) v |= uint64_t{p[i]} << (8 * i);
  out.at = v & 0x1FFFFF;
  out.length = v >> 21 & 0x1FFFFF;
  out.kind = v >> 42 & 7;
  out.column = v >> 45 & 7;
  out.a = v >> 48 & 127;
  out.b = v >> 55 & 127;
  return v >> 62 == 0 && is_good(out);
}

bool is_good(const Event &e) {
  if (e.kind >= EVENT_KINDS || e.at >= kMaxPatternTicks || e.length > kMaxPatternTicks) return false;
  if (e.kind == EVENT_NOTE) return e.length > 0 && e.b > 0;
  return e.length == 0 && e.column == 0;
}

bool same(const Event &x, const Event &y) {
  return x.at == y.at && x.length == y.length && x.kind == y.kind && x.column == y.column &&
         x.a == y.a && x.b == y.b;
}

Event make_note(uint32_t at, uint32_t length, int key, int velocity, int column) {
  Event e = {};
  e.at = at & 0x1FFFFF;
  e.length = length & 0x1FFFFF;
  e.kind = EVENT_NOTE;
  e.column = static_cast<unsigned>(column) & 7;
  e.a = static_cast<unsigned>(key) & 127;
  e.b = static_cast<unsigned>(velocity) & 127;
  return e;
}

bool make_event(const uint8_t msg[3], uint32_t at, Event &out) {
  out = Event();
  out.at = at & 0x1FFFFF;
  out.a = msg[1] & 127;
  out.b = msg[2] & 127;
  switch (msg[0] & 0xF0) {
    case 0xA0: out.kind = EVENT_KEY_PRESSURE; return true;
    case 0xB0: out.kind = EVENT_CONTROL; return true;
    case 0xC0: out.kind = EVENT_PROGRAM; break;
    case 0xD0: out.kind = EVENT_PRESSURE; break;
    case 0xE0: out.kind = EVENT_BEND; return true;
    default: return false;
  }
  out.b = 0;  // those two have one byte
  return true;
}

void message_of(const Event &e, uint8_t msg[3]) {
  static constexpr uint8_t kStatus[8] = {0x90, 0xB0, 0xE0, 0xD0, 0xC0, 0xA0, 0xB0, 0xB0};
  msg[0] = kStatus[e.kind];
  msg[1] = static_cast<uint8_t>(e.a);
  msg[2] = e.kind == EVENT_PRESSURE || e.kind == EVENT_PROGRAM ? 0 : static_cast<uint8_t>(e.b);
}

bool same_control(const Event &x, const Event &y) {
  if (x.kind != y.kind || x.kind == EVENT_NOTE) return false;
  return (x.kind != EVENT_CONTROL && x.kind != EVENT_KEY_PRESSURE) || x.a == y.a;
}

// Pattern -----------------------------------------------------------------------

void Pattern::set_bars(int bars) {
  bars_ = static_cast<uint8_t>(bars < 1 ? 1 : bars > kMaxPatternBars ? kMaxPatternBars : bars);
}

int Pattern::lower(uint32_t at) const {
  int low = 0, high = count_;
  while (low < high) {
    const int middle = (low + high) / 2;
    if (event_[middle].at < at) {
      low = middle + 1;
    } else {
      high = middle;
    }
  }
  return low;
}

int Pattern::insert(const Event &e) {
  if (full() || !is_good(e)) return -1;
  const int i = lower(static_cast<uint32_t>(e.at) + 1);
  memmove(event_ + i + 1, event_ + i, sizeof(Event) * static_cast<size_t>(count_ - i));
  event_[i] = e;
  count_++;
  return i;
}

void Pattern::remove(int i) {
  if (i < 0 || i >= count_) return;
  count_--;
  memmove(event_ + i, event_ + i + 1, sizeof(Event) * static_cast<size_t>(count_ - i));
}

bool Pattern::remove(const Event &e) {
  for (int i = lower(static_cast<uint32_t>(e.at)); i < count_ && event_[i].at == e.at; i++) {
    if (same(event_[i], e)) {
      remove(i);
      return true;
    }
  }
  return false;
}

bool Pattern::check(const Edit *list, int count, uint32_t ticks, Gone &gone) const {
  if (count < 1 || count > kMostEdits) return false;
  int left = count_;
  for (int k = 0; k < count; k++) {
    if (list[k].puts) {
      if (!is_good(list[k].in) || list[k].in.at >= ticks) return false;
      left++;
    }
    if (!list[k].takes) continue;
    const Event &e = list[k].out;
    int i = lower(static_cast<uint32_t>(e.at));
    while (i < count_ && event_[i].at == e.at && ((gone.bit[i / 32] >> (i % 32) & 1) || !same(event_[i], e))) i++;
    if (i >= count_ || event_[i].at != e.at) return false;
    gone.bit[i / 32] |= 1u << (i % 32);
    left--;
  }
  return left <= kMaxEvents;
}

bool Pattern::can(const Edit *list, int count, uint32_t ticks) const {
  Gone gone;
  return check(list, count, ticks, gone);
}

bool Pattern::edit(const Edit *list, int count, uint32_t ticks) {
  Gone gone;
  if (!check(list, count, ticks, gone)) return false;
  int kept = 0;
  for (int i = 0; i < count_; i++) {
    if (!(gone.bit[i / 32] >> (i % 32) & 1)) event_[kept++] = event_[i];
  }
  uint8_t order[kMostEdits];  // of the new ones, by time
  int fresh = 0;
  for (int k = 0; k < count; k++) {
    if (!list[k].puts) continue;
    int to = fresh++;
    for (; to > 0 && list[order[to - 1]].in.at > list[k].in.at; to--) order[to] = order[to - 1];
    order[to] = static_cast<uint8_t>(k);
  }
  count_ = static_cast<uint16_t>(kept + fresh);
  for (int to = count_ - 1; fresh; to--) {  // from the end, so that none is overwritten
    const Event &e = list[order[fresh - 1]].in;
    if (kept && event_[kept - 1].at > e.at) {
      event_[to] = event_[--kept];
    } else {
      event_[to] = e;
      fresh--;
    }
  }
  return true;
}

void Pattern::clear() {
  count_ = 0;
  bars_ = 1;
}

void Pattern::copy_from(const Pattern &other) {
  count_ = other.count_;
  bars_ = other.bars_;
  memcpy(event_, other.event_, sizeof(Event) * count_);
}

void Pattern::swap(Pattern &other) {
  const int most = count_ > other.count_ ? count_ : other.count_;
  for (int i = 0; i < most; i++) std::swap(event_[i], other.event_[i]);
  std::swap(count_, other.count_);
  std::swap(bars_, other.bars_);
}

// Every change leaves them nearly in order, and equal ones keep theirs
void Pattern::sort() {
  for (int i = 1; i < count_; i++) {
    const Event e = event_[i];
    if (event_[i - 1].at <= e.at) continue;
    const int to = [&] {
      int low = 0, high = i;
      while (low < high) {
        const int middle = (low + high) / 2;
        if (event_[middle].at <= e.at) {
          low = middle + 1;
        } else {
          high = middle;
        }
      }
      return low;
    }();
    memmove(event_ + to + 1, event_ + to, sizeof(Event) * static_cast<size_t>(i - to));
    event_[to] = e;
  }
}

int Pattern::free_column(const Event &note, uint32_t ticks) const {
  const uint32_t from = static_cast<uint32_t>(note.at);
  const uint32_t until = from + static_cast<uint32_t>(note.length);
  unsigned taken = 0;
  for (int i = 0; i < count_; i++) {
    const Event &e = event_[i];
    if (e.kind != EVENT_NOTE || e.at >= ticks) continue;
    const uint32_t start = static_cast<uint32_t>(e.at), length = static_cast<uint32_t>(e.length);
    // Either of them may go on into the next round
    if (overlaps(start, length, from, until) || overlaps(start + ticks, length, from, until) ||
        overlaps(start, length, from + ticks, until + ticks)) {
      taken |= 1u << e.column;
    }
  }
  for (int c = 0; c < kColumns; c++) {
    if (!(taken >> c & 1)) return c;
  }
  return kColumns - 1;
}

void Pattern::give_columns() {
  uint32_t until[kColumns] = {};
  for (int i = 0; i < count_; i++) {
    Event &e = event_[i];
    if (e.kind != EVENT_NOTE) continue;
    int best = 0;
    for (int c = 0; c < kColumns && until[best] > e.at; c++) {
      if (until[c] < until[best]) best = c;
      if (until[c] <= e.at) best = c;
    }
    e.column = static_cast<unsigned>(best) & 7;
    until[best] = static_cast<uint32_t>(e.at + e.length);
  }
}

int Pattern::off_step(uint32_t step, uint32_t ticks) const {
  int n = 0;
  for (int i = 0; step && i < count_; i++) {
    n += event_[i].kind == EVENT_NOTE && event_[i].at < ticks &&
         on_step(static_cast<uint32_t>(event_[i].at), step, ticks) != event_[i].at;
  }
  return n;
}

int Pattern::quantise(uint32_t step, uint32_t ticks) {
  if (step == 0) return -1;
  int n = 0;
  for (int i = 0; i < count_; i++) {
    Event &e = event_[i];
    if (e.kind != EVENT_NOTE || e.at >= ticks) continue;
    const uint32_t to = on_step(static_cast<uint32_t>(e.at), step, ticks);
    n += to != e.at;
    e.at = to & 0x1FFFFF;
  }
  sort();
  return n;
}

int Pattern::transpose(int by) {
  int n = 0;
  const auto has_key = [](const Event &e) { return e.kind == EVENT_NOTE || e.kind == EVENT_KEY_PRESSURE; };
  for (int i = 0; i < count_; i++) {
    if (!has_key(event_[i])) continue;
    const int key = static_cast<int>(event_[i].a) + by;
    if (key < 0 || key > 127) return -1;
    n += event_[i].kind == EVENT_NOTE;
  }
  for (int i = 0; i < count_; i++) {
    if (has_key(event_[i])) {
      event_[i].a = static_cast<unsigned>(static_cast<int>(event_[i].a) + by) & 127;
    }
  }
  return n;
}

int Pattern::cut(int bars, uint32_t ticks) {
  if (bars < 1 || bars > kMaxPatternBars) return -1;
  const int before = count_;
  count_ = static_cast<uint16_t>(lower(ticks));
  for (int i = 0; i < count_; i++) {
    if (event_[i].length > ticks) event_[i].length = ticks & 0x1FFFFF;
  }
  set_bars(bars);
  return before - count_;
}

int Pattern::repeat(uint32_t ticks) {
  const int own = lower(ticks);
  if (bars_ * 2 > kMaxPatternBars || own * 2 > kMaxEvents || uint64_t{ticks} * 2 > kMaxPatternTicks) {
    return -1;
  }
  for (int i = 0; i < own; i++) {
    event_[own + i] = event_[i];
    event_[own + i].at = (static_cast<uint32_t>(event_[i].at) + ticks) & 0x1FFFFF;
  }
  count_ = static_cast<uint16_t>(own * 2);
  set_bars(bars_ * 2);
  return own;
}

int Pattern::copy(uint32_t from, uint32_t to, uint32_t length) {
  if (length == 0 || uint64_t{from} + length > kMaxPatternTicks ||
      uint64_t{to} + length > kMaxPatternTicks || (from < to + length && to < from + length)) {
    return -1;
  }
  const int take = lower(from + length) - lower(from);
  const int first = lower(to), gone = lower(to + length) - first;
  if (count_ - gone + take > kMaxEvents) return -1;
  memmove(event_ + first, event_ + first + gone, sizeof(Event) * static_cast<size_t>(count_ - first - gone));
  count_ = static_cast<uint16_t>(count_ - gone);
  const int source = lower(from);  // it may have moved
  const int target = lower(to);
  memmove(event_ + target + take, event_ + target, sizeof(Event) * static_cast<size_t>(count_ - target));
  const int moved = source >= target ? source + take : source;
  for (int i = 0; i < take; i++) {
    event_[target + i] = event_[moved + i];
    event_[target + i].at = (static_cast<uint32_t>(event_[moved + i].at) - from + to) & 0x1FFFFF;
  }
  count_ = static_cast<uint16_t>(count_ + take);
  return take;
}

}  // namespace band
