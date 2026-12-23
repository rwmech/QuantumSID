/*
 * File: test_band.cpp
 * Description: Tests for common/band_protocol: frames, every message, hostile
 *   input, lost and repeated messages, held keys over a bad radio, and bars.
 * Status: complete for band protocol version 1, without loops
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>

#include <deque>
#include <vector>

#include "band_protocol.h"
#include "qsid_crc.h"
#include "test.h"

using namespace band;

namespace {

using Bytes = std::vector<uint8_t>;

// Text of any length up to the limit, the limit itself often.
template <size_t N>
void random_text(test::Random &random, char (&out)[N]) {
  memset(out, 0, N);
  const uint32_t n = random.below(3) == 0 ? N - 1 : random.below(N);
  for (uint32_t i = 0; i < n; i++) out[i] = static_cast<char>(1 + random.below(255));
}

// Encodes and reads it back. Every shorter length has to be refused, nothing may be
// written outside, and encoding what was read has to give the same bytes again. The last
// bytes may have come later: an older board sends the message without them.
template <typename T>
T there_and_back(T in, size_t came_later = 0) {
  uint8_t buffer[kMaxContent + 64];
  memset(buffer, 0xA5, sizeof(buffer));
  const size_t len = encode(in, buffer + 32);
  CHECK(len <= kMaxContent);
  for (size_t i = 0; i < 32; i++) CHECK_EQ(buffer[i], 0xA5);
  for (size_t i = 32 + len; i < sizeof(buffer); i++) CHECK_EQ(buffer[i], 0xA5);
  for (size_t shorter = 0; shorter + came_later < len; shorter++) {
    Bytes part(buffer + 32, buffer + 32 + shorter);
    part.resize(kMaxContent + 64, 0);  // zeros behind it, which would pass as values
    T ignored = T();
    CHECK(!decode(part.data(), shorter, ignored));
  }
  T longer = T();
  CHECK(decode(buffer + 32, len + 5, longer));  // a later version may add something
  T out;
  memset(static_cast<void *>(&out), 0xA5, sizeof(out));  // what is there before must not show
  CHECK(decode(buffer + 32, len, out));
  uint8_t again[kMaxContent] = {};
  CHECK_EQ(encode(out, again), len);
  CHECK(memcmp(again, buffer + 32, len) == 0);
  return out;
}

struct Played : KeyReceiver::Out {
  std::vector<Bytes> all;
  std::vector<uint16_t> ages;
  bool sounds[16][128] = {};
  int pedal = 0;
  int rests = 0, gones = 0;
  void silence() {
    memset(sounds, 0, sizeof(sounds));
    pedal = 0;
  }
  void midi(const uint8_t msg[3], uint16_t age) override {
    all.push_back({msg[0], msg[1], msg[2]});
    ages.push_back(age);
    const int kind = msg[0] & 0xF0;
    if (kind == 0x90 && msg[2]) sounds[msg[0] & 15][msg[1]] = true;
    if (kind == 0x80 || (kind == 0x90 && !msg[2])) sounds[msg[0] & 15][msg[1]] = false;
    if (kind == 0xB0 && msg[1] == 64) pedal = msg[2];
  }
  void rest() override {
    rests++;
    silence();
  }
  void gone() override {
    gones++;
    silence();
  }
  int sounding() const {
    int n = 0;
    for (const auto &channel : sounds) {
      for (const bool on : channel) n += on;
    }
    return n;
  }
};

void press(KeySender &sender, int status, int d1, int d2, int64_t now) {
  const uint8_t msg[3] = {static_cast<uint8_t>(status), static_cast<uint8_t>(d1),
                          static_cast<uint8_t>(d2)};
  sender.add(msg, 3, now);
}

void hold(Midi &midi, int key, bool down) {
  const uint8_t bit = static_cast<uint8_t>(1 << key % 8);
  midi.keys[key / 8] = static_cast<uint8_t>(down ? midi.keys[key / 8] | bit
                                                 : midi.keys[key / 8] & ~bit);
}

Beat beat(uint64_t clock, uint32_t number, uint16_t tempo, uint8_t in_bar = 4) {
  return {true, clock, number, tempo, in_bar};
}

// Encodes it and says whether the other end takes it.
template <typename T>
bool accepted(T in) {
  uint8_t content[kMaxContent];
  const size_t len = encode(in, content);
  T out = T();
  return decode(content, len, out);
}

}  // namespace

TEST(band_frame_known) {
  // As written in docs/band-protocol.md. A change here cuts off boards that are out there.
  const uint8_t content[2] = {0xAA, 0x55};
  uint8_t out[kMaxFrame];
  CHECK_EQ(encode_frame(MSG_BEAT, 0x12345678, 0x0102, content, 2, out), 14);
  const uint8_t want[12] = {'Q',  'B',  1,    0x30, 0x78, 0x56,
                            0x34, 0x12, 0x02, 0x01, 0xAA, 0x55};
  CHECK(memcmp(out, want, sizeof(want)) == 0);
  CHECK_EQ(out[12] | out[13] << 8, qsid::crc16(want, sizeof(want)));
  Frame frame;
  CHECK(decode_frame(out, 14, frame) == Bad::Nothing);
  CHECK_EQ(frame.type, MSG_BEAT);
  CHECK_EQ(frame.band, 0x12345678);
  CHECK_EQ(frame.seq, 0x0102);
  CHECK_EQ(frame.len, 2);
  CHECK(memcmp(frame.content, content, 2) == 0);
}

TEST(band_frame_sizes) {
  uint8_t content[kMaxContent + 1] = {}, out[kMaxFrame + 8];
  memset(out, 0xA5, sizeof(out));
  CHECK_EQ(encode_frame(1, 1, 1, content, kMaxContent + 1, out), 0);
  CHECK_EQ(out[0], 0xA5);
  CHECK_EQ(encode_frame(1, 1, 1, content, kMaxContent, out), 250);
  for (size_t i = kMaxFrame; i < sizeof(out); i++) CHECK_EQ(out[i], 0xA5);
  Frame frame;
  CHECK(decode_frame(out, kMaxFrame, frame) == Bad::Nothing);
  CHECK_EQ(encode_frame(1, 1, 1, nullptr, 0, out), kHeaderSize + 2);
  CHECK(decode_frame(out, kHeaderSize + 2, frame) == Bad::Nothing);
  CHECK_EQ(frame.len, 0);
  // Content that is in its place already
  memcpy(out + kHeaderSize, "hello", 5);
  CHECK_EQ(encode_frame(1, 1, 1, out + kHeaderSize, 5, out), kHeaderSize + 7);
  CHECK(memcmp(out + kHeaderSize, "hello", 5) == 0);
}

TEST(band_frame_refuses) {
  uint8_t good[kMaxFrame];
  const uint8_t content[4] = {1, 2, 3, 4};
  const size_t len = encode_frame(MSG_HERE, 7, 9, content, 4, good);
  Frame frame;
  for (size_t i = 0; i < len; i++) {  // any single bit, whichever field it is in
    for (int bit = 0; bit < 8; bit++) {
      uint8_t bad[kMaxFrame];
      memcpy(bad, good, len);
      bad[i] = static_cast<uint8_t>(bad[i] ^ 1 << bit);
      CHECK(decode_frame(bad, len, frame) != Bad::Nothing);
    }
  }
  for (size_t n = 0; n < len; n++) CHECK(decode_frame(good, n, frame) != Bad::Nothing);
  // Another version with a good CRC is told apart from damage
  uint8_t later[kMaxFrame];
  memcpy(later, good, len);
  later[2] = 2;
  const uint16_t crc = qsid::crc16(later, len - 2);
  later[len - 2] = static_cast<uint8_t>(crc);
  later[len - 1] = static_cast<uint8_t>(crc >> 8);
  CHECK(decode_frame(later, len, frame) == Bad::Version);
  later[0] = 'q';
  CHECK(decode_frame(later, len, frame) == Bad::Magic);
  Bytes huge(1500, 0);
  memcpy(huge.data(), good, len);
  CHECK(decode_frame(huge.data(), huge.size(), frame) == Bad::Length);
}

TEST(band_messages_there_and_back) {
  test::Random random(42);
  for (int round = 0; round < 200; round++) {
    const uint32_t a = random.next(), b = random.next();
    const uint16_t c = static_cast<uint16_t>(random.next());
    const uint64_t clock = (uint64_t{a} << 29) ^ b;
    const uint16_t tempo =
        static_cast<uint16_t>(kMinTempo + random.below(kMaxTempo - kMinTempo + 1));
    const uint8_t in_bar = static_cast<uint8_t>(1 + random.below(32));

    Here here = {a, static_cast<uint8_t>(1 + random.below(14)), random.byte(), {}, {}};
    random_text(random, here.name);
    random_text(random, here.ssid);
    const Here here2 = there_and_back(here);
    CHECK_EQ(here2.run, a);
    CHECK_EQ(here2.channel, here.channel);
    CHECK_EQ(here2.flags, here.flags);
    CHECK(memcmp(here2.name, here.name, sizeof(here.name)) == 0);
    CHECK(memcmp(here2.ssid, here.ssid, sizeof(here.ssid)) == 0);

    Hello hello = {{1, 2, 3, 4, 5, random.byte()}, UNIT_SID, 8, {9, 8, random.byte()},
                   16, 3, c, static_cast<uint16_t>(a), b, {}, random.byte()};
    random_text(random, hello.name);
    const Hello hello2 = there_and_back(hello, 1);
    CHECK(memcmp(hello2.id, hello.id, 6) == 0);
    CHECK_EQ(hello2.kind, UNIT_SID);
    CHECK_EQ(hello2.place, 8);
    CHECK(memcmp(hello2.fw, hello.fw, 3) == 0);
    CHECK_EQ(hello2.channels, 16);
    CHECK_EQ(hello2.voices, 3);
    CHECK_EQ(hello2.sounds, c);
    CHECK_EQ(hello2.abilities, hello.abilities);
    CHECK_EQ(hello2.ip, b);
    CHECK_EQ(hello2.flags, hello.flags);
    CHECK(memcmp(hello2.name, hello.name, sizeof(hello.name)) == 0);

    const Welcome welcome = there_and_back(Welcome{3, clock, tempo, in_bar, random.byte()}, 1);
    CHECK_EQ(welcome.place, 3);
    CHECK_EQ(welcome.clock, clock);
    CHECK_EQ(welcome.tempo, tempo);
    CHECK_EQ(welcome.beats_in_bar, in_bar);

    const Call call = there_and_back(Call{"QuantumBand-12AF"});
    CHECK(strcmp(call.ssid, "QuantumBand-12AF") == 0);
    const Invite invite = {{2, 1, 2, 3, random.byte(), random.byte()},
                           static_cast<uint8_t>(1 + random.below(14)), random.byte(), "QuantumBand-0000"};
    const Invite invite2 = there_and_back(invite);
    CHECK(memcmp(invite2.main, invite.main, 6) == 0);
    CHECK_EQ(invite2.channel, invite.channel);
    CHECK_EQ(invite2.flags, invite.flags);
    CHECK(strcmp(invite2.ssid, invite.ssid) == 0);

    const Beat beat2 = there_and_back(Beat{round % 2 == 0, clock, b, tempo, in_bar});
    CHECK_EQ(beat2.running, round % 2 == 0);
    CHECK_EQ(beat2.clock, clock);
    CHECK_EQ(beat2.number, b);
    CHECK_EQ(beat2.tempo, tempo);
    CHECK_EQ(beat2.beats_in_bar, in_bar);

    CHECK_EQ(there_and_back(Bye{2}).reason, 2);
    const uint8_t use = static_cast<uint8_t>(random.below(3));
    CHECK_EQ(there_and_back(Port{use}).use, use);
    CHECK_EQ(there_and_back(Port{PORT_SEND}).use, PORT_SEND);
    Port port = {};
    const uint8_t unknown = 3;
    CHECK(!decode(&unknown, 1, port));

    const Ping ping = there_and_back(Ping{true, c, clock, b, clock + 5, 60000, 21});
    CHECK(ping.answer);
    CHECK_EQ(ping.number, c);
    CHECK_EQ(ping.sent_us, clock);
    CHECK_EQ(ping.held_us, b);
    CHECK_EQ(ping.clock_us, clock + 5);
    CHECK_EQ(ping.notes, 60000);
    CHECK_EQ(ping.played, 21);

    Midi midi = {};
    midi.flags = random.byte();
    midi.count = static_cast<uint8_t>(random.below(kMaxMidi + 1));
    for (int i = 0; i < midi.count; i++) {
      midi.event[i] = {{static_cast<uint8_t>(0x80 + random.below(0x70)),
                        static_cast<uint8_t>(random.below(128)),
                        static_cast<uint8_t>(random.below(128))},
                       static_cast<uint16_t>(random.next())};
    }
    for (uint8_t &keys : midi.keys) keys = random.byte();
    midi.pedal = static_cast<uint8_t>(random.below(128));
    midi.pedal_channel = static_cast<uint8_t>(random.below(16));
    const Midi midi2 = there_and_back(midi);
    CHECK_EQ(midi2.flags, midi.flags);
    CHECK_EQ(midi2.count, midi.count);
    for (int i = 0; i < midi.count; i++) {
      CHECK(memcmp(midi2.event[i].msg, midi.event[i].msg, 3) == 0);
      CHECK_EQ(midi2.event[i].age, midi.event[i].age);
    }
    CHECK(memcmp(midi2.keys, midi.keys, 16) == 0);
    CHECK_EQ(midi2.pedal, midi.pedal);
    CHECK_EQ(midi2.pedal_channel, midi.pedal_channel);

    Keyboard keyboard = {round % 2 == 0, c, static_cast<uint16_t>(a), {}};
    random_text(random, keyboard.name);
    const Keyboard keyboard2 = there_and_back(keyboard);
    CHECK_EQ(keyboard2.plugged, keyboard.plugged);
    CHECK_EQ(keyboard2.vendor, keyboard.vendor);
    CHECK_EQ(keyboard2.product, keyboard.product);
    CHECK(memcmp(keyboard2.name, keyboard.name, sizeof(keyboard.name)) == 0);

    CHECK_EQ(there_and_back(SettingsAsk{c}).first, c);

    Values values = {};
    values.count = static_cast<uint8_t>(random.below(kMaxValues + 1));
    for (int i = 0; i < values.count; i++) {
      values.at[i] = {static_cast<uint16_t>(random.next()),
                      static_cast<uint16_t>(random.below(kFullValue + 1))};
    }
    const Values values2 = there_and_back(values);
    CHECK_EQ(values2.count, values.count);
    for (int i = 0; i < values.count; i++) {
      CHECK_EQ(values2.at[i].number, values.at[i].number);
      CHECK_EQ(values2.at[i].value, values.at[i].value);
    }

    const Tune tune = there_and_back(Tune{TUNE_PAUSE, 7, b, clock});
    CHECK_EQ(tune.action, TUNE_PAUSE);
    CHECK_EQ(tune.song, 7);
    CHECK_EQ(tune.id, b);
    CHECK_EQ(tune.clock, clock);

    TuneState state = {TUNE_PLAYING, 2, 9, 5, a, b, c, {}};
    random_text(random, state.name);
    const TuneState state2 = there_and_back(state);
    CHECK_EQ(state2.phase, TUNE_PLAYING);
    CHECK_EQ(state2.song, 2);
    CHECK_EQ(state2.songs, 9);
    CHECK_EQ(state2.voices, 5);
    CHECK_EQ(state2.id, a);
    CHECK_EQ(state2.position_ms, b);
    CHECK_EQ(state2.length_ms, c);
    CHECK(memcmp(state2.name, state.name, sizeof(state.name)) == 0);
  }
}

// A value above the span of its row, from a unit with a bug, is taken as the highest, and the rest
// of the page with it. A row whose span itself is wrong still makes the page bad.
TEST(band_settings_page_value_above_its_span) {
  SettingsPage page = {};
  page.total = 3;
  page.count = 3;
  const int16_t low[3] = {-64, 0, 10}, high[3] = {63, 255, 10};
  const uint16_t value[3] = {200, 17, 1};
  for (int i = 0; i < 3; i++) {
    page.row[i].number = static_cast<uint16_t>(SET_OWN + i);
    page.row[i].kind = SETTING_VALUE;
    page.row[i].low = low[i];
    page.row[i].high = high[i];
    page.row[i].value = value[i];
    snprintf(page.row[i].name, sizeof page.row[i].name, "Row %d", i);
  }
  uint8_t content[kMaxContent];
  const size_t len = encode(page, content);
  SettingsPage back;
  if (!CHECK(decode(content, len, back)) || !CHECK_EQ(back.count, 3)) return;
  CHECK_EQ(back.row[0].value, 127);
  CHECK_EQ(back.row[1].value, 17);
  CHECK_EQ(back.row[2].value, 0);
  CHECK_EQ(back.row[2].low, 10);
  // A row nobody can use is none, and those around it stay
  const auto only_that_one_is_gone = [&] {
    if (!CHECK(decode(content, encode(page, content), back)) || !CHECK_EQ(back.count, 3)) return;
    CHECK_EQ(back.row[1].kind, kNoSetting);
    CHECK_EQ(back.row[1].number, 0);
    CHECK_EQ(back.row[1].name[0], 0);
    CHECK_EQ(back.row[0].value, 127);
    CHECK_EQ(back.row[2].number, SET_OWN + 2);
    CHECK_EQ(back.row[2].kind, SETTING_VALUE);
    CHECK(strcmp(back.row[2].name, "Row 2") == 0);
  };
  page.row[1].high = -1;  // below its lowest
  only_that_one_is_gone();
  page.row[1].high = kFullValue + 1;
  only_that_one_is_gone();
  page.row[1].high = 255;
  page.row[1].kind = SETTING_LEVEL + 1;
  only_that_one_is_gone();
}

TEST(band_settings_pages) {
  // A list of 150 comes over whole, in pages that fit, with names of any length.
  std::vector<SettingRow> list;
  test::Random random(7);
  for (int i = 0; i < 150; i++) {
    SettingRow row = {};
    row.number = static_cast<uint16_t>(SET_OWN + i * 3);
    row.kind = static_cast<uint8_t>(i % 5);
    const int low = static_cast<int>(random.below(40000)) - 20000;
    const int span = static_cast<int>(random.below(12000));
    row.low = static_cast<int16_t>(low);
    row.high = static_cast<int16_t>(low + span);
    row.value = static_cast<uint16_t>(random.below(span + 1));
    random_text(random, row.name);
    list.push_back(row);
  }
  size_t got = 0;
  for (int pages = 0; got < list.size() && pages < 150; pages++) {
    SettingsPage page = {};
    page.total = static_cast<uint16_t>(list.size());
    page.first = static_cast<uint16_t>(got);
    while (page.count < kMaxSettingRows && got + page.count < list.size()) {
      page.row[page.count] = list[got + page.count];
      page.count++;
    }
    uint8_t content[kMaxContent + 8];
    memset(content, 0xA5, sizeof(content));
    const size_t len = encode(page, content);
    CHECK(len <= kMaxContent);
    for (size_t i = kMaxContent; i < sizeof(content); i++) CHECK_EQ(content[i], 0xA5);
    if (!CHECK(page.count > 0)) return;
    SettingsPage back;
    for (size_t shorter = 0; shorter < len; shorter++) CHECK(!decode(content, shorter, back));
    if (!CHECK(decode(content, len, back))) return;
    CHECK(!is_settings_ask(content, len));
    CHECK_EQ(back.total, list.size());
    CHECK_EQ(back.first, got);
    CHECK_EQ(back.count, page.count);
    for (int i = 0; i < back.count; i++) {
      const SettingRow &want = list[got + i];
      CHECK_EQ(back.row[i].number, want.number);
      CHECK_EQ(back.row[i].kind, want.kind);
      CHECK_EQ(back.row[i].low, want.low);
      CHECK_EQ(back.row[i].high, want.high);
      CHECK_EQ(back.row[i].value, want.value);
      CHECK(memcmp(back.row[i].name, want.name, sizeof(want.name)) == 0);
    }
    got += back.count;
  }
  CHECK_EQ(got, list.size());
  uint8_t ask[kMaxContent];
  CHECK(is_settings_ask(ask, encode(SettingsAsk{5}, ask)));
}

TEST(band_fixed_numbers) {
  // Main boards store the numbers, and units look for the name.
  CHECK_EQ(SET_VOLUME, 1);
  CHECK_EQ(SET_MUTE, 2);
  CHECK_EQ(SET_VOICE1, 3);
  CHECK_EQ(SET_VOICE3, 5);
  CHECK_EQ(SET_SHARES_PORT, 6);  // the switch "Band uses the keyboard here"
  CHECK_EQ(SET_SKIN, 7);
  CHECK_EQ(SET_OWN, 16);
  CHECK_EQ(MSG_CALL, 6);
  CHECK_EQ(MSG_INVITE, 7);
  CHECK_EQ(BYE_ELSEWHERE, 3);
  CHECK_EQ(MSG_PORT, 0x12);
  CHECK_EQ(CAN_PORT, 64);
  CHECK_EQ(PORT_COPY, 1);
  CHECK_EQ(PORT_SEND, 2);
  CHECK(is_main_hotspot("QuantumBand-12AF"));
  CHECK(!is_main_hotspot("QuantumBand-12af"));
  CHECK(!is_main_hotspot("QuantumBand-12A"));
  CHECK(!is_main_hotspot("QuantumBand-12AF0"));
  CHECK(!is_main_hotspot("QuantumSID-12AF"));
  CHECK(!is_main_hotspot(""));
}

TEST(band_flags_of_an_older_board) {
  // It sends HELLO and WELCOME without the last byte, and that counts as nothing said
  uint8_t content[kMaxContent];
  Hello hello = {};
  hello.flags = HELLO_FREE;
  size_t len = encode(hello, content);
  CHECK(decode(content, len, hello) && hello.flags == HELLO_FREE);
  CHECK(decode(content, len - 1, hello) && hello.flags == 0);
  CHECK(!decode(content, len - 2, hello));
  Welcome welcome = {1, 0, 12000, 4, JOIN_FOR_NOW};
  len = encode(welcome, content);
  CHECK(decode(content, len, welcome) && welcome.flags == JOIN_FOR_NOW);
  CHECK(decode(content, len - 1, welcome) && welcome.flags == 0);
  CHECK(!decode(content, len - 2, welcome));
}

TEST(band_values_refused) {
  CHECK(accepted(Here{1, 14, 0, "", ""}));
  CHECK(!accepted(Here{1, 15, 0, "", ""}));
  CHECK(!accepted(Here{1, 0, 0, "", ""}));

  CHECK(accepted(beat(1, 1, 12000)));
  CHECK(!accepted(beat(1, 1, 0)));  // would be divided by
  CHECK(!accepted(beat(1, 1, kMaxTempo + 1)));
  CHECK(!accepted(beat(1, 1, 12000, 0)));
  CHECK(!accepted(beat(~uint64_t{0}, 1, 12000)));
  CHECK(!accepted(Welcome{9, 0, 12000, 4}));
  CHECK(!accepted(Welcome{1, 0, 0, 4}));
  CHECK(!accepted(Tune{TUNE_RESUME + 1, 0, 0, 0}));
  CHECK(!accepted(Call{"Somebody else"}));
  CHECK(!accepted(Call{""}));
  const Invite good = {{2, 0, 0, 0, 0, 1}, 6, 0, "QuantumBand-12AF"};
  CHECK(accepted(good));
  for (int wrong = 0; wrong < 5; wrong++) {
    Invite invite = good;
    if (wrong == 0) invite.channel = 0;
    if (wrong == 1) invite.channel = 15;
    if (wrong == 2) memset(invite.main, 0, 6);
    if (wrong == 3) memset(invite.main, 0xFF, 6);  // everybody
    if (wrong == 4) invite.ssid[0] = 'q';
    CHECK(!accepted(invite));
  }

  Midi midi = {};
  midi.count = 1;
  midi.event[0] = {{0x90, 1, 1}, 0};
  CHECK(accepted(midi));
  for (const uint8_t status : {0x00, 0x7F, 0xF0, 0xFF}) {
    midi.event[0].msg[0] = status;
    CHECK(!accepted(midi));
  }
  midi.event[0] = {{0x90, 128, 1}, 0};
  CHECK(!accepted(midi));
  midi.event[0] = {{0x90, 1, 200}, 0};
  CHECK(!accepted(midi));
  midi.count = 0;
  midi.pedal_channel = 16;
  CHECK(!accepted(midi));
  uint8_t content[kMaxContent] = {};
  for (int i = 0; i <= kMaxMidi; i++) content[2 + 5 * i] = 0x90;
  content[1] = kMaxMidi;
  CHECK(decode(content, sizeof(content), midi));
  content[1] = kMaxMidi + 1;
  CHECK(!decode(content, sizeof(content), midi));

  CHECK(accepted(Values{1, {{1, kFullValue}}}));
  CHECK(!accepted(Values{1, {{1, kFullValue + 1}}}));
  // In CHANGED the good ones next to it stay
  const Values told = {3, {{1, 20}, {17, 65534}, {16, 900}}};
  Values back;
  const size_t told_len = encode(told, content);
  CHECK(!decode(content, told_len, back));
  if (CHECK(decode(content, told_len, back, true)) && CHECK_EQ(back.count, 3)) {
    CHECK_EQ(back.at[0].value, 20);
    CHECK_EQ(back.at[1].value, kFullValue);
    CHECK_EQ(back.at[2].value, 900);
  }
  CHECK(!decode(content, told_len - 1, back, true));

  SettingsPage page = {};
  page.total = page.count = 1;
  page.row[0] = {1, SETTING_VALUE, 0, 5, 5, "x"};
  CHECK(accepted(page));
  page.row[0] = {1, SETTING_VALUE, 0, 5, 6, "x"};  // above its span: taken as the highest
  CHECK(accepted(page));
  page.row[0] = {1, SETTING_VALUE, 0, 5, 1, "x"};
  page.first = 1;  // more than there are
  CHECK(!accepted(page));
}

TEST(band_fuzz) {
  // Whatever comes in, what decode() lets through is inside its limits.
  test::Random random(99);
  unsigned through = 0, invites = 0;
  for (int round = 0; round < 200000; round++) {
    const size_t len = random.below(kMaxContent + 1);
    const bool small = random.below(2) == 0;
    Bytes exact(len);
    for (uint8_t &byte : exact) {
      byte = small ? static_cast<uint8_t>(random.below(4)) : random.byte();
    }
    if (len > 2 && random.below(2) == 0) exact[2] = 0x90;  // else no MIDI gets far
    const uint8_t *p = exact.data();
    Midi midi;
    if (decode(p, len, midi)) {
      through++;
      CHECK(midi.count <= kMaxMidi && midi.pedal < 128 && midi.pedal_channel < 16);
      Played played;
      KeyReceiver receiver;
      receiver.message(midi, 0, played);
      for (const Bytes &m : played.all) CHECK(m[0] >= 0x80 && m[0] < 0xF0 && m[1] < 128);
      receiver.tick(1000000, played);
      CHECK(!receiver.holding());
      CHECK_EQ(played.sounding(), 0);
    }
    SettingsPage page;
    if (decode(p, len, page)) {
      through++;
      CHECK(page.count <= kMaxSettingRows);
      for (int i = 0; i < page.count; i++) {
        CHECK(memchr(page.row[i].name, 0, kSettingNameSize) != nullptr);
        CHECK(page.row[i].value <= page.row[i].high - page.row[i].low);
      }
    }
    Values values;
    if (decode(p, len, values, round % 2)) {
      through++;
      for (int i = 0; i < values.count; i++) CHECK(values.at[i].value <= kFullValue);
    }
    Invite invite;
    if (len >= 25) memcpy(&exact[8], "QuantumBand-12AF", 17);
    if (decode(p, len, invite)) {
      invites++;
      CHECK(invite.channel >= 1 && invite.channel <= 14);
      CHECK(memchr(invite.ssid, 0, kSsidSize) != nullptr && is_main_hotspot(invite.ssid));
    }
    Beat b;
    if (decode(p, len, b)) {
      through++;
      BarClock bars;
      bars.take(b);
      bars.clock_of_bar(bars.next_bar_at(uint64_t{random.next()} << random.below(33)));
      bars.ticks_at(~uint64_t{0});
    }
    Here here;
    if (decode(p, len, here)) CHECK(memchr(here.ssid, 0, kSsidSize) != nullptr);
    TuneState state;
    if (decode(p, len, state)) CHECK(memchr(state.name, 0, sizeof(state.name)) != nullptr);
    Keyboard keyboard;
    if (decode(p, len, keyboard)) {
      CHECK(memchr(keyboard.name, 0, kKeyboardNameSize) != nullptr);
    }
    Ping ping;
    uint32_t delay;
    if (decode(p, len, ping) && delay_of(ping, random.next(), delay)) CHECK(delay <= 5000000);
    Frame frame;
    CHECK(decode_frame(p, len, frame) != Bad::Nothing);
  }
  CHECK(through > 1000);
  CHECK(invites > 1000);
}

TEST(band_sequence) {
  Arrivals in;
  CHECK(in.take(65534));
  CHECK(in.take(65535));
  CHECK(!in.take(65535));  // twice
  CHECK(in.take(0));
  CHECK(!in.take(65535));  // twice, and late
  CHECK_EQ(in.lost(), 0);
  CHECK(in.take(3));  // 1 and 2 are missing
  CHECK_EQ(in.lost(), 2);
  CHECK(!in.take(2));     // too late, its place in the order is gone
  CHECK(in.take(40000));  // a board that started again, and not 39996 lost messages
  CHECK_EQ(in.lost(), 2);
  CHECK(in.take(40001));
  CHECK_EQ(in.good(), 6);
  CHECK_EQ(in.repeated(), 3);
  in.restart();
  CHECK(in.take(40001));
  Numbers numbers(65535);
  CHECK_EQ(numbers.next(), 65535);
  CHECK_EQ(numbers.next(), 0);
}

TEST(band_ping_delay) {
  const Ping ask = {false, 5, 1000000, 0, 77, 0, 0};
  const Ping back = answer(ask, 400, 88, 1234, PLAYED_KEYBOARD | PLAYED_TUNE);
  CHECK(back.answer);
  CHECK_EQ(back.number, 5);
  CHECK_EQ(back.clock_us, 88);
  CHECK_EQ(back.notes, 1234);
  CHECK_EQ(back.played, 9);
  uint32_t delay = 0;
  CHECK(delay_of(back, 1002400, delay));
  CHECK_EQ(delay, 1000);
  CHECK(!delay_of(back, 999999, delay));    // before it was asked
  CHECK(!delay_of(back, 1000100, delay));   // held longer than it was away
  CHECK(!delay_of(back, 90000000, delay));  // an answer from another time
}

TEST(band_keys_in_order) {
  // Without losses the unit gets what was played, in order, with its age.
  KeySender sender;
  KeyReceiver receiver;
  Played played;
  const uint8_t clock_tick = 0xF8;
  CHECK(sender.add(&clock_tick, 1, 0));
  CHECK(!sender.due(0));
  press(sender, 0x93, 60, 100, 1000);
  press(sender, 0xE3, 0, 80, 1500);
  press(sender, 0xE3, 0, 90, 1700);  // one wheel position is enough
  press(sender, 0xB3, 20, 127, 1800);
  press(sender, 0xB3, 20, 0, 1900);  // a button: both stay
  press(sender, 0xB3, 21, 100, 1900);
  press(sender, 0xB3, 21, 20, 1900);  // it may also stop short of 0
  press(sender, 0xC3, 5, 0, 2000);
  CHECK(sender.due(2000));
  Midi midi;
  sender.make(3000, midi);
  sender.sent(true);
  CHECK(midi.key(60) && !midi.key(61));
  receiver.message(midi, 3000, played);
  const std::vector<Bytes> want = {
      {0x93, 60, 100}, {0xE3, 0, 90},   {0xB3, 20, 127}, {0xB3, 20, 0},
      {0xB3, 21, 100}, {0xB3, 21, 20}, {0xC3, 5, 0}};
  CHECK(played.all == want);
  CHECK_EQ(midi.event[0].age, 20);
  CHECK(!sender.due(3000));
  CHECK(!sender.due(52999));
  CHECK(sender.due(53000));  // the key is down, so the list goes out again
  press(sender, 0x83, 60, 0, 54000);
  press(sender, 0xE3, 0, 64, 54000);  // the wheel goes back by itself
  sender.make(54000, midi);
  sender.sent(true);
  receiver.message(midi, 54000, played);
  CHECK_EQ(played.sounding(), 0);
  CHECK(!sender.due(10000000));  // nothing down, nothing to say
  CHECK_EQ(receiver.repaired(), 0);
}

TEST(band_keys_more_than_a_message) {
  KeySender sender;
  for (int i = 0; i < 40; i++) press(sender, 0x90, 30 + i, 100, 0);
  Midi midi;
  int got = 0;
  for (int i = 0; i < 3; i++) {
    CHECK(sender.due(0));
    sender.make(0, midi);
    sender.sent(true);
    for (int k = 0; k < midi.count; k++) CHECK_EQ(midi.event[k].msg[1], 30 + got++);
  }
  CHECK_EQ(got, 40);
  CHECK(!sender.due(0));
  for (int i = 0; i < 100; i++) press(sender, 0x80, i, 0, 0);
  CHECK_EQ(sender.dropped(), 52);
  sender.make(0, midi);
  for (int i = 0; i < 100; i++) press(sender, 0x80, i, 0, 0);
  sender.sent(false);  // 16 come back, and there is no room
  CHECK_EQ(sender.dropped(), 52 + 84 + 16);
  got = 0;
  for (int i = 0; i < 10 && sender.due(1000000 * (i + 1)); i++) {
    sender.make(1000000 * (i + 1), midi);
    sender.sent(true);
    got += midi.count;
  }
  CHECK_EQ(got, 48);
}

TEST(band_keys_repaired) {
  KeyReceiver receiver;
  Played played;
  Midi midi = {};
  midi.count = 2;
  midi.event[0] = {{0x92, 60, 100}, 0};
  midi.event[1] = {{0x99, 36, 100}, 0};
  hold(midi, 60, true);
  hold(midi, 36, true);
  receiver.message(midi, 0, played);
  CHECK_EQ(played.sounding(), 2);
  // The end of key 60 is lost. The next list has only 36, and a key that never started.
  midi.count = 0;
  hold(midi, 60, false);
  hold(midi, 72, true);
  receiver.message(midi, 50000, played);
  CHECK(!played.sounds[2][60]);
  CHECK(played.sounds[9][36]);
  CHECK_EQ(played.sounding(), 1);  // 72 is not started late
  CHECK_EQ(receiver.repaired(), 1);
  // The pedal is a state, so it is put right both ways
  midi.pedal = 127;
  midi.pedal_channel = 2;
  receiver.message(midi, 100000, played);
  CHECK(played.all.back() == Bytes({0xB2, 64, 127}));
  midi.pedal = 0;
  midi.pedal_channel = 9;
  receiver.message(midi, 150000, played);
  CHECK(played.all.back() == Bytes({0xB2, 64, 0}));  // where it was down
}

TEST(band_keys_silence) {
  KeyReceiver receiver;
  Played played;
  Midi midi = {};
  midi.count = 1;
  midi.event[0] = {{0x90, 60, 100}, 0};
  hold(midi, 60, true);
  receiver.message(midi, 1000, played);
  receiver.tick(301000, played);
  CHECK_EQ(played.rests, 0);
  receiver.tick(301001, played);
  CHECK_EQ(played.rests, 1);
  CHECK(!receiver.holding());
  receiver.tick(900000, played);
  CHECK_EQ(played.rests, 1);
  // The radio is back with the key still down: it stays silent
  midi.count = 0;
  receiver.message(midi, 950000, played);
  CHECK_EQ(played.sounding(), 0);
  // The pedal alone keeps notes sounding too
  hold(midi, 60, false);
  midi.pedal = 100;
  receiver.message(midi, 1000000, played);
  receiver.tick(1300001, played);
  CHECK_EQ(played.rests, 2);
  // Leaving ends it for good, and only once
  receiver.leave(played);
  receiver.leave(played);
  CHECK_EQ(played.gones, 1);
}

TEST(band_keys_wheel_is_held) {
  // A pitch wheel off its middle is held by somebody, also without a key: it is said again and
  // again, and a main board that is gone does not leave it there
  KeySender sender;
  KeyReceiver receiver;
  Played played;
  Midi midi;
  press(sender, 0xE3, 0, 90, 0);
  int said = 0;
  for (int64_t now = 0; now < 2000000; now += 10000) {
    if (sender.due(now)) {
      sender.make(now, midi);
      sender.sent(true);
      receiver.message(midi, now, played);
      said++;
    }
    receiver.tick(now, played);
  }
  CHECK(said >= 39 && said <= 41);
  CHECK(sender.holding() && receiver.holding());
  CHECK_EQ(played.rests, 0);
  receiver.tick(2400000, played);
  CHECK_EQ(played.rests, 1);
  CHECK(!receiver.holding());
  // In the middle again: nothing more to say. The other channel counts by itself
  press(sender, 0xE4, 1, 64, 2500000);
  press(sender, 0xE3, 0, 64, 2500000);
  sender.make(2500000, midi);
  sender.sent(true);
  receiver.message(midi, 2500000, played);
  CHECK(sender.holding() && receiver.holding());
  press(sender, 0xE4, 0, 64, 2510000);
  sender.make(2510000, midi);
  sender.sent(true);
  receiver.message(midi, 2510000, played);
  CHECK(!sender.holding() && !receiver.holding());
  CHECK(!sender.due(10000000));
  // Both forget it with the rest
  press(sender, 0xE0, 0, 0, 11000000);
  sender.make(11000000, midi);
  sender.sent(true);
  receiver.message(midi, 11000000, played);
  sender.let_go();
  sender.make(11010000, midi);
  sender.sent(true);
  receiver.message(midi, 11010000, played);
  CHECK(!sender.holding() && !receiver.holding());
}

TEST(band_keys_let_go) {
  // Another unit gets the keyboard. That message may get lost a few times.
  KeySender sender;
  KeyReceiver receiver;
  Played played;
  press(sender, 0x90, 60, 100, 0);
  Midi midi;
  sender.make(0, midi);
  sender.sent(true);
  receiver.message(midi, 0, played);
  press(sender, 0xE0, 0, 90, 1000);
  sender.make(1000, midi);  // on its way, and lost
  sender.let_go();
  sender.sent(false);
  CHECK(!sender.holding());
  CHECK(!sender.due(1001));  // a moment to breathe
  CHECK(sender.due(6000));
  sender.make(6000, midi);
  sender.sent(false);
  CHECK(!sender.due(15999));
  CHECK(sender.due(16000));
  sender.make(16000, midi);
  CHECK_EQ(midi.count, 0);  // the old wheel position must not come after the rest
  CHECK(midi.flags & MIDI_REST);
  sender.sent(true);
  receiver.message(midi, 16000, played);
  CHECK_EQ(played.gones, 1);
  CHECK_EQ(played.sounding(), 0);
  CHECK(!sender.due(10000000));
  // It comes back, and the first note is in the same message as the rest
  sender.let_go();
  press(sender, 0x90, 64, 100, 20000000);
  sender.make(20000000, midi);
  sender.sent(true);
  receiver.message(midi, 20000000, played);
  CHECK(played.sounds[0][64]);
}

TEST(band_keys_failed_message) {
  // Not confirmed: everything again but the start of a note, and in front of newer ones.
  KeySender sender;
  press(sender, 0x90, 60, 100, 0);
  press(sender, 0xB0, 74, 30, 0);
  press(sender, 0x80, 59, 0, 0);
  Midi midi;
  sender.make(0, midi);
  press(sender, 0xB0, 74, 50, 100);
  sender.sent(false);
  sender.make(10000, midi);
  CHECK_EQ(midi.count, 3);
  CHECK_EQ(midi.event[0].msg[2], 30);
  CHECK_EQ(midi.event[1].msg[0], 0x80);
  CHECK_EQ(midi.event[2].msg[2], 50);
  sender.sent(true);
  // A start that had to wait too long is not played late
  press(sender, 0x90, 70, 100, 20000);
  sender.make(200000, midi);
  CHECK_EQ(midi.count, 0);
  CHECK(midi.key(70));
}

TEST(band_keys_unsure_message) {
  // It did arrive and only the confirmation got lost, or it did not: the sender cannot tell.
  // A key that is held sounds in both cases, and one that is up is silent.
  for (int arrives = 0; arrives < 2; arrives++) {
    KeySender sender;
    KeyReceiver receiver;
    Played played;
    Midi midi;
    const auto send = [&](int64_t now, bool gets_there, bool confirmed) {
      sender.make(now, midi);
      if (gets_there) receiver.message(midi, now, played);
      sender.sent(confirmed);
    };
    press(sender, 0x90, 60, 100, 0);
    press(sender, 0x90, 62, 100, 0);
    press(sender, 0x91, 64, 100, 0);
    press(sender, 0x91, 65, 100, 0);
    send(0, true, true);
    press(sender, 0x80, 60, 0, 1000);
    press(sender, 0x90, 60, 100, 2000);  // down again
    press(sender, 0x80, 62, 0, 2000);
    press(sender, 0x90, 62, 100, 2100);
    press(sender, 0x80, 62, 0, 2200);  // up in the end
    press(sender, 0x81, 64, 0, 2300);
    press(sender, 0x90, 64, 100, 2400);  // the same key, on another channel
    press(sender, 0x81, 65, 0, 2500);
    press(sender, 0x91, 65, 100, 2600);
    press(sender, 0x81, 65, 0, 2700);  // up in the end, and down on another channel
    press(sender, 0x90, 65, 100, 2800);
    send(3000, arrives == 1, false);
    send(9000, true, true);
    CHECK(played.sounds[0][60]);
    CHECK(!played.sounds[0][62]);
    CHECK(!played.sounds[1][64]);
    CHECK(!played.sounds[1][65]);
    // The new press came after that message was made, so it still goes out, behind the release
    press(sender, 0x80, 60, 0, 20000);
    sender.make(20000, midi);
    if (arrives) receiver.message(midi, 20000, played);
    press(sender, 0x90, 60, 100, 21000);
    sender.sent(false);
    const size_t before = played.all.size();
    send(30000, true, true);
    CHECK_EQ(played.all.size() - before, 2);
    CHECK(played.sounds[0][60]);
  }
}

TEST(band_keys_over_a_bad_radio) {
  // Both ends for ten minutes over a radio that loses, repeats and delays messages, and
  // also loses confirmations. Nothing may hang, start late or start twice.
  for (uint32_t seed = 1; seed <= 4; seed++) {
    test::Random random(seed);
    const uint32_t loss = seed == 1 ? 0 : seed * 10;  // percent
    KeySender sender;
    KeyReceiver receiver;
    Played played;
    Arrivals arrivals;
    Numbers numbers(static_cast<uint16_t>(random.next()));
    struct Flight {
      int64_t at;
      uint8_t data[kMaxFrame];
      size_t len;
    };
    std::deque<Flight> air;
    bool down[2][128] = {};
    int keys = 0;
    unsigned pressed = 0, started = 0, hung = 0;
    int64_t all_up_since = 0, confirm_at = -1;
    bool confirm = false;
    size_t seen = 0;
    for (int64_t now = 0; now < 600000000; now += 1000) {
      const bool playing = now % 20000000 < 15000000;  // then 5 s of rest
      if (playing && random.below(40) == 0) {
        const int channel = static_cast<int>(random.below(2));
        const int note = 40 + static_cast<int>(random.below(30)) + 30 * channel;
        bool &key = down[channel][note];
        key = !key;
        keys += key ? 1 : -1;
        pressed += key;
        press(sender, (key ? 0x90 : 0x80) | channel, note, 90, now);
        if (keys == 0) all_up_since = now;
      } else if (!playing && keys > 0) {
        bool one = false;  // a millisecond, so that a message has room for them
        for (int i = 0; i < 256 && !one; i++) {
          one = down[i / 128][i % 128];
          if (one) press(sender, 0x80 | i / 128, i % 128, 0, now);
          if (one) down[i / 128][i % 128] = false;
        }
        keys--;
        all_up_since = now;
      }
      if (playing && random.below(300) == 0) press(sender, 0xB0, 64, random.below(2) * 127, now);
      if (!playing && sender.holding()) press(sender, 0xB0, 64, 0, now);
      if (confirm_at >= 0 && now >= confirm_at) {
        sender.sent(confirm);
        confirm_at = -1;
      }
      if (confirm_at < 0 && sender.due(now)) {
        Midi midi;
        uint8_t content[kMaxContent];
        Flight f = {now + 1000 + random.below(4) * 1000, {}, 0};
        sender.make(now, midi);
        const size_t len = encode(midi, content);
        f.len = encode_frame(MSG_MIDI, 5, numbers.next(), content, len, f.data);
        const bool arrives = random.below(100) >= loss;
        confirm = arrives && (loss == 0 || random.below(100) >= 5);
        confirm_at = now + 4000;
        if (!air.empty() && air.back().at > f.at) f.at = air.back().at;
        if (arrives) air.push_back(f);
        if (arrives && loss != 0 && random.below(10) == 0) air.push_back(f);
      }
      while (!air.empty() && air.front().at <= now) {
        Frame frame;
        Midi midi;
        CHECK(decode_frame(air.front().data, air.front().len, frame) == Bad::Nothing);
        if (arrivals.take(frame.seq)) {
          CHECK(decode(frame.content, frame.len, midi));
          receiver.message(midi, now, played);
        }
        air.pop_front();
      }
      receiver.tick(now, played);
      for (; seen < played.all.size(); seen++) {
        if ((played.all[seen][0] & 0xF0) == 0x90) {
          started++;
          CHECK(played.ages[seen] <= 1000);
        }
      }
      if (keys == 0 && now - all_up_since > 310000) hung += played.sounding() != 0;
      if (!playing && now % 20000000 > 15310000) hung += played.pedal != 0;
    }
    CHECK_EQ(hung, 0);
    CHECK(started <= pressed);
    if (loss == 0) {
      CHECK_EQ(started, pressed);
      CHECK_EQ(receiver.repaired(), 0);
      CHECK_EQ(arrivals.lost(), 0);
    } else {
      CHECK(started > pressed * (90 - loss) / 100);
      CHECK(arrivals.lost() > 0);
      CHECK(arrivals.repeated() > 0);
      CHECK(receiver.repaired() > 0);
    }
  }
}

TEST(band_setting_positions) {
  CHECK_EQ(value_at(0, -36, 36), 0);
  CHECK_EQ(value_at(kFullValue, -36, 36), 72);
  CHECK_EQ(value_at(kFullValue / 2, 0, 255), 127);
  CHECK_EQ(value_at(99999, 0, 255), 255);
  CHECK_EQ(value_at(-5, 0, 255), 0);
  CHECK_EQ(value_at(500, 3, 3), 0);
  CHECK_EQ(position_of(99, 3, 3), 0);
  CHECK_EQ(position_of(1, 0, 2), 8192);  // the nearest
  for (const int high : {1, 2, 19, 255, 2047, 4095, 16383}) {
    for (int v = 0; v <= high; v++) {
      CHECK_EQ(value_at(position_of(static_cast<uint16_t>(v), 0, high), 0, high), v);
    }
  }
}

TEST(band_bars) {
  BarClock bars;
  CHECK(!bars.running());
  bars.take(beat(10000000, 8, 12000));  // 120 BPM: a beat is 500 ms, a bar 2 s
  CHECK(bars.running());
  CHECK_EQ(bars.ticks_at(10000000), 8 * 960);
  CHECK_EQ(bars.ticks_at(10250000), 8 * 960 + 480);
  CHECK_EQ(bars.bar_at(9999999), 1);
  CHECK_EQ(bars.bar_at(10000000), 2);
  CHECK_EQ(bars.next_bar_at(10000000), 2);
  CHECK_EQ(bars.next_bar_at(10000001), 3);
  CHECK_EQ(bars.clock_of_bar(3), 12000000);
  CHECK_EQ(bars.clock_of_bar(0), 6000000);
  CHECK_EQ(bars.ticks_at(5500000), -960);  // before the first beat
  CHECK_EQ(bars.bar_at(5500000), -1);
  bars.take(beat(10000000, 9, 9000, 3));  // a waltz
  CHECK_EQ(bars.clock_of_bar(4), 12000000);
  bars.stop();
  CHECK(!bars.running());
  // To the microsecond and back, at awkward tempos, also far away
  test::Random random(3);
  for (int i = 0; i < 20000; i++) {
    const uint16_t tempo =
        static_cast<uint16_t>(kMinTempo + random.below(kMaxTempo - kMinTempo + 1));
    const uint32_t number = random.below(100000);
    bars.take(beat(uint64_t{1} << 45, number, tempo));
    const int64_t tick = int64_t{number} * 960 + random.below(2000000) - 1000000;
    const uint64_t at = bars.clock_at(tick);
    CHECK_EQ(bars.ticks_at(at), tick);
    CHECK_EQ(bars.ticks_at(at - 1), tick - 1);
  }
  // A main board that names another beat each time: bar lines stay where they are. Each
  // beat is rounded to a microsecond, so the next may be one off, and no more.
  const uint16_t tempo = 12345;
  const auto beat_clock = [&](uint32_t n) {
    return 1000000 + uint64_t{n} * 6000000000 / tempo;
  };
  for (uint32_t n = 0; n < 1235; n += 7) {  // ten minutes
    bars.take(beat(beat_clock(n), n, tempo));
    CHECK_NEAR(static_cast<double>(bars.clock_of_bar(300)),
               static_cast<double>(beat_clock(1200)), 1);
  }
}

TEST(band_bars_at_the_limits) {
  // Numbers a hostile BEAT can carry. Built with -ftrapv, an overflow ends the program.
  BarClock bars;
  for (const uint64_t clock : {uint64_t{0}, (uint64_t{1} << 62) - 1}) {
    for (const uint32_t number : {0u, 0xFFFFFFFFu}) {
      for (const uint16_t tempo : {kMinTempo, kMaxTempo}) {
        bars.take(beat(clock, number, tempo, 32));
        for (const uint64_t now : {uint64_t{0}, uint64_t{1} << 62, ~uint64_t{0}}) {
          const int64_t ticks = bars.ticks_at(now);
          CHECK(ticks < (int64_t{1} << 60) && ticks > -(int64_t{1} << 60));
          bars.clock_of_bar(bars.next_bar_at(now));
        }
        CHECK_EQ(bars.clock_at(int64_t{number} * 960), clock);
        if (clock == 0) CHECK(bars.ticks_at(uint64_t{1} << 62) > bars.ticks_at(uint64_t{1} << 40));
      }
    }
  }
}
