/*
 * File: qsid_crc.cpp
 * Description: CRC-16 and CRC-32, 4 bits at a time from 16 entry tables. Small
 *   enough for any target and a few percent of a core at 1 Mbaud.
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "qsid_crc.h"

namespace qsid {

namespace {

constexpr uint16_t kCrc16Table[16] = {
    0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50A5, 0x60C6, 0x70E7,
    0x8108, 0x9129, 0xA14A, 0xB16B, 0xC18C, 0xD1AD, 0xE1CE, 0xF1EF};

constexpr uint32_t kCrc32Table[16] = {
    0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
    0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
    0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C};

}  // namespace

uint16_t crc16(const uint8_t *data, size_t len, uint16_t crc) {
  uint32_t c = crc;
  for (size_t i = 0; i < len; i++) {
    c = (c << 4) ^ kCrc16Table[((c >> 12) ^ (data[i] >> 4)) & 0x0F];
    c = (c << 4) ^ kCrc16Table[((c >> 12) ^ data[i]) & 0x0F];
  }
  return static_cast<uint16_t>(c);
}

uint32_t crc32(const uint8_t *data, size_t len, uint32_t crc) {
  uint32_t c = ~crc;
  for (size_t i = 0; i < len; i++) {
    c ^= data[i];
    c = (c >> 4) ^ kCrc32Table[c & 0x0F];
    c = (c >> 4) ^ kCrc32Table[c & 0x0F];
  }
  return ~c;
}

}  // namespace qsid
