/*
 * notation_test.cpp
 * Description: PC tests of the mapper setup as text: the example of docs/mapper.md, every rule
 *              that refuses a file, names, limits, writing it back, and random damage
 * Status: complete
 * Required: notation.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "notation.h"

#include <chrono>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include "test.h"
#include "text.h"

using namespace notation;

namespace {

// As in docs/mapper.md, "The notation"
const char kExample[] =
    "quantumband 1\n"
    "device akai = 1234:5678 \"Example 49\"\n"
    "device pads = 1234:9abc \"Example Pads\"\n"
    "instrument sid = sid \"SID\"\n"
    "instrument bass = synth \"Synth\"\n"
    "instrument flute = synth \"Synth 2\"\n"
    "instrument drums = sampler \"Drums\"\n"
    "instrument piano = gear \"Example Piano\"\n"
    "\n"
    "akai:*:keys0..59   -> bass -12      # a split, the lower part an octave down\n"
    "akai:*:keys60..127 -> flute piano   # and two layered above\n"
    "akai:1:cc74    -> sid:1-filter-cutoff#4105 20..100%\n"
    "akai:*:touch   -> sid:volume 50..100%\n"
    "pads:10:note36 -> drums:note36\n"
    "pads:10:note37 -> drums:note38 sid:mute toggle   # two at once\n"
    "pads:10:note38 -> none\n"
    "pads:*:cc20    -> band:tempo 60..180\n"
    "pads:*:cc21    -> piano:2:cc7 backwards\n";

Doc doc, again;  // too big for the stack

// The same setup. Where a line came from, and the lines kept for later, are not written by
// write(), so they are not compared
bool same(const Doc &a, const Doc &b)
{
    static Doc x, y;
    x = a;
    y = b;
    for (int l = 0; l < kMostLines; l++) {
        x.line[l].at = y.line[l].at = 0;
    }
    x.later = y.later = 0;
    memset(x.later_line, 0, sizeof x.later_line);
    memset(y.later_line, 0, sizeof y.later_line);
    return memcmp(&x, &y, sizeof x) == 0;
}
Mistakes why;
char text[kMostBytes + 1], text2[kMostBytes + 1];

bool reads(const std::string &s) { return read(s.data(), s.size(), doc, why); }

bool empty(const Doc &d)
{
    static const Doc kNothing = {};
    return memcmp(&d, &kNothing, sizeof d) == 0;
}

// Refused, with the line said, and nothing kept
// The reason is checked only where it is given: most mistakes are refused by more than one check.
void refused(const std::string &s, int line, const char *what, const char *reason = nullptr)
{
    const bool ok = reads(s);
    CHECK(!ok);
    CHECK(empty(doc));
    CHECK(why.count >= 1);
    if (why.count >= 1 && why.list[0].line != line) {
        printf("    %s: line %d, expected %d: %s\n", what, why.list[0].line, line, why.list[0].what);
        CHECK_EQ(why.list[0].line, line);
    }
    if (reason && why.count >= 1 && strcmp(why.list[0].what, reason) != 0) {
        printf("    %s: \"%s\", expected \"%s\"\n", what, why.list[0].what, reason);
        CHECK(false);
    }
    if (ok) {
        printf("    taken: %s\n", what);
    }
}

const std::string kHead = "quantumband 1\ndevice akai = 1234:5678 \"Example 49\"\ninstrument sid = sid \"SID\"\ninstrument bass = synth \"Synth\"\n";

// A line after the head, on line 5
void bad_line(const std::string &line) { refused(kHead + line + "\n", 5, line.c_str()); }
void good_line(const std::string &line)
{
    const bool ok = reads(kHead + line + "\n");
    if (!ok) {
        printf("    refused: %s: %s\n", line.c_str(), why.list[0].what);
    }
    CHECK(ok);
    const size_t n = write(doc, text, sizeof text);  // and it comes back the same
    CHECK(n > 0);
    CHECK(read(text, n, again, why));
    CHECK(same(doc, again));
}

uint32_t seed = 12345;
uint32_t next_random()
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

}  // namespace

TEST(the_example_of_the_doc_reads)
{
    CHECK(reads(kExample));
    CHECK_EQ(why.count, 0);
    CHECK_EQ(doc.devices, 2);
    CHECK_EQ(doc.instruments, 5);
    CHECK_EQ(doc.lines, 9);
    CHECK_EQ(doc.targets, 11);
    CHECK_EQ(doc.device[1].vendor, 0x1234);
    CHECK_EQ(doc.device[1].product, 0x9abc);
    CHECK_EQ(strcmp(doc.device[1].name, "Example Pads"), 0);
    CHECK_EQ(strcmp(doc.instrument[4].kind, "gear"), 0);
    const Line &split = doc.line[0];
    CHECK(split.source.control == Control::Keys && split.source.low == 0 && split.source.high == 59 && split.source.channel == 0);
    CHECK(doc.target[0].does == Does::Play && doc.target[0].instrument == 1 && doc.target[0].transpose == -12);
    CHECK_EQ(doc.line[1].count, 2);
    const Target &cutoff = doc.target[doc.line[2].first];
    CHECK(cutoff.does == Does::Setting && cutoff.setting == 4105 && strcmp(cutoff.setting_name, "1-filter-cutoff") == 0);
    CHECK(cutoff.ranged && cutoff.low == 20 && cutoff.high == 100);
    CHECK(doc.line[2].source.channel == 1 && doc.line[2].source.control == Control::Cc && doc.line[2].source.low == 74);
    CHECK(doc.line[3].source.control == Control::Touch);
    const Target &mute = doc.target[doc.line[5].first + 1];
    CHECK(mute.does == Does::Mute && mute.words == kToggle && mute.instrument == 0);
    CHECK(doc.target[doc.line[6].first].does == Does::None);
    const Target &tempo = doc.target[doc.line[7].first];
    CHECK(tempo.does == Does::Tempo && tempo.ranged && tempo.low == 60 && tempo.high == 180);
    const Target &cc = doc.target[doc.line[8].first];
    CHECK(cc.does == Does::Cc && cc.channel == 2 && cc.number == 7 && cc.words == kBackwards && cc.instrument == 4);
    const Target &note = doc.target[doc.line[4].first];
    CHECK(note.does == Does::Note && note.channel == 1 && note.number == 36);
}

TEST(what_is_written_reads_back_the_same)
{
    CHECK(reads(kExample));
    const size_t n = write(doc, text, sizeof text);
    CHECK(n > 0);
    CHECK_EQ(strlen(text), n);
    CHECK(read(text, n, again, why));
    CHECK(same(doc, again));
    const size_t n2 = write(again, text2, sizeof text2);
    CHECK_EQ(n, n2);
    CHECK_EQ(strcmp(text, text2), 0);
    CHECK(strstr(text, "akai:*:keys0..59 -> bass -12\n") != nullptr);
    CHECK(strstr(text, "pads:10:note37 -> drums:note38 sid:mute toggle\n") != nullptr);
    CHECK(strstr(text, "pads:*:cc21 -> piano:2:cc7 backwards\n") != nullptr);
    CHECK(strstr(text, "device pads = 1234:9abc \"Example Pads\"\n") != nullptr);
    CHECK_EQ(write(doc, text, n), 0u);  // no room for the 0 at the end
    CHECK_EQ(text[0], 0);
    CHECK_EQ(write(doc, text, n + 1), n);
}

TEST(lines_may_come_in_any_order_and_with_windows_ends)
{
    std::string s = "# a comment first\r\n\r\nquantumband 1\r\nakai:*:keys -> chosen +12\r\ndevice akai = ABCD:00ff \"A\"\r\n";
    CHECK(reads(s));
    CHECK_EQ(doc.device[0].vendor, 0xabcd);
    CHECK_EQ(doc.device[0].product, 0x00ff);
    CHECK(doc.target[0].does == Does::Chosen && doc.target[0].transpose == 12);
    CHECK(reads("quantumband 1\ndevice akai = 1234:5678 \"A # not a comment\"\n"));
    CHECK_EQ(strcmp(doc.device[0].name, "A # not a comment"), 0);
    CHECK(reads("quantumband 1\ndevice akai = 1234:5678 \"\"\n\tdevice b = 1234:5678 \"Two\" # same maker, other name\n"));
    CHECK_EQ(doc.devices, 2);
    CHECK_EQ(doc.device[0].name[0], 0);
    CHECK(reads("quantumband 1"));  // without an end on the last line
    CHECK_EQ(doc.devices, 0);
}

TEST(each_target_and_word)
{
    good_line("akai:*:keys -> none");
    good_line("akai:*:keys -> chosen -48");
    good_line("akai:*:keys -> sid bass +7");
    good_line("akai:*:keys -> sid sid +12");  // the same one an octave apart
    good_line("akai:16:keys0..0 -> sid");
    good_line("akai:*:note0 -> sid:choose");
    good_line("akai:*:note127 -> sid:tune bass:tunestop band:next band:previous band:tap band:run band:stop");
    good_line("akai:*:cc0 -> sid:voice1 sid:voice2 sid:voice3 hold");
    good_line("akai:*:cc119 -> sid:volume 0..100% backwards jump");
    good_line("akai:*:bend -> sid:#0 toggle");
    good_line("akai:*:cc1 -> sid:mute hold");
    good_line("akai:*:cc2 -> band:tempo 30..300 jump");
    good_line("akai:*:cc3 -> sid:16:cc119 0..127 bass:note0 sid:1:note1");
    good_line("akai:*:cc4 -> sid:x#65535 99..100%");
    CHECK(reads(kHead + "akai:*:cc3 -> sid:16:cc119 0..127 bass:note0 sid:1:note1\n"));
    CHECK(doc.target[0].channel == 16 && doc.target[1].channel == 1 && doc.target[2].channel == 1 && doc.target[2].number == 1);
    CHECK(write(doc, text, sizeof text) > 0);
    CHECK(strstr(text, "akai:*:cc3 -> sid:16:cc119 0..127 bass:note0 sid:note1\n") != nullptr);  // channel 1 is said by nothing
}

TEST(a_file_with_a_mistake_is_refused_as_a_whole)
{
    refused("", 0, "nothing");
    refused("\n\n# only comments\n", 0, "only comments");
    refused("quantumband 2\n", 1, "a later version");
    refused("quantumband\n", 1, "no version");
    refused("device akai = 1234:5678 \"A\"\n", 1, "no head");
    refused("quantumband 1 2\n", 1, "more in the head");
    refused(kHead + "device akai = 1234:5678 \"B\"\n", 5, "a device twice");
    refused(kHead + "device sid = 1234:5678 \"B\"\n", 5, "a device with the name of an instrument");
    refused(kHead + "device x = 12345:5678 \"B\"\n", 5, "five digits");
    refused(kHead + "device x = 12g4:5678 \"B\"\n", 5, "not hex");
    refused(kHead + "device x = 1234-5678 \"B\"\n", 5, "no colon");
    refused(kHead + "device x = 1234:5678 B\n", 5, "no quotes");
    refused(kHead + "device x = 1234:5678 \"B\n", 5, "a quote without its end");
    refused(kHead + "device x = 1234:5678 \"B\"x\n", 5, "something right after the quote");
    refused(kHead + "akai:*:keys -> s\"id\n", 5, "a quote inside a word", "a quote inside a word");
    refused(kHead + "device x 1234:5678 \"B\"\n", 5, "no =");
    refused(kHead + "device x = 1234:5678 \"B\" more\n", 5, "more after the name");
    refused(kHead + "instrument x = SID \"B\"\n", 5, "a kind in capitals");
    refused(kHead + "instrument x = sid\n", 5, "an instrument without a name");
    for (const char *key : {"none", "chosen", "band", "jump", "hold", "toggle", "backwards", "1sid", "-sid", "Sid", "a_b", "abcdefghijklm", "s.d"}) {
        refused(kHead + "instrument " + key + " = sid \"B\"\n", 5, key);
        CHECK(!key_ok(key));
    }
    CHECK(key_ok("abcdefghijkl") && key_ok("s-1") && key_ok("a"));
    CHECK(!key_ok("") && !key_ok(nullptr));
    refused(kHead + "akai:*:keys -> sid\nakai:*:cc1 -> nobody:volume\n", 6, "an instrument that is not in it");
    bad_line("nobody:*:keys -> sid");
    bad_line("akai:0:keys -> sid");
    bad_line("akai:17:keys -> sid");
    bad_line("akai:01:keys -> sid");
    bad_line("akai::keys -> sid");
    bad_line("akai:*:keys60..59 -> sid");
    bad_line("akai:*:keys0..128 -> sid");
    bad_line("akai:*:keys0..10% -> sid");
    bad_line("akai:*:note128 -> sid:choose");
    bad_line("akai:*:cc120 -> sid:volume");
    bad_line("akai:*:cc-1 -> sid:volume");
    bad_line("akai:*:cc1");
    bad_line("akai:*:cc1 ->");
    bad_line("akai:*:cc1 -> 50..100%");
    bad_line("akai:*:cc1 => sid:volume");
    bad_line("akai:*:keys -> sid:volume");
    bad_line("akai:*:keys -> band:next");
    bad_line("akai:*:keys -> sid 10..20%");
    bad_line("akai:*:keys -> sid backwards");
    bad_line("akai:*:keys -> sid +49");
    bad_line("akai:*:keys -> sid +12 -12");
    bad_line("akai:*:keys -> sid +1x");
    bad_line("akai:*:keys -> none sid");
    bad_line("akai:*:keys -> sid sid");
    bad_line("akai:*:keys -> chosen chosen");
    bad_line("akai:*:cc1 -> none sid:volume");
    bad_line("akai:*:cc1 -> sid");
    bad_line("akai:*:cc1 -> chosen");
    bad_line("akai:*:cc1 -> sid:volume +12");
    bad_line("akai:*:cc1 -> sid:volume 0..101%");
    bad_line("akai:*:cc1 -> sid:volume 50..50%");
    bad_line("akai:*:cc1 -> sid:volume 60..50%");
    bad_line("akai:*:cc1 -> sid:volume 0..100");
    bad_line("akai:*:cc1 -> sid:volume 0..50% 0..60%");
    bad_line("akai:*:cc1 -> sid:volume toggle hold");
    bad_line("akai:*:cc1 -> sid:volume jump jump");
    bad_line("akai:*:cc1 -> band:tempo 60..180%");
    bad_line("akai:*:cc1 -> band:tempo 29..180");
    bad_line("akai:*:cc1 -> band:tempo 60..301");
    bad_line("akai:*:cc1 -> band:tempo toggle");
    bad_line("akai:*:cc1 -> band:next jump");
    bad_line("akai:*:cc1 -> sid:mute 0..100%");
    bad_line("akai:*:cc1 -> sid:mute backwards");
    bad_line("akai:*:cc1 -> sid:choose toggle");
    bad_line("akai:*:cc1 -> sid:cc1 0..128");
    bad_line("akai:*:cc1 -> sid:cc120");
    bad_line("akai:*:cc1 -> sid:note128");
    bad_line("akai:*:cc1 -> sid:0:note1");
    bad_line("akai:*:cc1 -> sid:17:note1");
    bad_line("akai:*:cc1 -> sid:1:volume");
    bad_line("akai:*:cc1 -> sid:voice4");
    bad_line("akai:*:cc1 -> sid:voice0");
    bad_line("akai:*:cc1 -> nosuch:pan");
    bad_line("akai:*:cc1 -> sid:Pan");
    bad_line("akai:*:cc1 -> band:pan sid:voice4");
    bad_line("akai:*:knob1 -> sid:volume nosuch");
    bad_line("pads:*:program -> sid");
    bad_line("akai:17:program -> sid");
    bad_line("akai:*:keysplit -> sid");
    bad_line("akai:*:cc1 -> sid:Cutoff#5");
    bad_line("akai:*:cc1 -> sid:cutoff#65536");
    bad_line("akai:*:cc1 -> sid:cutoff#");
    bad_line("akai:*:cc1 -> sid:cutoff#05");
    bad_line("akai:*:cc1 -> sid:mute sid:mute");
    bad_line("akai:*:cc1 -> sid:mute \"sid\"");
    bad_line("akai:*:cc1 -> s\"id:mute");
    bad_line("akai:*:cc1 -> sid:volume sid:mute bass:volume bass:mute sid:voice1 sid:voice2 sid:voice3 bass:voice1 bass:voice2");
    good_line("akai:*:cc1 -> sid:volume sid:mute bass:volume bass:mute sid:voice1 sid:voice2 sid:voice3 bass:voice1");
    refused(kHead + "akai:*:cc1 -> sid:mute\nakai:*:cc1 -> sid:volume\n", 6, "a source twice");
    refused(kHead + "akai:*:keys0..60 -> sid\nakai:*:keys60..127 -> bass\n", 6, "parts that overlap");
    good_line("akai:*:keys0..59 -> sid\nakai:*:keys60..127 -> bass\nakai:1:keys0..127 -> bass");  // a channel goes first
    good_line("akai:*:cc1 -> sid:mute\nakai:1:cc1 -> sid:volume");
}

TEST(bytes_that_are_not_text_are_refused)
{
    std::string nul = kHead + "akai:*:keys -> sid\n";
    nul[nul.size() - 3] = 0;
    refused(nul, 5, "a 0 in a line");
    refused(kHead + "akai:*:keys -> s\x01id\n", 5, "a control byte");
    refused(kHead + "akai:*:keys -> s\xc3\xa9\n", 5, "other letters outside quotes", "only names in quotes may have such letters");
    refused(kHead + "akai:*:keys -> s\x7fid\n", 5, "delete outside quotes", "a byte that is not text");
    refused(kHead + "device x = 1234:5678 \"a\x7f\"\n", 5, "delete in a name");
    refused(kHead + "device x = 1234:5678 \"a\tb\"\n", 5, "a tab in a name");
    refused(kHead + "akai:*:keys -> sid\r\r\n", 5, "two returns");
}

// The owner's decision of 2026-12-21: the board keeps what it cannot run yet and shows it.
// Only what is not the notation at all, or breaks a limit, is a mistake
TEST(lines_not_built_yet_are_kept)
{
    const std::string text = kHead +
                             "akai:*:cc20 -> band:loop1\n"           // 5, a target on the band
                             "akai:*:cc21 -> sid:pan 0..100% jump\n"  // 6, on an instrument, words behind it
                             "group live = akai \"Live\"\n"           // 7, a declaration
                             "live:*:keys -> sid\n"                  // 8, with that declaration
                             "akai:*:program -> sid:choose\n"        // 9, a control
                             "akai:*:cc22 -> sid:volume live\n"      // 10, a known target and one of the declaration
                             "akai:*:keys -> sid\n";                 // 11 runs
    CHECK(reads(text));
    CHECK_EQ(doc.lines, 1);
    CHECK_EQ(doc.line[0].at, 11);
    CHECK_EQ(doc.targets, 1);
    CHECK_EQ(doc.later, 6);
    const int at[] = {5, 6, 7, 8, 9, 10};
    const Later kinds[] = {Later::Target, Later::Target, Later::Declaration, Later::Source, Later::Source, Later::Target};
    for (int i = 0; i < 6 && i < doc.later; i++) {
        CHECK_EQ(doc.later_line[i].at, at[i]);
        CHECK(doc.later_line[i].why == kinds[i]);
    }
    // The short name of a declaration is taken, and a mistake in a kept line is one
    refused(kHead + "group live = akai\ndevice live = 1234:5678 \"X\"\n", 6, "a declaration's name twice", "a short name is used twice: live");
    refused(kHead + "akai:*:cc20 -> band:loop1 nosuch\n", 5, "a mistake after a target for later", "not a target: nosuch");
    refused(kHead + "group 1live = akai\n", 5, "not a short name");
    // A line with a channel goes first on its channel, so it does not overlap one with *
    CHECK(reads(kHead + "akai:*:keys0..59 -> sid\nakai:1:keys30..90 -> bass\n"));
}

TEST(names_in_quotes_are_cleaned)
{
    CHECK(reads("quantumband 1\ndevice a = 1234:5678 \"  Bad \xff\xfe name \xc3  \"\ninstrument b = sid \"\xe2\x82 SID\"\n"));
    CHECK_EQ(strcmp(doc.device[0].name, "Bad  name"), 0);
    CHECK_EQ(strcmp(doc.instrument[0].name, "SID"), 0);
    CHECK(clean_utf8(doc.device[0].name, 100) == doc.device[0].name);  // as the page needs it
}

TEST(lines_that_end_in_cr_alone_are_said_once)
{
    const std::string text = "quantumband 1\rdevice akai = 1234:5678 \"A\"\r";
    CHECK(!reads(text));
    CHECK_EQ(why.count, 1);
    CHECK_EQ(why.list[0].line, 1);
    CHECK_EQ(strcmp(why.list[0].what, "a line ends in CR alone. Lines end in LF or CR LF"), 0);
}

TEST(names_are_cut_where_a_letter_ends)
{
    CHECK(reads("quantumband 1\ndevice a = 1234:5678 \"Grand piano \xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\"\n"));
    CHECK_EQ(strlen(doc.device[0].name), 30u);  // 12 and 9 letters of two bytes: the tenth does not fit
    CHECK(reads("quantumband 1\ndevice a = 1234:5678 \"0123456789012345678901234567890123456789\"\n"));
    CHECK_EQ(strlen(doc.device[0].name), 31u);
    CHECK(write(doc, text, sizeof text) > 0);
    CHECK(read(text, strlen(text), again, why));
    CHECK(same(doc, again));
}

TEST(the_limits_of_a_file)
{
    std::string big = "quantumband 1\n";
    for (int i = 0; i < kMostDevices; i++) {
        big += "device d" + std::to_string(i) + " = 1234:" + std::to_string(1000 + i) + " \"Device\"\n";
    }
    for (int i = 0; i < kMostInstruments; i++) {
        big += "instrument i" + std::to_string(i) + " = synth \"Instrument\"\n";
    }
    const std::string full = big;
    int targets = 0;
    for (int d = 0; d < kMostDevices && targets < kMostTargets; d++) {
        for (int cc = 0; cc < 4 && targets < kMostTargets; cc++) {
            std::string line = "d" + std::to_string(d) + ":*:cc" + std::to_string(cc) + " ->";
            for (int t = 0; t < 4; t++, targets++) {
                line += " i" + std::to_string(t) + ":#" + std::to_string(1000 + cc) + " 0..100%";
            }
            big += line + "\n";
        }
    }
    CHECK(reads(big));
    CHECK_EQ(doc.targets, kMostTargets);
    refused(big + "d0:*:cc100 -> i0:volume\n", 90, "257 targets");
    refused(full + "device d16 = 1234:5678 \"Device\"\n", 26, "17 devices");
    refused(full + "instrument i8 = synth \"Instrument\"\n", 26, "9 instruments");
    std::string many = "quantumband 1\n";
    for (int i = 1; i < kMostLines; i++) {
        many += "# line\n";
    }
    CHECK(reads(many));
    refused(many + "# one more\n", 401, "401 lines");
    refused(kHead + "# " + std::string(159, 'x') + "\n", 5, "161 bytes");
    CHECK(reads(kHead + "# " + std::string(158, 'x') + "\r\n"));  // the end of a line does not count
    std::string huge = "quantumband 1\n" + std::string(kMostBytes - 13, '#');
    CHECK_EQ(huge.size(), kMostBytes + 1);
    refused(huge, 0, "larger than 32 KB");
    CHECK(!read(nullptr, 0, doc, why));

    // As large as it can be, timed as a stand-in for the board, which is about 20 times slower
    std::string longest = full;
    for (int d = 0; d < kMostDevices; d++) {
        for (int cc = 0; cc < 16; cc++) {
            const std::string line = "d" + std::to_string(d) + ":*:cc" + std::to_string(cc) + " -> i" + std::to_string(cc % 8) +
                                     ":" + std::string(20, 'x') + "#" + std::to_string(100 + cc) + " 10..90% backwards jump";
            longest += line + "\n";
        }
    }
    while (longest.size() + 160 < kMostBytes) {
        longest += "# " + std::string(156, 'c') + "\n";
    }
    CHECK(longest.size() <= kMostBytes);
    const auto start = std::chrono::steady_clock::now();
    const int runs = 50;
    bool all = true;
    for (int i = 0; i < runs; i++) {
        all = all && reads(longest);
    }
    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / runs;
    CHECK(all);
    printf("reading %u bytes, %d lines and %d targets takes %.0f us on this PC\n", static_cast<unsigned>(longest.size()),
           doc.lines + doc.devices + doc.instruments, doc.targets, us);
}

TEST(a_line_too_long_to_write_loses_the_names_of_its_settings)
{
    std::string s = kHead + "akai:*:cc1 ->";
    for (int i = 0; i < 8; i++) {
        s += " sid:" + std::string(28, 'a' + static_cast<char>(i)) + "#" + std::to_string(i) + " 0..100%";
    }
    s += "\n";
    // Longer than 160 bytes is refused, so the Doc is made by hand
    CHECK(!reads(s));
    CHECK(reads(kHead + "akai:*:cc1 -> sid:a#0\n"));
    Doc &d = doc;
    d.line[0].count = 8;
    for (int i = 0; i < 8; i++) {
        Target &t = d.target[i];
        t = Target();
        t.does = Does::Setting;
        t.setting = static_cast<uint16_t>(i);
        memset(t.setting_name, 'a' + i, 28);
        t.ranged = true;
        t.high = 100;
    }
    d.targets = 8;
    CHECK(fit(d));
    const size_t n = write(d, text, sizeof text);
    CHECK(n > 0);
    CHECK(strstr(text, "akai:*:cc1 -> sid:#0 0..100% sid:#1 0..100%") != nullptr);
    CHECK(read(text, n, again, why));
    CHECK_EQ(again.target[7].setting, 7);
    for (int i = 0; i < 8; i++) {
        d.target[i].words = kBackwards | kJump | kToggle;
        d.target[i].setting = static_cast<uint16_t>(65528 + i);
    }
    CHECK(fit(d));
    CHECK_EQ(write(d, text, sizeof text), 0u);  // too long even so
}

TEST(a_doc_that_does_not_fit_is_not_written)
{
    CHECK(reads(kExample));
    const Doc good = doc;
    std::vector<Doc> bad;
    Doc d = good;
    d.line[0].source.device = 2;
    bad.push_back(d);
    d = good;
    d.target[0].instrument = 5;
    bad.push_back(d);
    d = good;
    d.targets = 12;
    bad.push_back(d);
    d = good;
    d.line[1].first = 0;
    bad.push_back(d);
    d = good;
    d.line[0].count = 0;
    bad.push_back(d);
    d = good;
    d.device[0].name[5] = '"';
    bad.push_back(d);
    d = good;
    memset(d.device[0].name, 'x', sizeof d.device[0].name);  // no end
    bad.push_back(d);
    d = good;
    strcpy(d.instrument[0].key, "none");
    bad.push_back(d);
    d = good;
    strcpy(d.instrument[0].key, "akai");
    bad.push_back(d);
    d = good;
    d.target[0].does = static_cast<Does>(40);
    bad.push_back(d);
    d = good;
    d.line[0].source.control = static_cast<Control>(9);
    bad.push_back(d);
    d = good;
    d.devices = -1;
    bad.push_back(d);
    d = good;
    d.lines = kMostLines + 1;
    bad.push_back(d);
    d = good;
    d.target[doc.line[2].first].setting_name[0] = 'A';
    bad.push_back(d);
    d = good;
    d.device[0].name[3] = '\xb7';  // not UTF-8, which read() would drop: found by the fuzzer
    bad.push_back(d);
    d = good;
    d.instrument[0].name[0] = ' ';  // read() would trim it
    bad.push_back(d);
    for (const Doc &b : bad) {
        CHECK(!fit(b));
        CHECK_EQ(write(b, text, sizeof text), 0u);
    }
    CHECK(fit(good));
}

// Damage at random: nothing goes wrong, and what is taken is written and read back the same
TEST(random_damage_does_no_harm)
{
    const std::string base = kExample;
    int taken = 0;
    for (int run = 0; run < 20000; run++) {
        std::string s = base;
        const int changes = 1 + static_cast<int>(next_random() % 4);
        for (int c = 0; c < changes; c++) {
            const size_t at = next_random() % s.size();
            switch (next_random() % 4) {
            case 0: s[at] = static_cast<char>(next_random()); break;
            case 1: s.erase(at, 1 + next_random() % 8); break;
            case 2: s.insert(at, 1, " :#.-+%\"\n09azK"[next_random() % 14]); break;
            default: s.insert(at, s.substr(next_random() % s.size(), next_random() % 20)); break;
            }
        }
        if (!reads(s)) {
            CHECK(empty(doc));
            CHECK(why.count >= 1);
            continue;
        }
        taken++;
        const size_t n = write(doc, text, sizeof text);
        CHECK(n > 0);
        CHECK(read(text, n, again, why));
        CHECK(same(doc, again));
        CHECK_EQ(write(again, text2, sizeof text2), n);
        CHECK_EQ(strcmp(text, text2), 0);
    }
    printf("%d of 20000 damaged files were still fit, and came back the same\n", taken);
    CHECK(taken > 100);
}

TEST(the_first_ten_mistakes_are_kept)
{
    std::string s = kHead;
    for (int i = 0; i < 15; i++) {
        s += "device x" + std::to_string(i) + " = 1234\n";
    }
    CHECK(!reads(s));
    CHECK_EQ(why.count, 15);
    CHECK_EQ(why.list[0].line, 5);
    CHECK_EQ(why.list[9].line, 14);
    CHECK(strlen(why.list[9].what) > 0);
    CHECK(reads(kExample));
    CHECK_EQ(why.count, 0);
}
