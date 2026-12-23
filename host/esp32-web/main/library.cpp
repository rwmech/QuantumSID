/*
 * library.cpp
 * Description: the tune library. One .sid file per tune, the list order is the playlist order
 * Status: complete
 * Required: storage.h mounted, PSRAM for the table
 *
 * Files are /fs/t/<last hex digit of id>/<id, 8 hex digits>-<name>. The name lives in
 * the file name, so there is no index that a power loss could put out of step, and a
 * rename is one atomic step. Sixteen folders keep LittleFS from walking one long one.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "library.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <iterator>

#include "app.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "order.h"
#include "qsid_crc.h"
#include "storage.h"

namespace library {
namespace {

const char *TAG = "library";
const char *kOrderFile = "/fs/order";
// More tunes than anybody adds to one board. A higher number in the stored order is garbage, and
// counting on from there would reach those that the page cannot name
constexpr uint32_t kHighestId = 1000000;

Lock g_lock;
Tune *g_tunes = nullptr;  // in playlist order
int g_count = 0;
uint32_t g_next_id = 1;
volatile bool g_ready = false;
std::atomic<uint32_t> g_serial{0};
std::atomic<uint32_t> g_length_serial{0};

void list_changed()
{
    g_serial++;
    app::changed();
}

uint16_t be16(const uint8_t *p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }

std::string path_of(uint32_t id, const char *name)
{
    char head[32];
    snprintf(head, sizeof head, "/fs/t/%x/%08x-", unsigned(id & 15), unsigned(id));
    return std::string(head) + name;
}

int find(uint32_t id)
{
    for (int i = 0; i < g_count; i++) {
        if (g_tunes[i].id == id) {
            return i;
        }
    }
    return -1;
}

// /fs/l is new since 2026-12-20. An older firmware does not look at it.
std::string beside(uint32_t id, Beside kind)
{
    char path[32];
    snprintf(path, sizeof path, "/fs/l/%x/%08x-%c", unsigned(id & 15), unsigned(id), static_cast<char>(kind));
    return path;
}

void look_again(Tune &t)
{
    t.todo = kUnread | kFirst | (t.songs > 1 ? kRest : 0);
    t.length = {};
    t.length_serial = ++g_length_serial;
}

std::string file_name(const std::string &wanted)
{
    std::string n = clean_utf8(wanted.c_str(), kMaxName);
    for (char &c : n) {
        if (c == '/' || c == '\\') {
            c = '_';
        }
    }
    const size_t dot = n.size() > 4 ? n.size() - 4 : std::string::npos;
    if (dot != std::string::npos && strcasecmp(n.c_str() + dot, ".sid") == 0) {
        n.resize(dot);
    }
    return n.empty() ? "tune" : n;
}

// Reads just enough of the file to fill the table. The whole file was checked when
// it arrived, here only its length can still be wrong.
bool read_header(const std::string &path, Tune &t)
{
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) {
        return false;
    }
    uint8_t h[128] = {};
    const size_t got = fread(h, 1, sizeof h, f);
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fclose(f);
    if (got < 0x78 || size <= 0 || static_cast<size_t>(size) > kMaxFile) {
        return false;
    }
    return parse(h, static_cast<size_t>(size), t) == nullptr;
}

void apply_saved_order()
{
    std::string raw;
    if (!read_file(kOrderFile, raw, kMaxTunes * 4) || raw.size() % 4 != 0) {
        raw.clear();
    }
    std::vector<uint32_t> wanted(raw.size() / 4), ids(g_count);
    memcpy(wanted.data(), raw.data(), raw.size());
    for (int i = 0; i < g_count; i++) {
        ids[i] = g_tunes[i].id;
    }
    put_in_order(g_tunes, places(ids, wanted));
    // A deleted tune stays in there until the next reorder(). A new one with its number would take its place.
    for (const uint32_t id : wanted) {
        g_next_id = id < kHighestId ? std::max(g_next_id, id + 1) : g_next_id;
    }
}

}  // namespace

const char *parse(const uint8_t *data, size_t len, Tune &t)
{
    if (len < 0x76 + 3) {
        return "The file is too short to be a SID tune";
    }
    if (len > kMaxFile) {
        return "The file is larger than any SID tune can be";
    }
    const bool psid = memcmp(data, "PSID", 4) == 0;
    const bool rsid = memcmp(data, "RSID", 4) == 0;
    if (!psid && !rsid) {
        return "This is not a SID tune";
    }
    const uint16_t version = be16(data + 4);
    const uint16_t offset = be16(data + 6);
    if (version < (rsid ? 2 : 1) || version > 4 || offset != (version == 1 ? 0x76 : 0x7c) ||
        len < size_t(offset) + 3) {
        return "The tune header is damaged";
    }
    uint32_t load = be16(data + 8);
    size_t body = len - offset;
    if (load == 0) {
        load = data[offset] | data[offset + 1] << 8;
        body -= 2;
    }
    const uint16_t songs = be16(data + 0x0e);
    const uint16_t first = be16(data + 0x10);
    if (load + body > 0x10000) {
        return "The tune does not fit in C64 memory";
    }
    if (songs == 0 || songs > 256) {
        return "The tune header is damaged";
    }
    t.size = len;
    t.songs = songs;
    t.first = first >= 1 && first <= songs ? first : 1;
    t.rsid = rsid;
    memcpy(t.title, data + 0x16, 32);
    memcpy(t.author, data + 0x36, 32);
    memcpy(t.year, data + 0x56, 32);
    t.chip = 0;
    t.clock = 0;
    t.sids = 1;
    if (version >= 2) {
        const uint16_t flags = be16(data + 0x76);
        t.clock = flags >> 2 & 3;
        t.chip = flags >> 4 & 3;
        if (version >= 3 && data[0x7a]) t.sids++;
        if (version >= 4 && data[0x7b]) t.sids++;
    }
    return nullptr;
}

void start()
{
    {
        Guard g(g_lock);
        g_ready = false;
        g_count = 0;
        if (!g_tunes) {
            g_tunes = static_cast<Tune *>(
                heap_caps_calloc(kMaxTunes, sizeof(Tune), MALLOC_CAP_SPIRAM));
        }
    }
    if (!g_tunes || !storage::ok()) {
        list_changed();
        return;
    }
    int bad = 0;
    for (int folder = 0; folder < 16; folder++) {
        char dir[16];
        snprintf(dir, sizeof dir, "/fs/t/%x", folder);
        DIR *d = opendir(dir);
        if (!d) {
            continue;
        }
        while (const dirent *e = readdir(d)) {
            char *end = nullptr;
            const uint32_t id = strtoul(e->d_name, &end, 16);
            if (id == 0 || end != e->d_name + 8 || *end != '-' || g_count >= kMaxTunes) {
                continue;
            }
            g_next_id = std::max(g_next_id, id + 1);  // also if it cannot be read, or two files would have it
            Tune &t = g_tunes[g_count];
            t = Tune();
            if (!read_header(std::string(dir) + "/" + e->d_name, t)) {
                bad++;
                continue;
            }
            t.id = id;
            strlcpy(t.name, end + 1, sizeof t.name);
            look_again(t);
            g_count++;
        }
        closedir(d);
    }
    apply_saved_order();
    g_ready = true;
    ESP_LOGI(TAG, "%d tunes%s", g_count, bad ? ", some files could not be read" : "");
    list_changed();
}

void stop()
{
    Guard g(g_lock);
    g_ready = false;
    g_count = 0;
}

bool ready() { return g_ready; }
uint32_t serial() { return g_serial; }
int count() { return g_ready ? g_count : 0; }

const char *add(const std::string &name, const uint8_t *data, size_t len, uint32_t *id)
{
    Tune t = {};
    if (const char *why = parse(data, len, t)) {
        return why;
    }
    storage::count_if_tight(len);
    Guard g(g_lock);
    if (!g_ready) {
        return !storage::failed() ? "The library is still loading, try again in a moment"
                             : "The tune storage does not open";
    }
    if (g_count >= kMaxTunes) {
        return "The library is full (2000 tunes)";
    }
    if (!storage::room(len)) {
        return "The tune storage is full. Delete some tunes first";
    }
    t.id = g_next_id;
    strlcpy(t.name, file_name(name).c_str(), sizeof t.name);
    look_again(t);
    t.todo |= kFresh;
    t.crc = qsid::crc32(data, len);
    t.crc_known = true;
    if (!storage::save(path_of(t.id, t.name).c_str(), data, len)) {
        return "Writing to the tune storage failed";
    }
    storage::written(len);
    g_next_id++;
    g_tunes[g_count++] = t;
    if (id) {
        *id = t.id;
    }
    list_changed();
    return nullptr;
}

bool remove(uint32_t id)
{
    Guard g(g_lock);
    const int i = g_ready ? find(id) : -1;
    if (i < 0 || !storage::drop(path_of(id, g_tunes[i].name).c_str())) {
        return false;
    }
    storage::removed(g_tunes[i].size);
    for (const Beside kind : {Beside::Found, Beside::Typed, Beside::Muted}) {
        storage::drop(beside(id, kind).c_str());
    }
    memmove(g_tunes + i, g_tunes + i + 1, (g_count - i - 1) * sizeof(Tune));
    g_count--;
    for (int k = 0; k < g_count; k++) {  // there may be room now
        if (g_tunes[k].todo & kGivenUp) {
            look_again(g_tunes[k]);
        }
    }
    list_changed();
    return true;
}

bool rename(uint32_t id, const std::string &name)
{
    Guard g(g_lock);
    const int i = g_ready ? find(id) : -1;
    if (i < 0 || clean_utf8(name.c_str(), kMaxName).empty()) {
        return false;
    }
    const std::string n = file_name(name);
    if (n == g_tunes[i].name) {
        return true;
    }
    if (!storage::move(path_of(id, g_tunes[i].name).c_str(), path_of(id, n.c_str()).c_str())) {
        return false;
    }
    strlcpy(g_tunes[i].name, n.c_str(), sizeof g_tunes[i].name);
    list_changed();
    return true;
}

bool reorder(const std::vector<uint32_t> &ids)
{
    Guard g(g_lock);
    if (!g_ready || ids.size() > kMaxTunes) {
        return false;
    }
    std::vector<uint32_t> here(g_count), wanted;
    for (int i = 0; i < g_count; i++) {
        here[i] = g_tunes[i].id;
    }
    std::sort(here.begin(), here.end());
    std::copy_if(ids.begin(), ids.end(), std::back_inserter(wanted),
                 [&here](uint32_t id) { return std::binary_search(here.begin(), here.end(), id); });
    if (!storage::save(kOrderFile, wanted.data(), wanted.size() * 4)) {
        return false;
    }
    apply_saved_order();
    list_changed();
    return true;
}

bool get(uint32_t id, Tune &t)
{
    Guard g(g_lock);
    const int i = g_ready ? find(id) : -1;
    if (i >= 0) {
        t = g_tunes[i];
    }
    return i >= 0;
}

bool at(int index, Tune &t)
{
    Guard g(g_lock);
    if (!g_ready || index < 0 || index >= g_count) {
        return false;
    }
    t = g_tunes[index];
    return true;
}

int index_of(uint32_t id)
{
    Guard g(g_lock);
    return g_ready ? find(id) : -1;
}

size_t load(uint32_t id, uint8_t *buf, size_t max)
{
    Guard g(g_lock);
    const int i = g_ready ? find(id) : -1;
    if (i < 0 || g_tunes[i].size > max) {
        return 0;
    }
    FILE *f = fopen(path_of(id, g_tunes[i].name).c_str(), "rb");
    if (!f) {
        return 0;
    }
    const size_t got = fread(buf, 1, g_tunes[i].size, f);
    fclose(f);
    return got == g_tunes[i].size ? got : 0;
}

bool identify(uint32_t id, Tune &t)
{
    Guard g(g_lock);
    const int i = g_ready ? find(id) : -1;
    if (i < 0) {
        return false;
    }
    if (!g_tunes[i].crc_known) {
        FILE *f = fopen(path_of(id, g_tunes[i].name).c_str(), "rb");
        if (!f) {
            return false;
        }
        uint8_t block[512];
        uint32_t crc = 0;
        size_t all = 0;
        for (size_t n; (n = fread(block, 1, sizeof block, f)) > 0; all += n) {
            crc = qsid::crc32(block, n, crc);
        }
        fclose(f);
        if (all != g_tunes[i].size) {
            return false;
        }
        g_tunes[i].crc = crc;
        g_tunes[i].crc_known = true;
    }
    t = g_tunes[i];
    return true;
}

bool save_beside(uint32_t id, Beside kind, const std::string &data)
{
    Guard g(g_lock);
    if (!g_ready || find(id) < 0) {
        return false;
    }
    const std::string path = beside(id, kind);
    if (data.empty()) {
        storage::drop(path.c_str());
        return load_beside(id, kind).empty();
    }
    if (!storage::room(data.size())) {
        return false;
    }
    // Made only when needed, because a storage that is full must still open after an update
    storage::make_folder("/fs/l");
    storage::make_folder(path.substr(0, path.rfind('/')).c_str());
    if (!storage::save(path.c_str(), data.data(), data.size())) {
        return false;
    }
    storage::written(data.size());
    return true;
}

std::string load_beside(uint32_t id, Beside kind)
{
    Guard g(g_lock);
    std::string data;
    if (!g_ready || !read_file(beside(id, kind).c_str(), data, kMaxLengthFile)) {
        data.clear();
    }
    return data;
}

void note(uint32_t id, const Length &length, uint8_t todo)
{
    Guard g(g_lock);
    const int i = g_ready ? find(id) : -1;
    if (i < 0 || (g_tunes[i].length == length && g_tunes[i].todo == todo)) {
        return;
    }
    g_tunes[i].length = length;
    g_tunes[i].todo = todo;
    g_tunes[i].length_serial = ++g_length_serial;
    app::changed();
}

uint32_t waiting(uint8_t todo)
{
    Guard g(g_lock);
    for (int i = 0; g_ready && i < g_count; i++) {
        if ((g_tunes[i].todo & todo) == todo && !(g_tunes[i].todo & kGivenUp)) {
            return g_tunes[i].id;
        }
    }
    return 0;
}

int how_many(uint8_t todo)
{
    Guard g(g_lock);
    int n = 0;
    for (int i = 0; g_ready && i < g_count; i++) {
        n += (g_tunes[i].todo & todo) != 0 && !(g_tunes[i].todo & kGivenUp);
    }
    return n;
}

uint32_t length_serial() { return g_length_serial; }

void to_json(Json &j, const Tune &t)
{
    j.obj();
    j.num("id", t.id).str("name", t.name);
    j.str("title", latin1_to_utf8(t.title, 32));
    j.str("author", latin1_to_utf8(t.author, 32));
    j.str("year", latin1_to_utf8(t.year, 32));
    j.num("songs", t.songs).num("first", t.first).num("size", t.size);
    j.num("chip", t.chip).num("clock", t.clock).num("sids", t.sids).flag("rsid", t.rsid);
    j.end_obj();
}

}  // namespace library
