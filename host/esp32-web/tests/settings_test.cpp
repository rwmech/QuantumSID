/*
 * settings_test.cpp
 * Description: PC tests for settings.cpp: what the module is told of the volume and of Silent
 * Status: complete for those two
 * Required: tests/stub, tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "settings.h"

#include "app.h"
#include "qsid_protocol.h"
#include "status_light.h"
#include "test.h"

int64_t fake_time = 1000000;
int fake_locks = 0;
int fake_held = 0;

namespace app {
void changed() {}
void wake_sound() {}
}  // namespace app
namespace status_light {
void brightness(int) {}
}  // namespace status_light

namespace {
constexpr uint32_t kVolume = 1u << qsid::CFG_VOLUME;
int volume() { return settings::module_value(qsid::CFG_VOLUME); }
}  // namespace

TEST(silent_is_heard_and_leaves_the_volume)
{
    settings::start();
    CHECK((settings::take_module_changes() & kVolume) == 0);  // the module has its own until one is chosen
    CHECK(settings::set(Set::Silent, 1));
    CHECK_EQ(settings::take_module_changes(), kVolume);
    CHECK_EQ(volume(), 0);
    settings::mark_all_for_module();  // it has started again
    CHECK(settings::take_module_changes() & kVolume);
    settings::lift_volume(20);
    CHECK_EQ(volume(), 0);
    settings::lift_volume(0);
    CHECK_EQ(settings::get(Set::Volume), kStartVolume);
    CHECK(settings::set(Set::Volume, 90));
    CHECK_EQ(volume(), 0);
    settings::take_module_changes();
    CHECK(settings::set(Set::Silent, 0));
    CHECK_EQ(settings::take_module_changes(), kVolume);
    CHECK_EQ(volume(), 90);
    CHECK(!settings::set(Set::Silent, 2));
}
