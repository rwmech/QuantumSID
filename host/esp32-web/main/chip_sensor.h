/*
 * chip_sensor.h
 * Description: reads the temperature sensor of the ESP32-S3 with a time limit, in place of the
 *              function of ESP-IDF 5.4.0 that waits for it without one, see chip_sensor.cpp. What
 *              has to be decided is here, where the PC can test it
 * Status: complete, tested on a PC by tests/crash_test.cpp, not yet run on the boards
 * Required: none. No ESP-IDF
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * When the range changes, and to which one, follows
 * components/esp_hw_support/sar_periph_ctrl_common.c of ESP-IDF 5.4.0,
 * whose own lines are:
 *
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include <stdint.h>

// Asks ready() until it says yes, for as long as limit in the units of clock(), which may come round.
// took is how long that was
template <class Ready, class Clock>
bool wait_for(Ready ready, Clock clock, uint32_t limit, uint32_t &took)
{
    const uint32_t from = clock();
    for (;;) {
        const bool yes = ready();
        took = clock() - from;
        if (yes || took >= limit) {
            return yes;
        }
    }
}

// The sensor measures in one of five ranges, and the range is part of the sum. Chip is the hardware:
//   bool measure(int range, int &degrees)  false if the sensor did not answer in time
//   void use(int range)                    also waits until it has settled
//   int low(int range), int high(int range)
// The numbers of the ranges are those of ESP-IDF: 0 is the hottest, 4 the coldest, 2 is -10 to 80.
template <class Chip>
class SensorReader {
public:
    // After an answer that did not come, this many calls get the last value without a wait. Counted
    // and not timed, so that no clock is needed. The Wi-Fi asks once a second, an open page as well
    static constexpr int kRest = 60;
    static constexpr int kNeverRead = 40;  // about what the boards have. For the Wi-Fi, no page shows it

    // changed may be null: whether the range is another one now
    int read(Chip &chip, bool *changed)
    {
        if (changed) {
            *changed = false;
        }
        stale_ = true;
        if (rest_ > 0) {
            rest_--;
            return last_;
        }
        int degrees = 0;
        if (!ask(chip, degrees)) {
            return last_;
        }
        if (!settled_ || degrees < chip.low(settled_range_) || degrees > chip.high(settled_range_)) {
            range_ = settled_range_ = best(chip, degrees);
            settled_ = true;
            chip.use(range_);
            if (changed) {
                *changed = true;
            }
            int again = 0;
            if (ask(chip, again)) {
                degrees = again;
            }  // or what the range before gave, which is less exact and still measured
        }
        stale_ = false;
        return last_ = degrees;
    }

    // The driver of ESP-IDF has set the range itself
    void range_is(int range)
    {
        if (range >= 0 && range <= 4) {
            range_ = range;
        }
    }

    uint32_t missed() const { return missed_; }  // answers that did not come in time
    bool stale() const { return stale_; }        // what read() gave last is an old value

private:
    bool ask(Chip &chip, int &degrees)
    {
        if (chip.measure(range_, degrees)) {
            return true;
        }
        missed_++;
        rest_ = kRest;
        return false;
    }

    static int best(Chip &chip, int degrees)
    {
        return degrees >= chip.high(1) ? 0 : degrees >= chip.high(2) ? 1 : degrees <= chip.low(3) ? 4 : degrees <= chip.low(2) ? 3 : 2;
    }

    int range_ = 2;          // what the sensor is set to
    int settled_range_ = 2;  // what was chosen here
    bool settled_ = false;
    int last_ = kNeverRead;
    int rest_ = 0;
    bool stale_ = true;
    uint32_t missed_ = 0;
};

namespace chip_sensor {

struct Figures {
    uint32_t missed;   // answers that did not come in time, since the start
    uint32_t longest;  // microseconds for the slowest answer that did come
    bool stale;        // the temperature that was given last is an old one, see SensorReader
};
Figures figures();

#ifdef QSID_FAULT_TEST
void withhold(bool on);  // as if the sensor never answered
#endif

}  // namespace chip_sensor
