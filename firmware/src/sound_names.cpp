// sound_names.cpp
// Key and preset names for the console, see sound_names.h.
// Status: complete, tested in firmware/tests
// Required libraries: common/
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include "sound_names.h"

#include <cstdlib>

#include "qsid_presets.h"

namespace sound_names {
namespace {

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// The whole text must be one number.
bool parse_number(const char* text, long minimum, long maximum, uint8_t& value) {
    char* end = nullptr;
    const long parsed = strtol(text, &end, 10);
    if (end == text || *end != '\0' || parsed < minimum || parsed > maximum) return false;
    value = static_cast<uint8_t>(parsed);
    return true;
}

}  // namespace

bool parse_key(const char* text, uint8_t& key) {
    if (parse_number(text, 0, 127, key)) return true;
    static constexpr int8_t kSemitones[] = {9, 11, 0, 2, 4, 5, 7};  // a to g
    const char letter = lower(*text);
    if (letter < 'a' || letter > 'g') return false;
    int semitone = kSemitones[letter - 'a'];
    ++text;
    if (*text == '#') {
        ++semitone;
        ++text;
    } else if (lower(*text) == 'b') {
        --semitone;
        ++text;
    }
    const bool negative = *text == '-';
    if (negative) ++text;
    if (text[0] < '0' || text[0] > '9' || text[1] != '\0') return false;
    const int octave = negative ? '0' - text[0] : text[0] - '0';
    const int number = (octave + 1) * 12 + semitone;
    if (number < 0 || number > 127) return false;
    key = static_cast<uint8_t>(number);
    return true;
}

bool find_preset(const char* text, uint8_t& index) {
    const size_t count = qsid::preset_count();
    if (*text == '\0' || count == 0) return false;
    if (parse_number(text, 0, static_cast<long>(count) - 1, index)) return true;
    bool found = false;
    for (size_t i = 0; i < count; ++i) {
        const char* name = qsid::preset(i).instrument.name;
        size_t length = 0;
        while (text[length] != '\0' && length < qsid::kNameSize && lower(text[length]) == lower(name[length])) ++length;
        if (text[length] != '\0') continue;
        const bool whole_name = length == qsid::kNameSize || name[length] == '\0';
        if (found && !whole_name) continue;
        index = static_cast<uint8_t>(i);
        found = true;
        if (whole_name) break;
    }
    return found;
}

}  // namespace sound_names
