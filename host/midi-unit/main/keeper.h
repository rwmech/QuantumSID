/*
 * keeper.h
 * Description: the bridge's part of the housekeeping of a unit: the switch between Solo and Band,
 *              kept in flash, and whether a key is held on the gear
 * Status: complete, not yet run on hardware
 * Required: instrument.h of host/esp32-web, gear.h, ESP-IDF 5.4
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
    bool holding() override;
    bool busy() override { return holding(); }
    void tick(bool, bool) override {}

private:
    bool band_ = false;  // Solo from the factory, like the SID
    bool stored_ = false;
};
