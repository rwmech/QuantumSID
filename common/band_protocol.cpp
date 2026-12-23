/*
 * File: band_protocol.cpp
 * Description: Frames and messages of the band protocol, the bookkeeping of
 *   lost messages and held keys, and the arithmetic of bars and beats.
 * Status: complete for band protocol version 1, without loops
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "band_protocol.h"

#include <string.h>

#include "qsid_crc.h"
#include "qsid_protocol.h"

namespace band {
namespace {

using qsid::get_u16;
using qsid::get_u32;
using qsid::put_u16;
using qsid::put_u32;

uint64_t get_u64(const uint8_t *p) {
  return get_u32(p) | static_cast<uint64_t>(get_u32(p + 4)) << 32;
}
void put_u64(uint8_t *p, uint64_t v) {
  put_u32(p, static_cast<uint32_t>(v));
  put_u32(p + 4, static_cast<uint32_t>(v >> 32));
}

// Text in a field of fixed size, filled up with 0. Without the 0 at the end of `text`.
template <size_t N>
void put_text(uint8_t *p, const char (&text)[N]) {
  const size_t n = strnlen(text, N - 1);
  memcpy(p, text, n);
  memset(p + n, 0, N - 1 - n);
}
template <size_t N>
void get_text(const uint8_t *p, char (&text)[N]) {
  const size_t n = strnlen(reinterpret_cast<const char *>(p), N - 1);
  memcpy(text, p, n);
  memset(text + n, 0, N - n);
}

constexpr uint64_t kMaxClock = uint64_t{1} << 62;

bool tempo_is_fine(uint16_t tempo, uint8_t beats_in_bar) {
  return tempo >= kMinTempo && tempo <= kMaxTempo && beats_in_bar >= 1 &&
         beats_in_bar <= 32;
}

int64_t divide_down(int64_t a, int64_t b) { return a / b - (a % b < 0); }
int64_t divide_up(int64_t a, int64_t b) { return a / b + (a % b > 0); }
int64_t limit(int64_t v, int64_t most) { return v > most ? most : v < -most ? -most : v; }

bool starts_note(const uint8_t *msg) { return (msg[0] & 0xF0) == 0x90 && msg[2] != 0; }

bool same_key(const uint8_t *a, const uint8_t *b) {
  return (a[0] & 0xE0) == 0x80 && (b[0] & 0xE0) == 0x80 && (a[0] & 15) == (b[0] & 15) &&
         a[1] == b[1];
}

// Messages where only the newest value counts. A controller may be a button, so a
// press and its release both have to stay.
bool replaces(const uint8_t *old, const uint8_t *now) {
  if (old[0] != now[0]) return false;
  switch (now[0] & 0xF0) {
    case 0xD0:
    case 0xE0:
      return true;
    case 0xA0:
      return old[1] == now[1];
    case 0xB0:
      return old[1] == now[1] && now[1] < 120 && (old[2] < 64) == (now[2] < 64) &&
             (old[2] == 0) == (now[2] == 0);
    default:
      return false;
  }
}

// What a message does to the keys that are down, to the pedal, and to the pitch wheels: those
// come back to the middle by themselves, so one that is elsewhere is being held.
void apply(const uint8_t *msg, uint8_t (&down)[16][16], uint8_t &pedal,
           uint8_t &pedal_channel, uint16_t &bent) {
  const uint8_t channel = msg[0] & 15;
  const uint8_t bit = static_cast<uint8_t>(1 << (msg[1] & 7));
  uint8_t &byte = down[channel][msg[1] >> 3 & 15];
  if (starts_note(msg)) {
    byte |= bit;
    return;
  }
  switch (msg[0] & 0xF0) {
    case 0x80:
    case 0x90:
      byte = static_cast<uint8_t>(byte & ~bit);
      break;
    case 0xB0:
      if (msg[1] == 64) {
        pedal = msg[2];
        pedal_channel = channel;
      } else if (msg[1] == 120 || msg[1] == 123) {
        memset(down[channel], 0, sizeof(down[channel]));
      }
      break;
    case 0xE0: {
      const uint16_t wheel = static_cast<uint16_t>(1 << channel);
      const bool middle = msg[1] == 0 && msg[2] == 64;
      bent = static_cast<uint16_t>(middle ? bent & ~wheel : bent | wheel);
      break;
    }
    default:
      break;
  }
}

bool any_key(const uint8_t (&down)[16][16]) {
  for (const auto &channel : down) {
    for (const uint8_t byte : channel) {
      if (byte != 0) return true;
    }
  }
  return false;
}

}  // namespace

bool is_main_hotspot(const char *ssid) {
  const size_t n = strlen(kHotspotPrefix);
  if (strlen(ssid) != kHotspotNameLen || strncmp(ssid, kHotspotPrefix, n) != 0) return false;
  for (const char *c = ssid + n; *c != 0; c++) {
    if (!((*c >= '0' && *c <= '9') || (*c >= 'A' && *c <= 'F'))) return false;
  }
  return true;
}

// Frames ----------------------------------------------------------------------

size_t encode_frame(uint8_t type, uint32_t band, uint16_t seq, const uint8_t *content,
                    size_t len, uint8_t *out) {
  if (len > kMaxContent) return 0;
  if (len != 0) memmove(out + kHeaderSize, content, len);
  out[0] = 'Q';
  out[1] = 'B';
  out[2] = kVersion;
  out[3] = type;
  put_u32(out + 4, band);
  put_u16(out + 8, seq);
  put_u16(out + kHeaderSize + len, qsid::crc16(out, kHeaderSize + len));
  return kHeaderSize + len + 2;
}

Bad decode_frame(const uint8_t *data, size_t len, Frame &out) {
  if (len < 2 || data[0] != 'Q' || data[1] != 'B') return Bad::Magic;
  if (len < kHeaderSize + 2 || len > kMaxFrame) return Bad::Length;
  if (qsid::crc16(data, len - 2) != get_u16(data + len - 2)) return Bad::Crc;
  if (data[2] != kVersion) return Bad::Version;
  out.type = data[3];
  out.band = get_u32(data + 4);
  out.seq = get_u16(data + 8);
  out.content = data + kHeaderSize;
  out.len = len - kHeaderSize - 2;
  return Bad::Nothing;
}

bool Arrivals::take(uint16_t seq) {
  const uint16_t ahead = static_cast<uint16_t>(seq - last_);
  if (known_ && (ahead == 0 || ahead > 0xFFFF - kBack)) {
    repeated_++;
    return false;
  }
  if (known_ && ahead <= kAhead) lost_ += ahead - 1u;
  known_ = true;
  last_ = seq;
  good_++;
  return true;
}

// Finding each other ----------------------------------------------------------

namespace {
constexpr size_t kHereSize = 6 + kNameSize - 1 + kSsidSize - 1;
constexpr size_t kHelloSize = 21 + kNameSize - 1;
constexpr size_t kWelcomeSize = 12;
constexpr size_t kCallSize = kSsidSize - 1;
constexpr size_t kInviteSize = 8 + kSsidSize - 1;
constexpr size_t kPingSize = 26;
constexpr size_t kKeyboardSize = 5 + kKeyboardNameSize - 1;
constexpr size_t kBeatSize = 16;
constexpr size_t kTuneSize = 14;
constexpr size_t kTuneStateSize = 16 + sizeof(TuneState::name) - 1;
constexpr size_t kMidiTail = 18;
static_assert(2 + 5 * kMaxMidi + kMidiTail <= kMaxContent, "MIDI fits a frame");
static_assert(1 + 4 * kMaxValues <= kMaxContent, "the values fit a frame");
}  // namespace

size_t encode(const Here &in, uint8_t *out) {
  put_u32(out, in.run);
  out[4] = in.channel;
  out[5] = in.flags;
  put_text(out + 6, in.name);
  put_text(out + 6 + kNameSize - 1, in.ssid);
  return kHereSize;
}

bool decode(const uint8_t *p, size_t len, Here &out) {
  if (len < kHereSize) return false;
  out.run = get_u32(p);
  out.channel = p[4];
  out.flags = p[5];
  get_text(p + 6, out.name);
  get_text(p + 6 + kNameSize - 1, out.ssid);
  return out.channel >= 1 && out.channel <= 14;
}

size_t encode(const Hello &in, uint8_t *out) {
  memcpy(out, in.id, 6);
  out[6] = in.kind;
  out[7] = in.place;
  memcpy(out + 8, in.fw, 3);
  out[11] = in.channels;
  out[12] = in.voices;
  put_u16(out + 13, in.sounds);
  put_u16(out + 15, in.abilities);
  memcpy(out + 17, &in.ip, 4);
  put_text(out + 21, in.name);
  out[kHelloSize] = in.flags;
  return kHelloSize + 1;
}

bool decode(const uint8_t *p, size_t len, Hello &out) {
  if (len < kHelloSize) return false;
  memcpy(out.id, p, 6);
  out.kind = p[6];
  out.place = p[7];
  memcpy(out.fw, p + 8, 3);
  out.channels = p[11];
  out.voices = p[12];
  out.sounds = get_u16(p + 13);
  out.abilities = get_u16(p + 15);
  memcpy(&out.ip, p + 17, 4);
  get_text(p + 21, out.name);
  out.flags = len > kHelloSize ? p[kHelloSize] : 0;
  return out.place <= kMaxUnits;
}

size_t encode(const Welcome &in, uint8_t *out) {
  out[0] = in.place;
  put_u64(out + 1, in.clock);
  put_u16(out + 9, in.tempo);
  out[11] = in.beats_in_bar;
  out[kWelcomeSize] = in.flags;
  return kWelcomeSize + 1;
}

bool decode(const uint8_t *p, size_t len, Welcome &out) {
  if (len < kWelcomeSize) return false;
  out.place = p[0];
  out.clock = get_u64(p + 1);
  out.tempo = get_u16(p + 9);
  out.beats_in_bar = p[11];
  out.flags = len > kWelcomeSize ? p[kWelcomeSize] : 0;
  return out.place <= kMaxUnits && out.clock < kMaxClock &&
         tempo_is_fine(out.tempo, out.beats_in_bar);
}

size_t encode(const Call &in, uint8_t *out) {
  put_text(out, in.ssid);
  return kCallSize;
}

bool decode(const uint8_t *p, size_t len, Call &out) {
  if (len < kCallSize) return false;
  get_text(p, out.ssid);
  return is_main_hotspot(out.ssid);
}

size_t encode(const Invite &in, uint8_t *out) {
  memcpy(out, in.main, 6);
  out[6] = in.channel;
  out[7] = in.flags;
  put_text(out + 8, in.ssid);
  return kInviteSize;
}

bool decode(const uint8_t *p, size_t len, Invite &out) {
  if (len < kInviteSize) return false;
  memcpy(out.main, p, 6);
  out.channel = p[6];
  out.flags = p[7];
  get_text(p + 8, out.ssid);
  const uint8_t any = p[0] | p[1] | p[2] | p[3] | p[4] | p[5];
  return any != 0 && (p[0] & 1) == 0 && out.channel >= 1 && out.channel <= 14 &&
         is_main_hotspot(out.ssid);
}

size_t encode(const Bye &in, uint8_t *out) {
  out[0] = in.reason;
  return 1;
}

bool decode(const uint8_t *p, size_t len, Bye &out) {
  if (len < 1) return false;
  out.reason = p[0];
  return true;
}

size_t encode(const Port &in, uint8_t *out) {
  out[0] = in.use;
  return 1;
}

bool decode(const uint8_t *p, size_t len, Port &out) {
  if (len < 1 || p[0] > PORT_SEND) return false;
  out.use = p[0];
  return true;
}

size_t encode(const Ping &in, uint8_t *out) {
  out[0] = in.answer;
  put_u16(out + 1, in.number);
  put_u64(out + 3, in.sent_us);
  put_u32(out + 11, in.held_us);
  put_u64(out + 15, in.clock_us);
  put_u16(out + 23, in.notes);
  out[25] = in.played;
  return kPingSize;
}

bool decode(const uint8_t *p, size_t len, Ping &out) {
  if (len < kPingSize || p[0] > 1) return false;
  out.answer = p[0] != 0;
  out.number = get_u16(p + 1);
  out.sent_us = get_u64(p + 3);
  out.held_us = get_u32(p + 11);
  out.clock_us = get_u64(p + 15);
  out.notes = get_u16(p + 23);
  out.played = p[25];
  return true;
}

Ping answer(const Ping &ask, uint32_t held_us, uint64_t clock_us, uint16_t notes,
            uint8_t played) {
  return {true, ask.number, ask.sent_us, held_us, clock_us, notes, played};
}

bool delay_of(const Ping &answer, uint64_t now_us, uint32_t &one_way_us) {
  const uint64_t round = now_us - answer.sent_us;  // huge if it was sent later than now
  if (round > 10000000 || answer.held_us > round) return false;
  one_way_us = static_cast<uint32_t>((round - answer.held_us) / 2);
  return true;
}

// Notes -----------------------------------------------------------------------

size_t encode(const Midi &in, uint8_t *out) {
  const uint8_t count = in.count < kMaxMidi ? in.count : kMaxMidi;
  uint8_t *p = out;
  *p++ = in.flags;
  *p++ = count;
  for (int i = 0; i < count; i++, p += 5) {
    memcpy(p, in.event[i].msg, 3);
    put_u16(p + 3, in.event[i].age);
  }
  memcpy(p, in.keys, sizeof(in.keys));
  p[16] = in.pedal;
  p[17] = in.pedal_channel;
  return static_cast<size_t>(p + kMidiTail - out);
}

bool decode(const uint8_t *p, size_t len, Midi &out) {
  if (len < 2 || p[1] > kMaxMidi || len < 2u + 5u * p[1] + kMidiTail) return false;
  out.flags = p[0];
  out.count = p[1];
  p += 2;
  for (int i = 0; i < out.count; i++, p += 5) {
    if (p[0] < 0x80 || p[0] > 0xEF || p[1] > 127 || p[2] > 127) return false;
    memcpy(out.event[i].msg, p, 3);
    out.event[i].age = get_u16(p + 3);
  }
  memcpy(out.keys, p, sizeof(out.keys));
  out.pedal = p[16];
  out.pedal_channel = p[17];
  return out.pedal <= 127 && out.pedal_channel <= 15;
}

size_t encode(const Keyboard &in, uint8_t *out) {
  out[0] = in.plugged;
  put_u16(out + 1, in.vendor);
  put_u16(out + 3, in.product);
  put_text(out + 5, in.name);
  return kKeyboardSize;
}

bool decode(const uint8_t *p, size_t len, Keyboard &out) {
  if (len < kKeyboardSize || p[0] > 1) return false;
  out.plugged = p[0] != 0;
  out.vendor = get_u16(p + 1);
  out.product = get_u16(p + 3);
  get_text(p + 5, out.name);
  return true;
}

// Settings --------------------------------------------------------------------

bool is_settings_ask(const uint8_t *p, size_t len) { return len >= 1 && p[0] == 0; }

size_t encode(const SettingsAsk &in, uint8_t *out) {
  out[0] = 0;
  put_u16(out + 1, in.first);
  return 3;
}

bool decode(const uint8_t *p, size_t len, SettingsAsk &out) {
  if (len < 3 || p[0] != 0) return false;
  out.first = get_u16(p + 1);
  return true;
}

size_t encode(SettingsPage &in, uint8_t *out) {
  size_t at = 6;
  uint8_t packed = 0;
  for (; packed < in.count && packed < kMaxSettingRows; packed++) {
    const SettingRow &row = in.row[packed];
    const size_t n = strnlen(row.name, kSettingNameSize - 1);
    if (at + 10 + n > kMaxContent) break;
    uint8_t *p = out + at;
    put_u16(p, row.number);
    p[2] = row.kind;
    put_u16(p + 3, static_cast<uint16_t>(row.low));
    put_u16(p + 5, static_cast<uint16_t>(row.high));
    put_u16(p + 7, row.value);
    p[9] = static_cast<uint8_t>(n);
    memcpy(p + 10, row.name, n);
    at += 10 + n;
  }
  in.count = packed;
  out[0] = 1;
  put_u16(out + 1, in.total);
  put_u16(out + 3, in.first);
  out[5] = packed;
  return at;
}

bool decode(const uint8_t *p, size_t len, SettingsPage &out) {
  if (len < 6 || p[0] != 1 || p[5] > kMaxSettingRows) return false;
  out.total = get_u16(p + 1);
  out.first = get_u16(p + 3);
  out.count = p[5];
  if (out.count != 0 && out.first + out.count > out.total) return false;
  size_t at = 6;
  for (int i = 0; i < out.count; i++) {
    SettingRow &row = out.row[i];
    if (len - at < 10) return false;
    const uint8_t *q = p + at;
    const size_t n = q[9];
    if (n >= kSettingNameSize || len - at < 10 + n) return false;
    row.number = get_u16(q);
    row.kind = q[2];
    row.low = static_cast<int16_t>(get_u16(q + 3));
    row.high = static_cast<int16_t>(get_u16(q + 5));
    row.value = get_u16(q + 7);
    memcpy(row.name, q + 10, n);
    memset(row.name + n, 0, kSettingNameSize - n);
    const int span = row.high - row.low;
    if (row.kind > SETTING_LEVEL || span < 0 || span > kFullValue) {
      // Nobody can use that one. It keeps its place, so that the rest of the list can be read
      row = SettingRow();
      row.kind = kNoSetting;
      at += 10 + n;
      continue;
    }
    // A unit with a bug may say a value above its own span. Refused, that page would never come
    // and the unit would have no list at all, so the value is taken as the highest instead, as
    // in CHANGED. docs/band-protocol.md, "Settings"
    if (row.value > span) row.value = static_cast<uint16_t>(span);
    at += 10 + n;
  }
  return true;
}

size_t encode(const Values &in, uint8_t *out) {
  const uint8_t count = in.count < kMaxValues ? in.count : kMaxValues;
  out[0] = count;
  for (int i = 0; i < count; i++) {
    put_u16(out + 1 + 4 * i, in.at[i].number);
    put_u16(out + 3 + 4 * i, in.at[i].value);
  }
  return 1 + 4u * count;
}

bool decode(const uint8_t *p, size_t len, Values &out, bool changed) {
  if (len < 1 || p[0] > kMaxValues || len < 1 + 4u * p[0]) return false;
  out.count = p[0];
  for (int i = 0; i < out.count; i++) {
    out.at[i].number = get_u16(p + 1 + 4 * i);
    out.at[i].value = get_u16(p + 3 + 4 * i);
    if (out.at[i].value > kFullValue) {
      if (!changed) return false;
      out.at[i].value = kFullValue;
    }
  }
  return true;
}

uint16_t value_at(int position, int low, int high) {
  if (high <= low || position <= 0) return 0;
  if (position > kFullValue) position = kFullValue;
  return static_cast<uint16_t>((int64_t{position} * (high - low) + kFullValue / 2) /
                               kFullValue);
}

int position_of(uint16_t value, int low, int high) {
  if (high <= low) return 0;
  const int span = high - low;
  if (value >= span) return kFullValue;
  return static_cast<int>((int64_t{value} * kFullValue + span / 2) / span);
}

// Time ------------------------------------------------------------------------

size_t encode(const Beat &in, uint8_t *out) {
  out[0] = in.running;
  put_u64(out + 1, in.clock);
  put_u32(out + 9, in.number);
  put_u16(out + 13, in.tempo);
  out[15] = in.beats_in_bar;
  return kBeatSize;
}

bool decode(const uint8_t *p, size_t len, Beat &out) {
  if (len < kBeatSize || p[0] > 1) return false;
  out.running = p[0] != 0;
  out.clock = get_u64(p + 1);
  out.number = get_u32(p + 9);
  out.tempo = get_u16(p + 13);
  out.beats_in_bar = p[15];
  return out.clock < kMaxClock && tempo_is_fine(out.tempo, out.beats_in_bar);
}

// A beat takes 6e9 / tempo microseconds, so a tick takes 6250000 / tempo. The limits
// keep the products inside 64 bits: 3 years of microseconds, 4 years of ticks.
int64_t BarClock::ticks_at(uint64_t clock) const {
  const int64_t since = limit(static_cast<int64_t>(clock - beat_.clock), 100000000000000);
  return int64_t{beat_.number} * kTicks + divide_down(since * beat_.tempo, 6250000);
}

uint64_t BarClock::clock_at(int64_t ticks) const {
  const int64_t since = limit(ticks - int64_t{beat_.number} * kTicks, 1000000000000);
  const int64_t at =
      static_cast<int64_t>(beat_.clock) + divide_up(since * 6250000, beat_.tempo);
  return at > 0 ? static_cast<uint64_t>(at) : 0;
}

int64_t BarClock::bar_at(uint64_t clock) const {
  return divide_down(ticks_at(clock), ticks_in_bar());
}

int64_t BarClock::next_bar_at(uint64_t clock) const {
  const int64_t bar = bar_at(clock);
  return clock_of_bar(bar) >= clock ? bar : bar + 1;
}

// Tunes -----------------------------------------------------------------------

size_t encode(const Tune &in, uint8_t *out) {
  out[0] = in.action;
  out[1] = in.song;
  put_u32(out + 2, in.id);
  put_u64(out + 6, in.clock);
  return kTuneSize;
}

bool decode(const uint8_t *p, size_t len, Tune &out) {
  if (len < kTuneSize) return false;
  out.action = p[0];
  out.song = p[1];
  out.id = get_u32(p + 2);
  out.clock = get_u64(p + 6);
  return out.action <= TUNE_RESUME && out.clock < kMaxClock;
}

size_t encode(const TuneState &in, uint8_t *out) {
  out[0] = in.phase;
  out[1] = in.song;
  out[2] = in.songs;
  out[3] = in.voices;
  put_u32(out + 4, in.id);
  put_u32(out + 8, in.position_ms);
  put_u32(out + 12, in.length_ms);
  put_text(out + 16, in.name);
  return kTuneStateSize;
}

bool decode(const uint8_t *p, size_t len, TuneState &out) {
  if (len < kTuneStateSize) return false;
  out.phase = p[0];
  out.song = p[1];
  out.songs = p[2];
  out.voices = p[3];
  out.id = get_u32(p + 4);
  out.position_ms = get_u32(p + 8);
  out.length_ms = get_u32(p + 12);
  get_text(p + 16, out.name);
  return out.phase <= TUNE_WAITING && out.voices <= 7;
}

// Keys, main board ------------------------------------------------------------

bool KeySender::add(const uint8_t *msg, size_t len, int64_t now_us) {
  if (len < 1 || msg[0] < 0x80 || msg[0] > 0xEF) return true;
  const Waiting w = {{msg[0], static_cast<uint8_t>(len > 1 ? msg[1] & 127 : 0),
                      static_cast<uint8_t>(len > 2 ? msg[2] & 127 : 0)},
                     now_us};
  apply(w.msg, down_, pedal_, pedal_channel_, bent_);
  if (count_ > 0 && replaces(queue_[count_ - 1].msg, w.msg)) {
    queue_[count_ - 1] = w;
    return true;
  }
  if (count_ == kRoom) {
    dropped_++;
    return false;
  }
  queue_[count_++] = w;
  return true;
}

void KeySender::let_go() {
  count_ = flying_count_ = 0;
  memset(down_, 0, sizeof(down_));
  pedal_ = 0;
  bent_ = 0;
  rest_ = true;
}

bool KeySender::holding() const { return pedal_ != 0 || bent_ != 0 || any_key(down_); }

bool KeySender::due(int64_t now_us) const {
  const int64_t since = now_us - last_;
  if (failures_ > 0 && since < kFirstRetryUs << (failures_ - 1)) return false;
  return count_ > 0 || rest_ || (holding() && since >= int64_t{kKeysEveryMs} * 1000);
}

void KeySender::make(int64_t now_us, Midi &out) {
  out = Midi();
  out.flags = rest_ ? MIDI_REST : 0;
  flying_rest_ = rest_;
  rest_ = false;
  flying_count_ = 0;
  int used = 0;
  for (; used < count_ && flying_count_ < kMaxMidi; used++) {
    const Waiting &w = queue_[used];
    const int64_t age = now_us - w.at;
    if (starts_note(w.msg) && age > kStaleUs) {
      dropped_++;
      continue;
    }
    MidiEvent &e = out.event[out.count++];
    memcpy(e.msg, w.msg, 3);
    e.age = static_cast<uint16_t>(age < 0 ? 0 : age > 6553500 ? 65535 : age / 100);
    flying_[flying_count_++] = w;
  }
  count_ -= used;
  memmove(queue_, queue_ + used, sizeof(queue_[0]) * static_cast<size_t>(count_));
  for (const auto &channel : down_) {
    for (size_t i = 0; i < sizeof(out.keys); i++) out.keys[i] |= channel[i];
  }
  out.pedal = pedal_;
  out.pedal_channel = pedal_channel_;
  last_ = now_us;
}

void KeySender::sent(bool arrived) {
  if (arrived) {
    failures_ = 0;
    flying_count_ = 0;
    flying_rest_ = false;
    return;
  }
  if (failures_ < kMostRetries) failures_++;
  rest_ = rest_ || flying_rest_;
  int back = 0;
  for (int i = 0; i < flying_count_; i++) {
    // A press is not sent again, so the release before it must not be either: if the message
    // did arrive, that would end a key that is held.
    bool pressed = starts_note(flying_[i].msg);
    for (int k = i + 1; k < flying_count_ && !pressed; k++) {
      pressed = starts_note(flying_[k].msg) && same_key(flying_[i].msg, flying_[k].msg);
    }
    if (!pressed) flying_[back++] = flying_[i];
  }
  if (back > kRoom - count_) {
    dropped_ += static_cast<uint32_t>(back - (kRoom - count_));
    back = kRoom - count_;
  }
  memmove(queue_ + back, queue_, sizeof(queue_[0]) * static_cast<size_t>(count_));
  memcpy(queue_, flying_, sizeof(queue_[0]) * static_cast<size_t>(back));
  count_ += back;
  flying_count_ = 0;
}

// Keys, unit ------------------------------------------------------------------

void KeyReceiver::forget() {
  memset(down_, 0, sizeof(down_));
  pedal_ = 0;
  bent_ = 0;
}

void KeyReceiver::message(const Midi &midi, int64_t now_us, Out &out) {
  last_ = now_us;
  if (midi.flags & MIDI_REST) {
    out.gone();
    forget();
    present_ = false;
  }
  present_ = present_ || midi.count != 0 || !(midi.flags & MIDI_REST);
  for (int i = 0; i < midi.count && i < kMaxMidi; i++) {
    apply(midi.event[i].msg, down_, pedal_, pedal_channel_, bent_);
    out.midi(midi.event[i].msg, midi.event[i].age);
  }
  for (int channel = 0; channel < 16; channel++) {
    for (int i = 0; i < 16; i++) {
      const uint8_t lost = static_cast<uint8_t>(down_[channel][i] & ~midi.keys[i]);
      for (int bit = 0; bit < 8; bit++) {
        if (lost >> bit & 1) {
          const uint8_t end[3] = {static_cast<uint8_t>(0x80 | channel),
                                  static_cast<uint8_t>(i * 8 + bit), 0};
          out.midi(end, 0);
          repaired_++;
        }
      }
      down_[channel][i] = static_cast<uint8_t>(down_[channel][i] & midi.keys[i]);
    }
  }
  if (midi.pedal != pedal_) {
    // Up goes to the channel where it is down
    const uint8_t channel = midi.pedal == 0 ? pedal_channel_ : midi.pedal_channel;
    const uint8_t moved[3] = {static_cast<uint8_t>(0xB0 | (channel & 15)), 64, midi.pedal};
    out.midi(moved, 0);
    pedal_ = midi.pedal;
    pedal_channel_ = channel & 15;
    repaired_++;
  }
}

bool KeyReceiver::holding() const { return pedal_ != 0 || bent_ != 0 || any_key(down_); }

void KeyReceiver::tick(int64_t now_us, Out &out) {
  if (holding() && now_us - last_ > int64_t{kKeysGoneMs} * 1000) {
    out.rest();
    forget();
    timeouts_++;
  }
}

void KeyReceiver::leave(Out &out) {
  if (present_ || holding()) out.gone();
  forget();
  present_ = false;
}

}  // namespace band
