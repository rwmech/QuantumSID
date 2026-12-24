/*
 * loop_json.cpp
 * Description: the loops of the main board as the page gets them, and what the page asks for
 * Status: complete for loops. Scenes and songs are not in here
 * Required: loop_json.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "loop_json.h"

#include <string.h>

namespace loop_json {
namespace {

using band::Looper;

const char *const kNonsense = "That request makes no sense";
const char *const kStale = "The loop has changed meanwhile, so nothing was changed. Try again";
const char *const kOtherSong = "Another song was opened meanwhile, so that was not done in it";

bool whole(const cJSON *body, const char *key, int min, int max, int &out)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body, key);
    if (!cJSON_IsNumber(v) || !(v->valuedouble >= min && v->valuedouble <= max) || v->valuedouble != v->valueint) {
        return false;
    }
    out = v->valueint;
    return true;
}

bool flag(const cJSON *body, const char *key, bool &out)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body, key);
    out = cJSON_IsTrue(v);
    return cJSON_IsBool(v);
}

// Whether the loop still is as it was when somebody asked for a change of it. Else it might be for
// what another page has put there. The pattern that a take goes into changes all the time. That is always
// the open one: the looper writes a take nowhere else and keeps it open, also while a song plays
bool same_state(const Looper &l, int track, int slot, double changed)
{
    return (l.recording(track) && slot == l.slot(track)) || changed == l.changed(track, slot);
}

const char *options(Looper &l, const cJSON *body)
{
    // All of it has to be right before any of it is taken
    int lead_in = l.lead_in, new_bars = l.new_bars;
    bool first_key = l.start == Looper::Start::FirstKey, stay = l.stay, metronome = l.metronome;
    const auto has = [&](const char *key) { return cJSON_GetObjectItemCaseSensitive(body, key) != nullptr; };
    if ((has("leadIn") && !whole(body, "leadIn", 1, Looper::kMostLeadIn, lead_in)) ||
        (has("metronome") && !flag(body, "metronome", metronome)) ||
        (has("newBars") && !whole(body, "newBars", 0, band::kMaxPatternBars, new_bars)) ||
        (has("firstKey") && !flag(body, "firstKey", first_key)) || (has("stay") && !flag(body, "stay", stay))) {
        return kNonsense;
    }
    l.lead_in = static_cast<uint8_t>(lead_in);
    l.new_bars = static_cast<uint8_t>(new_bars);
    l.start = first_key ? Looper::Start::FirstKey : Looper::Start::NextBar;
    l.stay = stay;
    l.metronome = metronome;
    return nullptr;
}

}  // namespace

void look(const Looper &l, uint64_t now, View &v)
{
    for (int i = 0; i < band::kTracks; i++) {
        const int slot = l.slot(i);
        const band::Pattern &p = l.pattern(i, slot);
        const Looper::Settings s = l.settings(i);
        const Looper::State state = l.state(i, now);
        const band::Part &part = l.part(i);
        // The page counts down to a start that is still to come: of the take, or of the loop
        const bool takes = state == Looper::State::Armed && l.recording(i);
        const bool starts = part.coming() && (state == Looper::State::Armed || state == Looper::State::Waiting);
        const int64_t origin = takes ? l.take_starts(i) : starts ? part.change_at() : part.origin();
        v.track[i] = {state, static_cast<uint8_t>(slot), static_cast<uint8_t>(p.bars()), s.voices,
                      l.muted(i), l.soloed(i), l.taken(i), l.lost_some(i), p.count(),
                      l.changed(i, slot), origin,
                      static_cast<uint8_t>(l.recording(i) ? l.take_lead(i) : 0), l.waits_for_key(i), s.early, true, true};
    }
    v.first_key = l.start == Looper::Start::FirstKey;
    v.stay = l.stay;
    v.lead_in = l.lead_in;
    v.new_bars = l.new_bars;
    v.metronome = l.metronome;
    v.patterns = l.changes();
    v.past.undos = l.undos();
    v.past.redos = l.redos();
    v.past.changes = l.past_changes();
    v.past.has_undo = l.next_undo(v.past.undo);
    v.past.has_redo = l.next_redo(v.past.redo);
}

void state(Json &j, const char *key, const View &v)
{
    static const char *const kStates[] = {"empty", "stopped", "waiting", "playing", "armed", "recording", "over", "taken"};
    j.obj(key);
    j.flag("firstKey", v.first_key).flag("stay", v.stay).num("leadIn", v.lead_in).num("newBars", v.new_bars).flag("metronome", v.metronome);
    j.flag("kept", v.kept).num("patterns", v.patterns);
    j.arr("tracks");
    for (const View::Track &t : v.track) {
        if (!t.there) {
            j.null(nullptr);
            continue;
        }
        j.obj().str("state", kStates[static_cast<int>(t.state)]).num("slot", t.slot).num("bars", t.bars);
        j.num("events", t.events).num("changed", t.changed).num("origin", t.origin).num("lead", t.lead).flag("key", t.key);
        j.flag("mute", t.mute).flag("solo", t.solo).flag("taken", t.taken).flag("lost", t.lost);
        j.num("voices", t.voices).num("early", t.early / 1000);
        j.flag("ready", t.ready).end_obj();
    }
    j.end_arr();
    static const char *const kWhat[] = {"take", "edit", "quantise", "transpose", "length", "twice", "copy",
                                        "clear", "mute", "solo", "tempo", "beats", "title", "move", "nudge", "openPattern",
                                        "setCell", "addScene", "copyScene", "deleteScene", "nameScene", "addEntry",
                                        "copyEntry", "deleteEntry", "moveEntry", "setEntry", "repeatSong"};
    static_assert(sizeof kWhat / sizeof *kWhat == static_cast<size_t>(Looper::What::Repeat) + 1, "a word for each");
    const auto step = [&](const char *key, bool has, const Looper::Step &s) {
        if (!has) {
            j.null(key);
            return;
        }
        const size_t what = static_cast<size_t>(s.what);
        j.obj(key).str("what", what < sizeof kWhat / sizeof *kWhat ? kWhat[what] : "edit").num("track", s.track).end_obj();
    };
    j.obj("past").num("undos", v.past.undos).num("redos", v.past.redos).num("changes", v.past.changes);
    step("undo", v.past.has_undo, v.past.undo);
    step("redo", v.past.has_redo, v.past.redo);
    j.end_obj();
    j.obj("song").str("title", v.song.title).num("entries", v.song.entries).num("bars", v.song.bars);
    j.flag("playing", v.song.playing).num("entry", v.song.entry).num("began", v.song.began);
    j.num("changed", v.song.changed).num("scenes", v.song.scenes).flag("repeat", v.song.repeat);
    j.str("name", v.song.name).num("opened", v.song.opened).flag("unsaved", v.song.unsaved);
    int sounds = 0;
    for (int i = 0; i < band::kTracks; i++) {
        sounds += v.song.sounds >> i & 1;
    }
    j.num("sounds", sounds);  // instruments whose settings the song keeps
    j.arr("missing");
    for (int i = 0; i < v.song.missings; i++) {
        j.str(nullptr, v.song.missing[i]);
    }
    j.end_arr();
    j.flag("keeps", v.song.keeps).num("over", v.song.over).arr("copies");
    for (const View::Song::Copy &c : v.song.copies) {
        if (c.id) {
            j.obj().num("id", c.id).str("name", c.name).flag("dropped", c.dropped).end_obj();
        }
    }
    j.end_arr();
    j.end_obj();
    j.end_obj();
}

size_t pattern(const Looper &l, int track, int slot, uint8_t *out, size_t room)
{
    if (!Looper::valid(track, slot)) {
        return 0;
    }
    const band::Pattern &p = l.pattern(track, slot);
    const size_t size = kHead + static_cast<size_t>(p.count()) * band::kEventSize;
    if (size > room) {
        return 0;
    }
    const uint32_t changed = l.changed(track, slot);
    for (int i = 0; i < 4; i++) {
        out[i] = static_cast<uint8_t>(changed >> (8 * i));
    }
    out[4] = static_cast<uint8_t>(p.count());
    out[5] = static_cast<uint8_t>(p.count() >> 8);
    out[6] = static_cast<uint8_t>(p.bars());
    out[7] = static_cast<uint8_t>(l.clock().ticks_in_bar() / band::kTicks);
    for (int i = 0; i < p.count(); i++) {
        put_event(p.at(i), out + kHead + static_cast<size_t>(i) * band::kEventSize);
    }
    return size;
}

void filled(const Looper &l, int track, Filled &out)
{
    out.count = 0;
    for (int slot = 0; slot < band::kSlots; slot++) {
        const band::Pattern &p = l.pattern(track, slot);
        if (Looper::valid(track) && !p.empty()) {
            out.row[out.count++] = {static_cast<uint8_t>(slot), static_cast<uint8_t>(p.bars()), static_cast<uint16_t>(p.count()), l.changed(track, slot)};
        }
    }
}

void state(Json &j, const Filled &f)
{
    j.arr();
    for (int i = 0; i < f.count; i++) {
        const Filled::Row &r = f.row[i];
        j.arr().num(r.slot).num(r.bars).num(r.events).num(r.changed).end_arr();
    }
    j.end_arr();
}

static const char *bars(Looper &l, const cJSON *body, int track, int slot);  // the edits of bars, below

const char *change(Looper &l, Looper::Host &host, const cJSON *body, uint64_t now)
{
    const cJSON *const word = cJSON_GetObjectItemCaseSensitive(body, "do");
    if (!cJSON_IsString(word)) {
        return kNonsense;
    }
    const auto is = [&](const char *s) { return strcmp(word->valuestring, s) == 0; };
    if (is("options")) {
        return options(l, body);
    }
    if (is("undo") || is("redo")) {
        const cJSON *const past = cJSON_GetObjectItemCaseSensitive(body, "past");
        if (!cJSON_IsNumber(past)) {
            return kNonsense;
        }
        if (past->valuedouble != l.past_changes()) {
            return "The song has changed meanwhile, so nothing was taken back. Look and try again";
        }
        const char *const kRecords = "The instrument it is about records. Stop recording first";  // Looper::choose()
        if (is("undo")) {
            return l.undo(now, host) ? nullptr : l.undos() ? kRecords : "There is nothing to take back";
        }
        return l.redo(now, host) ? nullptr : l.redos() ? kRecords : "There is nothing to bring back";
    }
    int track, slot, a, b, c;
    if (!whole(body, "track", 0, band::kTracks - 1, track)) {
        return kNonsense;
    }
    slot = l.slot(track);
    if (cJSON_GetObjectItemCaseSensitive(body, "slot") && !whole(body, "slot", 0, band::kSlots - 1, slot)) {
        return kNonsense;
    }
    for (const char *const s : {"clear", "quantise", "transpose", "length", "twice", "copy", "moveBars", "quantiseBars", "nudgeBars", "sizeBars"}) {
        if (is(s)) {
            const cJSON *const changed = cJSON_GetObjectItemCaseSensitive(body, "changed");
            if (!cJSON_IsNumber(changed)) {
                return kNonsense;
            }
            if (!same_state(l, track, slot, changed->valuedouble)) {
                return kStale;
            }
        }
    }
    bool on;
    const char *const kNoRoom = "There is no room for that in a loop";
    const bool bars_of = is("moveBars") || is("quantiseBars") || is("nudgeBars") || is("sizeBars");
    if (bars_of) {
        return bars(l, body, track, slot);
    }
    if (is("record")) {
        if (!flag(body, "on", on)) {
            return kNonsense;
        }
        const cJSON *const lead = cJSON_GetObjectItemCaseSensitive(body, "lead");
        if (lead && !cJSON_IsBool(lead)) {
            return kNonsense;
        }
        if (on != l.recording(track)) {  // the page may be behind, so a second press does nothing
            l.record(track, now, host, cJSON_IsTrue(lead));
        }
    } else if (is("retry")) {
        return l.retry(track, now, host) ? nullptr : "Nothing is recorded yet, so there is nothing to try again";
    } else if (is("openPattern")) {
        if (!whole(body, "slot", 0, band::kSlots - 1, a) || !whole(body, "was", 0, band::kSlots - 1, b)) {
            return kNonsense;
        }
        if (l.recording(track)) {
            return "An instrument that records keeps its pattern open. Stop recording first";
        }
        if (b != l.slot(track)) {
            return kStale;
        }
        l.choose(track, a, now);
    } else if (is("play")) {
        l.play(track, slot, now);
    } else if (is("stop")) {
        l.stop(track, now);
    } else if (is("cut")) {
        l.stop_at_once(track, now, host);
    } else if (is("take") || is("mute") || is("solo")) {
        if (!flag(body, "on", on)) {
            return kNonsense;
        }
        is("take") ? l.take_over(track, on, now, host) : is("mute") ? l.mute(track, on, now, host) : l.solo(track, on, now, host);
    } else if (is("clear")) {
        l.clear(track, slot, now, host);
    } else if (is("quantise")) {
        return whole(body, "step", 1, 4 * band::kTicks, a) && l.quantise(track, slot, static_cast<uint32_t>(a)) >= 0 ? nullptr : kNonsense;
    } else if (is("transpose")) {
        if (!whole(body, "by", -127, 127, a)) {
            return kNonsense;
        }
        return l.transpose(track, slot, a, cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "more"))) >= 0 ? nullptr : "One of the notes would leave the keyboard, so none was moved";
    } else if (is("length")) {
        if (!whole(body, "bars", 1, band::kMaxPatternBars, a)) {
            return kNonsense;
        }
        return l.set_length(track, slot, a) ? nullptr : "The length is fixed while a new loop is recorded";
    } else if (is("twice")) {
        return l.twice(track, slot) ? nullptr : kNoRoom;
    } else if (is("copy")) {
        if (!whole(body, "from", 0, band::kMaxPatternBars - 1, a) || !whole(body, "to", 0, band::kMaxPatternBars - 1, b) ||
            !whole(body, "bars", 1, band::kMaxPatternBars, c)) {
            return kNonsense;
        }
        return l.copy_bars(track, slot, a, b, c) >= 0 ? nullptr : kNoRoom;
    } else if (is("sound")) {
        Looper::Settings s = l.settings(track);
        if (!whole(body, "voices", 0, band::Part::kSounding, a) || !whole(body, "early", -500, 500, b)) {
            return kNonsense;
        }
        s.voices = static_cast<uint8_t>(a);
        s.early = b * 1000;
        l.set(track, s, now, host);
    } else {
        return kNonsense;
    }
    return nullptr;
}

const char *hear(const Looper &l, const cJSON *body, uint8_t msg[3])
{
    int track, key, velocity;
    if (!whole(body, "track", 0, band::kTracks - 1, track) || !whole(body, "key", 0, 127, key) || !whole(body, "velocity", 1, 127, velocity)) {
        return kNonsense;
    }
    bool busy = l.clock().running();
    for (int i = 0; i < band::kTracks; i++) {
        busy = busy || l.recording(i);
    }
    if (busy) {
        return "A note is heard only while the band stands still and nothing records";
    }
    msg[0] = static_cast<uint8_t>(0x90 | l.settings(track).channel);
    msg[1] = static_cast<uint8_t>(key);
    msg[2] = static_cast<uint8_t>(velocity);
    return nullptr;
}

uint32_t answer(const Looper &l, const cJSON *body, int track)
{
    int slot;
    return l.changed(track, whole(body, "slot", 0, band::kSlots - 1, slot) ? slot : l.slot(track));
}

static const char *bars(Looper &l, const cJSON *body, int track, int slot)
{
    const cJSON *const word = cJSON_GetObjectItemCaseSensitive(body, "do");
    const auto is = [&](const char *s) { return strcmp(word->valuestring, s) == 0; };
    const char *const kRecords = "An instrument that records keeps its bars where they are. Stop recording first";
    int from, count;
    if (!whole(body, "from", 0, band::kMaxPatternBars - 1, from) || !whole(body, is("sizeBars") ? "was" : "bars", 1, band::kMaxPatternBars, count)) {
        return kNonsense;
    }
    if (l.recording(track)) {
        return kRecords;
    }
    if (from + count > l.pattern(track, slot).bars()) {
        return "Those bars are not in the loop any more. Look and try again";
    }
    if (is("moveBars")) {
        int to_track, to_slot, to;
        bool copy;
        if (!whole(body, "toTrack", 0, band::kTracks - 1, to_track) || !whole(body, "to", 0, band::kMaxPatternBars - 1, to) || !flag(body, "copy", copy)) {
            return kNonsense;
        }
        to_slot = l.slot(to_track);
        if (cJSON_GetObjectItemCaseSensitive(body, "toSlot") && !whole(body, "toSlot", 0, band::kSlots - 1, to_slot)) {
            return kNonsense;
        }
        const cJSON *const changed = cJSON_GetObjectItemCaseSensitive(body, "toChanged");
        if (!cJSON_IsNumber(changed)) {
            return kNonsense;
        }
        if (!same_state(l, to_track, to_slot, changed->valuedouble)) {
            return kStale;
        }
        if (l.recording(to_track)) {
            return kRecords;
        }
        if (to + count > band::kMaxPatternBars) {
            return "A loop has 64 bars at most, so they do not fit there";
        }
        return l.move_bars(track, slot, from, count, to_track, to_slot, to, copy) >= 0 ? nullptr : "There is no room for that in a loop";
    }
    if (is("quantiseBars")) {
        int step, strength;
        if (!whole(body, "step", 1, 4 * band::kTicks, step) || !whole(body, "strength", 1, 100, strength)) {
            return kNonsense;
        }
        bool grid = false;  // the steps of the page
        for (const int s : {960, 480, 320, 240, 160, 120}) {
            grid = grid || s == step;
        }
        if (!grid) {
            return kNonsense;
        }
        return l.quantise_bars(track, slot, from, count, static_cast<uint32_t>(step), strength) >= 0 ? nullptr : kNonsense;
    }
    if (is("nudgeBars")) {
        int by;
        if (!whole(body, "by", 1 - static_cast<int>(band::kTicks), static_cast<int>(band::kTicks) - 1, by)) {
            return kNonsense;
        }
        return l.nudge_bars(track, slot, from, count, by, cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "more"))) >= 0 ? nullptr : kNonsense;
    }
    int to, period;
    if (!whole(body, "bars", 1, band::kMaxPatternBars, to) || !whole(body, "period", 1, count, period)) {
        return kNonsense;
    }
    if (from + to > band::kMaxPatternBars) {
        return "A loop has 64 bars at most";
    }
    return l.resize_bars(track, slot, from, count, to, period) >= 0 ? nullptr : "There is no room for that in a loop";
}

const char *edit(Looper &l, const uint8_t *data, size_t size)
{
    if (size < kEditHead + kEditSize || size > kMostEditBytes) {
        return kNonsense;
    }
    const int track = data[0], slot = data[1], count = data[2] | data[3] << 8;
    if (!Looper::valid(track, slot) || size != kEditHead + static_cast<size_t>(count) * kEditSize) {
        return kNonsense;
    }
    const uint32_t changed = data[4] | data[5] << 8 | data[6] << 16 | static_cast<uint32_t>(data[7]) << 24;
    if (!same_state(l, track, slot, changed)) {
        return kStale;
    }
    // 6 KB, too much for the stack of the web server. It is one task, so one list will do
    static band::Edit list[band::kMostEdits];
    for (int i = 0; i < count; i++) {
        const uint8_t *const p = data + kEditHead + static_cast<size_t>(i) * kEditSize;
        band::Edit &e = list[i];
        e = band::Edit();
        e.takes = p[0] & 1;
        e.puts = p[0] & 2;
        if (p[0] == 0 || p[0] > 3 || (e.takes && !band::get_event(p + 1, e.out)) ||
            (e.puts && !band::get_event(p + 1 + band::kEventSize, e.in))) {
            return kNonsense;
        }
    }
    return l.edit(track, slot, list, count, data[14] & 1) ? nullptr : kStale;
}

const char *other_song(const cJSON *body, uint32_t opened)
{
    const cJSON *const song = cJSON_GetObjectItemCaseSensitive(body, "opened");
    return !song ? nullptr : !cJSON_IsNumber(song) ? kNonsense : song->valuedouble == opened ? nullptr : kOtherSong;
}

const char *other_song(const uint8_t *head, uint32_t opened)
{
    return head[kEditSong] == 0 || head[kEditSong] == song_byte(opened) ? nullptr : kOtherSong;
}

}  // namespace loop_json
