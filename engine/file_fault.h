/*
 * File: file_fault.h
 * Description: Why a tune file was refused, for a console. The link only
 *   carries result 5.
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_FILE_FAULT_H
#define QSID_FILE_FAULT_H

#include <stdint.h>

namespace qsid {

enum FileFault : uint8_t {
  FILE_OK = 0,
  FILE_DAMAGED,        // the checksum is wrong
  FILE_BAD_SIZE,       // empty, or bigger than the module takes
  FILE_NOT_SID,        // neither PSID nor RSID
  FILE_BAD_VERSION,    // a header version that is not known
  FILE_BAD_HEADER,     // cut short, or values that cannot be
  FILE_TOO_LONG,       // runs past the end of C64 memory
  FILE_BAD_START,      // RSID that loads or starts where a C64 cannot
  FILE_NEEDS_PLAYER,   // Compute's Sidplayer data
  FILE_NEEDS_BASIC,    // an RSID that is a BASIC program
  FILE_FAULT_COUNT
};

// A few plain words, to go after "file refused: ". Never null.
const char *file_fault_text(FileFault fault);

}  // namespace qsid

#endif  // QSID_FILE_FAULT_H
