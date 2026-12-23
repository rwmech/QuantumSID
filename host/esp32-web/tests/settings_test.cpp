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
#include "cJSON.h"
#include "esp_idf.h"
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

TEST(settings_change_is_all_or_nothing)
{
    // The main board's /api/settings: a bad skin beside a good light must change neither
    settings::start();
    const Set ours[] = {Set::Light, Set::Skin};
    const int light = settings::get(Set::Light);
    const int skin = settings::get(Set::Skin);
    const auto change = [&](const char *json) {
        cJSON *body = cJSON_Parse(json);
        const char *said = settings::change(body, ours, 2);
        cJSON_Delete(body);
        return said;
    };
    CHECK(change("{\"light\":50,\"skin\":99}") != nullptr);
    CHECK(change("{\"skin\":3,\"light\":-1}") != nullptr);
    CHECK(change("{\"light\":50,\"volume\":10}") != nullptr);
    CHECK(change("{\"light\":50,\"skin\":2.5}") != nullptr);
    CHECK(change("{\"light\":50,\"skin\":\"3\"}") != nullptr);
    CHECK(change("{}") != nullptr);
    CHECK_EQ(settings::get(Set::Light), light);
    CHECK_EQ(settings::get(Set::Skin), skin);
    CHECK(change("{\"light\":50,\"skin\":3}") == nullptr);
    CHECK_EQ(settings::get(Set::Light), 50);
    CHECK_EQ(settings::get(Set::Skin), 3);
    CHECK(change("{\"skin\":0}") == nullptr);
    CHECK_EQ(settings::get(Set::Skin), 0);
    CHECK_EQ(settings::get(Set::Light), 50);
}

TEST(settings_that_could_not_be_saved_are_tried_again)
{
    settings::start();
    fake_nvs = false;
    CHECK(settings::set(Set::SongLength, 77));
    fake_time += 3000000;
    settings::save_if_quiet();  // the memory does not open at this moment
    fake_nvs = true;
    settings::save_if_quiet();
    CHECK_EQ(fake_numbers.count("songlength"), 0);  // not at once, but after two quiet seconds
    fake_time += 3000000;
    settings::save_if_quiet();
    CHECK_EQ(fake_numbers["songlength"], 77);
    CHECK(settings::set(Set::SongLength, 78));
    fake_nvs_full = true;
    fake_time += 3000000;
    settings::save_if_quiet();
    CHECK_EQ(fake_numbers["songlength"], 77);
    fake_nvs_full = false;
    fake_time += 3000000;
    settings::save_if_quiet();
    CHECK_EQ(fake_numbers["songlength"], 78);
    fake_nvs = false;
}
