/*
 * help_test.cpp
 * Description: PC tests for web/help.js: no setting and no built-in sound without a text
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo, common/
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>

#include <string>

#include "qsid_instrument.h"
#include "qsid_presets.h"
#include "test.h"

namespace {

// Next to the folder of this file. Line ends do not matter.
std::string read_help()
{
    std::string path = __FILE__;
    path = path.substr(0, path.find_last_of("/\\") + 1) + "../web/help.js";
    std::string text;
    if (FILE *f = fopen(path.c_str(), "rb")) {
        for (int c; (c = fgetc(f)) != EOF;) {
            if (c != '\r') {
                text += char(c);
            }
        }
        fclose(f);
    }
    return text;
}

// The entries between `const NAME = {` and its end
std::string part(const std::string &text, const char *name)
{
    const size_t from = text.find(std::string("const ") + name + " = {");
    const size_t to = text.find("\n};", from);
    return from == std::string::npos || to == std::string::npos ? "" : text.substr(from, to - from + 1);
}

// What stands behind the name of an entry, up to the end of its line
std::string entry(const std::string &part, const std::string &name)
{
    const std::string start = "\n  '" + name + "': ";
    const size_t at = part.find(start);
    return at == std::string::npos ? "" : part.substr(at + start.size(), part.find('\n', at + 1) - at - start.size());
}

// osc1_wave has a text of its own or shares the one for osc_wave, like the page does it
std::string shared(const std::string &key)
{
    const bool many = key.compare(0, 3, "osc") == 0 || key.compare(0, 4, "step") == 0;
    const size_t digit = key.find_first_of("0123456789");
    return many && digit != std::string::npos ? key.substr(0, digit) + key.substr(digit + 1) : key;
}

bool helped(const std::string &help, const std::string &plain, const std::string &key)
{
    if (entry(help, key).size() > 20 || entry(help, shared(key)).size() > 20) {
        return true;
    }
    // On the short list: either plain, or covered by a text that has to exist
    const std::string by = entry(plain, shared(key));
    return by == "''," || (by.size() > 3 && !entry(help, by.substr(1, by.size() - 3)).empty());
}

}  // namespace

TEST(help_covers_every_setting)
{
    const std::string text = read_help();
    const std::string help = part(text, "HELP"), plain = part(text, "PLAIN");
    CHECK(!help.empty() && !plain.empty());
    int count = 0;
    for (const qsid::Field &f : qsid::instrument_fields()) {
        if (strcmp(f.key, "name") == 0) {
            continue;
        }
        count++;
        if (!helped(help, plain, f.key)) {
            printf("    %s has no text in web/help.js and is not on the PLAIN list\n", f.key);
            CHECK(false);
        }
    }
    CHECK(count > 60);
    CHECK(!helped(help, plain, "osc1_new_thing"));
}

TEST(help_has_a_line_for_every_sound)
{
    const std::string sounds = part(read_help(), "SOUND_HELP");
    CHECK(!sounds.empty());
    size_t lines = 0;
    for (size_t at = 0; (at = sounds.find("\n  '", at)) != std::string::npos; at++) {
        lines++;
    }
    // Not more either: a sound that got another name leaves its old line behind
    CHECK_EQ(lines, qsid::preset_count());
    for (size_t i = 0; i < qsid::preset_count(); i++) {
        const char *name = qsid::preset(i).instrument.name;
        const std::string line = entry(sounds, name);
        if (line.size() < 20 || line.size() > 100) {
            printf("    %s: its line in web/help.js is missing, or has the wrong length\n", name);
            CHECK(false);
        }
    }
}
