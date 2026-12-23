/*
 * File: band_midi_file.cpp
 * Description: Songs as standard MIDI files, and MIDI files as songs, see band_midi_file.h
 * Status: complete
 * Required libraries: none, band_looper.h, band_song.h and qsid_crc.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "band_midi_file.h"

#include <string.h>

#include <algorithm>

#include "qsid_crc.h"

namespace band {

namespace {

constexpr uint8_t kPedal = 64;
constexpr int kDrums = 9;                  // the channel, from 0
constexpr uint32_t kLastTick = 1u << 30;   // nothing in a file is later
static_assert(kSlots <= 16, "stage() keeps the slots of a track in 16 bits");
constexpr int kMostChunks = 256;            // tracks in a file, the rest is left out
constexpr int kBend = 120, kPressure = 121, kProgram = 122;  // in last_, behind the controllers

// The events of our own, by the letter behind the mark
constexpr uint8_t kHead = 'H', kPattern = 'P', kEnd = 'E', kTrack = 'T';
// The settings of the instrument of a track: S, track, kind of the instrument, count (2), then for
// each number (2), lowest (2) and value (2), little end first as in the head. Not in the CRC of the
// end, so that firmware of before, which passes over a letter it does not know, still finds all
// of its own whole
constexpr uint8_t kSet = 'S';
constexpr size_t kSetHead = 5, kSetValue = 6;
// The names of the scenes: N, how many scenes there are, then for each the length of its name in
// bytes, 0 for none, and the name. Only if one has a name, and not in the CRC either, for the same
// reason. If it makes no sense no scene has a name
constexpr uint8_t kNames = 'N';
constexpr size_t kMark = sizeof(kOwnMark);
constexpr size_t kTrackSize = 5 + Song::kName;             // in the head, for each track
constexpr size_t kSumAt = 16;                              // in the head: the sum of the notes
constexpr size_t kTracksAt = kSumAt + 8, kScenesAt = kTracksAt + kTracks * kTrackSize;

void put_number(uint8_t *p, uint64_t v, int bytes) {
  for (int i = 0; i < bytes; i++) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
uint64_t get_number(const uint8_t *p, int bytes) {
  uint64_t v = 0;
  for (int i = 0; i < bytes; i++) v |= uint64_t{p[i]} << (8 * i);
  return v;
}
uint32_t big(const uint8_t *p, int bytes) {
  uint32_t v = 0;
  for (int i = 0; i < bytes; i++) v = v << 8 | p[i];
  return v;
}

uint64_t mix(uint64_t v) {
  v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9ULL;
  v = (v ^ (v >> 27)) * 0x94D049BB133111EBULL;
  return v ^ (v >> 31);
}

// A length as MIDI files have it, 4 bytes at most. False if it ends too early or goes on too long
bool get_length(const uint8_t *&p, const uint8_t *end, uint32_t &v) {
  v = 0;
  for (int i = 0; i < 4; i++) {
    if (p >= end) return false;
    const uint8_t c = *p++;
    v = v << 7 | (c & 127);
    if (!(c & 128)) return true;
  }
  return false;
}

// Writing ---------------------------------------------------------------------------------

struct Bytes {
  uint8_t *data;
  size_t room, size = 0;

  bool full() const { return size > room; }
  void put(const void *p, size_t n) {
    if (!full() && n <= room - size) {
      memcpy(data + size, p, n);
      size += n;
    } else {
      size = room + 1;
    }
  }
  void byte(int v) {
    const uint8_t c = static_cast<uint8_t>(v);
    put(&c, 1);
  }
  void big(uint32_t v, int bytes) {
    for (int i = bytes - 1; i >= 0; i--) byte(static_cast<int>(v >> (8 * i) & 255));
  }
  static constexpr uint32_t kMostLength = (1u << 28) - 1;  // what the 4 bytes of a length can say
  void length(uint32_t v) {
    if (v > kMostLength) {  // never a wrong number: there is no room for it
      size = room + 1;
      return;
    }
    for (int i = 3; i > 0; i--) {
      if (v >> (7 * i)) byte(static_cast<int>((v >> (7 * i) & 127) | 128));
    }
    byte(static_cast<int>(v & 127));
  }
  // A wait longer than that goes as several, with an empty text between them. True if so
  bool wait(uint32_t v) {
    bool split = false;
    for (; v > kMostLength; v -= kMostLength, split = true) {
      length(kMostLength);
      put("\xFF\x01\x00", 3);
    }
    length(v);
    return split;
  }
  void meta(int type, const void *p, size_t n) {
    byte(0);
    byte(0xFF);
    byte(type);
    length(static_cast<uint32_t>(n));
    put(p, n);
  }
  size_t begin_chunk() {
    put("MTrk\0\0\0", 8);
    return size;
  }
  void end_chunk(size_t from, uint32_t after) {
    wait(after);
    byte(0xFF);
    byte(0x2F);
    byte(0);
    if (full()) return;
    const uint32_t n = static_cast<uint32_t>(size - from);
    for (int i = 0; i < 4; i++) data[from - 4 + static_cast<size_t>(i)] = static_cast<uint8_t>(n >> (24 - 8 * i));
  }
};

class Writer : public MidiOut {
 public:
  Writer(Bytes &out, int channel) : out_(out), channel_(channel) {}
  bool send(uint32_t tick, const uint8_t msg[3]) override {
    if (out_.wait(tick - last_)) running_ = 0;  // a meta event came between
    last_ = tick;
    const int status = (msg[0] & 0xF0) | channel_;
    if (status != running_) out_.byte(status);
    running_ = status;
    out_.put(msg + 1, (msg[0] & 0xE0) == 0xC0 ? 1 : 2);
    return !out_.full();
  }
  uint32_t last() const { return last_; }

 private:
  Bytes &out_;
  int channel_, running_ = 0;
  uint32_t last_ = 0;
};

// Each track has its own channel, so that other programs keep them apart
int channel_of(const Song &s, int track) { return s.track[track].drums ? kDrums : track + (track >= kDrums); }

bool is_used(const Looper &l, int track) {
  for (int slot = 0; slot < kSlots; slot++) {
    if (!l.pattern(track, slot).empty()) return true;
  }
  return false;
}

void put_head(Bytes &out, const Song &s, int patterns) {
  uint8_t h[kScenesAt] = {};
  h[0] = kHead;
  put_number(h + 1, static_cast<uint64_t>(s.date), 8);
  put_number(h + 9, s.tempo, 2);
  h[11] = s.beats;
  h[12] = s.repeat;
  h[13] = s.scenes;
  h[14] = s.entries;
  h[15] = static_cast<uint8_t>(patterns);
  for (int i = 0; i < kTracks; i++) {
    uint8_t *const p = h + kTracksAt + static_cast<size_t>(i) * kTrackSize;
    const Song::Track &t = s.track[i];
    p[0] = t.voices;
    put_number(p + 1, static_cast<uint16_t>(t.early), 2);
    p[3] = t.slot;
    p[4] = t.drums;
    memcpy(p + 5, t.name, Song::kName);
  }
  const size_t scenes = size_t{s.scenes} * kTracks, entries = size_t{s.entries} * 2;
  out.big(static_cast<uint32_t>(sizeof(h) + scenes + entries), 4);
  out.put(h, sizeof(h));
  out.put(s.scene, scenes);
  for (int i = 0; i < s.entries; i++) {
    out.byte(s.order[i].scene);
    out.byte(s.order[i].bars);
  }
}

void put_set(Bytes &out, const Sets::Track &t, int track) {
  const size_t count = std::min<size_t>(t.count, kMostSet);
  out.big(static_cast<uint32_t>(kSetHead + count * kSetValue), 4);
  const uint8_t h[kSetHead] = {kSet, static_cast<uint8_t>(track), t.kind, static_cast<uint8_t>(count), static_cast<uint8_t>(count >> 8)};
  out.put(h, sizeof(h));
  for (size_t i = 0; i < count; i++) {
    uint8_t v[kSetValue];
    put_number(v, t.at[i].number, 2);
    put_number(v + 2, static_cast<uint16_t>(t.at[i].low), 2);
    put_number(v + 4, t.at[i].value, 2);
    out.put(v, sizeof(v));
  }
}

void put_names(Bytes &out, const Song &s) {
  size_t size = 0;
  for (int i = 0; i < s.scenes; i++) size += strlen(s.scene_name[i]);
  if (size == 0) return;
  out.big(static_cast<uint32_t>(2 + s.scenes + size), 4);
  out.byte(kNames);
  out.byte(s.scenes);
  for (int i = 0; i < s.scenes; i++) {
    const size_t length = strlen(s.scene_name[i]);  // is_good() has seen its end
    out.byte(static_cast<int>(length));
    out.put(s.scene_name[i], length);
  }
}

void put_pattern(Bytes &out, const Pattern &p, int track, int slot) {
  const int count = p.count();
  out.big(static_cast<uint32_t>(6 + static_cast<size_t>(count) * kEventSize), 4);
  const uint8_t h[6] = {kPattern, static_cast<uint8_t>(track), static_cast<uint8_t>(slot), static_cast<uint8_t>(p.bars()),
                        static_cast<uint8_t>(count), static_cast<uint8_t>(count >> 8)};
  out.put(h, sizeof(h));
  for (int i = 0; i < count; i++) {
    uint8_t e[kEventSize];
    put_event(p.at(i), e);
    out.put(e, sizeof(e));
  }
}

}  // namespace

int bars_to_play(const Looper &l, const Song &s) {
  if (s.entries) return bars_of(s);
  int bars = 0;
  for (int i = 0; i < kTracks; i++) {
    const Pattern &p = l.pattern(i, s.track[i].slot);
    if (!p.empty()) bars = std::max(bars, p.bars());
  }
  return bars;
}

void play_through(const Looper &l, const Song &s, int track, int bars, MidiOut &out) {
  const uint32_t bar = uint32_t{s.beats} * kTicks, all = static_cast<uint32_t>(bars) * bar;
  int64_t until[128];  // of each key that sounds
  std::fill(until, until + 128, -1);
  int sounding = 0;
  bool pedal = false, bent = false, more = true;

  uint32_t last = 0;  // the tick of what went out last
  const auto send = [&](uint32_t tick, int status, int a, int b) {
    const uint8_t msg[3] = {static_cast<uint8_t>(status), static_cast<uint8_t>(a), static_cast<uint8_t>(b)};
    last = tick;
    more = more && out.send(tick, msg);
  };
  // What ends up to that tick, or is cut off there
  const auto end_notes = [&](int64_t tick, bool cut) {
    while (sounding && more) {
      int first = -1;
      for (int k = 0; k < 128; k++) {
        if (until[k] >= 0 && (first < 0 || until[k] < until[first])) first = k;
      }
      if (!cut && until[first] > tick) return;
      send(static_cast<uint32_t>(std::min(until[first], tick)), 0x80, first, 0);
      until[first] = -1;
      sounding--;
    }
  };
  const auto lift = [&](uint32_t tick, bool keep_pedal, bool keep_bend) {  // only what goes out is let go
    if (pedal && !keep_pedal && more) {
      send(tick, 0xB0, kPedal, 0);
      pedal = false;
    }
    if (bent && !keep_bend && more) {
      send(tick, 0xE0, 0, 64);
      bent = false;
    }
  };

  const Pattern *p = nullptr;
  uint32_t origin = 0, begin = 0;
  const int entries = s.entries ? s.entries : 1;
  for (int n = 0; n < entries && begin < all && more; n++) {
    uint8_t slot = s.track[track].slot;
    uint32_t stop = all;
    if (s.entries) {
      slot = s.scene[s.order[n].scene][track];
      stop = std::min(all, begin + s.order[n].bars * bar);
    } else if (l.pattern(track, slot).empty()) {
      slot = kNothing;
    }
    if (slot != kGoesOn) {
      const Pattern *const next = slot < kSlots ? &l.pattern(track, slot) : nullptr;
      bool keeps_pedal = false, keeps_bend = false;
      for (int i = 0; next && i < next->count() && next->at(i).at == 0; i++) {
        keeps_pedal = keeps_pedal || (next->at(i).kind == EVENT_CONTROL && next->at(i).a == kPedal);
        keeps_bend = keeps_bend || next->at(i).kind == EVENT_BEND;
      }
      const bool cut = p && (begin - origin) % (static_cast<uint32_t>(p->bars()) * bar) != 0;
      end_notes(begin, cut);
      lift(begin, keeps_pedal && !cut, keeps_bend && !cut);
      p = next;
      origin = begin;
    }
    const uint32_t length = p ? static_cast<uint32_t>(p->bars()) * bar : 0;
    const int count = p ? p->lower(length) : 0;
    for (uint32_t round = begin; count && round < stop && more;) {
      const uint32_t in = (round - origin) % length, start = round - in;
      for (int i = p->lower(in); i < count && start + p->at(i).at < stop && more; i++) {
        const Event &e = p->at(i);
        const uint32_t at = start + static_cast<uint32_t>(e.at);
        end_notes(at, false);
        if (!more) break;  // what this event would change is not heard
        uint8_t msg[3];
        message_of(e, msg);
        if (e.kind == EVENT_NOTE) {
          if (until[e.a] >= 0) {
            send(at, 0x80, e.a, 0);
            until[e.a] = -1;
            sounding--;
            if (!more) break;
          }
          until[e.a] = int64_t{at} + static_cast<int64_t>(e.length);
          sounding++;
        } else if (e.kind == EVENT_CONTROL && e.a == kPedal) {
          pedal = e.b != 0;
        } else if (e.kind == EVENT_BEND) {
          bent = e.a != 0 || e.b != 64;
        }
        send(at, msg[0], msg[1], msg[2]);
      }
      round = start + length;
    }
    begin = stop;
  }
  if (!more) {  // enough, but what was struck still ends, where it stopped
    for (int k = 0; k < 128; k++) {
      const uint8_t off[3] = {0x80, static_cast<uint8_t>(k), 0};
      if (until[k] >= 0) out.send(last, off);
    }
    const uint8_t up[3] = {0xB0, kPedal, 0}, middle[3] = {0xE0, 0, 64};
    if (pedal) out.send(last, up);
    if (bent) out.send(last, middle);
    return;
  }
  end_notes(all, true);
  lift(all, false, false);
}

size_t write_midi(const Looper &l, const Song &s, MidiReader &reader, uint8_t *out, size_t room, int &bars, const Sets *sets) {
  bars = 0;
  if (!is_good(s)) return 0;
  bool used[kTracks];
  int tracks = 0, patterns = 0;
  for (int i = 0; i < kTracks; i++) {
    used[i] = is_used(l, i);
    tracks += used[i];
    for (int slot = 0; slot < kSlots; slot++) patterns += !l.pattern(i, slot).empty();
  }
  if (!patterns && !s.scenes) return 0;
  size_t size = 0;
  for (bars = bars_to_play(l, s);; bars /= 2) {
    Bytes b{out, room};
    // The number of tracks counts the MTrk chunks only, and ours comes after all of them: a strict
    // reader takes exactly that many chunks and may refuse one of another type among them (mido
    // does, as the reviewer remembers it, not checked). Any other reader skips ours, as SMF 1.1 asks
    b.put("MThd\0\0\0\6\0\1", 10);
    b.big(static_cast<uint32_t>(tracks + 1), 2);
    b.big(kTicks, 2);
    const size_t first = b.begin_chunk();
    const uint32_t beat = 6000000000ULL / s.tempo, all = static_cast<uint32_t>(bars) * s.beats * kTicks;
    const uint8_t tempo[3] = {static_cast<uint8_t>(beat >> 16), static_cast<uint8_t>(beat >> 8), static_cast<uint8_t>(beat)};
    const uint8_t beats[4] = {s.beats, 2, 24, 8};
    b.meta(0x03, s.title, strlen(s.title));
    b.meta(0x51, tempo, 3);
    b.meta(0x58, beats, 4);
    b.end_chunk(first, all);
    int chunk = 1;
    uint8_t whose[kTracks][4] = {};  // which chunk has which track
    for (int i = 0; i < kTracks && !b.full(); i++) {
      if (!used[i]) continue;
      whose[i][0] = kTrack;
      whose[i][1] = static_cast<uint8_t>(chunk >> 8);
      whose[i][2] = static_cast<uint8_t>(chunk++);
      whose[i][3] = static_cast<uint8_t>(i);
      const size_t from = b.begin_chunk();
      b.meta(0x03, s.track[i].name, strlen(s.track[i].name));
      Writer w(b, channel_of(s, i));
      play_through(l, s, i, bars, w);
      b.end_chunk(from, all - w.last());
    }
    // Ours, after all that others read
    b.put(kOwnChunk, 4);
    b.put("\0\0\0", 4);
    const size_t own = b.size;
    b.byte(kOwnVersion);
    put_head(b, s, patterns);
    put_names(b, s);
    for (int i = 0; i < kTracks; i++) {
      for (int slot = 0; slot < kSlots; slot++) {
        if (!l.pattern(i, slot).empty()) put_pattern(b, l.pattern(i, slot), i, slot);
      }
      if (used[i]) {
        b.big(4, 4);
        b.put(whose[i], 4);
      }
      if (sets && sets->track[i].count) put_set(b, sets->track[i], i);
    }
    const uint8_t end[5] = {kEnd};
    b.big(sizeof(end), 4);
    b.put(end, sizeof(end));
    if (!b.full()) {
      const uint32_t n = static_cast<uint32_t>(b.size - own);
      for (int i = 0; i < 4; i++) b.data[own - 4 + static_cast<size_t>(i)] = static_cast<uint8_t>(n >> (24 - 8 * i));
    }
    if (!b.full()) {
      size = b.size;
      break;
    }
    if (bars == 0) return 0;
  }
  // The sum of the notes is made by the one that will compare it. It may say that there are none:
  // it does not know yet that the file is ours, and scenes can be silent
  reader.open(out, size);
  if (reader.head_ == 0 || reader.end_ == 0) return 0;
  put_number(out + reader.head_ + kSumAt, reader.sum_, 8);
  put_number(out + reader.end_ + 1, reader.own_crc(), 4);
  return reader.open(out, size) == nullptr && reader.ours() ? size : 0;
}

// Reading ---------------------------------------------------------------------------------

template <typename OnEvent, typename OnMeta>
void MidiReader::walk(OnEvent &&on_event, OnMeta &&on_meta) {
  // Never needed today: walk_chunk() lets go of all it held at its end, so both are clear here.
  // Kept so that a change there cannot carry a key into the next file. No test can see them
  memset(down_, 0, sizeof(down_));
  memset(held_, 0, sizeof(held_));
  int chunk = 0;
  for (size_t at = first_chunk_; at < size_;) {
    if (size_ - at < 8) {
      cut_ = true;
      return;
    }
    const uint8_t *const p = data_ + at;
    const size_t says = big(p + 4, 4), is = std::min(says, size_ - at - 8);
    if (is < says) cut_ = true;
    if (memcmp(p, "MTrk", 4) == 0) {
      if (chunk == kMostChunks) {  // more than any song has, and each takes time
        cut_ = true;
        return;
      }
      walk_chunk(p + 8, p + 8 + is, chunk++, on_event, on_meta);
    }
    at += 8 + is;
  }
}

template <typename OnEvent, typename OnMeta>
void MidiReader::walk_chunk(const uint8_t *p, const uint8_t *end, int chunk, OnEvent &&on_event, OnMeta &&on_meta) {
  // down_ is all off here: each chunk lets go of what it held, and only of that
  int64_t time = 0;
  uint32_t at = 0;
  uint8_t running = 0;
  const auto let_go = [&](int channel, int key, bool again) {
    Down &d = down_[channel][key];
    if (!d.on) return;
    d.on = false;
    if (again && d.at == at) return;  // twice the same at once is one
    on_event(Found{static_cast<uint16_t>(chunk), static_cast<uint8_t>(channel), EVENT_NOTE, static_cast<uint8_t>(key), d.velocity,
                   d.at, std::max<uint32_t>(at - d.at, 1)});
  };
  const auto scaled = [&](int64_t t) { return (t * mul_ + div_ / 2) / div_; };
  bool good = true;
  while (p < end) {
    uint32_t n;
    good = get_length(p, end, n) && p < end && scaled(time + n) < kLastTick;
    if (!good) break;
    time += n;
    at = static_cast<uint32_t>(scaled(time));
    const uint8_t status = *p & 0x80 ? *p++ : running;
    if (status == 0xFF || status == 0xF0 || status == 0xF7) {
      if (status != 0xFF) running = 0;  // a sysex ends it. Many files go on with it after a meta event
      good = status != 0xFF || p < end;
      const uint8_t type = status == 0xFF && good ? *p++ : 0;
      good = good && get_length(p, end, n) && n <= static_cast<size_t>(end - p);
      if (!good) break;
      if (status == 0xFF) on_meta(chunk, at, type, p, static_cast<size_t>(n));
      p += n;
      if (status == 0xFF && type == 0x2F) break;
      continue;
    }
    const int bytes = (status & 0xE0) == 0xC0 ? 1 : 2;
    good = status >= 0x80 && status < 0xF0 && end - p >= bytes && !(p[0] & 0x80) && !(p[bytes - 1] & 0x80);
    if (!good) break;
    running = status;
    const uint8_t msg[3] = {status, p[0], bytes == 2 ? p[1] : uint8_t{0}};
    p += bytes;
    const int channel = status & 15;
    Event e;
    if ((status & 0xF0) == 0x90 && msg[2]) {
      let_go(channel, msg[1], true);
      down_[channel][msg[1]] = {at, msg[2], true};
      held_[channel][msg[1] >> 6] |= uint64_t{1} << (msg[1] & 63);
    } else if ((status & 0xE0) == 0x80) {
      let_go(channel, msg[1], false);
    } else if (make_event(msg, 0, e)) {
      on_event(Found{static_cast<uint16_t>(chunk), static_cast<uint8_t>(channel), static_cast<uint8_t>(e.kind), static_cast<uint8_t>(e.a),
                     static_cast<uint8_t>(e.b), at, 0});
    }
  }
  if (!good) cut_ = true;
  for (int channel = 0; channel < 16; channel++) {
    for (uint64_t &word : held_[channel]) {
      for (uint64_t bits = word; bits; bits &= bits - 1) let_go(channel, static_cast<int>(&word - held_[channel]) * 64 + __builtin_ctzll(bits), false);
      word = 0;
    }
  }
}

int MidiReader::find_part(int chunk, int channel) const {
  for (int i = 0; i < parts_; i++) {
    if (part_[i].chunk == chunk && part_[i].channel == channel) return i;
  }
  return -1;
}

void MidiReader::own_event(const uint8_t *p, size_t size) {
  if (size <= kMark || memcmp(p, kOwnMark, kMark) != 0) return;
  own_record(p + kMark, size - kMark);
}

// Every chunk of our type, wherever it is. Each record has to fit, or none of it counts
void MidiReader::own_chunks() {
  for (size_t at = first_chunk_; size_ - at >= 8;) {
    const uint8_t *const c = data_ + at;
    const size_t n = big(c + 4, 4);
    if (n > size_ - at - 8) {
      if (memcmp(c, kOwnChunk, 4) == 0) odd_ = true;
      return;
    }
    if (memcmp(c, kOwnChunk, 4) == 0) {
      const uint8_t *const p = c + 8;
      if (n == 0 || p[0] != kOwnVersion) {
        odd_ = true;  // a version that comes later is read as a file of another program
        return;
      }
      for (size_t k = 1; k < n;) {
        const size_t length = n - k < 4 ? 0 : big(p + k, 4);
        if (length == 0 || length > n - k - 4) {
          odd_ = true;
          return;
        }
        const uint8_t *const r = p + k + 4;
        if (r[0] == kTrack) {
          if (length != 4) {  // before the rest is read: a shorter one can be the last bytes of the file
            odd_ = true;
            return;
          }
          const uint32_t chunk = big(r + 1, 2);
          if (chunk >= kMostChunks || r[3] >= kTracks) {
            odd_ = true;
            return;
          }
          chunk_track_[chunk] = static_cast<int8_t>(r[3]);
        } else {
          own_record(r, length);
        }
        k += 4 + length;
      }
    }
    at += 8 + n;
  }
}

void MidiReader::own_record(const uint8_t *p, size_t size) {
  const size_t at = static_cast<size_t>(p - data_);
  if (p[0] == kHead) {
    odd_ = odd_ || head_;
    head_ = at;
    head_size_ = size;
  } else if (p[0] == kPattern) {
    if (patterns_ == kTracks * kSlots) {
      odd_ = true;
    } else {
      place_[patterns_++] = {at, size};
    }
  } else if (p[0] == kEnd) {
    odd_ = odd_ || end_ || size != 5;
    end_ = at;
    if (size == 5) crc_ = static_cast<uint32_t>(get_number(p + 1, 4));
  } else if (p[0] == kSet) {
    if (size < kSetHead || p[1] >= kTracks || set_place_[p[1]].at) {
      sets_odd_ = true;
    } else {
      set_place_[p[1]] = {at, size};
    }
  } else if (p[0] == kNames) {
    names_odd_ = names_odd_ || names_.at;
    names_ = {at, size};
  }
}

bool MidiReader::sets(Sets &out) const {
  clear(out);
  if (!ours_ || sets_odd_) return false;
  for (int t = 0; t < kTracks; t++) {
    if (!set_place_[t].at) continue;
    const uint8_t *p = data_ + set_place_[t].at;
    const size_t size = set_place_[t].size, count = static_cast<size_t>(get_number(p + 3, 2));
    if (count > kMostSet || size != kSetHead + count * kSetValue) {
      clear(out);
      return false;
    }
    Sets::Track &to = out.track[t];
    to.kind = p[2];
    p += kSetHead;
    for (size_t i = 0; i < count; i++, p += kSetValue) {
      SetValue &v = to.at[i];
      v.number = static_cast<uint16_t>(get_number(p, 2));
      v.low = static_cast<int16_t>(get_number(p + 2, 2));
      v.value = static_cast<uint16_t>(get_number(p + 4, 2));
      if (v.number == 0 || v.value > kFullValue) {
        clear(out);
        return false;
      }
    }
    to.count = static_cast<uint16_t>(count);
  }
  return true;
}

uint32_t MidiReader::own_crc() const {
  uint32_t crc = qsid::crc32(data_ + head_, head_size_);
  for (int i = 0; i < patterns_; i++) crc = qsid::crc32(data_ + place_[i].at, place_[i].size, crc);
  return crc;
}

bool MidiReader::read_head(Song &s) const {
  if (head_ == 0 || head_size_ < kScenesAt) return false;
  const uint8_t *const h = data_ + head_;
  make_empty(s);
  s.date = static_cast<int64_t>(get_number(h + 1, 8));
  s.tempo = static_cast<uint16_t>(get_number(h + 9, 2));
  s.beats = h[11];
  s.repeat = h[12] != 0;
  s.scenes = h[13];
  s.entries = h[14];
  if (s.scenes > kScenes || s.entries > kMostEntries ||
      head_size_ != kScenesAt + size_t{s.scenes} * kTracks + size_t{s.entries} * 2) {
    return false;
  }
  for (int i = 0; i < kTracks; i++) {
    const uint8_t *const p = h + kTracksAt + static_cast<size_t>(i) * kTrackSize;
    Song::Track &t = s.track[i];
    t.voices = p[0];
    t.early = static_cast<int16_t>(get_number(p + 1, 2));
    t.slot = p[3];
    t.drums = p[4] != 0;
    copy_text(t.name, Song::kName, reinterpret_cast<const char *>(p + 5), Song::kName);
  }
  const uint8_t *p = h + kScenesAt;
  memcpy(s.scene, p, size_t{s.scenes} * kTracks);
  p += size_t{s.scenes} * kTracks;
  for (int i = 0; i < s.entries; i++) s.order[i] = {p[i * 2], p[i * 2 + 1]};
  read_names(s);
  return is_good(s);
}

// All of them or none
void MidiReader::read_names(Song &s) const {
  if (names_.at == 0 || names_odd_ || names_.size < 2 || data_[names_.at + 1] != s.scenes) return;
  const uint8_t *p = data_ + names_.at + 2, *const end = data_ + names_.at + names_.size;
  for (int i = 0; i < s.scenes; i++) {
    const size_t length = p < end ? *p++ : SIZE_MAX;
    if (length >= sizeof(s.scene_name[i]) || length > static_cast<size_t>(end - p)) {
      memset(s.scene_name, 0, sizeof(s.scene_name));
      return;
    }
    copy_text(s.scene_name[i], sizeof(s.scene_name[i]), reinterpret_cast<const char *>(p), static_cast<int>(length));
    p += length;
  }
  if (p != end) memset(s.scene_name, 0, sizeof(s.scene_name));
}

// Into piece_
bool MidiReader::read_pattern(int i, int &track, int &slot) {
  const uint8_t *p = data_ + place_[i].at;
  const size_t size = place_[i].size;
  if (size < 6) return false;
  track = p[1];
  slot = p[2];
  const size_t count = static_cast<size_t>(get_number(p + 4, 2));
  if (!Looper::valid(track, slot) || p[3] < 1 || p[3] > kMaxPatternBars || count > kMaxEvents || size != 6 + count * kEventSize) return false;
  piece_.clear();
  piece_.set_bars(p[3]);
  p += 6;
  for (size_t k = 0; k < count; k++, p += kEventSize) {
    Event e;
    if (!get_event(p, e) || piece_.insert(e) < 0) return false;
  }
  return true;
}

bool MidiReader::own_is_whole() {
  if (odd_ || head_ == 0 || end_ == 0 || head_size_ < kScenesAt || data_[head_ + 15] != patterns_ || own_crc() != crc_) return false;
  uint16_t seen[kTracks] = {};
  for (int i = 0; i < patterns_; i++) {
    int track, slot;
    if (!read_pattern(i, track, slot) || (seen[track] >> slot & 1)) return false;
    seen[track] = static_cast<uint16_t>(seen[track] | 1u << slot);
  }
  return true;
}

const char *MidiReader::open(const uint8_t *data, size_t size) {
  data_ = data;
  size_ = size;
  ours_ = changed_ = cut_ = odd_ = false;
  parts_ = patterns_ = bars_ = 0;
  tempo_ = 12000;
  beats_ = 4;
  tempos_ = beat_changes_ = more_parts_ = crc_ = 0;
  date_ = 0;
  sum_ = 0;
  head_ = head_size_ = end_ = 0;
  memset(set_place_, 0, sizeof(set_place_));
  sets_odd_ = names_odd_ = false;
  names_ = {};
  memset(title_, 0, sizeof(title_));
  memset(chunk_track_, -1, sizeof(chunk_track_));
  if (size > kMostFile) return "The file is larger than 512 KB";
  if (size < 14 || memcmp(data, "MThd", 4) != 0 || big(data + 4, 4) < 6 || big(data + 4, 4) > size - 8) return "This is not a MIDI file";
  const uint32_t type = big(data + 8, 2), division = big(data + 12, 2);
  if (type > 1) return "This file has several songs in one (type 2). Save one of them as type 1";
  const bool film = division & 0x8000;  // counts parts of a second, not of a beat
  if (film) {
    const int frames = 256 - static_cast<int>(division >> 8), parts = static_cast<int>(division & 255);
    if (parts == 0 || (frames != 24 && frames != 25 && frames != 29 && frames != 30)) return "This is not a MIDI file";
    mul_ = 2 * kTicks * 100;  // at 120 beats a minute
    div_ = int64_t{frames == 29 ? 2997 : frames * 100} * parts;
  } else {
    if (division == 0) return "This is not a MIDI file";
    mul_ = kTicks;
    div_ = division;
  }
  first_chunk_ = 8 + big(data + 4, 4);

  // What is in it
  uint32_t first_note = kLastTick, last_end = 0, lost_notes = 0;
  walk(
      [&](const Found &f) {
        sum_ += mix(uint64_t{f.at} << 32 | uint64_t{f.length} << 8 | f.channel) ^ mix(uint64_t{f.kind} << 16 | uint64_t{f.a} << 8 | f.b | 1u << 24);
        int i = find_part(f.chunk, f.channel);
        if (f.kind != EVENT_NOTE && !(f.kind == EVENT_PROGRAM && (i < 0 || part_[i].program < 0))) return;
        if (i < 0 && parts_ < kParts) {
          i = parts_++;
          part_[i] = Part{};
          part_[i].chunk = f.chunk;
          part_[i].channel = f.channel;
          part_[i].own = -1;
          part_[i].lowest = 127;
          part_[i].program = -1;
        }
        if (f.kind == EVENT_PROGRAM) {
          if (i >= 0) part_[i].program = f.a;
          return;
        }
        first_note = std::min(first_note, f.at);
        last_end = std::max(last_end, f.at + f.length);
        if (i < 0) {
          lost_notes++;
          return;
        }
        Part &p = part_[i];
        p.notes++;
        p.lowest = std::min(p.lowest, f.a);
        p.highest = std::max(p.highest, f.a);
        int others = 1;  // it has just ended, so the others are those that are still down
        for (const Down &d : down_[f.channel]) others += d.on && d.at < f.at + f.length;
        p.at_once = static_cast<uint8_t>(std::max<int>(p.at_once, others));
      },
      [&](int, uint32_t, uint8_t kind, const uint8_t *p, size_t n) {
        if (kind == 0x7F) own_event(p, n);
      });
  own_chunks();
  more_parts_ = lost_notes ? 1 : 0;
  // Without those that have no notes
  const auto empty = [](const Part &p) { return p.notes == 0; };
  parts_ = static_cast<int>(std::remove_if(part_, part_ + parts_, empty) - part_);

  // Names, and the tempo and the beats that hold at the first note
  int64_t tempo_at = -1, beats_at = -1;
  const auto beats_of = [](const uint8_t *p) {
    const int top = p[0], under = 1 << std::min<int>(p[1], 8);
    int beats = 4;
    for (int bars = 4; bars; bars /= 2) {  // two bars of 7/8 are 7 beats, four of 5/16 are 5
      if (top * 4 * bars % under == 0) beats = top * 4 * bars / under;
    }
    while (beats > kSongBeats && beats % 2 == 0) beats /= 2;
    return beats < 1 || beats > kSongBeats ? 4 : beats;
  };
  const auto tempo_of = [](const uint8_t *p) {
    const uint32_t us = big(p, 3);
    return us ? static_cast<int>(std::min<uint64_t>((6000000000ULL + us / 2) / us, 1000000)) : 12000;
  };
  walk([](const Found &) {},
       [&](int chunk, uint32_t at, uint8_t kind, const uint8_t *p, size_t n) {
         if (kind == 0x51 && n == 3 && !film && at <= first_note && int64_t{at} >= tempo_at) {
           tempo_at = at;
           tempo_ = tempo_of(p);
         } else if (kind == 0x58 && n >= 2 && at <= first_note && int64_t{at} >= beats_at) {
           beats_at = at;
           beats_ = beats_of(p);
         } else if (kind == 0x03) {
           if (chunk == 0 && title_[0] == 0) copy_text(title_, Song::kTitle, reinterpret_cast<const char *>(p), static_cast<int>(std::min<size_t>(n, 200)));
           for (int i = 0; i < parts_; i++) {
             if (part_[i].chunk == chunk && part_[i].name[0] == 0) copy_text(part_[i].name, Song::kName, reinterpret_cast<const char *>(p), static_cast<int>(std::min<size_t>(n, 200)));
           }
         } else if (kind == 0x7F && n == kMark + 2 && memcmp(p, kOwnMark, kMark) == 0 && p[kMark] == kTrack && p[kMark + 1] < kTracks) {
           for (int i = 0; i < parts_; i++) {
             if (part_[i].chunk == chunk) part_[i].own = static_cast<int8_t>(p[kMark + 1]);
           }
         }
       });
  for (int i = 0; i < parts_; i++) {
    if (part_[i].chunk < kMostChunks && chunk_track_[part_[i].chunk] >= 0) part_[i].own = chunk_track_[part_[i].chunk];
  }
  const int tempo = tempo_, beats = beats_;
  walk([](const Found &) {},
       [&](int, uint32_t at, uint8_t kind, const uint8_t *p, size_t n) {
         if (at <= first_note) return;
         if (kind == 0x51 && n == 3 && !film) tempos_ += tempo_of(p) != tempo;
         if (kind == 0x58 && n >= 2) beat_changes_ += beats_of(p) != beats;
       });
  if (tempo_ < kSlowest || tempo_ > kFastest) {
    tempo_ = std::clamp(tempo_, kSlowest, kFastest);
    tempos_++;
  }
  const uint32_t bar = static_cast<uint32_t>(beats_) * kTicks;
  bars_ = static_cast<int>((last_end + bar - 1) / bar);

  if (own_is_whole() && read_head(head_song_)) {
    changed_ = get_number(data_ + head_ + kSumAt, 8) != sum_;
    ours_ = !changed_;
    date_ = static_cast<int64_t>(get_number(data_ + head_ + 1, 8));
  }
  return parts_ || ours_ ? nullptr : "There are no notes in this file";
}

void MidiReader::propose(const Instrument *list, int count, int8_t to[kParts]) const {
  uint32_t taken = 0;  // a bit for each instrument of the list
  std::fill(to, to + kParts, int8_t{-1});
  const auto give = [&](int part, int i) {
    to[part] = static_cast<int8_t>(list[i].track);
    taken |= 1u << i;
  };
  const auto same = [](const char *a, const char *b) {
    const auto low = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    while (*a && low(*a) == low(*b)) a++, b++;
    return *a == 0 && *b == 0;
  };
  count = std::min(count, 32);
  for (int p = 0; p < parts_; p++) {
    for (int i = 0; i < count && to[p] < 0; i++) {
      if (part_[p].own == list[i].track) give(p, i);
    }
  }
  for (int p = 0; p < parts_; p++) {  // all that is for drums goes to the drums, they may share
    for (int i = 0; i < count && to[p] < 0 && part_[p].channel == kDrums; i++) {
      if (list[i].drums) give(p, i);
    }
  }
  for (int p = 0; p < parts_; p++) {
    for (int i = 0; i < count && to[p] < 0 && part_[p].channel != kDrums; i++) {
      if (!(taken >> i & 1) && part_[p].name[0] && same(part_[p].name, list[i].name)) give(p, i);
    }
  }
  for (int i = 0; i < count; i++) {
    if ((taken >> i & 1) || list[i].drums) continue;
    int best = -1;
    for (int p = 0; p < parts_; p++) {
      if (to[p] < 0 && part_[p].channel != kDrums && (best < 0 || part_[p].notes > part_[best].notes)) best = p;
    }
    if (best >= 0) give(best, i);
  }
}

bool MidiReader::stage(Looper &into, Song &s, Left &left, uint16_t used[kTracks]) {
  left = Left{};
  std::fill(used, used + kTracks, uint16_t{0});
  if (!ours_) return false;
  s = head_song_;
  memcpy(s.title, title_, sizeof(s.title));
  for (int i = 0; i < patterns_; i++) {
    int track, slot;
    if (read_pattern(i, track, slot)) {
      into.put(track, slot, piece_);
      used[track] = static_cast<uint16_t>(used[track] | 1u << slot);
    }
  }
  return true;
}

void MidiReader::swap_in(const Looper &from, const uint16_t used[kTracks], uint16_t ready, const Song &staged, Looper &l, Looper::Host &host,
                         uint64_t now, Song &s, Left &left) {
  l.clear_all(now, host);
  for (int track = 0; track < kTracks; track++) {
    if (used[track] && !(ready >> track & 1)) {
      left.parts++;
      continue;
    }
    for (int slot = 0; slot < kSlots; slot++) {
      if (used[track] >> slot & 1) l.put(track, slot, from.pattern(track, slot));
    }
  }
  s = staged;
  for (int i = 0; i < kTracks; i++) l.open(i, s.track[i].slot);
}

bool MidiReader::load(Looper &l, Looper::Host &host, uint64_t now, Song &s, Left &left) {
  uint16_t used[kTracks];
  if (!ours_) {
    left = Left{};
    return false;
  }
  l.clear_all(now, host);
  stage(l, s, left, used);
  for (int i = 0; i < kTracks; i++) l.open(i, s.track[i].slot);
  return true;
}

// What one track plays in [from, until), as a pattern in piece_. It begins with the values that
// the knobs have by then, so that a song can be started anywhere. Returns a number that is the
// same for the same events, 0 if there is nothing
uint64_t MidiReader::piece(const Work &w, int track, uint32_t from, uint32_t until, int bars, int &next, Left &left) {
  const auto id_of = [](const Work::Raw &r) {
    return r.kind == EVENT_CONTROL ? int{r.a} : r.kind == EVENT_BEND ? kBend : r.kind == EVENT_PRESSURE ? kPressure : r.kind == EVENT_PROGRAM ? kProgram : -1;
  };
  int end = next, notes = 0;
  bool set[128] = {};
  for (; end < w.count && w.raw[end].track == track && w.raw[end].at < until; end++) {
    const Work::Raw &r = w.raw[end];
    notes += r.kind == EVENT_NOTE;
    if (r.at == from && id_of(r) >= 0) set[id_of(r)] = true;
  }
  if (end == next && last_[kPedal] <= 0 && (last_[kBend] < 0 || last_[kBend] == 64 << 7)) return 0;
  piece_.clear();
  piece_.set_bars(bars);
  constexpr int kMostBefore = 30;  // less than a track sends on one tick
  int values = 0, room = std::max(kMaxEvents - notes, 0);
  const auto value = [&](int kind, int a, int b, uint32_t at) {
    Event e = {};
    e.at = at & 0x1FFFFF;
    e.kind = static_cast<unsigned>(kind) & 7;
    e.a = static_cast<unsigned>(a) & 127;
    e.b = static_cast<unsigned>(b) & 127;
    return piece_.insert(e) >= 0;
  };
  const auto before = [&](int id) {
    const int v = last_[id];
    if (v < 0 || set[id] || values >= kMostBefore || room == 0) return;
    if ((id == kPedal || id == kPressure) && v == 0) return;
    if (id == kBend ? v != 64 << 7 && value(EVENT_BEND, v & 127, v >> 7, 0)
                    : id == kPressure ? value(EVENT_PRESSURE, v, 0, 0) : id == kProgram ? value(EVENT_PROGRAM, v, 0, 0) : value(EVENT_CONTROL, id, v, 0)) {
      values++;
      room--;
    }
  };
  before(kProgram);
  before(kPedal);
  before(kBend);
  before(kPressure);
  for (int id = 0; id < 120; id++) {
    const bool step = id == 6 || id == 38 || (id >= 96 && id <= 101);  // only means something where it stands
    if (id != kPedal && !step) before(id);
  }
  int on_tick = 0;
  uint32_t tick = until;
  for (; next < end; next++) {
    const Work::Raw &r = w.raw[next];
    if (r.kind == EVENT_NOTE) {
      on_tick = r.at == tick ? on_tick + 1 : 1;
      tick = r.at;
      if (on_tick > band::Part::kMostNotes || piece_.insert(make_note(r.at - from, std::min(r.length, kMaxPatternTicks), r.a, r.b)) < 0) left.notes++;
      continue;
    }
    if (id_of(r) >= 0) last_[id_of(r)] = static_cast<int16_t>(r.kind == EVENT_CONTROL ? r.b : r.kind == EVENT_BEND ? r.b << 7 | r.a : r.a);
    if (room > 0 && value(r.kind, r.a, r.b, r.at - from)) {
      room--;
    } else {
      left.values++;
    }
  }
  uint64_t sum = 1;
  for (int i = 0; i < piece_.count(); i++) {
    uint8_t e[kEventSize];
    put_event(piece_.at(i), e);
    sum = mix(sum ^ get_number(e, 8)) + 1;
  }
  return sum ? sum : 1;
}

// All tracks in sections of so many bars. False if that needs more patterns or scenes than there
// are. With a Looper the patterns go into it
bool MidiReader::cut_up(Work &w, int bars, int sections, Left &left, Looper *l) {
  const uint32_t length = static_cast<uint32_t>(bars * beats_) * kTicks;
  for (int track = 0, next = 0; track < kTracks; track++) {
    uint64_t known[kSlots];
    int slots = 0;
    std::fill(last_, last_ + 128, int16_t{-1});
    for (int i = 0; i < sections; i++) {
      const uint32_t from = static_cast<uint32_t>(i) * length;
      const uint64_t sum = piece(w, track, from, from + length, bars, next, left);
      int slot = 0;
      while (slot < slots && known[slot] != sum) slot++;
      if (sum && slot == slots) {
        if (slots == kSlots) return false;
        known[slots++] = sum;
        if (l) {
          piece_.give_columns();
          l->put(track, slot, piece_);
        }
      }
      w.row[i][track] = sum ? static_cast<uint8_t>(slot) : kNothing;
    }
    for (; next < w.count && w.raw[next].track == track; next++) (w.raw[next].kind == EVENT_NOTE ? left.notes : left.values)++;
  }
  int scenes = 0;
  for (int i = 0; i < sections; i++) {
    bool known = false;
    for (int k = 0; k < i && !known; k++) known = memcmp(w.row[k], w.row[i], kTracks) == 0;
    scenes += !known;
  }
  return scenes <= kScenes;
}

void MidiReader::load(const int8_t to[kParts], bool programs, const uint8_t voices[kTracks], Work &w, Looper &l, Looper::Host &host,
                      uint64_t now, Song &s, Left &left) {
  uint16_t used[kTracks];
  l.clear_all(now, host);  // the patterns go straight in
  stage(to, programs, voices, w, l, s, left, used);
}

void MidiReader::stage(const int8_t to[kParts], bool programs, const uint8_t voices[kTracks], Work &w, Looper &into, Song &s, Left &left,
                       uint16_t used[kTracks]) {
  left = Left{};
  std::fill(used, used + kTracks, uint16_t{0});
  w.count = 0;
  const auto track_of = [&](int part) { return to[part] >= 0 && to[part] < kTracks ? int{to[part]} : -1; };
  walk(
      [&](const Found &f) {
        const int part = find_part(f.chunk, f.channel), track = part < 0 ? -1 : track_of(part);
        if (track < 0) return;
        if (f.kind == EVENT_CONTROL && f.a >= 120) return;  // all notes off and the like
        if (f.kind == EVENT_PROGRAM && !programs) {
          left.programs = true;
          return;
        }
        if (w.count == Work::kMostRaw) {
          (f.kind == EVENT_NOTE ? left.notes : left.values)++;
          return;
        }
        // A knob has no length, so its place in the file stands there
        const uint32_t length = f.kind == EVENT_NOTE ? f.length : static_cast<uint32_t>(w.count);
        w.raw[w.count++] = {f.at, length, static_cast<uint8_t>(track), f.kind, f.a, f.b};
      },
      [](int, uint32_t, uint8_t, const uint8_t *, size_t) {});
  // Knobs before notes, and in the order of the file
  std::sort(w.raw, w.raw + w.count, [](const Work::Raw &x, const Work::Raw &y) {
    if (x.track != y.track) return x.track < y.track;
    if (x.at != y.at) return x.at < y.at;
    const bool note = x.kind == EVENT_NOTE, other = y.kind == EVENT_NOTE;
    if (note != other) return other;
    if (note && x.a != y.a) return x.a < y.a;
    return x.length != y.length ? x.length < y.length : x.b < y.b;
  });

  make_empty(s);
  memcpy(s.title, title_, sizeof(s.title));
  s.tempo = static_cast<uint16_t>(tempo_);
  s.beats = static_cast<uint8_t>(beats_);
  left.tempos = tempos_;
  left.beats = beat_changes_;
  left.parts = more_parts_;
  for (int i = 0; i < parts_; i++) {
    const int track = track_of(i);
    if (track < 0) {
      left.parts++;
      continue;
    }
    s.track[track].drums = s.track[track].drums || part_[i].channel == kDrums;
    if (s.track[track].name[0] == 0) memcpy(s.track[track].name, part_[i].name, Song::kName);
  }

  // The shortest pieces with which all of it fits: a part that repeats needs only one. Less than
  // 4 bars only if more of it is left then
  int bars = 0, sections = 0;
  uint32_t least = UINT32_MAX;
  for (const int b : {4, 8, 16, 32, 64, 2, 1}) {
    Left lost = {};
    const int n = (bars_ + b - 1) / b;
    if (n > kMostEntries || !cut_up(w, b, n, lost, nullptr) || lost.notes + lost.values >= least) continue;
    least = lost.notes + lost.values;
    bars = b;
    sections = n;
    if (least == 0) break;
  }
  if (bars == 0) {
    bars = kMaxPatternBars;
    sections = kSlots;
    left.bars = static_cast<uint32_t>(bars_ - bars * sections);
  }
  cut_up(w, bars, sections, left, &into);
  for (int i = 0; i < sections; i++) {
    for (int track = 0; track < kTracks; track++) {
      if (w.row[i][track] < kSlots) used[track] = static_cast<uint16_t>(used[track] | 1u << w.row[i][track]);
    }
    int scene = 0;
    while (scene < s.scenes && memcmp(s.scene[scene], w.row[i], kTracks) != 0) scene++;
    if (scene == s.scenes) memcpy(s.scene[s.scenes++], w.row[i], kTracks);
    const int rest = left.bars ? bars : std::min(bars, bars_ - i * bars);
    s.order[s.entries++] = {static_cast<uint8_t>(scene), static_cast<uint8_t>(rest)};
  }

  // Notes that an instrument with few voices cannot hold
  constexpr int kMost = 24;
  uint32_t until[kMost];
  for (int i = 0, track = -1, held = 0; i < w.count; i++) {
    const Work::Raw &r = w.raw[i];
    if (r.track != track) {
      track = r.track;
      held = 0;
    }
    const int most = voices[track] < kMost ? voices[track] : 0;
    if (most == 0 || r.kind != EVENT_NOTE) continue;
    held = static_cast<int>(std::remove_if(until, until + held, [&](uint32_t end) { return end <= r.at; }) - until);
    if (held >= most) {
      left.crowded++;
      for (int k = 1; k < held; k++) until[k - 1] = until[k];
      held--;
    }
    until[held++] = r.at + r.length;
  }
}

}  // namespace band
