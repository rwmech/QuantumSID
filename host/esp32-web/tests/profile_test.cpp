/*
 * profile_test.cpp
 * Description: PC tests for profile.cpp: imported files, keyboards that look alike, moved sounds
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo, common/, cJSON from ESP-IDF
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "profile.h"

#include <string.h>

#include <memory>
#include <string>

#include "cJSON.h"
#include "qsid_presets.h"
#include "sound.h"
#include "test.h"
#include "text.h"

using namespace profile;

namespace {

struct Delete {
    void operator()(cJSON *p) const { cJSON_Delete(p); }
};
using Parsed = std::unique_ptr<cJSON, Delete>;

std::string one_map(const char *more)
{
    return std::string("{\"source\":\"controller\",\"number\":20,\"target\":\"field\",\"name\":\"cutoff\"") + more + "}";
}

const char *read_map(const std::string &text, mapping::Map &m)
{
    const Parsed p(cJSON_Parse(text.c_str()));
    return map_from_json(p.get(), m);
}

std::string file(const std::string &maps, const std::string &more = "")
{
    return "{\"type\":\"quantumsid-keyboard\",\"version\":1,\"name\":\"Mine\",\"device\":\"Some Keys 25\","
           "\"vendor\":4660,\"product\":7,\"maps\":[" + maps + "]" + more + "}";
}

const char *read_file_text(const std::string &text, Profile &p)
{
    const Parsed j(cJSON_Parse(text.c_str()));
    return profile_from_json(j.get(), p);
}

}  // namespace

TEST(built_in_sounds_leave_room_for_the_parts)
{
    // The module keeps the built-in sounds in the first slots and this board writes the last three
    CHECK(qsid::preset_count() + sound::kOwnSlots <= qsid::kInstrumentSlots);
    CHECK(qsid::preset_count() < static_cast<size_t>(kFirstSavedId));
}

TEST(defaults_are_clean)
{
    Profile p, q;
    set_defaults(p);
    q = p;
    CHECK(clean(q));
    CHECK_EQ(memcmp(&p, &q, sizeof p), 0);
    CHECK_EQ(p.count, 7);
}

TEST(a_renamed_sound_is_found_again)
{
    const qsid::Instrument &i = qsid::preset(5).instrument;
    CHECK_EQ(find_built_in(i.name, 0), 5);
    CHECK_EQ(find_built_in("Old name", fingerprint(i)), 5);
    CHECK_EQ(find_built_in("Old name", 0), -1);
    for (size_t a = 0; a < qsid::preset_count(); a++) {
        for (size_t b = 0; b < a; b++) {
            CHECK(fingerprint(qsid::preset(a).instrument) != fingerprint(qsid::preset(b).instrument));
        }
    }
}

TEST(devices)
{
    Profile p;
    set_defaults(p);
    CHECK(!same_device(p, 0, 0, ""));
    p.vendor = 1;
    p.product = 2;
    strcpy(p.device, "Maker Keys 25");
    CHECK(same_device(p, 1, 2, "Maker Keys 25"));
    CHECK(!same_device(p, 1, 2, "Maker Keys 49"));
    CHECK(!same_device(p, 1, 3, "Maker Keys 25"));
    CHECK(same_device(p, 1, 2, "USB device 0001:0002"));
}

TEST(maps_go_out_and_come_back)
{
    Profile p;
    set_defaults(p);
    mapping::Map extra = {};
    extra.source = mapping::Source::Key;
    extra.number = 40;
    extra.target = mapping::Target::Sound;
    extra.sound = 5;
    extra.print = 0xfedcba98;
    strcpy(extra.name, "Say \"hi\"\\");
    p.maps[p.count++] = extra;
    for (int i = 0; i < p.count; i++) {
        Json j;
        map_to_json(j, p.maps[i]);
        mapping::Map back = {};
        const char *problem = read_map(j.text(), back);
        CHECK(problem == nullptr);
        CHECK_EQ(memcmp(&back, &p.maps[i], sizeof back), 0);
    }
    Json j;
    Setup s = p.play.setup, back = s;
    s.mode = kSplit;
    s.on = 5;
    s.transpose[2] = -12;
    setup_to_json(j, nullptr, s);
    const Parsed parsed(cJSON_Parse(j.text().c_str()));
    CHECK(setup_from_json(parsed.get(), back) == nullptr);
    CHECK_EQ(memcmp(&back, &s, sizeof s), 0);
}

TEST(hostile_maps)
{
    mapping::Map m;
    CHECK(read_map(one_map(""), m) == nullptr);
    CHECK_EQ(m.high, 2047);
    const char *bad[] = {",\"part\":3", ",\"part\":-1", ",\"channel\":17", ",\"low\":1e99", ",\"part\":\"0\"",
                         ",\"mode\":\"never\"", ",\"sound\":70000"};
    for (const char *b : bad) {
        if (!CHECK(read_map(one_map(b), m) != nullptr)) {
            printf("  %s\n", b);
        }
    }
    CHECK(read_map("{\"source\":\"controller\",\"number\":128,\"target\":\"panic\"}", m) != nullptr);
    CHECK(read_map("{\"source\":\"nothing\",\"target\":\"panic\"}", m) != nullptr);
    CHECK(read_map("{\"source\":\"key\",\"target\":\"field\",\"name\":\"" + std::string(5000, 'a') + "\"}", m) != nullptr);
    CHECK(read_map("[]", m) != nullptr);
    CHECK(read_map("7", m) != nullptr);
    CHECK(map_from_json(nullptr, m) != nullptr);
}

TEST(hostile_files)
{
    Profile p, before;
    set_defaults(p);
    before = p;
    const std::string map = one_map("");
    std::string many = map;
    for (int i = 0; i < 64; i++) {
        many += "," + map;
    }
    const std::string bad[] = {
        "{}", "[]", "{\"type\":\"quantumsid-keyboard\",\"version\":2,\"maps\":[]}",
        file(many), file("{}"), file(map, ",\"setup\":{\"mode\":\"many\"}"),
        file(map, ",\"setup\":{\"split\":[90,10]}"), file(map, ",\"setup\":{\"split\":[1,2,3]}"),
        file(map, ",\"setup\":{\"channels\":[1,2,17]}"), file(map, ",\"setup\":{\"on\":[1,2,0]}"),
        file(map, ",\"sounds\":[]"), file(map, ",\"sounds\":[1,2,3]"), file(map, ",\"channel\":99"),
        file(map, ",\"transpose\":-37"),
    };
    for (const std::string &b : bad) {
        if (!CHECK(read_file_text(b, p) != nullptr)) {
            printf("  %s\n", b.substr(0, 200).c_str());
        }
        CHECK_EQ(memcmp(&p, &before, sizeof p), 0);
    }
    CHECK(read_file_text(file(many.substr(0, many.rfind(",{"))), p) == nullptr);
    CHECK_EQ(p.count, 64);
    CHECK(strcmp(p.device, "Some Keys 25") == 0);
    CHECK_EQ(p.vendor, 4660);

    const std::string sound = "{\"name\":\"" + std::string(400, 'x') + "\",\"values\":{\"cutoff\":99999,\"mode\":-4,"
                              "\"resonance\":\"a\",\"osc1_wave\":77}}";
    CHECK(read_file_text(file(map, ",\"sounds\":[" + sound + "," + sound + "," + sound + "]"), p) == nullptr);
    CHECK(qsid::validate_instrument(p.play.instrument[0]));
    CHECK_EQ(p.play.edited[0], 1);
    Profile again = p;
    CHECK(clean(again));
    CHECK_EQ(memcmp(&again, &p, sizeof p), 0);
}

TEST(damaged_storage)
{
    Profile good, p;
    set_defaults(good);
    test::Random rnd(3);
    for (int i = 0; i < 20000; i++) {
        p = good;
        uint8_t *raw = reinterpret_cast<uint8_t *>(&p);
        for (int k = 0; k < 40; k++) {
            raw[rnd.below(sizeof p)] = rnd.byte();
        }
        p.version = kVersion;
        if (clean(p)) {
            bool ok = p.count <= mapping::kMaxMaps && setup_ok(p.play.setup) && strlen(p.device) < sizeof p.device &&
                      strlen(p.name) < sizeof p.name;
            for (const qsid::Instrument &s : p.play.instrument) {
                ok = ok && qsid::validate_instrument(s);
            }
            if (!ok) {
                CHECK(false);
                return;
            }
        }
    }
    CHECK(true);
}
