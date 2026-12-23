/*
 * player_test.cpp
 * Description: PC tests for player.cpp: which tune comes next, and what the module is told
 * Status: complete for shuffle, and for tunes that can not be played
 * Required: tests/stub, tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "player.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "app.h"
#include "freertos/task.h"
#include "lengths.h"
#include "library.h"
#include "link.h"
#include "mutes.h"
#include "qsid_protocol.h"
#include "settings.h"
#include "sound.h"
#include "test.h"

int64_t fake_time = 1000000;
int fake_locks = 0;
int fake_held = 0;
void (*fake_task)(void *) = nullptr;
int fake_notes = 0;
uint32_t fake_sleep = 0;
bool fake_timeout = false;

size_t fake_strlcpy(char *to, const char *from, size_t size)
{
    snprintf(to, size, "%s", from);
    return strlen(from);
}

namespace {
std::vector<library::Tune> g_list;
std::map<Set, int> g_setting;
bool g_sounds = false;  // the module plays a tune
uint32_t g_ms = 0;      // and has for so long
uint32_t g_answers = 0;
int g_starts = 0;
bool g_unreadable = false;  // the storage
int g_rounds = 0;       // of the task, until it is stopped

int place(uint32_t id)
{
    for (size_t i = 0; i < g_list.size(); i++) {
        if (g_list[i].id == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}
}  // namespace

namespace app {
void changed() {}
}  // namespace app
namespace settings {
int get(Set id) { return g_setting[id]; }
}  // namespace settings
namespace sound {
void stop_demo() {}
}  // namespace sound
namespace lengths {
Length of(uint32_t, int) { return {}; }
}  // namespace lengths
namespace mutes {
void tune(uint32_t, uint32_t) {}
void song(uint16_t) {}
bool tick()
{
    if (--g_rounds <= 0) {
        throw Waits();
    }
    return true;
}
}  // namespace mutes

namespace library {
int count() { return static_cast<int>(g_list.size()); }
int index_of(uint32_t id) { return place(id); }
bool at(int i, Tune &t)
{
    if (i < 0 || i >= count()) {
        return false;
    }
    t = g_list[i];
    return true;
}
bool get(uint32_t id, Tune &t) { return at(place(id), t); }
size_t load(uint32_t id, uint8_t *to, size_t)
{
    memset(to, 0, 200);
    return place(id) < 0 || g_unreadable ? 0 : 200;
}
}  // namespace library

namespace modlink {
int command(uint8_t type, const void *, size_t)
{
    if (type == qsid::CMD_PLAY) {
        g_sounds = true;
        g_ms = 0;
        g_starts++;
    } else if (type == qsid::CMD_STOP || type == qsid::CMD_TUNE_BEGIN) {
        g_sounds = false;
    }
    return kOk;
}
void poll_now() {}
Module module()
{
    Module m = {};
    m.connected = true;
    m.max_tune = 65662;
    return m;
}
Status status()
{
    Status s = {};
    s.state = g_sounds;
    s.ms = g_ms;
    s.serial = ++g_answers;
    return s;
}
const char *result_text(int) { return "refused"; }
}  // namespace modlink

namespace {

void run(int rounds = 8)
{
    g_rounds = rounds;
    try {
        fake_task(nullptr);
    } catch (const Waits &) {
    }
}

void tunes(int n)
{
    if (!fake_task) {
        player::start();
    }
    g_list.clear();
    player::send(player::Cmd::Demo);  // so that no tune is chosen
    player::send(player::Cmd::Stop);
    run();
    for (int i = 0; i < n; i++) {
        library::Tune t = {};
        static uint32_t id = 1;
        t.id = id++;
        t.size = 200;
        t.songs = t.first = 1;
        g_list.push_back(t);
    }
    g_setting = {{Set::AutoNext, 1}, {Set::SongLength, 180}};
    g_starts = 0;
}

void play(int i)
{
    player::send(player::Cmd::Play, g_list[i].id);
    run();
}

int now()
{
    uint32_t id;
    uint16_t song;
    player::chosen(id, song);
    return place(id);
}

// The time of each tune runs out until the module is silent. Which ones came
std::vector<int> to_the_end()
{
    std::vector<int> came;
    for (int i = 0; g_sounds && i < 50; i++) {
        const int starts = g_starts;
        g_ms = 181000;
        run();
        if (g_starts != starts) {
            came.push_back(now());
        }
    }
    std::sort(came.begin(), came.end());
    return came;
}

}  // namespace

// First, while nothing else was played yet
TEST(shuffle_with_one_tune)
{
    tunes(1);
    g_setting[Set::Shuffle] = 1;
    play(0);
    CHECK_EQ(to_the_end().size(), 0);  // once is enough
    CHECK(!g_sounds);
    g_setting[Set::Repeat] = 1;
    play(0);
    g_ms = 181000;
    run();
    CHECK_EQ(g_starts, 3);
    CHECK(g_sounds);
}

TEST(the_list_plays_to_its_end_in_order)
{
    tunes(3);
    play(0);
    CHECK((to_the_end() == std::vector<int>{1, 2}));
    CHECK(!g_sounds);
}

TEST(shuffle_plays_all_the_others_once)
{
    // Two tunes chosen by hand, one after the other, say nothing about what shuffle has played
    tunes(5);
    g_setting[Set::Shuffle] = 1;
    play(0);
    play(1);
    CHECK((to_the_end() == std::vector<int>{0, 2, 3, 4}));
    // Switched on after some came in order
    tunes(4);
    play(0);
    g_ms = 181000;
    run();
    CHECK_EQ(now(), 1);
    g_setting[Set::Shuffle] = 1;
    CHECK((to_the_end() == std::vector<int>{0, 2, 3}));
}

TEST(shuffle_with_repeat_leaves_nobody_out)
{
    // The tune that ends a round may come in the next one too, only not twice in a row
    int again = 0;
    for (int i = 0; i < 20; i++) {
        tunes(5);
        g_setting[Set::Shuffle] = g_setting[Set::Repeat] = 1;
        play(0);
        int before = 0, last = 0;
        for (int k = 1; k <= 8; k++) {
            g_ms = 181000;
            run();
            CHECK(now() != before);
            before = now();
            last = k == 4 ? before : last;
            again += k > 4 && before == last;
        }
    }
    CHECK(again > 0);
}

TEST(a_tune_that_can_not_be_played_leaves_nothing_sounding)
{
    // The page says stopped then, so the tune before it must not play on
    tunes(2);
    play(0);
    CHECK(g_sounds);
    player::send(player::Cmd::Play, 999999);  // deleted from another page
    run();
    CHECK(!g_sounds);
    g_list[1].size = 65663;  // more than the module takes
    play(0);
    play(1);
    CHECK(!g_sounds);
    play(0);
    CHECK(g_sounds);
    g_list[1].size = 200;
    g_unreadable = true;
    play(1);
    CHECK(!g_sounds);
    g_unreadable = false;
}
