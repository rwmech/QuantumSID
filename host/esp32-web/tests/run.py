# run.py
# Description: builds and runs the PC tests of the web player, or proves that they can fail
# Status: complete, add a line to BUGS with every new test
# Required: Python 3.7 or later, a C++17 g++, and cJSON from ESP-IDF, found where PlatformIO put it
# Usage: python tests/run.py [--bugs] [--jobs 3] [--part K/N] [--cxx g++] [--cjson folder] [name filter]
#
# --bugs plants one bug at a time in a copy and checks that the named test goes red. Nothing
# in the source tree is changed. Work files go to .pio/tests. All 646 took 15 minutes in three
# copies of the tree with --jobs 1 --part K/3 each: each line is printed as soon as it is known.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import concurrent.futures
import glob
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
TOP = os.path.dirname(os.path.dirname(PROJECT))
WORK = os.path.join(PROJECT, ".pio", "tests")
MAIN = os.path.join(PROJECT, "main")
SOURCES = ["band_ear.cpp", "band_radio.cpp", "band_unit.cpp", "demo.cpp", "length.cpp", "mapping.cpp", "midi.cpp", "portal.cpp", "profile.cpp", "text.cpp",
           "../main_board/conductor.cpp", "../main_board/knobs.cpp"]
# A second program for this test, with more of the board in it and files in memory
BOARD_TEST = "board_test.cpp"
# And a third for the real settings.cpp, which the other two replace
SETTINGS_TEST = "settings_test.cpp"
# And one for the real player.cpp, with a library and a module of its own
PLAYER_TEST = "player_test.cpp"
BOARD_SOURCES = SOURCES + ["lengths.cpp", "library.cpp", "mutes.cpp", "offers.cpp", "profiles.cpp", "sound.cpp", "storage.cpp"]
# The real thing, as main/CMakeLists.txt builds it: without reSID
ENGINE = ["c64.cpp", "player.cpp", "psid.cpp", "silent_sid.cpp", "tune_length.cpp"]
FLAGS = ["-std=c++17", "-O1", "-DQSID_NO_RESID"]

# (test that must fail, file in main/, original text, text with the bug)
BUGS = [
    ("json_leaves_out_what_is_not_utf8", "text.cpp", "            if (n) {\n                out_.append(s, n);",
     "            if (!n) {\n                out_ += *s;\n            } else {\n                out_.append(s, n);"),
    ("json_keeps_every_valid_character", "text.cpp", "            if (n) {", "            if (n == 2) {"),
    ("a_song_keeps_the_sounds_of_the_sid", "offers.cpp", '{16, band::SETTING_CHOICE, 0, 2, "Chip model"', '{16, band::SETTING_LEVEL, 0, 2, "Chip model"'),
    ("settings_change_is_all_or_nothing", "settings.cpp", "        any = true;\n    }\n    if (!any) {", "        any = true;\n        set(static_cast<Set>(id), v->valueint);\n    }\n    if (!any) {"),
    ("band_net_keeps_the_hotspot_of_who_chose", "band_net.h", "hotspot_ = hotspot_ && !in.associated;", ""),
    ("band_net_joins_the_main_board", "band_net.h", "            lost_ = true;\n            try_at_", "            try_at_"),
    ("band_net_joins_again_while_the_main_board_is_heard", "band_net.h", " || in.now < try_at_", ""),
    ("band_net_joins_again_while_the_main_board_is_heard", "band_net.h", "(in.dropped && !near && !patient_)", "(in.dropped && !there && !patient_)"),
    ("band_net_joins_again_while_the_main_board_is_heard", "band_net.h", "std::clamp(2 * wait_, kFirstWait, kMostWait)", "kFirstWait"),
    ("band_net_joins_again_while_the_main_board_is_heard", "band_net.h", "in.now - in.heard < kNear", "in.now - in.heard < kFresh"),
    ("band_net_does_not_try_while_a_key_is_held", "band_net.h", "in.holding || ", ""),
    ("band_net_follows_to_another_channel", "band_net.h", "const bool near = ", "const bool near = true || "),
    ("band_net_keeps_its_own_network_off_while_the_main_board_is_heard", "band_net.h", "(near ? kHeardAlone : kSilent)", "kSilent"),
    ("band_net_keeps_its_own_network_off_while_the_main_board_is_heard", "band_net.h", "(near ? kHeardAlone : kSilent)", "(near ? 10 * kHeardAlone : kSilent)"),
    ("band_net_joins_again_soon_after_it_was_in", "band_net.h", "                linked_ = in.now;\n                expect(in.now);\n", "                linked_ = in.now;\n"),
    ("band_net_waits_for_keys_that_are_held", "band_net.h", "since_ = in.now;  // a key", "fail(in.now, retry_);  // a key"),
    ("band_net_waits_for_keys_that_are_held", "band_net.h", "in.now - linked_ + kJoin <= kHeardAlone", "true"),
    ("band_net_is_reachable_when_the_main_board_does_not_work", "band_net.h", "        tried_ = tried_ || near;", "        tried_ = tried_;"),
    ("band_net_waits_for_keys_that_are_held", "band_net.h", "        tried_ = tried_ || near;", "        tried_ = true;"),
    ("the_shared_clock_runs_on_without_the_network", "band_heal.h", "        return known_ && now - read_at_", "        return raw && known_ && now - read_at_"),
    ("the_shared_clock_runs_on_without_the_network", "band_heal.h", " && now - read_at_ < kGoesOn", ""),
    ("the_shared_clock_does_not_believe_a_wrong_reading", "band_heal.h", "            if (now - doubt_at_ < kSettle) {", "            if (false) {"),
    ("the_shared_clock_does_not_believe_a_wrong_reading", "band_heal.h", "!doubt_ || !near(offset, other_)", "!doubt_"),
    ("the_shared_clock_does_not_believe_a_wrong_reading", "band_heal.h", "now - doubt_at_ < kSettle", "true"),
    ("the_shared_clock_starts_again_with_the_main_board", "band_heal.h", "if (old_ && now < old_until_ && near(offset, old_offset_)) {", "if (false) {"),
    ("the_shared_clock_starts_again_with_the_main_board", "band_heal.h", "old_ && now < old_until_", "old_"),
    ("the_shared_clock_starts_again_with_the_main_board", "band_heal.h", "if (jumped_ && now - jumped_at_ < kOld) {", "if (false) {"),
    ("a_radio_that_does_not_send_starts_again", "band_heal.h", "            good_ = in.now;\n", ""),
    ("a_radio_that_works_is_left_alone", "band_heal.h", "linked_ = in.linked ? linked_ : in.now;", ""),
    ("a_radio_that_does_not_send_starts_again", "band_heal.h", "deaf || mute || ", "deaf || "),
    ("a_radio_that_does_not_send_starts_again", "band_heal.h", "(in.runs ? kEvery : kAgain)", "kAgain"),
    ("a_radio_that_hears_nothing_starts_again", "band_heal.h", "deaf || mute || ", "mute || "),
    ("a_radio_that_hears_nothing_starts_again", "band_heal.h", "std::max(linked_, in.heard)", "in.heard"),
    ("a_radio_that_did_not_start_is_tried_again", "band_heal.h", "(in.runs ? kEvery : kAgain)", "kEvery"),
    ("a_radio_that_did_not_start_is_tried_again", "band_heal.h", " || !in.runs)", ")"),
    ("band_unit_comes_back_after_a_gap", "band_unit.cpp", "        gaps_++;\n", ""),
    ("band_unit_counts_no_gap_while_the_main_board_is_off", "band_unit.cpp", "            heard_ = 0;  // it was off, which is no gap of the radio\n", ""),
    ("band_unit_counts_no_gap_while_the_main_board_is_off", "band_unit.cpp", "            host_.new_clock();\n", ""),
    ("band_unit_goes_on_after_its_radio_restarted", "band_unit.cpp", "!flies(band::MSG_TUNE_STATE);\n    flights_ = 0;\n", "!flies(band::MSG_TUNE_STATE);\n"),
    ("band_unit_tells_what_went_back_while_the_word_got_lost", "band_unit.cpp", "arrived ? flying_[i].value : kNoValue", "arrived ? flying_[i].value : told_[flying_[i].row]"),
    ("band_unit_tells_what_went_back_while_the_word_got_lost", "band_unit.cpp", "        tune_told_ = tune_flying_;\n        knows_tune_ = in_ && arrived;\n", "        if (arrived) {\n            tune_told_ = tune_flying_;\n            knows_tune_ = in_;\n        }\n"),
    ("band_unit_tells_what_went_back_while_the_word_got_lost", "band_unit.cpp", "        told_[flying_[i].row] = kNoValue;  // see sent()\n", ""),
    ("band_unit_tells_what_went_back_while_the_word_got_lost", "band_unit.cpp", "    knows_tune_ = knows_tune_ && !flies(band::MSG_TUNE_STATE);\n", ""),
    ("radio_that_only_answers_late_is_not_started_again", "band_radio.cpp", "            if (!e.to_all) {\n", "            if (false) {\n"),
    ("radio_that_is_dead_is_noticed_with_units_in_the_band", "band_radio.cpp", "        g_count.full += err == ESP_ERR_ESPNOW_NO_MEM;\n", ""),
    ("radio_that_is_dead_is_noticed_with_units_in_the_band", "band_radio.cpp", "    if (tell) {\n", "    if (tell) {\n        g_count.failed += !arrived;\n"),
    ("the_band_before_is_told_by_a_radio_that_restarted", "band_unit.cpp", "    telling_ = false;\n    tell_plugged_", "    tell_plugged_"),
    ("band_net_opens_its_own_hotspot_without_a_main_board", "band_net.h", "        hotspot_ = true;\n", ""),
    ("band_net_opens_its_own_hotspot_without_a_main_board", "band_net.h", "(there || in.search)", "there"),
    ("band_net_does_not_leave_while_somebody_plays", "band_net.h", "!in.busy && ", ""),
    ("band_net_is_reachable_when_the_main_board_does_not_work", "band_net.h", "in.now - since_ >= kJoin || ", ""),
    ("band_net_is_reachable_when_the_main_board_does_not_work", "band_net.h", "in.now - std::max(in.heard, since_) >= kSilent || ", ""),
    ("band_net_is_reachable_when_the_main_board_does_not_work", "band_net.h", "fail(in.now, refused ? retry_ : 0);", "fail(in.now, 0);"),
    ("band_net_never_locks_anybody_out", "band_net.h", " || in.now - linked_ >= (near ? kHeardAlone : kSilent)", ""),
    ("band_net_keeps_the_hotspot_of_who_chose", "band_net.h", "        hotspot_ = hotspot;\n", "        hotspot_ = false;\n"),
    ("band_unit_finds_its_main_board", "band_unit.cpp", "        post(band::MSG_BYE, band::encode(bye, content()));\n", ""),
    ("band_unit_finds_its_main_board", "band_unit.cpp", "ok && w.place != 0", "ok"),
    ("band_unit_says_hello_again_with_its_address", "band_unit.cpp", "if (told_news_ != news_ && ", "if (false && "),
    ("band_unit_keeps_the_skin_of_the_band_and_answers_it", "band_unit.cpp", "v.at[i].value <= band::kMostSkin ? v.at[i].value : 0", "v.at[i].value"),
    ("band_unit_keeps_the_skin_of_the_band_and_answers_it", "band_unit.cpp", "skin_answer_ = host_.set_skin(static_cast<uint8_t>(skin)) || skin_answer_;", "host_.set_skin(static_cast<uint8_t>(skin));"),
    ("band_unit_keeps_the_skin_of_the_band_and_answers_it", "band_unit.cpp", "    if (on_ && !again) {\n        host_.set_skin(0);", "    if (false) {\n        host_.set_skin(0);"),
    ("band_unit_keeps_the_skin_when_its_main_board_starts_it_again", "band_unit.cpp", "stop(on_ && same(home.main, home_.main));", "stop();"),
    ("band_unit_keeps_the_skin_when_its_main_board_starts_it_again", "band_unit.cpp", "    if (on_ && !again) {\n        host_.set_skin(0);", "    if (on_) {\n        host_.set_skin(0);"),
    ("band_unit_keeps_the_skin_when_its_main_board_starts_it_again", "band_unit.cpp", "stop(on_ && same(home.main, home_.main));", "stop(on_);"),
    ("band_unit_tells_a_skin_set_on_its_own_page", "band_unit.cpp", "        skin_seen_ = skin;\n        skin_answer_ = true;\n", "        skin_seen_ = skin;\n"),
    ("band_unit_keeps_the_skin_of_the_band_and_answers_it", "band_unit.cpp", "    host_.set_skin(0);  // removed, or the band was for now only\n", ""),
    ("band_unit_keeps_the_skin_of_the_band_and_answers_it", "band_unit.cpp", "        skin_answer_ = skin_answer_ || (skin_flying_ && !arrived);\n", ""),
    ("band_unit_listens_to_its_own_main_board_only", "band_unit.cpp", " || !same(from, home_.main) || f.band", " || f.band"),
    ("band_unit_listens_to_its_own_main_board_only", "band_unit.cpp", " || f.band != home_.band) {", ") {"),
    ("band_unit_listens_to_its_own_main_board_only", "band_unit.cpp", "    if (!same(from, home_.main)) {", "    if (strcmp(h.ssid, home_.ssid) != 0) {"),
    ("band_unit_listens_to_its_own_main_board_only", "band_unit.cpp", "if (to_all != (f.type == band::MSG_BEAT))", "if (false)"),
    ("band_unit_is_played_over_a_bad_radio", "band_unit.cpp", "if (!(to_all ? all_ : ours_).take(f.seq)) {", "if (false) {"),
    ("band_unit_lets_go_when_the_radio_goes_quiet", "band_unit.cpp", "    keys_.tick(now, host_);\n", ""),
    ("band_unit_lets_go_when_the_radio_goes_quiet", "band_unit.cpp", " || run_ != h.run", ""),
    ("band_unit_lets_go_when_the_radio_goes_quiet", "band_unit.cpp", "    host_.left();\n", ""),
    ("band_unit_says_hello_to_a_main_board_that_does_not_know_it", "band_unit.cpp", "now - hello_at_ >= kHelloEvery && ", ""),
    ("band_unit_says_hello_to_a_main_board_that_does_not_know_it", "band_unit.cpp", "void BandUnit::end(Over why)\n{\n    if (in_) {\n        lose();\n    }\n", "void BandUnit::end(Over why)\n{\n"),
    ("band_unit_comes_back_after_a_gap", "band_unit.cpp", "heard_ - spoken_ >= kSilence", "false"),
    ("band_unit_passes_on_its_own_port", "band_unit.cpp", "    pass_on(now);\n", ""),
    ("band_unit_passes_on_its_own_port", "band_unit.cpp", "        out_.let_go();  // the one before is gone", "        ;  // the one before is gone"),
    ("band_unit_passes_on_its_own_port", "band_unit.cpp", "    tell_plugged_ = port_ != band::PORT_KEEP;\n}", "}"),
    ("band_unit_passes_on_its_own_port", "band_unit.cpp", "    } else if (type == band::MSG_MIDI) {\n        out_.sent(arrived);\n", "    } else if (type == band::MSG_MIDI) {\n"),
    ("band_unit_gives_back_its_port", "band_unit.cpp", "        out_.let_go();  // as the port does here\n", ""),
    ("the_switch_of_the_instrument_keeps_its_port", "band_unit.cpp", "host_.shares_port() ? asked_ :", "true ? asked_ :"),
    ("the_switch_of_the_instrument_keeps_its_port", "band_unit.cpp", "    allow_port();  // the switch may have moved on the page\n", ""),
    ("the_switch_of_the_instrument_keeps_its_port", "band_unit.cpp", "        tell_plugged_ = tell_plugged_ || opens;", "        tell_plugged_ = tell_plugged_;"),
    ("the_switch_of_the_instrument_keeps_its_port", "band_unit.cpp", "    in_ = false;\n    asked_ = band::PORT_KEEP;\n", "    in_ = false;\n"),
    ("the_switch_of_the_instrument_keeps_its_port", "band_unit.cpp", "            asked_ = port.use;\n", ""),
    ("every_setting_fits_into_the_list_of_a_band", "offers.cpp", "    {band::SET_SHARES_PORT, band::SETTING_SWITCH, 0, 1, \"Band uses the keyboard here\", What::Setting, of(Set::BandKeys)},\n", ""),
    ("band_unit_gives_back_its_port", "band_unit.cpp", "    use_port(band::PORT_KEEP);\n", ""),
    ("band_unit_gives_back_its_port", "band_unit.cpp", "    if (port_ == band::PORT_KEEP) {\n        return;\n    }\n    band::Keyboard k", "    band::Keyboard k"),
    ("band_unit_gives_back_its_port", "band_unit.cpp", "tell_plugged_ = port_ != band::PORT_KEEP;  // after each one", "tell_plugged_ = tell_plugged_;  // after each one"),
    ("band_unit_gives_back_its_port", "band_unit.cpp", "    if (use == port_) {\n        return;\n    }\n", ""),
    ("the_port_is_kept_until_the_main_board_asks", "port_copy.h", "return use == band::PORT_COPY || ends || learning();", "return true;"),
    ("the_port_is_kept_until_the_main_board_asks", "port_copy.h", " || ends || learning();", " || ends;"),
    ("the_port_is_kept_until_the_main_board_asks", "port_copy.h", " || ends || learning();", " || learning();"),
    ("the_port_is_kept_until_the_main_board_asks", "port_copy.h", "static_cast<uint8_t>(len > 1 ? msg[1] & 0x7f : 0)", "static_cast<uint8_t>(len > 1 ? msg[1] : 0)"),
    ("the_port_is_kept_until_the_main_board_asks", "port_copy.h", " || msg[0] >= 0xf0", ""),
    ("the_port_drops_what_waits_from_before", "port_copy.h", "        out_.store(in_.load(std::memory_order_acquire), std::memory_order_release);\n        full_.store(false", "        full_.store(false"),
    ("a_full_port_lets_go", "port_copy.h", "            full_.store(true, std::memory_order_release);  // it was lost", "            ;  // it was lost"),
    ("a_full_port_lets_go", "port_copy.h", ">= kRoom", "> kRoom"),
    ("a_full_port_lets_go", "port_copy.h", "            out_.store(in_.load(std::memory_order_acquire), std::memory_order_release);\n            return Next::LetGo;", "            return Next::LetGo;"),
    ("a_full_port_lets_go", "port_copy.h", "        full_.store(false, std::memory_order_relaxed);\n", ""),
    ("a_keyboard_that_goes_lets_go_in_its_place", "port_copy.h", "            put(m, 0);\n", ""),
    ("a_keyboard_that_goes_lets_go_in_its_place", "port_copy.h", "return i.msg[0] ? Next::Message : Next::LetGo;", "return Next::Message;"),
    ("a_keyboard_that_goes_lets_go_in_its_place", "port_copy.h", "if (use_.load(std::memory_order_acquire) != band::PORT_KEEP) {\n            const uint8_t m[3] = {0, 0, 0};", "if (true) {\n            const uint8_t m[3] = {0, 0, 0};"),
    ("the_usb_task_hears_of_each_new_use_once", "port_copy.h", "        seen_ = use;\n", ""),
    ("the_usb_task_hears_of_each_new_use_once", "port_copy.h", "if (use == seen_) {", "if (false) {"),
    ("the_usb_task_hears_of_each_new_use_once", "port_copy.h", " || ends || learning();", " || learning() || ends;"),
    ("band_unit_lets_go_when_its_port_overflows", "band_unit.cpp", "        if (next == Host::Next::LetGo) {\n            out_.let_go();\n", "        if (next == Host::Next::LetGo) {\n"),
    ("band_unit_lets_go_when_its_port_overflows", "port_copy.h", "            out_.store(in_.load(std::memory_order_acquire), std::memory_order_release);\n            return Next::LetGo;", "            return Next::LetGo;"),
    ("band_unit_lets_go_of_a_keyboard_that_is_plugged_in_again", "port_copy.h", "            put(m, 0);\n", ""),
    ("band_unit_takes_no_port_outside_the_band", "band_unit.cpp", "        if (ok && in_) {\n            asked_", "        if (ok) {\n            asked_"),
    ("band_unit_passes_on_its_own_port", "band_unit.cpp", "        host_.plugged(plugged_);\n    } else {", "    } else {"),
    ("band_unit_comes_back_after_a_gap", "band_unit.cpp", "            knows_tune_ = false;  // it may have forgotten that, and asks for settings by itself\n", ""),
    ("band_unit_comes_back_after_a_gap", "band_unit.cpp", "heard_ - spoken_ >= kSilence && heard_ > hello_at_", "now - spoken_ >= kSilence"),
    ("band_unit_asks_less_and_less", "band_unit.cpp", "std::min(2 * gap_, kMostGap)", "kHelloEvery"),
    ("band_unit_asks_less_and_less", "band_unit.cpp", "std::min(2 * gap_, kMostGap)", "2 * gap_"),
    ("band_unit_asks_less_and_less", "band_unit.cpp", "        gap_ = kHelloEvery;\n", ""),
    ("both_find_each_other_after_any_gap", "band_unit.cpp", "heard_ - spoken_ >= kSilence", "false"),
    ("both_play_together", "band_unit.cpp", "        listed_[first + i] = true;\n", ""),
    ("radio_leaves_what_others_say", "band_radio.cpp", " || data[0] != 'Q' || data[1] != 'B'", ""),
    ("radio_leaves_what_others_say", "band_radio.cpp", "static_cast<size_t>(len) < band::kHeaderSize + 2 || ", ""),
    ("radio_hears_how_it_went_in_a_flood", "band_radio.cpp", "uxQueueSpacesAvailable(g_queue) <= kKept", "uxQueueSpacesAvailable(g_queue) == 0"),
    ("band_unit_tells_its_settings_and_every_change", "band_unit.cpp", "arrived ? flying_[i].value : kNoValue", "flying_[i].value"),
    ("band_unit_tells_its_settings_and_every_change", "band_unit.cpp", "        listed_[first + i] = true;\n", ""),
    ("band_unit_tells_about_its_tune", "band_unit.cpp", "knows_tune_ = in_ && arrived;", "knows_tune_ = in_;"),
    ("band_unit_tells_about_its_tune", "band_unit.cpp", "knows_tune_ && !runs && ", "knows_tune_ && "),
    ("band_unit_passes_on_the_keyboard_and_the_beat", "band_unit.cpp", "    bars_.stop();\n    order_", "    order_"),
    ("band_unit_survives_anything_on_the_radio", "band_unit.cpp", "i = first; i < total && ", "i = first; "),
    ("band_unit_checks_what_was_stored", "band_unit.cpp", " && memchr(h.name, 0, sizeof h.name)", ""),
    ("band_unit_checks_what_was_stored", "band_unit.cpp", "!same(h.main, kNobody) && ", ""),
    ("band_unit_says_hello_again_with_its_address", "band_unit.cpp", "    } else if (type == band::MSG_HELLO && arrived) {", "    } else if (type == band::MSG_HELLO) {"),
    ("band_unit_says_hello_again_with_its_address", "band_unit.cpp", "told_news_ = said_news_;", "told_news_ = news_;"),
    ("band_unit_seldom_writes_to_flash", "band_unit.cpp", "now - kept_at_ >= (urgent ? kKeepSoon : kKeepEvery)", "true"),
    ("band_unit_seldom_writes_to_flash", "band_unit.cpp", "const bool urgent = ", "const bool urgent = home_.band != kept_.band || "),
    ("band_unit_seldom_writes_to_flash", "band_unit.cpp", "    if (!all_.take(f.seq)) {\n        return;\n    }\n", "    all_.take(f.seq);\n"),
    ("band_unit_seldom_writes_to_flash", "band_unit.cpp", "memcmp(&home_, &kept_, sizeof home_) != 0 && ", ""),
    ("band_unit_seldom_writes_to_flash", "band_unit.cpp", "        home_.place = 0;\n", ""),
    ("band_unit_starts_a_tune_at_its_time", "band_unit.cpp", "    if (clock >= order_.clock) {", "    if (true) {"),
    ("band_unit_starts_a_tune_at_its_time", "band_unit.cpp", "    if (!clock) {", "    if (!clock) {\n        host_.tune(order_);"),
    ("band_unit_starts_a_tune_at_its_time", "band_unit.cpp", "now - clock_at_ < kNoClock ? order_.clock : 0", "order_.clock"),
    ("band_unit_starts_a_tune_at_its_time", "band_unit.cpp", "    clock_at_ = now;\n    if", "    if"),
    ("band_unit_starts_a_tune_at_its_time", "band_unit.h", "{ order_.clock = 0; }", "{}"),
    ("band_unit_offers_no_more_settings_than_it_has_room_for", "band_unit.cpp", "    if (total <= kMostRows) {\n        host_.values(now_);\n    }", "    host_.values(now_);"),
    ("band_unit_offers_no_more_settings_than_it_has_room_for", "band_unit.cpp", "    const int total = std::min(host_.rows(), kMostRows);\n    page_.total", "    const int total = host_.rows();\n    page_.total"),
    ("the_settings_of_the_sid_fit_into_a_unit", "offers.cpp", "int rows() { return kFixedRows + profile::kParts * places().count; }", "int rows() { return kFixedRows + profile::kParts * places().count + 3; }"),
    ("band_unit_starts_a_tune_at_its_time", "band_unit.cpp", "        order_.clock = 0;\n        host_.tune", "        host_.tune"),
    ("band_unit_starts_a_tune_at_its_time", "band_unit.cpp", "    bars_.stop();\n    order_.clock = 0;\n", "    bars_.stop();\n"),
    ("band_unit_checks_what_was_stored", "band_unit.cpp", "band::is_main_hotspot(h.ssid) && ", ""),
    ("the_main_board_plays_beside_everybody", "midi.cpp", "return who == kBand ? kFar : kOwn;", "return kOwn;"),
    ("a_pedal_holds_the_keys_of_its_own_keyboard", "midi.cpp", "            key_ends(side, channel, held,", "            key_ends(kOwn, channel, held,"),
    ("sound_off_forgets_only_the_keys_of_the_keyboard_it_came_from", "midi.cpp", "    memset(g_held[side][channel], kNone, sizeof g_held[side][channel]);\n", "    memset(g_held, kNone, sizeof g_held);\n"),
    ("sound_off_forgets_only_the_keys_of_the_keyboard_it_came_from", "midi.cpp", "forget_channel(side, channel);", "forget_channel(kOwn, channel);"),
    ("letting_go_touches_only_the_own_side", "midi.cpp", "if (has_keyboard(who) && keys) {", "if (who == kBand && keys) {"),
    ("the_keys_here_end_in_their_own_task_when_the_band_comes_or_goes", "midi.cpp", "    let_go(kKeyboard, false, false);", "    let_go(kKeyboard);"),
    ("the_keys_here_end_in_their_own_task_when_the_band_comes_or_goes", "midi.cpp", "        end_keys(kOwn);\n", ""),
    ("the_keys_here_end_in_their_own_task_when_the_band_comes_or_goes", "midi.cpp", "    g_own_keys_go = true;\n", ""),
    ("the_keys_here_end_in_their_own_task_when_the_band_comes_or_goes", "midi.cpp", "        keyboard_round();  // its task\n", ""),
    ("the_keys_here_end_in_their_own_task_when_the_band_comes_or_goes", "midi.cpp", "g_own_keys_go.exchange(false)", "g_own_keys_go.load()"),
    ("a_pedal_holds_the_keys_of_its_own_keyboard", "midi.cpp", "if (!take_ring(side, channel, note)) {", "{"),
    ("a_pedal_holds_the_keys_of_its_own_keyboard", "midi.cpp", "if (n != latest && take_ring(side, c, n)) {", "if (take_ring(side, c, n)) {"),
    ("a_pedal_holds_the_keys_of_its_own_keyboard", "midi.cpp", "kind == 0xb0 && d1 == 123 && g_shared", "false"),
    ("a_pedal_holds_the_keys_of_its_own_keyboard", "midi.cpp", "t == Target::Count || t == Target::Sustain", "t == Target::Count"),
    ("letting_go_touches_only_the_own_side", "midi.cpp", "        if (g_shared) {\n            surely([&] { leave(side, unplugged); });\n        } else if", "        if"),
    ("letting_go_touches_only_the_own_side", "midi.cpp", "g_mover[d][c] == side && (t", "(t"),
    ("letting_go_touches_only_the_own_side", "midi.cpp", "g_mover[d][c] = gives[d] >> c & 1 ? other : g_mover[d][c];", ""),
    ("parts_on_channels_have_wheels_of_their_own", "midi.cpp", "return !g_channels || t == Target::KeyVolume;", "return true;"),
    ("parts_on_channels_have_wheels_of_their_own", "midi.cpp", "                row[c] = row[0];\n", ""),
    ("parts_on_channels_have_wheels_of_their_own", "midi.cpp", "if (differs && t != Target::KeyVolume)", "if (false)"),
    ("parts_on_channels_have_wheels_of_their_own", "midi.cpp", "(!g_channels || (status & 15) == g_from || ", "(true || "),
    ("parts_on_channels_have_wheels_of_their_own", "midi.cpp", " || !(g_channels >> g_from & 1))", ")"),
    ("leaving_gives_the_volume_back", "midi.cpp", "            g_mapper[other].owe(true);\n", ""),
    ("leaving_gives_the_volume_back", "midi.cpp", "            m.owe(false);\n", ""),
    ("leaving_gives_the_volume_back", "midi.cpp", "(t != Target::KeyVolume || unplugged)", "true"),
    ("leaving_gives_the_volume_back", "midi.cpp", "let_go(kBand, !two);", "let_go(kBand);"),
    ("a_knob_of_either_keyboard_is_learned", "midi.cpp", "            learned(side);\n", "            stop_learning();\n"),
    ("a_knob_of_either_keyboard_is_learned", "midi.cpp", "g_mapper[kOwn].learning() && who != kBand &&", "g_mapper[kOwn].learning() &&"),
    ("two_people_at_one_unit", "midi.cpp", "                mover[c] = one_for_all(t)", "                mover[c] = t == Target::Bend && one_for_all(t)"),
    ("two_people_at_one_unit", "midi.cpp", "g_mover[d][c] = gives[d] >> c & 1 ? other : g_mover[d][c]; });", "g_mover[d][c] = !c && gives[d] & 1 ? other : g_mover[d][c]; });"),
    ("two_people_at_one_unit", "midi.cpp", "            end_rings(side, up[side]);\n", ""),
    ("a_pedal_can_let_go_of_more_than_the_line_takes", "midi.cpp", "        modlink::midi(0x80 | channel, note, velocity, 0, Hurry::CanWait);\n", ""),
    ("a_pedal_is_up_after_the_radio_was_quiet", "midi.cpp", "        update_pedals();  // the other", "        // the other"),
    ("the_main_board_plays_beside_everybody", "midi.cpp", "void band_quiet() { let_go(kBand); }", "void band_quiet() {}"),
    ("the_main_board_plays_beside_everybody", "midi.cpp", "    for (const Side side : {kOwn, kFar}) {\n        if (g_seen[side] != g_panics) {", "    for (const Side side : {kOwn}) {\n        if (g_seen[side] != g_panics) {"),
    ("who_has_played", "midi.cpp", "        g_notes++;\n", ""),
    ("who_has_played", "midi.cpp", "who == kKeyboard ? 0 : who == kBand ? 2 : 1", "who == kKeyboard ? 0 : 1"),
    ("the_light_keeps_to_its_brightness", "light_mix.h", "(std::min(c[i], kFull) * top", "(c[i] * top"),
    ("the_light_keeps_to_its_brightness", "light_mix.h", "out[strongest] = std::max(out[strongest], 1);", ""),
    ("the_light_keeps_to_its_brightness", "light_mix.h", "percent <= 0 ? 0 : ", ""),
    ("the_light_speaks_like_the_one_of_the_module", "light_mix.h", "n.levels_ago < kLevelsMs && ", ""),
    ("the_light_speaks_like_the_one_of_the_module", "light_mix.h", " + amber / 2", ""),
    ("a_note_and_a_beat_flash_and_go", "light_mix.h", "ago < length ? ", "true ? "),
    ("the_light_does_not_come_back_after_weeks", "light_mix.h", "        moment.compare_exchange_strong(then, 0);\n", ""),
    ("the_light_does_not_come_back_after_weeks", "light_mix.h", "        until.compare_exchange_strong(end, 0);\n", ""),
    ("no_try_for_home_while_units_need_the_radio", "timing.h", "    if (units_here) {", "    if (false) {"),
    ("no_try_for_home_while_units_need_the_radio", "timing.h", "    if (chosen) {", "    if (false) {"),
    ("wire_counts_everything_that_waits", "timing.h", "free_at_ = std::max(free_at_, now) +", "free_at_ = now +"),
    ("wire_stays_bounded_in_a_flood", "timing.h", "if (waiting(now) > ahead)", "if (false)"),
    ("one_byte_now_and_then_is_not_enough", "timing.h", "return now < until_;", "return true;"),
    ("a_header_that_drips_ends_too", "timing.h", "void arrived(int64_t now) { last_ = now; }", "void arrived(int64_t) {}"),
    ("normal_requests_have_the_time_they_need", "timing.h", "|| now - last_ > kPause", ""),
    ("a_firmware_is_kept_once_it_has_proven_itself", "timing.h", "done_ || !reachable ||", "done_ ||"),
    ("a_new_firmware_gets_no_mark_from_the_old_one", "timing.h", "void replaced() { done_ = true; }", "void replaced() {}"),
    ("a_new_page_takes_the_place_of_one_that_is_gone", "timing.h", "            if (p.fd < 0) {\n                return &p;\n            }\n", "            if (p.fd < 0) {\n                best = &p;\n            }\n"),
    ("a_page_that_takes_again_keeps_its_place", "timing.h", "if (!best || !takes(best->fd)) {", "if (true) {"),
    ("a_page_that_takes_again_keeps_its_place", "timing.h", "        best->stall.took();  // so", "        return nullptr;  // so"),
    ("the_older_connection_of_a_page_goes", "timing.h", "other->since < self->since ? other : self;", "other;"),
    ("the_older_connection_of_a_page_goes", "timing.h", "    if (!self) {\n        return nullptr;", "    if (!self) {\n        return other;"),
    ("the_older_connection_of_a_page_goes", "timing.h", "} else if (p.fd >= 0 && p.id == id) {", "} else if (p.id == id) {"),
    ("the_older_connection_of_a_page_goes", "timing.h", "    self->id = id;\n", ""),
    ("a_new_page_takes_the_place_of_one_that_is_gone", "timing.h", "int64_t longest = Stall::kYields;", "int64_t longest = 1;"),
    ("a_new_page_takes_the_place_of_one_that_is_gone", "timing.h", "                longest = p.stall.lasts(now);\n", ""),
    ("a_page_that_takes_nothing_is_closed_after_10_s", "timing.h", "since_ = since_ ? since_ : now;", "since_ = now;"),
    ("a_page_that_takes_nothing_is_closed_after_10_s", "timing.h", "void took() { since_ = 0; }", "void took() {}"),
    ("what_a_connection_sends_waits_in_the_external_memory", "net_memory.cpp", "size >= kData ? heap_caps_malloc(size, MALLOC_CAP_SPIRAM) : nullptr", "nullptr"),
    ("what_a_connection_sends_waits_in_the_external_memory", "net_memory.cpp", "kData = 256", "kData = 1500"),
    ("what_a_connection_sends_waits_in_the_external_memory", "net_memory.cpp", "size >= kData ? ", "true ? "),
    ("without_external_memory_the_network_goes_on", "net_memory.cpp", "return p ? p : __real_mem_malloc(size);", "return size >= kData ? p : __real_mem_malloc(size);"),
    ("the_module_is_asked_only_while_somebody_looks", "stats.h", "now < watched_until_ && now", "now"),
    ("the_module_is_asked_only_while_somebody_looks", "stats.h", "next_ = now + kEvery;", "next_ = now;"),
    ("the_module_is_asked_only_while_somebody_looks", "stats.h", "now < stale_at_ ? State::Known : State::Waiting", "State::Known"),
    ("an_older_module_is_asked_once", "stats.h", "return !too_old_ && now", "return now"),
    ("an_older_module_is_asked_once", "stats.h", "ModuleFigures(watched_until_); }  // it is gone", "ModuleFigures(0); }  // it is gone"),
    ("a_lost_answer_is_not_a_refusal", "stats.h", "{ next_ = now + kEvery; }", "{ next_ = now + kEvery; too_old_ = true; }"),
    ("the_load_of_a_core", "stats.h", "rested >= passed ? 0 : ", ""),
    ("the_load_of_a_core", "stats.h", "at_ && passed < kShortest", "false"),
    ("the_load_of_a_core", "stats.h", "at_ == 0 || passed > kLongest", "at_ == 0"),
    ("the_load_goes_on_when_the_counter_comes_round", "stats.h", "static_cast<uint32_t>(idle - idle_)", "static_cast<int64_t>(idle) - idle_"),
    ("stored_order_is_used", "order.h", "std::sort(rank.begin(), rank.end());", ""),
    ("order_with_gaps_and_repeats", "order.h", "uint64_t(1) << 32 | ids[i]", "0"),
    ("a_new_tune_gets_no_number_that_is_in_the_stored_order", "library.cpp", "id < kHighestId ? std::max(g_next_id, id + 1) : g_next_id", "g_next_id"),
    ("a_new_tune_gets_no_number_that_is_in_the_stored_order", "library.cpp", "id < kHighestId ? std::max(g_next_id, id + 1) : g_next_id", "std::max(g_next_id, id + 1)"),
    ("a_new_tune_gets_no_number_that_is_in_the_stored_order", "library.cpp", "kHighestId = 1000000;", "kHighestId = 0x7fffffff;"),
    ("an_order_keeps_only_tunes_that_are_there", "library.cpp", "return std::binary_search(here.begin(), here.end(), id);", "return id != 0;"),
    ("an_order_keeps_only_tunes_that_are_there", "library.cpp", "    std::sort(here.begin(), here.end());\n", "    std::sort(here.rbegin(), here.rend());\n"),
    ("a_new_tune_gets_no_number_of_a_file_that_is_not_read", "library.cpp", "            g_next_id = std::max(g_next_id, id + 1);  // also", "            // also"),
    ("a_typed_length_counts_for_a_tune_that_is_given_up", "lengths.cpp", " || g_off || t.crc_known ? open", " || g_off ? open"),
    ("a_typed_length_counts_for_a_tune_that_is_given_up", "lengths.cpp", "    if (!(t.todo & library::kGivenUp && t.length.there())) {", "    if (true) {"),
    ("a_typed_length_counts_for_a_tune_that_is_given_up", "lengths.cpp", "(problem || song != t.first)", "problem"),
    ("a_typed_length_counts_for_a_tune_that_is_given_up", "lengths.cpp", "(problem || song != t.first)", "song != t.first"),
    ("a_typed_length_counts_for_a_tune_that_is_given_up", "lengths.cpp", "(problem || song != t.first)", "true"),
    ("settings_that_could_not_be_saved_are_tried_again", "settings.cpp", "settings are not saved\");\n        again();\n", "settings are not saved\");\n"),
    ("settings_that_could_not_be_saved_are_tried_again", "settings.cpp", "esp_err_to_name(err));\n        again();\n", "esp_err_to_name(err));\n"),
    ("settings_that_could_not_be_saved_are_tried_again", "settings.cpp", "        g_changed_at = esp_timer_get_time();\n        g_unsaved |= mask;", "        g_unsaved |= mask;"),
    ("shuffle_plays_all_the_others_once", "player.cpp", "(!wrap && g_bag_filled)", "(!wrap && !g_history.empty())"),
    ("shuffle_with_one_tune", "player.cpp", "(t.id != g_tune.id || wrap)", "t.id"),
    ("shuffle_with_repeat_leaves_nobody_out", "player.cpp", "(t.id != g_tune.id || wrap)", "(t.id != g_tune.id || (wrap && n == 1))"),
    ("a_tune_that_can_not_be_played_leaves_nothing_sounding", "player.cpp", "give_up(\"That tune is", "set(State::Stopped, \"That tune is"),
    ("a_tune_that_can_not_be_played_leaves_nothing_sounding", "player.cpp", "give_up(\"This tune is", "set(State::Stopped, \"This tune is"),
    ("a_tune_that_can_not_be_played_leaves_nothing_sounding", "player.cpp", "give_up(\"The tune could", "set(State::Stopped, \"The tune could"),
    ("order_of_2000_tunes_is_cheap", "order.h", "            from[at] = static_cast<uint16_t>(at);\n            at = next;",
     "            for (size_t k = 0; k < n; k++) list[at] = list[next];\n            from[at] = static_cast<uint16_t>(at);\n"
     "            at = next;"),
    ("a_key_takes_no_lock", "midi.cpp", "g_mapper[side].listens(status, d1) && feed(", "feed("),
    ("pedal_ends_when_the_channel_changes", "midi.cpp", "        g_only[side] = only;\n        let_go(who);", "        g_only[side] = only;"),
    ("a_removed_keyboard_leaves_nothing_on", "midi.cpp", "            surely([&] { g_mapper[side].unplugged(g_out[side]); });\n", ""),
    ("two_keys_on_one_note", "midi.cpp", "    if (n <= 1 && ", "    if ("),
    ("the_end_matches_after_a_transpose", "midi.cpp", "key_ends(side, channel, held, kind == 0x80 ? d2 : 0, t0);",
     "end(channel, d1 + settings::get(Set::Transpose), 0, t0, Hurry::Key);"),
    ("pedal_let_go_while_learning", "mapping.cpp", "if (slot_[i].down && slot_[i].map.source == s", "if (false && slot_[i].map.source == s"),
    ("a_full_list_says_so", "mapping.cpp", "    if (left >= kMaxMaps) {\n        return Added::Full;", "    if (left >= kMaxMaps) {\n        return Added::Ok;"),
    ("closing_one_page_leaves_the_other", "midi.cpp", "            if (g_page_held[who - 1][channel][n / 8] >> n % 8 & 1) {",
     "            if (g_sounding[channel][n]) {"),
    ("a_late_cancel_leaves_the_next_learner_alone", "midi.cpp", "if (page != kNobody && g_learner != kNobody && page != g_learner) {", "if (false) {"),
    ("a_late_cancel_leaves_the_next_learner_alone", "midi.cpp", "if (page != kNobody && g_learner", "if (g_learner"),
    ("a_page_that_lost_its_connection_for_a_moment_can_cancel", "midi.cpp", "page != kNobody && g_learner != kNobody && page", "page != kNobody && page"),
    ("a_tied_pad_is_not_played", "midi.cpp", "    if (used || !heard) {", "    if (!heard) {"),
    ("untied_controllers_stay_here", "midi.cpp", "kind == 0xb0 && (d1 == 120 || d1 == 123)", "kind == 0xb0"),
    ("panic_from_a_button", "midi.cpp", "        case Target::Panic: panic(); break;\n", ""),
    ("stop_all_sound_leaves_each_task_its_own_keys", "midi.cpp", "        if (stopped_meanwhile(panics, channel, note)) {\n            held = kNone;", "        if (false) {\n            held = kNone;"),
    ("stop_all_sound_leaves_each_task_its_own_keys", "midi.cpp", "        if (stopped_meanwhile(panics, channel, note)) {\n            bits &= ~bit;", "        if (false) {\n            bits &= ~bit;"),
    ("stop_all_sound_leaves_each_task_its_own_keys", "midi.cpp", "    if (g_panics == panics) {\n        return false;", "    if (true) {\n        return false;"),
    ("stop_all_sound_leaves_each_task_its_own_keys", "midi.cpp", "        panic_round(kFar);  // the radio task", "        ;  // the radio task"),
    ("stop_all_sound_leaves_each_task_its_own_keys", "midi.cpp", "    panic_round(kOwn);\n    if (g_own_keys_go", "    if (g_own_keys_go"),
    ("stop_all_sound_leaves_each_task_its_own_keys", "midi.cpp", "    const uint32_t panics = pages_round();", "    const uint32_t panics = g_panics;"),
    ("stop_all_sound_between_the_round_and_the_key", "midi.cpp", "const uint32_t panics = g_seen[side];", "const uint32_t panics = g_panics;"),
    ("stop_all_sound_leaves_each_task_its_own_keys", "midi.cpp", "        panic_round(side_of(who));  // it is that side's task\n", ""),
    ("stop_all_sound_leaves_each_task_its_own_keys", "midi.cpp", "    if (!has_keyboard(who)) {\n        pages_round();\n    }\n", ""),
    ("stop_all_sound_leaves_each_task_its_own_keys", "midi.cpp", "        if (g_seen[side] != g_panics) {\n            continue;", "        if (false) {\n            continue;"),
    ("stop_all_sound_leaves_each_task_its_own_keys", "midi.cpp", "    g_panics++;\n", ""),
    ("stop_all_sound_leaves_each_task_its_own_keys", "midi.cpp", "    if (g_seen[side].exchange(panics) != panics) {", "    if (g_seen[side].exchange(panics) == panics) {"),
    ("learning_ends_by_itself", "midi.cpp", "> g_learn_until) {\n        stop_learning();", "> g_learn_until) {"),
    ("learning_ends_with_the_keyboard", "midi.cpp", "(who == kKeyboard || who == g_learner", "(who == g_learner"),
    ("learning_goes_on_after_a_stall", "midi.cpp", "void stalled() { let_go(kKeyboard); }", "void stalled() { release(kKeyboard); }"),
    ("learning_goes_on_after_a_stall", "midi.cpp", "void stalled() { let_go(kKeyboard); }", "void stalled() {}"),
    ("unplugged_at_zero_is_not_silent_for_ever", "midi.cpp", "void stalled() { let_go(kKeyboard); }", "void stalled() { let_go(kKeyboard, true); }"),
    ("unplugged_at_zero_is_not_silent_for_ever", "midi.cpp", "    let_go(who, true);", "    let_go(who);"),
    ("unplugged_at_zero_is_not_silent_for_ever", "midi.cpp", "            before_note();\n            modlink::midi(status, note, d2, t0);", "            modlink::midi(status, note, d2, t0);"),
    ("unplugged_at_zero_is_not_silent_for_ever", "midi.cpp", "            before_note();\n            modlink::midi(status, note, velocity", "            modlink::midi(status, note, velocity"),
    ("unplugged_at_zero_is_not_silent_for_ever", "midi.cpp", "    if (owes_volume()) {", "    {"),
    ("unplugged_at_zero_is_not_silent_for_ever", "midi.cpp", "    g_hurry = Hurry::Must;\n", ""),
    ("unplugged_at_zero_is_not_silent_for_ever", "mapping.cpp", "                out.module(0xb0 | c, kSoundOff, 0);\n", ""),
    ("unplugged_at_zero_is_not_silent_for_ever", "mapping.cpp", "    if (was.volume < kLoudest) {", "    {"),
    ("stop_all_sound_brings_the_volume_back", "mapping.cpp", "    normal_volume();\n    for (int i = left_count_", "    hold_ = was.level;\n    for (int i = left_count_"),
    ("stop_all_sound_brings_the_volume_back", "mapping.cpp", "            hold_ = l.value;\n", ""),
    ("stop_all_sound_brings_the_volume_back", "mapping.cpp", "    left_count_ = 0;\n", ""),
    ("stop_all_sound_brings_the_volume_back", "mapping.cpp", "(s.map.channel || !only || only == l.channel + 1)", "true"),
    ("stop_all_sound_brings_the_volume_back", "mapping.cpp", "s.map.source == l.source && s.map.number == l.number", "s.map.source == l.source"),
    ("stop_all_sound_brings_the_volume_back", "mapping.cpp", "heard(l.channel) || strays(Target::KeyVolume, l.channel)", "true"),
    ("stop_all_sound_brings_the_volume_back", "mapping.cpp", "    std::copy_backward(left_, left_ + at, left_ + at + 1);\n", ""),
    ("home_is_tried_every_minute_while_nobody_is_there", "timing.h", "return devices == 0 || (", "return ("),
    ("a_device_without_a_page_does_not_keep_the_board_away", "timing.h", "return devices == 0 || (", "return devices == 0 && ("),
    ("a_device_without_a_page_does_not_keep_the_board_away", "timing.h", " && now - tried_ >= kShared", ""),
    ("a_device_without_a_page_does_not_keep_the_board_away", "timing.h", "        tried_ = now;\n", ""),
    ("nobody_who_uses_the_page_is_interrupted", "timing.h", "page.live == 0 && ", ""),
    ("nobody_who_uses_the_page_is_interrupted", "timing.h", "now - page.last >= kQuiet && ", ""),
    ("home_waits_for_an_upload_an_update_and_a_scan", "timing.h", " || page.answering", ""),
    ("home_waits_for_an_upload_an_update_and_a_scan", "timing.h", "!due(now) || busy", "!due(now)"),
    ("the_volume_gets_through_wherever_a_panic_does", "timing.h", "kMust = kKeyUp + 40;", "kMust = kKeyUp;"),
    ("learning_ends_with_the_page_that_asked", "midi.cpp", "who == kKeyboard || who == g_learner ||", "who == kKeyboard ||"),
    ("learning_ends_with_the_page_that_asked", "midi.cpp", "|| g_learner == kNobody)", ")"),
    ("learning_goes_on_after_a_change_of_channel", "midi.cpp", "        let_go(who);\n    }\n    const bool heard",
     "        release(who);\n    }\n    const bool heard"),
    ("the_page_never_holds_up_a_knob", "midi.cpp", "    {\n        Guard g(g_lock);\n        const mapping::Mapper &m = g_mapper[kOwn];\n        now = {", "    Guard g(g_lock);\n    {\n        const mapping::Mapper &m = g_mapper[kOwn];\n        now = {"),
    ("quiet_waits_for_the_player", "midi.cpp", "                if (note != kNone) {\n                    return false;", "                if (note != kNone) {\n                    return true;"),
    ("requests_with_nonsense", "midi.cpp", "!whole(body, \"index\", 0, g_mapper[kOwn].count() - 1, index)", "!whole(body, \"index\", -1, g_mapper[kOwn].count() - 1, index)"),
    ("only_this_one", "mapping.cpp", "if (i != keep && same_source", "if (same_source"),
    ("standard_profile", "mapping.cpp", "d.controller, v - d.low);", "d.controller, v);"),
    ("listens_only_to_what_it_uses", "mapping.cpp", "return keys_[number / 32] >> number % 32 & 1;", "return true;"),
    ("wheel_and_touch_add_up_and_come_back", "mapping.cpp", "            v += slot_[i].amount;", "            v = slot_[i].amount;"),
    ("per_key_touch_counts_the_hardest", "mapping.cpp", "    } else if (old == top_[channel]) {", "    } else if (false) {"),
    ("additions_never_reach_the_sound", "mapping.cpp", "    if (adds(m)) {\n        top_ =", "    if (false) {\n        top_ ="),
    ("soft_takeover", "mapping.cpp", "if (taken_ && current != wrote_)", "if (false)"),
    ("takeover_outside_the_range", "mapping.cpp", "std::clamp<int>(current, m.low, m.high)", "current"),
    ("ranges", "mapping.cpp", "        pos = kFull - pos;", ""),
    ("buttons", "mapping.cpp", "const bool pressed = down && changed;", "const bool pressed = down;"),
    ("one_source_many_targets", "mapping.cpp", "if (per_source >= kMaxPerSource) {\n        return Added::TooMany;\n    }\n    Slot stays",
     "Slot stays"),
    ("newest_position_wins_for_the_sound_task", "mapping.cpp", "            s.pos = static_cast<int16_t>(pos);",
     "            if (!s.fresh) s.pos = static_cast<int16_t>(pos);"),
    ("full_is_said", "mapping.cpp", "    if (left >= kMaxMaps) {\n        return Added::Full;", "    if (left >= kMaxMaps) {\n        return Added::Ok;"),
    ("learn_a_knob", "mapping.cpp", "same_source(old, m) && (old.flags & kStandard)", "false"),
    ("learn_a_button_and_a_pad", "mapping.cpp", "m.mode = button ? Mode::Toggle : Mode::Knob;", "m.mode = Mode::Knob;"),
    ("learn_aftertouch_and_bend", "mapping.cpp", "pos < kTouchToLearn * (kFull / 127)", "false"),
    ("learning_does_not_swallow_a_pedal_release", "mapping.cpp", "        if (pos == 0) {", "        if (false) {"),
    ("unplugging_puts_everything_back", "mapping.cpp", "    reset_direct();\n    hold_ = was.level;\n    keep_volume(was);", "    hold_ = was.level;\n    keep_volume(was);"),
    ("removing_a_map_puts_it_back", "mapping.cpp", "gone.channel == 0 || gone.channel == c + 1 ? info(gone.target).rest : base[c]", "base[c]"),
    ("own_channel_ignores_the_filter", "mapping.cpp", "(m.channel ? m.channel == channel + 1 : heard)", "heard"),
    ("a_pad_on_its_own_channel_reaches_the_parts", "mapping.cpp", "const bool to_all = strays(t, channel);", "const bool to_all = false;"),
    ("learning_leaves_all_notes_off_alone", "mapping.cpp", "        if (number >= kSoundOff) {", "        if (false) {"),
    ("a_held_button_ends_with_its_keyboard", "mapping.cpp", "        ended_[ended_count_++] = job_of(s);\n", ""),
    ("many_held_buttons_are_all_let_go", "mapping.cpp", "ended_ + ended_count_, [=](const Job &j) { return j.when == when; }", "ended_ + ended_count_, [=](const Job &) { return true; }"),
    ("a_held_button_puts_back_only_what_it_has_set", "mapping.cpp", "    const int to = next ? next->pressed : scale(m, 0);", "    const int to = scale(m, 0);"),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "    Slot *next = all ? nullptr : latest(m, i);", "    Slot *next = latest(m, i);"),
    ("a_held_button_puts_back_only_what_it_has_set", "mapping.cpp", "(job.both || current == job.from) && value", "value"),
    ("a_held_button_puts_back_only_what_it_has_set", "mapping.cpp", "(job.both || current == job.from) && value", "current == job.from && value"),
    ("what_somebody_else_has_set_stays_when_a_held_button_ends", "mapping.cpp", "(job.both || current == job.from) && value", "value"),
    ("a_button_nobody_let_go_makes_nothing_louder", "mapping.cpp", "is_loudness(m) && to > s.pressed;", "m.target == Target::Part && to > s.pressed;"),
    ("a_button_two_players_hold_lasts_until_the_last_one_lets_go", "midi.cpp", "override { return &g_mapper[side == kOwn ? kFar : kOwn]; }", "override { return nullptr; }"),
    ("a_profile_keeps_what_is_set_without_a_held_button", "midi.cpp", "    for (int side; (side = oldest_job(after, true)) >= 0; let_go(job)) {", "    for (int side; false && (side = oldest_job(after, true)) >= 0; let_go(job)) {"),
    ("a_profile_hears_of_the_buttons_at_the_main_board_too", "midi.cpp", "far = g_mapper[kFar].pending(after, buttons);", "far = buttons ? 0 : g_mapper[kFar].pending(after, buttons);"),
    ("held_buttons_of_two_players_in_any_order", "midi.cpp", "far && (!own || far < own) ? kFar : kOwn", "far && (!own || (!buttons && far < own)) ? kFar : kOwn"),
    ("the_last_of_two_buttons_puts_back_what_the_other_has_left", "midi.cpp", "far && (!own || far < own) ? kFar : kOwn", "far && !own ? kFar : kOwn"),
    ("the_last_of_two_buttons_puts_back_what_the_other_has_left", "mapping.cpp", "stays ? s.pressed : next->pressed;", "next->pressed;"),
    ("the_last_of_two_buttons_puts_back_what_the_other_has_left", "mapping.cpp", "        next->counts = true;\n", ""),
    ("held_buttons_of_two_players_in_any_order", "midi.cpp", "far && (!own || far < own) ? kFar : kOwn", "far ? kFar : kOwn"),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "    next = theirs && (!next || theirs->when > next->when) ? theirs : next;", "    next = theirs ? theirs : next;"),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "    next = theirs && (!next || theirs->when > next->when) ? theirs : next;", "    next = next ? next : theirs;"),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "(!last || slot_[i].when > last->when)", "!last"),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "(!first || when < first)", "!first"),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "        s.both = s.fresh;\n", "        s.both = false;\n"),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "        s.both = s.fresh;\n", "        s.both = true;\n"),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "                other->nobody_counts(m);\n", ""),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "            nobody_counts(m);\n", ""),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "    if (!s.counts) {\n        s.down = false;\n        return;\n    }\n", ""),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "        s.down = s.counts = !next;\n", "        s.counts = !next;\n"),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "    s.counts = stays.counts;\n", ""),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "    s.when = stays.when;\n", ""),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "    if (s.fresh && s.map.mode == Mode::Hold && ended_count_", "    if (s.fresh && s.map.mode == Mode::Hold && s.pos == 0 && ended_count_"),
    ("a_held_button_puts_back_only_what_it_has_set", "mapping.h", "                job.both = false;\n", ""),
    ("held_buttons_of_two_players_in_any_order", "mapping.h", "            if (holds(i) && slot_[i].counts) {", "            if (holds(i) && kind(slot_[i].map.target) == Kind::Value) {"),
    ("a_held_button_on_the_keyboard_volume_can_be_let_go", "mapping.cpp", "if (!holds(i) || kind(m.target) != Kind::Value) {", "if (!holds(i)) {"),
    ("a_held_button_on_the_keyboard_volume_can_be_let_go", "mapping.cpp", "    s.channel = stays.channel;\n", ""),
    ("a_held_button_is_let_go_when_its_map_goes", "mapping.cpp", "    s.down = stays.down;\n", ""),
    ("a_held_button_is_let_go_when_its_map_goes", "mapping.cpp", "    } else {\n        let_go(i, out);\n    }", "    }"),
    ("a_held_button_puts_back_only_what_it_has_set", "mapping.cpp", "    s.pressed = stays.pressed;\n", ""),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "            let_go(i, out, true);\n            drop(i);", "            let_go(i, out);\n            drop(i);"),
    ("held_buttons_of_two_players_in_any_order", "mapping.cpp", "            s.alone = false;\n", ""),
    ("what_somebody_else_has_set_stays_when_a_held_button_ends", "mapping.cpp", "out.get(m.target) == s.pressed && to != s.pressed", "to != s.pressed"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "m.target == Target::Volume || m.target == Target::Part;", "m.target == Target::Volume;"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "m.target == Target::Volume || m.target == Target::Part;", "m.target == Target::Part;"),
    ("a_sound_gets_no_louder_when_a_held_button_ends", "mapping.cpp", "            if (strcmp(m.name, name) == 0) {\n                return true;", "            if (strcmp(m.name, name) == 0) {\n                return false;"),
    ("a_held_button_that_is_no_longer_heard_is_a_new_press_later", "mapping.cpp", "    s.channel = channel + 1;\n    s.pressed", "    s.pressed"),
    ("a_held_button_that_is_no_longer_heard_is_a_new_press_later", "midi.cpp", "            m.rest(g_out[side], settings::get(Set::MidiChannel));", "            m.rest(g_out[side]);"),
    ("a_button_two_players_hold_lasts_until_the_last_one_lets_go", "midi.cpp", "    for (const mapping::Mapper &m : g_mapper) {\n        m.each_held(let_go);\n    }", "    g_mapper[kOwn].each_held(let_go);"),
    ("a_profile_keeps_what_is_set_without_a_held_button", "midi.cpp", "if (m.target == Target::Part && mapping::decide(", "if (false && mapping::decide("),
    ("a_held_button_never_stays_as_pressed", "mapping.cpp", "    let_go(out);\n    const Was was", "    const Was was"),
    ("a_held_button_never_stays_as_pressed", "mapping.cpp", "    let_go(out);\n    Was was", "    Was was"),
    ("a_held_button_never_stays_as_pressed", "mapping.cpp", "there && holds(i)", "false && holds(i)"),
    ("a_held_button_on_the_keyboard_volume_can_be_let_go", "mapping.cpp", " || s.map.target == Target::KeyVolume);", ");"),
    ("only_the_player_makes_it_louder", "mapping.cpp", " || s.map.target == Target::KeyVolume);", ");"),
    ("a_held_button_ends_with_its_keyboard", "mapping.cpp", "    let_go(out);\n    Was was", "    Was was"),
    ("a_held_button_is_let_go_when_its_map_goes", "mapping.cpp", "    let_go(i, out);\n    drop(i);\n    index();", "    drop(i);\n    index();"),
    ("a_held_button_is_let_go_when_its_map_goes", "mapping.cpp", "same_source(slot_[i].map, kept)) {\n            let_go(i, out);", "same_source(slot_[i].map, kept)) {"),
    ("a_held_button_is_let_go_when_its_map_goes", "mapping.cpp", "t != Target::Transpose && (send || is_setting(t))", "false"),
    ("a_held_button_is_let_go_when_its_map_goes", "mapping.cpp", "t != Target::Transpose && (send || is_setting(t))", "t != Target::Transpose"),
    ("a_held_button_is_let_go_when_its_map_goes", "mapping.cpp", "t != Target::Transpose && (send || is_setting(t))", "send || is_setting(t)"),
    ("a_held_button_is_let_go_when_its_map_goes", "mapping.cpp", "    ended_count_ = send ? ended_count_ : 0;\n", ""),
    ("a_pad_on_its_own_channel_reaches_the_parts", "mapping.cpp", "            v += base[c] - d.rest;", ""),
    ("a_change_of_the_list_reaches_the_parts", "mapping.cpp", "was, at, out);\n    tell(was, out);", "was, at, out);"),
    ("a_change_of_the_list_reaches_the_parts", "mapping.cpp", "    tell(was, out);\n    return Added::Ok;", "    return Added::Ok;"),
    ("a_change_of_the_list_reaches_the_parts", "mapping.cpp", "    tell(was, out);\n    return true;", "    return true;"),
    ("a_change_of_the_list_reaches_the_parts", "mapping.cpp", "parts_ && d != kVolume", "parts_"),
    ("a_changed_map_keeps_its_place", "mapping.cpp", "    std::rotate(slot_ + i, slot_ + count_ - 1, slot_ + count_);\n", ""),
    ("the_volume_stays_when_its_map_goes", "mapping.cpp", "moves ? base_[kVolume][c] : kLoudest", "base_[kVolume][c]"),
    ("the_volume_stays_when_its_map_goes", "mapping.cpp", "heard(slider_channel_) ? slider_channel_ : last_[kVolume]", "last_[kVolume]"),
    ("the_volume_stays_when_its_map_goes", "mapping.cpp", "        hold_ = slider_;\n", ""),
    ("the_volume_stays_when_its_map_goes", "mapping.cpp", "if (was.knob && !knob() && slider_ >= 0)", "if (slider_ >= 0)"),
    ("the_volume_stays_when_its_map_goes", "mapping.cpp", "    slider_ = slider ? slider_ : -1;\n", ""),
    ("the_volume_stays_when_its_map_goes", "mapping.cpp", "                hold_ = top_ = kLoudest;\n", ""),
    ("the_volume_stays_when_its_map_goes", "mapping.cpp", "        top_ = moves_volume ? kLoudest : top_;\n", ""),
    ("the_volume_stays_when_its_map_goes", "mapping.cpp", "std::min<int>(base, hold_)", "base"),
    ("a_part_gets_everything_again", "mapping.cpp", "parts_ && d != kVolume", "parts_"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "    count_ = 0;\n    for", "    while (count_) remove(count_ - 1, out);\n    for"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "    hold_ = was.level;\n    keep_volume(was);\n", ""),
    ("only_the_player_makes_it_louder", "mapping.cpp", "hold_ = std::min(hold_, std::max(was.level, slider_));", "slider_ = hold_ = std::min(hold_, std::max(was.level, slider_));"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "    top_ = std::min(top_, std::max(was.volume, slider_));\n", ""),
    ("less_taken_off_the_output_volume_is_not_more_added", "mapping.cpp", "    most_added_ = std::min(most_added_, std::max(was.added[kParts], 0));\n", ""),
    ("only_the_player_makes_it_louder", "mapping.cpp", "        keep_volume(was);\n    }\n    for (auto &has", "    }\n    for (auto &has"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "            last_[kVolume] = heard(c) ? c : last_[kVolume];\n", ""),
    ("only_the_player_makes_it_louder", "mapping.cpp", "            if (heard(c)) {", "            if (plays(c)) {"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "(strays(m.target, channel) ? on_ != 0 : heard(channel))", "true"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "            quiet_ = true;\n", ""),
    ("only_the_player_makes_it_louder", "midi.cpp", "m.silenced(settings::get(Set::MidiChannel), out);", "m.rest(out);"),
    ("a_held_button_that_is_no_longer_heard_is_a_new_press_later", "midi.cpp", "g_mapper[side].rest(g_out[side], settings::get(Set::MidiChannel));", "g_mapper[side].rest(g_out[side]);"),
    ("a_held_button_that_is_no_longer_heard_is_a_new_press_later", "mapping.cpp", "!only || slot_[i].map.channel || ", "!only || "),
    ("only_the_player_makes_it_louder", "midi.cpp", "    modlink::panic();\n    because(Why::Follows, [] {\n        surely([] { both([](mapping::Mapper &m, Merge &out) { m.silenced(settings::get(Set::MidiChannel), out); }); });\n    });\n",
     "    because(Why::Follows, [] {\n        surely([] { both([](mapping::Mapper &m, Merge &out) { m.silenced(settings::get(Set::MidiChannel), out); }); });\n    });\n    modlink::panic();\n"),
    ("only_the_player_makes_it_louder", "midi.cpp", "            before_note();\n            modlink::midi(status, note, d2, t0);",
     "            modlink::midi(status, note, d2, t0);\n            before_note();"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "                out.module(0xb0 | c, kSoundOff, 0);\n", ""),
    ("only_the_player_makes_it_louder", "mapping.cpp", "    memcpy(was.has[kVolume], now().has[kVolume], sizeof was.has[kVolume]);\n    tell(was, out);\n    if", "    tell(was, out);\n    if"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "        owed_ = true;\n", ""),
    ("only_the_player_makes_it_louder", "mapping.cpp", "    normal_volume();\n    left_count_ = 0;", "    hold_ = was.level;\n    left_count_ = 0;"),
    ("stop_all_sound_brings_the_volume_back", "mapping.cpp", "    owed_ = false;\n    for (int d", "    for (int d"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "    if (t == Target::KeyVolume && heard(channel)) {\n        owed_ = false;", "    if (t == Target::KeyVolume) {\n        owed_ = false;"),
    ("only_the_player_makes_it_louder", "mapping.cpp", "heard(l.channel) || strays(Target::KeyVolume, l.channel)", "heard(l.channel)"),
    ("only_the_player_makes_it_louder", "sound.cpp", "midi::parts(channels, on, came);", "midi::parts(channels, on, 0);"),
    ("only_the_player_makes_it_louder", "profiles.cpp", "    midi::use(p.maps, p.count, true);\n", "    midi::use(p.maps, p.count);\n"),
    ("a_profile_keeps_what_is_set_without_a_held_button", "profiles.cpp", "    p.transpose = midi::without_held(&p.play);\n", "    p.transpose = settings::get(Set::Transpose);\n"),
    ("a_profile_keeps_what_is_set_without_a_held_button", "profiles.cpp", "p.transpose != midi::without_held(nullptr)", "p.transpose != settings::get(Set::Transpose)"),
    ("a_profile_keeps_what_is_set_without_a_held_button", "midi.cpp", "            transpose = value;\n", ""),
    ("a_profile_keeps_what_is_set_without_a_held_button", "midi.cpp", "                qsid::field_set(*f, &i, value);\n", ""),
    ("a_profile_keeps_what_is_set_without_a_held_button", "midi.cpp", "play->setup.mode == profile::kSingle ? 0 : m.part", "m.part"),
    ("only_the_player_makes_it_louder", "profiles.cpp", "    midi::use(p.maps, p.count);\n", "    midi::use(p.maps, p.count, true);\n"),
    ("only_the_player_makes_it_louder", "sound.cpp", "            on |= g_work.setup.on >> i & 1 ? bit : 0;\n", "            on |= bit;\n"),
    ("clean_refuses_nonsense", "mapping.cpp", "if (m.low < r.low || m.high > r.high || m.low >= m.high)", "if (false)"),
    ("survives_any_stream", "mapping.cpp", "    if (i < 0 || i >= count_) {\n        return false;", "    if (i < 0) {\n        return false;"),
    ("defaults_are_clean", "profile.cpp", "    s.voices = 3;\n", ""),
    ("a_renamed_sound_is_found_again", "profile.cpp", "i < n && print; i++", "false; i++"),
    ("devices", "profile.cpp", "p.vendor != vendor || p.product != product", "p.vendor != vendor"),
    ("maps_go_out_and_come_back", "profile.cpp", "j.num(\"sound\", m.sound).num(\"print\", m.print);", "j.num(\"sound\", m.sound);"),
    ("hostile_maps", "profile.cpp", "!(v->valuedouble >= min && v->valuedouble <= max)", "false"),
    ("hostile_files", "profile.cpp", "if (p.count >= mapping::kMaxMaps) {", "if (p.count > mapping::kMaxMaps) {"),
    ("damaged_storage", "profile.cpp", "        qsid::clamp_instrument(sound);\n        p.play.edited[i] =", "        p.play.edited[i] ="),
    ("profiles_load_in_order_on_a_small_stack", "profiles.cpp", "    std::sort(ids.begin(), ids.end());\n", ""),
    ("profiles_load_in_order_on_a_small_stack", "profiles.cpp", "        p.id = id;\n        g_count++;\n    }\n",
     "        p.id = id;\n        g_count++;\n    }\n"
     "    std::sort(g_list, g_list + g_count, [](const Profile &a, const Profile &b) { return a.id < b.id; });\n"),
    ("a_part_that_comes_on_has_what_it_missed", "sound.cpp", "                    came |= 1 << (blob.channel ? blob.channel - 1 : 0);\n", ""),
    ("a_learned_pad_holds_the_notes_of_every_part", "sound.cpp", "midi::parts(channels, on, came);", "midi::parts(0, 0, came);"),
    ("nothing_is_written_while_the_storage_is_erased", "storage.cpp", "    Guard g(g_lock);\n    g_exact = false;\n    return g_ok && write_file_atomic",
     "    return g_ok && write_file_atomic"),
    ("nothing_is_written_while_the_storage_is_erased", "storage.cpp", "    Guard g(g_lock);\n    g_exact = false;\n    return g_ok && unlink", "    return g_ok && unlink"),
    ("nothing_is_written_while_the_storage_is_erased", "storage.cpp", "    Guard g(g_lock);\n    return g_ok && ::rename", "    return g_ok && ::rename"),
    ("nothing_is_written_while_the_storage_is_erased", "storage.cpp", "bool erase()\n{\n    Guard g(g_lock);", "bool erase()\n{"),
    ("nothing_is_written_while_the_storage_is_erased", "sound.cpp", "!storage::drop(path_of(id).c_str())", "unlink(path_of(id).c_str()) != 0"),
    ("nothing_is_written_while_the_storage_is_erased", "library.cpp", "storage::save(path_of", "write_file_atomic(path_of"),
    ("nothing_is_written_while_the_storage_is_erased", "library.cpp", "storage::save(kOrderFile", "write_file_atomic(kOrderFile"),
    ("nothing_is_written_while_the_storage_is_erased", "library.cpp", "!storage::drop(", "unlink("),
    ("nothing_is_written_while_the_storage_is_erased", "library.cpp", "!storage::move(", "::rename("),
    ("a_save_while_the_board_starts_is_refused_at_once", "storage.cpp",
     "size_t len)\n{\n    if (!g_tried) {\n        return false;\n    }\n", "size_t len)\n{\n"),
    ("a_save_while_the_board_starts_is_refused_at_once", "sound.cpp", "if (storage::starting()) {", "if (false) {"),
    ("a_storage_that_does_not_open_is_told", "profiles.cpp", "        if (i == g_count) {", "        if (i == g_count || !storage::ok()) {"),
    ("nothing_is_written_while_the_storage_is_erased", "profiles.cpp", "storage::save(", "write_file_atomic("),
    ("sound_buttons_from_another_board", "profiles.cpp", "sound::refer(p.maps[i], true);", "sound::refer(p.maps[i]);"),
    ("sound_buttons_from_another_board", "sound.cpp", " || (m.sound < 0 && !m.print)) {", ") {"),
    ("a_profile_that_is_not_saved_is_told", "profiles.cpp", "        g_unsaved = unsaved;\n        midi::list_changed();\n", ""),
    ("dns_answers_a_question", "portal.cpp", "put16(msg + 2, (ours ? 0x8400 : 0x8005) | (flags & 0x0100));", "put16(msg + 2, flags);"),
    ("dns_answers_a_question", "portal.cpp", "lower(static_cast<char>(p[i])) != wanted(at)", "static_cast<char>(p[i]) != wanted(at)"),
    ("dns_refuses_every_other_name", "portal.cpp", "const bool known = ", "const bool known = true || "),
    ("dns_refuses_every_other_name", "portal.cpp", "(ours ? 0x8400 : 0x8005)", "0x8400"),
    ("dns_refuses_every_other_name", "portal.cpp", "    return at == all;\n", "    return true;\n"),
    ("dns_refuses_every_other_name", "portal.cpp", "p[i] == '.' || ", ""),
    ("dns_refuses_every_other_name", "portal.cpp", "wanted(at++) != '.'", "wanted(at++) == 0"),
    ("dns_refuses_every_other_name", "portal.cpp", "    \"www.msftncsi.com\",\n", "    \"www.msftncsi.com\", \"dns.msftncsi.com\",\n"),
    ("dns_answers_a_question", "portal.cpp", "0, 1, 0, 1, 0, 0, 0, 0, 0, 4};", "0, 1, 0, 1, 0, 0, 0, 60, 0, 4};"),
    ("dns_drops_what_is_added_to_a_question", "portal.cpp", "    put16(msg + 10, 0);\n", ""),
    ("dns_truncated", "portal.cpp", "return at <= len ? at : 0;", "return at;"),
    ("dns_pointers_are_not_followed", "portal.cpp", "if (msg[at] > kMaxLabel) {", "if (false) {"),
    ("dns_oversized", "portal.cpp", " || len > kMaxQuery", ""),
    ("dns_oversized", "portal.cpp", "if (at - kHeader >= kMaxName) {", "if (false) {"),
    ("dns_other_types_get_no_address", "portal.cpp", "ours && get16(msg + end - 4) == 1;", "ours;"),
    ("dns_refuses_every_other_name", "portal.cpp", "get16(msg + end - 2) == 1 && known;", "known;"),
    ("dns_one_question_only", "portal.cpp", " || get16(msg + 4) != 1", ""),
    ("dns_answers_are_not_answered", "portal.cpp", "(flags & 0xf800) != 0 || ", ""),
    ("dns_survives_anything", "portal.cpp", "return at <= len ? at : 0;", "return at;"),
    ("own_names_and_no_others", "portal.cpp", "name.size() == own + strlen(end) && ", "name.size() >= own + strlen(end) && "),
    ("own_names_and_no_others", "portal.cpp", "return parts == 4 && digits > 0;", "return digits > 0;"),
    ("own_names_and_no_others", "portal.cpp", "c >= 'A' && c <= 'Z'", "false"),
    ("a_probe_gets_the_portal", "portal.cpp", "Visit::Portal : Visit::Refuse", "Visit::Refuse : Visit::Refuse"),
    ("other_sites_stay_out", "portal.cpp", "is_get && on_hotspot", "is_get"),
    ("other_sites_stay_out", "portal.cpp", "is_get && on_hotspot", "on_hotspot"),
    ("the_portal_page_convinces_a_phone", "portal.cpp", "0;url=http://192.168.4.1/", "0;url=/"),
    # The demo
    ("a_demo_leaves_everything_as_it_was", "sound.cpp", """        g_dirty_parts = (1 << kParts) - 1;
    }
    g_demo_id = -1;""", """        g_dirty_parts = 1;
    }
    g_demo_id = -1;"""),
    ("a_demo_leaves_everything_as_it_was", "sound.cpp", "constexpr int kDemoSlot = kFirstSlot - 1;", "constexpr int kDemoSlot = kFirstSlot;"),
    ("a_demo_stops_at_once", "sound.cpp", "    if (g_demo_id >= 0 && g_demo_stop.exchange(false)) {", "    if (false) {"),
    ("a_demo_stops_at_once", "midi.cpp", "    sound::stop_demo();\n", ""),
    ("a_demo_stops_at_once", "sound.cpp", "        g_demo_stop = true;\n    }\n    wake();\n}", "    }\n    wake();\n}"),
    ("a_demo_ends_with_its_page", "sound.cpp", "    if (g_demo_id >= 0 && g_demo_page == page) {", "    if (false) {"),
    ("a_demo_ends_with_its_page", "sound.cpp", "        g_wanted.compare_exchange_strong(wanted, 0);", "        (void)wanted;"),
    ("a_key_ends_the_demo_and_sounds", "sound.cpp", "        return false;\n    }\n    const uint32_t at", "    }\n    return false;\n    const uint32_t at"),
    ("a_key_ends_the_demo_and_sounds", "midi.cpp", "        return;  // it was let go meanwhile", "        // it was let go meanwhile"),
    ("a_key_ends_the_demo_and_sounds", "sound.cpp", "midi::play_late(k >> 16 & 15, k >> 8 & 127, k & 127);", ""),
    ("choosing_a_sound_ends_the_demo", "sound.cpp", "    forget_demos();  // who chooses a sound wants to play that one", ""),
    ("a_waiting_demo_is_stopped_too", "sound.cpp", "    g_wanted = 0;\n    g_demo_stop = true;", "    g_demo_stop = true;"),
    ("a_waiting_demo_is_stopped_too", "sound.cpp", "            stop_demo();  // it would cut this key off", ""),
    ("a_demo_after_unplugging_is_heard", "sound.cpp", "        midi::pay_volume(kDemoChannel);\n", ""),
    ("a_demo_after_unplugging_is_heard", "mapping.cpp", "    if (owed_) {  // that waits for a note", "    if (false) {  // that waits for a note"),
    ("a_demo_after_unplugging_is_heard", "sound.cpp", "g_demo_id >= 0 || fade_left() > 0", "g_demo_id >= 0"),
    ("demos_keep_to_the_rule_of_the_volume", "midi.cpp", "        sound::stop_demo();  // the volume cannot", "        // the volume cannot"),
    ("demos_keep_to_the_rule_of_the_volume", "sound.cpp", "        vTaskDelay(pdMS_TO_TICKS(kFadeMs));\n", ""),
    ("demos_keep_to_the_rule_of_the_volume", "midi.cpp", "meanwhile\n    }\n    before_note();", "meanwhile\n    }"),
    ("demos_keep_to_the_rule_of_the_volume", "mapping.cpp", "if (owed_) {  // that waits", "if (false) {  // that waits"),
    ("the_volume_works_during_a_demo", "mapping.cpp", "        out.volume(v - d.low);\n", ""),
    ("a_demo_leaves_everything_as_it_was", "sound.cpp", "{0xb0, 71, 64}, ", ""),
    ("demo_requests_cannot_flood_the_module", "sound.cpp", "kDemoPauseMs = 150;", "kDemoPauseMs = 0;"),
    ("a_module_that_does_not_answer_gets_its_parts_later", "sound.cpp", "if (modlink::command(qsid::CMD_INSTR_WRITE, p, sizeof p) != modlink::kOk || !take_parts()) {",
     "modlink::command(qsid::CMD_INSTR_WRITE, p, sizeof p);\n    if (!take_parts()) {"),
    ("demo_suits_every_sound", "demo.cpp", "s.mode == qsid::MODE_POLY", "s.mode != qsid::MODE_POLY"),
    ("demo_keys_belong_to_sounds_that_exist", "demo.cpp", '{"Cello", 48}', '{"Chello", 48}'),
    ("demo_can_be_cut_anywhere", "demo.cpp", "    running_ = held_ = false;", "    held_ = false;"),
    ("demo_after_a_stall_does_not_rush", "demo.cpp", "now - next_ > kLate ? now : next_", "next_"),
    # The link while the module starts
    ("the_noise_of_a_start_is_no_fault", "stats.h", "excused_.frames += total_.frames - settled_.frames;", ""),
    ("the_noise_of_a_start_is_no_fault", "stats.h", "excused_.timeouts += total_.timeouts - settled_.timeouts;", ""),
    ("the_noise_of_a_start_is_no_fault", "stats.h", "return open_ ? settled_ : total_;", "return total_;"),
    ("the_noise_of_a_start_is_no_fault", "stats.h", "bool starting_ = true;", "bool starting_ = false;"),
    ("a_bad_wire_still_counts", "stats.h", "void lost() { open_ = true; }", "void lost() { open_ = starting_ = true; }"),
    ("a_bad_wire_still_counts", "stats.h", "        open_ = starting_ = false;", "        open_ = false;"),
    # How long the tunes are
    ("what_was_typed_goes_first", "length.cpp", "l.how = Length::How::Typed;", ""),
    ("what_was_typed_goes_first", "length.cpp", "        l.loop_ms = ms;  // nothing", "        // nothing"),
    ("the_first_song_is_worked_out_first", "length.cpp", "        return first;\n", "        return 1;\n"),
    ("a_tune_has_only_so_much_work", "length.cpp", "found[i].end = Found::OutOfTime;", ""),
    ("a_tune_has_only_so_much_work", "length.cpp", "ms > UINT32_MAX - spent_ms ? UINT32_MAX : spent_ms + ms", "spent_ms + ms"),
    ("lengths_come_back_from_a_file", "length.cpp", "r.spent_ms = good ? get(file, kHead + r.songs * kFoundSize, 4) : 0;", "r.spent_ms = 0;"),
    ("lengths_of_another_file_are_not_taken", "length.cpp", "    put(f, r.crc, 4);\n", "    put(f, 0, 4);\n"),
    ("lengths_of_another_file_are_not_taken", "length.cpp", "songs >= 1 && songs <= kMaxSongs && ", ""),
    ("a_better_scan_starts_over_and_keeps_what_was_typed", "length.cpp", "f.compare(0, kHead, expected_head) == 0", "f.compare(0, 5, expected_head, 0, 5) == 0"),
    ("a_damaged_length_file_is_refused", "length.cpp", "get(f, body, 4) == qsid::crc32(reinterpret_cast<const uint8_t *>(f.data()), body)", "true"),
    ("a_damaged_length_file_is_refused", "length.cpp", "f.size() == body + 4", "f.size() >= body + 4"),
    ("a_length_file_with_nonsense_is_refused", "length.cpp", "        good = sensible(f);\n", ""),
    ("a_length_file_with_nonsense_is_refused", "length.cpp", "f.loop_ms > 0 && ", ""),
    ("a_length_file_with_nonsense_is_refused", "length.cpp", "        good = r.typed[i] <= kLongestTyped;\n", ""),
    ("goes_on_at_the_length", "length.cpp", "        end_ = length.ms;", "        end_ = after_ms;"),
    ("goes_on_at_the_length", "length.cpp", "std::max(end_, kShortest)", "end_"),
    ("goes_on_after_the_fixed_time_without_a_length", "length.cpp", "return ms >= after_ms;", "return false;"),
    ("nothing_ends_a_tune_without_go_on", "length.cpp", "    if (!go_on) {\n        set_ = false;\n        return false;", "    if (!go_on) {\n        set_ = false;"),
    ("a_length_that_comes_late", "length.cpp", "end_ + (ms - end_ + loop - 1) / loop * loop", "ms"),
    ("a_length_that_comes_late", "length.cpp", " || !(length == length_)", ""),
    ("lengths_of_all_songs_with_few_writes", "lengths.cpp", "kSaveEvery = 300000000;", "kSaveEvery = 0;"),
    ("lengths_of_all_songs_with_few_writes", "lengths.cpp", "    g_area = g_file = nullptr;\n", "    g_area = nullptr;\n"),
    ("lengths_of_all_songs_with_few_writes", "lengths.cpp", "    g_seen = {};  // look for the next one\n", ""),
    ("a_new_tune_goes_first_then_the_one_that_is_chosen", "lengths.cpp", "best.rank >= kUrgent && ", "false && "),
    ("a_new_tune_goes_first_then_the_one_that_is_chosen", "lengths.cpp", "if (now.id && library::get(now.id, t)", "if (false && library::get(now.id, t)"),
    ("a_new_tune_goes_first_then_the_one_that_is_chosen", "library.cpp", "    t.todo |= kFresh;\n", ""),
    ("the_scan_waits_for_keys_and_demos", "lengths.cpp", "!midi::resting() || ", ""),
    ("the_scan_waits_for_keys_and_demos", "lengths.cpp", " || sound::playing_demo() >= 0", ""),
    ("the_scan_waits_for_keys_and_demos", "midi.cpp", "            if (n != 0) {\n", "            if (false && n != 0) {\n"),
    ("the_scan_holds_no_lock_while_it_rests", "lengths.cpp", "    if (!g_job.id) {\n        return kIdleMs;\n    }\n    work();", "    if (!g_job.id) {\n        return kIdleMs;\n    }\n    g_lock.take();\n    work();"),
    ("an_update_stops_the_scan_and_frees_its_memory", "lengths.cpp", "    if (g_holds > 0) {", "    if (false) {"),
    ("an_update_stops_the_scan_and_frees_its_memory", "lengths.cpp", "the turn in progress ends first, after some 10 ms\n    storage::count_if_tight(kMaxLengthFile);\n    rest();", "the turn in progress ends first, after some 10 ms"),
    ("after_an_update_nothing_is_worked_out", "lengths.cpp", "    if (!kept_) {", "    if (true) {"),
    ("lengths_belong_to_what_is_in_the_file", "library.cpp", "        g_tunes[i].crc = crc;", "        g_tunes[i].crc = 1;"),
    ("a_typed_length_wins_until_it_is_cleared", "lengths.cpp", "        r->typed[song - 1] = before;\n", ""),
    ("a_typed_length_wins_until_it_is_cleared", "lengths.cpp", "song < 1 || song > r->songs || ", ""),
    ("a_typed_length_wins_until_it_is_cleared", "lengths.cpp", "r->any_typed() ? pack_typed(*r) : \"\"", "pack_typed(*r)"),
    ("the_lengths_go_with_the_tune", "library.cpp", "{Beside::Found, Beside::Typed, Beside::Muted}", "{Beside::Typed, Beside::Muted}"),
    ("the_lengths_go_with_the_tune", "library.cpp", "{Beside::Found, Beside::Typed, Beside::Muted}", "{Beside::Found, Beside::Muted}"),
    ("a_tune_deleted_in_the_middle_is_left", "lengths.cpp", "if (g_job.id && library::index_of(g_job.id) < 0) {", "if (false) {"),
    ("one_song_and_one_file_have_their_limits", "lengths.cpp", "} else if (g_work_us > (g_job.asked ? kMostWorkAsked : kMostWork)) {", "} else if (false) {"),
    ("one_song_and_one_file_have_their_limits", "lengths.cpp", "            r->spend(work_ms, kMostWorkFile);\n", ""),
    ("no_memory_and_no_room", "lengths.cpp", "        g_not_before = esp_timer_get_time() + kNoMemoryWait;\n", ""),
    ("no_memory_and_no_room", "lengths.cpp", "        tell(id, *g_record[kOwn], library::kGivenUp);\n", ""),
    ("no_memory_and_no_room", "library.cpp", "        if (g_tunes[k].todo & kGivenUp) {\n            look_again(g_tunes[k]);\n        }\n", ""),
    ("a_file_that_cannot_be_read_does_not_stop_the_others", "lengths.cpp", "        library::note(id, none, t.todo | library::kGivenUp);\n", "        library::note(id, none, t.todo);\n"),
    ("a_crash_leaves_a_mark", "length.cpp", " || check != check_of(*this)", ""),
    ("a_crash_leaves_a_mark", "length.cpp", "magic != kMarkMagic || ", ""),
    ("a_crash_leaves_a_mark", "length.cpp", "    set(too_many() ? 0 : old_id, old_song);\n", "    set(old_id, old_song);\n"),
    ("a_crash_leaves_a_mark", "length.cpp", "    set(too_many() ? 0 : old_id, old_song);\n", "    set(0, 0);\n"),
    ("a_crash_leaves_a_mark", "length.cpp", "if (!crash || ", "if ("),
    ("a_song_that_crashes_the_board_is_left_out", "lengths.cpp", "    case ESP_RST_PANIC:\n", ""),
    ("a_song_that_crashes_the_board_is_left_out", "lengths.cpp", "    case ESP_RST_INT_WDT:\n", ""),
    ("a_song_that_crashes_the_board_is_left_out", "lengths.cpp", "    case ESP_RST_CPU_LOCKUP:\n", ""),
    ("a_song_that_crashes_the_board_is_left_out", "lengths.cpp", "        r->found[g_crashed.song - 1].end = Found::Crashed;\n", ""),
    ("a_song_that_crashes_the_board_is_left_out", "lengths.cpp", "        tell(g_crashed.id, *r);\n        save_own();\n", "        tell(g_crashed.id, *r);\n        g_dirty = false;\n"),
    ("a_normal_start_leaves_nothing_out", "lengths.cpp", "    bool crash = false;\n", "    bool crash = true;\n"),
    ("a_normal_start_leaves_nothing_out", "lengths.cpp", "    g_area = g_file = nullptr;\n    g_mark.set(0, 0);\n", "    g_area = g_file = nullptr;\n"),
    ("a_crash_at_the_files_of_a_tune_does_not_repeat_itself", "lengths.cpp", "    g_mark.set(id, 0);\n    return open(id, where);\n", "    return open(id, where);\n"),
    ("a_crash_at_the_files_of_a_tune_does_not_repeat_itself", "lengths.cpp", "    if (g_dirty) {\n        g_mark.set(id, 0);\n    }\n", "    g_mark.set(0, 0);\n"),
    ("a_crash_at_the_files_of_a_tune_does_not_repeat_itself", "lengths.cpp", "    if (g_crashed.song < 1) {\n        give_up(g_crashed.id);\n        return;\n    }\n", ""),
    ("a_crash_at_the_files_of_a_tune_does_not_repeat_itself", "lengths.cpp", "        if (give_up_next()) {", "        if (const uint32_t id = library::waiting(library::kUnread)) {\n            Guard r(g_lock);\n            open(id, kOwn);"),
    ("a_result_is_marked_until_it_is_stored", "lengths.cpp", "    g_mark.set(g_job.id, 0);  // the song is done, its tune not until it is stored\n", "    g_mark.set(0, 0);\n"),
    ("a_result_is_marked_until_it_is_stored", "lengths.cpp", "    g_area = g_file = nullptr;\n    g_mark.set(0, 0);\n", "    g_area = g_file = nullptr;\n"),
    ("the_scan_waits_for_keys_and_demos", "lengths.cpp", " || esp_timer_get_time() < g_back_at;", ";"),
    ("the_scan_waits_for_keys_and_demos", "midi.cpp", "            if (n != 0) {\n                return false;", "            if (n != 0) {\n                break;"),
    ("a_crash_while_a_key_is_held_is_not_the_songs_fault", "lengths.cpp", " || esp_timer_get_time() < g_back_at;", ";"),
    ("a_crash_while_a_key_is_held_is_not_the_songs_fault", "lengths.cpp", "        g_mark.set(0, 0);\n        return kPausedMs;\n", "        return kPausedMs;\n"),
    ("a_crash_while_a_key_is_held_is_not_the_songs_fault", "lengths.cpp", "    g_mark.set(g_job.id, g_job.song);  // again, since the last turn may have been a pause\n", ""),
    ("another_try_for_a_song_that_crashed_the_board", "lengths.cpp", " || end == Found::Crashed);\n", ");\n"),
    ("another_try_for_a_song_that_crashed_the_board", "lengths.cpp", "end == Found::Crashed ? \"crash\" : ", ""),
    ("another_try_for_a_song_that_crashed_the_board", "lengths.cpp", "r->found[g_crashed.song - 1].waits()) {", "r->found[g_crashed.song - 1].end == Found::NotYet) {"),
    ("two_crashes_stop_it_until_a_normal_start", "lengths.cpp", "    g_off = g_mark.too_many();\n", "    g_off = false;\n"),
    ("two_crashes_stop_it_until_a_normal_start", "length.cpp", "    crashes += hit;\n", ""),
    ("two_crashes_stop_it_until_a_normal_start", "lengths.cpp", "    if (g_off && left > 0) {", "    if (false) {"),
    ("two_crashes_stop_it_until_a_normal_start", "lengths.cpp", " || g_off || t.crc_known ? open(id, kAsked)", " || t.crc_known ? open(id, kAsked)"),
    ("lengths_leave_room_for_the_rest", "library.cpp", "    if (!storage::room(data.size())) {\n        return false;\n    }\n", ""),
    ("lengths_leave_room_for_the_rest", "storage.cpp", "    if (g_ok && !g_exact && !room(bytes)) {\n        count();\n", "    if (false) {\n        count();\n"),
    ("lengths_leave_room_for_the_rest", "storage.cpp", "return g_used + bytes + kReserve <= g_total;", "return g_used + bytes <= g_total;"),
    ("the_space_is_counted_without_the_locks_of_the_lists", "storage.cpp", "bool room(size_t bytes) { return g_used + bytes + kReserve <= g_total; }", "bool room(size_t bytes)\n{\n    if (g_used + bytes + kReserve > g_total) {\n        count();\n    }\n    return g_used + bytes + kReserve <= g_total;\n}"),
    ("the_space_is_counted_without_the_locks_of_the_lists", "storage.cpp", "!g_exact && ", ""),
    ("the_space_is_counted_without_the_locks_of_the_lists", "library.cpp", "    storage::count_if_tight(len);\n    Guard g(g_lock);\n", "    Guard g(g_lock);\n    storage::count_if_tight(len);\n"),
    ("the_space_is_counted_without_the_locks_of_the_lists", "lengths.cpp", "    storage::count_if_tight(4 * kMaxLengthFile);  // a turn stores less than that\n", ""),
    ("the_space_is_counted_without_the_locks_of_the_lists", "lengths.cpp", "    storage::count_if_tight(2 * kMaxLengthFile);\n    Guard g(g_lock);\n", "    Guard g(g_lock);\n    storage::count_if_tight(2 * kMaxLengthFile);\n"),
    ("lengths_leave_room_for_the_rest", "lengths.cpp", "w = in_words(r->worked_out(song), t.todo);", "w = r->worked_out(song);"),
    ("the_space_is_counted_now_and_then", "library.cpp", "    storage::written(data.size());\n", ""),
    ("the_space_is_counted_now_and_then", "lengths.cpp", "constexpr int kCountAfter = 16;", "constexpr int kCountAfter = 1;"),
    ("the_space_is_counted_now_and_then", "lengths.cpp", "    if (g_unsaid) {\n        g_unsaid = 0;\n        g_files++;\n    }\n", ""),
    ("another_try_for_a_song_that_ran_out_of_time", "lengths.cpp", "    if (before == seconds && !again) {", "    if (before == seconds) {"),
    ("another_try_for_a_song_that_ran_out_of_time", "lengths.cpp", "(g_job.asked ? kMostWorkAsked : kMostWork)", "kMostWork"),
    ("another_try_does_not_use_up_the_time_of_the_file", "lengths.cpp", "        if (!g_job.asked) {\n", "        if (true) {\n"),
    ("another_try_does_not_use_up_the_time_of_the_file", "lengths.cpp", " && !g_job.asked) {", ") {"),
    ("another_try_does_not_use_up_the_time_of_the_file", "length.cpp", "        if (found[i].end == Found::NotYet) {\n            found[i].end = Found::OutOfTime;", "        if (found[i].waits()) {\n            found[i].end = Found::OutOfTime;"),
    ("every_request_gets_its_try", "lengths.cpp", "        found.end = Found::Asked;\n", "        found.end = Found::NotYet;\n"),
    ("another_try_of_a_file_that_is_gone_comes_to_an_end", "lengths.cpp", "    if (length == 0 || !g_scan.begin(g_area, size, kEmulated, g_file, length, job.song)) {\n        tell(job.id, *r, library::kGivenUp);\n", "    if (length == 0 || !g_scan.begin(g_area, size, kEmulated, g_file, length, job.song)) {\n"),
    ("a_typed_length_stays_if_another_try_cannot_be_stored", "lengths.cpp", "            found.end = end;\n            return kNotSaved;\n", "            found.end = end;\n            r->typed[song - 1] = 0;\n            return kNotSaved;\n"),
    ("another_try_for_a_song_that_ran_out_of_time", "lengths.cpp", "        if (!library::save_beside(id, library::Beside::Found, pack_found(*r))) {", "        if (false) {"),
    ("a_new_tune_interrupts_another_try", "lengths.cpp", "            if (present < best.rank) {", "            if (false) {"),
    ("radio_sends_one_at_a_time_and_in_order", "band_outbox.h", "if (flying_ || count_ == 0) {", "if (count_ == 0) {"),
    ("radio_refuses_what_does_not_fit", "band_outbox.h", "item_[(first_ + count_++) % kRoom]", "item_[count_++ % kRoom]"),
    ("radio_refuses_what_does_not_fit", "band_outbox.h", "count_ >= kRoom || ", ""),
    ("radio_refuses_what_does_not_fit", "band_outbox.h", "len > band::kMaxFrame", "len > band::kMaxFrame + 1"),
    ("radio_goes_on_when_nobody_says_how_it_went", "band_outbox.h", "        since_ = now;\n", ""),
    ("radio_goes_on_when_nobody_says_how_it_went", "band_outbox.h", "if (from_air && at == air_) {", "if (air && at == air_) {"),
    ("radio_leaves_out_a_late_word_to_the_same_peer", "band_outbox.h", "if (older < kRemembered && memcmp(to_[at % kRemembered], to, 6) == 0) {", "if (false) {"),
    ("radio_leaves_out_a_late_word_to_the_same_peer", "band_outbox.h", "if (older < UINT32_MAX / 2 && older >= kRemembered) {", "if (false) {"),
    ("radio_leaves_out_a_late_word_to_the_same_peer", "band_outbox.h", "            skew_ = air_ - n;\n", ""),
    ("radio_leaves_out_a_late_word_to_the_same_peer", "band_outbox.h", "const uint32_t at = n + skew_;", "const uint32_t at = n;"),
    ("radio_leaves_out_a_late_word_to_the_same_peer", "band_outbox.h", "        taken_ = 0;\n", ""),
    ("radio_leaves_out_a_late_word_to_the_same_peer", "band_outbox.h", "            memcpy(to_[air_ % kRemembered], item_[first_].to, 6);\n", ""),
    ("radio_leaves_out_a_late_word_to_the_same_peer", "band_outbox.h", "            flying_ = false;\n            took_ = false;\n", "            flying_ = false;\n"),
    ("radio_tells_once_for_each_in_order_when_a_word_comes_late", "band_radio.cpp", "            g_out->took();  // its word", "            // its word"),
    ("radio_tells_once_for_each_in_order_when_a_word_comes_late", "band_radio.cpp", "const uint32_t word = ++g_words;", "const uint32_t word = g_words;"),
    ("radio_tells_once_for_each_in_order_when_a_word_comes_late", "band_radio.cpp", "    const uint32_t word = ++g_words;  // counted before anything can be lost, see Outbox::about()\n    if (!to) {\n        return;\n    }\n", "    if (!to) {\n        return;\n    }\n    const uint32_t word = ++g_words;\n"),
    ("radio_heals_a_skipped_word_on_one_peer", "band_outbox.h", "if (lag != 0 && (lag == 1 || lag == suspect_)) {", "if (false) {"),
    ("radio_heals_a_skipped_word_on_one_peer", "band_outbox.h", "(lag == 1 || lag == suspect_)", "(lag == suspect_)"),
    ("radio_heals_a_skipped_word_on_one_peer", "band_outbox.h", "skew_ += lag;  // the radio", "skew_ += lag + 1;  // the radio"),
    ("radio_heals_a_run_of_skipped_words", "band_outbox.h", "skew_ += lag;  // the radio", "skew_ += 1;  // the radio"),
    ("radio_heals_a_run_of_skipped_words", "band_outbox.h", "                suspect_ = lag;\n", "                suspect_ = 0;\n"),
    ("radio_heals_a_run_of_skipped_words", "band_outbox.h", "            if (from_air) {\n                late_++;\n                lag_ = older;\n            } else if (air) {\n                others_++;\n            }\n            return false;", "            if (air) {\n                others_++;\n            }\n            return false;"),
    ("radio_heals_a_run_of_skipped_words", "band_outbox.h", "            if (from_air) {\n                late_++;\n                lag_ = older;\n            } else if (air) {\n                others_++;\n            }\n            return false;", "            if (from_air) {\n                late_++;\n            } else if (air) {\n                others_++;\n            }\n            return false;"),
    ("radio_forgets_a_suspect_once_a_frame_lands", "band_outbox.h", "            } else {\n                suspect_ = lag;\n            }", "            } else if (lag != 0) {\n                suspect_ = lag;\n            }"),
    ("radio_heals_a_run_of_skipped_words", "band_outbox.h", "                lag_ = older;\n            } else if (air) {\n                others_++;  // about", "            } else if (air) {\n                others_++;  // about"),
    ("radio_puts_right_a_wrong_guess_about_a_skip", "band_outbox.h", "late_ == 1 && others_ == 0 ? lag_ : 0", "late_ == 1 ? lag_ : 0"),
    ("radio_puts_right_a_wrong_guess_about_a_skip", "band_outbox.h", "late_ == 1 && others_ == 0 ? lag_ : 0", "late_ >= 1 && others_ == 0 ? lag_ : 0"),
    ("radio_puts_right_a_wrong_guess_about_a_skip", "band_outbox.h", "(lag == 1 || lag == suspect_)", "(lag == 1 || true)"),
    ("radio_puts_right_a_wrong_guess_about_a_skip", "band_outbox.h", "            if (from_air) {\n                late_++;\n                lag_ = older;\n            } else if (air) {\n                others_++;  // about", "            if (air) {\n                late_++;\n                lag_ = older;\n            } else if (air) {\n                others_++;  // about"),
    ("radio_puts_right_a_wrong_guess_about_a_skip", "band_outbox.h", "            if (from_air) {\n                late_++;\n                lag_ = older;\n            } else if (air) {\n                others_++;\n            }\n            return false;", "            if (air) {\n                late_++;\n                lag_ = older;\n            } else if (air) {\n                others_++;\n            }\n            return false;"),
    ("radio_puts_right_a_wrong_guess_about_a_skip", "band_outbox.h", "        if (from_air) {\n            skew_ = air_ - n;", "        if (from_air) {\n            skew_ = skew_;"),
    # landed_ = true in the first branch of about() is seen by two tests. The one in the branch
    # that starts the count again cannot be: others_ is counted before it, see the comment there
    ("radio_leaves_out_a_late_word_to_the_same_peer", "band_outbox.h", "            // radio_puts_right_a_wrong_guess_about_a_skip\n            landed_ = true;\n", "            // radio_puts_right_a_wrong_guess_about_a_skip\n"),
    ("radio_puts_right_a_wrong_guess_about_a_skip", "band_outbox.h", "            // radio_puts_right_a_wrong_guess_about_a_skip\n            landed_ = true;\n", "            // radio_puts_right_a_wrong_guess_about_a_skip\n"),
    ("an_answer_goes_in_pieces_and_not_for_ever", "timing.h", "if (pace.left(now()) < 0 || !send(", "if (!send("),
    ("an_answer_goes_in_pieces_and_not_for_ever", "timing.h", "std::min(piece, size - at)", "size - at"),
    ("an_answer_goes_in_pieces_and_not_for_ever", "timing.h", "|| !send(data + at,", "|| send(data + at,"),
    ("a_slow_reader_holds_the_server_for_the_limit_only", "timing.h", "        if (!started_) {", "        if (true) {"),
    ("a_slow_reader_holds_the_server_for_the_limit_only", "timing.h", "        started_ = false;\n", ""),
    ("a_slow_reader_holds_the_server_for_the_limit_only", "timing.h", "(left + 999) / 1000 * 1000", "left"),
    ("a_slow_reader_holds_the_server_for_the_limit_only", "timing.h", "std::min(kSendWait, (left", "std::max(kSendWait, (left"),
    ("a_slow_reader_holds_the_server_for_the_limit_only", "timing.h", "        if (ahead_ <= 0) {\n            return kSendWait;", "        if (ahead_ < 0) {\n            return kSendWait;"),
    ("a_slow_reader_holds_the_server_for_the_limit_only", "timing.h", "        if (ahead_ <= 0) {\n            return kSendWait;", "        if (true) {\n            return kSendWait;"),
    ("a_slow_but_steady_reader_gets_a_long_answer", "timing.h", "until_ = std::min(until_ + bought, now + ahead_);", "until_ = std::min(until_, now + ahead_);"),
    ("a_slow_but_steady_reader_gets_a_long_answer", "timing.h", "        pace.went(now(), n);\n", ""),
    ("a_slow_but_steady_reader_gets_a_long_answer", "timing.h", "            pace_.went(now, static_cast<size_t>(bytes));\n", ""),
    ("a_slow_but_steady_reader_gets_a_long_answer", "timing.h", "1 << 20)) * 1000000 / kBytesPerSecond;", "1 << 20)) * 1000000 / kBytesPerSecond / 2;"),
    ("a_reader_that_stops_after_a_fast_start_is_given_up_soon", "timing.h", "until_ = std::min(until_ + bought, now + ahead_);", "until_ = until_ + bought;"),
    ("each_task_has_a_clock_of_its_own", "timing.h", "            if (who == task) {\n", "            if (who != nullptr) {\n"),
    ("each_task_has_a_clock_of_its_own", "timing.h", "who == nullptr && task_[i].compare_exchange_strong(who, task)", "who == nullptr"),
    ("each_task_has_a_clock_of_its_own", "timing.h", "        return nullptr;\n    }\n\nprivate:\n    std::atomic", "        return &time_[0];\n    }\n\nprivate:\n    std::atomic"),
    ("radio_tells_once_for_each_in_order_when_a_word_comes_late", "band_radio.cpp", "    g_words = 0;  // the callback is not registered yet\n", ""),
    ("radio_tells_once_for_each_in_order_when_a_word_comes_late", "band_radio.cpp", "g_out->about(e.word, e.peer) && ", "g_out->flying() && memcmp(g_out->current().to, e.peer, 6) == 0 && "),
    ("radio_makes_room_for_a_new_peer", "band_outbox.h", "        memmove(peer_[1], peer_[0], static_cast<size_t>(at) * 6);\n        memcpy(peer_[0], to, 6);\n", "        memcpy(peer_[at], to, 6);\n"),
    ("radio_makes_room_for_a_new_peer", "band_outbox.h", "                count_--;\n                return;", "                return;"),
    ("radio_wakes_its_owner", "band_radio.cpp", "g_on && !g_awake.exchange(true) &&", "g_on &&"),
    ("radio_wakes_its_owner", "band_radio.cpp", "                g_awake = false;  // before the owner looks for what is new, so that none is missed\n", ""),
    ("radio_wakes_its_owner", "band_radio.cpp", "        g_awake = false;  // the queue is full, so next() is about to return anyway\n", ""),
    ("radio_wakes_its_owner", "band_radio.cpp", "    xQueueReset(g_queue);\n    g_awake = false;\n", "    xQueueReset(g_queue);\n"),
    ("radio_tells_how_each_message_went", "band_radio.cpp", "const bool tell = !i.to_all();", "const bool tell = true;"),
    ("radio_tells_how_each_message_went", "band_radio.cpp", "if (g_out->overdue(esp_timer_get_time())) {", "if (false) {"),
    ("radio_tells_how_each_message_went", "band_radio.cpp", "        if (land(false, e)) {\n            e.at = esp_timer_get_time();\n            return true;\n        }\n    }\n    return false;", "        g_out->done();\n    }\n    return false;"),
    ("radio_tells_how_each_message_went", "band_radio.cpp", "    if (full) {\n        esp_now_del_peer(gone);\n    }\n", ""),
    ("radio_takes_what_comes_in", "band_radio.cpp", " || len > static_cast<int>(band::kMaxFrame)", " || len > 300"),
    ("radio_takes_what_comes_in", "band_radio.cpp", "role == Role::Main ? WIFI_IF_AP : WIFI_IF_STA", "WIFI_IF_STA"),
    ("silent_is_heard_and_leaves_the_volume", "settings.cpp", " && get(Set::Silent)) {\n            return 0;", " && false) {\n            return 0;"),
    ("silent_is_heard_and_leaves_the_volume", "settings.cpp", "id == Set::Silent ? kDefs[static_cast<int>(Set::Volume)].config_id : ", ""),
    ("silent_is_heard_and_leaves_the_volume", "settings.cpp", "!g_volume_chosen && !get(Set::Silent);", "!g_volume_chosen;"),
    ("a_pedal_gives_its_voices_to_held_keys", "midi.cpp", "        make_room(channel, note);\n        if (held != note) {", "        if (held != note) {"),
    ("a_pedal_gives_its_voices_to_held_keys", "midi.cpp", "                g_pressed[c][n] |= kSilent;\n", "                break;\n"),
    ("a_pedal_gives_its_voices_to_held_keys", "midi.cpp", "                    } else if (ring) {\n                        end_ring(c, n);", "                    } else if (false) {\n                        end_ring(c, n);"),
    ("a_pedal_gives_its_voices_to_held_keys", "midi.cpp", " || n == note) {  // that one", ") {  // that one"),
    ("a_part_takes_no_voice_of_another", "midi.cpp", " || note < part.low || note > part.high", ""),
    ("a_pedal_gives_its_voices_to_held_keys", "midi.cpp", "old > age[ring]", "old < age[ring]"),
    ("a_part_takes_no_voice_of_another", "midi.cpp", "(part.channel && part.channel != channel + 1) || ", ""),
    ("the_module_tells_how_many_notes_fit", "sound.cpp", "!p.enabled ? 0 : poly ? voices : 1", "poly ? voices : 1"),
    ("the_module_tells_how_many_notes_fit", "sound.cpp", "    tell_rooms();\n", ""),
    ("every_setting_fits_into_the_list_of_a_band", "offers.cpp", "{\"Oscillator 1\", \"Osc 1 \"}", "{\"Oscillator 1\", \"Oscillator 1 \"}"),
    ("every_setting_fits_into_the_list_of_a_band", "offers.cpp", "std::max(g_now.sounds - 1, 0)", "f.high"),
    ("a_main_board_moves_every_setting", "offers.cpp", "return ~settings::get(Set::Mute)", "return settings::get(Set::Mute)"),
    ("a_main_board_moves_every_setting", "offers.cpp", " && value <= f.max - f.min) {", ") {"),
    ("a_main_board_moves_every_setting", "offers.cpp", "f.kind == band::SETTING_PRESS ? value == 1 : ", ""),
    ("silence_from_a_main_board_ends_when_it_is_gone", "offers.cpp", "            g_silenced = value != 0;\n", ""),
    ("silence_from_a_main_board_ends_when_it_is_gone", "offers.cpp", "g_silenced.exchange(false)) {", "true) {"),
    ("silence_from_a_main_board_ends_when_it_is_gone", "offers.cpp", "        in_at = now;\n", ""),
    ("names_from_the_radio_push_out_no_profile", "profiles.cpp", "        if (far && !may_store_far()) {", "        if (false) {"),
    ("names_from_the_radio_push_out_no_profile", "profiles.cpp", " && esp_timer_get_time() >= g_far_next; }", "; }"),
    ("names_from_the_radio_push_out_no_profile", "profiles.cpp", "g_count < kMaxProfiles && esp_timer_get_time()", "esp_timer_get_time()"),
    ("names_from_the_radio_push_out_no_profile", "profiles.cpp", "g_active == kGuest && (here || may_store_far())", "g_active == kGuest && here"),
    ("names_from_the_radio_push_out_no_profile", "profiles.cpp", "    if (i == kGuest) {\n        return;\n    }\n", ""),
    ("names_from_the_radio_push_out_no_profile", "profiles.cpp", "goes_on || !g_list[g_active].device[0]", "!g_list[g_active].device[0]"),
    ("names_from_the_radio_push_out_no_profile", "profiles.cpp", "g_active != kGuest && i < g_active", "i < g_active"),
    ("a_new_sound_and_a_change_of_it_come_in_one_message", "sound.cpp", "(when < sound) == before", "(when > sound) == before"),
    ("a_new_sound_and_a_change_of_it_come_in_one_message", "sound.cpp", "        fields(true);\n", ""),
    ("a_new_sound_and_a_change_of_it_come_in_one_message", "sound.cpp", " || p.value[i] != value) {", " || true) {"),
    ("the_keyboard_at_the_main_board_maps_its_knobs", "midi.cpp", "const bool used = g_mapper", "const bool used = side == kOwn && g_mapper"),
    ("room_that_was_not_there_is_asked_for_again", "kept_room.h", "        if (!room_) {\n", "        static bool tried = false;\n        if (!tried && (tried = true)) {\n"),
    ("the_band_does_not_wait_for_the_sounds", "offers.cpp", "    sound::look(g_now);\n", "    sound::look(g_now, true);\n"),
    ("the_keyboard_at_the_main_board_has_its_profile", "profiles.cpp", "here || g_far_plays;", "here;"),
    ("the_keyboard_at_the_main_board_has_its_profile", "profiles.cpp", "    if (here) {\n        d = ", "    if (here && !g_far_plays) {\n        d = "),
    ("each_board_has_a_name_of_its_own", "portal.cpp", "end ? end : at + 1;", "at + 1;"),
    ("a_name_may_go_on_in_an_earlier_one", "portal.cpp", "        end = end ? end : at + 2;\n", "        return 0;\n"),
    ("each_board_has_a_name_of_its_own", "portal.cpp", "    if (len < kHeader || (msg[2] & 0x80)) {", "    if (len < kHeader) {"),
    ("each_board_has_a_name_of_its_own", "portal.cpp", "at == 0 || at + 4 > len", "at == 0 || at > len"),
    ("each_board_has_a_name_of_its_own", "portal.cpp", " || (other_name && is_ours(msg, other_name))", ""),
    ("the_voices_of_a_tune_are_remembered", "mutes.cpp", "    modlink::command(qsid::CMD_CONFIG, config, sizeof config);\n", ""),
    ("the_voices_of_a_tune_are_remembered", "mutes.cpp", "    store();\n    g_id = id;", "    g_id = id;"),
    ("the_voices_of_a_tune_are_remembered", "mutes.cpp", "esp_timer_get_time() - g_changed_at < kQuiet || ", ""),
    ("the_voices_of_a_tune_are_remembered", "mutes.cpp", "    notice();\n    g_song = number;", "    g_song = number;"),
    ("the_voices_of_a_tune_are_remembered", "mutes.cpp", "    if (std::any_of(g_off.begin(), g_off.end(), [](char bits) { return bits != 0; })) {", "    if (!g_off.empty()) {"),
    ("the_voices_go_with_their_tune", "mutes.cpp", " &&\n        qsid::get_u32(reinterpret_cast<const uint8_t *>(data.data())) == crc", ""),
    ("the_voices_go_with_their_tune", "mutes.cpp", "data.size() > 4 && data.size() <= 4 + kMaxSongs &&", "data.size() > 4 &&"),
    ("the_voices_go_with_their_tune", "mutes.cpp", "g_off[number - 1] & kAll", "g_off[number - 1]"),
    ("the_voices_go_with_their_tune", "library.cpp", ", Beside::Muted}", "}"),
    ("voices_that_cannot_be_stored_are_told_once", "mutes.cpp", "    g_unsaved = false;\n", ""),
    ("only_an_invite_that_holds_takes_a_unit", "band_free.h", " || memcmp(from, i.main, 6) != 0", ""),
    ("only_an_invite_that_holds_takes_a_unit", "band_free.h", "f.type == band::MSG_INVITE && !to_all && ", "f.type == band::MSG_INVITE && "),
    ("only_an_invite_that_holds_takes_a_unit", "band_free.h", "        if (f.band == band::kNoBand) {\n            return false;\n        }\n", ""),
    ("every_band_that_calls_gets_its_answer", "band_free.h", "due_ = now + kEvery + spread();", "due_ = now;"),
    ("every_band_that_calls_gets_its_answer", "band_free.h", "due_ = std::max(now, answered_ + kEvery) + spread();", "due_ = std::max(now, answered_ + kEvery);"),
    ("every_band_that_calls_gets_its_answer", "band_free.h", "count_ && now - caller_[0].at > kForgotten", "false"),
    ("a_unit_stays_in_its_band", "band_unit.cpp", "        if (free(now) && !(", "        if (!("),
    ("after_a_start_its_own_band_comes_first", "band_unit.cpp", "home_.is(to, number) && !home_.for_now() ? home_.place : 0", "home_.place"),
    ("the_place_is_for_the_band_it_belongs_to", "band_unit.cpp", " && !home_.for_now() ? home_.place : 0", " ? home_.place : 0"),
    ("the_place_is_for_the_band_it_belongs_to", "band_unit.cpp", "home_.is(to, number) && !home_.for_now() ? home_.place : 0", "0"),
    ("a_unit_that_was_just_added_keeps_its_place", "band_unit.cpp", " || home_.place != kept_.place", ""),
    ("band_unit_seldom_writes_to_flash", "band_unit.cpp", "(urgent ? kKeepSoon : kKeepEvery)", "(urgent ? 0 : kKeepEvery)"),
    ("the_power_may_go_off_at_any_moment", "band_free.h", "(!quiet && now - since_ < kLatest)", "now - since_ < kLatest"),
    ("nothing_is_written_while_somebody_plays", "band_free.h", "(!quiet && now - since_ < kLatest)", "false"),
    ("nothing_is_written_while_somebody_plays", "band_free.h", "(!quiet && now - since_ < kLatest)", "!quiet"),
    ("a_unit_that_its_main_board_has_forgotten_is_free", "band_unit.h", "state(now) == State::Waiting && now - waits_from_ >= kOwnFirst", "false"),
    ("a_unit_that_its_main_board_has_forgotten_is_free", "band_unit.h", "State::Waiting && now - waits_from_ >= kOwnFirst", "State::Waiting"),
    ("a_unit_that_its_main_board_has_forgotten_is_free", "band_unit.cpp", "f.type == band::MSG_INVITE || heard_ != 0", "f.type == band::MSG_INVITE"),
    ("a_unit_that_its_main_board_has_forgotten_is_free", "band_unit.cpp", "    waits_from_ = s == State::Waiting ? waits_from_ : now;\n", ""),
    ("a_unit_remembers_its_place_for_the_same_band_only", "band_free.h", "            to.place = home_.place;\n", ""),
    ("a_unit_remembers_its_place_for_the_same_band_only", "band_free.h", "set() && band == number && memcmp", "set() && memcmp"),
    ("a_scan_may_find_any_number_of_main_boards", "band_search.h", " || at == kMost", ""),
    ("the_hotspot_is_not_left_on_a_channel_where_it_listened", "band_search.h", "    {\n        listen_ = 0;\n        count_ = 0;\n    }", "    {\n        count_ = 0;\n    }"),
    ("band_unit_says_hello_to_a_main_board_that_does_not_know_it", "band_unit.cpp", "    if (!on_ || over_ != Over::No) {\n        return;\n    }\n    band::Frame f;", "    if (!on_) {\n        return;\n    }\n    band::Frame f;"),
    ("the_band_before_is_told_once", "band_free.h", "if (home_.place && home_.band && !home_.is(to.main, to.band)) {", "if (false) {"),
    ("the_band_before_is_told_once", "band_free.h", "        if (former_.is(to.main, to.band)) {\n            former_ = {};\n        }\n", ""),
    ("the_band_before_is_told_once", "band_unit.cpp", "        if (arrived) {\n            former_ = {};\n        }\n        return;", "        former_ = {};\n        return;"),
    ("the_band_before_is_told_once", "band_unit.cpp", "        if (arrived) {\n            former_ = {};\n        }\n        return;", "        return;"),
    ("a_unit_that_is_taken_out_is_free_at_once", "band_unit.cpp", "            end(Over::Removed);", "            lose();"),
    ("a_unit_that_is_taken_out_is_free_at_once", "band_free.h", "        home_.place = 0;\n        home_.flags", "        home_.flags"),
    ("a_unit_can_be_in_a_band_only_for_now", "band_free.h", "        if (!home_.for_now()) {\n            return true;", "        if (true) {\n            return true;"),
    ("a_unit_can_be_in_a_band_only_for_now", "band_unit.cpp", "            if (home_.for_now()) {\n                end(", "            if (false) {\n                end("),
    ("a_unit_can_be_in_a_band_only_for_now", "band_unit.cpp", "if (knows_run_ && run_ != h.run) {", "if (true) {"),
    ("always_connect_can_be_changed_while_it_plays", "band_unit.cpp", "            home_.join(w.flags);\n", ""),
    ("always_connect_can_be_changed_while_it_plays", "band_unit.cpp", "home_.for_now() != kept_.for_now() || ", ""),
    ("what_earlier_firmware_stored_is_always_connected", "band_free.h", "flags_again == static_cast<uint8_t>(~flags) && ", ""),
    ("what_earlier_firmware_stored_is_always_connected", "band_free.h", "flags = f & band::JOIN_FOR_NOW;", "flags = f;"),
    ("a_free_unit_looks_on_other_channels", "band_search.h", "        std::stable_sort(list_, list_ + count_, [](const Found &a, const Found &b) { return a.rssi > b.rssi; });\n", ""),
    ("a_free_unit_looks_on_other_channels", "band_search.h", "f->channel == here || ", ""),
    ("a_free_unit_looks_on_other_channels", "band_search.h", "now - std::max(since_, called_) < kListen", "now - since_ < kListen"),
    ("a_free_unit_looks_on_other_channels", "band_search.h", "now - alone_ < kEager ? kEvery : kLater", "kEvery"),
    ("a_free_unit_looks_on_other_channels", "band_search.h", "        if (!scans_) {\n            return;\n        }\n", ""),
    ("a_stopped_scan_is_stopped_once", "band_search.h", "            scans_ = false;\n            count_ = 0;\n            since_", "            count_ = 0;\n            since_"),
    ("the_ear_hears_calls_and_nothing_else", "band_ear.cpp", " || (data[3] != band::MSG_CALL && data[3] != band::MSG_INVITE)", ""),
    ("the_ear_hears_calls_and_nothing_else", "band_ear.cpp", "in - g_out.load() >= kPlaces", "false"),
    ("the_ear_hears_calls_and_nothing_else", "band_ear.cpp", "            esp_now_del_peer(g_peer);\n", ""),
    ("radio_puts_right_a_wrong_guess_about_a_skip", "band_outbox.h", "                others_++;  // about a frame to another peer, given up\n", ""),
    ("a_crash_is_told_once", "crash_record.h", "magic = good ? kTaken : 0;", "magic = good ? magic : 0;"),
    ("a_crash_record_with_any_word_wrong_does_not_count", "crash_record.h", " && check == sum()", ""),
    ("a_crash_record_with_any_word_wrong_does_not_count", "crash_record.h", "i < offsetof(CrashRecord, check) / 4", "i < offsetof(CrashRecord, cores) / 4"),
    ("a_crash_record_with_any_word_wrong_does_not_count", "crash_record.h", "i < offsetof(CrashRecord, check) / 4", "i < offsetof(CrashRecord, check) / 4 - 1"),
    ("a_crash_record_that_was_not_finished_does_not_count", "crash_record.h", " && check == sum()", ""),
    ("a_crash_record_that_was_not_finished_does_not_count", "crash_record.h", "            words()[i] = 0;", "            ;"),
    ("a_crash_record_of_another_layout_does_not_count", "crash_record.h", "magic == kMagic &&", "magic >> 8 == kMagic >> 8 &&"),
    ("noise_after_a_power_up_is_no_crash", "crash_record.h", " && check == sum()", ""),
    ("noise_after_a_power_up_is_no_crash", "crash_record.h", "            h ^= h >> 15;\n", ""),
    ("a_crash_record_that_would_be_read_past_its_end_does_not_count", "crash_record.h", " && core < kCores", ""),
    ("a_crash_record_that_would_be_read_past_its_end_does_not_count", "crash_record.h", " && cores[0].task[15] == 0", ""),
    ("a_crash_record_that_would_be_read_past_its_end_does_not_count", "crash_record.h", "cores[1].task[15] == 0 && ", ""),
    ("a_crash_record_that_would_be_read_past_its_end_does_not_count", "crash_record.h", " && elf[11] == 0", ""),
    ("a_crash_record_that_would_be_read_past_its_end_does_not_count", "crash_record.h", " && build[15] == 0", ""),
    ("a_name_in_a_crash_is_plain_text_and_ends", "crash_record.h", "n < N - 1 && ", "n < N && "),
    ("a_name_in_a_crash_is_plain_text_and_ends", "crash_record.h", " && from[n] <= '~'", " && from[n]"),
    ("a_name_in_a_crash_is_plain_text_and_ends", "crash_record.h", "from[n] >= ' ' && ", ""),
    ("the_way_back_from_a_crash", "crash_record.h", "word(sp - 16)", "word(sp - 12)"),
    ("the_way_back_from_a_crash", "crash_record.h", "| 0x40000000) - 3", "| 0x40000000)"),
    ("the_way_back_stops_at_a_broken_stack", "crash_record.h", "        if (!memory.stack(sp)) {\n            return;\n        }\n", ""),
    ("only_addresses_in_code_are_kept", "crash_record.h", "memory.code(pc) ? pc : 0", "pc"),
    ("only_addresses_in_code_are_kept", "crash_record.h", " || !memory.code(from)", ""),
    ("only_addresses_in_code_are_kept", "crash_record.h", "back >> 30 == 0 || ", ""),
    ("the_wait_for_the_sensor_has_an_end", "chip_sensor.h", "yes || took >= limit", "yes"),
    ("the_wait_for_the_sensor_has_an_end", "chip_sensor.h", "            return yes;\n        }\n    }", "            return true;\n        }\n    }"),
    ("the_wait_for_the_sensor_has_an_end", "chip_sensor.h", "took = clock() - from;", "took = clock();"),
    ("a_sensor_that_does_not_answer_is_left_alone_for_a_while", "chip_sensor.h", "        rest_ = kRest;\n", ""),
    ("a_sensor_that_does_not_answer_is_left_alone_for_a_while", "chip_sensor.h", "            rest_--;\n", ""),
    ("a_sensor_that_does_not_answer_is_left_alone_for_a_while", "chip_sensor.h", "        missed_++;\n", ""),
    ("a_sensor_that_does_not_answer_is_left_alone_for_a_while", "chip_sensor.h", "        stale_ = true;\n        if", "        if"),
    ("a_sensor_that_does_not_answer_is_left_alone_for_a_while", "chip_sensor.h", "        stale_ = false;\n", ""),
    ("a_sensor_that_does_not_answer_is_left_alone_for_a_while", "chip_sensor.h", "return last_ = degrees;", "return degrees;"),
    ("a_sensor_that_never_answered_gives_something_plain", "chip_sensor.h", "int last_ = kNeverRead;", "int last_ = 0;"),
    ("the_sensor_changes_its_range_as_in_esp_idf", "chip_sensor.h", "degrees >= chip.high(1) ? 0", "degrees > chip.high(1) ? 0"),
    ("the_sensor_changes_its_range_as_in_esp_idf", "chip_sensor.h", "degrees <= chip.low(2) ? 3", "degrees < chip.low(2) ? 3"),
    ("the_sensor_changes_its_range_as_in_esp_idf", "chip_sensor.h", "            chip.use(range_);\n", ""),
    ("the_sensor_changes_its_range_as_in_esp_idf", "chip_sensor.h", "                degrees = again;\n", "                ;\n"),
    ("the_sensor_changes_its_range_as_in_esp_idf", "chip_sensor.h", "        if (range >= 0 && range <= 4) {\n            range_ = range;\n        }\n", ""),
]


def remove(path):
    """A virus scanner can hold a fresh file for a moment, and Windows then refuses to delete it."""
    for _ in range(50):
        try:
            return os.remove(path)
        except PermissionError:
            time.sleep(0.1)
    os.remove(path)


def includes(path, seen=None):
    """The headers of main/ that a file there or a test uses, also through another one, such as a
    header of the tests."""
    seen = set() if seen is None else seen
    with open(path, encoding="utf-8") as f:
        for h in re.findall(r'#include "([\w.]+)"', f.read()):
            for folder in (MAIN, HERE):
                if h not in seen and os.path.isfile(os.path.join(folder, h)):
                    seen.add(h)
                    includes(os.path.join(folder, h), seen)
    return seen


def find_cjson():
    home = os.path.expanduser("~").replace("\\", "/")
    found = glob.glob(home + "/.platformio/packages/framework-espidf*/components/json/cJSON")
    return found[0] if found else ""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--cjson", default=find_cjson())
    parser.add_argument("--bugs", action="store_true")
    # The bench PC is shared: the owner wants it nowhere near 100 % (2026-12-21)
    parser.add_argument("--jobs", type=int, default=3, help="compilers at once, 3 unless told")
    # Several copies of the tree can share the bugs: 2/3 is every third one from the second on
    parser.add_argument("--part", default="1/1", help="with --bugs: K/N, every Nth bug from the Kth")
    parser.add_argument("filter", nargs="?", default="")
    args = parser.parse_args()
    if not os.path.isfile(os.path.join(args.cjson, "cJSON.c")):
        sys.exit("cJSON.c not found, name its folder with --cjson")
    os.makedirs(WORK, exist_ok=True)
    if not args.bugs and not args.filter:
        # The Python tools of the pages first: build id, skins, numbers of the band's settings
        done = subprocess.run([sys.executable, os.path.join(PROJECT, "tools", "tools_test.py")], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
        print(done.stdout.rstrip())
        if done.returncode:
            return 1

    def run(command):
        done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
        return done.returncode, done.stdout

    def build(source, name, first=(), warn=True, board=False):
        """Compiles one file. `first` are folders searched before main/."""
        out = os.path.join(WORK, name + ".o")
        folders = list(first) + [MAIN, os.path.join(HERE, "stub"), os.path.join(TOP, "common"),
                                 os.path.join(TOP, "tests"), args.cjson, os.path.join(TOP, "engine")]
        language = ["-x", "c", "-w"] if source.endswith(".c") else FLAGS + (["-Wall", "-Wextra"] if warn else ["-w"])
        if board:
            language += ["-include", os.path.join(HERE, "stub", "fake_files.h")]
        code, text = run([args.cxx] + language + ["-I" + f for f in folders] + ["-c", source, "-o", out])
        if code or text:
            print(text)
        return None if code else out

    def link(objects, name):
        exe = os.path.join(WORK, name + ".exe")
        code, text = run([args.cxx, "-static"] + objects + ["-o", exe])
        if code:
            sys.exit(text)
        return exe

    pool = concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs))

    def build_all(jobs):
        """{key: (build arguments)} to {key: object}, all at once"""
        futures = {key: pool.submit(build, *arguments) for key, arguments in jobs.items()}
        return {key: future.result() for key, future in futures.items()}

    def has_test(path, name):
        with open(path, encoding="utf-8") as f:
            return "TEST(%s)" % name in f.read()

    fixed = [os.path.join(args.cjson, "cJSON.c"), os.path.join(TOP, "tests", "main.cpp")]
    fixed += sorted(glob.glob(os.path.join(TOP, "common", "*.cpp")))
    shared = build_all({f: (f, os.path.basename(f)) for f in fixed})
    engine = build_all({f: (f, "engine_" + os.path.basename(f)) for f in [os.path.join(TOP, "engine", s) for s in ENGINE]})
    all_tests = sorted(glob.glob(os.path.join(HERE, "*_test.cpp")))
    programs = []
    for name, board, sources, test_files in (
            ("tests", False, SOURCES + ["net_memory.cpp"], [f for f in all_tests if os.path.basename(f) not in (BOARD_TEST, SETTINGS_TEST, PLAYER_TEST)]),
            ("settings", False, ["settings.cpp", "text.cpp"], [os.path.join(HERE, SETTINGS_TEST)]),
            ("player", True, ["player.cpp", "length.cpp", "text.cpp"], [os.path.join(HERE, PLAYER_TEST)]),
            ("board", True, BOARD_SOURCES, [os.path.join(HERE, BOARD_TEST)])):
        objects = dict(shared, **engine) if board else dict(shared)
        objects.update(build_all({f: (f, name + "_" + os.path.basename(f), (), True, board)
                                  for f in [os.path.join(MAIN, s) for s in sources] + test_files}))
        if None in objects.values():
            return 1
        programs.append((link(list(objects.values()), name), board, objects, test_files))
    if not args.bugs:
        results = [run([p[0]] + ([args.filter] if args.filter else [])) for p in programs]
        print("\n".join(text.rstrip() for _, text in results if not args.filter or not text.startswith("0 tests")))
        # With a filter it is enough that one of the programs has such a test
        failed = [code for code, text in results if code and not (args.filter and text.startswith("0 tests"))]
        return 1 if failed or all(code for code, _ in results) else 0

    missed = tried = 0
    part, parts = (int(x) for x in args.part.split("/"))
    for number, (test, name, original, bug) in enumerate(BUGS):
        if args.filter not in test and args.filter not in name:
            continue
        if number % parts != part - 1:
            continue
        tried += 1
        exe, board, objects, test_files = next(p for p in programs if any(has_test(f, test) for f in p[3]))
        code, text = run([exe, test])
        if code:
            sys.exit("%s must pass without a bug first:\n%s" % (test, text))
        with open(os.path.join(MAIN, name), encoding="utf-8") as f:
            source = f.read()
        if source.count(original) != 1:
            sys.exit("bug %d (%s): found %d times in %s: %s" % (number, test, source.count(original), name, original))
        folder = os.path.join(WORK, "bug")
        os.makedirs(folder, exist_ok=True)
        for old in glob.glob(os.path.join(folder, "*")):
            remove(old)
        planted = os.path.join(folder, name)
        with open(planted, "w", encoding="utf-8") as f:
            f.write(source.replace(original, bug))
        swapped = dict(objects)
        touched = [os.path.join(MAIN, name)]
        if name.endswith(".h"):
            # A header looks beside itself first. So all of them go along, with the sources that use this one
            for h in glob.glob(os.path.join(MAIN, "*.h")):
                if os.path.basename(h) != name:
                    shutil.copy(h, folder)
            touched = [f for f in objects if os.path.dirname(f) in (MAIN, HERE) and name in includes(f)]
        jobs = {}
        for f in touched:
            if f in test_files:
                source = f
            else:
                source = os.path.join(folder, os.path.basename(f))
                if source != planted:
                    shutil.copy(f, source)
            jobs[f] = (source, "bug_" + os.path.basename(f), [folder], False, board)
        swapped.update(build_all(jobs))
        if None in swapped.values():
            sys.exit("bug %d (%s) does not build" % (number, test))
        code, text = run([link(list(swapped.values()), "bug%d" % number), test])
        remove(os.path.join(WORK, "bug%d.exe" % number))
        missed += code == 0
        print("%s  %s: %s" % ("caught" if code else "MISSED", test, original.strip().splitlines()[0][:70]), flush=True)
    print("%d bugs planted, %d caught, %d missed" % (tried, tried - missed, missed), flush=True)
    return 1 if missed or not tried else 0


if __name__ == "__main__":
    sys.exit(main())
