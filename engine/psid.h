/*
 * File: psid.h
 * Description: Reads and checks a PSID or RSID file header.
 * Status: complete for versions 1 to 4
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_PSID_H
#define QSID_PSID_H

#include <stddef.h>
#include <stdint.h>

#include "file_fault.h"
namespace qsid {

enum TuneClock : uint8_t {
  CLOCK_UNKNOWN = 0,
  CLOCK_PAL = 1,
  CLOCK_NTSC = 2,
  CLOCK_ANY = 3,
};

enum TuneModel : uint8_t {
  MODEL_UNKNOWN = 0,
  MODEL_6581 = 1,
  MODEL_8580 = 2,
  MODEL_ANY = 3,
};

struct Tune {
  const uint8_t *data;  // what goes into C64 memory, points into the file
  uint32_t length;      // 1 or more, load + length is at most 65536
  uint16_t load;
  uint16_t init;
  uint16_t play;   // 0: the tune installs its own interrupt
  uint16_t songs;  // 1 to 256
  uint16_t start;  // 1 to songs
  uint32_t speed;  // a bit per song, 1 is CIA timing, 0 one call per frame
  bool rsid;
  uint8_t clock;  // TuneClock
  uint8_t model;  // TuneModel
  uint8_t sid2;   // address of a second SID, bits 4 to 11, or 0
  uint8_t sid3;

  // True if this song is timed by CIA 1 timer A. Songs after 32 use bit 31.
  bool cia_timed(unsigned song) const {
    return (speed >> (song > 32 ? 31 : song - 1) & 1) != 0;
  }
};

// FILE_OK, or why this player cannot run the file. Then `out` is left alone.
// `out` keeps pointing into `file`.
FileFault check_tune(const uint8_t *file, size_t size, Tune &out);
inline bool parse_tune(const uint8_t *file, size_t size, Tune &out) {
  return check_tune(file, size, out) == FILE_OK;
}

}  // namespace qsid

#endif  // QSID_PSID_H
