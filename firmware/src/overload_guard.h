// overload_guard.h
// Notices that rendering has been slower than real time for about a second. A
// tune can cause that, because the cost of a block depends on what its code does.
// Status: complete, tested in firmware/tests
// Required libraries: none
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cstdint>

class OverloadGuard {
public:
    // slack_us: how late the output can get before it just plays silence, which is
    // the length of all waiting blocks. Lateness beyond that is gone for good.
    constexpr OverloadGuard(uint32_t block_us, uint32_t slack_us)
        : block_us_(block_us), slack_us_(slack_us) {}

    // Takes the time one block took. Returns true, and starts again, when the work
    // has been behind without a break for kLimitUs.
    bool add(uint32_t work_us) {
        behind_us_ = work_us > block_us_ ? std::min(behind_us_ + std::min(work_us - block_us_, slack_us_), slack_us_)
                                         : behind_us_ - std::min(behind_us_, block_us_ - work_us);
        if (behind_us_ == 0) {
            late_for_us_ = 0;
            return false;
        }
        late_for_us_ += std::min(work_us, kLimitUs);
        if (late_for_us_ < kLimitUs) return false;
        reset();
        return true;
    }

    void reset() { behind_us_ = late_for_us_ = 0; }

    static constexpr uint32_t kLimitUs = 1'000'000;

private:
    const uint32_t block_us_;
    const uint32_t slack_us_;
    uint32_t behind_us_ = 0;
    uint32_t late_for_us_ = 0;
};
