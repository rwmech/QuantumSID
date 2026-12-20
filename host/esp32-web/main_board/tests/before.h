/*
 * before.h
 * Description: firmware that is on boards already, so that the tests can play with it: the SID unit
 *              of e5c5b7e and the main board of 7fece48. run.py takes the code out of git and gives
 *              it other names, before_sid.cpp and before_main.cpp put it behind these functions
 * Status: complete for before_test.cpp
 * Required: run.py
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include <memory>
#include <string>
#include <vector>

namespace before {

using Bytes = std::vector<uint8_t>;

class Sid {
public:
    virtual ~Sid() = default;
    virtual void received(bool to_all, const Bytes &frame, int64_t now) = 0;
    virtual void sent(bool arrived) = 0;
    virtual void tick(int64_t now) = 0;
    virtual void restart(int64_t now) = 0;  // it remembers its band
    virtual bool in(int64_t now) const = 0;
    virtual bool removed() const = 0;  // what its page says
    virtual int place() const = 0;
    virtual int sounds() const = 0;
    std::vector<Bytes> out;
};
// It has chosen that main board on its own page
std::unique_ptr<Sid> sid(const uint8_t id[6], const uint8_t main[6], const char *hotspot, int64_t now);

// What a main board of then stores for a band of two, id and the same with the last byte one higher.
// The second is chosen, the tempo is 93
Bytes kept(const uint8_t id[6]);
// What it makes of that: how many units, 0 if it takes nothing, and the name of the first one
int reads(const Bytes &kept, int &chosen, std::string &first);
// Its knobs: 74 for setting 4105 of unit 2, 75 for the tempo, pad 36 for the tune of unit 1, and
// pad 37 chooses unit 5
Bytes mapped();

}  // namespace before
