/*
 * demo_test.cpp
 * Description: PC tests for demo.cpp: which phrase a sound gets, and that every note ends
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo, common/
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "demo.h"

#include <string.h>

#include <algorithm>
#include <set>

#include "qsid_presets.h"
#include "test.h"

namespace {

struct Listener : demo::Out {
    std::set<int> down;
    size_t most = 0;
    int begun = 0, twice = 0, lowest = 127, highest = 0;
    void note(uint8_t key, uint8_t velocity) override
    {
        if (velocity) {
            twice += !down.insert(key).second;
            begun++;
            lowest = std::min<int>(lowest, key);
            highest = std::max<int>(highest, key);
        } else {
            twice += !down.erase(key);
        }
        most = std::max(most, down.size());
    }
};

// Plays it to its end, waking as late as `late` ms each time. Returns how long it took.
int play(const demo::Phrase &phrase, Listener &out, int late = 0)
{
    demo::Run run;
    int64_t now = 5000;
    run.start(phrase, now);
    for (int i = 0; run.running() && i < 1000; i++) {
        now = std::max(now, run.next()) + late;
        run.tick(now, out);
    }
    CHECK(!run.running());
    return now - 5000;
}

bool is(const char *a, const char *b) { return strcmp(a, b) == 0; }

}  // namespace

TEST(demo_suits_every_sound)
{
    for (size_t i = 0; i < qsid::preset_count(); i++) {
        const unsigned before = test::failures;
        const qsid::Preset &p = qsid::preset(i);
        const qsid::Instrument &s = p.instrument;
        for (const char *group : {p.category, static_cast<const char *>(nullptr)}) {  // the second as a copy of the user's
            const demo::Phrase phrase = demo::phrase_for(s, group);
            Listener out;
            const int ms = play(phrase, out);
            CHECK(ms >= 1500 && ms <= 10000);
            CHECK(out.down.empty());
            CHECK_EQ(out.twice, 0);
            CHECK(out.begun >= 1 && out.lowest >= 24 && out.highest <= 96);
            const bool low = is(p.category, "Basses"), chords = out.begun > 8 && out.most == 3;
            const bool one = low || is(p.category, "Drums") || is(p.category, "Effects") ||
                             (s.arp_pattern != qsid::ARP_OFF && s.arp_pattern != qsid::ARP_OCTAVE) || s.osc[0].semitones <= -12;
            if (group) {
                CHECK(chords == (s.mode == qsid::MODE_POLY && !one));
                CHECK(!low || out.highest <= 60);
            }
            CHECK(s.mode == qsid::MODE_POLY || out.most <= 2);  // two while one slides into the other
        }
        if (test::failures != before) printf("    %s\n", s.name);
    }
}

TEST(demo_keys_belong_to_sounds_that_exist)
{
    for (int n = 0; const char *name = demo::named(n); n++) {
        bool found = false;
        for (size_t i = 0; i < qsid::preset_count(); i++) {
            found = found || is(qsid::preset(i).instrument.name, name);
        }
        if (!CHECK(found)) printf("    %s\n", name);
    }
}

TEST(demo_can_be_cut_anywhere)
{
    for (const int sound : {0, 30, 35, 57}) {
        const demo::Phrase phrase = demo::phrase_for(qsid::preset(sound).instrument, qsid::preset(sound).category);
        for (int at = 0; at < 4000; at += 37) {
            Listener out;
            demo::Run run;
            run.start(phrase, 0);
            for (int t = 0; t <= at; t += 10) {
                run.tick(t, out);
            }
            run.silence(out);
            CHECK(out.down.empty() && out.twice == 0 && !run.running());
            const int begun = out.begun;
            run.tick(at + 5000, out);
            CHECK_EQ(out.begun, begun);
        }
    }
}

TEST(demo_after_a_stall_does_not_rush)
{
    const demo::Phrase phrase = demo::phrase_for(qsid::preset(0).instrument, qsid::preset(0).category);
    Listener out;
    demo::Run run;
    run.start(phrase, 0);
    run.tick(0, out);
    const int begun = out.begun;
    run.tick(30000, out);  // the module did not answer for half a minute
    run.tick(30001, out);
    CHECK(out.begun <= begun + demo::kNotes);
    CHECK(out.down.size() <= 3);
}
