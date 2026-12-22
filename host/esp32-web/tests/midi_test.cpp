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
#include <random>
#include <set>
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
int g_room = 0;  // the end of a note in a hurry is refused after so many, 0 for never
int g_refused = 0;
void (*g_meanwhile)() = nullptr;  // what another task does while the next message goes out
bool g_all_must = true;  // each message since fresh() that was no note goes out even if the line is busy

using List = std::vector<Sent>;

}  // namespace

// What midi.cpp talks to ------------------------------------------------------------

namespace app {
void changed() {}
}  // namespace app

namespace modlink {
bool midi(uint8_t status, uint8_t d1, uint8_t d2, int64_t, Hurry hurry)
{
    static int in_front = 0;
    in_front = hurry == Hurry::CanWait ? 0 : in_front + 1;
    if (g_room && in_front > g_room) {
        g_refused++;
        return false;
    }
    g_all_must = g_all_must && (status < 0xb0 || hurry == Hurry::Must);
    g_sent.push_back({status, d1, d2});
    g_locks_at_note = fake_locks;
    if (const auto meanwhile = g_meanwhile) {
        g_meanwhile = nullptr;
        meanwhile();
    }
    return true;
}
void panic() { g_panics++; }
}  // namespace modlink

namespace settings {
void (*g_in_get)() = nullptr;  // what another task does while the next setting is read
int get(Set id)
{
    if (const auto meanwhile = g_in_get) {
        g_in_get = nullptr;
        meanwhile();
    }
    return g_setting[static_cast<int>(id)];
}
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
    midi::shared(false);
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

TEST(a_pedal_can_let_go_of_more_than_the_line_takes)
{
    fresh();
    midi::shared(true);
    key(0xb0, 64, 127, midi::kBand);
    for (int n = 21; n < 109; n++) {
        key(0x90, n, 100, midi::kBand);
        key(0x80, n, 0, midi::kBand);
    }
    key(0x90, 60, 100);  // held here, so it goes on
    g_sent.clear();
    g_room = 80;
    g_refused = 0;
    key(0xb0, 64, 0, midi::kBand);
    g_room = 0;
    CHECK(g_refused > 0);
    CHECK_EQ(g_sent.size(), 87);
    CHECK(std::count(g_sent.begin(), g_sent.end(), Sent{0x80, 60, 0}) == 0);
    CHECK(g_sent.back() == (Sent{0x80, 108, 0}));
    midi::shared(false);
}

// How the module picks a voice, as in Synth::allocate() and around it
struct Voices {
    struct Voice {
        int key = -1, stamp = 0;
        bool gate = false, sustained = false;
    };
    std::vector<Voice> voice;
    std::vector<int> held;
    bool one_note, pedal = false;
    int stamp = 0;
    std::vector<int> started;  // also those it went back to
    Voices(int count, bool one) : voice(one ? 1 : count), one_note(one) {}

    int waiting() const
    {
        for (size_t i = held.size(); i > 0; i--) {
            if (std::none_of(voice.begin(), voice.end(), [&](const Voice &v) { return v.gate && !v.sustained && v.key == held[i - 1]; })) {
                return held[i - 1];
            }
        }
        return -1;
    }
    void stop(Voice &v)
    {
        const int next = one_note ? waiting() : -1;
        v = next < 0 ? Voice{v.key, ++stamp, false, false} : Voice{next, ++stamp, true, false};
        if (next >= 0) {
            started.push_back(next);
        }
    }
    void take(const Sent &s)
    {
        const auto same = std::find(held.begin(), held.end(), s.d1);
        if ((s.status & 0xf0) == 0xb0 && s.d1 == 64) {
            pedal = s.d2 >= 64;
            for (Voice &v : voice) {
                if (!pedal && v.sustained) {
                    stop(v);
                }
            }
        } else if ((s.status & 0xf0) == 0x90) {
            if (same != held.end()) {
                held.erase(same);
            }
            held.push_back(s.d1);
            const auto rank = [&](const Voice &v) { return v.key == s.d1 ? 4 : v.key < 0 ? 3 : !v.gate ? 2 : v.sustained; };
            Voice &v = *std::max_element(voice.begin(), voice.end(), [&](const Voice &a, const Voice &b) {
                return rank(a) != rank(b) ? rank(a) < rank(b) : a.stamp > b.stamp;
            });
            v = {s.d1, ++stamp, true, false};
            started.push_back(s.d1);
        } else if ((s.status & 0xf0) == 0x80) {
            if (same != held.end()) {
                held.erase(same);
            }
            for (Voice &v : voice) {
                if (v.gate && v.key == s.d1) {
                    pedal ? void(v.sustained = true) : stop(v);
                }
            }
        }
    }
    std::set<int> heard() const
    {
        std::set<int> keys;
        for (const Voice &v : voice) {
            if (v.gate) {
                keys.insert(v.key);
            }
        }
        return keys;
    }
};

// On Solo the module gets the pedal, in a band only notes. The same has to be heard.
TEST(a_pedal_gives_its_voices_to_held_keys)
{
    for (int kind = 0; kind < 4; kind++) {  // three voices, two, one, and a sound that plays one note
        for (const bool one_channel : {false, true}) {
            std::vector<std::set<int>> heard[2];
            for (const bool band : {false, true}) {
                fresh();
                midi::shared(band);
                const uint8_t notes = static_cast<uint8_t>(kind == 3 ? 1 : 3 - kind);
                midi::room(0, {static_cast<uint8_t>(one_channel ? 4 : 0), 0, 127, notes});
                midi::room(1, {4, 0, 127, 0});   // off
                midi::room(2, {5, 0, 127, 1});   // not its channel
                Voices voices(notes, kind == 3);
                std::mt19937 random(7);
                bool down[128] = {}, pedal = false;
                for (int i = 0; i < 4000; i++) {
                    g_sent.clear();
                    if (random() % 8 == 0) {
                        pedal = !pedal;
                        key(0xb3, 64, pedal ? 127 : 0);
                    } else {
                        const int n = 48 + static_cast<int>(random() % 9);
                        down[n] = !down[n];
                        key(down[n] ? 0x93 : 0x83, n, 100);
                    }
                    for (const Sent &s : g_sent) {
                        voices.take(s);
                    }
                    heard[band].push_back(voices.heard());
                    // It may go back to a key for a moment, but not to one that is up
                    CHECK(std::all_of(voices.started.begin(), voices.started.end(), [&](int n) { return down[n]; }));
                    voices.started.clear();
                }
                midi::release(midi::kKeyboard);
            }
            CHECK(heard[0] == heard[1]);
        }
    }
    midi::shared(false);
    midi::room(0, {});
    midi::room(1, {});
    midi::room(2, {});
}

TEST(a_part_takes_no_voice_of_another)
{
    fresh();
    midi::shared(true);
    midi::room(0, {4, 0, 127, 1});
    midi::room(1, {5, 0, 59, 1});
    midi::room(2, {5, 60, 127, 1});
    key(0xb4, 64, 127);
    for (const int n : {50, 70}) {
        key(0x94, n, 100);
        key(0x84, n, 0);
    }
    g_sent.clear();
    key(0x93, 40, 100);
    key(0x94, 80, 100);
    CHECK(g_sent == (List{{0x93, 40, 100}, {0x84, 70, 0}, {0x94, 80, 100}}));
    key(0xb4, 64, 0);
    CHECK(g_sent.back() == (Sent{0x84, 50, 0}));
    midi::release(midi::kKeyboard);
    midi::shared(false);
    midi::room(0, {});
    midi::room(1, {});
    midi::room(2, {});
}

TEST(a_pedal_is_up_after_the_radio_was_quiet)
{
    fresh();
    midi::shared(true);
    key(0xb0, 64, 127, midi::kBand);
    key(0x90, 60, 100, midi::kBand);
    key(0x80, 60, 0, midi::kBand);
    // Somebody here moves a wheel while the notes of the radio end
    g_meanwhile = [] { key(0xb0, 1, 50); };
    midi::band_quiet();
    CHECK(!g_meanwhile);
    key(0x90, 62, 100, midi::kBand);
    g_sent.clear();
    key(0x80, 62, 0, midi::kBand);
    CHECK(g_sent == (List{{0x80, 62, 0}}));
    midi::shared(false);
}

TEST(the_main_board_plays_beside_everybody)
{
    fresh();
    midi::shared(true);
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
    CHECK(g_sent == (List{{0x80, 64, 0}}));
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
    key(0x90, 62, 90, midi::kBand);
    key(0xb0, 1, 127, midi::kBand);
    CHECK(g_sent == (List{{0x90, 72, 90}, {0x80, 72, 0}, {0x90, 74, 90}, {0xb0, 1, 127}}));
    key(0x80, 62, 0, midi::kBand);
    // quiet() waits for its keys too
    fake_time += 5000000;
    CHECK(midi::quiet());
    key(0x90, 60, 90, midi::kBand);
    fake_time += 5000000;
    CHECK(!midi::quiet());
    key(0x80, 60, 0, midi::kBand);
}

TEST(the_keys_here_end_in_their_own_task_when_the_band_comes_or_goes)
{
    for (const bool band : {true, false}) {
        fresh();
        midi::shared(!band);
        midi::keyboard_round();
        key(0x90, 60, 100);
        key(0x90, 62, 100, midi::kBand);
        g_sent.clear();
        // The task of the radio does this, and the USB task may be playing the keys here
        midi::shared(band);
        CHECK(std::count(g_sent.begin(), g_sent.end(), Sent{0x80, 60, 0}) == 0);
        CHECK(std::count(g_sent.begin(), g_sent.end(), Sent{0x80, 62, 0}) == 1);
        g_sent.clear();
        midi::keyboard_round();
        CHECK(g_sent == (List{{0x80, 60, 0}}));
        key(0x90, 65, 100);
        g_sent.clear();
        midi::keyboard_round();  // once: a key pressed since then goes on
        key(0x80, 60, 0);
        CHECK(g_sent.empty());
        key(0x80, 65, 0);
        // Or with the next message of this keyboard, which comes first
        key(0x90, 61, 100);
        midi::shared(!band);
        g_sent.clear();
        key(0x90, 63, 100);
        CHECK(g_sent.size() >= 2 && g_sent[0] == (Sent{0x80, 61, 0}));
        midi::shared(false);
        midi::keyboard_round();
    }
}

TEST(a_pedal_holds_the_keys_of_its_own_keyboard)
{
    for (const int me : {midi::kKeyboard, midi::kBand}) {
        const int other = me == midi::kBand ? midi::kKeyboard : midi::kBand;
        fresh();
        midi::shared(true);
        key(0xb0, 64, 127, me);
        key(0x90, 60, 100, me);
        key(0x90, 64, 100, me);
        key(0x90, 62, 100, other);
        key(0x90, 64, 100, other);
        g_sent.clear();
        key(0x80, 60, 0, me);
        key(0x80, 64, 0, me);
        CHECK(g_sent.empty());
        key(0x80, 62, 0, other);
        key(0x80, 64, 0, other);
        CHECK(g_sent == (List{{0x80, 62, 0}}));  // 64 still rings for the one with the pedal
        g_sent.clear();
        key(0x90, 60, 80, me);  // once more while it rings
        key(0x80, 60, 0, me);
        CHECK(g_sent == (List{{0x90, 60, 80}}));
        g_sent.clear();
        key(0xb0, 64, 0, other);
        CHECK(g_sent.empty());
        key(0xb0, 64, 0, me);
        CHECK(g_sent == (List{{0x80, 64, 0}, {0x80, 60, 0}}));  // the newest note goes last
        // Notes off is for the own ones too
        key(0xb0, 64, 127, me);
        key(0x90, 60, 100, me);
        key(0x80, 60, 0, me);
        key(0x90, 61, 100, me);
        key(0x90, 62, 100, other);
        g_sent.clear();
        key(0xb0, 123, 0, me);
        CHECK(g_sent == (List{{0x80, 61, 0}, {0x80, 60, 0}}));
        // With one keyboard the module does it, as ever
        midi::shared(false);
        midi::keyboard_round();  // the USB task, woken for it
        g_sent.clear();
        key(0xb0, 64, 127);
        CHECK(g_sent == (List{{0xb0, 64, 127}}));
    }
}

TEST(letting_go_touches_only_the_own_side)
{
    for (const int me : {midi::kKeyboard, midi::kBand}) {
        const int other = me == midi::kBand ? midi::kKeyboard : midi::kBand;
        const auto rest = [&](int who) { who == midi::kBand ? midi::band_quiet() : midi::stalled(); };
        fresh();
        midi::shared(true);
        key(0xb0, 64, 127, me);
        key(0x90, 60, 100, me);
        key(0x80, 60, 0, me);  // it rings
        key(0x90, 67, 100, other);
        key(0xb0, 1, 30, other);
        key(0xe0, 0, 96, other);
        key(0xb0, 1, 100, me);  // the newest
        g_sent.clear();
        rest(other);
        CHECK(g_sent == (List{{0x80, 67, 0}, {0xe0, 0, 64}}));
        key(0xb0, 64, 0, me);
        CHECK(g_sent.back() == (Sent{0x80, 60, 0}));
        // What I moved last goes to where the other one has it, and that is his from then on
        key(0xb0, 1, 30, other);
        key(0xb0, 1, 100, me);
        g_sent.clear();
        rest(me);
        CHECK(g_sent == (List{{0xb0, 1, 30}}));
        g_sent.clear();
        rest(me);
        CHECK(g_sent.empty());
        rest(other);
        CHECK(g_sent == (List{{0xb0, 1, 0}}));
        // A knob of one is not taken for the one of the other
        g_sent.clear();
        key(0xd0, 90, 0, me);  // pressure is vibrato too
        key(0xb0, 1, 20, other);
        key(0xd0, 0, 0, me);
        CHECK(g_sent == (List{{0xb0, 1, 90}, {0xb0, 1, 20}, {0xb0, 1, 0}}));
    }
}

TEST(parts_on_channels_have_wheels_of_their_own)
{
    fresh();
    midi::shared(true);
    midi::parts(3, 3, 0);
    key(0xb0, 1, 100);
    key(0xb1, 1, 60, midi::kBand);
    g_sent.clear();
    midi::band_quiet();
    CHECK(g_sent == (List{{0xb1, 1, 0}}));
    key(0xb1, 1, 60, midi::kBand);
    g_sent.clear();
    midi::stalled();
    CHECK(g_sent == (List{{0xb0, 1, 0}}));
    midi::band_quiet();
    // The pedal too
    key(0xb0, 64, 127, midi::kBand);
    key(0x90, 60, 100, midi::kBand);
    key(0x91, 61, 100, midi::kBand);
    g_sent.clear();
    key(0x80, 60, 0, midi::kBand);
    key(0x81, 61, 0, midi::kBand);
    CHECK(g_sent == (List{{0x81, 61, 0}}));
    g_sent.clear();
    midi::parts(0, 0, 0);  // all hear all again, and so the pedal holds for all
    CHECK(g_sent.empty());
    key(0xb0, 1, 90, midi::kBand);
    g_sent.clear();
    midi::band_quiet();
    CHECK(g_sent == (List{{0x80, 60, 0}, {0xb0, 1, 0}}));
    // Each was the last to move one of two, and then all parts hear all: one of them counts
    midi::parts(3, 3, 0);
    key(0xb0, 1, 70);
    key(0xb1, 1, 70);
    g_sent.clear();
    key(0xb1, 1, 20, midi::kBand);  // his was on the other channel before
    CHECK(g_sent == (List{{0xb1, 1, 20}}));
    g_sent.clear();
    midi::parts(0, 0, 0);
    midi::band_quiet();
    CHECK(!g_sent.empty() && (g_sent.back() == (Sent{0xb1, 1, 70})));
    fresh();
    midi::shared(true);
    midi::parts(3, 3, 0);
    key(0xb0, 74, 70);
    key(0xb1, 74, 70);
    key(0xb1, 74, 20, midi::kBand);
    g_sent.clear();
    midi::parts(0, 0, 0);
    CHECK(g_sent == (List{{0xb1, 74, 70}}));
    // A slider on a channel that no part hears moves all of them
    mapping::Map maps[mapping::kMaxMaps];
    const int n = mapping::standard(maps);
    maps[0].number = 40;
    maps[0].channel = 10;
    midi::use(maps, n);
    midi::parts(3, 3, 0);
    key(0xb9, 40, 50);
    g_sent.clear();
    key(0xb9, 40, 60, midi::kBand);
    CHECK(g_sent == (List{{0xb0, 1, 60}, {0xb1, 1, 60}}));
    midi::parts(0, 0, 0);
}

TEST(leaving_gives_the_volume_back)
{
    for (const int me : {midi::kKeyboard, midi::kBand}) {
        const int other = me == midi::kBand ? midi::kKeyboard : midi::kBand;
        fresh();
        midi::shared(true);
        key(0x90, 60, 100, other);
        key(0xb0, 7, 20, me);
        g_sent.clear();
        midi::release(me);
        CHECK(g_sent.empty());  // nothing of the other one is cut off
        CHECK(midi::owes_volume());
        key(0x90, 62, 100, other);
        CHECK(g_sent == (List{{0xb0, 7, 127}, {0x90, 62, 100}}));
        CHECK(!midi::owes_volume());
        // The other one has moved it since
        key(0xb0, 7, 20, me);
        key(0xb0, 7, 90, other);
        g_sent.clear();
        midi::release(me);
        CHECK(!midi::owes_volume());  // that would end a demo
        key(0x90, 64, 100, other);
        CHECK(g_sent == (List{{0x90, 64, 100}}));
        // Softer than it was: at once
        key(0xb0, 7, 110, me);
        g_sent.clear();
        midi::release(me);
        CHECK(g_sent == (List{{0xb0, 7, 90}}));
        // A moment of silence leaves it alone
        key(0xb0, 7, 10, me);
        g_sent.clear();
        me == midi::kBand ? midi::band_quiet() : midi::stalled();
        CHECK(g_sent.empty() && !midi::owes_volume());
    }
    // Back to one keyboard
    fresh();
    midi::shared(true);
    key(0xb0, 7, 0, midi::kBand);
    g_sent.clear();
    midi::shared(false);
    key(0x90, 60, 100);
    CHECK(g_sent == (List{{0xb0, 7, 127}, {0x90, 60, 100}}));
}

TEST(a_knob_of_either_keyboard_is_learned)
{
    for (const int who : {midi::kKeyboard, midi::kBand}) {
        const int other = who == midi::kBand ? midi::kKeyboard : midi::kBand;
        fresh();
        midi::shared(true);
        const int before = count();
        CHECK(ok("{\"do\":\"learn\",\"target\":\"resonance\"}", 1));
        key(0xb0, 33, 10, who);
        CHECK(!learning());
        CHECK_EQ(count(), before);  // in place of the standard one
        CHECK(state().find("\"problem\":\"\"") != std::string::npos);
        key(0x90, 60, 100, other);
        key(0x80, 60, 0, other);
        g_sent.clear();
        key(0xb0, 33, 100, other);
        CHECK(g_sent == (List{{0xb0, 71, 100}}));
        CHECK(ok("{\"do\":\"remove\"," + at(before - 1)));
        g_sent.clear();
        key(0xb0, 33, 50, who);
        key(0xb0, 33, 50, other);
        CHECK(g_sent.empty());
    }
    // The radio going quiet for good is no reason to stop
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}", 1));
    midi::release(midi::kBand);
    CHECK(learning());
    midi::release(midi::kKeyboard);
    CHECK(!learning());
    CHECK(ok("{\"do\":\"learn\",\"target\":\"volume\"}"));  // by a page that gave no number
    midi::release(midi::kBand);
    CHECK(learning());
    midi::release(midi::kKeyboard);
    CHECK(!learning());
}

// Two people do anything at all. Every note sounds as long as one of them holds it, with a key or
// with the pedal, and whatever the module has one of is where who moved it last has it.
TEST(two_people_at_one_unit)
{
    fresh();
    midi::shared(true);
    const int who[2] = {midi::kKeyboard, midi::kBand};
    std::mt19937 random(5);
    bool down[2][128] = {}, rings[2][128] = {}, pedal[2] = {}, sounds[128] = {};
    int wheel[2] = {}, bend[2] = {64, 64}, has_wheel = 0, has_bend = 64, wheel_by = 0, bend_by = 0;
    size_t seen = 0;
    g_sent.clear();
    for (int i = 0; i < 60000; i++) {
        const int p = random() % 2, n = 50 + random() % 12;
        const int other = 1 - p;
        switch (random() % 12) {
        case 0:
            pedal[p] = !pedal[p];
            key(0xb0, 64, pedal[p] ? 127 : 0, who[p]);
            for (bool &r : rings[p]) {
                r = r && pedal[p];
            }
            break;
        case 1:
            wheel[p] = random() % 128;
            wheel_by = p;
            key(0xb0 | random() % 3, 1, wheel[p], who[p]);  // all parts hear every channel
            break;
        case 2:
            bend[p] = random() % 128;
            bend_by = p;
            key(0xe0 | random() % 3, 0, bend[p], who[p]);
            break;
        case 3:
            if (random() % 4 == 0) {
                if (random() % 2) {
                    midi::release(who[p]);
                } else {
                    p ? midi::band_quiet() : midi::stalled();
                }
                std::fill_n(down[p], 128, false);
                std::fill_n(rings[p], 128, false);
                pedal[p] = false;
                wheel[p] = 0;
                bend[p] = 64;
                wheel_by = wheel_by == p ? other : wheel_by;
                bend_by = bend_by == p ? other : bend_by;
            }
            break;
        default:
            down[p][n] = !down[p][n];
            key(down[p][n] ? 0x90 : 0x80, n, 100, who[p]);
            rings[p][n] = !down[p][n] && pedal[p];
            break;
        }
        for (; seen < g_sent.size(); seen++) {
            const Sent &s = g_sent[seen];
            if (s.status == 0x90 || s.status == 0x80) {
                sounds[s.d1] = s.status == 0x90;
            } else if ((s.status & 0xf0) == 0xe0) {
                has_bend = s.d2;
            } else {
                CHECK((s.status & 0xf0) == 0xb0 && s.d1 == 1);
                has_wheel = s.d2;
            }
        }
        bool right = has_wheel == wheel[wheel_by] && has_bend == bend[bend_by];
        for (int k = 0; k < 128; k++) {
            right = right && sounds[k] == (down[0][k] || down[1][k] || rings[0][k] || rings[1][k]);
        }
        if (!CHECK(right)) {
            break;
        }
    }
    midi::release(midi::kKeyboard);
    midi::shared(false);
    fake_time += 2000000;
    CHECK(midi::resting());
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

TEST(sound_off_forgets_only_the_keys_of_the_keyboard_it_came_from)
{
    const uint8_t band = midi::kBand, here = midi::kKeyboard;
    for (const bool two : {true, false}) {
        for (const uint8_t off : {120, 123}) {
            if (off == 123 && two) {
                continue;  // in the band 123 ends the notes of that keyboard, see untied_controllers_stay_here
            }
            fresh();
            midi::shared(two);
            midi::keyboard_round();
            key(0x90, 60, 100, band);
            key(0x90, 62, 100, here);
            key(0xb0, off, 0, here);  // from the USB task: the keys of the radio's task stay
            g_sent.clear();
            key(0x80, 62, 0, here);
            CHECK(g_sent.empty());  // forgotten
            key(0x80, 60, 0, band);
            CHECK(g_sent == (List{{0x80, 60, 0}}));
            // And the other way round
            key(0x90, 64, 100, band);
            key(0x90, 65, 100, here);
            key(0xb0, off, 0, band);
            g_sent.clear();
            key(0x80, 64, 0, band);
            CHECK(g_sent.empty());
            key(0x80, 65, 0, here);
            CHECK(g_sent == (List{{0x80, 65, 0}}));
            midi::shared(false);
            midi::keyboard_round();
        }
    }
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

// Stop all sound can come from any task: a button of either keyboard, a page or the main board.
// The module is silent at once, and each task forgets its own keys in its next round
TEST(stop_all_sound_leaves_each_task_its_own_keys)
{
    fresh();
    midi::shared(true);
    key(0x90, 60, 100);
    key(0x90, 64, 100, midi::kBand);
    key(0x90, 67, 100, 1);
    g_sent.clear();
    midi::panic();
    CHECK_EQ(g_panics, 1);
    CHECK(g_sent.empty());  // no ends one by one
    fake_time += 5000000;
    CHECK(midi::quiet());  // the keys are held no longer, though no task has had its round yet
    g_sent.clear();
    key(0x80, 60, 0);
    key(0x80, 64, 0, midi::kBand);
    key(0x80, 67, 0, 1);
    CHECK(g_sent.empty());
    // A key that begins in its task while another task stops all sound may reach the module
    // after the PANIC, so it ends at once
    for (const int who : {midi::kKeyboard, midi::kBand, 1}) {
        g_meanwhile = [] { midi::panic(); };
        key(0x90, 62, 100, who);
        CHECK(g_sent.size() >= 2 && g_sent[0] == (Sent{0x90, 62, 100}) && g_sent[1] == (Sent{0x80, 62, 0}));
        g_sent.clear();
        key(0x80, 62, 0, who);
        CHECK(g_sent.empty());
        // and after that everything plays as before, and is not ended at once
        key(0x90, 65, 100, who);
        CHECK(g_sent == (List{{0x90, 65, 100}}));
        key(0x80, 65, 0, who);
        CHECK(g_sent == (List{{0x90, 65, 100}, {0x80, 65, 0}}));
        g_sent.clear();
    }
    // A player who goes after it has nothing left to end either
    key(0x90, 60, 100);
    key(0x90, 64, 100, midi::kBand);
    key(0x90, 67, 100, 1);
    midi::panic();
    g_sent.clear();
    midi::stalled();
    midi::band_quiet();
    midi::release(1);
    for (const Sent &m : g_sent) {
        CHECK((m.status & 0xf0) != 0x80 && (m.status & 0xf0) != 0x90);
    }
    midi::shared(false);
}

// Stop all sound from another task after the round of the key's own task, but before the key
// begins: the note that goes out after the PANIC ends at once (the review of d14251f).
// The keyboards only. A page's key takes its count from what pages_round() returns, and the old
// code read g_panics on the line after that call: nothing of ours runs between the two reads, so
// no hook can put a PANIC there, and a test would need a second thread and luck. Only a hook
// inside pages_round() could, and the firmware gets none for a test (docs/plan.md)
TEST(stop_all_sound_between_the_round_and_the_key)
{
    for (const int who : {midi::kKeyboard, midi::kBand}) {
        fresh();
        midi::shared(true);
        key(0x90, 60, 100, who);  // its round is done
        g_sent.clear();
        settings::g_in_get = [] { midi::panic(); };  // fires on MidiChannel, the first settings::get after the round
        key(0x90, 62, 100, who);
        CHECK(!settings::g_in_get);
        const auto on = std::find(g_sent.begin(), g_sent.end(), Sent{0x90, 62, 100});
        CHECK(on != g_sent.end() && std::find(on, g_sent.end(), Sent{0x80, 62, 0}) != g_sent.end());
        g_sent.clear();
        key(0x80, 62, 0, who);
        CHECK(g_sent.empty());  // ended already
        key(0x90, 64, 100, who);
        CHECK(g_sent == (List{{0x90, 64, 100}}));  // and everything plays as before
        key(0x80, 64, 0, who);
        CHECK(g_sent == (List{{0x90, 64, 100}, {0x80, 64, 0}}));
        midi::shared(false);
    }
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
