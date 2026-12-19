/*
 * File: tune_builder.h
 * Description: Builds small PSID and RSID files in memory for the tests.
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_TUNE_BUILDER_H
#define QSID_TUNE_BUILDER_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <initializer_list>

namespace test {

// A version 2 file with one song, PAL, 8580, loaded at $1000. Change the header
// with the setters and add code with at().
struct TuneFile {
  static constexpr size_t kHeader = 0x7C;
  uint8_t bytes[kHeader + 2 + 0x10000 + 16] = {};
  size_t size = kHeader;
  uint16_t load = 0x1000;

  explicit TuneFile(bool rsid = false, uint16_t load_address = 0x1000)
      : load(load_address) {
    memcpy(bytes, rsid ? "RSID" : "PSID", 4);
    set16(4, 2);
    set16(6, kHeader);
    set16(8, rsid ? 0 : load);
    set16(10, load);                                         // init
    set16(12, rsid ? 0 : static_cast<uint16_t>(load + 64));  // play
    set16(14, 1);
    set16(16, 1);
    set16(0x76, 1 << 2 | 2 << 4);
    if (rsid) {
      bytes[kHeader] = static_cast<uint8_t>(load);
      bytes[kHeader + 1] = static_cast<uint8_t>(load >> 8);
      size = kHeader + 2;
    }
  }

  void set16(size_t offset, unsigned value) {
    bytes[offset] = static_cast<uint8_t>(value >> 8);
    bytes[offset + 1] = static_cast<uint8_t>(value);
  }
  void play(uint16_t address) { set16(12, address); }
  void cia() { bytes[0x15] |= 1; }
  void clock_and_model(unsigned clock, unsigned model) {
    set16(0x76, clock << 2 | model << 4);
  }

  // Places code at a C64 address at or above the load address.
  TuneFile &at(uint16_t address, std::initializer_list<int> code) {
    size_t to = first() + address - load;
    for (int byte : code) bytes[to++] = static_cast<uint8_t>(byte);
    if (to > size) size = to;
    return *this;
  }

 private:
  size_t first() const {
    return kHeader + (bytes[8] == 0 && bytes[9] == 0 ? 2 : 0);
  }
};

}  // namespace test

#endif  // QSID_TUNE_BUILDER_H
