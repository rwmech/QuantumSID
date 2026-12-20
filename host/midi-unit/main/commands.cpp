/*
 * commands.cpp
 * Description: turns a line from the console into a command, with every number checked
 * Status: complete, tested on a PC by tests/commands_test.cpp
 * Required: commands.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "commands.h"

#include <string.h>

namespace commands {
namespace {

struct Word {
    const char *at;
    size_t length;
    bool is(const char *s) const { return strlen(s) == length && !memcmp(s, at, length); }
};

// At most four digits, so it cannot overflow
bool number(const Word &w, int low, int high, int &out)
{
    const bool minus = w.length && w.at[0] == '-';
    const size_t from = minus ? 1 : 0;
    if (w.length == from || w.length > from + 4) return false;
    int v = 0;
    for (size_t i = from; i < w.length; i++) {
        if (w.at[i] < '0' || w.at[i] > '9') return false;
        v = v * 10 + w.at[i] - '0';
    }
    if (minus) v = -v;
    if (v < low || v > high) return false;
    out = v;
    return true;
}

struct Limits {
    int low, high;
};

// What a verb takes: numbers, or one word out of a list
struct Entry {
    const char *name;
    Verb verb;
    int least, most;
    Limits limits[kMostNumbers];
    const char *words[4];
    const char *wrong;
};

constexpr Limits kMidi = {0, 127};

const Entry kEntries[] = {
    {"help", Verb::Help, 0, 0, {}, {}, "help stands alone"},
    {"?", Verb::Help, 0, 0, {}, {}, "? stands alone"},
    {"status", Verb::Status, 0, 0, {}, {}, "status stands alone"},
    {"scale", Verb::Scale, 0, 0, {}, {}, "scale stands alone"},
    {"chord", Verb::Chord, 0, 0, {}, {}, "chord stands alone"},
    {"release", Verb::Release, 0, 0, {}, {}, "release stands alone"},
    {"panic", Verb::Panic, 0, 0, {}, {}, "panic stands alone"},
    {"hold", Verb::Hold, 1, 2, {kMidi, {1, 127}}, {}, "hold KEY [VELOCITY], 60 is the middle C"},
    {"pedal", Verb::Pedal, 1, 1, {}, {"off", "on"}, "pedal on or off"},
    {"channel", Verb::Channel, 1, 1, {{1, 16}}, {}, "channel 1 to 16"},
    {"transpose", Verb::Transpose, 1, 1, {{-48, 48}}, {}, "transpose -48 to 48"},
    {"range", Verb::Range, 2, 2, {kMidi, kMidi}, {}, "range LOWEST HIGHEST, 0 to 127"},
    {"curve", Verb::Curve, 1, 1, {}, {"played", "soft", "hard", "fixed"}, "curve played, soft, hard or fixed"},
    {"sound", Verb::Sound, 1, 3, {{0, 128}, kMidi, kMidi}, {}, "sound PROGRAM [BANK MSB] [BANK LSB], program 1 to 128, 0 for none"},
    {"volume", Verb::Volume, 1, 1, {kMidi}, {}, "volume 0 to 127"},
    {"cable", Verb::Cable, 1, 1, {{1, 16}}, {}, "cable 1 to 16"},
    {"clock", Verb::Clock, 1, 1, {}, {"off", "on"}, "clock on or off"},
    {"tempo", Verb::Tempo, 1, 1, {{0, 300}}, {}, "tempo 20 to 300, 0 stops"},
    {"ping", Verb::Ping, 0, 0, {}, {}, "ping stands alone"},
};

}  // namespace

const char *const kHelp =
    "status                 gear, counters, the longest times since the last status\n"
    "scale                  eight notes up from the middle C\n"
    "chord                  ten keys at once, and the pitch wheel on top\n"
    "hold KEY [VELOCITY]    a key down, 60 is the middle C\n"
    "pedal on|off           the sustain pedal\n"
    "release                let go of everything, as when the band is gone\n"
    "panic                  silence at once, and an end for every key there is\n"
    "channel N              1 to 16, the channel of the gear\n"
    "transpose N            -48 to 48 half steps\n"
    "range LOW HIGH         the keys it takes, before transpose\n"
    "curve NAME             played, soft, hard or fixed\n"
    "sound P [MSB] [LSB]    program 1 to 128, bank 0 0 if left out. sound 0: none\n"
    "volume N               0 to 127, of the gear\n"
    "cable N                1 to 16, for an adapter with several ports\n"
    "clock on|off           pass on MIDI clock, start and stop\n"
    "tempo N                a clock to try it with, 20 to 300, 0 stops\n"
    "ping                   ask the gear who it is, and time the answer\n";

const char *parse(const char *line, size_t length, Command &out)
{
    out = {};
    if (length > kMaxLine) return "line too long";
    constexpr int kMaxWords = 1 + kMostNumbers;
    Word words[kMaxWords];
    int count = 0;
    for (size_t i = 0; i < length;) {
        if (line[i] == ' ' || line[i] == '\t') {
            i++;
            continue;
        }
        if (line[i] < 33 || line[i] > 126) return "only plain text";
        if (count == kMaxWords) return "too many words";
        const size_t from = i;
        while (i < length && line[i] > 32 && line[i] < 127) i++;
        words[count++] = {line + from, i - from};
    }
    if (!count) return nullptr;

    for (const Entry &e : kEntries) {
        if (!words[0].is(e.name)) continue;
        Command c;
        c.verb = e.verb;
        c.count = count - 1;
        if (c.count < e.least || c.count > e.most) return e.wrong;
        for (int i = 0; i < c.count; i++) {
            if (!e.words[0]) {
                if (!number(words[1 + i], e.limits[i].low, e.limits[i].high, c.number[i])) return e.wrong;
                continue;
            }
            c.number[i] = -1;
            for (int w = 0; w < 4 && e.words[w]; w++) {
                if (words[1 + i].is(e.words[w])) c.number[i] = w;
            }
            if (c.number[i] < 0) return e.wrong;
        }
        if (c.verb == Verb::Range && c.number[0] > c.number[1]) return e.wrong;
        if (c.verb == Verb::Tempo && c.number[0] && c.number[0] < 20) return e.wrong;
        out = c;
        return nullptr;
    }
    return "not known, try help";
}

}  // namespace commands
