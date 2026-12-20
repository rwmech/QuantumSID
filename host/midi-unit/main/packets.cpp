/*
 * packets.cpp
 * Description: MIDI messages in and out of the 4-byte packets of USB MIDI 1.0, and the answer to
 *              the question who the gear is
 * Status: complete, tested on a PC by tests/port_test.cpp
 * Required: packets.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "packets.h"

#include <string.h>

namespace packets {

int pack(const Message &m, uint8_t out[8])
{
    memset(out, 0, 8);  // what a short message leaves free has to be 0
    const uint8_t head = m.cable << 4;
    if (m.size == 6) {  // exclusive: it goes on, and it ends with three bytes
        out[0] = head | 0x4;
        memcpy(out + 1, m.data, 3);
        out[4] = head | 0x7;
        memcpy(out + 5, m.data + 3, 3);
        return 8;
    }
    out[0] = head | (m.data[0] >= 0xf0 ? 0xf : m.data[0] >> 4);
    memcpy(out + 1, m.data, m.size);
    return 4;
}

void Reader::read(const uint8_t *p, int length, Out &out)
{
    // Bytes in a packet for each code number. 0 and 1 are reserved, F is a single byte
    static const uint8_t kBytes[16] = {0, 0, 2, 3, 3, 1, 2, 3, 3, 3, 3, 3, 2, 2, 3, 1};
    for (; length >= 4; p += 4, length -= 4) {
        const uint8_t cable = p[0] >> 4, code = p[0] & 15;
        const int n = kBytes[code];
        const bool ends = code >= 5 && code <= 7;
        if (code >= 4 && code <= 7 && !(code == 5 && p[1] > 0x7f && p[1] != 0xf7)) {
            if (p[1] == 0xf0) {
                length_ = 0;
                cable_ = cable;
            } else if (!length_ || cable != cable_) {
                continue;  // its begin was never seen, or it is somebody else's
            }
            for (int i = 1; i <= n; i++) {
                if (length_ < kMost) exclusive_[length_] = p[i];
                if (length_ <= kMost) length_++;
            }
            if (ends) {
                if (is_answer(exclusive_, length_) || is_question(exclusive_, length_)) {
                    out.identity(exclusive_, length_);
                }
                length_ = 0;
            }
            continue;
        }
        if (!n || p[1] < 0x80 || p[1] == 0xf0 || p[1] == 0xf7) continue;
        // The code has to go with the message, or its length would be wrong
        if (code >= 8 && code < 15 && p[1] >> 4 != code) continue;
        if (code == 15 && p[1] < 0xf8) continue;
        if ((n > 1 && p[2] > 0x7f) || (n > 2 && p[3] > 0x7f)) continue;
        out.message(p + 1, n);
    }
}

bool is_answer(const uint8_t *d, int length)
{
    return length >= 8 && length <= 17 && d[0] == 0xf0 && d[1] == 0x7e && d[3] == 0x06 && d[4] == 0x02 &&
           d[length - 1] == 0xf7;
}

bool is_question(const uint8_t *d, int length)
{
    return length == 6 && d[0] == 0xf0 && d[1] == 0x7e && d[3] == 0x06 && d[4] == 0x01 && d[5] == 0xf7;
}

}  // namespace packets
