/*
 * util.cpp
 * Description: power-loss-safe file writing
 * Status: complete
 * Required: ESP-IDF 5.4, esp_littlefs mounted at /fs for the file helpers
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "util.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

bool write_file_atomic(const char *path, const void *data, size_t len)
{
    // "/fs/new" is emptied at boot, so a leftover from a power loss goes away.
    const char *base = strrchr(path, '/');
    const std::string tmp = std::string("/fs/new/") + (base ? base + 1 : path);
    FILE *f = fopen(tmp.c_str(), "wb");
    if (!f) {
        return false;
    }
    bool ok = fwrite(data, 1, len, f) == len;
    ok = fflush(f) == 0 && ok;
    ok = fsync(fileno(f)) == 0 && ok;
    ok = fclose(f) == 0 && ok;
    if (ok) {
        ok = rename(tmp.c_str(), path) == 0;
    }
    if (!ok) {
        unlink(tmp.c_str());
    }
    return ok;
}

bool read_file(const char *path, std::string &out, size_t max)
{
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size < 0 || static_cast<size_t>(st.st_size) > max) {
        return false;
    }
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    out.resize(static_cast<size_t>(st.st_size));
    const size_t got = out.empty() ? 0 : fread(&out[0], 1, out.size(), f);
    fclose(f);
    return got == out.size();
}
