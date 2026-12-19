/*
 * File: psid.cpp
 * Description: Reads and checks a PSID or RSID file header, see psid.h.
 * Status: complete for versions 1 to 4
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "psid.h"

#include <string.h>

namespace qsid {

namespace {

constexpr size_t kHeaderV1 = 0x76;
constexpr size_t kHeaderV2 = 0x7C;

constexpr uint16_t kFlagMus = 1;        // needs a player that is not in the file
constexpr uint16_t kFlagRsidBasic = 2;  // a BASIC program

uint16_t big16(const uint8_t *p) {
  return static_cast<uint16_t>(p[0] << 8 | p[1]);
}

// The header gives bits 4 to 11 of the address. Odd values and the ranges that
// belong to other chips mean that there is no such SID.
uint8_t extra_sid(uint8_t value) {
  const bool valid =
      (value & 1) == 0 && value >= 0x42 && (value < 0x80 || value >= 0xE0);
  return valid ? value : 0;
}

// An RSID must be able to load and start on a real C64.
bool rsid_addresses_ok(const Tune &tune) {
  if (tune.load < 0x07E8 || tune.init < tune.load) return false;
  if (static_cast<uint32_t>(tune.init - tune.load) >= tune.length) return false;
  const unsigned block = tune.init >> 12;
  return block != 0xA && block != 0xB && block < 0xD;
}

}  // namespace

bool parse_tune(const uint8_t *file, size_t size, Tune &out) {
  if (file == nullptr || size < kHeaderV1) return false;
  Tune tune = {};
  if (memcmp(file, "RSID", 4) == 0) {
    tune.rsid = true;
  } else if (memcmp(file, "PSID", 4) != 0) {
    return false;
  }

  const unsigned version = big16(file + 4);
  if (version < (tune.rsid ? 2u : 1u) || version > 4) return false;
  const size_t header = version == 1 ? kHeaderV1 : kHeaderV2;
  size_t offset = big16(file + 6);
  if (offset < header || offset >= size) return false;

  tune.load = big16(file + 8);
  tune.init = big16(file + 10);
  tune.play = big16(file + 12);
  tune.songs = big16(file + 14);
  tune.start = big16(file + 16);
  tune.speed = static_cast<uint32_t>(big16(file + 18)) << 16 | big16(file + 20);

  if (version >= 2) {
    const uint16_t flags = big16(file + 0x76);
    if ((flags & (tune.rsid ? kFlagRsidBasic : kFlagMus)) != 0) return false;
    tune.clock = flags >> 2 & 3;
    tune.model = flags >> 4 & 3;
    if (version >= 3) tune.sid2 = extra_sid(file[0x7A]);
    if (version >= 4) tune.sid3 = extra_sid(file[0x7B]);
  }
  if (tune.rsid && (tune.load != 0 || tune.play != 0 || tune.speed != 0)) {
    return false;
  }

  // Load address 0: the first two bytes of the data hold the real one, low byte
  // first.
  if (tune.load == 0) {
    if (size - offset < 3) return false;
    tune.load = static_cast<uint16_t>(file[offset] | file[offset + 1] << 8);
    offset += 2;
  }
  if (size - offset > 0x10000u - tune.load) return false;
  tune.data = file + offset;
  tune.length = static_cast<uint32_t>(size - offset);

  if (tune.init == 0) tune.init = tune.load;
  if (tune.play == 0xFFFF) tune.play = 0;  // an old way to say the same
  if (tune.songs < 1 || tune.songs > 256) return false;
  if (tune.start < 1 || tune.start > tune.songs) tune.start = 1;
  if (tune.rsid && !rsid_addresses_ok(tune)) return false;

  out = tune;
  return true;
}

}  // namespace qsid
