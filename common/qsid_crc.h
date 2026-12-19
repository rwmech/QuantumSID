/*
 * File: qsid_crc.h
 * Description: CRC-16/CCITT-FALSE for frames and CRC-32 (IEEE) for tune files.
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_CRC_H
#define QSID_CRC_H

#include <stddef.h>
#include <stdint.h>

namespace qsid {

constexpr uint16_t kCrc16Init = 0xFFFF;

// Poly 0x1021, init 0xFFFF, no reflection, no final xor. "123456789" is 0x29B1.
// To continue over a second buffer, pass the previous result as `crc`.
uint16_t crc16(const uint8_t *data, size_t len, uint16_t crc = kCrc16Init);

// The zip and Ethernet CRC-32. "123456789" is 0xCBF43926. To continue over a
// second buffer, pass the previous result as `crc`, the way zlib does.
uint32_t crc32(const uint8_t *data, size_t len, uint32_t crc = 0);

}  // namespace qsid

#endif  // QSID_CRC_H
