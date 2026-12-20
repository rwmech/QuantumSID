/*
 * keeper.h
 * Description: the synth's part of the housekeeping of a unit: the switch between Solo and Band,
 *              kept in flash, and whether a key is held or something else is heard
 * Status: complete, tested on a PC by tests/band_test.cpp. Not yet run on hardware
 * Required: instrument.h of host/esp32-web, synth.h, ESP-IDF 5.4
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "instrument.h"

class Keeper : public unit::Keeper {
public:
    void load();  // after nvs_flash_init(), before unit::network()

    bool band() override;
    void set_band(bool on) override;
    void store_now() override;
    bool holding() override;  // keys or the pedal, of the band or of a keyboard here
    bool busy() override;     // that, a demo or a load test
    void tick(bool, bool) override {}

private:
    bool band_ = false;  // Solo from the factory, like the SID
    bool stored_ = false;
};
