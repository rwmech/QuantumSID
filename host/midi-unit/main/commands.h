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
constexpr int kMostNumbers = 3;

enum class Verb {
    Nothing, Help, Status, Scale, Chord, Hold, Pedal, Release, Panic, Channel, Transpose, Range, Curve, Sound,
    Cable, Clock, Tempo, Ping
};

// Numbers are as typed, so channels, programs and cables count from 1
struct Command {
    Verb verb = Verb::Nothing;
    int count = 0;  // numbers that were given
    int number[kMostNumbers] = {};  // for a word out of a list: its place in there
};

// The words, in the order of their numbers
constexpr int kOff = 0;  // of "off" and "on"
constexpr int kUsb = 0;  // of "usb" and "din"

// Null when it is fine, or what is wrong in words. An empty line is fine and does Nothing.
const char *parse(const char *line, size_t length, Command &out);

extern const char *const kHelp;

}  // namespace commands
