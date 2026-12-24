/*
 * song_list.h
 * Description: the songs kept on the main board: up to 64 MIDI files with a name each, and up to
 *              two recovery copies of songs that were not saved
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
#include <string.h>

#include "band_song.h"
#include "text.h"

namespace song_list {

constexpr int kMost = 64;
constexpr size_t kName = band::Song::kTitle;  // bytes of UTF-8 with the 0 at the end
constexpr size_t kListBytes = 5 + kMost * (10 + kName) + 4;
constexpr int kCopies = 2;
constexpr size_t kCopyHead = 64;  // in front of the MIDI file of a recovery copy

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

    explicit List(Store *store = nullptr) : store_(store) { memset(sound_, 0xFF, sizeof sound_); }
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

    // The recovery copies, each at a place from 0 to kCopies - 1. A copy and the name of its song,
    // "" for one without, are one file, so that the name can not be that of another song. Which copy
    // is of what, and which one may go for another, is for whoever keeps them, see Looping
    struct Copy {
        uint32_t id = 0;  // 0: none. Another one each time a copy is written, and the greater one is newer
        char name[kName] = {};
    };
    const Copy &copy(int place) const { return copy_[place]; }
    // data: with room for size + kCopyHead bytes, as it was afterwards. False if it
    // could not be stored, and the old one stays
    bool keep_copy(int place, const char *name, uint8_t *data, size_t size);
    bool read_copy(int place, uint8_t *to, size_t room, size_t &size);  // room: with kCopyHead too
    void drop_copy(int place);
    // Whether a copy of that size would fit now, as far as is known without asking the storage,
    // which takes long
    bool room_for_copy(size_t size) const { return free_ >= size + kCopyHead + kListBytes; }

    // The song that is open, "" for none, so that it is known after a restart. sound: how the loops of
    // each track sounded when it was opened or saved, a number of whoever keeps it, or kUnknown. Without
    // it that stays as it is, for a song that only has a new name. Written only if something in it is new
    static constexpr uint32_t kUnknown = 0xFFFFFFFF;
    void set_open(const char *name, const uint32_t *sound = nullptr);
    uint32_t open_sound(int track) const { return sound_[track]; }
    int was_open() const { return was_open_; }  // as load() found it. -1: none, or it is not that one any more,
                                                // or a firmware before wrote it, without the sound

    // "songs": [{"name", "size", "date"}, ...] by name, "free": bytes, and "error" in words if the
    // list was lost or could not be read
    void list(Json &j);

    static constexpr const char *kList = "/fs/s/list";
    static constexpr const char *kCopy = "/fs/s/copy.mid";  // place 0. Before there were two places, only
    static constexpr const char *kCopyName = "/fs/s/copy";  // the MIDI file, with its name in this one
    static constexpr const char *kCopy2 = "/fs/s/copy2.mid";
    static constexpr const char *kOpen = "/fs/s/open";

private:
    bool store_list();
    static void path(int place, char (&out)[24]);
    int free_place() const;
    const char *fits(size_t size, size_t replaces);
    static const char *copy_path(int place) { return place ? kCopy2 : kCopy; }
    void load_copy(int place);
    static constexpr size_t kOpenSound = 4 + 4 + 4 + kName, kOpenBytes = kOpenSound + 4 * band::kTracks + 4;
    void open_bytes(const char *name, uint8_t (&out)[kOpenBytes]) const;
    void load_open();
    size_t ask_free() { return free_ = store_->free_bytes(); }

    Store *store_;
    Entry entry_[kMost];
    bool loaded_ = false, lost_ = false, unread_ = false;
    int tries_ = 0;
    Copy copy_[kCopies];
    uint32_t next_id_ = 2;  // 1 is one from before there were ids
    bool old_copy_ = false;  // the one at place 0 has its name in kCopyName
    size_t free_ = 0;        // when it was last asked for
    uint8_t open_[kOpenBytes] = {};  // as it is stored
    uint32_t sound_[band::kTracks];  // of the song that is open, or kUnknown
    int was_open_ = -1;
    uint8_t raw_[kListBytes];  // the list as it is stored
};

}  // namespace song_list
