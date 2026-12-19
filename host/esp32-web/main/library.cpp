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
#include <unistd.h>

#include <algorithm>
#include <atomic>

#include "app.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "storage.h"

namespace library {
namespace {

const char *TAG = "library";
const char *kOrderFile = "/fs/order";

Lock g_lock;
Tune *g_tunes = nullptr;  // in playlist order
int g_count = 0;
uint32_t g_next_id = 1;
volatile bool g_ready = false;
std::atomic<uint32_t> g_serial{0};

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
        return;
    }
    int place = 0;
    for (size_t i = 0; i + 4 <= raw.size(); i += 4) {
        uint32_t id;
        memcpy(&id, raw.data() + i, 4);
        const int from = find(id);
        if (from >= place) {
            std::rotate(g_tunes + place, g_tunes + from, g_tunes + from + 1);
            place++;
        }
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
            Tune &t = g_tunes[g_count];
            memset(&t, 0, sizeof t);
            if (!read_header(std::string(dir) + "/" + e->d_name, t)) {
                bad++;
                continue;
            }
            t.id = id;
            strlcpy(t.name, end + 1, sizeof t.name);
            g_next_id = std::max(g_next_id, id + 1);
            g_count++;
        }
        closedir(d);
    }
    std::sort(g_tunes, g_tunes + g_count, [](const Tune &a, const Tune &b) { return a.id < b.id; });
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
    Guard g(g_lock);
    if (!g_ready) {
        return !storage::failed() ? "The library is still loading, try again in a moment"
                             : "The tune storage does not open";
    }
    if (g_count >= kMaxTunes) {
        return "The library is full (2000 tunes)";
    }
    size_t total = 0, used = 0;
    storage::usage(&total, &used);
    if (used + len + 32768 > total) {
        return "The tune storage is full. Delete some tunes first";
    }
    t.id = g_next_id;
    strlcpy(t.name, file_name(name).c_str(), sizeof t.name);
    if (!write_file_atomic(path_of(t.id, t.name).c_str(), data, len)) {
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
    if (i < 0 || unlink(path_of(id, g_tunes[i].name).c_str()) != 0) {
        return false;
    }
    storage::removed(g_tunes[i].size);
    memmove(g_tunes + i, g_tunes + i + 1, (g_count - i - 1) * sizeof(Tune));
    g_count--;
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
    if (::rename(path_of(id, g_tunes[i].name).c_str(), path_of(id, n.c_str()).c_str()) != 0) {
        return false;
    }
    strlcpy(g_tunes[i].name, n.c_str(), sizeof g_tunes[i].name);
    list_changed();
    return true;
}

bool reorder(const std::vector<uint32_t> &ids)
{
    Guard g(g_lock);
    if (!g_ready || ids.size() > kMaxTunes ||
        !write_file_atomic(kOrderFile, ids.data(), ids.size() * 4)) {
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
