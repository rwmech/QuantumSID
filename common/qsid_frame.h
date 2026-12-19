/*
 * File: qsid_frame.h
 * Description: Frame encoder and streaming decoder for the QuantumSID link.
 *   Frame: type, seq, payload (0 to 240), CRC-16, COBS encoded, then 0x00.
 * Status: complete for protocol version 1
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_FRAME_H
#define QSID_FRAME_H

#include <stddef.h>
#include <stdint.h>

#include "qsid_protocol.h"

namespace qsid {

constexpr size_t kMaxRawFrame = 2 + kMaxPayload + 2;
// COBS adds one byte up to 254 bytes of input, so one is always enough here.
constexpr size_t kMaxCobsFrame = kMaxRawFrame + 1;
// What encode_frame can write at most, with the 0x00 delimiter.
constexpr size_t kMaxEncodedFrame = kMaxCobsFrame + 1;
static_assert(kMaxRawFrame <= 254, "a frame must fit one COBS block");

// COBS without the delimiter. `out` needs len + len / 254 + 1 bytes and must
// not overlap `in`. Returns the encoded length.
size_t cobs_encode(const uint8_t *in, size_t len, uint8_t *out);

// Returns the decoded length, or 0 if the data is not valid COBS. `out` may be
// the same buffer as `in`; the output is never longer than the input.
size_t cobs_decode(const uint8_t *in, size_t len, uint8_t *out);

// Builds a frame with its delimiter, ready to send. Returns the number of
// bytes written, or 0 if the payload is too long or `out` is too small.
// `payload` may be null when len is 0.
size_t encode_frame(uint8_t type, uint8_t seq, const uint8_t *payload,
                    size_t len, uint8_t *out, size_t out_size);

struct Frame {
  uint8_t type;
  uint8_t seq;
  uint8_t len;
  const uint8_t *payload;  // points into the decoder, see feed()
};

// Feed it every received byte. Anything that is not a whole valid frame is
// dropped and counted, and decoding resumes after the next 0x00.
class FrameDecoder {
 public:
  // True when `byte` completed a valid frame. frame() then stays valid until
  // the next call to feed() or reset().
  bool feed(uint8_t byte);
  const Frame &frame() const { return frame_; }

  // Forget a half received frame, for example after a UART break or error.
  void reset();

  uint32_t good() const { return good_; }
  uint32_t dropped() const { return dropped_; }

 private:
  uint8_t buf_[kMaxCobsFrame] = {};
  size_t fill_ = 0;
  bool overflow_ = false;
  Frame frame_ = {0, 0, 0, nullptr};
  uint32_t good_ = 0;
  uint32_t dropped_ = 0;
};

}  // namespace qsid

#endif  // QSID_FRAME_H
