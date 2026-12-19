// engine_stub.h
// Stands in for engine/ until it lands: renders silence. To be deleted.
// Status: temporary
// Required libraries: none
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace engine_stub {

inline void init(uint32_t) {}
inline void render(int16_t* samples, size_t frames) { std::fill(samples, samples + frames, int16_t{0}); }

constexpr size_t kMaxEncodedFrame = 250;
class FrameDecoder {
public:
    bool push(uint8_t) { return false; }
    bool in_frame() const { return false; }
    void reset() {}
    uint8_t type() const { return 0; }
    uint8_t seq() const { return 0; }
    uint8_t length() const { return 0; }
    const uint8_t* payload() const { return nullptr; }
    uint32_t dropped() const { return 0; }
};
inline size_t encode_frame(uint8_t, uint8_t, const uint8_t*, uint8_t, uint8_t*) { return 0; }

}  // namespace engine_stub
