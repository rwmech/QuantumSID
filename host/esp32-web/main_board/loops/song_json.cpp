/*
 * song_json.cpp
 * Description: the song of the main board for the page, see song_json.h
 * Status: complete for loading, saving, playing and stopping a song
 * Required: common/band_midi_file.h, main/text.h, cJSON
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "song_json.h"

#include <string.h>

#include <algorithm>

namespace song_json {
namespace {

const char *const kNonsense = "That request makes no sense";

bool whole(const cJSON *body, const char *key, int min, int max, int &out)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body, key);
    if (!cJSON_IsNumber(v) || !(v->valuedouble >= min && v->valuedouble <= max) || v->valuedouble != v->valueint) {
        return false;
    }
    out = v->valueint;
    return true;
}

}  // namespace

uint8_t *Songs::file()
{
    open_ = false;
    return room_.file;
}

const char *Songs::open(size_t size, const Instrument *list, int count)
{
    open_ = false;
    if (size == 0 || size > band::kMostFile) {
        return "This is not a MIDI file, or it is larger than 512 KB";
    }
    if (const char *problem = room_.reader.open(room_.file, size)) {
        return problem;
    }
    room_.reader.propose(list, std::max(0, std::min(count, static_cast<int>(band::kTracks))), to_);
    open_ = true;
    return nullptr;
}

void Songs::offer(Json &j) const
{
    const band::MidiReader &r = room_.reader;
    j.obj().str("title", r.title()).num("tempo", r.tempo()).num("beats", r.beats()).num("bars", r.bars());
    j.flag("ours", r.ours()).flag("changed", r.changed()).flag("cut", r.cut_short());
    j.arr("parts");
    for (int i = 0; i < r.parts(); i++) {
        const band::MidiReader::Part &p = r.part(i);
        j.obj().str("name", p.name).num("channel", p.channel + 1).num("notes", p.notes).num("lowest", p.lowest);
        j.num("highest", p.highest).num("atOnce", p.at_once).num("program", p.program).num("to", to_[i]).end_obj();
    }
    j.end_arr().end_obj();
}

const char *Songs::load(const cJSON *body, const uint8_t voices[band::kTracks], band::Looper &l, band::Looper::Host &host,
                        uint64_t now)
{
    if (!open_) {
        return "Send the file first";
    }
    band::MidiReader &r = room_.reader;
    left_ = {};
    if (r.ours()) {
        open_ = false;
        return r.load(l, host, now, room_.song, left_) ? nullptr : "This file could not be read. Send it again";
    }
    // All of it has to be right before anything is stopped
    int8_t to[band::MidiReader::kParts];
    std::fill(std::begin(to), std::end(to), int8_t{-1});
    const cJSON *const list = cJSON_GetObjectItemCaseSensitive(body, "to");
    const cJSON *const programs = cJSON_GetObjectItemCaseSensitive(body, "programs");
    if (!cJSON_IsArray(list) || cJSON_GetArraySize(list) > r.parts() || (programs && !cJSON_IsBool(programs))) {
        return kNonsense;
    }
    int i = 0;
    for (const cJSON *one = list->child; one; one = one->next, i++) {
        if (!cJSON_IsNumber(one) || !(one->valuedouble >= -1 && one->valuedouble < band::kTracks) || one->valuedouble != one->valueint) {
            return kNonsense;
        }
        to[i] = static_cast<int8_t>(one->valueint);
    }
    r.load(to, cJSON_IsTrue(programs), voices, room_.work, l, host, now, room_.song, left_);
    open_ = false;
    return nullptr;
}

void Songs::left(Json &j) const
{
    const band::MidiReader::Left &x = left_;
    j.obj().num("notes", x.notes).num("values", x.values).num("bars", x.bars).num("parts", x.parts);
    j.num("crowded", x.crowded).num("tempos", x.tempos).num("beats", x.beats).flag("programs", x.programs).end_obj();
}

void Songs::prepare(const band::Looper &l, int64_t date, const char *const names[band::kTracks])
{
    open_ = false;  // the reader is used to check what is written
    band::Song &s = room_.song;
    if (date > 0) {
        s.date = date;
    }
    for (int i = 0; i < band::kTracks; i++) {
        if (names[i]) {
            band::copy_text(s.track[i].name, band::Song::kName, names[i], static_cast<int>(strnlen(names[i], band::Song::kName * 4)));
        }
        const band::Looper::Settings t = l.settings(i);
        s.track[i].voices = static_cast<uint8_t>(std::min<int>(t.voices, 24));
        s.track[i].early = static_cast<int16_t>(std::clamp<int32_t>(t.early / 1000, -500, 500));
        s.track[i].slot = static_cast<uint8_t>(l.slot(i));
    }
    if (!s.title[0]) {
        strcpy(s.title, "Song");
    }
    room_.out = s;
}

void Songs::copy(const band::Looper &l, int track, int slot) { room_.copy.put(track, slot, l.pattern(track, slot)); }

size_t Songs::write()
{
    int bars = 0;
    return band::write_midi(room_.copy, room_.out, room_.reader, room_.file, band::kMostFile, bars);
}

const char *Songs::change(const cJSON *body, band::Looper &l, uint64_t now)
{
    const band::Song &s = room_.song;
    int entry;
    const cJSON *const title = cJSON_GetObjectItemCaseSensitive(body, "title");
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "stop"))) {
        l.stop_song(now);
    } else if (cJSON_GetObjectItemCaseSensitive(body, "play")) {
        if (s.entries == 0) {
            return "This song has no order of scenes yet. Load one from a MIDI file";
        }
        if (!whole(body, "play", 0, s.entries - 1, entry)) {
            return kNonsense;
        }
        l.play_song(&room_.song, entry, now);
    } else if (cJSON_IsString(title)) {
        band::copy_text(room_.song.title, band::Song::kTitle, title->valuestring,
                        static_cast<int>(strnlen(title->valuestring, band::Song::kTitle * 4)));
    } else {
        return kNonsense;
    }
    return nullptr;
}

void Songs::look(const band::Looper &l, uint64_t now, loop_json::View &v) const
{
    const band::Song &s = room_.song;
    v.song.entries = s.entries;
    v.song.bars = band::bars_of(s);
    memcpy(v.song.title, s.title, sizeof v.song.title);
    v.song.title[sizeof v.song.title - 1] = 0;
    v.song.playing = l.song() == &room_.song;
    const band::Looper::Place p = l.song_place(now);
    v.song.entry = v.song.playing ? p.entry : -1;
    v.song.began = v.song.playing ? p.began : 0;
}

}  // namespace song_json
