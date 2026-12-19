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

}  // namespace engine_stub
