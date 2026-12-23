/*
 * json_test.cpp
 * Description: PC tests of band_json.cpp and shelf.h: what the page is told, what it may ask for
 * Status: complete, every test has a planted bug in run.py
 * Required: fake_band.h, cJSON, tests/test.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "band_json.h"

#include "fake_band.h"
#include "shelf.h"

namespace {

struct Parsed {
    explicit Parsed(const std::string &s) : json(cJSON_Parse(s.c_str())) {}
    ~Parsed() { cJSON_Delete(json); }
    Parsed(const Parsed &) = delete;
    const cJSON *at(const char *key) const { return cJSON_GetObjectItemCaseSensitive(json, key); }
    cJSON *json;
};

const cJSON *at(const cJSON *j, const char *key) { return cJSON_GetObjectItemCaseSensitive(j, key); }
int number(const cJSON *j, const char *key) { return cJSON_IsNumber(at(j, key)) ? at(j, key)->valueint : -9999; }
std::string text(const cJSON *j, const char *key) { return cJSON_IsString(at(j, key)) ? at(j, key)->valuestring : "?"; }
// An item of a list, -9999 or "?" when it is not there, so that a missing one fails by name
int number_at(const cJSON *list, int i) { return cJSON_IsNumber(cJSON_GetArrayItem(list, i)) ? cJSON_GetArrayItem(list, i)->valueint : -9999; }
std::string text_at(const cJSON *list, int i) { return cJSON_IsString(cJSON_GetArrayItem(list, i)) ? cJSON_GetArrayItem(list, i)->valuestring : "?"; }

// 192.168.4.200 as it lies in memory. The fake units have 192.168.4.1 and up
const uint32_t kHotspot = 0xc804a8c0, kMask = 0x00ffffff;

std::string band_text(fake::Band &b, uint32_t hotspot = kHotspot)
{
    Json j;
    j.obj();
    band_json::band(j, "band", b.view(), hotspot, kMask);
    j.end_obj();
    return j.take();
}

const cJSON *unit_of(const Parsed &p, int i) { return cJSON_GetArrayItem(at(p.at("band"), "units"), i); }

struct Page {
    fake::Band &b;
    band_json::Book book;

    const char *band(const std::string &s) { return band_json::change_band(*b.main, Parsed(s).json, b.now); }
    const char *clock(const std::string &s) { return band_json::change_clock(*b.main, Parsed(s).json, b.now); }
    const char *knobs(const std::string &s, int page = 1)
    {
        return band_json::change_knobs(*b.main, book, Parsed(s).json, page, b.now);
    }
    // With the number of the present list
    const char *edit(const std::string &what, const std::string &more)
    {
        return knobs("{\"do\":\"" + what + "\",\"serial\":" + std::to_string(book.serial) + "," + more + "}");
    }
};

const char *kCutoff = R"({"do":"learn","target":"setting","unit":"A0B0C0000001","sound":16,"name":"Cutoff"})";

}  // namespace

TEST(the_page_hears_all_about_a_unit)
{
    fake::Band b(2);
    auto &tune = b.units[0]->tune;
    tune.phase = band::TUNE_PLAYING;
    tune.song = 2;
    tune.songs = 3;
    tune.length_ms = 90000;
    strcpy(tune.name, "Harbour \"Lights\"");
    b.units[0]->settings.push_back({4, band::SETTING_SWITCH, 0, 1, 0, "Voice 2"});
    b.units[0]->settings.push_back({5, band::SETTING_SWITCH, 0, 1, 1, "Voice 3"});
    // The switch of the port: shown for the one with a port, and not for one that lists it without
    b.units[0]->settings.push_back({6, band::SETTING_SWITCH, 0, 1, 0, "Band uses the keyboard here"});
    b.units[0]->abilities |= band::CAN_PORT;
    b.units[1]->settings.push_back({6, band::SETTING_SWITCH, 0, 1, 1, "Band uses the keyboard here"});
    b.gather();
    b.pass(2000);
    b.play(0x90, 60, 100);
    b.pass(400);
    const Parsed p(band_text(b));
    if (!CHECK(p.json != nullptr)) {
        return;
    }
    const cJSON *band = p.at("band");
    CHECK_EQ(cJSON_GetArraySize(at(band, "units")), 2);
    CHECK_EQ(number(band, "chosen"), 1);
    CHECK(cJSON_IsFalse(at(band, "full")));
    const cJSON *u = unit_of(p, 0);
    CHECK(text(u, "id") == "A0B0C0000001");
    CHECK(text(u, "name") == "SID");
    CHECK(text(u, "mark") == "0001");
    CHECK(text(u, "is") == "here");
    CHECK(cJSON_IsTrue(at(u, "always")));
    CHECK(text(unit_of(p, 1), "name") == "SID 2");
    CHECK(text(u, "kind") == "sid");
    CHECK(text(u, "version") == "0.2.0");
    CHECK(text(u, "address") == "192.168.4.1");
    CHECK_EQ(number(at(u, "volume"), "value"), 180);
    CHECK_EQ(number(at(u, "volume"), "high"), 255);
    CHECK_EQ(number(u, "mute"), 0);
    CHECK_EQ(cJSON_GetArraySize(at(u, "voices")), 3);
    CHECK_EQ(number_at(at(u, "voices"), 1), 0);
    CHECK(text(at(u, "tune"), "phase") == "playing");
    CHECK(text(at(u, "tune"), "name") == "Harbour \"Lights\"");
    CHECK_EQ(number(at(u, "tune"), "length"), 90000);
    CHECK_EQ(cJSON_GetArraySize(at(u, "players")), 1);
    CHECK(text_at(at(u, "players"), 0) == "here");
    // The other one has one voice, which is not what a SID tune has
    CHECK(cJSON_IsNull(at(unit_of(p, 1), "voices")));
    CHECK(cJSON_IsNumber(at(u, "shares")) && number(u, "shares") == 0);
    CHECK(cJSON_IsNull(at(unit_of(p, 1), "shares")));
    CHECK_EQ(cJSON_GetArraySize(at(unit_of(p, 1), "players")), 0);
    b.units[0]->change(16, 1000);
    b.pass(20);
    const Parsed after(band_text(b));
    const cJSON *changed = at(unit_of(after, 0), "changed");
    CHECK_EQ(cJSON_GetArraySize(changed), 1);
    CHECK_EQ(number_at(cJSON_GetArrayItem(changed, 0), 1), 1000);
}

TEST(an_address_elsewhere_is_not_a_link)
{
    fake::Band b(2);
    b.gather();
    const Parsed here(band_text(b)), other(band_text(b, 0xc805a8c0)), none(band_text(b, 0));
    CHECK(text(unit_of(here, 1), "address") == "192.168.4.2");
    CHECK(text(unit_of(other, 1), "address") == "");
    CHECK(text(unit_of(none, 1), "address") == "");
}

// Anybody can say HELLO with any address, and this board then asks there
TEST(only_a_unit_on_the_hotspot_is_asked_for_its_tunes)
{
    const auto ip = [](int a, int b, int c, int d) { return static_cast<uint32_t>(a | b << 8 | c << 16 | static_cast<uint32_t>(d) << 24); };
    const uint32_t hotspot = ip(192, 168, 4, 1), mask = ip(255, 255, 255, 0);
    CHECK(band_json::on_hotspot(ip(192, 168, 4, 2), hotspot, mask));
    CHECK(band_json::on_hotspot(ip(192, 168, 4, 254), hotspot, mask));
    for (const uint32_t no : {ip(0, 0, 0, 0), hotspot, ip(192, 168, 4, 0), ip(192, 168, 4, 255), ip(192, 168, 5, 2), ip(10, 0, 0, 1)}) {
        CHECK(!band_json::on_hotspot(no, hotspot, mask));
    }
    CHECK(!band_json::on_hotspot(ip(192, 168, 4, 2), 0, mask));
    CHECK(!band_json::on_hotspot(ip(192, 168, 4, 2), hotspot, 0));

    fake::Band b(2);
    b.gather();
    const auto asked = [&](int place, const char *id) { return band_json::address_of(*b.main, place, id, hotspot, mask); };
    CHECK_EQ(asked(2, "A0B0C0000002"), ip(192, 168, 4, 2));
    CHECK_EQ(asked(1, "A0B0C0000001"), 0u);  // says it has the address of this board
    CHECK_EQ(asked(2, "A0B0C0000001"), 0u);
    CHECK_EQ(asked(2, ""), 0u);
    CHECK_EQ(asked(3, "A0B0C0000002"), 0u);
    CHECK_EQ(asked(255, "A0B0C0000002"), 0u);
    b.units[1]->on = false;
    b.pass(6000);
    CHECK_EQ(asked(2, "A0B0C0000002"), 0u);
}

TEST(names_from_outside_cannot_break_the_text)
{
    fake::Band b(2);
    b.units[0]->name = "\xff\xfe\x01\"\\\n";
    b.units[1]->name = "\x80\x81";
    b.units[0]->settings[3].name = "\xc3";
    b.pass(1500);
    const std::string found = band_text(b);
    const Parsed f(found);
    if (!CHECK(f.json != nullptr)) {
        return;
    }
    const cJSON *list = at(f.at("band"), "found");
    CHECK_EQ(cJSON_GetArraySize(list), 2);
    CHECK(text(cJSON_GetArrayItem(list, 0), "mark") == "0001");  // never what it says itself
    b.gather();
    CHECK(b.main->rename(1, "\xff\"Bass") == Conductor::Result::Ok);  // a browser sends no such thing, others do
    const std::string renamed = band_text(b);
    CHECK(Parsed(renamed).json != nullptr);
    CHECK(renamed.find('\xff') == std::string::npos && renamed.find("Bass") != std::string::npos);
    int count;
    uint32_t number_of_list;
    uint8_t id[6];
    const Conductor::Row *rows = b.main->settings(1, count, number_of_list, id);
    if (!CHECK(rows != nullptr)) {
        return;
    }
    Json j;
    band_json::settings(j, id, rows, count, number_of_list);
    const Parsed s(j.text());
    CHECK(s.json != nullptr);
    CHECK(text(s.json, "id") == "A0B0C0000001");
    CHECK_EQ(cJSON_GetArraySize(s.at("rows")), 6);
    bool named = false;
    cJSON *row;
    cJSON_ArrayForEach(row, s.at("rows"))
    {
        named |= text(row, "name") == "Setting 16";
    }
    CHECK(named);
}

// The four characters of its own network, as it is seen in a list of networks
TEST(two_of_a_kind_are_told_apart)
{
    fake::Band b(3);
    b.units[0]->name = "QuantumSID-1A2B";
    b.units[1]->name = "QuantumSID-1a\"2";
    b.units[2]->name = "-FFFF";
    for (auto &u : b.units) {
        u->solo = true;
    }
    b.pass(3500);
    const Parsed p(band_text(b));
    const cJSON *list = at(p.at("band"), "found");
    CHECK_EQ(cJSON_GetArraySize(list), 3);
    CHECK(text(cJSON_GetArrayItem(list, 0), "mark") == "1A2B");
    CHECK(text(cJSON_GetArrayItem(list, 1), "mark") == "0002");
    CHECK(text(cJSON_GetArrayItem(list, 2), "mark") == "0003");
    CHECK(cJSON_IsTrue(at(cJSON_GetArrayItem(list, 0), "free")));
    CHECK(text(cJSON_GetArrayItem(list, 0), "name") == "");
}

TEST(the_page_adds_names_and_removes)
{
    fake::Band b(1);
    b.units[0]->solo = true;
    Page page{b, {}};
    b.pass(1000);
    const int calls = b.units[0]->calls;
    CHECK(page.band(R"({"do":"scan"})") == nullptr);
    b.pass(100);
    CHECK(b.units[0]->calls > calls);
    CHECK(page.band(R"({"do":"add","id":"A0B0C0000001"})") == nullptr);
    CHECK(text(unit_of(Parsed(band_text(b)), 0), "is") == "joining");
    b.pass(3500);
    CHECK(page.band(R"({"do":"rename","place":1,"id":"A0B0C0000001","name":" <b>\u0001L\u00e9ad\ud83c\udfb8\ud83c\udfb8\ud83c\udfb8\ud83c\udfb8\ud83c\udfb8 "})") == nullptr);
    CHECK(text(unit_of(Parsed(band_text(b)), 0), "name") == "<b>L\xc3\xa9" "ad\xf0\x9f\x8e\xb8\xf0\x9f\x8e\xb8\xf0\x9f\x8e\xb8");  // cut between two characters
    CHECK(strncmp(b.view().unit[0].called, "<b>L", 4) == 0);  // what is stored is clean too
    CHECK(page.band(R"({"do":"rename","place":1,"id":"A0B0C0000001"})") != nullptr);
    CHECK(page.band(R"({"do":"rename","place":1,"id":"A0B0C0000001","name":7})") != nullptr);
    CHECK(page.band(R"({"do":"rename","place":1,"id":"A0B0C0000002","name":"x"})") != nullptr);
    CHECK(page.band(R"({"do":"always","place":1,"id":"A0B0C0000001"})") != nullptr);
    CHECK(page.band(R"({"do":"always","place":1,"id":"A0B0C0000001","on":0})") != nullptr);
    CHECK(cJSON_IsTrue(at(unit_of(Parsed(band_text(b)), 0), "always")));
    CHECK(page.band(R"({"do":"always","place":1,"id":"A0B0C0000001","on":false})") == nullptr);
    CHECK(cJSON_IsFalse(at(unit_of(Parsed(band_text(b)), 0), "always")));
    b.pass(100);
    b.units[0]->alone();
    b.pass(7000);
    const Parsed p(band_text(b));
    CHECK_EQ(cJSON_GetArraySize(at(p.at("band"), "units")), 0);
    CHECK(text(cJSON_GetArrayItem(at(p.at("band"), "known"), 0), "id") == "A0B0C0000001");
    CHECK(text(cJSON_GetArrayItem(at(p.at("band"), "found"), 0), "name").substr(0, 4) == "<b>L");
    CHECK(page.band(R"({"do":"add","id":"A0B0C0000001"})") == nullptr);
    b.pass(3500);
    CHECK(page.band(R"({"do":"remove","place":1,"id":"A0B0C0000001"})") == nullptr);
    b.pass(3500);
    CHECK(b.units[0]->solo);
    CHECK(page.band(R"({"do":"remove","place":1,"id":"A0B0C0000001"})") != nullptr);
}

TEST(the_page_runs_the_band)
{
    fake::Band b(2);
    b.pass(1500);
    Page page{b, {}};
    CHECK(page.band(R"({"do":"add","id":"A0B0C00000020"})") != nullptr);  // one digit too many
    CHECK(page.band(R"({"do":"add","id":"A0B0C0000002"})") == nullptr);
    CHECK(page.band(R"({"do":"add","id":"A0B0C0000001"})") == nullptr);
    b.pass(1500);
    CHECK_EQ(b.main->chosen(), 1);
    CHECK_EQ(b.view().unit[0].id[5], 2);  // in the order they were added
    CHECK(page.band(R"({"do":"choose","place":2})") == nullptr);
    CHECK_EQ(b.main->chosen(), 2);
    CHECK(page.band(R"({"do":"step","by":1})") == nullptr);
    CHECK_EQ(b.main->chosen(), 1);
    CHECK(page.band(R"({"do":"set","place":2,"id":"A0B0C0000001","number":16,"value":7})") == nullptr);
    b.pass(50);
    CHECK_EQ(b.units[0]->value(16), 7);
    CHECK(page.band(R"({"do":"tune","place":2,"id":"A0B0C0000001","what":"toggle"})") == nullptr);
    CHECK(page.band(R"({"do":"tune","place":2,"id":"A0B0C0000001","what":"play","tune":4294967295,"song":2})") == nullptr);
    b.pass(50);
    CHECK_EQ(b.units[0]->orders.size(), size_t{1});
    CHECK(page.band(R"({"do":"panic"})") == nullptr);
    CHECK(page.band(R"({"do":"remove","place":2,"id":"A0B0C0000001"})") == nullptr);
    CHECK(page.band(R"({"do":"choose","place":2})") != nullptr);
}

// The page may still show the unit that was there before
TEST(a_change_for_a_unit_that_has_gone_does_not_reach_another)
{
    fake::Band b(2);
    b.gather();
    Page page{b, {}};
    CHECK(b.main->remove(1, b.now) == Conductor::Result::Ok);
    CHECK(b.main->remove(2, b.now) == Conductor::Result::Ok);
    b.pass(3500);
    CHECK(b.main->add(b.units[1]->id, b.now) == Conductor::Result::Ok);
    b.pass(3500);
    CHECK_EQ(b.units[1]->place, 1);
    CHECK(page.band(R"({"do":"set","place":1,"id":"A0B0C0000001","number":16,"value":7})") != nullptr);
    CHECK(page.band(R"({"do":"tune","place":1,"id":"A0B0C0000001","what":"toggle"})") != nullptr);
    CHECK(page.band(R"({"do":"remove","place":1,"id":"A0B0C0000001"})") != nullptr);
    CHECK(page.band(R"({"do":"set","place":1,"number":16,"value":7})") != nullptr);
    CHECK(page.band(R"({"do":"set","place":2,"id":"A0B0C0000002","number":16,"value":7})") != nullptr);
    b.pass(100);
    CHECK_EQ(b.units[1]->value(16), 900);
    CHECK_EQ(b.units[1]->orders.size(), size_t{0});
    CHECK(page.knobs(kCutoff) != nullptr);  // from a page that still shows the one before
    CHECK(!b.main->knobs().learning());
    CHECK(page.band(R"({"do":"set","place":1,"id":"A0B0C0000002","number":16,"value":7})") == nullptr);
    b.pass(100);
    CHECK_EQ(b.units[1]->value(16), 7);
}

TEST(nonsense_from_the_page_is_refused)
{
    fake::Band b(2);
    b.gather();
    Page page{b, {}};
    static const char *const kBand[] = {
        "{}",
        R"({"do":5})",
        R"({"do":"choose"})",
        R"({"do":"choose","place":0})",
        R"({"do":"choose","place":9})",
        R"({"do":"choose","place":1.5})",
        R"({"do":"choose","place":"1"})",
        R"({"do":"step","by":0})",
        R"({"do":"step","by":100000})",
        R"({"do":"add","id":"A0B0C000000"})",
        R"({"do":"add","id":"A0B0C00000zz"})",
        R"({"do":"add"})",
        R"({"do":"set","place":1,"id":"A0B0C0000001","number":16,"value":-1})",
        R"({"do":"set","place":1,"id":"A0B0C0000001","number":16,"value":2048})",
        R"({"do":"set","place":1,"id":"A0B0C0000001","number":65552,"value":1})",
        R"({"do":"set","place":1,"id":"A0B0C0000001","number":16,"value":1e300})",
        R"({"do":"tune","place":1,"id":"A0B0C0000001","what":"play"})",
        R"({"do":"tune","place":1,"id":"A0B0C0000001","what":"play","tune":1})",
        R"({"do":"tune","place":1,"id":"A0B0C0000001","what":"play","tune":0,"song":0})",
        R"({"do":"tune","place":1,"id":"A0B0C0000001","what":"play","tune":-1,"song":0})",
        R"({"do":"tune","place":1,"id":"A0B0C0000001","what":"play","tune":1.5,"song":0})",
        R"({"do":"tune","place":1,"id":"A0B0C0000001","what":"play","tune":4294967296,"song":0})",
        R"({"do":"tune","place":1,"id":"A0B0C0000001","what":"play","tune":1e300,"song":0})",
        R"({"do":"tune","place":1,"id":"A0B0C0000001","what":"play","tune":"1","song":0})",
        R"({"do":"tune","place":1,"id":"A0B0C0000001","what":"play","tune":1,"song":256})",
        R"({"do":"launch","place":1})",
    };
    for (const char *s : kBand) {
        CHECK(page.band(s) != nullptr);
    }
    static const char *const kClock[] = {
        "{}",
        R"({"do":"tempo"})",
        R"({"do":"tempo","tempo":2999})",
        R"({"do":"tempo","tempo":30001})",
        R"({"do":"beats","beats":0})",
        R"({"do":"beats","beats":10})",
    };
    for (const char *s : kClock) {
        CHECK(page.clock(s) != nullptr);
    }
    static const char *const kLearn[] = {
        R"({"do":"learn"})",
        R"({"do":"learn","target":"setting","unit":"A0B0C0000001"})",
        R"({"do":"learn","target":"unit"})",
        R"({"do":"learn","target":"unit","unit":1})",
        R"({"do":"learn","target":"unit","unit":"000000000000"})",
        R"({"do":"learn","target":"unit","unit":"A0B0C0000009"})",
        R"({"do":"learn","target":"setting","unit":"A0B0C0000001","sound":0})",
    };
    for (const char *s : kLearn) {
        CHECK(page.knobs(s) != nullptr);
    }
    CHECK(!b.main->knobs().learning());

    const std::string good =
        R"("map":{"source":"controller","number":20,"channel":1,"target":"tempo","mode":"knob","low":60,"high":180})";
    CHECK(page.knobs(kCutoff) == nullptr);
    b.play(0xb0, 20, 64);
    page.book.follow(b.main->knobs(), b.now);
    CHECK_EQ(b.main->knobs().count(), 1);
    CHECK(page.edit("edit", "\"index\":1," + good) != nullptr);
    CHECK(page.edit("edit", "\"index\":-1," + good) != nullptr);
    CHECK(page.edit("remove", "\"index\":1") != nullptr);
    CHECK(page.edit("edit", "\"index\":0") != nullptr);
    CHECK(page.edit("launch", "\"index\":0") != nullptr);
    static const char *const kSwap[][2] = {
        {"\"controller\"", "\"bend\""}, {":20,", ":128,"},          {"\"channel\":1", "\"channel\":17"},
        {"\"tempo\"", "\"cutoff\""},    {"\"knob\"", "\"spin\""},   {":180", ":99999"},
        {"\"low\":60", "\"low\":null"},
    };
    for (const auto &swap : kSwap) {
        std::string bad = good;
        bad.replace(bad.find(swap[0]), strlen(swap[0]), swap[1]);
        CHECK(page.edit("edit", "\"index\":0," + bad) != nullptr);
    }
    CHECK(b.main->knobs().at(0).target == knobs::Target::Setting);
    CHECK(page.edit("edit", "\"index\":0," + good) == nullptr);
    CHECK(b.main->knobs().at(0).target == knobs::Target::Tempo);
}

TEST(a_knob_is_learned_changed_and_removed)
{
    fake::Band b(1);
    b.gather();
    Page page{b, {}};
    const uint32_t before = page.book.serial;
    CHECK(page.knobs(kCutoff) == nullptr);
    {
        Json j;
        j.obj();
        band_json::knobs_state(j, "midi", b.main->knobs(), page.book);
        j.end_obj();
        const Parsed p(j.text());
        const cJSON *learning = at(p.at("midi"), "learning");
        CHECK(text(learning, "target") == "setting");
        CHECK_EQ(number(learning, "sound"), 16);
        CHECK(text(learning, "name") == "Cutoff");
    }
    b.play(0xb2, 21, 30);
    CHECK(page.book.follow(b.main->knobs(), b.now));
    CHECK(!page.book.follow(b.main->knobs(), b.now));
    CHECK(page.book.serial != before && page.book.dirty);
    Json j;
    band_json::knob_list(j, b.main->knobs(), page.book.serial);
    const Parsed list(j.text());
    const cJSON *m = cJSON_GetArrayItem(list.at("maps"), 0);
    CHECK(text(m, "source") == "controller" && number(m, "number") == 21 && number(m, "channel") == 3);
    CHECK(text(m, "target") == "setting" && text(m, "unit") == "A0B0C0000001" && number(m, "sound") == 16);
    CHECK(text(m, "mode") == "knob" && number(m, "low") == 0 && number(m, "high") == knobs::kFull);
    // The page sends back what it got, with one thing changed
    char *same = cJSON_PrintUnformatted(m);
    std::string changed = same;
    cJSON_free(same);
    const std::string was = "\"reversed\":false";
    changed.replace(changed.find(was), was.size(), "\"reversed\":true");
    const std::string old = std::to_string(page.book.serial);
    CHECK(page.edit("edit", "\"index\":0,\"map\":" + changed) == nullptr);
    CHECK(b.main->knobs().at(0).flags == knobs::kReversed);
    CHECK(page.knobs("{\"do\":\"remove\",\"index\":0,\"serial\":" + old + "}") != nullptr);  // that list is gone
    CHECK_EQ(b.main->knobs().count(), 1);
    CHECK(page.edit("remove", "\"index\":0") == nullptr);
    CHECK_EQ(b.main->knobs().count(), 0);
}

TEST(removing_the_knob_of_a_held_pad_puts_its_setting_back)
{
    fake::Band b(1);
    b.gather();
    Page page{b, {}};
    knobs::Knob k = {};
    k.source = knobs::Source::Key;
    k.number = 36;
    k.target = knobs::Target::Setting;
    memcpy(k.unit, b.units[0]->id, sizeof k.unit);
    k.setting = 2;
    k.mode = knobs::Mode::Hold;
    k.high = knobs::kFull;
    for (const char *what : {"remove", "edit"}) {
        CHECK(b.main->knobs().add(k, true) == knobs::Added::Ok);
        b.play(0x90, 36, 100);
        b.pass(20);
        CHECK_EQ(b.units[0]->value(2), 1);
        const std::string map = R"(,"map":{"source":"key","number":36,"channel":1,"target":"run","mode":"toggle","low":0,"high":0})";
        CHECK(page.edit(what, "\"index\":0" + map) == nullptr);
        b.pass(20);
        CHECK_EQ(b.units[0]->value(2), 0);
        b.play(0x80, 36, 0);
        b.pass(20);
        CHECK_EQ(b.units[0]->value(2), 0);
    }
}

TEST(learning_ends_with_the_page_that_asked)
{
    fake::Band b(1);
    b.gather();
    Page page{b, {}};
    knobs::Knobs &k = b.main->knobs();
    page.knobs(kCutoff, 2);
    CHECK(!page.book.gone(k, 1));
    CHECK(page.knobs(R"({"do":"cancel"})", 1) == nullptr);
    CHECK(k.learning());
    CHECK(page.book.gone(k, 2));
    CHECK(!k.learning());
    page.knobs(kCutoff, 2);
    CHECK(page.book.gone(k, band_json::kNobody));  // the keyboard went
    page.knobs(kCutoff, 2);
    CHECK(!page.book.follow(k, b.now + band_json::Book::kLearnTime - 1));
    CHECK(page.book.follow(k, b.now + band_json::Book::kLearnTime + 1));
    CHECK(!k.learning());
}

TEST(the_page_and_the_clock)
{
    fake::Band b(1);
    b.gather();
    Page page{b, {}};
    const uint32_t kept = b.main->changes();
    CHECK(page.clock(R"({"do":"tempo","tempo":9050})") == nullptr);
    CHECK(page.clock(R"({"do":"beats","beats":3})") == nullptr);
    CHECK(b.main->changes() != kept);
    CHECK(page.clock(R"({"do":"run"})") == nullptr);
    CHECK(page.clock(R"({"do":"beats","beats":4})") != nullptr);
    b.pass(1050);
    Json j;
    j.obj();
    band_json::clock(j, "clock", b.view());
    j.end_obj();
    const Parsed p(j.text());
    const cJSON *clock = p.at("clock");
    CHECK(cJSON_IsTrue(at(clock, "running")));
    CHECK_EQ(number(clock, "tempo"), 9050);
    CHECK_EQ(number(clock, "beats"), 3);
    CHECK_EQ(number(clock, "beat"), 1);
    const int ms = number(clock, "ms");
    CHECK(ms >= 320 && ms <= 350);  // a beat takes 663 ms, and the first one came after 50
    CHECK(page.clock(R"({"do":"run"})") == nullptr);
    CHECK(!b.main->clock().running());
}

TEST(what_a_knob_can_do)
{
    Json j;
    band_json::targets(j);
    const Parsed p(j.text());
    CHECK_EQ(cJSON_GetArraySize(p.at("targets")), static_cast<int>(knobs::Target::Count));
    cJSON *t;
    cJSON_ArrayForEach(t, p.at("targets"))
    {
        knobs::Target target;
        const bool press = text(t, "kind") == "press";
        CHECK(knobs::from_name(text(t, "name").c_str(), target));
        CHECK(press == knobs::is_press(target));
        CHECK_EQ(number(t, "high"), text(t, "name") == "tempo" ? 300 : press ? 0 : knobs::kFull);
    }
}

TEST(eight_keyboards_have_a_place)
{
    Shelf s;
    CHECK(s.good() && s.newest() == 0);
    const uint32_t id = Shelf::id_of(0x1234, 1, "Example Keys 49");
    CHECK(id != Shelf::id_of(0x1234, 2, "Example Keys 49") && id != Shelf::id_of(0x1234, 1, "Example Keys 61"));
    CHECK(id == Shelf::id_of(0x1234, 1, "Example Keys 49"));
    bool seen[Shelf::kPlaces] = {};
    for (uint32_t i = 1; i <= 8; i++) {
        const int place = s.take(i);
        CHECK(place >= 0 && place < Shelf::kPlaces && !seen[place]);
        seen[place] = true;
        CHECK_EQ(s.newest(), i);
    }
    const int second = s.find(2);
    s.take(1);  // used again, so now 2 is the one that was not for the longest
    CHECK_EQ(s.take(9), second);
    CHECK_EQ(s.find(2), -1);
    CHECK(s.find(1) >= 0);
    CHECK_EQ(Shelf().find(0), -1);
    CHECK_EQ(sizeof s, size_t{68});  // it is stored like this
}

// The knobs of a new keyboard, with a flash that refuses a few writes
TEST(a_new_keyboard_gets_on_the_stored_shelf_after_a_failed_write)
{
    for (int fails = 0; fails < 5; fails++) {
        for (int knobs_fail = 0; knobs_fail < 2; knobs_fail++) {
            Shelf shelf, stored;
            ShelfWriter writer;
            int refuse = fails, place = -1, lists = 0;
            const auto knobs = [&](int at) {
                if (knobs_fail && refuse) {
                    refuse--;
                    return false;
                }
                place = at;
                return true;
            };
            const auto list = [&] {
                lists++;
                if (refuse) {
                    refuse--;
                    return false;
                }
                stored = shelf;
                return true;
            };
            for (int i = 0; i < fails; i++) {
                CHECK(!writer.save(shelf, 77, knobs, list));
            }
            CHECK(writer.save(shelf, 77, knobs, list));
            CHECK(place >= 0 && stored.find(77) == place);  // what the next start finds

            // Later changes of its knobs do not write the shelf each time
            const int before = lists;
            CHECK(writer.save(shelf, 77, knobs, list));
            CHECK_EQ(lists, before);

            // Another keyboard comes, and its shelf is not written the first time
            refuse = 1;
            CHECK(!writer.save_list(list));
            CHECK(writer.save(shelf, 77, knobs, list));
            CHECK_EQ(lists, before + 2);
        }
    }
}

TEST(only_what_is_new_calls_the_page)
{
    fake::Band b(1);
    b.gather();
    b.pass(2000);
    uint32_t news = b.main->news();
    b.pass(3000);
    CHECK_EQ(b.main->news(), news);  // nothing but the times between two boards
    b.units[0]->change(16, 3);
    b.pass(20);
    CHECK(b.main->news() != news);
    news = b.main->news();
    CHECK(b.main->anybody_here() && b.main->chosen_here());
    b.units[0]->on = false;
    b.pass(6000);
    CHECK(b.main->news() != news);
    CHECK(!b.main->anybody_here() && !b.main->chosen_here());
}
