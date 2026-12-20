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
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <string>

extern std::map<std::string, std::string> fake_files;  // by full path
// Hears of every file that is opened ('r') or written, removed or renamed ('w'), before it happens
inline std::function<void(const std::string &, char)> fake_access;
inline void fake_touch(const char *path, char how)
{
    if (fake_access) {
        fake_access(path, how);
    }
}

struct FakeDir {
    std::string folder;
    std::map<std::string, std::string>::const_iterator at;
    struct dirent entry;
};
struct FakeFile {  // to read only
    std::string data;
    size_t at;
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
inline FakeFile *fake_fopen(const char *path, const char *)
{
    fake_touch(path, 'r');
    const auto f = fake_files.find(path);
    return f == fake_files.end() ? nullptr : new FakeFile{f->second, 0};
}
inline size_t fake_fread(void *to, size_t size, size_t n, FakeFile *f)
{
    n = std::min(n, (f->data.size() - f->at) / size);
    memcpy(to, f->data.data() + f->at, n * size);
    f->at += n * size;
    return n;
}
inline int fake_fseek(FakeFile *f, long, int) { f->at = f->data.size(); return 0; }  // only ever to the end
inline long fake_ftell(FakeFile *f) { return static_cast<long>(f->at); }
inline int fake_fclose(FakeFile *f)
{
    delete f;
    return 0;
}
inline int fake_mkdir(const char *, int) { return 0; }
inline int FakeStat(const char *, struct FakeStat *) { return 0; }  // the folders are always there

#define FILE FakeFile
#define fopen fake_fopen
#define fread fake_fread
#define fseek fake_fseek
#define ftell fake_ftell
#define fclose fake_fclose
#define DIR FakeDir
#define opendir fake_opendir
#define readdir fake_readdir
#define closedir fake_closedir
#define unlink fake_unlink
#define rename fake_rename
#define mkdir fake_mkdir
#define stat FakeStat
#define strlcpy fake_strlcpy
