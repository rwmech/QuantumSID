/*
 * storage.h
 * Description: mounts the LittleFS partition that holds tunes, sounds and keyboard profiles
 * Status: complete
 * Required: ESP-IDF 5.4, esp_littlefs (submodule in components/)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace storage {

// Left free by tunes and their lengths, for sounds, knob maps and the order of the list
constexpr size_t kReserve = 32768;

// Mounts at /fs. A partition this firmware has never used is formatted. One that
// held data and no longer mounts is left alone, so nothing is lost without the
// user asking for it.
void start();
bool starting();  // start() is not done yet
bool ok();
bool failed();  // it was tried and does not open. Not the same as !ok(), which is also true while starting

// A file written as by write_file_atomic(), one removed, and one renamed. From any task, and
// nothing else writes in /fs: erase() waits until these are done.
// Before start() is done they fail without waiting.
bool save(const char *path, const void *data, size_t len);
bool drop(const char *path);
bool move(const char *from, const char *to);
bool make_folder(const char *path);  // true if it is there afterwards

bool erase();  // formats after the user confirmed it on the page. Stop the library first

// Counting the space in use reads the whole file system, so usage() gives the last count
// plus what was written and removed since.
void usage(size_t *total, size_t *used);
bool room(size_t bytes);  // whether that fits and leaves kReserve, going by usage()
// Counts if room() would say no and the last count is out of date, since what is added to it is
// too much rather than too little. That takes long, so call it before room() and before taking a lock.
void count_if_tight(size_t bytes);
void written(size_t bytes);
void removed(size_t bytes);
// Housekeeping task: counts again once `serial` has stopped moving for two seconds
void count_after_change(uint32_t serial);

}  // namespace storage
