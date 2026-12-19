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

const char *file_fault_text(FileFault fault) {
  switch (fault) {
    case FILE_OK: return "nothing is wrong";
    case FILE_DAMAGED: return "damaged on the way, the checksum is wrong";
    case FILE_BAD_SIZE: return "empty or too big";
    case FILE_NOT_SID: return "not a SID file";
    case FILE_BAD_VERSION: return "unknown version of the SID file format";
    case FILE_BAD_HEADER: return "cut short, or its header is damaged";
    case FILE_TOO_LONG: return "does not fit in C64 memory";
    case FILE_BAD_START: return "loads or starts at an impossible address";
    case FILE_NEEDS_PLAYER: return "needs Compute's Sidplayer, which is not here";
    case FILE_NEEDS_BASIC: return "needs C64 BASIC, which is not here";
    case FILE_FAULT_COUNT: break;
  }
  return "unknown reason";
}

FileFault check_tune(const uint8_t *file, size_t size, Tune &out) {
  if (file == nullptr || size < 4) return FILE_NOT_SID;
  Tune tune = {};
  if (memcmp(file, "RSID", 4) == 0) {
    tune.rsid = true;
  } else if (memcmp(file, "PSID", 4) != 0) {
    return FILE_NOT_SID;
  }
  if (size < kHeaderV1) return FILE_BAD_HEADER;
  const unsigned version = big16(file + 4);
  if (version < (tune.rsid ? 2u : 1u) || version > 4) return FILE_BAD_VERSION;
  const size_t header = version == 1 ? kHeaderV1 : kHeaderV2;
  size_t offset = big16(file + 6);
  if (offset < header || offset >= size) return FILE_BAD_HEADER;

  tune.load = big16(file + 8);
  tune.init = big16(file + 10);
  tune.play = big16(file + 12);
  tune.songs = big16(file + 14);
  tune.start = big16(file + 16);
  tune.speed = static_cast<uint32_t>(big16(file + 18)) << 16 | big16(file + 20);

  if (version >= 2) {
    const uint16_t flags = big16(file + 0x76);
    if (tune.rsid && (flags & kFlagRsidBasic) != 0) return FILE_NEEDS_BASIC;
    if (!tune.rsid && (flags & kFlagMus) != 0) return FILE_NEEDS_PLAYER;
    tune.clock = flags >> 2 & 3;
    tune.model = flags >> 4 & 3;
    if (version >= 3) tune.sid2 = extra_sid(file[0x7A]);
    if (version >= 4) tune.sid3 = extra_sid(file[0x7B]);
  }
  if (tune.rsid && (tune.load != 0 || tune.play != 0 || tune.speed != 0)) {
    return FILE_BAD_HEADER;
  }

  // Load address 0: the first two bytes of the data hold the real one, low byte
  // first.
  if (tune.load == 0) {
    if (size - offset < 3) return FILE_BAD_HEADER;
    tune.load = static_cast<uint16_t>(file[offset] | file[offset + 1] << 8);
    offset += 2;
  }
  if (size - offset > 0x10000u - tune.load) return FILE_TOO_LONG;
  tune.data = file + offset;
  tune.length = static_cast<uint32_t>(size - offset);

  if (tune.init == 0) tune.init = tune.load;
  if (tune.play == 0xFFFF) tune.play = 0;  // an old way to say the same
  if (tune.songs < 1 || tune.songs > 256) return FILE_BAD_HEADER;
  if (tune.start < 1 || tune.start > tune.songs) tune.start = 1;
  if (tune.rsid && !rsid_addresses_ok(tune)) return FILE_BAD_START;

  out = tune;
  return FILE_OK;
}

}  // namespace qsid
