/*
 * song_list.h
 * Description: the songs kept on the main board: up to 64 MIDI files with a name each, and one
 *              recovery copy of a song that was not saved
 * Status: complete
 * Required: common/band_song.h, common/qsid_crc.h, main/text.h
 *
 * No hardware in here: the files go through Store, so that the PC tests run it with files in
 * memory. Names come from the page and are never part of a path: a song is "/fs/s/N.mid" with N
 * its place, and the names are in "/fs/s/list". Only from the task of the web server.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "band_song.h"
#include "text.h"

namespace song_list {

constexpr int kMost = 64;
constexpr size_t kName = band::Song::kTitle;  // bytes of UTF-8 with the 0 at the end
constexpr size_t kListBytes = 5 + kMost * (10 + kName) + 4;

class Store {
public:
    virtual ~Store() = default;
    enum class Is : uint8_t { There, None, Broken };
    virtual Is read(const char *path, uint8_t *to, size_t room, size_t &size) = 0;
    virtual bool save(const char *path, const void *data, size_t size) = 0;  // all of it or nothing
    virtual bool drop(const char *path) = 0;
    virtual size_t free_bytes() = 0;
};

class List {
public:
    struct Entry {
        bool used = false;
        uint8_t place = 0;  // of its file
        uint32_t size = 0, date = 0;  // date: seconds since 1970, as the page said it
        char name[kName] = {};
    };

    explicit List(Store *store = nullptr) : store_(store) {}
    void use(Store &store) { store_ = &store; }

    // Reads the list once the files are there: false if they are not yet. A list that is broken
    // counts as empty and lost() says so. Its files stay until songs are saved in their place.
    // One that can not be read kTries times, which the board tries 5 s apart, counts as empty too,
    // and unread() says so, so that the songs do not wait for it for ever
    static constexpr int kTries = 12;
    bool load();
    bool lost() const { return lost_; }
    bool unread() const { return unread_; }
    bool loaded() const { return loaded_; }

    // Null if the name may be used: 1 to 47 bytes of UTF-8, no control characters, no space or dot
    // at either end
    static const char *bad_name(const char *name);
    int find(const char *name) const;  // ignoring case, -1 if there is none
    const Entry &entry(int i) const { return entry_[i]; }

    // Null, or what is wrong in words. as_new: refused if the name is taken, else it replaces the
    // song of that name. Refused if less than two copies of it would be left free afterwards
    const char *save(const char *name, const uint8_t *data, size_t size, uint32_t date, bool as_new);
    const char *rename(const char *from, const char *to);
    // "Name 2" and so on. work: room for the file while it is copied
    const char *duplicate(const char *name, char (&made)[kName], uint8_t *work, size_t room);
    const char *remove(const char *name);
    const char *read(const char *name, uint8_t *to, size_t room, size_t &size);

    // The recovery copy: of the song called name, "" for one without a name
    bool keep_copy(const char *name, const uint8_t *data, size_t size);
    const char *copy_of() const { return has_copy_ ? copy_name_ : nullptr; }
    bool read_copy(uint8_t *to, size_t room, size_t &size);
    void drop_copy();

    // "songs": [{"name", "size", "date"}, ...] by name, "free": bytes, and "error" in words if the
    // list was lost or could not be read
    void list(Json &j);

    static constexpr const char *kList = "/fs/s/list";
    static constexpr const char *kCopy = "/fs/s/copy.mid";
    static constexpr const char *kCopyName = "/fs/s/copy";

private:
    bool store_list();
    static void path(int place, char (&out)[24]);
    int free_place() const;
    const char *fits(size_t size, size_t replaces);

    Store *store_;
    Entry entry_[kMost];
    bool loaded_ = false, lost_ = false, unread_ = false;
    int tries_ = 0;
    bool has_copy_ = false;
    char copy_name_[kName] = {};
    uint8_t raw_[kListBytes];  // the list as it is stored
};

}  // namespace song_list
