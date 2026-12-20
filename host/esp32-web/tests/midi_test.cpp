/*
 * midi_test.cpp
 * Description: PC tests for midi.cpp: held keys, pages, what reaches the module, and requests
 * Status: complete
 * Required: tests/stub, tests/test.h and tests/main.cpp from the top of the repo, cJSON
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "midi.h"

#include <stdlib.h>

#include <algorithm>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "app.h"
#include "cJSON.h"
#include "link.h"
#include "player.h"
#include "settings.h"
#include "sound.h"
#include "test.h"

int64_t fake_time = 0;
int fake_locks = 0;
int fake_held = 0;

// Memory asked for while a lock is held, which the keyboard would have to wait for
static int g_allocated_under_lock = 0;
__attribute__((noinline)) void *operator new(size_t size)
{
    g_allocated_under_lock += fake_held > 0;
    void *p = malloc(size ? size : 1);
    return p ? p : throw std::bad_alloc();
}
__attribute__((noinline)) void operator delete(void *p) noexcept { free(p); }
__attribute__((noinline)) void operator delete(void *p, size_t) noexcept { free(p); }

namespace {

struct Sent {
    int status, d1, d2;
    bool operator==(const Sent &o) const { return status == o.status && d1 == o.d1 && d2 == o.d2; }
};
std::vector<Sent> g_sent;
std::vector<player::Cmd> g_commands;
int g_setting[kSettingCount];
int g_lifted_volume = 0;
int g_panics = 0;
int g_locks_at_note = -1;
bool g_all_must = true;  // each message since fresh() that was no note goes out even if the line is busy

using List = std::vector<Sent>;

}  // namespace

// What midi.cpp talks to ------------------------------------------------------------

namespace app {
void changed() {}
}  // namespace app

namespace modlink {
void midi(uint8_t status, uint8_t d1, uint8_t d2, int64_t, Hurry hurry)
{
    g_all_must = g_all_must && (status < 0xb0 || hurry == Hurry::Must);
    g_sent.push_back({status, d1, d2});
    g_locks_at_note = fake_locks;
}
void panic() { g_panics++; }
}  // namespace modlink

namespace settings {
int get(Set id) { return g_setting[static_cast<int>(id)]; }
bool set(Set id, int value)
{
    if (id == Set::Transpose && (value < -36 || value > 36)) {
        return false;
    }
    g_setting[static_cast<int>(id)] = value;
    return true;
}
void lift_volume(int by) { g_lifted_volume = by; }
}  // namespace settings

namespace sound {
void wake() {}
void refer(mapping::Map &, bool) {}
void lifted(int) {}
bool key_waits(uint8_t, uint8_t, uint8_t) { return false; }
void stop_demo() {}
void demo_volume(int, modlink::Hurry) {}
void control_step(int, int) {}
void control_preset(int, int) {}
void control_program(int, int) {}
}  // namespace sound

namespace player {
bool send(Cmd cmd, uint32_t, uint16_t)
{
    g_commands.push_back(cmd);
    return true;
}
}  // namespace player

namespace {

void key(int status, int d1, int d2, int who = midi::kKeyboard)
{
    const uint8_t m[3] = {static_cast<uint8_t>(status), static_cast<uint8_t>(d1), static_cast<uint8_t>(d2)};
    midi::input(who, m, 3, fake_time);
}

void fresh()
{
    for (int &v : g_setting) {
        v = 0;
    }
    midi::start();
    key(0x80, 0, 0);  // the channel of the test before may have been another one
    midi::release(midi::kKeyboard);  // forgets where its controls were
    midi::panic();
    g_sent.clear();
    g_commands.clear();
    g_panics = 0;
}

const char *request(const std::string &json, int page = midi::kNobody)
{
    const std::unique_ptr<cJSON, void (*)(cJSON *)> body(cJSON_Parse(json.c_str()), cJSON_Delete);
    static std::string answer;
    if (!body) {
        return "no JSON";
    }
    const char *problem = midi::action(body.get(), page);
    answer = problem ? problem : "";
    return answer.c_str();
}

bool ok(const std::string &json, int page = midi::kNobody) { return *request(json, page) == 0; }

std::string at(int index)
{
    return "\"index\":" + std::to_string(index) + ",\"serial\":" + std::to_string(midi::serial()) + "}";
}

int count()
{
    mapping::Map maps[mapping::kMaxMaps];
    return midi::snapshot(maps);
}

std::string state()
{
    Json j;
    j.obj();
    midi::to_json(j, "midi");
    j.end_obj();
    return j.take();
}

bool learning() { return state().find("\"learning\":{") != std::string::npos; }

}  // namespace

TEST(a_key_takes_no_lock)
{
    fresh();
    fake_locks = 0;
    key(0x90, 60, 100);
    CHECK(g_sent == (List{{0x90, 60, 100}}));
    CHECK_EQ(fake_locks, 0);
    // The end of a note looks for pressure that has to go, but only once the note is out
    g_locks_at_note = -1;
    key(0x80, 60, 0);
    CHECK_EQ(g_sent.size(), 2);
    CHECK_EQ(g_locks_at_note, 0);
}

TEST(pedal_ends_when_the_channel_changes)
{
    fresh();
    key(0xb0, 64, 127);
    key(0x90, 50, 90);
    settings::set(Set::MidiChannel, 2);
    g_sent.clear();
    key(0xb0, 64, 0);
    CHECK(g_sent == (List{{0x80, 50, 0}, {0xb0, 64, 0}}));
    g_sent.clear();
    key(0x90, 60, 100);  // channel 1 is no longer heard
    key(0x80, 60, 0);
    key(0x91, 61, 100);
    CHECK(g_sent == (List{{0x91, 61, 100}}));
}

TEST(a_removed_keyboard_leaves_nothing_on)
{
    fresh();
    key(0xe0, 0, 127);
    key(0xb0, 1, 127);
    key(0x90, 60, 100);
    key(0xb0, 64, 127);
    g_sent.clear();
    midi::release(midi::kKeyboard);
    CHECK(g_sent == (List{{0x80, 60, 0}, {0xb0, 1, 0}, {0xe0, 0, 64}, {0xb0, 64, 0}}));
    g_sent.clear();
    midi::release(midi::kKeyboard);
    CHECK(g_sent.empty());
    key(0xd0, 100, 0);  // pressure gives vibrato in the standard profile
    g_sent.clear();
    midi::release(midi::kKeyboard);
    CHECK(g_sent == (List{{0xb0, 1, 0}}));
}

TEST(two_keys_on_one_note)
{
    fresh();
    key(0x90, 60, 100);
    settings::set(Set::Transpose, 12);
    key(0x90, 48, 100);  // sounds as 60 too
    g_sent.clear();
    key(0x80, 48, 0);
    CHECK(g_sent.empty());
    key(0x80, 60, 0);
    CHECK(g_sent == (List{{0x80, 60, 0}}));
}

TEST(the_end_matches_after_a_transpose)
{
    fresh();
    key(0x90, 60, 100);
    settings::set(Set::Transpose, 5);
    key(0x90, 60, 0);
    CHECK(g_sent == (List{{0x90, 60, 100}, {0x80, 60, 0}}));
    g_sent.clear();
    settings::set(Set::Transpose, 36);
    key(0x90, 120, 100);  // above the top
    key(0x80, 120, 0);
    CHECK(g_sent.empty());
}

TEST(pedal_let_go_while_learning)
{
    fresh();
    key(0xb0, 64, 127);
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}"));
    g_sent.clear();
    key(0xb0, 64, 0);
    CHECK(g_sent == (List{{0xb0, 64, 0}}));
    CHECK(state().find("\"learning\":{") != std::string::npos);
}

TEST(a_full_list_says_so)
{
    fresh();
    for (int i = count(); i < mapping::kMaxMaps; i++) {
        CHECK(ok("{\"do\":\"add\",\"map\":{\"source\":\"key\",\"number\":" + std::to_string(i) + ",\"target\":\"stop\"}}"));
    }
    CHECK(ok("{\"do\":\"learn\",\"target\":\"panic\"}"));
    key(0xb0, 100, 127);
    CHECK_EQ(count(), mapping::kMaxMaps);
    CHECK(state().find("There is room for 64 controls") != std::string::npos);
    CHECK(state().find("\"learning\":null") != std::string::npos);
    CHECK(!ok("{\"do\":\"add\",\"map\":{\"source\":\"key\",\"number\":1,\"target\":\"panic\"}}"));
}

TEST(closing_one_page_leaves_the_other)
{
    fresh();
    key(0x90, 60, 100, 1);
    key(0x90, 64, 100, 1);
    key(0x90, 64, 100, 2);
    key(0x90, 67, 100, 2);
    g_sent.clear();
    midi::release(1);
    CHECK(g_sent == (List{{0x80, 60, 0}}));  // 64 is still held on the other page
    g_sent.clear();
    midi::release(2);
    CHECK(g_sent == (List{{0x80, 64, 0}, {0x80, 67, 0}}));
    g_sent.clear();
    key(0x80, 64, 0, 1);  // nothing held, nothing sent
    key(0xb0, 64, 127, 1);
    key(0x90, 64, 100, midi::kBand + 1);
    CHECK(g_sent.empty());
}

TEST(the_main_board_plays_beside_everybody)
{
    fresh();
    key(0x90, 60, 100);
    key(0x90, 60, 90, midi::kBand);
    key(0x90, 64, 90, midi::kBand);
    key(0x90, 67, 100, 1);
    key(0xb0, 64, 127, midi::kBand);
    CHECK(!midi::quiet());
    // A key counts for who pressed it
    g_sent.clear();
    key(0x80, 60, 0);
    CHECK(g_sent.empty());
    key(0x90, 60, 100);
    // The radio is quiet: what came from there ends, pedal and all, and nothing else does
    g_sent.clear();
    midi::band_quiet();
    CHECK(g_sent == (List{{0x80, 64, 0}, {0xb0, 64, 0}}));
    g_sent.clear();
    key(0x80, 64, 0, midi::kBand);  // its end comes late
    CHECK(g_sent.empty());
    key(0x80, 60, 0);
    key(0x80, 67, 0, 1);
    CHECK(g_sent == (List{{0x80, 60, 0}, {0x80, 67, 0}}));
    // Transposed like the keyboard here, and its knobs reach what they are tied to
    settings::set(Set::Transpose, 12);
    g_sent.clear();
    key(0x90, 60, 90, midi::kBand);
    key(0x80, 60, 0, midi::kBand);
    key(0xb0, 1, 127, midi::kBand);
    CHECK(g_sent == (List{{0x90, 72, 90}, {0x80, 72, 0}, {0xb0, 1, 127}}));
    // quiet() waits for its keys too
    fake_time += 5000000;
    CHECK(midi::quiet());
    key(0x90, 60, 90, midi::kBand);
    fake_time += 5000000;
    CHECK(!midi::quiet());
    key(0x80, 60, 0, midi::kBand);
}

TEST(who_has_played)
{
    fresh();
    const midi::Played before = midi::played();
    fake_time += 1000;
    key(0x90, 60, 100);
    key(0x90, 60, 0);
    fake_time += 1000;
    key(0x90, 60, 100, 3);
    fake_time += 1000;
    key(0x90, 62, 100, midi::kBand);
    const midi::Played p = midi::played();
    CHECK_EQ(static_cast<uint16_t>(p.notes - before.notes), 3);
    CHECK(p.keyboard == fake_time - 2000 && p.page == fake_time - 1000 && p.band == fake_time);
    midi::Event e[32];
    size_t n;
    while ((n = midi::drain(e, 32)) == 32) {
    }
    CHECK(n >= 4 && e[n - 1].source == 2 && e[n - 2].source == 1 && e[n - 3].source == 0);
}

TEST(a_tied_pad_is_not_played)
{
    fresh();
    key(0x99, 36, 100);  // held while it gets its job
    CHECK(ok("{\"do\":\"add\",\"map\":{\"source\":\"key\",\"number\":36,\"channel\":10,\"target\":\"play\"}}"));
    g_sent.clear();
    key(0x89, 36, 0);
    CHECK(g_sent == (List{{0x89, 36, 0}}));
    g_sent.clear();
    key(0x99, 36, 100);
    key(0x89, 36, 0);
    CHECK(g_sent.empty());
    CHECK(g_commands == (std::vector<player::Cmd>{player::Cmd::PlayPause}));
}

TEST(untied_controllers_stay_here)
{
    fresh();
    key(0xb0, 20, 64);
    key(0xc0, 3, 0);
    key(0xf8, 0, 0);
    CHECK(g_sent.empty());
    key(0x90, 60, 100);
    key(0xb0, 123, 0);
    key(0x80, 60, 0);  // ended by the line before
    CHECK(g_sent == (List{{0x90, 60, 100}, {0xb0, 123, 0}}));
}

TEST(panic_from_a_button)
{
    fresh();
    CHECK(ok("{\"do\":\"add\",\"map\":{\"source\":\"controller\",\"number\":30,\"target\":\"panic\"}}"));
    key(0x90, 60, 100);
    key(0xb0, 1, 90);
    g_sent.clear();
    key(0xb0, 30, 127);
    CHECK_EQ(g_panics, 1);
    key(0x80, 60, 0);
    CHECK(g_sent.empty());  // the module puts its controllers back by itself
    key(0xb0, 7, 20);
    g_sent.clear();
    key(0xb0, 30, 0);
    key(0xb0, 30, 127);
    CHECK(g_sent == (List{{0xb0, 7, 20}}));  // but its volume to full
}

TEST(unplugged_at_zero_is_not_silent_for_ever)
{
    const List none, back = {{0xb0, 7, 127}, {0x90, 62, 100}};
    for (const int who : {1, midi::kKeyboard}) {  // a page, or another keyboard
        fresh();
        key(0x90, 60, 100);
        key(0x90, 64, 100, 1);
        key(0xb0, 7, 0);
        g_sent.clear();
        midi::stalled();
        CHECK(g_sent == (List{{0x80, 60, 0}}));  // a moment without messages changes nothing
        g_sent.clear();
        g_all_must = true;
        midi::release(midi::kKeyboard);
        CHECK(g_sent == (List{{0xb0, 120, 0}}));  // whatever rings ends first
        midi::release(midi::kKeyboard);
        key(0x80, 64, 0, 1);
        g_sent.clear();
        key(0x90, 62, 100, who);
        CHECK(g_sent == back);
        CHECK(g_all_must);
        g_sent.clear();
        fake_locks = 0;
        key(0x90, 65, 100, who);
        CHECK(g_sent == (List{{0x90, 65, 100}}));
        CHECK_EQ(fake_locks, 0);
    }
    // At normal volume nothing is cut off
    fresh();
    key(0x90, 64, 100, 1);
    g_sent.clear();
    midi::release(midi::kKeyboard);
    CHECK(g_sent == none);
}

TEST(stop_all_sound_brings_the_volume_back)
{
    const auto stop = [](const List &want) {
        g_sent.clear();
        g_all_must = true;
        CHECK(ok("{\"do\":\"panic\"}"));
        if (!CHECK(g_sent == want && g_all_must)) {
            for (const Sent &s : g_sent) printf("    %02x %d %d\n", s.status, s.d1, s.d2);
        }
    };
    const List full;  // the module goes there by itself
    fresh();
    key(0xb0, 7, 0);
    stop({{0xb0, 7, 0}});  // the knob still stands at 0
    settings::set(Set::MidiChannel, 2);
    stop(full);  // and here nobody listens to it
    settings::set(Set::MidiChannel, 0);
    stop({{0xb0, 7, 0}});
    midi::release(midi::kKeyboard);
    stop(full);
    g_sent.clear();
    key(0x90, 60, 100);
    CHECK(g_sent == (List{{0x90, 60, 100}}));  // it is back already

    // Two knobs: the newest that still has its map
    const int at_knob = count();
    CHECK(ok("{\"do\":\"add\",\"map\":{\"source\":\"controller\",\"number\":30,\"target\":\"keyvolume\"}}"));
    key(0xb0, 7, 40);
    key(0xb0, 30, 0);
    stop({{0xb0, 7, 0}});
    CHECK(ok("{\"do\":\"remove\"," + at(at_knob)));
    stop({{0xb0, 7, 40}});
    key(0xb0, 7, 30);
    stop({{0xb0, 7, 30}});
    mapping::Map maps[mapping::kMaxMaps];
    const int n = midi::snapshot(maps);
    const int slider = static_cast<int>(std::find_if(maps, maps + n, [](const mapping::Map &m) { return m.target == mapping::Target::KeyVolume; }) - maps);
    CHECK(ok("{\"do\":\"remove\"," + at(slider)));
    stop(full);

    // It only counts where it reaches a part
    fresh();
    midi::parts(3, 1, 0);  // two parts, the one on channel 2 is off
    key(0xb1, 7, 0);
    stop(full);
    midi::parts(0, 0, 0);
}

TEST(learning_ends_by_itself)
{
    fresh();
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}"));
    fake_time += 59000000;
    midi::tick();
    CHECK(state().find("\"learning\":{") != std::string::npos);
    fake_time += 2000000;
    midi::tick();
    CHECK(state().find("\"learning\":null") != std::string::npos);
}

TEST(learning_ends_with_the_keyboard)
{
    fresh();
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}", 2));
    midi::release(midi::kKeyboard);
    CHECK(!learning());
    const int before = count();
    g_sent.clear();
    key(0x90, 60, 100);
    key(0x80, 60, 0);
    CHECK(g_sent == (List{{0x90, 60, 100}, {0x80, 60, 0}}));
    CHECK_EQ(count(), before);
}

TEST(learning_goes_on_after_a_stall)
{
    fresh();
    key(0x90, 60, 100);
    key(0xb0, 64, 127);
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}", 1));
    g_sent.clear();
    midi::stalled();
    CHECK(g_sent == (List{{0x80, 60, 0}, {0xb0, 64, 0}}));
    CHECK(learning());
    key(0xb0, 30, 100);
    CHECK(!learning());
    mapping::Map maps[mapping::kMaxMaps];
    CHECK_EQ(maps[midi::snapshot(maps) - 1].number, 30);
}

TEST(learning_ends_with_the_page_that_asked)
{
    fresh();
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}", 2));
    midi::release(1);
    CHECK(learning());
    midi::release(2);
    CHECK(!learning());
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}"));  // it did not say which page
    midi::release(5);
    CHECK(!learning());
}

TEST(a_late_cancel_leaves_the_next_learner_alone)
{
    fresh();
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}", 2));
    CHECK(ok("{\"do\":\"learn\",\"target\":\"resonance\"}", 3));
    CHECK(ok("{\"do\":\"cancel\"}", 2));
    CHECK(learning());
    CHECK(ok("{\"do\":\"cancel\"}", 3));
    CHECK(!learning());
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}", 2));
    CHECK(ok("{\"do\":\"cancel\"}"));  // no page given, as from a script
    CHECK(!learning());
}

TEST(a_page_that_lost_its_connection_for_a_moment_can_cancel)
{
    fresh();
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}"));  // its connection was down, so nobody knew it
    CHECK(ok("{\"do\":\"cancel\"}", 2));                        // it is back
    CHECK(!learning());
}

TEST(learning_goes_on_after_a_change_of_channel)
{
    fresh();
    settings::set(Set::MidiChannel, 2);  // the first message after this lets go of all keys
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}", 1));
    key(0xb1, 30, 100);
    mapping::Map maps[mapping::kMaxMaps];
    const int n = midi::snapshot(maps);
    CHECK(maps[n - 1].number == 30 && maps[n - 1].target == mapping::Target::Volume);
}

TEST(the_page_never_holds_up_a_knob)
{
    fresh();
    CHECK(ok("{\"do\":\"learn\",\"target\":\"field\",\"name\":\"velocity_brightness\"}"));
    g_allocated_under_lock = 0;
    CHECK(learning());
    CHECK(state().find("velocity_brightness") != std::string::npos);
    CHECK_EQ(g_allocated_under_lock, 0);
}

TEST(quiet_waits_for_the_player)
{
    fresh();
    key(0x90, 60, 100);
    fake_time += 5000000;
    CHECK(!midi::quiet());
    key(0x80, 60, 0);
    CHECK(!midi::quiet());
    fake_time += 1500000;
    CHECK(midi::quiet());
}

TEST(requests_with_nonsense)
{
    fresh();
    const int before = count();
    for (const char *bad : {"{}", "{\"do\":1}", "{\"do\":\"learn\"}", "{\"do\":\"learn\",\"target\":\"nothing\"}",
                            "{\"do\":\"learn\",\"target\":\"field\",\"name\":\"nothing\"}",
                            "{\"do\":\"learn\",\"target\":\"field\",\"name\":7}", "{\"do\":\"add\"}",
                            "{\"do\":\"add\",\"map\":[]}", "{\"do\":\"edit\"}", "{\"do\":\"remove\",\"index\":0}",
                            "{\"do\":\"only\",\"index\":0,\"serial\":-1}",
                            "{\"do\":\"add\",\"map\":{\"source\":\"bend\",\"target\":\"panic\"}}"}) {
        if (!CHECK(!ok(bad))) printf("    %s\n", bad);
    }
    for (int index : {-1, before, 1000000}) {
        CHECK(!ok("{\"do\":\"remove\"," + at(index)));
        CHECK(!ok("{\"do\":\"only\"," + at(index)));
    }
    CHECK_EQ(count(), before);
    CHECK(ok("{\"do\":\"remove\"," + at(0)));
    CHECK_EQ(count(), before - 1);
}

TEST(only_this_one)
{
    fresh();
    for (const char *target : {"volume", "chip", "curve"}) {
        CHECK(ok(std::string("{\"do\":\"add\",\"map\":{\"source\":\"controller\",\"number\":30,\"target\":\"") + target + "\"}}"));
    }
    const int before = count();
    CHECK(ok("{\"do\":\"only\"," + at(before - 2)));
    mapping::Map maps[mapping::kMaxMaps];
    CHECK_EQ(midi::snapshot(maps), before - 2);
    CHECK(maps[before - 3].target == mapping::Target::Chip);
}
