/*
 * commands.h
 * Description: turns a line from the console into a command, with every number checked
 * Status: complete, tested on a PC by tests/commands_test.cpp
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>

namespace commands {

constexpr size_t kMaxLine = 80;
constexpr int kMaxNotes = 32;
constexpr int kMaxPatch = 256;  // AMY's own patches in the bench image
constexpr int kNone = -1;       // a number that was left out
constexpr int kAll = -2;

enum class Verb { Nothing, Help, List, Sound, Voices, Volume, Demo, Stop, Load, Status, Patch };

struct Command {
    Verb verb = Verb::Nothing;
    int number = kNone;  // of the sound, or the value
    int notes = kNone;   // for the load test
};

// Null when it is fine, or what is wrong in words. An empty line is fine and does Nothing.
const char *parse(const char *line, size_t length, int sounds, Command &out);

extern const char *const kHelp;

}  // namespace commands
