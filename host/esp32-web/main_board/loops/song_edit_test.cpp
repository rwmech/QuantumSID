/*
 * song_edit_test.cpp
 * Description: PC tests of song_edit.cpp and of what song_json.cpp and loop_json.cpp do with it: the
 *              scenes and the order as the page changes them, undo of that, while the song plays too
 * Status: complete, every test has a planted bug in run.py
 * Required: song_edit.h, song_json.h, cJSON, tests/test.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "song_edit.h"

#include <string.h>

#include <memory>
#include <string>
#include <vector>

#include "song_json.h"
#include "test.h"

namespace {

using band::Looper;
using band::Song;

struct Rig : Looper::Host, Looper::Keeper {
    std::unique_ptr<band::LoopStore> store{new band::LoopStore};
    Looper l{*store};
    std::unique_ptr<song_json::Room> room{new song_json::Room};
    song_json::Songs songs{*room};
    band::Beat beat = {};
    uint64_t now = 1000000;

    Rig()
    {
        l.set_keeper(this);
        beat.tempo = 12000;
        beat.beats_in_bar = 4;
        l.beat(beat, now, *this);
    }
    void send(int, const uint8_t *, uint64_t) override {}
    void run_clock(uint64_t beat_0) override
    {
        beat.running = true;
        beat.clock = beat_0;
        l.beat(beat, now, *this);
    }
    size_t keep(uint8_t *out, size_t size) override { return songs.keep(out, size); }
    void restore(const uint8_t *in, size_t size, Looper::What what, uint64_t at) override
    {
        if (what >= Looper::What::Cell) songs.restore(in, size, l, at);
    }
    void until(uint64_t to)
    {
        for (; now < to; now += 2000) l.tick(now, *this);
    }
    const Song &song() const { return room->song; }
    // With the number the page has seen, or the one there is
    const char *ask(const std::string &request, long long number = -1)
    {
        cJSON *const body = cJSON_Parse(request.c_str());
        if (!cJSON_HasObjectItem(body, "changed")) {
            cJSON_AddNumberToObject(body, "changed", static_cast<double>(number >= 0 ? number : songs.changed()));
        }
        const char *const wrong = songs.edit(body, l, now);
        cJSON_Delete(body);
        return wrong;
    }
    bool step(bool back)
    {
        return back ? l.undo(now, *this) : l.redo(now, *this);
    }
    std::string text() const  // without the number
    {
        Json j;
        song_edit::json(j, song(), 0);
        return j.take();
    }
};

const std::string kSilent = "-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1";

}  // namespace

TEST(scenes_and_order_from_the_page)
{
    // Each request once, and what the page gets then. All of it is taken back and brought back
    Rig r;
    std::vector<std::string> was = {r.text()};
    CHECK(was[0] == "{\"changed\":0,\"repeat\":false,\"scenes\":[],\"order\":[]}");
    const auto step = [&](const std::string &request, Looper::What what, const std::string &wanted) {
        const uint32_t number = r.songs.changed();
        const char *const wrong = r.ask(request);
        CHECK(wrong == nullptr);
        if (wrong) printf("    %s: %s\n", request.c_str(), wrong);
        CHECK(r.songs.changed() != number);
        const std::string is = r.text();
        CHECK(is == "{\"changed\":0," + wanted + "}");
        if (is != "{\"changed\":0," + wanted + "}") printf("    %s:\n    %s\n", request.c_str(), is.c_str());
        Looper::Step s;
        CHECK(r.l.next_undo(s) && s.what == what && s.track == -1);
        was.push_back(is);
        CHECK_EQ(r.l.undos(), static_cast<int>(was.size()) - 1);
        CHECK(band::is_good(r.song()));
    };
    using What = Looper::What;
    const auto scene = [](const std::string &name, const std::string &cells) { return "{\"name\":\"" + name + "\",\"cells\":[" + cells + "]}"; };
    const std::string no = "\"repeat\":false,\"scenes\":[", yes = "\"repeat\":true,\"scenes\":[";
    const std::string one = "0,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,15", two = "-2,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,15";
    step("{\"do\":\"addScene\"}", What::SceneAdd, no + scene("", kSilent) + "],\"order\":[]");
    step("{\"do\":\"setCell\",\"scene\":0,\"track\":0,\"play\":0}", What::Cell, no + scene("", "0" + kSilent.substr(2)) + "],\"order\":[]");
    step("{\"do\":\"setCell\",\"scene\":0,\"track\":11,\"play\":15}", What::Cell, no + scene("", one) + "],\"order\":[]");
    step("{\"do\":\"nameScene\",\"scene\":0,\"name\":\" Str\\u00f6mung\\n \"}", What::SceneName, no + scene(" Str\xC3\xB6mung", one) + "],\"order\":[]");
    step("{\"do\":\"copyScene\",\"scene\":0,\"name\":\"B\"}", What::SceneCopy, no + scene(" Str\xC3\xB6mung", one) + "," + scene("B", one) + "],\"order\":[]");
    step("{\"do\":\"setCell\",\"scene\":1,\"track\":0,\"play\":-2}", What::Cell, no + scene(" Str\xC3\xB6mung", one) + "," + scene("B", two) + "],\"order\":[]");
    step("{\"do\":\"copyScene\",\"scene\":1}", What::SceneCopy, no + scene(" Str\xC3\xB6mung", one) + "," + scene("B", two) + "," + scene("B", two) + "],\"order\":[]");
    step("{\"do\":\"addScene\",\"name\":\"D\"}", What::SceneAdd,
         no + scene(" Str\xC3\xB6mung", one) + "," + scene("B", two) + "," + scene("B", two) + "," + scene("D", kSilent) + "],\"order\":[]");
    step("{\"do\":\"addScene\",\"cells\":[0,-1,-2,15,-1,-1,-1,-1,-1,-1,-1,3]}", What::SceneAdd,
         no + scene(" Str\xC3\xB6mung", one) + "," + scene("B", two) + "," + scene("B", two) + "," + scene("D", kSilent) + "," +
             scene("", "0,-1,-2,15,-1,-1,-1,-1,-1,-1,-1,3") + "],\"order\":[]");
    step("{\"do\":\"deleteScene\",\"scene\":4}", What::SceneDelete,
         no + scene(" Str\xC3\xB6mung", one) + "," + scene("B", two) + "," + scene("B", two) + "," + scene("D", kSilent) + "],\"order\":[]");
    const std::string four = scene(" Str\xC3\xB6mung", one) + "," + scene("B", two) + "," + scene("B", two) + "," + scene("D", kSilent) + "],\"order\":[";
    step("{\"do\":\"addEntry\",\"scene\":0,\"bars\":4}", What::EntryAdd, no + four + "[0,4]]");
    step("{\"do\":\"addEntry\",\"scene\":3,\"bars\":255}", What::EntryAdd, no + four + "[0,4],[3,255]]");
    step("{\"do\":\"addEntry\",\"scene\":1,\"bars\":1,\"at\":0}", What::EntryAdd, no + four + "[1,1],[0,4],[3,255]]");
    step("{\"do\":\"addEntry\",\"scene\":1,\"bars\":2,\"at\":3}", What::EntryAdd, no + four + "[1,1],[0,4],[3,255],[1,2]]");
    step("{\"do\":\"copyEntry\",\"entry\":1}", What::EntryCopy, no + four + "[1,1],[0,4],[0,4],[3,255],[1,2]]");
    step("{\"do\":\"moveEntry\",\"entry\":0,\"to\":3}", What::EntryMove, no + four + "[0,4],[0,4],[3,255],[1,1],[1,2]]");
    step("{\"do\":\"moveEntry\",\"entry\":4,\"to\":1}", What::EntryMove, no + four + "[0,4],[1,2],[0,4],[3,255],[1,1]]");
    step("{\"do\":\"setEntry\",\"entry\":2,\"scene\":2}", What::EntrySet, no + four + "[0,4],[1,2],[2,4],[3,255],[1,1]]");
    step("{\"do\":\"setEntry\",\"entry\":2,\"bars\":9}", What::EntrySet, no + four + "[0,4],[1,2],[2,9],[3,255],[1,1]]");
    step("{\"do\":\"setEntry\",\"entry\":0,\"scene\":3,\"bars\":7}", What::EntrySet, no + four + "[3,7],[1,2],[2,9],[3,255],[1,1]]");
    step("{\"do\":\"repeatSong\",\"on\":true}", What::Repeat, yes + four + "[3,7],[1,2],[2,9],[3,255],[1,1]]");
    step("{\"do\":\"deleteEntry\",\"entry\":3}", What::EntryDelete, yes + four + "[3,7],[1,2],[2,9],[1,1]]");
    // A scene takes its entries along, in the same step
    step("{\"do\":\"deleteScene\",\"scene\":1}", What::SceneDelete,
         yes + scene(" Str\xC3\xB6mung", one) + "," + scene("B", two) + "," + scene("D", kSilent) + "],\"order\":[[2,7],[1,9]]");
    CHECK_EQ(static_cast<int>(r.song().scene_name[3][0]), 0);
    for (size_t i = was.size() - 1; i-- > 0;) {
        const uint32_t number = r.songs.changed();
        CHECK(r.step(true) && r.text() == was[i] && r.songs.changed() != number);
    }
    CHECK(!r.step(true));
    for (size_t i = 1; i < was.size(); i++) CHECK(r.step(false) && r.text() == was[i]);
    CHECK(!r.step(false));
}

TEST(a_song_edit_of_an_old_page_is_refused)
{
    Rig r;
    CHECK(r.ask("{\"do\":\"addScene\"}") == nullptr && r.ask("{\"do\":\"addScene\"}") == nullptr);
    const uint32_t seen = r.songs.changed();
    CHECK(r.ask("{\"do\":\"deleteScene\",\"scene\":0}", seen) == nullptr);
    const std::string is = r.text();
    const char *const wrong = r.ask("{\"do\":\"deleteScene\",\"scene\":0}", seen);  // pressed twice, or by another page
    CHECK(wrong && strstr(wrong, "changed meanwhile") && r.text() == is);
    // Without a number it is no old page but nonsense
    for (const std::string &number : {std::string("null"), "\"" + std::to_string(r.songs.changed()) + "\"", std::string("true"), std::string("[]")}) {
        const char *const none = r.ask("{\"do\":\"deleteScene\",\"scene\":0,\"changed\":" + number + "}");
        CHECK(none && strstr(none, "makes no sense"));
    }
    CHECK(r.text() == is && r.l.undos() == 3);
    // Undo, another song and another instrument at a place are changes too
    uint32_t number = r.songs.changed();
    CHECK(r.step(true) && r.songs.changed() != number);
    number = r.songs.changed();
    r.songs.touch();
    CHECK(r.songs.changed() != number);
    number = r.songs.changed();
    r.songs.clear();
    CHECK(r.songs.changed() != number && r.song().scenes == 0);
}

// A page of before a restart must not match by accident: the numbers begin somewhere else each time
TEST(the_numbers_of_the_song_begin_elsewhere)
{
    Rig r;
    r.songs.count_from(5000);
    CHECK(r.songs.changed() == 5000 && r.songs.serial() == 5000);
    CHECK(r.ask("{\"do\":\"addScene\"}", 0) != nullptr && r.ask("{\"do\":\"addScene\"}", 5000) == nullptr);
    CHECK_EQ(r.songs.changed(), 5001u);
}

TEST(the_page_plays_the_song_from_a_bar)
{
    Rig r;
    const auto play = [&](const std::string &more) {
        cJSON *const body = cJSON_Parse(("{\"do\":\"song\"," + more + "}").c_str());
        const char *const wrong = r.songs.change(body, r.l, r.now);
        cJSON_Delete(body);
        return wrong;
    };
    const auto number = [&](int more = 0) { return ",\"changed\":" + std::to_string(r.songs.changed() + static_cast<uint32_t>(more)); };
    CHECK(play("\"play\":0,\"bar\":0") != nullptr);  // no order yet
    for (const char *const request : {"{\"do\":\"addScene\"}", "{\"do\":\"addEntry\",\"scene\":0,\"bars\":3}", "{\"do\":\"addEntry\",\"scene\":0,\"bars\":2}"}) {
        CHECK(r.ask(request) == nullptr);
    }
    // What is refused starts nothing
    const char *const old = play("\"play\":0" + number(-1));
    CHECK(old && strstr(old, "changed meanwhile"));
    for (const char *const bad : {"\"changed\":null", "\"changed\":\"3\"", "\"bar\":-1", "\"bar\":0.5", "\"bar\":\"1\"", "\"bar\":null", "\"bar\":true", "\"bar\":256", "\"bar\":1e99"}) {
        const char *const wrong = play(std::string("\"play\":0,") + bad);
        CHECK(wrong && strstr(wrong, "makes no sense"));
    }
    const char *const past = play("\"play\":0,\"bar\":3" + number());
    CHECK(past && strstr(past, "fewer bars"));
    CHECK(play("\"play\":1,\"bar\":2") != nullptr && play("\"play\":2,\"bar\":0") != nullptr);
    CHECK(r.l.song() == nullptr);
    // Without a number as before, and with both
    CHECK(play("\"play\":0") == nullptr && r.l.song() != nullptr);
    CHECK(play("\"play\":0,\"bar\":2" + number()) == nullptr);
    r.run_clock(r.now);
    r.until(r.now + 1000000);
    CHECK(r.l.song_place(r.now).entry == 0 && r.l.song_place(r.now).began == -2 * 3840);
    r.until(r.now + 2000000);
    CHECK(r.l.song_place(r.now).entry == 1 && r.l.song_place(r.now).began == 3840);
}

TEST(a_song_edit_that_changes_nothing_is_no_step)
{
    Rig r;
    for (const char *const request : {"{\"do\":\"addScene\",\"name\":\"A\"}", "{\"do\":\"addEntry\",\"scene\":0,\"bars\":4}"}) CHECK(r.ask(request) == nullptr);
    const uint32_t number = r.songs.changed();
    for (const char *const request : {"{\"do\":\"setCell\",\"scene\":0,\"track\":3,\"play\":-1}", "{\"do\":\"nameScene\",\"scene\":0,\"name\":\"A \"}",
                                      "{\"do\":\"moveEntry\",\"entry\":0,\"to\":0}", "{\"do\":\"setEntry\",\"entry\":0,\"bars\":4}",
                                      "{\"do\":\"setEntry\",\"entry\":0,\"bars\":4,\"scene\":0}", "{\"do\":\"repeatSong\",\"on\":false}"}) {
        CHECK(r.ask(request) == nullptr);
        CHECK_EQ(r.songs.changed(), number);
        CHECK_EQ(r.l.undos(), 2);
    }
}

TEST(song_edits_that_make_no_sense_are_refused)
{
    Rig r;
    CHECK(r.ask("{\"do\":\"addScene\"}") == nullptr && r.ask("{\"do\":\"addScene\"}") == nullptr);
    CHECK(r.ask("{\"do\":\"addEntry\",\"scene\":1,\"bars\":4}") == nullptr);
    const std::string is = r.text();
    const char *const bad[] = {
        "{}", "{\"do\":5}", "{\"do\":\"undo\"}", "{\"do\":\"setcell\"}",
        "{\"do\":\"setCell\"}", "{\"do\":\"setCell\",\"scene\":2,\"track\":0,\"play\":0}", "{\"do\":\"setCell\",\"scene\":-1,\"track\":0,\"play\":0}",
        "{\"do\":\"setCell\",\"scene\":0,\"track\":12,\"play\":0}", "{\"do\":\"setCell\",\"scene\":0,\"track\":-1,\"play\":0}",
        "{\"do\":\"setCell\",\"scene\":0,\"track\":0,\"play\":16}", "{\"do\":\"setCell\",\"scene\":0,\"track\":0,\"play\":-3}",
        "{\"do\":\"setCell\",\"scene\":0,\"track\":0,\"play\":0.5}", "{\"do\":\"setCell\",\"scene\":0,\"track\":0,\"play\":\"1\"}",
        "{\"do\":\"setCell\",\"scene\":0,\"track\":0}", "{\"do\":\"setCell\",\"scene\":1e99,\"track\":0,\"play\":0}",
        "{\"do\":\"addScene\",\"name\":7}", "{\"do\":\"addScene\",\"name\":null}", "{\"do\":\"addScene\",\"name\":\"123456789012345678901234\"}",
        "{\"do\":\"addScene\",\"cells\":[0,-1,-2,15,-1,-1,-1,-1,-1,-1,-1]}",
        "{\"do\":\"addScene\",\"cells\":[0,-1,-2,15,-1,-1,-1,-1,-1,-1,-1,3,3]}",
        "{\"do\":\"addScene\",\"cells\":[0,-1,-2,15,-1,-1,-1,-1,-1,-1,-1,16]}",
        "{\"do\":\"addScene\",\"cells\":[0,-1,-2,15,-1,-1,-1,-1,-1,-1,-1,-3]}",
        "{\"do\":\"addScene\",\"cells\":[0,-1,-2,15,-1,-1,-1,-1,-1,-1,-1,0.5]}",
        "{\"do\":\"addScene\",\"cells\":[0,-1,-2,15,-1,-1,-1,-1,-1,-1,-1,null]}",
        "{\"do\":\"addScene\",\"cells\":{\"a\":1}}",
        "{\"do\":\"addScene\",\"cells\":null}",
        "{\"do\":\"copyScene\"}", "{\"do\":\"copyScene\",\"scene\":2}", "{\"do\":\"copyScene\",\"scene\":0,\"name\":[]}", "{\"do\":\"copyScene\",\"scene\":0,\"cells\":[0,0,0,0,0,0,0,0,0,0,0,0]}",
        "{\"do\":\"deleteScene\",\"scene\":2}", "{\"do\":\"deleteScene\",\"scene\":true}", "{\"do\":\"deleteScene\"}",
        "{\"do\":\"nameScene\",\"scene\":0}", "{\"do\":\"nameScene\",\"name\":\"a\"}", "{\"do\":\"nameScene\",\"scene\":2,\"name\":\"a\"}",
        "{\"do\":\"nameScene\",\"scene\":0,\"name\":\"\\u00e4\\u00e4\\u00e4\\u00e4\\u00e4\\u00e4\\u00e4\\u00e4\\u00e4\\u00e4\\u00e4\\u00e4\"}",
        "{\"do\":\"addEntry\",\"scene\":2,\"bars\":1}", "{\"do\":\"addEntry\",\"scene\":0,\"bars\":0}", "{\"do\":\"addEntry\",\"scene\":0,\"bars\":256}",
        "{\"do\":\"addEntry\",\"scene\":0}", "{\"do\":\"addEntry\",\"bars\":1}", "{\"do\":\"addEntry\",\"scene\":0,\"bars\":1,\"at\":2}",
        "{\"do\":\"addEntry\",\"scene\":0,\"bars\":1,\"at\":-1}", "{\"do\":\"addEntry\",\"scene\":0,\"bars\":1,\"at\":null}",
        "{\"do\":\"copyEntry\",\"entry\":1}", "{\"do\":\"copyEntry\"}", "{\"do\":\"deleteEntry\",\"entry\":1}", "{\"do\":\"deleteEntry\",\"entry\":-1}",
        "{\"do\":\"deleteEntry\"}", "{\"do\":\"moveEntry\",\"entry\":0}", "{\"do\":\"moveEntry\",\"entry\":0,\"to\":1}", "{\"do\":\"moveEntry\",\"entry\":0,\"to\":-1}",
        "{\"do\":\"moveEntry\",\"entry\":1,\"to\":0}", "{\"do\":\"setEntry\",\"entry\":0}", "{\"do\":\"setEntry\",\"bars\":3}",
        "{\"do\":\"setEntry\",\"entry\":0,\"bars\":0}", "{\"do\":\"setEntry\",\"entry\":0,\"bars\":256}", "{\"do\":\"setEntry\",\"entry\":0,\"scene\":2}",
        "{\"do\":\"setEntry\",\"entry\":0,\"scene\":0,\"bars\":0}", "{\"do\":\"setEntry\",\"entry\":1,\"bars\":3}",
        "{\"do\":\"repeatSong\"}", "{\"do\":\"repeatSong\",\"on\":1}"};
    for (const char *const request : bad) {
        CHECK(r.ask(request) != nullptr);
        CHECK(r.text() == is && r.l.undos() == 3);
        if (r.text() != is) break;
    }
    CHECK(r.songs.edit(nullptr, r.l, r.now) != nullptr);
    // 23 bytes fit, and characters are not cut: the page says so before
    CHECK(r.ask("{\"do\":\"nameScene\",\"scene\":0,\"name\":\"12345678901234567890123\"}") == nullptr);
    CHECK(strcmp(r.song().scene_name[0], "12345678901234567890123") == 0);
    // As many as there can be, and no more
    while (r.song().scenes < band::kScenes) {
        if (!CHECK(r.ask("{\"do\":\"addScene\"}") == nullptr)) break;
    }
    const char *full = r.ask("{\"do\":\"addScene\"}");
    CHECK(full && strstr(full, "32 scenes"));
    full = r.ask("{\"do\":\"copyScene\",\"scene\":31}");
    CHECK(full && strstr(full, "32 scenes"));
    while (r.song().entries < band::kMostEntries) {
        if (!CHECK(r.ask("{\"do\":\"addEntry\",\"scene\":31,\"bars\":255}") == nullptr)) break;
    }
    full = r.ask("{\"do\":\"addEntry\",\"scene\":31,\"bars\":255}");
    CHECK(full && strstr(full, "128 entries"));
    full = r.ask("{\"do\":\"copyEntry\",\"entry\":127}");
    CHECK(full && strstr(full, "128 entries"));
    CHECK(band::is_good(r.song()));
    // The largest song there is fits into what undo keeps, and comes back
    const std::string all = r.text();
    std::vector<uint8_t> kept(band::LoopStore::kHeadBytes);
    CHECK_EQ(r.songs.keep(kept.data(), kept.size()), song_edit::kKept);
    CHECK_EQ(r.songs.keep(kept.data(), song_edit::kKept - 1), size_t{0});
    CHECK(r.ask("{\"do\":\"deleteScene\",\"scene\":31}") == nullptr && r.song().entries == 1);
    CHECK(r.step(true) && r.text() == all);
    // What is not whole changes nothing
    song_edit::Ids ids;
    std::unique_ptr<Song> s(new Song);
    band::make_empty(*s);
    kept[1] = band::kScenes + 1;
    CHECK(!song_edit::restore(kept.data(), song_edit::kKept + band::kTracks + Song::kName, *s, ids) && s->scenes == 0);
    kept[1] = band::kScenes;
    CHECK(!song_edit::restore(kept.data(), song_edit::kKept - 1, *s, ids) && s->scenes == 0);
    CHECK(!song_edit::restore(kept.data(), 2, *s, ids));
    CHECK(song_edit::restore(kept.data(), song_edit::kKept, *s, ids) && s->entries == band::kMostEntries);
}

TEST(a_song_is_edited_and_undone_while_it_plays)
{
    // Anything at any time, against a simple model. The entry that plays is found again by who it
    // is and not by its number, after undo and redo too, and it goes on where it was
    struct Entry {
        int who, scene, bars;
    };
    struct Model {
        std::vector<int> scenes;  // who they are
        std::vector<Entry> order;
        bool repeat = false;
    };
    int moved = 0, survived = 0, gone = 0;
    for (uint32_t seed = 1; seed <= 30; seed++) {
        test::Random random(seed * 31);
        Rig r;
        Model m;
        std::vector<Model> past, future;
        int who = 0;
        for (int t = 0; t < 3; t++) {
            for (int slot = 0; slot < 4; slot++) r.store->pattern[t][slot].insert(band::make_note(0, 3000, 48 + 12 * t + slot, 90));
        }
        const auto send = [&](const std::string &request) { return r.ask(request); };
        const auto n = [](int v) { return std::to_string(v); };
        r.run_clock(r.now + 100000);
        for (int i = 0; i < 400; i++) {
            r.until(r.now + random.below(900000));
            if (!r.l.song() && r.song().entries && random.below(2)) {
                r.l.play_song(&r.room->song, static_cast<int>(random.below(r.song().entries)), r.now);
                r.until(r.now + 2100000);
            }
            const Looper::Place was = r.l.song_place(r.now);
            const Model before = m;
            const int scenes = static_cast<int>(m.scenes.size()), entries = static_cast<int>(m.order.size());
            const int scene = scenes ? static_cast<int>(random.below(static_cast<uint32_t>(scenes))) : 0;
            const int entry = entries ? static_cast<int>(random.below(static_cast<uint32_t>(entries))) : 0;
            const int bars = 1 + static_cast<int>(random.below(4));
            bool step = true;
            const uint32_t what = random.below(14);
            if (what < 2 && scenes < band::kScenes) {
                CHECK(send("{\"do\":\"addScene\",\"name\":\"" + n(who) + "\"}") == nullptr);
                m.scenes.push_back(who++);
            } else if (what == 2 && scenes && scenes < band::kScenes) {
                CHECK(send("{\"do\":\"copyScene\",\"scene\":" + n(scene) + ",\"name\":\"" + n(who) + "\"}") == nullptr);
                m.scenes.push_back(who++);
            } else if (what == 3 && scenes > 2) {
                CHECK(send("{\"do\":\"deleteScene\",\"scene\":" + n(scene) + "}") == nullptr);
                m.scenes.erase(m.scenes.begin() + scene);
                std::vector<Entry> left;
                for (Entry e : m.order) {
                    if (e.scene != scene) left.push_back({e.who, e.scene - (e.scene > scene), e.bars});
                }
                m.order = left;
            } else if (what < 6 && scenes && entries < band::kMostEntries) {
                const int at = static_cast<int>(random.below(static_cast<uint32_t>(entries) + 1));
                CHECK(send("{\"do\":\"addEntry\",\"scene\":" + n(scene) + ",\"bars\":" + n(bars) + ",\"at\":" + n(at) + "}") == nullptr);
                m.order.insert(m.order.begin() + at, {who++, scene, bars});
            } else if (what == 6 && entries && entries < band::kMostEntries) {
                CHECK(send("{\"do\":\"copyEntry\",\"entry\":" + n(entry) + "}") == nullptr);
                m.order.insert(m.order.begin() + entry + 1, {who++, m.order[static_cast<size_t>(entry)].scene, m.order[static_cast<size_t>(entry)].bars});
            } else if (what == 7 && entries) {
                CHECK(send("{\"do\":\"deleteEntry\",\"entry\":" + n(entry) + "}") == nullptr);
                m.order.erase(m.order.begin() + entry);
            } else if (what == 8 && entries > 1) {
                const int to = (entry + 1 + static_cast<int>(random.below(static_cast<uint32_t>(entries) - 1))) % entries;
                CHECK(send("{\"do\":\"moveEntry\",\"entry\":" + n(entry) + ",\"to\":" + n(to) + "}") == nullptr);
                const Entry e = m.order[static_cast<size_t>(entry)];
                m.order.erase(m.order.begin() + entry);
                m.order.insert(m.order.begin() + to, e);
            } else if (what == 9 && entries) {
                Entry &e = m.order[static_cast<size_t>(entry)];
                step = e.bars != bars || e.scene != scene;
                CHECK(send("{\"do\":\"setEntry\",\"entry\":" + n(entry) + ",\"scene\":" + n(scene) + ",\"bars\":" + n(bars) + "}") == nullptr);
                e.scene = scene;
                e.bars = bars;
            } else if (what == 10 && scenes) {
                const uint32_t number = r.songs.changed();
                CHECK(send("{\"do\":\"setCell\",\"scene\":" + n(scene) + ",\"track\":" + n(static_cast<int>(random.below(3))) + ",\"play\":" + n(static_cast<int>(random.below(6)) - 2) + "}") == nullptr);
                step = r.songs.changed() != number;
            } else if (what == 11) {
                m.repeat = !m.repeat;
                CHECK(send(std::string("{\"do\":\"repeatSong\",\"on\":") + (m.repeat ? "true}" : "false}")) == nullptr);
            } else if (what == 12) {
                step = false;
                const bool can = r.l.undos() > 0;
                CHECK_EQ(r.step(true), can);
                if (can) {
                    future.push_back(m);
                    m = past.back();
                    past.pop_back();
                }
            } else if (what == 13) {
                step = false;
                const bool can = r.l.redos() > 0;
                CHECK_EQ(r.step(false), can);
                if (can) {
                    past.push_back(m);
                    m = future.back();
                    future.pop_back();
                }
            } else {
                step = false;
            }
            if (step) {
                past.push_back(before);
                future.clear();
            }
            // The song is what the model says
            const Song &s = r.song();
            bool same = s.repeat == m.repeat && s.scenes == m.scenes.size() && s.entries == m.order.size() && band::is_good(s);
            for (size_t k = 0; same && k < m.scenes.size(); k++) same = std::to_string(m.scenes[k]) == s.scene_name[k];
            for (size_t k = 0; same && k < m.order.size(); k++) same = s.order[k].scene == m.order[k].scene && s.order[k].bars == m.order[k].bars;
            if (!CHECK(same)) return;
            if (was.entry < 0) continue;
            // And the entry that played is where it is
            const Entry played = before.order[static_cast<size_t>(was.entry)];
            int to = -1;
            for (size_t k = 0; k < m.order.size(); k++) to = m.order[k].who == played.who ? static_cast<int>(k) : to;
            const Looper::Place is = r.l.song_place(r.now);
            const int64_t end = was.began + (to < 0 ? 0 : m.order[static_cast<size_t>(to)].bars) * 3840;
            const int64_t line = r.l.next_bar(0, r.now);
            if (to >= 0 && end >= line) {
                CHECK_EQ(is.entry, to);
                CHECK_EQ(is.began, was.began);
                survived++;
                moved += to != was.entry;
            } else {
                CHECK_EQ(is.entry, -1);
                gone++;
            }
            if (m.order.empty()) CHECK(r.l.song() == nullptr);
        }
        r.beat.running = false;
        r.l.beat(r.beat, r.now, r);
        for (int t = 0; t < 3; t++) CHECK_EQ(r.l.part(t).sounding(), 0);
    }
    CHECK(survived > 500 && moved > 50 && gone > 50);
    if (moved <= 50 || gone <= 50) printf("    %d survived, %d moved, %d gone\n", survived, moved, gone);
}

TEST(any_bytes_as_a_song_edit)
{
    // Words, keys and values thrown together. Nothing but a good song comes out of it
    test::Random random(77);
    Rig r;
    const char *const words[] = {"setCell", "addScene", "copyScene", "deleteScene", "nameScene", "addEntry", "copyEntry", "deleteEntry", "moveEntry", "setEntry", "repeatSong", "openPattern", ""};
    const char *const keys[] = {"scene", "track", "play", "name", "entry", "to", "at", "bars", "on", "slot"};
    const char *const values[] = {"0", "1", "2", "3", "31", "32", "127", "128", "255", "256", "-1", "-2", "-3", "0.5", "1e300", "-1e300", "true", "false", "null", "[]", "{}",
                                  "\"a\"", "\"\"", "\"\\u0000\"", "\"\\ud800\"", "\"12345678901234567890123\"", "\"123456789012345678901234\"", "4294967296"};
    int took = 0;
    r.run_clock(r.now + 100000);
    for (int i = 0; i < 20000; i++) {
        std::string request = std::string("{\"do\":\"") + words[random.below(13)] + "\"";
        for (const char *const key : keys) {
            if (random.below(2)) request += std::string(",\"") + key + "\":" + values[random.below(random.below(2) ? 4 : 28)];
        }
        took += r.ask(request + "}") == nullptr;
        if (random.below(20) == 0) r.step(random.below(2));
        if (random.below(50) == 0) r.l.play_song(&r.room->song, 0, r.now);
        r.until(r.now + 10000);
        if (!CHECK(band::is_good(r.song()))) break;
    }
    CHECK(took > 1000);
}

TEST(the_page_opens_a_pattern)
{
    Rig r;
    const auto ask = [&](const std::string &json) {
        cJSON *const body = cJSON_Parse(json.c_str());
        const char *const wrong = loop_json::change(r.l, r, body, r.now);
        cJSON_Delete(body);
        return wrong;
    };
    CHECK(ask("{\"do\":\"openPattern\",\"track\":1,\"slot\":3,\"was\":0}") == nullptr && r.l.slot(1) == 3 && r.l.undos() == 1);
    const char *const old = ask("{\"do\":\"openPattern\",\"track\":1,\"slot\":4,\"was\":0}");
    CHECK(old && strstr(old, "changed meanwhile") && r.l.slot(1) == 3);
    for (const char *const bad : {"{\"do\":\"openPattern\",\"track\":1,\"was\":3}", "{\"do\":\"openPattern\",\"track\":1,\"slot\":4}",
                                  "{\"do\":\"openPattern\",\"track\":1,\"slot\":16,\"was\":3}", "{\"do\":\"openPattern\",\"track\":12,\"slot\":1,\"was\":3}",
                                  "{\"do\":\"openPattern\",\"track\":1,\"slot\":-1,\"was\":3}", "{\"do\":\"openPattern\",\"track\":1,\"slot\":1,\"was\":\"3\"}"}) {
        const char *const wrong = ask(bad);
        CHECK(wrong && strstr(wrong, strstr(bad, "12") ? "" : "makes no sense") && r.l.slot(1) == 3);
    }
    r.l.record(1, r.now, r);
    const char *const records = ask("{\"do\":\"openPattern\",\"track\":1,\"slot\":4,\"was\":3}");
    CHECK(records && strstr(records, "Stop recording") && r.l.slot(1) == 3);
    const char *const undo = ask("{\"do\":\"undo\",\"past\":" + std::to_string(r.l.past_changes()) + "}");
    CHECK(undo && strstr(undo, "Stop recording") && r.l.slot(1) == 3);
    // Which patterns there are
    r.store->pattern[1][3].clear();
    r.store->pattern[1][15].insert(band::make_note(0, 100, 60, 90));
    r.store->pattern[1][15].insert(band::make_note(0, 100, 62, 90));
    r.store->pattern[1][15].set_bars(7);
    r.store->pattern[1][0].insert(band::make_note(0, 100, 60, 90));
    loop_json::Filled f;
    loop_json::filled(r.l, 1, f);
    Json j;
    j.arr();
    loop_json::state(j, f);
    loop_json::filled(r.l, 0, f);
    loop_json::state(j, f);
    loop_json::filled(r.l, band::kTracks, f);
    CHECK_EQ(f.count, 0);
    j.end_arr();
    CHECK(j.text() == "[[[0,1,1," + std::to_string(r.l.changed(1, 0)) + "],[15,7,2," + std::to_string(r.l.changed(1, 15)) + "]],[]]");
}
