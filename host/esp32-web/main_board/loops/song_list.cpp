/*
 * song_list.cpp
 * Description: the songs kept on the main board, see song_list.h
 * Status: complete
 * Required: common/qsid_crc.h, main/text.h
 *
 * The list: "QSL1", how many (1), then for each song its place (1), size (4), date (4), the
 * length of its name (1) and the name, and a CRC-32 of all before it. Little endian.
 * A recovery copy: "QSC1", its id (4), the size of the MIDI file (4), the length of the name (1), the
 * name and zeros up to 60 bytes, a CRC-32 of those, and the MIDI file.
 * The song that is open: "QSO2", its size (4) and date (4) as in the list, its name and zeros up to
 * 60 bytes, how each track sounded (4 each), and a CRC-32 of those. "QSO1" had no sounds.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "song_list.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "qsid_crc.h"

namespace song_list {
namespace {

uint32_t get32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
void put32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) {
        p[i] = static_cast<uint8_t>(v >> (8 * i));
    }
}
char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
bool same(const char *a, const char *b)
{
    for (; *a && lower(*a) == lower(*b); a++, b++) {
    }
    return lower(*a) == lower(*b);
}
void put_name(char (&to)[kName], const char *from)
{
    strncpy(to, from, kName - 1);
    to[kName - 1] = 0;
}

}  // namespace

const char *List::bad_name(const char *name)
{
    const size_t length = name ? strnlen(name, kName) : 0;
    if (length == 0) {
        return "A song needs a name";
    }
    if (length >= kName) {
        return "That name is too long";
    }
    if (clean_utf8(name, kName - 1) != name) {
        return "A name can not have control characters, or a space at either end";
    }
    if (name[0] == '.' || name[length - 1] == '.') {
        return "A name can not begin or end with a dot";
    }
    return nullptr;
}

int List::find(const char *name) const
{
    for (int i = 0; i < kMost; i++) {
        if (entry_[i].used && same(entry_[i].name, name)) {
            return i;
        }
    }
    return -1;
}

void List::path(int place, char (&out)[24]) { snprintf(out, sizeof out, "/fs/s/%d.mid", place); }

int List::free_place() const
{
    for (int place = 0; place < kMost; place++) {
        if (std::none_of(entry_, entry_ + kMost, [&](const Entry &e) { return e.used && e.place == place; })) {
            return place;
        }
    }
    return -1;
}

bool List::load()
{
    uint8_t *const raw = raw_;
    size_t size = 0;
    for (int place = 0; place < kCopies; place++) {
        load_copy(place);
    }
    const Store::Is is = store_->read(kList, raw, kListBytes, size);
    for (Entry &e : entry_) {
        e = Entry();
    }
    if (is == Store::Is::Broken) {
        if (++tries_ < kTries) {
            return false;  // not there yet
        }
        unread_ = true;  // it starts empty, and the files stay
    }
    loaded_ = true;
    ask_free();
    if (is != Store::Is::There) {
        return true;
    }
    if (size < 9 || memcmp(raw, "QSL1", 4) != 0 || qsid::crc32(raw, size - 4) != get32(raw + size - 4)) {
        lost_ = true;
        return true;
    }
    const int count = std::min<int>(raw[4], kMost);
    size_t at = 5;
    for (int i = 0; i < count; i++) {
        if (at + 10 > size - 4 || at + 10 + raw[at + 9] > size - 4 || raw[at] >= kMost || raw[at + 9] >= kName) {
            lost_ = true;
            return true;  // what was read so far stays
        }
        Entry &e = entry_[i];
        e.place = raw[at];
        e.size = get32(raw + at + 1);
        e.date = get32(raw + at + 5);
        memcpy(e.name, raw + at + 10, raw[at + 9]);
        e.name[raw[at + 9]] = 0;
        at += 10 + raw[at + 9];
        if (bad_name(e.name) || find(e.name) >= 0 ||
            std::any_of(entry_, entry_ + i, [&](const Entry &o) { return o.used && o.place == e.place; })) {
            e = Entry();
            continue;  // one that is not right is left out, the others stay
        }
        e.used = true;
    }
    load_open();
    return true;
}

bool List::store_list()
{
    uint8_t *const raw = raw_;
    memcpy(raw, "QSL1", 4);
    size_t at = 5;
    int count = 0;
    for (const Entry &e : entry_) {
        if (!e.used) {
            continue;
        }
        const size_t length = strlen(e.name);
        raw[at] = e.place;
        put32(raw + at + 1, e.size);
        put32(raw + at + 5, e.date);
        raw[at + 9] = static_cast<uint8_t>(length);
        memcpy(raw + at + 10, e.name, length);
        at += 10 + length;
        count++;
    }
    raw[4] = static_cast<uint8_t>(count);
    put32(raw + at, qsid::crc32(raw, at));
    return store_->save(kList, raw, at + 4);
}

const char *List::fits(size_t size, size_t replaces)
{
    const size_t more = size > replaces ? size - replaces : 0;
    if (ask_free() < more + 2 * size + kListBytes) {
        return "The board is full. Delete a song first";
    }
    return nullptr;
}

const char *List::save(const char *name, const uint8_t *data, size_t size, uint32_t date, bool as_new)
{
    if (!loaded_) {
        return "The songs on the board are still being read. Try again in a moment";
    }
    if (const char *bad = bad_name(name)) {
        return bad;
    }
    if (size == 0) {
        return "The song could not be written";
    }
    int i = find(name);
    if (i >= 0 && as_new) {
        return "There is a song of that name already";
    }
    const bool fresh = i < 0;
    if (fresh) {
        i = static_cast<int>(std::find_if(entry_, entry_ + kMost, [](const Entry &e) { return !e.used; }) - entry_);
        if (i >= kMost) {
            return "The board keeps 64 songs. Delete one first";
        }
    }
    if (const char *full = fits(size, fresh ? 0 : entry_[i].size)) {
        return full;
    }
    Entry e = fresh ? Entry() : entry_[i];
    if (fresh) {
        e.place = static_cast<uint8_t>(free_place());
    }
    char file[24];
    path(e.place, file);
    if (!store_->save(file, data, size)) {
        return "The song could not be stored";
    }
    e.used = true;
    e.size = static_cast<uint32_t>(size);
    e.date = date;
    put_name(e.name, name);  // as it was typed this time
    const Entry was = entry_[i];
    entry_[i] = e;
    if (!store_list()) {
        entry_[i] = was;
        if (fresh) {
            store_->drop(file);
        }
        return "The list of songs could not be stored";
    }
    ask_free();
    return nullptr;
}

const char *List::rename(const char *from, const char *to)
{
    const int i = find(from);
    if (i < 0) {
        return "There is no song of that name";
    }
    if (const char *bad = bad_name(to)) {
        return bad;
    }
    const int other = find(to);
    if (other >= 0 && other != i) {
        return "There is a song of that name already";
    }
    const Entry was = entry_[i];
    put_name(entry_[i].name, to);
    if (!store_list()) {
        entry_[i] = was;
        return "The list of songs could not be stored";
    }
    return nullptr;
}

const char *List::duplicate(const char *name, char (&made)[kName], uint8_t *data, size_t room)
{
    size_t size = 0;
    if (const char *problem = read(name, data, room, size)) {
        return problem;
    }
    const Entry &e = entry_[find(name)];
    for (int n = 2; n < 1000; n++) {
        char tail[8];
        snprintf(tail, sizeof tail, " %d", n);
        size_t keep = std::min(strlen(e.name), kName - 1 - strlen(tail));
        while (keep > 0 && (static_cast<uint8_t>(e.name[keep]) & 0xC0) == 0x80) {
            keep--;  // not in the middle of a character
        }
        snprintf(made, kName, "%.*s%s", static_cast<int>(keep), e.name, tail);
        if (find(made) < 0) {
            return save(made, data, size, e.date, true);
        }
    }
    return "There are too many copies of that song";
}

const char *List::remove(const char *name)
{
    const int i = find(name);
    if (i < 0) {
        return "There is no song of that name";
    }
    const Entry was = entry_[i];
    entry_[i] = Entry();
    if (!store_list()) {
        entry_[i] = was;
        return "The list of songs could not be stored";
    }
    char file[24];
    path(was.place, file);
    store_->drop(file);  // if it stays, the next song at that place writes over it
    ask_free();
    return nullptr;
}

const char *List::read(const char *name, uint8_t *to, size_t room, size_t &size)
{
    const int i = find(name);
    if (i < 0) {
        return "There is no song of that name";
    }
    char file[24];
    path(entry_[i].place, file);
    if (store_->read(file, to, room, size) != Store::Is::There || size == 0) {
        return "The song could not be read";
    }
    return nullptr;
}

void List::open_bytes(const char *name, uint8_t (&out)[kOpenBytes]) const
{
    memset(out, 0, sizeof out);
    memcpy(out, "QSO2", 4);
    const int i = *name ? find(name) : -1;
    if (i >= 0) {
        put32(out + 4, entry_[i].size);
        put32(out + 8, entry_[i].date);
        memcpy(out + 12, entry_[i].name, strnlen(entry_[i].name, kName - 1));
        for (int track = 0; track < band::kTracks; track++) {
            put32(out + kOpenSound + 4 * track, sound_[track]);
        }
    }
    put32(out + sizeof out - 4, qsid::crc32(out, sizeof out - 4));
}

void List::set_open(const char *name, const uint32_t *sound)
{
    for (int i = 0; i < band::kTracks; i++) {
        sound_[i] = sound ? sound[i] : *name ? sound_[i] : kUnknown;
    }
    uint8_t now[kOpenBytes];
    open_bytes(name, now);
    if (memcmp(now, open_, sizeof now) != 0 && store_->save(kOpen, now, sizeof now)) {
        memcpy(open_, now, sizeof now);
    }
}

// The songs of the list have been read
void List::load_open()
{
    uint8_t now[kOpenBytes];
    size_t size = 0;
    was_open_ = -1;
    if (store_->read(kOpen, open_, sizeof open_, size) != Store::Is::There || size != sizeof open_ || open_[12 + kName - 1]) {
        memset(open_, 0, sizeof open_);
        return;
    }
    const char *const name = reinterpret_cast<const char *>(open_ + 12);
    for (int i = 0; i < band::kTracks; i++) {
        sound_[i] = get32(open_ + kOpenSound + 4 * i);
    }
    open_bytes(name, now);
    if (*name && memcmp(now, open_, sizeof now) == 0) {
        was_open_ = find(name);
    } else {
        std::fill_n(sound_, band::kTracks, kUnknown);
    }
}

void List::load_copy(int place)
{
    Copy &c = copy_[place];
    c = Copy();
    uint8_t head[kCopyHead];
    size_t size = 0;
    if (store_->read(copy_path(place), head, sizeof head, size) != Store::Is::There) {
        return;
    }
    if (size == kCopyHead && memcmp(head, "QSC1", 4) == 0 && qsid::crc32(head, kCopyHead - 4) == get32(head + kCopyHead - 4)) {
        char name[kName] = {};
        memcpy(name, head + 13, std::min<size_t>(head[12], kName - 1));
        put_name(c.name, bad_name(name) ? "" : name);
        c.id = std::max<uint32_t>(get32(head + 4), 1);
        next_id_ = std::max(next_id_, c.id + 1);
    } else if (place == 0 && size > 4 && memcmp(head, "MThd", 4) == 0) {
        char name[kName] = {};
        size_t length = 0;
        const bool named = store_->read(kCopyName, reinterpret_cast<uint8_t *>(name), sizeof name - 1, length) == Store::Is::There;
        put_name(c.name, named && !bad_name(name) ? name : "");
        c.id = 1;
        old_copy_ = true;
    }
}

bool List::keep_copy(int place, const char *name, uint8_t *data, size_t size)
{
    if (size == 0 || ask_free() < size + kCopyHead + kListBytes) {
        return false;
    }
    Copy &c = copy_[place];
    const uint32_t id = next_id_;
    memmove(data + kCopyHead, data, size);  // mostly a few KB
    memset(data, 0, kCopyHead);
    memcpy(data, "QSC1", 4);
    put32(data + 4, id);
    put32(data + 8, static_cast<uint32_t>(size));
    data[12] = static_cast<uint8_t>(strnlen(name, kName - 1));
    memcpy(data + 13, name, data[12]);
    put32(data + kCopyHead - 4, qsid::crc32(data, kCopyHead - 4));
    const bool ok = store_->save(copy_path(place), data, size + kCopyHead);
    memmove(data, data + kCopyHead, size);
    if (!ok) {
        return false;
    }
    put_name(c.name, name);
    c.id = id;
    next_id_++;
    if (place == 0 && old_copy_) {
        old_copy_ = false;
        store_->drop(kCopyName);
    }
    ask_free();
    return true;
}

bool List::read_copy(int place, uint8_t *to, size_t room, size_t &size)
{
    if (!copy_[place].id || store_->read(copy_path(place), to, room, size) != Store::Is::There) {
        return false;
    }
    if (place == 0 && old_copy_) {
        return size > 0;
    }
    if (size <= kCopyHead || get32(to + 8) != size - kCopyHead) {
        return false;  // not all of it
    }
    size -= kCopyHead;
    memmove(to, to + kCopyHead, size);
    return true;
}

void List::drop_copy(int place)
{
    if (copy_[place].id) {
        store_->drop(copy_path(place));
        ask_free();
    }
    if (place == 0 && old_copy_) {
        old_copy_ = false;
        store_->drop(kCopyName);
    }
    copy_[place] = Copy();
}

void List::list(Json &j)
{
    const Entry *order[kMost];
    int count = 0;
    for (const Entry &e : entry_) {
        if (e.used) {
            order[count++] = &e;
        }
    }
    std::sort(order, order + count, [](const Entry *a, const Entry *b) {
        for (const char *x = a->name, *y = b->name;; x++, y++) {
            if (lower(*x) != lower(*y) || !*x) {
                return lower(*x) < lower(*y);
            }
        }
    });
    j.arr("songs");
    for (int i = 0; i < count; i++) {
        j.obj().str("name", order[i]->name).num("size", order[i]->size).num("date", order[i]->date).end_obj();
    }
    j.end_arr();
    j.num("free", static_cast<long long>(ask_free()));
    if (unread_ || lost_) {
        j.str("error", unread_ ? "The list of songs on the board could not be read, so it starts empty. Their files stay until songs are saved in their places"
                               : "The list of songs on the board was broken, so it starts empty. Their files stay until songs are saved in their places");
    }
}

}  // namespace song_list
