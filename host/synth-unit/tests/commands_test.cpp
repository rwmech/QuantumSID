/*
 * commands_test.cpp
 * Description: the console commands: what is right, what has to be refused, and random lines
 * Status: complete
 * Required: built and started by run.py
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <memory>
#include <string>

#include "commands.h"

using commands::Command;
using commands::Verb;

namespace {

constexpr int kSounds = 16;
int g_failed = 0;

void check(bool good, const std::string &line, const char *what)
{
    if (good) return;
    g_failed++;
    if (g_failed < 20) printf("FAIL \"%s\": %s\n", line.c_str(), what);
}

const char *parse(const std::string &line, Command &c)
{
    // In a block of its own size, so that a read past the end is one outside of it
    std::unique_ptr<char[]> copy(new char[line.size() + 1]);
    memcpy(copy.get(), line.data(), line.size());
    copy[line.size()] = '7';  // a number that goes on past the end would take it
    return commands::parse(copy.get(), line.size(), kSounds, c);
}

void right(const std::string &line, Verb verb, int number = commands::kNone, int notes = commands::kNone)
{
    Command c;
    const char *wrong = parse(line, c);
    check(!wrong, line, "was refused");
    check(c.verb == verb && c.number == number && c.notes == notes, line, "was understood as something else");
}

void refused(const std::string &line)
{
    Command c;
    check(parse(line, c) != nullptr, line, "was taken");
    check(c.verb == Verb::Nothing && c.number == commands::kNone, line, "left something behind");
}

// Whatever comes in, what comes out is in range
void in_range(const std::string &line)
{
    Command c;
    if (parse(line, c)) {
        check(c.verb == Verb::Nothing, line, "refused, but does something");
        return;
    }
    bool good = true;
    switch (c.verb) {
    case Verb::Sound: good = c.number >= 0 && c.number < kSounds; break;
    case Verb::Demo: good = c.number >= -1 && c.number < kSounds; break;
    case Verb::Volume: good = c.number >= 0 && c.number <= 100; break;
    case Verb::Voices: good = c.number >= 1 && c.number <= 32; break;
    case Verb::Patch: good = c.number >= 0 && c.number <= 256; break;
    case Verb::Load:
        good = c.number >= commands::kAll && c.number < kSounds && c.notes != 0 && c.notes >= -1 && c.notes <= 32;
        break;
    default: good = c.number == commands::kNone; break;
    }
    check(good && (c.verb == Verb::Load || c.notes == commands::kNone), line, "a number out of range got through");
}

}  // namespace

int main()
{
    right("", Verb::Nothing);
    right("  \t ", Verb::Nothing);
    right("help", Verb::Help);
    right("?", Verb::Help);
    right(" list ", Verb::List);
    right("sound 0", Verb::Sound, 0);
    right("sound 15", Verb::Sound, 15);
    right("demo", Verb::Demo);
    right("demo  3", Verb::Demo, 3);
    right("volume 100", Verb::Volume, 100);
    right("volume 0", Verb::Volume, 0);
    right("voices 32", Verb::Voices, 32);
    right("load", Verb::Load);
    right("load 4", Verb::Load, 4);
    right("load 4 12", Verb::Load, 4, 12);
    right("load all", Verb::Load, commands::kAll);
    right("load all 8", Verb::Load, commands::kAll, 8);
    right("stop", Verb::Stop);
    right("status", Verb::Status);
    right("patch 256", Verb::Patch, 256);

    for (const char *line : {"sound", "sound 16", "sound -1", "sound x", "sound 1 2", "sound 00001", "sound 4294967296",
                             "sound all", "volume 101", "volume", "volume 1e1", "volume 99999999999999999999",
                             "voices 0", "voices 33", "sound :", "volume 1:", "voices 1;", "load 16", "load 1 0", "load 1 33", "load 1 2 3", "load 1 all",
                             "demo 1 1", "stop 1", "list 1", "patch 257", "lis", "listt", "LIST", "nonsense",
                             "sound 1\x01", "s\xc3\xbcnd 1"})
        refused(line);
    refused(std::string("sound\0 1", 8));
    refused(std::string(81, 'a'));
    refused(std::string(100000, '9'));

    uint32_t seed = 1;
    const auto random = [&seed](uint32_t below) {
        seed = seed * 1664525 + 1013904223;
        return (seed >> 8) % below;
    };
    const char *const words[] = {"sound", "demo", "volume", "voices", "load", "patch", "stop", "all", "list", "status"};
    for (int i = 0; i < 300000; i++) {
        std::string line;
        for (uint32_t n = random(5); n; n--) {
            switch (random(4)) {
            case 0: line += words[random(10)]; break;
            case 1: line += std::to_string(random(1u << random(20))); break;
            case 2: line += static_cast<char>(random(256)); break;
            default: line += std::to_string(static_cast<int>(random(80)) - 20); break;
            }
            if (random(8)) line += ' ';
        }
        in_range(line);
    }
    printf("commands: %s\n", g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
