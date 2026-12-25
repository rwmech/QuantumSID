/*
 * loop_json_test.cpp
 * Description: PC tests of loop_json.cpp: what the page is told about the loops, what it may ask for
 * Status: complete, every test has a planted bug in run.py
 * Required: loop_json.h, cJSON, tests/test.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "loop_json.h"

#include <string.h>

#include <memory>
#include <vector>

#include "test.h"

namespace {

using band::Event;
using band::Looper;

struct Rig : Looper::Host {
    std::unique_ptr<band::LoopStore> store{new band::LoopStore};
    Looper l{*store};
    band::Beat beat = {};
    uint64_t now = 1000000;
    int sent = 0;

    Rig()
    {
        beat.tempo = 12000;
        beat.beats_in_bar = 4;
        l.beat(beat, now, *this);
    }
    void send(int, const uint8_t *, uint64_t) override { sent++; }
    void run_clock(uint64_t beat_0) override
    {
        beat.running = true;
        beat.clock = beat_0;
        l.beat(beat, now, *this);
    }
    // number: the state of the loop that the page knew, or the one it has now
    const char *ask(const std::string &json, int number = -1)
    {
        cJSON *const body = cJSON_Parse(json.c_str());
        const cJSON *const track = cJSON_GetObjectItemCaseSensitive(body, "track"), *const slot = cJSON_GetObjectItemCaseSensitive(body, "slot");
        const cJSON *const word = cJSON_GetObjectItemCaseSensitive(body, "do");
        const bool past = cJSON_IsString(word) && (strcmp(word->valuestring, "undo") == 0 || strcmp(word->valuestring, "redo") == 0);
        if (past && !cJSON_HasObjectItem(body, "past")) {  // of the whole song, as the page says it
            cJSON_AddNumberToObject(body, "past", number >= 0 ? number : l.past_changes());
        } else if (cJSON_IsNumber(track) && !cJSON_HasObjectItem(body, "changed")) {
            cJSON_AddNumberToObject(body, "changed", number >= 0 ? number : l.changed(track->valueint, slot ? slot->valueint : l.slot(track->valueint)));
        }
        const char *const wrong = loop_json::change(l, *this, body, now);
        cJSON_Delete(body);
        return wrong;
    }
    void until(uint64_t to)
    {
        for (; now < to; now += 1000) l.tick(now, *this);
    }
    std::string state()
    {
        loop_json::View v;
        loop_json::look(l, now, v);
        Json j;
        j.obj();
        loop_json::state(j, "loops", v);
        j.end_obj();
        return j.take();
    }
};

// What the page sends for one event out, one in
std::vector<uint8_t> edits(int track, int slot, const std::vector<band::Edit> &list, uint32_t changed = 0, bool more = false)
{
    std::vector<uint8_t> out(loop_json::kEditHead);
    out[0] = static_cast<uint8_t>(track);
    out[1] = static_cast<uint8_t>(slot);
    out[2] = static_cast<uint8_t>(list.size());
    out[3] = static_cast<uint8_t>(list.size() >> 8);
    out[4] = static_cast<uint8_t>(changed);
    out[5] = static_cast<uint8_t>(changed >> 8);
    out[6] = static_cast<uint8_t>(changed >> 16);
    out[14] = more;
    for (const band::Edit &e : list) {
        uint8_t raw[17] = {static_cast<uint8_t>((e.takes ? 1 : 0) | (e.puts ? 2 : 0))};
        if (e.takes) put_event(e.out, raw + 1);
        if (e.puts) put_event(e.in, raw + 9);
        out.insert(out.end(), raw, raw + 17);
    }
    return out;
}
const char *send(Looper &l, const std::vector<uint8_t> &data) { return loop_json::edit(l, data.data(), data.size()); }
// Made on the loop as it is now
const char *give(Looper &l, std::vector<uint8_t> data)
{
    const uint32_t changed = l.changed(data[0], data[1]);
    for (int i = 0; i < 4; i++) data[static_cast<size_t>(4 + i)] = static_cast<uint8_t>(changed >> (8 * i));
    return send(l, data);
}

}  // namespace

TEST(the_page_hears_all_about_the_loops)
{
    Rig r;
    r.store->pattern[2][5].insert(band::make_note(0, 100, 60, 90));
    r.store->pattern[2][5].set_bars(3);
    CHECK(!r.ask(R"({"do":"play","track":2,"slot":5})"));
    r.run_clock(r.now + 1000);
    r.until(r.now + 100000);
    CHECK(!r.ask(R"({"do":"mute","track":2,"on":true})"));
    CHECK(!r.ask(R"({"do":"sound","track":2,"voices":3,"early":-120})"));
    CHECK(!r.ask(R"({"do":"options","leadIn":2,"newBars":8,"firstKey":true,"stay":false})"));
    CHECK(!r.ask(R"({"do":"options","metronome":true})"));
    CHECK(r.l.metronome && r.l.lead_in == 2);
    CHECK(!r.ask(R"({"do":"options","metronome":false})"));
    CHECK(!r.l.metronome);
    const std::string s = r.state();
    CHECK(s.find(R"({"loops":{"firstKey":true,"stay":false,"leadIn":2,"newBars":8,"metronome":false,"kept":true,"patterns":0,"tracks":[{"state":"empty","slot":0,"bars":1,)") == 0);
    CHECK(s.find(R"({"state":"playing","slot":5,"bars":3,"events":1,"changed":0,"origin":0,"lead":0,"key":false,"mute":true,"solo":false,"taken":false,"lost":false,"voices":3,"early":-120,"ready":true})") != std::string::npos);
    CHECK(r.l.past_changes() != 0);
    CHECK(s.find(R"("past":{"undos":1,"redos":0,"changes":)" + std::to_string(r.l.past_changes()) + ",") != std::string::npos);
    CHECK(s.find(R"("undo":{"what":"mute","track":2},"redo":null})") != std::string::npos);
    CHECK(!r.ask(R"({"do":"record","track":4,"on":true})"));
    // It waits for the first key: the page says so, and counts down to nothing
    CHECK(r.state().find(R"({"state":"armed","slot":0,"bars":8,"events":0,"changed":1,"origin":0,"lead":0,"key":true,)") != std::string::npos);
    // On the next bar, or after a lead-in of two from there, and the page hears when it begins
    CHECK(!r.ask(R"({"do":"options","firstKey":false})"));
    CHECK(!r.ask(R"({"do":"record","track":6,"on":true})"));
    CHECK(r.state().find(R"({"state":"armed","slot":0,"bars":8,"events":0,"changed":1,"origin":3840,"lead":0,"key":false,)") != std::string::npos);
    CHECK(!r.ask(R"({"do":"record","track":7,"on":true,"lead":true})"));
    CHECK(r.state().find(R"({"state":"armed","slot":0,"bars":8,"events":0,"changed":1,"origin":11520,"lead":2,"key":false,)") != std::string::npos);
    const char *const early = r.ask(R"({"do":"retry","track":7})");
    CHECK(early && strstr(early, "Nothing is recorded"));
    r.until(r.now + 6100000);
    CHECK(r.state().find(R"({"state":"recording","slot":0,"bars":8,"events":0,"changed":1,"origin":11520,"lead":2,"key":false,)") != std::string::npos);
    CHECK(!r.ask(R"({"do":"retry","track":7})"));
    CHECK(r.state().find(R"("origin":42240,"lead":2,"key":false,)") != std::string::npos);  // the same bar of the next round of its 8
    // Over the loop that plays, the take begins after its lead-in and the loop goes on where it is
    CHECK(!r.ask(R"({"do":"record","track":2,"on":true,"lead":true})"));
    const int64_t take = r.l.take_starts(2);
    CHECK(take > r.l.part(2).origin());
    CHECK(r.state().find(R"({"state":"armed","slot":5,"bars":3,"events":1,"changed":)") != std::string::npos);
    CHECK(r.state().find(R"(,"origin":)" + std::to_string(take) + R"(,"lead":2,"key":false,"mute":true,)") != std::string::npos);
    // A loop that waits for the next bar line counts down to it
    r.store->pattern[3][1].insert(band::make_note(0, 100, 62, 90));
    CHECK(!r.ask(R"({"do":"play","track":3,"slot":1})"));
    CHECK(r.l.state(3, r.now) == band::Looper::State::Waiting && r.l.part(3).change_at() != r.l.part(3).origin());
    CHECK(r.state().find(R"({"state":"waiting","slot":1,"bars":1,"events":1,"changed":0,"origin":)" + std::to_string(r.l.part(3).change_at()) + ",") != std::string::npos);
}

TEST(the_page_hears_of_a_change_in_any_pattern)
{
    Rig r;
    CHECK(r.l.set_length(3, 7, 2));  // of a pattern that is not open
    CHECK(r.state().find(R"("kept":true,"patterns":1,)") != std::string::npos);
}

TEST(a_pattern_in_bytes)
{
    Rig r;
    band::Pattern &p = r.store->pattern[1][2];
    for (int i = 0; i < 300; i++) p.insert(band::make_note(static_cast<uint32_t>(i * 7), 5, i % 128, 1 + i % 127));
    p.set_bars(2);
    CHECK(!r.ask(R"({"do":"quantise","track":1,"slot":2,"step":7})"));  // all on it
    CHECK(!r.ask(R"({"do":"transpose","track":1,"slot":2,"by":0})"));
    std::vector<uint8_t> raw(loop_json::kMostBytes);
    CHECK_EQ(loop_json::pattern(r.l, 1, 2, raw.data(), raw.size()), 8 + 300 * 8);
    CHECK_EQ(raw[4] | raw[5] << 8, 300);
    CHECK_EQ(raw[6], 2);
    CHECK_EQ(raw[7], 4);
    Event e;
    CHECK(band::get_event(&raw[8 + 299 * 8], e) && same(e, p.at(299)));
    CHECK_EQ(loop_json::pattern(r.l, 1, 2, raw.data(), 8 + 300 * 8 - 1), 0);
    CHECK_EQ(loop_json::pattern(r.l, 12, 2, raw.data(), raw.size()), 0);
    CHECK_EQ(loop_json::pattern(r.l, 0, -1, raw.data(), raw.size()), 0);
    // The number changes with the pattern
    const uint8_t before = raw[0];
    CHECK(!r.ask(R"({"do":"length","track":1,"slot":2,"bars":4})"));
    loop_json::pattern(r.l, 1, 2, raw.data(), raw.size());
    CHECK(raw[0] != before);
    CHECK_EQ(raw[6], 4);
}

TEST(the_page_works_the_looper)
{
    Rig r;
    band::Pattern &p = r.store->pattern[0][0];
    p.insert(band::make_note(10, 100, 60, 90));
    CHECK(!r.ask(R"({"do":"quantise","track":0,"step":240})"));
    CHECK_EQ(p.at(0).at, 0);
    CHECK(!r.ask(R"({"do":"transpose","track":0,"by":-12})"));
    CHECK_EQ(p.at(0).a, 48);
    CHECK(r.ask(R"({"do":"transpose","track":0,"by":100})") != nullptr);
    CHECK(!r.ask(R"({"do":"twice","track":0})"));
    CHECK_EQ(p.count(), 2);
    CHECK(!r.ask(R"({"do":"length","track":0,"bars":4})"));
    CHECK(!r.ask(R"({"do":"copy","track":0,"from":0,"to":2,"bars":2})"));
    CHECK_EQ(p.count(), 4);
    CHECK(!r.ask(R"({"do":"undo"})"));
    CHECK_EQ(p.count(), 2);
    CHECK(!r.ask(R"({"do":"redo"})"));
    CHECK(r.ask(R"({"do":"redo"})") != nullptr);
    // Of the whole song, and only on what the page has seen
    const char *const stale = r.ask(R"({"do":"undo"})", static_cast<int>(r.l.past_changes() + 1));
    CHECK(stale && strstr(stale, "changed meanwhile"));
    CHECK_EQ(p.count(), 4);
    CHECK(!r.ask(R"({"do":"play","track":0})"));
    r.run_clock(r.now + 1000);
    r.until(r.now + 50000);
    CHECK_EQ(r.l.part(0).sounding(), 1);
    CHECK(!r.ask(R"({"do":"take","track":0,"on":true})"));
    CHECK(r.l.taken(0));
    CHECK_EQ(r.l.part(0).sounding(), 0);
    CHECK(!r.ask(R"({"do":"take","track":0,"on":false})"));
    CHECK(!r.ask(R"({"do":"solo","track":1,"on":true})"));
    CHECK(r.l.soloed(1) && !r.l.muted(1));
    CHECK(!r.ask(R"({"do":"stop","track":0})"));
    CHECK(r.l.part(0).changes());
    CHECK(!r.ask(R"({"do":"cut","track":0})"));
    CHECK(!r.l.part(0).playing());
    CHECK(!r.ask(R"({"do":"record","track":1,"on":true})"));
    CHECK(r.l.recording(1));
    CHECK(!r.ask(R"({"do":"record","track":1,"on":true})"));  // pressed twice, before the page knew
    CHECK(r.l.recording(1));
    CHECK(!r.ask(R"({"do":"record","track":1,"on":false})"));
    CHECK(!r.l.recording(1));
    CHECK(!r.ask(R"({"do":"clear","track":0})"));
    CHECK(p.empty());
}

TEST(nonsense_about_loops_is_refused)
{
    Rig r;
    r.store->pattern[0][0].insert(band::make_note(0, 100, 60, 90));
    const std::string before = r.state();
    for (const char *bad : {
             "", "[]", "7", "{}", R"({"do":7})", R"({"do":"dance","track":0})", R"({"do":"play"})", R"({"do":"play","track":12})",
             R"({"do":"play","track":-1})", R"({"do":"play","track":0.5})", R"({"do":"play","track":"0"})", R"({"do":"play","track":0,"slot":16})",
             R"({"do":"play","track":0,"slot":"x"})", R"({"do":"mute","track":0})", R"({"do":"record","track":0})", R"({"do":"undo","past":"0"})", R"({"do":"redo","past":null})", R"({"do":"mute","track":0,"on":1})",
             R"({"do":"quantise","track":0,"step":0})", R"({"do":"quantise","track":0,"step":1e300})", R"({"do":"length","track":0,"bars":65})",
             R"({"do":"length","track":0,"bars":0})", R"({"do":"copy","track":0,"from":0,"to":0,"bars":1})", R"({"do":"copy","track":0,"from":0,"to":63,"bars":64})",
             R"({"do":"transpose","track":0,"by":1000})", R"({"do":"sound","track":0,"voices":99,"early":0})", R"({"do":"sound","track":0,"voices":0,"early":501})",
             R"({"do":"options","leadIn":0})", R"({"do":"options","leadIn":5})", R"({"do":"options","leadIn":2.5})", R"({"do":"options","firstKey":true,"newBars":65})", R"({"do":"options","stay":"yes"})",
             R"({"do":"options","metronome":1})", R"({"do":"options","metronome":"on"})", R"({"do":"record","track":0,"on":true,"lead":1})", R"({"do":"retry"})", R"({"do":"retry","track":12})"}) {
        CHECK(r.ask(bad) != nullptr);
        CHECK(r.state() == before);
    }
    // A past that is no number is nonsense, also where its value would be that of the board
    for (const char *bad : {R"({"do":"undo","past":"0"})", R"({"do":"redo","past":null})", R"({"do":"undo","past":[0]})"}) {
        const char *const said = r.ask(bad);
        CHECK(said && strstr(said, "makes no sense"));
    }
}

TEST(the_page_moves_and_edits_bars)
{
    Rig r;
    band::Pattern &p = r.store->pattern[0][0], &q = r.store->pattern[1][0];
    p.set_bars(2);
    p.insert(band::make_note(10, 100, 60, 90));
    p.insert(band::make_note(3840 + 10, 100, 61, 90));
    const auto to = [&](int track) { return std::string(R"(,"toChanged":)") + std::to_string(r.l.changed(track, 0)) + "}"; };
    CHECK(!r.ask(R"({"do":"moveBars","track":0,"from":1,"bars":1,"toTrack":1,"to":0,"copy":false)" + to(1)));
    CHECK(p.count() == 1 && q.count() == 1 && q.at(0).at == 10 && q.at(0).a == 61);
    Looper::Step step;
    CHECK(r.l.next_undo(step) && step.what == Looper::What::Move);
    CHECK(r.state().find(R"("what":"move")") != std::string::npos);
    CHECK(!r.ask(R"({"do":"moveBars","track":0,"from":0,"bars":1,"toTrack":0,"to":3,"copy":true)" + to(0)));
    CHECK(p.count() == 2 && p.bars() == 4 && p.at(1).at == 3 * 3840 + 10);
    CHECK(!r.ask(R"({"do":"quantiseBars","track":0,"from":3,"bars":1,"step":240,"strength":100})"));
    CHECK_EQ(p.at(1).at, 3 * 3840);
    const int before = r.l.undos();
    CHECK(!r.ask(R"({"do":"nudgeBars","track":0,"from":3,"bars":1,"by":-10})"));
    CHECK(!r.ask(R"({"do":"nudgeBars","track":0,"from":3,"bars":1,"by":-10,"more":true})"));
    CHECK_EQ(p.at(1).at, 3 * 3840 - 20);
    CHECK_EQ(r.l.undos(), before + 1);  // a run of them is one step
    CHECK(r.state().find(R"("what":"nudge")") != std::string::npos);
    const int undos = r.l.undos();
    CHECK(!r.ask(R"({"do":"sizeBars","track":1,"from":0,"was":1,"bars":3,"period":1})"));
    CHECK(q.bars() == 3 && q.count() == 3);
    CHECK_EQ(r.l.undos(), undos + 1);
    // Where it goes has changed meanwhile, or records
    const char *const stale = r.ask(R"({"do":"moveBars","track":0,"from":0,"bars":1,"toTrack":1,"to":0,"copy":false,"toChanged":0})");
    CHECK(stale && strstr(stale, "changed meanwhile"));
    CHECK(!r.ask(R"({"do":"record","track":1,"on":true})"));
    const char *const records = r.ask(R"({"do":"moveBars","track":0,"from":0,"bars":1,"toTrack":1,"to":0,"copy":false)" + to(1));
    CHECK(records && strstr(records, "records"));
    const char *const self = r.ask(R"({"do":"nudgeBars","track":1,"from":0,"bars":1,"by":5})");
    CHECK(self && strstr(self, "records"));
    CHECK(p.count() == 2 && q.count() == 3);
}

TEST(nonsense_about_bars_is_refused)
{
    Rig r;
    band::Pattern &p = r.store->pattern[0][0];
    p.set_bars(2);
    p.insert(band::make_note(10, 100, 60, 90));
    p.insert(band::make_note(3850, 100, 62, 90));
    const std::string before = r.state();
    const std::string to = R"(,"toChanged":)" + std::to_string(r.l.changed(1, 0)) + "}";
    for (const std::string &bad : std::vector<std::string>{
             R"({"do":"moveBars","track":0,"from":0,"bars":1,"toTrack":1,"to":0})" , R"({"do":"moveBars","track":0,"from":0,"bars":1,"toTrack":1,"to":0,"copy":false})",
             R"({"do":"moveBars","track":0,"from":0,"bars":1,"toTrack":1,"to":0,"copy":false,"toChanged":"0"})",
             R"({"do":"moveBars","track":0,"from":0,"bars":1,"toTrack":12,"to":0,"copy":false)" + to, R"({"do":"moveBars","track":0,"from":0,"bars":1,"toTrack":-1,"to":0,"copy":false)" + to,
             R"({"do":"moveBars","track":0,"from":0,"bars":1,"toTrack":1,"to":64,"copy":false)" + to, R"({"do":"moveBars","track":0,"from":0,"bars":2,"toTrack":1,"to":63,"copy":false)" + to,
             R"({"do":"moveBars","track":0,"from":1,"bars":2,"toTrack":1,"to":0,"copy":false)" + to, R"({"do":"moveBars","track":0,"from":-1,"bars":1,"toTrack":1,"to":0,"copy":false)" + to,
             R"({"do":"moveBars","track":0,"from":0,"bars":0,"toTrack":1,"to":0,"copy":false)" + to, R"({"do":"moveBars","track":0,"from":0,"bars":1,"toTrack":1,"to":0,"copy":1)" + to,
             R"({"do":"moveBars","track":0,"from":0,"bars":1,"toTrack":1,"toSlot":16,"to":0,"copy":false)" + to, R"({"do":"moveBars","track":0,"from":0.5,"bars":1,"toTrack":1,"to":0,"copy":false)" + to,
             R"({"do":"quantiseBars","track":0,"from":0,"bars":1,"step":100,"strength":100})", R"({"do":"quantiseBars","track":0,"from":0,"bars":1,"step":240,"strength":0})",
             R"({"do":"quantiseBars","track":0,"from":0,"bars":1,"step":240,"strength":101})", R"({"do":"quantiseBars","track":0,"from":0,"bars":1,"step":240})",
             R"({"do":"quantiseBars","track":0,"from":0,"bars":3,"step":240,"strength":100})", R"({"do":"nudgeBars","track":0,"from":0,"bars":1,"by":960})",
             R"({"do":"nudgeBars","track":0,"from":0,"bars":1,"by":-960})", R"({"do":"nudgeBars","track":0,"from":0,"bars":1})", R"({"do":"nudgeBars","track":0,"from":2,"bars":1,"by":1})",
             R"({"do":"sizeBars","track":0,"from":0,"was":1,"bars":3})", R"({"do":"sizeBars","track":0,"from":0,"was":1,"bars":3,"period":2})",
             R"({"do":"sizeBars","track":0,"from":0,"was":3,"bars":1,"period":1})", R"({"do":"sizeBars","track":0,"from":1,"was":1,"bars":64,"period":1})",
             R"({"do":"sizeBars","track":0,"from":0,"was":1,"bars":0,"period":1})", R"({"do":"sizeBars","track":0,"from":0,"bars":2,"period":1})"}) {
        CHECK(r.ask(bad) != nullptr);
        CHECK(r.state() == before);
    }
}

TEST(events_from_the_page)
{
    Rig r;
    const Event a = band::make_note(0, 100, 60, 90), b = band::make_note(480, 100, 62, 90), late = band::make_note(3840, 100, 62, 90);
    const band::Pattern &p = r.l.pattern(5, 1);
    CHECK(!give(r.l, edits(5, 1, {{false, true, {}, a}})));
    CHECK(!give(r.l, edits(5, 1, {{true, true, a, b}})));
    CHECK_EQ(p.count(), 1);
    CHECK(same(p.at(0), b));
    const char *const stale = give(r.l, edits(5, 1, {{true, false, a, {}}}));  // somebody was faster
    CHECK(stale && strstr(stale, "changed meanwhile"));
    CHECK(give(r.l, edits(5, 1, {{false, true, {}, late}})) != nullptr);
    // Told apart from what the looper itself refuses, so that each check here is seen to work
    const auto nonsense = [&](const char *words) { return words && strstr(words, "makes no sense"); };
    std::vector<uint8_t> two = edits(5, 1, {{false, true, {}, a}, {false, true, {}, a}});
    CHECK(nonsense(loop_json::edit(r.l, two.data(), two.size() - 17)));  // says two, and brings one
    CHECK(nonsense(give(r.l, edits(12, 1, {{false, true, {}, a}}))));
    CHECK(nonsense(give(r.l, edits(5, 1, std::vector<band::Edit>(257, {false, true, {}, a})))));
    CHECK_EQ(p.count(), 1);
    std::vector<uint8_t> raw = edits(5, 1, {{false, true, {}, a}});
    raw.pop_back();
    CHECK(give(r.l, raw) != nullptr);
    CHECK(loop_json::edit(r.l, raw.data(), 0) != nullptr);
    raw = edits(12, 1, {{false, true, {}, a}});
    CHECK(give(r.l, raw) != nullptr);
    raw = edits(5, 16, {{false, true, {}, a}});
    CHECK(give(r.l, raw) != nullptr);
    raw = edits(5, 1, {{false, true, {}, a}});
    raw[2] = 2;
    CHECK(give(r.l, raw) != nullptr);
    raw[2] = 1;
    raw[loop_json::kEditHead] = 4;
    CHECK(give(r.l, raw) != nullptr);
    CHECK(give(r.l, edits(5, 1, std::vector<band::Edit>(257, {false, true, {}, a}))) != nullptr);
    CHECK_EQ(p.count(), 1);
    CHECK(!give(r.l, edits(5, 1, std::vector<band::Edit>(256, {false, true, {}, a}))));
    CHECK_EQ(p.count(), 257);
    // Any bytes at all
    test::Random random(3);
    for (int i = 0; i < 100000; i++) {
        raw = edits(static_cast<int>(random.below(3)), 0, {{random.below(2) != 0, true, a, b}, {random.below(2) != 0, true, b, a}});
        for (uint32_t k = random.below(4); k; k--) raw[random.below(static_cast<uint32_t>(raw.size()))] = random.byte();
        give(r.l, raw);
    }
    for (int t = 0; t < 3; t++) {
        for (int i = 0; i < r.l.pattern(t, 0).count(); i++) CHECK(is_good(r.l.pattern(t, 0).at(i)) && r.l.pattern(t, 0).at(i).at < 3840);
    }
}

// The page edits a pattern that is not open, and its next edit needs the number of that one
TEST(the_answer_has_the_number_of_the_pattern_it_names)
{
    Rig r;
    CHECK(!give(r.l, edits(5, 1, {{false, true, {}, band::make_note(0, 100, 60, 90)}})));
    CHECK(r.l.slot(5) == 0 && r.l.changed(5, 1) != r.l.changed(5, 0));
    const auto answer = [&](const char *text) {
        cJSON *const body = cJSON_Parse(text);
        const uint32_t n = loop_json::answer(r.l, body, 5);
        cJSON_Delete(body);
        return n;
    };
    CHECK_EQ(answer("{\"slot\":1}"), r.l.changed(5, 1));
    // Without one, or with one there can not be, it is the open pattern
    for (const char *const other : {"{}", "{\"slot\":0}", "{\"slot\":16}", "{\"slot\":-1}", "{\"slot\":\"1\"}", "{\"slot\":1e99}"}) CHECK_EQ(answer(other), r.l.changed(5, 0));
}

// Two pages are open. What one asks for was made on what it shows, and that may be old
TEST(a_change_is_for_the_loop_that_was_shown)
{
    Rig r;
    const Event a = band::make_note(0, 100, 60, 90), b = band::make_note(480, 100, 62, 90);
    const band::Pattern &p = r.l.pattern(0, 0);
    CHECK(!send(r.l, edits(0, 0, {{false, true, {}, a}}, 0)));
    const uint32_t shown = r.l.changed(0, 0);
    CHECK(!send(r.l, edits(0, 0, {{false, true, {}, b}}, shown)));
    const char *words = send(r.l, edits(0, 0, {{false, true, {}, b}}, shown));
    CHECK(words && strstr(words, "changed meanwhile"));
    CHECK_EQ(p.count(), 2);
    for (const char *what : {"undo", "redo", "clear", "quantise\",\"step\":\"7", "twice"}) {
        words = r.ask("{\"track\":0,\"do\":\"" + std::string(what) + "\"}", static_cast<int>(shown));
        CHECK(words && strstr(words, "changed meanwhile"));
    }
    CHECK(strstr(r.ask(R"({"do":"length","track":0,"bars":2})", 0), "changed meanwhile"));
    CHECK(strstr(r.ask(R"({"do":"transpose","track":0,"by":2})", 0), "changed meanwhile"));
    CHECK(strstr(r.ask(R"({"do":"copy","track":0,"from":0,"to":1,"bars":1})", 0), "changed meanwhile"));
    CHECK_EQ(p.count(), 2);
    CHECK_EQ(p.at(0).a, 60);
    CHECK_EQ(p.bars(), 1);
    // While it records it changes with every note, so no number is the right one for long
    CHECK(!r.ask(R"({"do":"play","track":0})"));
    r.run_clock(r.now + 1000);
    r.until(r.now + 50000);
    CHECK(!r.ask(R"({"do":"record","track":0,"on":true})"));
    CHECK(!r.ask(R"({"do":"undo"})"));
    CHECK_EQ(p.count(), 1);
    CHECK(r.l.recording(0));
    CHECK(!r.ask(R"({"do":"transpose","track":0,"by":2})", 0));  // undo is of the whole song, so it does not show this
}

// While one pattern records, a page that has seen an old state of another one must not write over it
TEST(only_the_pattern_of_a_take_takes_any_number)
{
    for (const bool song : {false, true}) {
        Rig r;
        const auto note = [](int key) { return band::make_note(0, 100, key, 90); };
        band::Song s;
        s.scenes = 1;
        s.scene[0][0] = 5;
        s.order[0] = {0, 8};
        s.entries = 1;
        const int into = song ? 5 : 0;
        for (const int slot : {into, 3}) CHECK(!send(r.l, edits(0, slot, {{false, true, {}, note(60)}}, r.l.changed(0, slot))));
        r.run_clock(r.now + 1000);
        if (song) r.l.play_song(&s, 0, r.now);  // it turns the open pattern, and the take goes into that
        else r.l.play(0, 0, r.now);
        r.until(r.now + 2500000);
        CHECK_EQ(r.l.slot(0), into);
        CHECK(!r.ask(R"({"do":"record","track":0,"on":true})"));
        r.until(r.now + 100000);
        CHECK(r.l.recording(0));
        const uint8_t key[3] = {0x90, 64, 90}, up[3] = {0x80, 64, 0};
        const uint32_t before = r.l.changed(0, into), old = r.l.changed(0, 3);
        r.l.key(0, key, r.now, r);
        r.until(r.now + 100000);
        r.l.key(0, up, r.now, r);
        r.until(r.now + 500000);
        CHECK_EQ(r.l.slot(0), into);
        CHECK(r.l.changed(0, into) != before);  // that is where it went
        CHECK_EQ(r.l.changed(0, 3), old);
        CHECK(!send(r.l, edits(0, 3, {{false, true, {}, note(62)}}, old)));  // another page
        const char *words = send(r.l, edits(0, 3, {{true, false, note(60), {}}}, old));
        CHECK(words && strstr(words, "changed meanwhile"));
        for (const char *what : {"clear", "twice", "quantise\",\"step\":\"7"}) {
            words = r.ask("{\"track\":0,\"slot\":3,\"do\":\"" + std::string(what) + "\"}", static_cast<int>(old));
            CHECK(words && strstr(words, "changed meanwhile"));
        }
        CHECK_EQ(r.l.pattern(0, 3).count(), 2);
        CHECK(!send(r.l, edits(0, into, {{false, true, {}, note(70)}}, before)));  // the take itself takes any
        r.l.stop_song(r.now);
    }
}

TEST(a_key_that_is_held_down_is_one_step_back)
{
    Rig r;
    const auto note = [](int key) { return band::make_note(0, 100, key, 90); };
    const band::Pattern &p = r.l.pattern(0, 0);
    CHECK(!give(r.l, edits(0, 0, {{false, true, {}, note(60)}})));
    CHECK(!give(r.l, edits(0, 0, {{true, true, note(60), note(61)}})));
    for (int key = 61; key < 90; key++) CHECK(!give(r.l, edits(0, 0, {{true, true, note(key), note(key + 1)}}, 0, true)));
    for (int i = 0; i < 20; i++) CHECK(!r.ask(R"({"do":"transpose","track":0,"by":1,"more":true})"));
    CHECK_EQ(p.at(0).a, 110);
    CHECK_EQ(r.l.undos(), 2);
    CHECK(!r.ask(R"({"do":"undo"})"));
    CHECK_EQ(p.at(0).a, 60);
    // Something else has happened since, so it is another step
    CHECK(!give(r.l, edits(0, 0, {{true, true, note(60), note(61)}}, 0, true)));
    CHECK_EQ(r.l.undos(), 2);
    CHECK(!r.ask(R"({"do":"twice","track":0})"));
    CHECK(!r.ask(R"({"do":"transpose","track":0,"by":1,"more":true})"));
    CHECK_EQ(r.l.undos(), 4);
    CHECK(!r.ask(R"({"do":"transpose","track":0,"by":1})"));
    CHECK_EQ(r.l.undos(), 5);
}

TEST(a_place_without_an_instrument_takes_no_room)
{
    Rig r;
    loop_json::View v;
    loop_json::look(r.l, r.now, v);
    for (int i = 1; i < band::kTracks; i++) v.track[i].there = false;
    v.kept = v.track[0].ready = false;
    Json j;
    j.obj();
    loop_json::state(j, "loops", v);
    j.end_obj();
    const std::string s = j.take();
    CHECK(s.find(R"("kept":false)") != std::string::npos);
    CHECK(s.find(R"("ready":false},null,null,null,null,null,null,null,null,null,null,null],"past":)") != std::string::npos);
}

TEST(the_page_hears_about_the_song)
{
    Rig r;
    loop_json::View v;
    loop_json::look(r.l, r.now, v);
    v.song.playing = true;
    v.song.changed = 9;
    v.song.scenes = 2;
    v.song.repeat = true;
    v.song.entries = 3;
    v.song.bars = 24;
    v.song.entry = 1;
    v.song.began = 7680;
    strcpy(v.song.title, "Jam \"live\"");
    v.song.opened = 4;
    v.song.sounds = 0x0805;  // the tracks whose instruments it keeps the sounds of
    v.song.missings = 2;
    strcpy(v.song.missing[0], "Pi\"ano");
    strcpy(v.song.missing[1], "SID");
    v.song.copies[0].id = 9;
    v.song.copies[0].dropped = true;
    v.song.copies[1].id = v.song.over = 7;
    strcpy(v.song.copies[1].name, "Jam");
    Json j;
    j.obj();
    loop_json::state(j, "loops", v);
    j.end_obj();
    CHECK(j.text().find(R"("song":{"title":"Jam \"live\"","entries":3,"bars":24,"playing":true,"entry":1,"began":7680,"changed":9,"scenes":2,"repeat":true,"name":"","opened":4,"unsaved":false,"sounds":3,"missing":["Pi\"ano","SID"],"keeps":true,"over":7,"copies":[{"id":9,"name":"","dropped":true},{"id":7,"name":"Jam","dropped":false}]}}})") != std::string::npos);
}

TEST(a_page_asks_to_hear_a_note)
{
    Rig r;
    uint8_t msg[3] = {};
    const auto hear = [&](const std::string &json) {
        cJSON *const body = cJSON_Parse(json.c_str());
        const char *const wrong = loop_json::hear(r.l, body, msg);
        cJSON_Delete(body);
        return wrong;
    };
    Looper::Settings s = r.l.settings(2);
    s.channel = 9;
    r.l.set(2, s, r.now, r);
    CHECK(!hear(R"({"do":"hear","track":2,"key":60,"velocity":100})"));
    CHECK(msg[0] == 0x99 && msg[1] == 60 && msg[2] == 100);
    CHECK_EQ(r.sent, 0);
    for (const char *const no : {R"({"key":60,"velocity":100})", R"({"track":12,"key":60,"velocity":100})", R"({"track":-1,"key":60,"velocity":100})",
             R"({"track":0,"velocity":100})", R"({"track":0,"key":128,"velocity":100})", R"({"track":0,"key":-1,"velocity":100})", R"({"track":0,"key":60.5,"velocity":100})",
             R"({"track":0,"key":60})", R"({"track":0,"key":60,"velocity":0})", R"({"track":0,"key":60,"velocity":128})", R"({"track":0,"key":"60","velocity":100})"}) {
        const char *const wrong = hear(no);
        CHECK(wrong && strstr(wrong, "no sense"));
    }
    r.l.start = Looper::Start::FirstKey;  // so that it waits and the clock still stands
    CHECK(!r.ask(R"({"do":"record","track":5,"on":true})"));  // any of them
    CHECK(!r.l.clock().running());
    CHECK(hear(R"({"track":0,"key":60,"velocity":100})") != nullptr);
    CHECK(!r.ask(R"({"do":"record","track":5,"on":false})"));
    r.run_clock(r.now + 1000);
    CHECK(hear(R"({"track":0,"key":60,"velocity":100})") != nullptr);
}
