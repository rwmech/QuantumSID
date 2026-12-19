/*
 * File: qsid_frame.cpp
 * Description: COBS, frame encoder and streaming decoder.
 * Status: complete for protocol version 1
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "qsid_frame.h"

#include <string.h>

#include "qsid_crc.h"

namespace qsid {

size_t cobs_encode(const uint8_t *in, size_t len, uint8_t *out) {
  size_t code_at = 0;
  size_t w = 1;
  uint8_t code = 1;
  for (size_t i = 0; i < len; i++) {
    if (in[i] != 0) {
      out[w++] = in[i];
      code++;
    }
    if (in[i] == 0 || (code == 0xFF && i + 1 < len)) {
      out[code_at] = code;
      code_at = w++;
      code = 1;
    }
  }
  out[code_at] = code;
  return w;
}

size_t cobs_decode(const uint8_t *in, size_t len, uint8_t *out) {
  size_t r = 0;
  size_t w = 0;
  while (r < len) {
    const uint8_t code = in[r++];
    if (code == 0) return 0;
    const size_t run = code - 1u;
    if (run > len - r) return 0;
    for (size_t i = 0; i < run; i++) {
      const uint8_t b = in[r++];
      if (b == 0) return 0;
      out[w++] = b;
    }
    if (code != 0xFF && r < len) out[w++] = 0;
  }
  return w;
}

size_t encode_frame(uint8_t type, uint8_t seq, const uint8_t *payload,
                    size_t len, uint8_t *out, size_t out_size) {
  if (len > kMaxPayload || (len != 0 && payload == nullptr)) return 0;
  if (out == nullptr || out_size < len + 6) return 0;
  uint8_t raw[kMaxRawFrame];
  raw[0] = type;
  raw[1] = seq;
  if (len != 0) memcpy(raw + 2, payload, len);
  const size_t body = 2 + len;
  put_u16(raw + body, crc16(raw, body));
  const size_t n = cobs_encode(raw, body + 2, out);
  out[n] = 0;
  return n + 1;
}

bool FrameDecoder::feed(uint8_t byte) {
  if (byte != 0) {
    if (fill_ < sizeof(buf_)) {
      buf_[fill_++] = byte;
    } else {
      overflow_ = true;
    }
    return false;
  }
  const size_t encoded = fill_;
  const bool too_long = overflow_;
  fill_ = 0;
  overflow_ = false;
  // Extra delimiters between frames are harmless, not errors.
  if (encoded == 0) return false;
  if (!too_long) {
    const size_t n = cobs_decode(buf_, encoded, buf_);
    if (n >= 4 && n <= kMaxRawFrame &&
        crc16(buf_, n - 2) == get_u16(buf_ + n - 2)) {
      frame_.type = buf_[0];
      frame_.seq = buf_[1];
      frame_.len = static_cast<uint8_t>(n - 4);
      frame_.payload = buf_ + 2;
      good_++;
      return true;
    }
  }
  dropped_++;
  return false;
}

void FrameDecoder::reset() {
  fill_ = 0;
  overflow_ = false;
}

}  // namespace qsid
