/*
 * song_edit.cpp
 * Description: changes of the scenes and the order of a song, see song_edit.h
 * Status: complete
 * Required: song_edit.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "song_edit.h"

#include <string.h>

#include <algorithm>

namespace song_edit {
namespace {

using band::Song;
using What = band::Looper::What;

const char *const kNonsense = "That request makes no sense";
const char *const kScenesFull = "A song has 32 scenes at most";
const char *const kOrderFull = "The order of a song has 128 entries at most";
const char *const kNameLong = "The name of a scene has 23 bytes at most";
static_assert(band::kScenes == 32 && band::kMostEntries == 128 && Song::kName == 24, "the words above");
static_assert(sizeof(Song::Entry) == 2, "kKept has two bytes for each");

const struct {
    const char *word;
    What what;
} kWords[] = {
    {"setCell", What::Cell},         {"addScene", What::SceneAdd},       {"copyScene", What::SceneCopy}, {"deleteScene", What::SceneDelete},
    {"nameScene", What::SceneName},  {"addEntry", What::EntryAdd},       {"copyEntry", What::EntryCopy}, {"deleteEntry", What::EntryDelete},
    {"moveEntry", What::EntryMove},  {"setEntry", What::EntrySet},       {"repeatSong", What::Repeat},
};

const cJSON *item(const cJSON *body, const char *key) { return cJSON_GetObjectItemCaseSensitive(body, key); }

bool whole(const cJSON *body, const char *key, int min, int max, int &out)
{
    const cJSON *const v = item(body, key);
    if (!cJSON_IsNumber(v) || !(v->valuedouble >= min && v->valuedouble <= max) || v->valuedouble != v->valueint) {
        return false;
    }
    out = v->valueint;
    return true;
}

bool find(const cJSON *body, What &what)
{
    const cJSON *const word = item(body, "do");
    for (const auto &w : kWords) {
        if (cJSON_IsString(word) && strcmp(word->valuestring, w.word) == 0) {
            what = w.what;
            return true;
        }
    }
    return false;
}

const char *read_name(const cJSON *v, Edit &e)
{
    if (!cJSON_IsString(v)) {
        return kNonsense;
    }
    const size_t length = strnlen(v->valuestring, Song::kName);
    if (length >= Song::kName) {
        return kNameLong;
    }
    band::copy_text(e.name, Song::kName, v->valuestring, static_cast<int>(length));
    e.named = true;
    return nullptr;
}

// A cell as the page has it: a pattern, -1 for silent, -2 for goes on
uint8_t cell(int play) { return play == -1 ? band::kNothing : play == -2 ? band::kGoesOn : static_cast<uint8_t>(play); }

// What a new scene plays, one number for each track. All of them, or it is refused
bool read_cells(const cJSON *v, Edit &e)
{
    if (!cJSON_IsArray(v) || cJSON_GetArraySize(v) != band::kTracks) {
        return false;
    }
    int i = 0;
    for (const cJSON *one = v->child; one && i < band::kTracks; one = one->next) {
        if (!cJSON_IsNumber(one) || !(one->valuedouble >= -2 && one->valuedouble < band::kSlots) || one->valuedouble != one->valueint) {
            return false;
        }
        e.cells[i++] = cell(one->valueint);
    }
    e.filled = true;
    return true;
}

uint16_t new_id(Ids &ids, int entries)
{
    do {
        ids.last++;
    } while (ids.last == 0 || std::find(ids.at, ids.at + entries, ids.last) != ids.at + entries);
    return ids.last;
}

void insert(Song &s, Ids &ids, int at, Song::Entry entry)
{
    const uint16_t id = new_id(ids, s.entries);
    std::copy_backward(s.order + at, s.order + s.entries, s.order + s.entries + 1);
    std::copy_backward(ids.at + at, ids.at + s.entries, ids.at + s.entries + 1);
    s.order[at] = entry;
    ids.at[at] = id;
    s.entries++;
}

void erase(Song &s, Ids &ids, int at)
{
    std::copy(s.order + at + 1, s.order + s.entries, s.order + at);
    std::copy(ids.at + at + 1, ids.at + s.entries, ids.at + at);
    s.entries--;
}

}  // namespace

void number(const Song &s, Ids &ids)
{
    ids.last = s.entries;
    for (int i = 0; i < band::kMostEntries; i++) {
        ids.at[i] = static_cast<uint16_t>(i < s.entries ? i + 1 : 0);
    }
}

band::Looper::Moved moved(const Ids &before, int entries_before, const Ids &now, int entries)
{
    band::Looper::Moved m;
    m.count = entries_before;
    memset(m.to, band::kNothing, sizeof m.to);
    for (int i = 0; i < entries_before; i++) {
        const uint16_t *const found = std::find(now.at, now.at + entries, before.at[i]);
        if (found != now.at + entries) {
            m.to[i] = static_cast<uint8_t>(found - now.at);
        }
    }
    return m;
}

bool is_edit(const cJSON *body)
{
    What what;
    return find(body, what);
}

const char *read(const cJSON *body, const Song &s, Edit &e)
{
    e = Edit();
    if (!find(body, e.what)) {
        return kNonsense;
    }
    const auto scene = [&] { return whole(body, "scene", 0, s.scenes - 1, e.scene); };
    const auto entry = [&] { return whole(body, "entry", 0, s.entries - 1, e.entry); };
    const cJSON *const name = item(body, "name");
    switch (e.what) {
    case What::Cell: {
        int play;
        if (!scene() || !whole(body, "track", 0, band::kTracks - 1, e.track) || !whole(body, "play", -2, band::kSlots - 1, play)) {
            return kNonsense;
        }
        e.play = cell(play);
        e.same = s.scene[e.scene][e.track] == e.play;
        return nullptr;
    }
    case What::SceneCopy:
        if (!scene() || item(body, "cells")) {  // it has those of the scene it is made of
            return kNonsense;
        }
        [[fallthrough]];
    case What::SceneAdd:
        if (s.scenes >= band::kScenes) {
            return kScenesFull;
        }
        if (e.what == What::SceneAdd && item(body, "cells") && !read_cells(item(body, "cells"), e)) {
            return kNonsense;
        }
        return name ? read_name(name, e) : nullptr;
    case What::SceneDelete: return scene() ? nullptr : kNonsense;
    case What::SceneName:
        if (!scene()) {
            return kNonsense;
        }
        if (const char *const problem = read_name(name, e)) {
            return problem;
        }
        e.same = strcmp(s.scene_name[e.scene], e.name) == 0;
        return nullptr;
    case What::EntryAdd:
        e.to = s.entries;
        if (!scene() || !whole(body, "bars", 1, 255, e.bars) || (item(body, "at") && !whole(body, "at", 0, s.entries, e.to))) {
            return kNonsense;
        }
        return s.entries < band::kMostEntries ? nullptr : kOrderFull;
    case What::EntryCopy:
        if (!entry()) {
            return kNonsense;
        }
        return s.entries < band::kMostEntries ? nullptr : kOrderFull;
    case What::EntryDelete: return entry() ? nullptr : kNonsense;
    case What::EntryMove:
        if (!entry() || !whole(body, "to", 0, s.entries - 1, e.to)) {
            return kNonsense;
        }
        e.same = e.to == e.entry;
        return nullptr;
    case What::EntrySet:
        if (!entry() || (!item(body, "scene") && !item(body, "bars"))) {
            return kNonsense;
        }
        e.scene = s.order[e.entry].scene;
        e.bars = s.order[e.entry].bars;
        if ((item(body, "scene") && !scene()) || (item(body, "bars") && !whole(body, "bars", 1, 255, e.bars))) {
            return kNonsense;
        }
        e.same = e.scene == s.order[e.entry].scene && e.bars == s.order[e.entry].bars;
        return nullptr;
    case What::Repeat:
        if (!cJSON_IsBool(item(body, "on"))) {
            return kNonsense;
        }
        e.on = cJSON_IsTrue(item(body, "on"));
        e.same = e.on == s.repeat;
        return nullptr;
    default: return kNonsense;
    }
}

void apply(const Edit &e, Song &s, Ids &ids)
{
    switch (e.what) {
    case What::Cell: s.scene[e.scene][e.track] = e.play; break;
    case What::SceneAdd:
    case What::SceneCopy: {
        const bool copy = e.what == What::SceneCopy;
        uint8_t *const cells = s.scene[s.scenes];
        if (copy || e.filled) {
            memcpy(cells, copy ? s.scene[e.scene] : e.cells, band::kTracks);
        } else {
            memset(cells, band::kNothing, band::kTracks);
        }
        memcpy(s.scene_name[s.scenes], copy && !e.named ? s.scene_name[e.scene] : e.name, Song::kName);
        s.scenes++;
        break;
    }
    case What::SceneDelete: {
        for (int i = s.entries - 1; i >= 0; i--) {
            if (s.order[i].scene == e.scene) {
                erase(s, ids, i);
            } else if (s.order[i].scene > e.scene) {
                s.order[i].scene--;
            }
        }
        const size_t behind = static_cast<size_t>(s.scenes - 1 - e.scene);
        memmove(s.scene[e.scene], s.scene[e.scene + 1], behind * band::kTracks);
        memmove(s.scene_name[e.scene], s.scene_name[e.scene + 1], behind * Song::kName);
        s.scenes--;
        memset(s.scene[s.scenes], band::kNothing, band::kTracks);
        memset(s.scene_name[s.scenes], 0, Song::kName);
        break;
    }
    case What::SceneName: memcpy(s.scene_name[e.scene], e.name, Song::kName); break;
    case What::EntryAdd: insert(s, ids, e.to, {static_cast<uint8_t>(e.scene), static_cast<uint8_t>(e.bars)}); break;
    case What::EntryCopy: insert(s, ids, e.entry + 1, s.order[e.entry]); break;
    case What::EntryDelete: erase(s, ids, e.entry); break;
    case What::EntryMove: {
        const int first = std::min(e.entry, e.to), last = std::max(e.entry, e.to) + 1;
        const int middle = e.entry < e.to ? first + 1 : last - 1;
        std::rotate(s.order + first, s.order + middle, s.order + last);
        std::rotate(ids.at + first, ids.at + middle, ids.at + last);
        break;
    }
    case What::EntrySet: s.order[e.entry] = {static_cast<uint8_t>(e.scene), static_cast<uint8_t>(e.bars)}; break;
    case What::Repeat: s.repeat = e.on; break;
    default: break;
    }
}

void json(Json &j, const Song &s, uint32_t changed)
{
    j.obj().num("changed", changed).flag("repeat", s.repeat);
    j.arr("scenes");
    for (int i = 0; i < s.scenes; i++) {
        j.obj().str("name", s.scene_name[i]).arr("cells");
        for (const uint8_t play : s.scene[i]) {
            j.num(play == band::kNothing ? -1 : play == band::kGoesOn ? -2 : play);
        }
        j.end_arr().end_obj();
    }
    j.end_arr().arr("order");
    for (int i = 0; i < s.entries; i++) {
        j.arr().num(s.order[i].scene).num(s.order[i].bars).end_arr();
    }
    j.end_arr().end_obj();
}

// repeat, scenes, entries, then the cells, the names, the order and its numbers, each as many as there are
size_t keep(const Song &s, const Ids &ids, uint8_t *out, size_t room)
{
    const size_t scenes = s.scenes, entries = s.entries;
    const size_t size = 3 + scenes * (band::kTracks + Song::kName) + entries * 4;
    if (size > room) {
        return 0;
    }
    out[0] = s.repeat;
    out[1] = s.scenes;
    out[2] = s.entries;
    out += 3;
    memcpy(out, s.scene, scenes * band::kTracks);
    out += scenes * band::kTracks;
    memcpy(out, s.scene_name, scenes * Song::kName);
    out += scenes * Song::kName;
    memcpy(out, s.order, entries * 2);
    memcpy(out + entries * 2, ids.at, entries * 2);
    return size;
}

bool restore(const uint8_t *in, size_t size, Song &s, Ids &ids)
{
    if (size < 3 || in[1] > band::kScenes || in[2] > band::kMostEntries ||
        size != 3 + size_t{in[1]} * (band::kTracks + Song::kName) + size_t{in[2]} * 4) {
        return false;
    }
    const size_t scenes = in[1], entries = in[2];
    s.repeat = in[0] != 0;
    s.scenes = in[1];
    s.entries = in[2];
    in += 3;
    memset(s.scene, band::kNothing, sizeof s.scene);
    memset(s.scene_name, 0, sizeof s.scene_name);
    memcpy(s.scene, in, scenes * band::kTracks);
    in += scenes * band::kTracks;
    memcpy(s.scene_name, in, scenes * Song::kName);
    in += scenes * Song::kName;
    memcpy(s.order, in, entries * 2);
    memcpy(ids.at, in + entries * 2, entries * 2);
    return true;
}

}  // namespace song_edit
