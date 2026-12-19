/*
 * fake_files.h
 * Description: files in memory for the PC tests. Put in front of every source, so nothing real is touched
 * Status: complete, only what main/ uses in the tests
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

// The real ones first, then their names are taken over
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <map>
#include <string>

extern std::map<std::string, std::string> fake_files;  // by full path

struct FakeDir {
    std::string folder;
    std::map<std::string, std::string>::const_iterator at;
    struct dirent entry;
};
struct FakeStat {
    long st_size;
};

FakeDir *fake_opendir(const char *path);
struct dirent *fake_readdir(FakeDir *d);
int fake_closedir(FakeDir *d);
int fake_unlink(const char *path);
int fake_rename(const char *from, const char *to);
size_t fake_strlcpy(char *to, const char *from, size_t size);
inline int fake_mkdir(const char *, int) { return 0; }
inline int FakeStat(const char *, struct FakeStat *) { return 0; }  // the folders are always there

#define DIR FakeDir
#define opendir fake_opendir
#define readdir fake_readdir
#define closedir fake_closedir
#define unlink fake_unlink
#define rename fake_rename
#define mkdir fake_mkdir
#define stat FakeStat
#define strlcpy fake_strlcpy
