// sound_names.h
// Turns what someone types on the console into a key and a preset.
// Status: complete, tested in firmware/tests
// Required libraries: common/
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>

namespace sound_names {

// "c4" is middle C, key 60. Takes sharps and flats ("f#3", "bb2") and plain key
// numbers from 0 to 127.
bool parse_key(const char* text, uint8_t& key);

// A preset by number or by name, or else the first whose name starts with the text.
// Upper and lower case are the same.
bool find_preset(const char* text, uint8_t& index);

}  // namespace sound_names
