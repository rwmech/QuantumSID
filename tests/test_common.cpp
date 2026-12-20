/*
 * File: test_common.cpp
 * Description: Tests for common/: CRCs, COBS, frames, payloads, field tables
 *   and presets.
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>

#include "qsid_crc.h"
#include "qsid_frame.h"
#include "qsid_instrument.h"
#include "qsid_presets.h"
#include "qsid_protocol.h"
#include "test.h"

using namespace qsid;

namespace {

const uint8_t *bytes(const char *s) { return reinterpret_cast<const uint8_t *>(s); }

// A buffer with marked bytes on both sides, to catch writes outside it.
template <size_t N>
struct Guarded {
  uint8_t before[32];
  uint8_t data[N];
  uint8_t after[32];
  Guarded() {
    memset(before, 0xA5, sizeof(before));
    memset(data, 0x5A, sizeof(data));
    memset(after, 0xA5, sizeof(after));
  }
  bool intact() const {
    for (size_t i = 0; i < sizeof(before); i++) {
      if (before[i] != 0xA5 || after[i] != 0xA5) return false;
    }
    return true;
  }
};

unsigned feed_all(FrameDecoder &decoder, const uint8_t *data, size_t len) {
  unsigned frames = 0;
  for (size_t i = 0; i < len; i++) {
    if (decoder.feed(data[i])) frames++;
  }
  return frames;
}

}  // namespace

TEST(crc_known_values) {
  // The standard check values for the two CRCs.
  CHECK_EQ(crc16(bytes("123456789"), 9), 0x29B1);
  CHECK_EQ(crc32(bytes("123456789"), 9), 0xCBF43926);
  CHECK_EQ(crc16(nullptr, 0), 0xFFFF);
  CHECK_EQ(crc32(nullptr, 0), 0);
  CHECK_EQ(crc16(bytes("6789"), 4, crc16(bytes("12345"), 5)), 0x29B1);
  CHECK_EQ(crc32(bytes("6789"), 4, crc32(bytes("12345"), 5)), 0xCBF43926);
}

TEST(cobs_known_values) {
  uint8_t out[300];
  const uint8_t zero[2] = {0, 0};
  CHECK_EQ(cobs_encode(zero, 1, out), 2);
  CHECK(out[0] == 1 && out[1] == 1);
  CHECK_EQ(cobs_encode(zero, 2, out), 3);
  CHECK(out[0] == 1 && out[1] == 1 && out[2] == 1);
  const uint8_t mixed[4] = {0x11, 0x22, 0x00, 0x33};
  const uint8_t mixed_want[5] = {0x03, 0x11, 0x22, 0x02, 0x33};
  CHECK_EQ(cobs_encode(mixed, 4, out), 5);
  CHECK(memcmp(out, mixed_want, 5) == 0);
  // 254 bytes without a zero fill one block exactly, 255 need a second one.
  uint8_t longer[255];
  for (size_t i = 0; i < sizeof(longer); i++) longer[i] = static_cast<uint8_t>(i % 255 + 1);
  CHECK_EQ(cobs_encode(longer, 254, out), 255);
  CHECK_EQ(out[0], 0xFF);
  CHECK_EQ(cobs_encode(longer, 255, out), 257);
  CHECK_EQ(out[255], 2);
  uint8_t back[300];
  CHECK_EQ(cobs_decode(out, 257, back), 255);
  CHECK(memcmp(back, longer, 255) == 0);
}

TEST(cobs_rejects_bad_data) {
  uint8_t out[16];
  const uint8_t runs_past_end[3] = {0x05, 0x11, 0x22};
  CHECK_EQ(cobs_decode(runs_past_end, 3, out), 0);
  const uint8_t zero_code[3] = {0x02, 0x11, 0x00};
  CHECK_EQ(cobs_decode(zero_code, 3, out), 0);
  const uint8_t zero_inside[4] = {0x04, 0x11, 0x00, 0x22};
  CHECK_EQ(cobs_decode(zero_inside, 4, out), 0);
}

TEST(frame_known_bytes) {
  // Worked out by a separate Python program, not by this code.
  uint8_t out[kMaxEncodedFrame];
  const uint8_t hello[6] = {0x05, 0x01, 0x01, 0x1F, 0x3E, 0x00};
  CHECK_EQ(encode_frame(CMD_HELLO, 1, nullptr, 0, out, sizeof(out)), 6);
  CHECK(memcmp(out, hello, 6) == 0);
  const uint8_t play_payload[1] = {0};
  const uint8_t play[7] = {0x03, 0x13, 0x2A, 0x03, 0x82, 0x3F, 0x00};
  CHECK_EQ(encode_frame(CMD_PLAY, 0x2A, play_payload, 1, out, sizeof(out)), 7);
  CHECK(memcmp(out, play, 7) == 0);
  const uint8_t note[4] = {0, 0x90, 60, 100};
  const uint8_t midi[10] = {0x02, 0x20, 0x01, 0x06, 0x90, 0x3C, 0x64, 0xFB, 0x2F, 0x00};
  CHECK_EQ(encode_frame(CMD_MIDI, 0, note, 4, out, sizeof(out)), 10);
  CHECK(memcmp(out, midi, 10) == 0);
}

TEST(frame_round_trip_every_length) {
  test::Random rnd(7);
  FrameDecoder decoder;
  for (int pass = 0; pass < 8; pass++) {
    for (size_t len = 0; len <= kMaxPayload; len++) {
      uint8_t payload[kMaxPayload];
      for (size_t i = 0; i < len; i++) {
        // Passes with no zeros, only zeros, and mixtures.
        payload[i] = pass == 0 ? static_cast<uint8_t>(rnd.byte() | 1)
                     : pass == 1 ? 0
                     : rnd.below(4) == 0 ? 0 : rnd.byte();
      }
      Guarded<kMaxEncodedFrame> out;
      const uint8_t seq = rnd.byte();
      const size_t n = encode_frame(0x42, seq, payload, len, out.data, sizeof(out.data));
      CHECK_EQ(n, len + 6);
      CHECK(out.intact());
      if (n != len + 6) return;
      for (size_t i = 0; i + 1 < n; i++) CHECK(out.data[i] != 0);
      CHECK_EQ(out.data[n - 1], 0);
      if (!CHECK_EQ(feed_all(decoder, out.data, n), 1)) return;
      const Frame &f = decoder.frame();
      CHECK(f.type == 0x42 && f.seq == seq && f.len == len);
      CHECK(memcmp(f.payload, payload, len) == 0);
    }
  }
  CHECK_EQ(decoder.dropped(), 0);
}

TEST(frame_encoder_refuses) {
  uint8_t payload[kMaxPayload + 1] = {};
  Guarded<kMaxEncodedFrame + 8> out;
  CHECK_EQ(encode_frame(1, 1, payload, kMaxPayload + 1, out.data, sizeof(out.data)), 0);
  CHECK_EQ(encode_frame(1, 1, payload, 10, out.data, 15), 0);
  CHECK_EQ(encode_frame(1, 1, payload, 10, out.data, 16), 16);
  CHECK_EQ(encode_frame(1, 1, nullptr, 3, out.data, sizeof(out.data)), 0);
  CHECK_EQ(out.data[16], 0x5A);
}

TEST(decoder_resyncs_after_garbage) {
  uint8_t good[kMaxEncodedFrame];
  const uint8_t payload[3] = {9, 0, 7};
  const size_t n = encode_frame(CMD_RAW, 5, payload, 3, good, sizeof(good));
  FrameDecoder decoder;
  // Half a frame, then a delimiter: dropped. The next frame must get through.
  feed_all(decoder, good, n / 2);
  decoder.feed(0);
  CHECK_EQ(decoder.dropped(), 1);
  CHECK_EQ(feed_all(decoder, good, n), 1);
  // 1000 bytes without a delimiter is one dropped frame, not many.
  for (int i = 0; i < 1000; i++) CHECK(!decoder.feed(0x55));
  decoder.feed(0);
  CHECK_EQ(decoder.dropped(), 2);
  CHECK_EQ(feed_all(decoder, good, n), 1);
  // Extra delimiters are not errors.
  for (int i = 0; i < 5; i++) decoder.feed(0);
  CHECK_EQ(decoder.dropped(), 2);
  // reset() forgets a partial frame.
  feed_all(decoder, good, 3);
  decoder.reset();
  CHECK_EQ(feed_all(decoder, good, n), 1);
  CHECK_EQ(decoder.good(), 3);
  // A frame one byte too long has a valid CRC and must still be dropped.
  uint8_t raw[kMaxRawFrame + 1];
  memset(raw, 1, sizeof(raw));
  put_u16(raw + sizeof(raw) - 2, crc16(raw, sizeof(raw) - 2));
  uint8_t longer[kMaxRawFrame + 8];
  const size_t m = cobs_encode(raw, sizeof(raw), longer);
  CHECK_EQ(feed_all(decoder, longer, m), 0);
  CHECK(!decoder.feed(0));
  CHECK_EQ(decoder.dropped(), 3);
}

TEST(decoder_rejects_every_single_bit_error) {
  uint8_t payload[24];
  for (size_t i = 0; i < sizeof(payload); i++) payload[i] = static_cast<uint8_t>(i * 37 % 5);
  uint8_t sent[kMaxEncodedFrame];
  const size_t n = encode_frame(CMD_INSTR_WRITE, 9, payload, sizeof(payload), sent, sizeof(sent));
  for (size_t bit = 0; bit < (n - 1) * 8; bit++) {
    uint8_t hit[kMaxEncodedFrame];
    memcpy(hit, sent, n);
    hit[bit / 8] = static_cast<uint8_t>(hit[bit / 8] ^ (1u << (bit % 8)));
    FrameDecoder decoder;
    CHECK_EQ(feed_all(decoder, hit, n), 0);
    CHECK(decoder.dropped() != 0);
  }
}

TEST(decoder_fuzz) {
  struct {
    uint8_t before[64];
    FrameDecoder decoder;
    uint8_t after[64];
  } box;
  memset(box.before, 0xA5, sizeof(box.before));
  memset(box.after, 0xA5, sizeof(box.after));
  test::Random rnd(99);
  uint8_t sent[kMaxEncodedFrame];
  unsigned whole = 0;
  for (int round = 0; round < 20000; round++) {
    const unsigned kind = rnd.below(3);
    if (kind == 0) {
      // Noise with few delimiters, so long runs happen too.
      const size_t len = rnd.below(600);
      for (size_t i = 0; i < len; i++) {
        const uint8_t b = rnd.byte();
        if (box.decoder.feed(b != 0 || rnd.below(4) == 0 ? b : 1)) {
          CHECK(box.decoder.frame().len <= kMaxPayload);
        }
      }
    } else {
      uint8_t payload[kMaxPayload];
      const size_t len = rnd.below(kMaxPayload + 1);
      for (size_t i = 0; i < len; i++) payload[i] = rnd.byte();
      const size_t n = encode_frame(rnd.byte(), rnd.byte(), payload, len, sent, sizeof(sent));
      box.decoder.feed(0);
      if (kind == 1) {
        // After a delimiter, a good frame always gets through.
        CHECK_EQ(feed_all(box.decoder, sent, n), 1);
        CHECK(box.decoder.frame().len == len &&
              memcmp(box.decoder.frame().payload, payload, len) == 0);
        whole++;
      } else {
        // Cut short or damaged.
        sent[rnd.below(static_cast<uint32_t>(n))] ^= static_cast<uint8_t>(1 + rnd.below(255));
        feed_all(box.decoder, sent, rnd.below(static_cast<uint32_t>(n)) + 1);
      }
    }
  }
  CHECK(whole > 5000);
  CHECK(box.decoder.good() >= whole);
  for (size_t i = 0; i < sizeof(box.before); i++) {
    CHECK(box.before[i] == 0xA5 && box.after[i] == 0xA5);
  }
}

TEST(payload_layouts) {
  const Info info = {1, 2, 3, 4, 1, 64, 3, 100, 8, 0x11223344, 0x00200000};
  const uint8_t info_bytes[kInfoSize] = {1,    2,    3,    4,    1, 64, 3,    100, 8,
                                         0x44, 0x33, 0x22, 0x11, 0, 0,  0x20, 0};
  uint8_t out[64];
  CHECK_EQ(encode_info(info, out), kInfoSize);
  CHECK(memcmp(out, info_bytes, kInfoSize) == 0);
  Info info_back = {};
  CHECK(decode_info(out, kInfoSize, info_back));
  CHECK_EQ(info_back.max_tune_size, 0x11223344);
  CHECK_EQ(info_back.flash_size, 0x00200000);
  CHECK(!decode_info(out, kInfoSize - 1, info_back));

  const Status status = {STATE_TUNE, 2, 5, CHIP_6581, 0x01020304, 42, 7, 0x0A0B0C0D};
  const uint8_t status_bytes[kStatusSize] = {1, 2, 5, 1, 4,    3,    2,    1,   42,
                                             7, 0, 0, 0, 0x0D, 0x0C, 0x0B, 0x0A};
  CHECK_EQ(encode_status(status, out), kStatusSize);
  CHECK(memcmp(out, status_bytes, kStatusSize) == 0);
  Status status_back = {};
  CHECK(decode_status(out, kStatusSize, status_back));
  CHECK_EQ(status_back.play_time_ms, 0x01020304);
  CHECK_EQ(status_back.dropped_frames, 0x0A0B0C0D);
  CHECK(!decode_status(out, kStatusSize + 1, status_back));

  const Board board = {2350, 2, 2, 150000000, -123, 543, 0x01020304, START_AUDIO_HUNG, 0x0A0B0C0D, 6};
  const uint8_t board_bytes[kBoardSize + 1] = {0x2E, 0x09, 2, 2, 0x80, 0xD1, 0xF0, 0x08, 0x85, 0xFF, 0x1F, 0x02, 4, 3, 2, 1,
                                               3, 0x0D, 0x0C, 0x0B, 0x0A, 6, 0, 0, 0, 99};
  CHECK_EQ(encode_board(board, out), kBoardSize);
  CHECK(memcmp(out, board_bytes, kBoardSize) == 0);
  Board board_back = {};
  CHECK(!decode_board(board_bytes, kBoardSize - 1, board_back));
  CHECK_EQ(board_back.chip, 0);
  CHECK(decode_board(board_bytes, kBoardSize + 1, board_back));  // a later version may say more
  CHECK_EQ(board_back.chip, 2350);
  CHECK_EQ(board_back.clock_hz, 150000000);
  CHECK_EQ(board_back.temperature_x10, -123);
  CHECK_EQ(board_back.worst_load, 543);
  CHECK_EQ(board_back.uptime_s, 0x01020304);
  CHECK_EQ(board_back.last_start, START_AUDIO_HUNG);
  CHECK_EQ(board_back.line_errors, 0x0A0B0C0D);
  CHECK_EQ(board_back.lost_bytes, 6);

  Monitor monitor = {};
  for (uint8_t i = 0; i < kSidRegisters; i++) monitor.regs[i] = static_cast<uint8_t>(i + 1);
  monitor.env[0] = 100;
  monitor.env[2] = 102;
  CHECK_EQ(encode_monitor(monitor, out), 29);
  CHECK(out[0] == 0 && out[1] == 1 && out[25] == 25 && out[26] == 100 && out[28] == 102);
  Monitor monitor_back = {};
  CHECK(decode_monitor(out, kMonitorSize, monitor_back));
  CHECK(memcmp(&monitor, &monitor_back, sizeof(monitor)) == 0);
  CHECK(!decode_monitor(out, 28, monitor_back));
}

namespace {

void check_table(const FieldTable &table, size_t blob_size, uint8_t *owner) {
  const Field *fields = table.fields;
  const size_t count = table.count;
  for (size_t i = 0; i < count; i++) {
    const Field &f = fields[i];
    CHECK(f.key != nullptr && f.label != nullptr && f.group != nullptr && f.unit != nullptr);
    CHECK(f.label[0] != 0 && f.group[0] != 0);
    for (const char *c = f.key; *c != 0; c++) {
      CHECK((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_');
    }
    for (size_t k = i + 1; k < count; k++) CHECK(strcmp(f.key, fields[k].key) != 0);
    CHECK(find_field(table, f.key) == &f);
    CHECK(f.min <= f.max);
    const size_t size = f.type == FIELD_TEXT ? static_cast<size_t>(f.max) + 1
                        : f.type == FIELD_U16 || f.type == FIELD_S16 ? 2 : 1;
    if (!CHECK(f.offset + size <= blob_size)) continue;
    // No two fields may share a byte.
    for (size_t k = 0; k < size; k++) CHECK_EQ(owner[f.offset + k]++, 0);
    if (f.type == FIELD_U8) CHECK(f.min >= 0 && f.max <= 255);
    if (f.type == FIELD_S8) CHECK(f.min >= -128 && f.max <= 127);
    if (f.type == FIELD_U16) CHECK(f.min >= 0);
    if (f.control == CTRL_TOGGLE) CHECK(f.min == 0 && f.max == 1);
    if (f.names != nullptr) {
      for (int v = 0; v <= f.max - f.min; v++) CHECK(f.names[v] != nullptr && f.names[v][0] != 0);
    }
    // A group must not come back after another one started.
    if (i > 0 && strcmp(f.group, fields[i - 1].group) != 0) {
      for (size_t k = 0; k < i; k++) CHECK(strcmp(fields[k].group, f.group) != 0);
    }
  }
}

}  // namespace

TEST(field_tables_are_sane) {
  uint8_t owner[kInstrumentSize] = {};
  check_table(instrument_fields(), kInstrumentSize, owner);
  // Only the format byte and the reserved tail may be missing from the table.
  for (size_t i = 0; i < kInstrumentSize; i++) {
    const bool hidden = i == 0 || i >= offsetof(Instrument, reserved);
    CHECK_EQ(owner[i], hidden ? 0 : 1);
  }
  uint8_t part_owner[kPartSize] = {};
  check_table(part_fields(), kPartSize, part_owner);
  for (size_t i = 0; i < kPartSize; i++) CHECK_EQ(part_owner[i], 1);
  CHECK(find_field(part_fields(), "nothing") == nullptr);
}

TEST(field_table_reaches_the_right_member) {
  const FieldTable f = instrument_fields();
  Instrument in;
  default_instrument(in);
  field_set(*find_field(f, "osc2_pulse_width"), &in, 1234);
  CHECK_EQ(in.osc[1].pulse_width, 1234);
  field_set(*find_field(f, "osc3_semitones"), &in, -7);
  CHECK_EQ(in.osc[2].semitones, -7);
  field_set(*find_field(f, "filter_amount"), &in, -2000);
  CHECK_EQ(in.filter_amount, -2000);
  CHECK_EQ(field_get(*find_field(f, "filter_amount"), &in), -2000);
  field_set(*find_field(f, "step8_pitch"), &in, -60);
  CHECK_EQ(in.steps[7].pitch, -60);
  CHECK_EQ(field_set(*find_field(f, "cutoff"), &in, 99999), 2047);
  CHECK_EQ(in.cutoff, 2047);
  CHECK_EQ(field_set(*find_field(f, "name"), &in, 5), 0);
  CHECK(strcmp(in.name, "New sound") == 0);
}

TEST(every_field_is_range_checked) {
  for (const Field &f : instrument_fields()) {
    if (f.type == FIELD_TEXT) continue;
    const int low = f.type == FIELD_S8 ? -128 : f.type == FIELD_S16 ? -32768 : 0;
    const int high = f.type == FIELD_U8 ? 255 : f.type == FIELD_S8 ? 127
                     : f.type == FIELD_U16 ? 65535 : 32767;
    const int tries[4] = {f.min - 1, f.max + 1, low, high};
    for (int bad : tries) {
      if (bad < low || bad > high || (bad >= f.min && bad <= f.max)) continue;
      Instrument in;
      default_instrument(in);
      uint8_t *p = reinterpret_cast<uint8_t *>(&in) + f.offset;
      p[0] = static_cast<uint8_t>(bad);
      if (f.type == FIELD_U16 || f.type == FIELD_S16) p[1] = static_cast<uint8_t>(bad >> 8);
      CHECK(!validate_instrument(in));
      CHECK(clamp_instrument(in));
      CHECK(validate_instrument(in));
      CHECK_EQ(field_get(f, &in), bad < f.min ? f.min : f.max);
    }
  }
}

TEST(random_blobs_clamp_to_valid) {
  test::Random rnd(3);
  for (int round = 0; round < 3000; round++) {
    Instrument in;
    Part part;
    uint8_t *a = reinterpret_cast<uint8_t *>(&in);
    uint8_t *b = reinterpret_cast<uint8_t *>(&part);
    const bool noise = round > 1;
    const uint8_t fill = round == 0 ? 0 : 0xFF;
    for (size_t i = 0; i < sizeof(in); i++) a[i] = noise ? rnd.byte() : fill;
    for (size_t i = 0; i < sizeof(part); i++) b[i] = noise ? rnd.byte() : fill;
    clamp_instrument(in);
    clamp_part(part);
    CHECK(validate_instrument(in));
    CHECK(validate_part(part));
    CHECK(!clamp_instrument(in));
    CHECK(!clamp_part(part));
  }
}

TEST(names_are_checked) {
  Instrument in;
  default_instrument(in);
  memset(in.name, 'x', kNameSize);
  CHECK(!validate_instrument(in));  // no terminator
  clamp_instrument(in);
  CHECK_EQ(strlen(in.name), kNameSize - 1);
  in.name[2] = '\n';
  CHECK(!validate_instrument(in));
  clamp_instrument(in);
  CHECK_EQ(in.name[2], '?');
  set_instrument_name(in, "A name that is far too long");
  CHECK(strcmp(in.name, "A name that is ") == 0);
  set_instrument_name(in, nullptr);
  CHECK(in.name[0] == 0 && validate_instrument(in));
  in.format = 2;
  CHECK(!validate_instrument(in));
}

TEST(defaults_and_presets_are_valid) {
  Instrument in;
  default_instrument(in);
  CHECK(validate_instrument(in));
  CHECK(!clamp_instrument(in));
  for (uint8_t i = 0; i < kPartCount; i++) {
    Part part;
    default_part(i, part);
    CHECK(validate_part(part));
    CHECK_EQ(part.enabled, i == 0 ? 1 : 0);
  }
  CHECK(preset_count() >= 24);
  for (size_t i = 0; i < preset_count(); i++) {
    const Instrument &p = preset(i).instrument;
    const unsigned before = test::failures;
    CHECK(validate_instrument(p));
    CHECK(p.name[0] != 0);
    // A filtered oscillator with no filter type would be silent.
    for (const Oscillator &o : p.osc) CHECK(o.filter == 0 || p.filter_mode != 0);
    CHECK(p.osc[0].wave != WAVE_SILENT);
    for (size_t k = 0; k < i; k++) {
      CHECK(strcmp(p.name, preset(k).instrument.name) != 0);
      // Categories come in one block each.
      if (strcmp(preset(i).category, preset(i - 1).category) != 0) {
        CHECK(strcmp(preset(i).category, preset(k).category) != 0);
      }
    }
    if (test::failures != before) printf("    preset %s\n", p.name);
  }
  CHECK(&preset(9999) == &preset(0));
}

TEST(part_key_range_must_be_ordered) {
  Part part;
  default_part(0, part);
  part.key_low = 70;
  part.key_high = 50;
  CHECK(!validate_part(part));
  CHECK(clamp_part(part));
  CHECK(part.key_low == 50 && part.key_high == 70);
  part.voices = 0;
  CHECK(!validate_part(part));
  default_part(0, part);
  part.sid = kSidCount;
  CHECK(!validate_part(part));
  default_part(0, part);
  part.slot = kInstrumentSlots;
  CHECK(!validate_part(part));
}
