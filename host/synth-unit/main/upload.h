/*
 * upload.h
 * Description: how long a firmware update may take to arrive, and that a second one cannot cut into
 *              one that is installed
 * Status: complete, tested on a PC by tests/upload_test.cpp
 * Required: nothing but the C++ library
 *
 * The page has one server task. A sender that drips a byte now and then would hold it for as long as
 * it likes, and while it does the synth takes no invitation into a band and does not look for its
 * main board. So a request gets a time limit from its length, as on the SID (Patience in
 * host/esp32-web/main/timing.h). Anyone on the network can still start one request after the other.
 *
 * Taken from upload.h of the MIDI bridge, which is on its branch lane/midi and not on main yet.
 * Once both are on main, one copy should go, with the framework of docs/plan.md.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

class Upload {
public:
    static constexpr int64_t kStart = 15000000;
    static constexpr int64_t kBytesPerSecond = 20000;  // slower than any usable Wi-Fi
    static constexpr int64_t kRestartAfter = 1000000;   // for the page to get its answer
    static constexpr int kTimeout = -3;  // what recv() returns when one read waited too long

    // A new one of so many bytes. False once one is installed, for the board restarts into that one
    bool begin(int64_t now, size_t bytes)
    {
        if (installed_) {
            return false;
        }
        until_ = now + kStart + static_cast<int64_t>(bytes) * 1000000 / kBytesPerSecond;
        return true;
    }
    bool in_time(int64_t now) const { return now < until_; }

    // len bytes into to. recv(to, n) gives the number read, 0 or less for an end, or kTimeout. now()
    // is the time in microseconds. False if the other end went away or took too long
    template <class Recv, class Clock>
    bool read(Recv &&recv, Clock &&now, uint8_t *to, size_t len)
    {
        size_t got = 0;
        while (got < len) {
            if (!in_time(now())) {
                return false;
            }
            const int n = recv(to + got, len - got);
            if (n == kTimeout) {
                continue;  // the limit above ends it
            }
            if (n <= 0) {
                return false;
            }
            got += static_cast<size_t>(n);
        }
        return true;
    }

    void installed(int64_t now)
    {
        installed_ = true;
        restart_at_ = now + kRestartAfter;
    }
    bool restart_due(int64_t now) const { return installed_ && now >= restart_at_; }

private:
    int64_t until_ = 0;
    int64_t restart_at_ = 0;
    bool installed_ = false;
};
