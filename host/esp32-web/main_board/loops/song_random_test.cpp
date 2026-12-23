/*
 * song_random_test.cpp
 * Description: PC tests of the looper and its song with anything at any time: edits of the song,
 *              undo and redo, takes, keys, other patterns, starts and stops. Always the same seeds
 * Status: complete, every test has planted bugs in run.py
 * Required: song_edit.h, song_json.h, cJSON, tests/test.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "song_edit.h"
#include "song_json.h"
#include "test.h"

namespace {

using band::Looper;
using band::Pattern;
using band::Song;

constexpr int kUsed = 3, kOpen = 4;  // tracks and patterns that take part
constexpr int64_t kBar = 3840;

std::string n(int v) { return std::to_string(v); }

struct Rig : Looper::Host, Looper::Keeper {
    std::unique_ptr<band::LoopStore> store{new band::LoopStore};
    Looper l{*store};
    std::unique_ptr<song_json::Room> room{new song_json::Room};
    song_json::Songs songs{*room};
    band::Beat beat = {};
    uint64_t now = 1000000;
    int down[kUsed][128] = {};
    int ends_alone = 0;
    long notes = 0;

    Rig()
    {
        l.set_keeper(this);
        beat.tempo = 12000;
        beat.beats_in_bar = 4;
        l.beat(beat, now, *this);
    }
    void send(int track, const uint8_t msg[3], uint64_t) override
    {
        int &d = down[track][msg[1]];
        if ((msg[0] & 0xf0) == 0x90 && msg[2]) {
            notes++;
            d++;
        } else if (msg[0] < 0xa0) {
            ends_alone += d == 0;
            d -= d > 0;
        }
    }
    void run_clock(uint64_t beat_0) override
    {
        beat.running = true;
        beat.clock = beat_0;
        l.beat(beat, now, *this);
    }
    void halt()
    {
        beat.running = false;
        l.beat(beat, now, *this);
    }
    size_t keep(uint8_t *out, size_t size) override { return songs.keep(out, size); }
    void restore(const uint8_t *in, size_t size, Looper::What what, uint64_t at) override
    {
        if (what >= Looper::What::Cell) songs.restore(in, size, l, at);
    }
    const char *ask(const std::string &request)
    {
        cJSON *const body = cJSON_Parse(request.c_str());
        cJSON_AddNumberToObject(body, "changed", songs.changed());
        const char *const wrong = songs.edit(body, l, now);
        cJSON_Delete(body);
        return wrong;
    }
    std::string song() const
    {
        Json j;
        song_edit::json(j, room->song, 0);
        return j.take();
    }
    // The song and all patterns: what undo has to bring back
    std::string all() const
    {
        std::string s = song();
        for (int t = 0; t < kUsed; t++) {
            s += l.muted(t) ? " muted" : " heard";
            for (int slot = 0; slot < band::kSlots; slot++) {
                const Pattern &p = l.pattern(t, slot);
                if (p.count() == 0) continue;
                s += "\n" + n(t) + "/" + n(slot) + " " + n(p.bars()) + " bars:";
                for (int i = 0; i < p.count(); i++) {
                    const band::Event &e = p.at(i);
                    s += " " + n(static_cast<int>(e.at)) + "+" + n(static_cast<int>(e.length)) + ":" + n(e.a) + "," + n(e.b);
                }
            }
        }
        return s;
    }
};

// Which pattern a track plays while that entry does, -1 for silence, -9 if nothing says so
int wanted(const Song &s, int entry, int track)
{
    for (int i = entry; i >= 0; i--) {
        const uint8_t cell = s.scene[s.order[i].scene][track];
        if (cell != band::kGoesOn) return cell == band::kNothing ? -1 : cell;
    }
    return -9;
}

struct Totals {
    long edits = 0, steps = 0, notes = 0, looked = 0, inside = 0;
};

// takes: also what does not belong to the song. Without them each track plays what the song says
bool one_run(uint32_t seed, bool takes, Totals &sum)
{
    test::Random random(seed * 7919u + 13);
    const auto R = [&](int k) { return static_cast<int>(random.below(static_cast<uint32_t>(k))); };
    std::unique_ptr<Rig> held(new Rig);
    Rig &r = *held;
    Looper &l = r.l;
    Song &s = r.room->song;
    const auto good = [&](bool is, const std::string &what) {
        if (!is) printf("    seed %u%s: %s\n", static_cast<unsigned>(seed), takes ? " with takes" : "", what.c_str());
        return CHECK(is);
    };
    for (int t = 0; t < kUsed; t++) {
        for (int slot = 0; slot < kOpen; slot++) {
            Pattern &p = r.store->pattern[t][slot];
            p.set_bars(1 + R(3));
            for (int i = 0, count = R(8); i < count; i++) {
                p.insert(band::make_note(static_cast<uint32_t>(R(p.bars() * kBar)), static_cast<uint32_t>(50 + R(6000)), 40 + slot * 10 + i, 90));
            }
        }
        Looper::Settings set;
        set.early = R(3) ? 0 : R(200000) - 100000;
        set.lead = R(2) ? R(80000) : 0;
        l.set(t, set, r.now, r);
    }
    s.scenes = static_cast<uint8_t>(1 + R(4));
    s.entries = static_cast<uint8_t>(1 + R(5));
    s.repeat = R(2);
    for (int i = 0; i < s.scenes; i++) {
        for (int t = 0; t < kUsed; t++) {
            const int x = R(7);
            s.scene[i][t] = x < kOpen ? static_cast<uint8_t>(x) : x == kOpen ? band::kNothing : band::kGoesOn;
        }
    }
    for (int i = 0; i < s.entries; i++) s.order[i] = {static_cast<uint8_t>(R(s.scenes)), static_cast<uint8_t>(1 + R(4))};
    song_edit::number(s, r.room->ids);

    const std::string first = r.all();
    uint64_t settled = 0;  // from then on each track has to play what the song says
    bool down[kUsed] = {}, ok = true;
    const auto go = [&](uint64_t us) {
        for (const uint64_t to = r.now + us; r.now < to; r.now += 3000) {
            l.tick(r.now, r);
            if (takes || !ok || !l.song() || !r.beat.running || r.now <= settled) continue;
            const Looper::Place p = l.song_place(r.now);
            const int64_t in = (l.clock().ticks_at(r.now) - p.began) % kBar;
            if (p.entry < 0 || in < 1000 || in > 2800) continue;  // near a bar line it may be early or late
            for (int t = 0; t < kUsed; t++) {
                const int want = wanted(s, p.entry, t);
                if (want == -9) continue;
                sum.looked++;
                ok = ok && good(l.part(t).pattern() == (want < 0 ? nullptr : &r.store->pattern[t][want]),
                                "track " + n(t) + " in entry " + n(p.entry) + " should play " + n(want));
            }
        }
    };
    for (int act = 0, acts = 40 + R(30); act < acts && ok && l.undos() < 90; act++) {
        go(static_cast<uint64_t>(R(4) ? R(900000) : R(5000000)));
        if (!l.song() && s.entries && R(3)) {
            const int entry = R(s.entries), bar = R(s.order[entry].bars);
            sum.inside += bar > 0;
            l.play_song(&s, entry, r.now, bar);
            settled = r.now + 2100000;
        }
        if (!r.beat.running) {
            r.run_clock(r.now + static_cast<uint64_t>(R(200000)));
            settled = r.now + 2100000;
        }
        const Looper::Place before = l.song_place(r.now);
        const int scene = s.scenes ? R(s.scenes) : 0, other = s.entries ? R(s.entries) : 0, t = R(kUsed);
        const int entry = before.entry >= 0 && R(2) ? before.entry : other, bars = 1 + R(4);
        const std::string at = ",\"entry\":" + n(entry), of = ",\"scene\":" + n(scene);
        std::string request;
        const int what = R(takes ? 32 : 16);
        switch (what) {
        case 0: case 1: request = "setCell\"" + of + ",\"track\":" + n(t) + ",\"play\":" + n(R(6) - 2); break;
        case 2: request = "addScene\""; break;
        case 3: request = "copyScene\"" + of; break;
        case 4: request = "deleteScene\",\"scene\":" + n(before.entry >= 0 && R(2) ? s.order[before.entry].scene : scene); break;
        case 5: case 6: request = "addEntry\"" + of + ",\"bars\":" + n(bars) + ",\"at\":" + n(R(s.entries + 1)); break;
        case 7: request = "copyEntry\"" + at; break;
        case 8: request = "deleteEntry\"" + at; break;
        case 9: request = "moveEntry\"" + at + ",\"to\":" + n(other); break;
        case 10: case 11: request = "setEntry\"" + at + ",\"bars\":" + n(bars) + (R(2) ? of : ""); break;
        case 12: request = std::string("repeatSong\",\"on\":") + (s.repeat ? "false" : "true"); break;
        case 13: case 14: l.undo(r.now, r); break;
        case 15: l.redo(r.now, r); break;
        case 16: case 17: l.record(t, r.now, r, R(2)); break;
        case 18: case 19: case 20: case 21:
            for (int k = R(6); k >= 0; k--) {
                const uint8_t msg[3] = {static_cast<uint8_t>(down[t] ? 0x80 : 0x90), static_cast<uint8_t>(100 + t), static_cast<uint8_t>(down[t] ? 0 : 99)};
                l.key(t, msg, r.now, r);
                down[t] = !down[t];
                go(static_cast<uint64_t>(R(400000)));
            }
            break;
        case 22: l.retry(t, r.now, r); break;
        case 23: case 24: {
            const bool records = l.recording(t);
            ok = ok && good(l.choose(t, R(kOpen), r.now) != records, "another pattern in the middle of a take");
            break;
        }
        case 25: {
            band::Edit e{};
            e.puts = true;
            e.in = band::make_note(static_cast<uint32_t>(R(3000)), 300, 90 + R(5), 80);
            l.edit(t, l.slot(t), &e, 1);
            break;
        }
        case 26: l.mute(t, !l.muted(t), r.now, r); break;
        case 27: l.transpose(t, R(kOpen), 1); break;
        case 28: l.play(t, R(kOpen), r.now); break;
        case 29: l.stop(t, r.now); break;
        case 30:
            if (R(3)) {
                l.clear(t, R(kOpen), r.now, r);
            } else {
                r.halt();
            }
            break;
        default: l.take_over(t, R(2), r.now, r); break;
        }
        if (!request.empty()) {
            const int undos = l.undos();
            const std::string was = r.song();
            const char *const wrong = r.ask("{\"do\":\"" + request + "}");
            sum.edits++;
            ok = ok && good(!wrong || !s.scenes || !s.entries, request + " is refused");
            const int more = l.undos() - undos;  // two entries that say the same can change places
            ok = ok && good(more == 1 || (more == 0 && r.song() == was), request + " is not one step");
        }
        if (!request.empty() || (what >= 13 && what <= 15)) settled = std::max(settled, r.now + 2300000);
        ok = ok && good(s.entries == 0 || band::is_good(s), "the song is broken");
    }
    for (int t = 0; t < kUsed; t++) {
        if (l.recording(t)) l.record(t, r.now, r);  // that ends it
    }
    go(8100000);
    // All of it back and again, half of the time while it plays
    const std::string end = r.all();
    const int steps = l.undos();
    const bool plays = R(2);
    int back = 0;
    settled = UINT64_MAX;
    while (back < 100 && l.undo(r.now, r)) {
        back++;
        if (plays && R(3) == 0) go(static_cast<uint64_t>(R(700000)));
    }
    ok = good(back == steps && l.undos() == 0, n(back) + " of " + n(steps) + " steps went back") && ok;
    std::string is = r.all();
    ok = good(is == first, "undo of all steps gives\n" + is + "\nand not\n" + first) && ok;
    while (back > 0 && l.redo(r.now, r)) {
        back--;
        if (plays && R(3) == 0) go(static_cast<uint64_t>(R(700000)));
    }
    is = r.all();
    ok = good(back == 0 && is == end, "redo of all steps gives\n" + is + "\nand not\n" + end) && ok;
    l.stop_song(r.now);
    for (int t = 0; t < kUsed; t++) l.stop(t, r.now);
    go(20000000);
    for (const auto &track : r.down) {
        ok = good(std::all_of(std::begin(track), std::end(track), [](int d) { return d == 0; }), "a note hangs") && ok;
    }
    ok = good(r.ends_alone == 0, "a note ends that did not begin") && ok;
    sum.steps += steps;
    sum.notes += r.notes;
    return ok;
}

}  // namespace

TEST(anything_at_any_time_in_a_song_that_plays)
{
    Totals sum;
    for (uint32_t seed = 1; seed <= 100; seed++) {
        if (!one_run(seed, false, sum)) break;
    }
    CHECK(sum.edits > 3000 && sum.steps > 2000 && sum.notes > 5000 && sum.looked > 100000 && sum.inside > 50);
}

TEST(anything_at_any_time_with_takes)
{
    Totals sum;
    for (uint32_t seed = 1; seed <= 250; seed++) {
        if (!one_run(seed, true, sum)) break;
    }
    CHECK(sum.edits > 3000 && sum.steps > 3000 && sum.notes > 5000 && sum.inside > 50);
}
