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

// Digits only, at most four of them, so it cannot overflow
bool number(const Word &w, int low, int high, int &out)
{
    if (!w.length || w.length > 4) return false;
    int v = 0;
    for (size_t i = 0; i < w.length; i++) {
        if (w.at[i] < '0' || w.at[i] > '9') return false;
        v = v * 10 + w.at[i] - '0';
    }
    if (v < low || v > high) return false;
    out = v;
    return true;
}

// What a verb takes: up to one number, and the words for when it is not right
struct Entry {
    const char *name;
    Verb verb;
    int least, most;  // words after the verb
    int low, high;    // high -1: the last sound
    const char *wrong;
};

const Entry kEntries[] = {
    {"help", Verb::Help, 0, 0, 0, 0, "help takes no number"},
    {"?", Verb::Help, 0, 0, 0, 0, "help takes no number"},
    {"list", Verb::List, 0, 0, 0, 0, "list takes no number"},
    {"stop", Verb::Stop, 0, 0, 0, 0, "stop takes no number"},
    {"status", Verb::Status, 0, 0, 0, 0, "status takes no number"},
    {"sound", Verb::Sound, 1, 1, 0, -1, "sound N, the number from list"},
    {"demo", Verb::Demo, 0, 1, 0, -1, "demo [N], the number from list"},
    {"volume", Verb::Volume, 1, 1, 0, 100, "volume 0 to 100"},
    {"voices", Verb::Voices, 1, 1, 1, kMaxNotes, "voices 1 to 32"},
    {"load", Verb::Load, 0, 2, 0, -1, "load [N or all] [most notes, 1 to 32]"},
    {"patch", Verb::Patch, 1, 1, 0, kMaxPatch, "patch 0 to 256"},
};

}  // namespace

const char *const kHelp =
    "list             all sounds with their numbers\n"
    "sound N          choose one\n"
    "demo [N]         play the piece of a sound, the chosen one without N\n"
    "stop             silence, ends a demo or a load test\n"
    "volume N         0 to 100\n"
    "voices N         notes at once, 1 to 32\n"
    "load [N] [most]  more and more held notes until it breaks up. load all: every sound\n"
    "status           load, memory, keyboard\n";

const char *parse(const char *line, size_t length, int sounds, Command &out)
{
    out = {};
    if (length > kMaxLine) return "line too long";
    constexpr int kMaxWords = 3;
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
        const int args = count - 1;
        if (args < e.least || args > e.most) return e.wrong;
        Command c;
        c.verb = e.verb;
        if (args >= 1) {
            if (e.verb == Verb::Load && words[1].is("all")) c.number = kAll;
            else if (!number(words[1], e.low, e.high < 0 ? sounds - 1 : e.high, c.number)) return e.wrong;
        }
        if (args == 2 && !number(words[2], 1, kMaxNotes, c.notes)) return e.wrong;
        out = c;
        return nullptr;
    }
    return "not known, try help";
}

}  // namespace commands
