/*
 * setups_test.cpp
 * Description: PC tests of the setups on the main board: what a text plays with the band as it
 *              is, how devices and instruments are found, what is not built yet, a change on the
 *              page written back into the text, hostile names and files, and random setups
 * Status: complete
 * Required: setups.h, tests/test.h from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "setups.h"

#include <stdio.h>
#include <string.h>

#include <map>
#include <string>

#include "test.h"

using namespace setups;
using notation::Doc;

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

// Too big for the stack
Doc doc;
Work work;
notation::Mistakes why;
Applied a;
Conductor::View v;
char out[notation::kMostBytes + 1];

bool reads(const std::string &s) { return notation::read(s.data(), s.size(), doc, why); }

void unit(int place, uint8_t kind, const char *called, const char *own = "")
{
    auto &u = v.unit[place - 1];
    u = Conductor::View::Unit();
    u.place = static_cast<uint8_t>(place);
    u.here = true;
    u.kind = kind;
    snprintf(u.called, sizeof u.called, "%s", called);
    snprintf(u.name, sizeof u.name, "%s", own);
    const uint8_t id[6] = {2, 0, 0, 0, 0x10, static_cast<uint8_t>(place)};
    memcpy(u.id, id, 6);
}

void plug(int d, uint16_t vendor, uint16_t product, const char *name)
{
    auto &dev = v.device[d];
    dev = Conductor::View::Device();
    dev.plugged = true;
    dev.vendor = vendor;
    dev.product = product;
    snprintf(dev.name, sizeof dev.name, "%s", name);
    dev.plays = devices::start();
}

// The SID and two synths, the example keyboard at device 1
void example_band()
{
    v = Conductor::View();
    unit(1, band::UNIT_SID, "SID");
    unit(2, band::UNIT_SYNTH, "Synth");
    unit(3, band::UNIT_SYNTH, "Synth 2");
    plug(0, 0x0001, 0x0002, "On the board");
    plug(1, 0x1234, 0x5678, "Example 49");
}

bool is_unit(const devices::Target &t, int place, int transpose)
{
    return !t.chosen && t.id[5] == place && t.id[4] == 0x10 && t.transpose == transpose;
}
bool is_chosen(const devices::Target &t, int transpose = 0) { return t.chosen == 1 && t.transpose == transpose; }

std::string text_of(const char *p, size_t n) { return std::string(p, n); }

// The text after a change on the page, read and run again
std::string changed(const std::string &text, int d, const devices::Setup &s, bool check_back = true)
{
    if (!reads(text)) {
        printf("    the text does not read: %d %s\n", why.list[0].line, why.list[0].what);
        CHECK(false);
        return "";
    }
    apply(doc, v, a, work);
    size_t n = 0;
    const char *problem = write_back(text.data(), text.size(), doc, a, v, d, s, work, out, sizeof out, n);
    if (problem) {
        printf("    %s\n", problem);
        CHECK(false);
        return "";
    }
    const std::string back = text_of(out, n);
    if (!reads(back)) {
        printf("    written back, it does not read: line %d %s\n%s", why.list[0].line, why.list[0].what, back.c_str());
        CHECK(false);
        return back;
    }
    apply(doc, v, a, work);
    if (check_back && !(a.named[d] ? same(a.plays[d], s) : same(s, devices::start()))) {
        printf("    it does not play what was set:\n%s", back.c_str());
        CHECK(false);
    }
    return back;
}

devices::Setup split(int at, int below, int below_transpose, int above)
{
    devices::Setup s = {};
    s.parts = 2;
    s.part[0] = devices::Part{0, static_cast<uint8_t>(at - 1), 1, {}};
    s.part[1] = devices::Part{static_cast<uint8_t>(at), 127, 1, {}};
    const auto to = [](int place, int transpose) {
        devices::Target t = {};
        if (place) {
            const uint8_t id[6] = {2, 0, 0, 0, 0x10, static_cast<uint8_t>(place)};
            memcpy(t.id, id, 6);
        } else {
            t.chosen = 1;
        }
        t.transpose = static_cast<int8_t>(transpose);
        return t;
    };
    s.part[0].target[0] = to(below, below_transpose);
    s.part[1].target[0] = to(above, 0);
    return s;
}

// Setups kept in memory, as the files of the board
struct FakeFiles : Files {
    std::map<std::string, std::string> files;
    std::string used;
    bool broken = false, full = false;
    int writes = 0;
    int list(Name *names, int most) override
    {
        if (broken) {
            return -1;
        }
        int n = 0;
        for (const auto &f : files) {
            if (n < most && f.first.size() <= static_cast<size_t>(kNameLen)) {
                snprintf(names[n++], sizeof names[0], "%s", f.first.c_str());
            }
        }
        return n;
    }
    long read(const char *name, char *to, size_t room) override
    {
        const auto f = files.find(name);
        if (broken || f == files.end() || f->second == "unreadable") {
            return -1;
        }
        if (f->second.size() > room) {
            return static_cast<long>(f->second.size());
        }
        memcpy(to, f->second.data(), f->second.size());
        return static_cast<long>(f->second.size());
    }
    bool write(const char *name, const char *text, size_t len) override
    {
        if (broken || full) {
            return false;
        }
        writes++;
        files[name] = std::string(text, len);
        return true;
    }
    bool remove(const char *name) override { return files.erase(name) == 1; }
    bool in_use(Name &name) override
    {
        snprintf(name, sizeof name, "%s", used.c_str());
        return !used.empty();
    }
    bool keep_in_use(const char *name) override
    {
        used = name;
        return true;
    }
};

Setups::Room room;

}  // namespace

TEST(the_keys_lines_of_a_setup_play)
{
    example_band();
    CHECK(reads(kExample));
    apply(doc, v, a, work);
    CHECK_EQ(a.device_of[0], 1);
    CHECK_EQ(a.device_of[1], -1);  // the pads are not plugged in
    CHECK_EQ(a.place_of[0], 1);
    CHECK_EQ(a.place_of[1], 2);
    CHECK_EQ(a.place_of[2], 3);
    CHECK_EQ(a.place_of[3], 0);  // no drums in the band
    CHECK_EQ(a.place_of[4], 0);
    CHECK(!a.named[0]);  // the keyboard of the board is not in the text
    CHECK(a.named[1]);
    const devices::Setup &s = a.plays[1];
    CHECK_EQ(s.parts, 2);
    CHECK(s.part[0].low == 0 && s.part[0].high == 59 && s.part[0].count == 1 && is_unit(s.part[0].target[0], 2, -12));
    CHECK(s.part[1].low == 60 && s.part[1].high == 127 && s.part[1].count == 1 && is_unit(s.part[1].target[0], 3, 0));
    CHECK(a.line[0].is == Is::Runs);
    CHECK(a.line[1].is == Is::Waits && a.line[1].why == Why::InstrumentAway && a.line[1].which == 4);
    for (int l = 2; l < doc.lines; l++) {
        CHECK(a.line[l].is == Is::NotBuilt && a.line[l].why == Why::Knobs);
    }
    char text[160];
    why_text(doc, a.line[1], text, sizeof text);
    CHECK(strstr(text, "piano") != nullptr);
    // The piano comes, and plays the upper part too
    unit(5, band::UNIT_GEAR, "Example Piano");
    apply(doc, v, a, work);
    CHECK(a.line[1].is == Is::Runs);
    CHECK_EQ(a.plays[1].part[1].count, 2);
    CHECK(is_unit(a.plays[1].part[1].target[1], 5, 0));
    // The pads are plugged in: their lines are knobs and pads, not built yet
    plug(2, 0x1234, 0x9abc, "Example Pads");
    apply(doc, v, a, work);
    CHECK_EQ(a.device_of[1], 2);
    CHECK(a.named[2] && same(a.plays[2], devices::start()));  // no keys line: all to the chosen one
    CHECK(a.line[4].is == Is::NotBuilt);
}

TEST(instruments_are_found_by_kind_and_name_then_by_kind)
{
    v = Conductor::View();
    plug(0, 0x1234, 0x5678, "K");
    unit(4, band::UNIT_SYNTH, "Synth");
    const std::string head = "quantumband 1\ndevice k = 1234:5678 \"K\"\n";
    CHECK(reads(head + "instrument lead = synth \"Lead\"\nk:*:keys -> lead\n"));
    apply(doc, v, a, work);
    CHECK_EQ(a.place_of[0], 4);  // the only synth, whatever its name
    unit(6, band::UNIT_SYNTH, "Synth 2");
    apply(doc, v, a, work);
    CHECK_EQ(a.place_of[0], 0);  // two, and neither is called Lead
    CHECK(a.line[0].is == Is::Waits && a.plays[0].part[0].count == 0);
    CHECK(reads(head + "instrument a = synth \"Lead\"\ninstrument b = synth \"Synth 2\"\nk:*:keys -> a b\n"));
    apply(doc, v, a, work);
    CHECK_EQ(a.place_of[1], 6);  // by its name
    CHECK_EQ(a.place_of[0], 4);  // and then the one that is left
    // By the name it gives itself too, and the kind has to fit
    v.unit[5].called[0] = 0;
    snprintf(v.unit[5].name, sizeof v.unit[5].name, "Synth 2");
    apply(doc, v, a, work);
    CHECK_EQ(a.place_of[1], 6);
    CHECK(reads(head + "instrument a = sid \"Synth\"\ninstrument b = drums \"Synth\"\nk:*:keys -> a b\n"));
    apply(doc, v, a, work);
    CHECK_EQ(a.place_of[0], 0);
    CHECK_EQ(a.place_of[1], 0);
    // One of the band is taken once
    CHECK(reads(head + "instrument a = synth \"Synth\"\ninstrument b = synth \"Synth\"\nk:*:keys -> a b\n"));
    v.unit[5] = Conductor::View::Unit();
    apply(doc, v, a, work);
    CHECK_EQ(a.place_of[0], 4);
    CHECK_EQ(a.place_of[1], 0);
}

TEST(devices_are_found_by_maker_and_product)
{
    v = Conductor::View();
    unit(1, band::UNIT_SID, "SID");
    plug(0, 0x1234, 0x5678, "Left");
    plug(3, 0x1234, 0x5678, "Right");
    CHECK(reads("quantumband 1\ndevice r = 1234:5678 \"Right\"\ndevice o = 1234:5678 \"Other\"\ndevice x = 1234:9999 \"Left\"\n"
                "instrument s = sid \"SID\"\nr:*:keys -> s\no:*:keys -> none\nx:*:keys -> s\n"));
    apply(doc, v, a, work);
    CHECK_EQ(a.device_of[0], 3);  // by name first
    CHECK_EQ(a.device_of[1], 0);  // then the one that is left of that maker and product
    CHECK_EQ(a.device_of[2], -1);  // another product, whatever its name
    CHECK(a.named[3] && is_unit(a.plays[3].part[0].target[0], 1, 0));
    CHECK(a.named[0] && a.plays[0].part[0].count == 0);
    CHECK(a.line[2].is == Is::Waits && a.line[2].why == Why::DeviceAway && a.line[2].which == 2);
    // A name longer than the text holds is compared as the text would have it
    char longer[64];
    snprintf(longer, sizeof longer, "%s", "A keyboard with a name of more than thirty-one bytes");
    plug(1, 0x0aaa, 0x0bbb, longer);
    CHECK(reads("quantumband 1\ndevice k = 0aaa:0bbb \"Another keyboard\"\ndevice j = 0aaa:0bbb \"A keyboard with a name of more \"\nj:*:keys -> none\n"));
    apply(doc, v, a, work);
    CHECK_EQ(a.device_of[1], 1);
    CHECK_EQ(a.device_of[0], -1);
}

TEST(keys_without_a_line_play_the_chosen_one_and_what_does_not_fit)
{
    v = Conductor::View();
    unit(1, band::UNIT_SID, "SID");
    unit(2, band::UNIT_SYNTH, "Synth");
    unit(3, band::UNIT_SAMPLER, "Drums");
    unit(4, band::UNIT_GEAR, "Piano");
    unit(5, band::UNIT_GEAR, "Organ");
    plug(1, 0x1234, 0x5678, "K");
    const std::string head = "quantumband 1\ndevice k = 1234:5678 \"K\"\ninstrument s = sid \"SID\"\ninstrument y = synth \"Synth\"\n"
                             "instrument d = sampler \"Drums\"\ninstrument p = gear \"Piano\"\ninstrument o = gear \"Organ\"\n";
    CHECK(reads(head + "k:*:keys40..60 -> y\nk:*:keys0..20 -> s +12\n"));
    apply(doc, v, a, work);
    const devices::Setup &s = a.plays[1];
    CHECK_EQ(s.parts, 4);
    CHECK(s.part[0].high == 20 && is_unit(s.part[0].target[0], 1, 12));
    CHECK(s.part[1].low == 21 && s.part[1].high == 39 && s.part[1].count == 1 && is_chosen(s.part[1].target[0]));
    CHECK(s.part[2].low == 40 && is_unit(s.part[2].target[0], 2, 0));
    CHECK(s.part[3].low == 61 && s.part[3].high == 127 && is_chosen(s.part[3].target[0]));
    // A fifth part does not fit: the highest line is not built
    CHECK(reads(head + "k:*:keys40..60 -> y\nk:*:keys0..20 -> s\nk:*:keys80..90 -> d\n"));
    apply(doc, v, a, work);
    CHECK(a.line[2].is == Is::NotBuilt && a.line[2].why == Why::Parts);
    CHECK(a.line[0].is == Is::Runs && a.line[1].is == Is::Runs);
    CHECK_EQ(a.plays[1].parts, 4);
    CHECK(a.plays[1].part[3].low == 61 && is_chosen(a.plays[1].part[3].target[0]));
    // Up to 4 instruments on a part, the first ones play
    CHECK(reads(head + "k:*:keys -> s y d p o\n"));
    apply(doc, v, a, work);
    CHECK(a.line[0].is == Is::NotBuilt && a.line[0].why == Why::Targets);
    CHECK_EQ(a.plays[1].part[0].count, 4);
    CHECK(is_unit(a.plays[1].part[0].target[3], 4, 0));
    // The chosen one with a transpose, and keys of one channel are not built yet
    CHECK(reads(head + "k:*:keys0..59 -> chosen -12\nk:2:keys60..127 -> s\n"));
    apply(doc, v, a, work);
    CHECK(is_chosen(a.plays[1].part[0].target[0], -12));
    CHECK(a.line[1].is == Is::NotBuilt && a.line[1].why == Why::Channel);
    CHECK(a.plays[1].part[1].low == 60 && is_chosen(a.plays[1].part[1].target[0]));
    for (int d = 0; d < devices::kDevices; d++) {
        devices::Setup copy = a.plays[d];
        CHECK(!a.named[d] || (devices::clean(copy) && same(copy, a.plays[d])));
    }
}

TEST(a_change_on_the_page_goes_into_the_text)
{
    example_band();
    const std::string text = kExample;
    // The split moves up: the two keys lines go, the new ones come where the first was
    const std::string back = changed(text, 1, split(64, 2, -12, 3));
    const size_t keys = back.find("akai:*:keys0..63 -> bass -12  # a split, the lower part an octave down\n"
                                  "akai:*:keys64..127 -> flute piano  # and two layered above\n");
    CHECK(keys != std::string::npos);
    CHECK(back.find("keys0..59") == std::string::npos && back.find("keys60..127") == std::string::npos);
    // Everything else as it was, comments and spaces too
    for (const char *kept : {"instrument piano = gear \"Example Piano\"\n\nakai", "akai:1:cc74    -> sid:1-filter-cutoff#4105 20..100%\n",
                             "pads:10:note37 -> drums:note38 sid:mute toggle   # two at once\n", "pads:*:cc21    -> piano:2:cc7 backwards\n"}) {
        CHECK(back.find(kept) != std::string::npos);
    }
    std::string want = text;
    want.replace(want.find("akai:*:keys0..59"), strlen("akai:*:keys0..59   -> bass -12      "), "akai:*:keys0..63 -> bass -12  ");
    want.replace(want.find("akai:*:keys60..127"), strlen("akai:*:keys60..127 -> flute piano   "), "akai:*:keys64..127 -> flute piano  ");
    CHECK(back == want);
    // A part that says what it said keeps its line as it was, with its comment
    const std::string same_split = changed(text, 1, split(60, 2, -12, 3));
    CHECK(same_split == text);
    const std::string lower = changed(text, 1, split(60, 1, 0, 3));
    CHECK(lower.find("akai:*:keys0..59 -> sid  # a split, the lower part an octave down\nakai:*:keys60..127 -> flute piano   # and two layered above\n") != std::string::npos);
    // A comment of its own on a line, and one behind a line that does not change, stay where they are
    const std::string mine = "quantumband 1\n# my gig setup\ndevice akai = 1234:5678 \"Example 49\"\ninstrument sid = sid \"SID\"\n"
                             "instrument bass = synth \"Synth\"\nakai:*:keys0..59 -> bass   # lower\n# the upper part\nakai:*:keys60..127 -> sid\n";
    const std::string moved = changed(mine, 1, split(60, 2, 0, 3).parts ? split(60, 2, 0, 3) : devices::start());
    CHECK(moved.find("# my gig setup\n") != std::string::npos && moved.find("# the upper part\n") != std::string::npos);
    CHECK(moved.find("akai:*:keys0..59 -> bass   # lower\n") != std::string::npos);
    // A comment goes to one new line only
    const std::string one = "quantumband 1\ndevice akai = 1234:5678 \"Example 49\"\ninstrument bass = synth \"Synth\"\n"
                            "instrument flute = synth \"Synth 2\"\nakai:*:keys -> bass  # all of it\n";
    const std::string two = changed(one, 1, split(60, 2, 0, 3));
    CHECK(two.find("# all of it") != std::string::npos && two.find("# all of it") == two.rfind("# all of it"));
    // Back to all keys to the chosen one: one line, as the piano waits there
    const std::string plain = changed(text, 1, devices::start());
    CHECK(plain.find("akai:*:keys -> chosen piano  # a split") != std::string::npos && plain.find("akai:*:keys0") == std::string::npos);
    CHECK(changed(plain, 1, devices::start()) == plain);
    // Without anything that waits, the keys lines go
    unit(5, band::UNIT_GEAR, "Example Piano");
    const std::string none = changed(text, 1, devices::start());
    CHECK(none.find("akai:*:keys") == std::string::npos);
    v.unit[4] = Conductor::View::Unit();
    CHECK(plain.find("akai:1:cc74") != std::string::npos);
    // Windows ends and a last line without an end
    std::string crlf;
    for (const char c : text) {
        crlf += c == '\n' ? std::string("\r\n") : std::string(1, c);
    }
    crlf.pop_back();
    crlf.pop_back();
    const std::string from_windows = changed(crlf, 1, split(64, 2, -12, 3));
    CHECK(from_windows.find("akai:*:keys0..63 -> bass -12  # a split, the lower part an octave down\nakai:*:keys64..127 -> flute piano  # and two") != std::string::npos);
    CHECK(from_windows.find("pads:10:note38 -> none\r\n") != std::string::npos);
    CHECK(from_windows.find("pads:*:cc21    -> piano:2:cc7 backwards\n") != std::string::npos);
}

TEST(what_the_text_does_not_have_is_declared)
{
    example_band();
    const std::string text = "quantumband 1\n# my setup\ndevice pads = 1234:9abc \"Example Pads\"\n\npads:*:cc20 -> band:tempo 60..180\n";
    // The keyboard and the SID are not in the text yet
    devices::Setup s = split(60, 1, 0, 0);
    const std::string back = changed(text, 1, s);
    CHECK(back.find("device pads = 1234:9abc \"Example Pads\"\ndevice example-49 = 1234:5678 \"Example 49\"\ninstrument sid = sid \"SID\"\n\n") != std::string::npos);
    CHECK(back.find("pads:*:cc20 -> band:tempo 60..180\nexample-49:*:keys0..59 -> sid\nexample-49:*:keys60..127 -> chosen\n") != std::string::npos);
    // Names that make no short name, and short names that are taken
    v.unit[1].kind = band::UNIT_SYNTH;
    snprintf(v.unit[1].called, sizeof v.unit[1].called, "%s", "\xc3\xa9\xc3\xa9 \"x\"");
    snprintf(v.device[1].name, sizeof v.device[1].name, "%s", "9 \xc3\xa9");
    const std::string odd = changed("quantumband 1\ninstrument keys = sid \"Other\"\n", 1, split(60, 2, 0, 0));
    CHECK(odd.find("device keys-2 = 1234:5678 \"9 \xc3\xa9\"\n") != std::string::npos);
    CHECK(odd.find("instrument x = synth \"\xc3\xa9\xc3\xa9 'x'\"\n") != std::string::npos);
    CHECK(odd.find("keys-2:*:keys0..59 -> x\n") != std::string::npos);
    // A device that is not in the text and plays as without one leaves the text as it is
    example_band();
    const std::string none = changed(text, 1, devices::start());
    CHECK(none == text);
    // The same instrument in two parts is declared once
    const std::string twice = changed("quantumband 1\n", 1, split(60, 1, 0, 1));
    CHECK(twice.find("instrument sid") == twice.rfind("instrument sid"));
}

TEST(an_instrument_that_waits_keeps_its_place)
{
    example_band();
    const std::string text = kExample;  // the piano is not in the band
    devices::Setup s = split(50, 2, -12, 3);
    const std::string back = changed(text, 1, s, false);
    CHECK(back.find("akai:*:keys0..49 -> bass -12  # a split, the lower part an octave down\nakai:*:keys50..127 -> flute piano  # and two") != std::string::npos);
    // With all of the part taken away, it still waits there
    s.part[1].count = 0;
    const std::string alone = changed(text, 1, s, false);
    CHECK(alone.find("akai:*:keys50..127 -> piano  # and two") != std::string::npos);
    // And plays once it comes
    unit(5, band::UNIT_GEAR, "Example Piano");
    CHECK(reads(alone));
    apply(doc, v, a, work);
    CHECK(a.line[1].is == Is::Runs && is_unit(a.plays[1].part[1].target[0], 5, 0));
}

TEST(names_of_setups_are_hostile)
{
    for (const char *good : {"Main", "a", "gig-2_B", "012345678901234567890123"}) {
        CHECK(name_ok(good));
    }
    for (const char *bad : {"", "a b", "a/b", "..", "a.txt", "a\\b", "x\x01", "\xc3\xa9", "0123456789012345678901234", " a", "a:b"}) {
        if (name_ok(bad)) {
            printf("    taken: \"%s\"\n", bad);
            CHECK(false);
        }
    }
    CHECK(!name_ok(nullptr));
    CHECK(same_name("Gig", "gIG"));
    CHECK(!same_name("Gig", "Gig2"));
    CHECK(!same_name("Gig2", "Gig"));
    uint8_t kind = 9;
    CHECK(kind_of("sampler", kind) && kind == band::UNIT_SAMPLER);
    CHECK(!kind_of("drums", kind) && !kind_of("midi", kind));
    CHECK(strcmp(kind_name(band::UNIT_GEAR), "gear") == 0 && strcmp(kind_name(200), "other") == 0);
}

// What the board cannot run yet is kept in the file, listed with its line, and stays through a change
TEST(lines_kept_for_later_are_shown_and_stay)
{
    example_band();
    const std::string text = std::string(kExample) + "akai:*:cc20 -> band:loop1\ngroup live = akai pads\nakai:*:program -> sid:choose\n";
    FakeFiles f;
    f.files["Gig"] = text;
    f.used = "Gig";
    Setups s(room, f);
    s.start();
    devices::Setup plays[devices::kDevices];
    bool set[devices::kDevices];
    CHECK_EQ(s.apply(v, plays, set), 1);
    Json j;
    s.json(j);
    for (const char *line : {"{\"at\":19,\"is\":\"notbuilt\",\"why\":\"Not built yet: a target on this line\",\"text\":\"akai:*:cc20 -> band:loop1\"}",
                             "{\"at\":20,\"is\":\"notbuilt\",\"why\":\"Not built yet: this kind of declaration\",\"text\":\"group live = akai pads\"}",
                             "{\"at\":21,\"is\":\"notbuilt\",\"why\":\"Not built yet: this control, or what it is declared with\",\"text\":\"akai:*:program -> sid:choose\"}"}) {
        if (!CHECK(j.text().find(line) != std::string::npos)) {
            printf("    %s\n", j.text().c_str());
        }
    }
    // In the order of the file: the cc74 line of line 12 comes before them
    CHECK(j.text().find("\"at\":12") < j.text().find("\"at\":19"));
    CHECK(s.change(v, 1, split(64, 2, -12, 3)) == nullptr && s.commit());
    for (const char *line : {"\nakai:*:cc20 -> band:loop1\n", "\ngroup live = akai pads\n", "\nakai:*:program -> sid:choose\n"}) {
        CHECK(f.files["Gig"].find(line) != std::string::npos);
    }
}

TEST(setups_on_the_board)
{
    FakeFiles f;
    Setups s(room, f);
    s.start();
    CHECK(s.ok());
    CHECK(strcmp(s.in_use(), kFirst) == 0);
    CHECK(f.files.count(kFirst) == 1 && f.used == kFirst);
    CHECK(s.changed_use());
    // A setup comes from the page and is used
    example_band();
    CHECK(s.put("Gig", kExample, strlen(kExample)) == nullptr);
    CHECK(f.files["Gig"] == kExample);
    CHECK(s.use("gig") == nullptr);  // the case does not count
    CHECK(strcmp(s.in_use(), "Gig") == 0 && f.used == "Gig");
    CHECK(s.changed_use());
    devices::Setup plays[devices::kDevices];
    bool set[devices::kDevices];
    CHECK_EQ(s.apply(v, plays, set), 1);
    CHECK(set[1] && !set[0] && is_unit(plays[1].part[0].target[0], 2, -12));
    v.device[1].plays = plays[1];
    CHECK_EQ(s.apply(v, plays, set), 0);  // it plays that already
    // A change on the page goes into the file once the band took it
    CHECK(s.change(v, 1, split(64, 2, -12, 3)) == nullptr);
    CHECK(f.files["Gig"] == kExample);
    CHECK(s.commit());
    v.device[1].plays = split(64, 2, -12, 3);
    if (!CHECK(f.files["Gig"].find("akai:*:keys0..63 -> bass -12  # a split") != std::string::npos)) {
        printf("%s", f.files["Gig"].c_str());
    }
    const uint32_t serial = s.serial();
    CHECK(s.change(v, 1, split(60, 2, -12, 3)) == nullptr);
    s.cancel();
    CHECK(s.commit() && f.files["Gig"].find("keys0..63") != std::string::npos && s.serial() == serial);
    // A change to what the text says already writes nothing
    const int same = f.writes;
    CHECK(s.change(v, 1, split(64, 2, -12, 3)) == nullptr);
    CHECK(s.commit() && f.writes == same);
    // A file with a mistake changes nothing, and says where
    const std::string bad = std::string(kExample) + "akai:*:keys0..10 -> nobody\n";
    const int writes = f.writes;
    CHECK(s.put("Gig", bad.data(), bad.size()) != nullptr);
    CHECK(s.refused().count >= 1 && s.refused().list[0].line == 19);
    CHECK_EQ(f.writes, writes);
    // Names
    for (const char *name : {"", "../Main", "a/b", "a.txt", "with space", "0123456789012345678901234"}) {
        CHECK(s.put(name, kExample, strlen(kExample)) != nullptr);
        CHECK(s.use(name) != nullptr);
        CHECK(s.drop(name) != nullptr);
        CHECK(s.make(name) != nullptr);
    }
    CHECK_EQ(f.writes, writes);
    CHECK(s.put("Big", kExample, notation::kMostBytes + 1) != nullptr);
    // Up to 16
    for (int i = 0; i < kMost - 2; i++) {
        char name[8];
        snprintf(name, sizeof name, "s%d", i);
        CHECK(s.put(name, kEmpty, strlen(kEmpty)) == nullptr);
    }
    CHECK(s.put("one-more", kEmpty, strlen(kEmpty)) != nullptr);
    CHECK(s.put("s3", kExample, strlen(kExample)) == nullptr);  // in place of one is fine
    CHECK(s.make("one-more") != nullptr);
    // Deleting
    CHECK(s.drop("Gig") != nullptr);  // in use
    CHECK(s.drop("s3") == nullptr && f.files.count("s3") == 0);
    CHECK(s.drop("s3") != nullptr);
    CHECK(s.make("Copy") == nullptr);
    CHECK(strcmp(s.in_use(), "Copy") == 0 && f.files["Copy"] == f.files["Gig"]);
    CHECK(s.make("copy") != nullptr);  // the case does not count
    char got[notation::kMostBytes + 1];
    CHECK(s.get("Copy", got, sizeof got) == f.files["Copy"].size());
    CHECK(s.get("nothing", got, sizeof got) == 0 && s.get("../Copy", got, sizeof got) == 0);
    // The next start finds them, and the one in use
    Setups again(room, f);
    again.start();
    CHECK(strcmp(again.in_use(), "Copy") == 0);
    CHECK_EQ(again.apply(v, plays, set), 0);  // the band plays it already
    Json j;
    again.json(j);
    CHECK(j.text().find("\"names\":[\"Copy\",\"Gig\",\"Main\",") != std::string::npos);
    CHECK(j.text().find("\"is\":\"notbuilt\"") != std::string::npos);
    // A file the storage cannot take changes nothing in use
    f.full = true;
    CHECK(again.change(v, 1, split(30, 2, 0, 3)) == nullptr);
    CHECK(!again.commit());
    CHECK(again.put("Copy", kEmpty, strlen(kEmpty)) != nullptr);
    char text[notation::kMostBytes + 1];
    CHECK(again.get("Copy", text, sizeof text) && strstr(text, "keys0..29") == nullptr);
    // but the band plays it, and so does the text in use: the next apply does not put the old one
    // back, and the page hears that it waits to be stored until it is
    v.device[1].plays = split(30, 2, 0, 3);
    CHECK_EQ(again.apply(v, plays, set), 0);
    CHECK(again.unstored());
    Json k;
    again.json(k);
    CHECK(k.text().find("\"unstored\":true") != std::string::npos);
    CHECK(!again.store_again() && !again.commit());
    // Another one is not taken meanwhile, or the change would be lost with the switch
    CHECK(again.use("Gig") != nullptr);
    CHECK(strcmp(again.in_use(), "Copy") == 0 && again.unstored());
    f.full = false;
    CHECK(again.store_again() && !again.unstored());
    CHECK(f.files["Copy"].find("keys0..29") != std::string::npos);
    Json l;
    again.json(l);
    CHECK(l.text().find("\"unstored\":false") != std::string::npos);
}

TEST(a_broken_file_never_stops_the_board)
{
    example_band();
    devices::Setup plays[devices::kDevices];
    bool set[devices::kDevices];
    for (const std::string &broken : {std::string("garbage"), std::string("unreadable"), std::string(notation::kMostBytes + 1, '#'),
                                      std::string("quantumband 2\n")}) {
        FakeFiles f;
        f.files["Bad"] = broken;
        f.files["Good"] = kExample;
        f.used = "Bad";
        Setups s(room, f);
        s.start();
        CHECK(s.ok() && strcmp(s.in_use(), "Bad") == 0);
        CHECK_EQ(s.apply(v, plays, set), 0);
        CHECK(s.change(v, 1, split(64, 2, 0, 3)) != nullptr);
        CHECK(s.make("Again") != nullptr);
        Json j;
        s.json(j);
        CHECK(j.text().find("\"broken\":true") != std::string::npos);
        CHECK(j.text().find("\"mistakes\":[{\"line\":") != std::string::npos);
        // Another one can be used, and a good file in its place mends it
        CHECK(s.use("Good") == nullptr && s.apply(v, plays, set) == 1);
        CHECK(s.use("Bad") == nullptr && s.apply(v, plays, set) == 0);
        CHECK(s.put("Bad", kExample, strlen(kExample)) == nullptr && s.apply(v, plays, set) == 1);
    }
    // The name in use is not there, or is no name: the first one is used
    FakeFiles f;
    f.files["B"] = kEmpty;
    f.files["A"] = kEmpty;
    f.files["no name"] = kEmpty;
    f.used = "../B";
    Setups s(room, f);
    s.start();
    CHECK(strcmp(s.in_use(), "A") == 0);
    // Without storage the band plays as without setups
    FakeFiles gone;
    gone.broken = true;
    Setups none(room, gone);
    none.start();
    CHECK(!none.ok());
    CHECK_EQ(none.apply(v, plays, set), 0);
    CHECK(none.change(v, 1, split(64, 2, 0, 3)) == nullptr);
    CHECK(none.commit());
    CHECK(none.put("A", kEmpty, strlen(kEmpty)) != nullptr);
    Json j;
    none.json(j);
    CHECK(j.text().find("\"ok\":false") != std::string::npos);
}

TEST(random_setups_go_into_the_text_and_come_back)
{
    test::Random r(4711);
    const char *const names[] = {"SID", "Synth", "Synth 2", "Drums", "Piano", "Organ", "SID 2", "Gear"};
    const uint8_t kinds[] = {band::UNIT_SID, band::UNIT_SYNTH, band::UNIT_SYNTH, band::UNIT_SAMPLER, band::UNIT_GEAR, band::UNIT_GEAR, band::UNIT_SID, band::UNIT_OTHER};
    int written = 0;
    for (int round = 0; round < 3000; round++) {
        v = Conductor::View();
        int places[8], n = 0;
        for (int p = 1; p <= 8; p++) {
            if (r.below(3)) {
                unit(p, kinds[p - 1], names[p - 1]);
                places[n++] = p;
            }
        }
        const int d = static_cast<int>(r.below(devices::kDevices));
        plug(d, static_cast<uint16_t>(0x1000 + r.below(3)), 0x2000, "Keys");
        // A text with some of them, and lines that are not keys
        std::string text = "quantumband 1\n";
        if (r.below(2)) {
            text += "device keys = " + std::string(r.below(2) ? "1000" : "1001") + ":2000 \"Keys\"\n";
            text += "device pads = 1234:9abc \"Pads\"\npads:10:note36 -> none\n";
        }
        if (r.below(2) && n) {
            text += "instrument old = " + std::string(kind_name(kinds[places[0] - 1])) + " \"" + names[places[0] - 1] + "\"\n";
        }
        text += "instrument away = sampler \"Not here\"\n";
        if (text.find("device keys") != std::string::npos) {
            text += r.below(2) ? "keys:*:keys0..40 -> away chosen\n" : "keys:*:keys10..20 -> none # nothing\nkeys:3:keys -> chosen\n";
        }
        // What the page sets
        devices::Setup s = {};
        s.parts = static_cast<uint8_t>(1 + r.below(devices::kParts));
        int low = 0;
        for (int p = 0; p < s.parts; p++) {
            devices::Part &part = s.part[p];
            part.low = static_cast<uint8_t>(low);
            part.high = static_cast<uint8_t>(p == s.parts - 1 ? 127 : low + static_cast<int>(r.below(20)));
            low = part.high + 1;
            part.count = static_cast<uint8_t>(r.below(devices::kTargets + 1));
            for (int t = 0; t < part.count; t++) {
                devices::Target &to = part.target[t];
                to = devices::Target();
                if (n && r.below(3)) {
                    const int place = places[r.below(static_cast<uint32_t>(n))];
                    memcpy(to.id, v.unit[place - 1].id, 6);
                } else {
                    to.chosen = 1;
                }
                to.transpose = static_cast<int8_t>(static_cast<int>(r.below(97)) - 48);
            }
        }
        if (!devices::clean(s)) {
            continue;  // the board refuses that before it comes here
        }
        if (!reads(text)) {
            printf("    %s", text.c_str());
            CHECK(false);
            break;
        }
        apply(doc, v, a, work);
        size_t len = 0;
        if (write_back(text.data(), text.size(), doc, a, v, d, s, work, out, sizeof out, len)) {
            continue;
        }
        written++;
        const std::string back = text_of(out, len);
        if (!reads(back)) {
            printf("    does not read: %s\n%s\nfrom\n%s", why.list[0].what, back.c_str(), text.c_str());
            CHECK(false);
            break;
        }
        apply(doc, v, a, work);
        // What the page set plays. An instrument that waits stays in the text and plays nothing
        if (!(a.named[d] ? same(a.plays[d], s) : same(s, devices::start()))) {
            printf("    does not play what was set:\n%s\nfrom\n%s", back.c_str(), text.c_str());
            CHECK(false);
            break;
        }
        // Everything that was not about these keys is still there
        for (const char *kept : {"pads:10:note36 -> none\n", "keys:3:keys -> chosen\n", "instrument away = sampler \"Not here\"\n"}) {
            CHECK(text.find(kept) == std::string::npos || back.find(kept) != std::string::npos);
        }
    }
    CHECK(written > 1500);
}
