/*
 * song_json.cpp
 * Description: the song of the main board for the page, see song_json.h
 * Status: complete for loading, saving, editing, playing and stopping a song
 * Required: common/band_midi_file.h, main/text.h, cJSON
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "song_json.h"

#include <stdint.h>
#include <string.h>

#include <algorithm>

#include "qsid_crc.h"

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

uint32_t loops_sum(const band::Pattern &p, int slot, uint32_t sum)
{
    if (p.empty()) {
        return sum;
    }
    const uint8_t head[4] = {static_cast<uint8_t>(slot), static_cast<uint8_t>(p.bars()), static_cast<uint8_t>(p.count()), static_cast<uint8_t>(p.count() >> 8)};
    sum = qsid::crc32(head, sizeof head, sum);
    for (int i = 0; i < p.count(); i++) {
        uint8_t e[band::kEventSize];
        band::put_event(p.at(i), e);
        sum = qsid::crc32(e, sizeof e, sum);
    }
    return sum ? sum : 1;
}

uint32_t loops_sum(const band::Looper &l, int track, uint16_t slots)
{
    static_assert(band::kSlots <= 16, "a bit for each");
    uint32_t sum = 0;
    for (int slot = 0; slot < band::kSlots; slot++) {
        sum = slots >> slot & 1 ? loops_sum(l.pattern(track, slot), slot, sum) : sum;
    }
    return sum;
}

uint32_t sound_of(uint8_t voices, int16_t early) { return static_cast<uint32_t>(voices) << 16 | static_cast<uint16_t>(early); }

uint32_t sound_of(const band::Looper::Settings &s)
{
    return sound_of(static_cast<uint8_t>(std::min<int>(s.voices, 24)), static_cast<int16_t>(std::clamp<int32_t>(s.early / 1000, -500, 500)));
}

uint8_t *Songs::file()
{
    open_ = staged_ = false;
    return room_.file;
}

void Songs::count_from(uint32_t n)
{
    changed_ = serial_ = n;
}

const char *Songs::open(size_t size, const Instrument *list, int count)
{
    open_ = staged_ = false;
    if (size == 0 || size > band::kMostFile) {
        return "This is not a MIDI file, or it is larger than 512 KB";
    }
    if (const char *problem = room_.reader.open(room_.file, size)) {
        return problem;
    }
    room_.reader.propose(list, std::max(0, std::min(count, static_cast<int>(band::kTracks))), to_);
    open_ = true;
    serial_++;
    return nullptr;
}

void Songs::offer(Json &j) const
{
    const band::MidiReader &r = room_.reader;
    j.obj().num("serial", serial_).str("title", r.title()).num("tempo", r.tempo()).num("beats", r.beats()).num("bars", r.bars());
    j.flag("ours", r.ours()).flag("changed", r.changed()).flag("cut", r.cut_short());
    j.arr("parts");
    for (int i = 0; i < r.parts(); i++) {
        const band::MidiReader::Part &p = r.part(i);
        j.obj().str("name", p.name).num("channel", p.channel + 1).num("notes", p.notes).num("lowest", p.lowest);
        j.num("highest", p.highest).num("atOnce", p.at_once).num("program", p.program).num("to", to_[i]).end_obj();
    }
    j.end_arr().end_obj();
}

const char *Songs::stage(const cJSON *body, const uint8_t voices[band::kTracks], uint16_t ready)
{
    staged_ = false;
    if (!open_) {
        return "Send the file first";
    }
    int serial;
    if (!whole(body, "serial", 0, INT32_MAX, serial)) {
        return kNonsense;
    }
    if (static_cast<uint32_t>(serial) != serial_) {
        return "Somebody has sent another file since. Send yours again";
    }
    band::MidiReader &r = room_.reader;
    left_ = {};
    if (r.ours()) {
        if (!r.stage(room_.copy, room_.staged, left_, used_)) {
            open_ = false;
            return "This file could not be read. Send it again";
        }
        staged_ = true;
        return nullptr;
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
        if (to[i] >= 0 && !(ready >> to[i] & 1)) {
            return "That instrument is not in the band now. Choose another";
        }
    }
    r.stage(to, cJSON_IsTrue(programs), voices, room_.work, room_.copy, room_.staged, left_, used_);
    staged_ = true;
    return nullptr;
}

void Songs::swap_in(uint16_t ready, band::Looper &l, band::Looper::Host &host, uint64_t now)
{
    if (!staged_) {
        return;
    }
    band::MidiReader::swap_in(room_.copy, used_, ready, room_.staged, l, host, now, room_.song, left_);
    renumber();
    // Only for the tracks that got the loops of the song. A file that is not ours has none
    if (!room_.reader.sets(room_.sets)) {
        band::clear(room_.sets);
    }
    for (int i = 0; i < band::kTracks; i++) {
        room_.sets.track[i].count = ready >> i & 1 ? room_.sets.track[i].count : 0;
    }
    open_ = staged_ = false;  // once for each file that was sent
}

bool Songs::peek(size_t size)
{
    if (open(size, nullptr, 0)) {
        return false;
    }
    open_ = false;
    left_ = {};
    return room_.reader.ours() && room_.reader.stage(room_.copy, room_.staged, left_, used_);
}

void Songs::take_song(band::Looper &l)
{
    room_.song = room_.staged;
    renumber();
    if (!room_.reader.sets(room_.sets)) {
        band::clear(room_.sets);
    }
    for (int i = 0; i < band::kTracks; i++) {
        l.open(i, room_.song.track[i].slot);
        room_.sets.track[i].count = used_[i] ? room_.sets.track[i].count : 0;
    }
}

void Songs::left(Json &j) const
{
    const band::MidiReader::Left &x = left_;
    j.obj().num("notes", x.notes).num("values", x.values).num("bars", x.bars).num("parts", x.parts);
    j.num("crowded", x.crowded).num("tempos", x.tempos).num("beats", x.beats).flag("programs", x.programs).end_obj();
}

void Songs::prepare(const band::Looper &l, int64_t date, const char *const names[band::kTracks], int tempo, int beats)
{
    staged_ = false;  // the copy is used for this now. A load sent later stages again
    band::Song &s = room_.out;
    s = room_.song;
    if (date > 0) {
        s.date = date;
    }
    if (tempo > 0 && tempo <= UINT16_MAX && beats > 0 && beats <= UINT8_MAX) {  // as the clock has them
        s.tempo = static_cast<uint16_t>(tempo);
        s.beats = static_cast<uint8_t>(beats);
    }
    for (int i = 0; i < band::kTracks; i++) {
        if (names[i]) {
            band::copy_text(s.track[i].name, band::Song::kName, names[i], static_cast<int>(strnlen(names[i], band::Song::kName * 4)));
        }
        const uint32_t sound = sound_of(l.settings(i));
        s.track[i].voices = static_cast<uint8_t>(sound >> 16);
        s.track[i].early = static_cast<int16_t>(sound & 0xFFFF);
        s.track[i].slot = static_cast<uint8_t>(l.slot(i));
    }
    if (!s.title[0]) {
        strcpy(s.title, "Song");
    }
    room_.sets_out = room_.sets;
}

void Songs::copy(const band::Looper &l, int track, int slot) { room_.copy.put(track, slot, l.pattern(track, slot)); }

size_t Songs::write()
{
    int bars = 0;
    return band::write_midi(room_.copy, room_.out, room_.check, room_.written, band::kMostFile, bars, &room_.sets_out);
}


const char *Songs::change(const cJSON *body, band::Looper &l, uint64_t now)
{
    const band::Song &s = room_.song;
    int entry, bar = 0;
    const cJSON *const changed = cJSON_GetObjectItemCaseSensitive(body, "changed");
    const cJSON *const title = cJSON_GetObjectItemCaseSensitive(body, "title");
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "stop"))) {
        l.stop_song(now);
    } else if (cJSON_GetObjectItemCaseSensitive(body, "play")) {
        if (changed && !cJSON_IsNumber(changed)) {
            return kNonsense;
        }
        if (changed && changed->valuedouble != changed_) {
            return "The song has changed meanwhile, so it was not started. Look and try again";
        }
        if (s.entries == 0) {
            return "This song has no order of scenes yet. Make one, or load one from a MIDI file";
        }
        if (!whole(body, "play", 0, s.entries - 1, entry)) {
            return kNonsense;
        }
        if (cJSON_GetObjectItemCaseSensitive(body, "bar") && !whole(body, "bar", 0, UINT8_MAX, bar)) {
            return kNonsense;
        }
        if (bar >= s.order[entry].bars) {
            return "That entry has fewer bars";
        }
        l.play_song(&room_.song, entry, now, bar);
    } else if (cJSON_IsString(title)) {
        band::copy_text(room_.song.title, band::Song::kTitle, title->valuestring,
                        static_cast<int>(strnlen(title->valuestring, band::Song::kTitle * 4)));
    } else {
        return kNonsense;
    }
    return nullptr;
}

template <typename Change>
void Songs::rearrange(band::Looper &l, uint64_t now, Change change)
{
    const band::Looper::Was was = l.song_was(now);
    const song_edit::Ids before = room_.ids;
    const int entries = room_.song.entries;
    change();
    changed_++;
    if (l.song() == &room_.song) {
        l.song_changed(was, song_edit::moved(before, entries, room_.ids, room_.song.entries), now);
    }
}

const char *Songs::edit(const cJSON *body, band::Looper &l, uint64_t now)
{
    const cJSON *const changed = cJSON_GetObjectItemCaseSensitive(body, "changed");
    if (!song_edit::is_edit(body) || !cJSON_IsNumber(changed)) {
        return kNonsense;
    }
    if (changed->valuedouble != changed_) {
        return "The song has changed meanwhile, so nothing was changed. Look and try again";
    }
    song_edit::Edit e;
    if (const char *const problem = song_edit::read(body, room_.song, e)) {
        return problem;
    }
    if (!e.same) {
        l.keep_song(e.what);
        rearrange(l, now, [&] { song_edit::apply(e, room_.song, room_.ids); });
    }
    return nullptr;
}

void Songs::restore(const uint8_t *in, size_t size, band::Looper &l, uint64_t now)
{
    rearrange(l, now, [&] { song_edit::restore(in, size, room_.song, room_.ids); });
}

void Songs::look(const band::Looper &l, uint64_t now, loop_json::View &v) const
{
    const band::Song &s = room_.song;
    v.song.changed = changed_;
    v.song.scenes = s.scenes;
    v.song.repeat = s.repeat;
    v.song.entries = s.entries;
    v.song.bars = band::bars_of(s);
    memcpy(v.song.title, s.title, sizeof v.song.title);
    v.song.title[sizeof v.song.title - 1] = 0;
    v.song.playing = l.song() == &room_.song;
    v.song.sounds = band::tracks_of(room_.sets);
    const band::Looper::Place p = l.song_place(now);
    v.song.entry = v.song.playing ? p.entry : -1;
    v.song.began = v.song.playing ? p.began : 0;
}

}  // namespace song_json
