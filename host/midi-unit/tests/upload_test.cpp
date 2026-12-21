/*
 * upload_test.cpp
 * Description: a firmware update that drips, waits, comes quickly, or comes twice
 * Status: complete
 * Required: built and started by run.py. upload.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <string.h>

#include <vector>

#include "upload.h"

namespace {

constexpr int64_t kSecond = 1000000;
constexpr size_t kImage = 2 * 1024 * 1024;  // the size of an app slot
int g_failed = 0;

void check(bool good, const char *what)
{
    if (!good) {
        printf("FAIL %s\n", what);
        g_failed++;
    }
}

// One byte every 4 s, as somebody would send who wants to keep the bridge busy
void test_drip()
{
    Upload u;
    int64_t now = 0;
    check(u.begin(now, kImage), "an update is refused");
    std::vector<uint8_t> to(kImage);
    const int64_t most = Upload::kStart + static_cast<int64_t>(kImage) * kSecond / Upload::kBytesPerSecond + 4 * kSecond;
    // Without a limit it would go on for 97 days. The sender gives up long after the limit instead
    const auto drip = [&](uint8_t *, size_t) {
        now += 4 * kSecond;
        return now > 2 * most ? 0 : 1;
    };
    const bool done = u.read(drip, [&] { return now; }, to.data(), to.size());
    check(!done && now <= most, "an update that drips holds the page for ever");
}

// Nothing at all, each read waiting 5 s
void test_silent()
{
    Upload u;
    int64_t now = 0;
    u.begin(now, 4096);
    uint8_t to[4096];
    const auto silent = [&](uint8_t *, size_t) {
        now += 5 * kSecond;
        return now > 100 * kSecond ? 0 : Upload::kTimeout;  // without a limit, for ever
    };
    const bool done = u.read(silent, [&] { return now; }, to, sizeof to);
    check(!done && now <= Upload::kStart + 5 * kSecond, "an update that sends nothing holds the page for ever");
}

// Exactly as slow as README.md says it may be, in pieces of 1436 bytes, and each byte where it
// belongs. 2 MB take 105 s at 20 KB/s
void test_quick()
{
    Upload u;
    int64_t now = 0;
    check(u.begin(now, kImage), "an update is refused");
    std::vector<uint8_t> to(kImage);
    size_t sent = 0;
    const bool done = u.read(
        [&](uint8_t *p, size_t n) {
            const size_t k = n < 1436 ? n : 1436;
            now += static_cast<int64_t>(k) * kSecond / 20000;
            for (size_t i = 0; i < k; i++) p[i] = static_cast<uint8_t>((sent + i) * 7);
            sent += k;
            return static_cast<int>(k);
        },
        [&] { return now; }, to.data(), to.size());
    bool same = true;
    for (size_t i = 0; i < to.size(); i++) same = same && to[i] == static_cast<uint8_t>(i * 7);
    check(done && same, "an update that comes quickly is not taken whole");
}

void test_closed()
{
    Upload u;
    int64_t now = 0;
    u.begin(now, 4096);
    uint8_t to[4096];
    check(!u.read([](uint8_t *, size_t) { return 0; }, [&] { return now; }, to, sizeof to), "a closed connection counts as an update");
}

// The second one would be cut by the restart, and written over the one that is to start
void test_twice()
{
    Upload u;
    int64_t now = 10 * kSecond;
    check(u.begin(now, kImage), "an update is refused");
    check(!u.restart_due(now), "it restarts before anything is installed");
    u.installed(now);
    check(!u.restart_due(now + Upload::kRestartAfter / 2), "it restarts before the page has its answer");
    check(!u.begin(now + Upload::kRestartAfter / 2, kImage), "a second update is taken while the first waits for the restart");
    check(u.restart_due(now + Upload::kRestartAfter), "it does not restart into the new firmware");

    Upload failed;
    check(failed.begin(now, kImage), "an update is refused");
    check(failed.begin(now + kSecond, kImage) && !failed.restart_due(now + 9 * kSecond), "after one that failed no other is taken");
}

}  // namespace

int main()
{
    test_drip();
    test_silent();
    test_quick();
    test_closed();
    test_twice();
    printf("firmware updates: %s\n", g_failed ? "FAILED" : "all passed");
    return g_failed ? 1 : 0;
}
