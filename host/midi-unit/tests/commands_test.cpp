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

#include <initializer_list>
#include <memory>
#include <string>

#include "commands.h"

using commands::Command;
using commands::Verb;

namespace {

int g_failed = 0;

void check(bool good, const std::string &line, const char *what)
{
    if (good) return;
    g_failed++;
    if (g_failed < 20) printf("FAIL commands: \"%s\" %s\n", line.c_str(), what);
}

const char *parse(const std::string &line, Command &c)
{
    // In a block of its own size, so that a read past the end is one outside of it
    std::unique_ptr<char[]> copy(new char[line.size() + 1]);
    memcpy(copy.get(), line.data(), line.size());
    copy[line.size()] = '7';  // a number that goes on past the end would take it
    return commands::parse(copy.get(), line.size(), c);
}

void right(const std::string &line, Verb verb, std::initializer_list<int> numbers = {})
{
    Command c;
    const char *wrong = parse(line, c);
    check(!wrong, line, "was refused");
    bool same = c.verb == verb && c.count == static_cast<int>(numbers.size());
    int i = 0;
    for (const int n : numbers) same = same && c.number[i++] == n;
    check(same, line, "was understood as something else");
}

void refused(const std::string &line)
{
    Command c;
    check(parse(line, c) != nullptr, line, "was taken");
    check(c.verb == Verb::Nothing && c.count == 0, line, "left something behind");
}

bool within(int v, int low, int high) { return v >= low && v <= high; }

// Whatever comes in, what comes out is in range
void in_range(const std::string &line)
{
    Command c;
    if (parse(line, c)) {
        check(c.verb == Verb::Nothing, line, "was refused and does something");
        return;
    }
    const int *n = c.number;
    bool good = c.count >= 0 && c.count <= commands::kMostNumbers;
    switch (c.verb) {
    case Verb::Hold: good = good && c.count >= 1 && within(n[0], 0, 127) && (c.count < 2 || within(n[1], 1, 127)); break;
    case Verb::Pedal: case Verb::Clock: good = good && c.count == 1 && within(n[0], 0, 1); break;
    case Verb::Channel: case Verb::Cable: good = good && c.count == 1 && within(n[0], 1, 16); break;
    case Verb::Transpose: good = good && c.count == 1 && within(n[0], -48, 48); break;
    case Verb::Range: good = good && c.count == 2 && within(n[0], 0, n[1]) && n[1] <= 127; break;
    case Verb::Curve: good = good && c.count == 1 && within(n[0], 0, 3); break;
    case Verb::Volume: good = good && c.count == 1 && within(n[0], 0, 127); break;
    case Verb::Sound:
        good = good && c.count >= 1 && within(n[0], 0, 128) && within(n[1], 0, 127) && within(n[2], 0, 127);
        break;
    case Verb::Tempo: good = good && c.count == 1 && (n[0] == 0 || within(n[0], 20, 300)); break;
    default: good = good && c.count == 0; break;
    }
    check(good, line, "lets a number out of range through");
}

}  // namespace

int main()
{
    right("", Verb::Nothing);
    right("  \t ", Verb::Nothing);
    right("help", Verb::Help);
    right("?", Verb::Help);
    right(" status ", Verb::Status);
    right("scale", Verb::Scale);
    right("chord", Verb::Chord);
    right("hold 60", Verb::Hold, {60});
    right("hold 127 1", Verb::Hold, {127, 1});
    right("pedal on", Verb::Pedal, {1});
    right("pedal off", Verb::Pedal, {commands::kOff});
    right("release", Verb::Release);
    right("panic", Verb::Panic);
    right("channel 16", Verb::Channel, {16});
    right("transpose -48", Verb::Transpose, {-48});
    right("transpose 48", Verb::Transpose, {48});
    right("range 21 108", Verb::Range, {21, 108});
    right("range 60 60", Verb::Range, {60, 60});
    right("curve played", Verb::Curve, {0});
    right("curve fixed", Verb::Curve, {3});
    right("sound 1", Verb::Sound, {1});
    right("sound 128 127 0", Verb::Sound, {128, 127, 0});
    right("volume 0", Verb::Volume, {0});
    right("volume 127", Verb::Volume, {127});
    right("cable 2", Verb::Cable, {2});
    right("clock on", Verb::Clock, {1});
    right("tempo 0", Verb::Tempo, {0});
    right("tempo 300", Verb::Tempo, {300});
    right("ping", Verb::Ping);

    for (const char *line : {"hold", "hold 128", "hold -1", "hold 60 0", "hold 60 128", "hold 60 1 1", "hold x", "hold 6:",
                             "pedal", "pedal 1", "pedal On", "pedal on on", "channel 0", "channel 17", "channel", "channel 1.5",
                             "channel 4294967297", "channel 00001", "transpose 49", "transpose -49", "transpose --1", "transpose -",
                             "range 1", "range 61 60", "range 0 128", "range 1 2 3", "curve", "curve 1", "curve loud", "sound",
                             "sound 129", "sound 1 128", "sound 1 1 128", "sound 1 1 1 1", "cable 0", "cable 17", "volume", "volume 128",
                             "volume -1", "volume 1 1", "clock 1",
                             "tempo 19", "tempo 301", "tempo -20", "ping usb", "status 1", "scale 2", "help me", "STATUS", "stat",
                             "statuss", "nonsense", "hold 6\x01", "h\xc3\xbchold 1"})
        refused(line);
    refused(std::string("hold\0 1", 7));
    refused(std::string(81, 'a'));
    refused(std::string(81, ' '));
    refused(std::string(100000, '9'));

    uint32_t seed = 1;
    const auto random = [&seed](uint32_t below) {
        seed = seed * 1664525 + 1013904223;
        return (seed >> 8) % below;
    };
    const char *const words[] = {"hold", "pedal", "on", "off", "channel", "transpose", "range", "curve", "soft", "sound",
                                 "cable", "clock", "tempo", "ping", "volume", "fixed"};
    for (int i = 0; i < 300000; i++) {
        std::string line = random(3) ? words[random(16)] : "";
        if (random(8)) line += ' ';
        for (uint32_t n = random(5); n; n--) {
            switch (random(4)) {
            case 0: line += words[random(16)]; break;
            case 1: line += std::to_string(random(1u << random(20))); break;
            case 2: line += static_cast<char>(random(256)); break;
            default: line += std::to_string(static_cast<int>(random(200)) - 60); break;
            }
            if (random(8)) line += ' ';
        }
        in_range(line);
    }
    printf("commands: %s\n", g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
