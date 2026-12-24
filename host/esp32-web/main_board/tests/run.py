# run.py
# Description: builds and runs the PC tests of the main board, or proves that they can fail
# Status: complete, add a line to BUGS with every new test
# Required: Python 3.7 or later, a C++17 g++, and cJSON from ESP-IDF, found where PlatformIO put it
# Usage: python main_board/tests/run.py [--bugs] [--from number] [--cxx g++] [name filter]
#
# --bugs plants one bug at a time in a copy and checks that the named test goes red. Nothing
# in the source tree is changed. Work files go to .pio/main_tests.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
MINE = os.path.dirname(HERE)
PROJECT = os.path.dirname(MINE)
TOP = os.path.dirname(os.path.dirname(PROJECT))
WORK = os.path.join(PROJECT, ".pio", "main_tests")
SOURCES = ["band_json.cpp", "conductor.cpp", "errand.cpp", "knobs.cpp", "looping.cpp", "notation.cpp", "setups.cpp"]
OTHERS = [os.path.join(PROJECT, "main", s) for s in ("band_unit.cpp", "mapping.cpp", "text.cpp")] + \
         [os.path.join(MINE, "loops", s) for s in ("loop_json.cpp", "song_json.cpp", "song_edit.cpp", "song_list.cpp")] + [os.path.join(TOP, "tests", "main.cpp")]

# With a stand-in for ESP-IDF in tests/errand_stub and its real http_parser
ERRAND = ["errand.cpp", "errand_test.cpp"]

# Firmware that is on boards already, see tests/before.h. Out of git, and with other names, because
# the code of today is in the same program
BEFORE = {
    "sid": ("e5c5b7e", ["common/band_protocol.h", "common/band_protocol.cpp", "host/esp32-web/main/band_unit.h",
                        "host/esp32-web/main/band_unit.cpp"], ["band", "BandUnit"]),
    "main": ("7fece48", ["common/band_protocol.h", "common/band_protocol.cpp", "host/esp32-web/main/mapping.h",
                         "host/esp32-web/main/mapping.cpp", "host/esp32-web/main_board/clock.h",
                         "host/esp32-web/main_board/knobs.h", "host/esp32-web/main_board/knobs.cpp",
                         "host/esp32-web/main_board/conductor.h", "host/esp32-web/main_board/conductor.cpp"],
             ["band", "Conductor", "Clock", "mapping", "knobs"]),
}

L, I, G, LT = "looping.cpp", "inbox.h", "loops/song_json.cpp", "loop_turns.h"
C, N, H, W, U, V, K, T, J, B, S, O, P = "conductor.cpp", "conductor.h", "hands.h", "radio_watch.h", "turns.h", "save_when.h", "knobs.cpp", "clock.h", "band_json.cpp", "band_json.h", "shelf.h", "outgoing.h", "common/band_protocol.cpp"
# (test that must fail, file in main_board/ or in common/, original text, text with the bug). A test
# file in tests/ can have one too, for a mistake that a test radio has to refuse
BUGS = [
    # The note at the cursor of a page, which the board ends
    ("a_page_hears_a_note_that_never_hangs", L, "    if (now_ >= heard_until_ || beat.running) {", "    if (beat.running) {"),
    ("a_page_hears_a_note_that_never_hangs", L, "    if (now_ >= heard_until_ || beat.running) {", "    if (now_ >= heard_until_) {"),
    ("a_page_hears_a_note_that_never_hangs", L, "        if (!problem) {\n            let_go();", "        if (!problem) {"),
    ("a_page_hears_a_note_that_never_hangs", L, "    if (!options && !song && !past && (", "    if (!options && !song && !past && !hears && ("),
    ("a_first_key_ends_the_note_that_a_page_hears", L, "{\n    let_go();\n    band::Beat beat;", "{\n    band::Beat beat;"),
    # The scenes and the order as the page changes them, and what marks a song as not saved
    ("the_page_edits_the_song_and_takes_it_back", L, "        changed = songs_.changed();\n        if (of_song) {", "        if (of_song) {"),
    ("the_page_edits_the_song_and_takes_it_back", L, "    if (what >= What::Cell) {\n        songs_.restore(", "    if (true) {\n        songs_.restore("),
    ("the_page_edits_the_song_and_takes_it_back", L, "    if (what >= What::Cell) {\n        songs_.restore(", "    if (false) {\n        songs_.restore("),
    ("the_page_edits_the_song_and_takes_it_back", L, "    return 6 + length + songs_.keep(out + 6 + length, room - 6 - length);", "    return 6 + length;"),
    ("the_page_hears_which_patterns_have_notes", L, "    notes = (notes ^ v.patterns) * 16777619u;\n", ""),
    ("a_changed_sound_makes_the_song_unsaved", L, "    add(v.song.unsaved);\n", ""),
    ("a_song_edit_is_for_the_instruments_the_page_showed", L, "        o.is = Owner::Is::Leaving;\n        songs_.touch();\n", "        o.is = Owner::Is::Leaving;\n"),
    ("a_song_edit_is_for_the_instruments_the_page_showed", L, "        songs_.touch();\n        o = Owner();\n", "        o = Owner();\n"),
    ("a_changed_sound_makes_the_song_unsaved", L, "owner_[i].is != Owner::Is::Ready || !in_the_song(i)) {", "owner_[i].is != Owner::Is::Ready) {"),
    ("a_changed_sound_makes_the_song_unsaved", L, "return songs_.sets().track[track].count > 0 || has_loops(track);", "return has_loops(track);"),
    ("a_changed_sound_makes_the_song_unsaved", L, "return songs_.sets().track[track].count > 0 || has_loops(track);", "return songs_.sets().track[track].count > 0;"),
    ("a_changed_sound_makes_the_song_unsaved", L, "    if (here) {\n        settings_changes_++;", "    if (here) {\n        ;"),
    ("a_changed_sound_makes_the_song_unsaved", L, "    } else {\n        settings_changes_++;", "    } else {\n        ;"),
    ("a_changed_sound_makes_the_song_unsaved", C, "        u->touched.here += r->value != was && band", "        u->touched.here += band"),
    ("a_changed_sound_makes_the_song_unsaved", C, "r->value != was && band::in_song(u->kind, r->number, r->kind);", "r->value != was;"),
    ("a_changed_sound_makes_the_song_unsaved", C, "u.touched.there += band::in_song(u.kind, r.number, r.kind) &&", "u.touched.there +="),
    ("a_song_that_sets_its_sounds_is_still_saved", L, "    } else if ((sets_due_ | sets_sent_) >> i & 1) {\n", "    } else if (false) {\n"),
    ("a_song_that_sets_its_sounds_is_still_saved", L, "        told_ = static_cast<uint16_t>(told_ | 1u << i);", "        ;"),
    ("a_song_that_sets_its_sounds_is_still_saved", L, " && !band_.has_values(i + 1, due_id_[i], t.at, t.count);", ";"),
    ("a_knob_that_a_loop_turns_leaves_the_song_saved", C, " && !by_loop(u, r, value);", ";"),
    ("a_knob_that_a_loop_turns_leaves_the_song_saved", L, "    if (msg[0] >= 0xa0) {", "    if (msg[0] >= 0xf0) {"),
    # What a loop turns and what somebody turns at the instrument, see loop_turns.h
    ("a_loop_with_a_pedal_does_not_hide_a_changed_sound", L, "    if (looper_.clock().running()) {\n        for (int i = 0; i < kPlaces; i++) {\n            watch(i);", "    if (false) {\n        for (int i = 0; i < kPlaces; i++) {\n            watch(i);"),
    ("a_loop_with_a_pedal_does_not_hide_a_changed_sound", C, "    return !known || value == h.was;", "    return true;"),
    ("a_loop_with_a_pedal_does_not_hide_a_changed_sound", LT, "            if (now >= run_[i].ready) {", "            if (false) {"),
    ("a_bar_that_the_song_seldom_plays_is_known_apart_from_the_others", C, "                s = Span();\n", "                ;\n"),
    ("a_song_that_cuts_a_pattern_short_does_not_hide_a_changed_sound", LT, "        if (end > first && runs_ < kMost) {", "        if (end > first && tick >= round_.start + round_.length && runs_ < kMost) {"),
    ("a_song_that_cuts_a_pattern_short_does_not_hide_a_changed_sound", C, "            if (is.first <= s.first && is.end >= s.end) {", "            if (true) {"),
    ("a_bar_that_the_song_seldom_plays_is_known_apart_from_the_others", LT, "static_cast<uint8_t>(end)}, now + kAnswerUs};", "static_cast<uint8_t>(64)}, now + kAnswerUs};"),
    ("a_loop_that_is_cut_off_never_marks_the_song", LT, "        const int64_t first = (round_.begin - round_.start + bar_ - 1) / bar_;", "        const int64_t first = 0;"),
    ("a_loop_that_is_cut_off_never_marks_the_song", LT, "            live(next, turned, after, now);\n", ""),
    ("a_loop_that_is_cut_off_never_marks_the_song", LT, "                live(round_, before, end, now);\n", ""),
    ("a_bar_that_the_song_seldom_plays_is_known_apart_from_the_others", C, "h.bars[b.slot] >> b.bar & 1;", "true;"),
    ("a_loop_that_turns_a_kept_setting_never_marks_the_song", LT, "            if (now >= run_[i].ready) {", "            if (true) {"),
    ("a_loop_that_turns_a_kept_setting_never_marks_the_song", C, "    if (h.unsure || !h.lives) {\n        return h.unsure;", "    if (h.unsure || !h.lives) {\n        return false;"),
    ("a_loop_that_turns_a_kept_setting_never_marks_the_song", LT, "        } else {\n            beside_until_ = now + kAnswerUs;\n", "        } else {\n"),
    ("a_loop_that_turns_a_kept_setting_never_marks_the_song", C, "return s.proves(still) && bar >= s.first && bar < s.end;", "return bar >= s.first && bar < s.end;"),
    ("a_loop_that_turns_a_kept_setting_never_marks_the_song", C, "    const int64_t still = std::max(r.changed_at, h.still_from);", "    const int64_t still = h.still_from;"),
    ("a_loop_that_turns_a_kept_setting_never_marks_the_song", L, "    for (int i = 0; i < kPlaces; i++) {\n        band_.loop_turns(i + 1, room_.turns[i].now_is(now_));\n    }\n", ""),
    ("every_answer_has_the_number_of_the_song", L, "    changed = problem || options || hears || (past && !named) ? 0 : loop_json::answer(looper_, body, track->valueint);\n    if (of_song) {", "    changed = problem || options || hears || (past && !named) ? 0 : loop_json::answer(looper_, body, track->valueint);\n    if (false) {"),
    ("the_answer_is_of_the_pattern_that_was_edited", L, "loop_json::answer(looper_, body, track->valueint)", "looper_.changed(track->valueint, looper_.slot(track->valueint))"),
    ("every_answer_has_the_number_of_the_song", L, "        changed = 0;\n        if (of_song) {", "        changed = 0;\n        if (false) {"),
    ("the_numbers_begin_where_the_start_says", "looping.h", "        songs_.count_from(n);\n", ""),
    ("the_numbers_begin_where_the_start_says", "looping.h", "        looper_.count_from(n);\n", ""),
    # A unit of the test radio with a value outside the range of its row is a mistake of the test, and
    # the test radio fails it. Until lane listfix a main board refused that whole page, so the list
    # never came and nothing said why (see main_board/README.md)
    ("a_song_reaches_an_instrument_that_was_off_at_open", "tests/looping_test.cpp", "        if (full) {\n            sounds_on(s.unit, 0, 3, 100);\n        } else {\n            s.unit.value[0] = 5;",
     "        if (full) {\n            sounds_on(s.unit, 0, 3, 200);\n        } else {\n            s.unit.value[0] = 5;"),
    ("a_real_unit_with_the_full_list_has_it_again_after_9_s_away", "tests/both_test.cpp", "v[0x1000] = 100,", "v[0x1000] = 200,"),
    # One of a maker with a value above its span has its whole list all the same
    ("a_real_unit_with_values_above_their_span_has_its_list", P, "if (row.value > span) row.value = static_cast<uint16_t>(span);", "if (row.value > span) return false;"),
    ("a_real_unit_with_values_above_their_span_has_its_list", C, "const uint16_t value = std::min(v.at[i].value, r->steps);", "const uint16_t value = v.at[i].value;"),
    ("a_row_with_a_wrong_span_does_not_cost_the_rest_of_the_list", P, "      at += 10 + n;\n      continue;\n", "      return false;\n"),
    ("a_row_with_a_wrong_span_does_not_cost_the_rest_of_the_list", C, "SettingsAsk{static_cast<uint16_t>(u.have + u.skipped)}", "SettingsAsk{u.have}"),
    ("a_row_with_a_wrong_span_does_not_cost_the_rest_of_the_list", C, "            u.skipped++;\n            continue;\n", "            u.skipped++;\n"),
    ("a_value_above_all_there_are_does_not_cost_the_others", C, "good = decode(f.content, f.len, v, true);", "good = decode(f.content, f.len, v);"),
    ("half_a_list_is_not_saved_from_and_gets_no_sounds", C, "    u.list = 0;\n    u.era = ++eras_;", "    u.era = ++eras_;"),
    ("a_real_unit_with_the_full_list_has_it_again_after_9_s_away", C, "    u.asking = u.abilities & band::CAN_SETTINGS;\n", "    u.asking = u.asking && (u.abilities & band::CAN_SETTINGS);\n"),
    ("a_song_keeps_the_sounds_of_its_instruments", L, "        sets_due(band::tracks_of(songs_.sets()));\n        send_sets(now_);\n        deliver();\n        songs_.left(left);", "    deliver();\n    songs_.left(left);"),
    ("a_song_keeps_the_sounds_of_its_instruments", L, "ready[i] ? band_.song_values(", "false ? band_.song_values("),
    ("a_song_keeps_the_sounds_of_its_instruments", C, "        if (band::in_song(u.kind, rows[i].number, rows[i].kind)) {", "        if (true) {"),
    ("a_song_sets_its_sounds_again_from_its_start", L, "        songs_.keep_sets();  // what the instruments", "        // what the instruments"),
    ("a_song_sets_its_sounds_again_from_its_start", L, "cJSON_IsNumber(play) && play->valueint == 0)", "cJSON_IsNumber(play))"),
    ("a_song_sets_its_sounds_again_from_its_start", L, "            send_sets(std::max(now_, now));", "            ;"),
    ("a_song_sets_its_sounds_again_from_its_start", L, "        if (r == Conductor::Result::Gone) {\n            continue;  // away", "        if (false) {\n            continue;  // away"),
    ("a_song_sets_its_sounds_again_from_its_start", C, "    if (!u->here || !u->list || u->asking || !u->have) {", "    if (!u->list || u->asking || !u->have) {"),
    # What a song sends is watched until it has arrived, and goes again after a new start
    ("a_song_reaches_an_instrument_that_starts_again_meanwhile", L, "            if (r == Conductor::Result::Gone && set_tries_[i] < kSetTries) {", "            if (false) {"),
    ("a_song_reaches_an_instrument_that_starts_again_meanwhile", L, "            if (r == Conductor::Result::Ok && now - set_landed_[i] < kSettledUs) {", "            if (false) {"),
    ("a_song_reaches_an_instrument_that_starts_again_meanwhile", L, "        if (sets_due_ | sets_sent_) {", "        if (sets_due_) {"),
    ("a_song_reaches_an_instrument_that_starts_again_meanwhile", C, "    u.era = ++eras_;  // what was dirty is not sent any more\n", ""),
    ("a_song_reaches_an_instrument_that_was_off_at_open", C, "    return u.dirty || u.flyers ? Result::Full : Result::Ok;", "    return Result::Ok;"),
    ("a_song_reaches_an_instrument_that_was_off_at_open", L, "            if (r == Conductor::Result::Gone && set_tries_[i] < kSetTries) {", "            if (false) {"),
    ("a_song_reaches_an_instrument_that_was_off_at_open", C, "    if (!u.here || u.era != era) {\n        return Result::Gone;", "    if (u.era != era) {\n        return Result::Gone;"),
    ("a_song_gives_no_sounds_to_another_instrument_at_that_place", C, "    if (!u || memcmp(u->id, id, sizeof u->id) != 0) {\n        return Result::NoUnit;\n    }\n    if (!u->here || !u->list || u->asking", "    if (!u) {\n        return Result::NoUnit;\n    }\n    if (!u->here || !u->list || u->asking"),
    ("a_song_sets_no_sounds_on_an_instrument_that_left", L, "        if ((tracks >> i & 1) && owner_[i].is == Owner::Is::Ready) {", "        if (tracks >> i & 1) {"),
    ("a_song_forgets_the_sounds_of_a_track_that_went_nowhere", G, "        room_.sets.track[i].count = ready >> i & 1 ? room_.sets.track[i].count : 0;", "        room_.sets.track[i].count = room_.sets.track[i].count;"),
    ("a_hostile_song_sets_nothing_it_should_not", C, "    if (u->kind != kind) {\n        return Result::Refused;", "    if (false) {\n        return Result::Refused;"),
    ("a_hostile_song_sets_nothing_it_should_not", C, "!band::in_song(u.kind, r.number, r.kind) || above < 0", "above < 0"),
    ("a_hostile_song_sets_nothing_it_should_not", C, "above < 0 || above > r.steps) {", "above > r.steps) {"),
    ("a_hostile_song_sets_nothing_it_should_not", C, "above < 0 || above > r.steps) {", "above < 0) {"),
    ("a_hostile_song_sets_nothing_it_should_not", C, "int32_t{v.low} + v.value - r.low", "int32_t{v.value}"),
    ("bars_go_to_another_instrument", L, "? ready(to->valueint, to_id) : kNonsense;", "? nullptr : kNonsense;"),
    ("bars_go_to_another_instrument", L, 'if (!problem && is("moveBars")) {', "if (false) {"),
    ("what_the_radio_refuses_is_not_tried_at_every_turn", C, "        u.skin_tries++;\n        u.skin_at = now + kSkinAgainUs;\n        post(u, MSG_SETTING, encode(v, content()), now);",
     "        if (post(u, MSG_SETTING, encode(v, content()), now)) {\n            u.skin_tries++;\n            u.skin_at = now + kSkinAgainUs;\n        }"),
    ("what_the_radio_refuses_is_not_tried_at_every_turn", C, "use != u.port_told && now >= u.port_at && room(u, now)", "use != u.port_told && room(u, now)"),
    ("a_late_answer_does_not_leave_an_instrument_on_another_skin", C, "            } else if (!u.skin_due && !u.skin_again && (u.abilities & band::CAN_SKIN)) {\n                tell_skin(u, now);\n                u.skin_again = true;\n            }", "            }"),
    ("a_unit_that_always_answers_another_skin_is_not_asked_forever", C, "!u.skin_due && !u.skin_again && (u.abilities", "!u.skin_due && (u.abilities"),
    ("the_skin_of_the_band_goes_to_every_unit_that_takes_it", C, "u.skin_due && (u.abilities & CAN_SKIN) && !u.fresh", "u.skin_due && !u.fresh"),
    ("the_skin_of_the_band_goes_to_every_unit_that_takes_it", C, "    if (u.skin_due && u.skin_tries >= kSkinTries) {", "    if (false) {"),
    ("the_skin_of_the_band_goes_to_every_unit_that_takes_it", C, "            if (v.at[i].value == skin_) {\n                u.skin_due = false;", "            if (false) {\n                u.skin_due = false;"),
    ("the_skin_of_the_band_goes_to_every_unit_that_takes_it", C, "            tell_skin(u, now);           // and so is the skin\n", ""),
    ("the_skin_of_the_band_goes_to_every_unit_that_takes_it", C, "number >= 0 && number <= band::kMostSkin ? number : 0", "number"),
    ("the_skin_of_the_band_goes_to_every_unit_that_takes_it", C, "        u.skin_at = now + kSkinAgainUs;\n        post(", "        u.skin_at = now;\n        post("),
    ("a_real_unit_takes_the_skin_of_the_band", C, "            tell_skin(u, now);\n            pump(u, now);", "            pump(u, now);"),
    ("a_new_unit_waits_until_somebody_adds_it", C, "    band::Welcome later = {};\n", "    band::Welcome later = {};\n    later.place = 1;\n"),
    ("one_that_is_quiet_is_no_longer_found", C, "        f.used = f.used && !quiet;\n", ""),
    ("a_band_has_eight_places", C, "            return Result::Full;", "            return Result::Ok;"),
    ("units_are_known_again_after_a_restart", C, "if (kept.magic != Kept::kMagic) {", "if (false) {"),
    ("a_unit_that_restarts_is_back_at_once", C, "        u->arrivals.restart();\n", ""),
    ("away_and_back", C, "if (u.here && now - u.heard > ms(kUnitGoneMs)) {", "if (false) {"),
    ("one_that_says_bye_is_away_at_once", C, "        if (decode(f.content, f.len, bye)) {",
     "        if (!decode(f.content, f.len, bye)) {"),
    ("one_that_counts_as_away_is_told_when_it_speaks", C, "if (f.type != MSG_BYE && now - u->answered >= kAwayEvery) {", "if (false) {"),
    ("a_forged_goodbye_does_not_last", C, "if (f.type != MSG_BYE && now - u->answered >= kAwayEvery) {", "if (false) {"),
    ("strangers_get_few_answers", C, "        if (may_answer(now)) {", "        if (true) {"),
    ("strangers_get_few_answers", C, "    if (!may_answer(now)) {", "    if (false) {"),
    ("strangers_get_few_answers", C, "left = std::min(left + static_cast<int>(more), most);", "left = 0;"),
    ("strangers_do_not_hide_a_real_unit", C, "(!one.used || one.heard < place->heard)", "!one.used"),
    ("strangers_do_not_hide_a_real_unit", C, "        if (!place || (place->used && (!one.used || one.heard < place->heard))) {\n            place = &one;\n        }\n    }\n",
     "        if (!place && !one.used) {\n            place = &one;\n        }\n    }\n    if (!place) {\n        return;\n    }\n"),
    ("playing_means_that_something_sounds", C, "at && now - at < kPlayingUs", "at"),
    ("playing_means_that_something_sounds", C, "(u.knows_tune && u.tune.phase == band::TUNE_PLAYING)", "false"),
    ("a_change_for_a_unit_that_has_gone_does_not_reach_another", J, "    if (!c.is(place, id)) {", "    if (false) {"),
    ("a_pad_that_was_held_is_let_go_with_the_keyboard", K, "        let_go(slot_[i], out);\n    }\n}", "    }\n}"),
    ("keys_go_first", O, "while (n < count_ && !item_[order_[n]].keys()) {", "while (false) {"),
    ("keys_go_first", O, "            n = 0;\n            while (item_", "            while (item_"),
    ("keys_always_find_room", O, "(keys ? kRoom : kRoom - kForKeys)", "kRoom"),
    ("the_room_is_used_again", O, "        order_[count_] = slot;\n        return true;\n    }\n    int waiting", "        return true;\n    }\n    int waiting"),
    ("a_real_unit_joins_and_plays", C, "    w.place = static_cast<uint8_t>(place_of(u));\n", ""),
    ("a_real_unit_without_settings", C, "    if (u.have + u.skipped >= most) {\n        u.asking = false;", "    if (u.have + u.skipped >= most && most) {\n        u.asking = false;"),
    ("a_real_unit_never_hangs_over_a_bad_radio", C, "    u->keys.add(whole, sizeof whole, now);\n    pump(*u, now);\n", "    if (whole[2]) {\n        u->keys.add(whole, sizeof whole, now);\n    }\n    pump(*u, now);\n"),
    ("a_real_unit_gets_what_was_lost_a_second_time", P, "flying_[back++] = flying_[i];", "back += 0;"),
    ("the_list_of_keys_ends_what_had_no_room", P, "static_cast<uint8_t>(down_[channel][i] & ~midi.keys[i])", "static_cast<uint8_t>(0)"),
    ("the_list_of_keys_ends_what_had_no_room", P, "if (midi.pedal != pedal_) {", "if (false) {"),
    ("a_real_unit_lets_go_300_ms_after_the_last_word", P, "now_us - last_ > int64_t{kKeysGoneMs} * 1000", "false"),
    ("a_real_unit_lets_go_300_ms_after_the_last_word", P, "now_us - last_ > int64_t{kKeysGoneMs} * 1000", "now_us - last_ > 200000"),
    ("a_real_unit_lets_go_300_ms_after_the_last_word", P, "if (holding() && now_us - last_", "if (any_key(down_) && now_us - last_"),
    ("a_real_unit_lets_go_300_ms_after_the_last_word", P, "(holding() && since >=", "(false && since >="),
    ("another_unit_is_chosen_with_keys_and_pedal_down", P, "  rest_ = rest_ || flying_rest_;\n", ""),
    ("another_unit_is_chosen_with_keys_and_pedal_down", C, "end_there(was, notes, count, rest, !devices_of(was) && !hands_.holds(static_cast<uint8_t>(was)), now);", "end_there(was, notes, count, rest, false, now);"),
    ("a_knob_belongs_to_its_unit_and_not_to_the_place", C, "    Unit *const u = find(unit);\n    Row *const r", "    Unit *const u = at(1);\n    (void)unit;\n    Row *const r"),
    ("a_knob_belongs_to_its_unit_and_not_to_the_place", C, "const int place = u ? place_of(*u) : 0;", "const int place = u ? place_of(*u) : 1;"),
    ("a_change_for_a_unit_that_has_gone_does_not_reach_another", J, "!c.knows(k.unit)", "false"),
    ("a_pad_that_loses_its_knob_lets_go", K, "    let_go(slot_[i], out);\n    drop(i);", "    (void)out;\n    drop(i);"),
    ("a_pad_that_loses_its_knob_lets_go", K, "        let_go(slot_[i], out);\n    }\n    slot_[i] = Slot();", "    }\n    slot_[i] = Slot();"),
    ("a_pad_that_loses_its_knob_lets_go", K, "fit.mode != Mode::Hold || ", "fit.mode == Mode::Hold || "),
    ("a_pad_that_loses_its_knob_lets_go", K, "            let_go(slot_[i], out);  // the new one", "            // the new one"),
    ("removing_the_knob_of_a_held_pad_puts_its_setting_back", K, "    let_go(slot_[i], out);\n    drop(i);", "    (void)out;\n    drop(i);"),
    ("the_main_board_restarts_while_a_real_unit_holds_a_key", C, "    here_.run = run;\n", "    here_.run = 1;\n"),
    ("a_real_unit_restarts_and_plays_on", C, "    u.ping_at = now;\n    welcome(u, now);\n", "    u.ping_at = now;\n"),
    ("a_real_unit_out_of_reach_for_a_moment_comes_back", C, "        arrives(*u, now);\n        return;\n    }\n    found(h, false, now);",
     "        return;\n    }\n    found(h, false, now);"),
    ("a_stranger_with_our_number_is_told_so", C, "size_t size = encode(Bye{BYE_UNKNOWN}, content())", "size_t size = encode(Bye{BYE_LEAVING}, content())"),
    ("forgetting_a_unit_tells_it", C, "band::encode(band::Bye{band::BYE_REMOVED}, content());", "band::encode(band::Bye{band::BYE_UNKNOWN}, content());"),
    ("a_band_next_door_is_left_alone", C, "    if (f.band != band_) {", "    if (false) {"),
    ("a_key_goes_out_at_once", C, "    u->keys.add(whole, sizeof whole, now);\n    pump(*u, now);", "    u->keys.add(whole, sizeof whole, now);"),
    ("a_key_goes_out_at_once", C, " && (p.played & ~band::PLAYED_RADIO)", ""),
    ("choosing_another_lets_go_of_everything", C, "end_there(was, notes, count, rest, !devices_of(was) && !hands_.holds(static_cast<uint8_t>(was)), now);", "end_there(was, notes, count, rest, false, now);"),
    ("choosing_another_lets_go_of_everything", C, "            ends(n);\n        }\n        return;\n    }\n    if (used) {", "            ends(n);\n        }\n    }\n    if (used) {"),
    ("next_skips_those_who_are_away", C, "if (unit_[n].used && unit_[n].here) {", "if (unit_[n].used) {"),
    ("a_key_that_became_a_knob_still_ends", C, "if (hands_.end(static_cast<uint8_t>(d), channel, d1, n)) {", "if (!used && hands_.end(static_cast<uint8_t>(d), channel, d1, n)) {"),
    ("an_unplugged_keyboard_holds_nothing", C, "        end_there(place, notes[place - 1], count[place - 1], rest, alone, now);\n", "        (void)alone;\n"),
    ("everything_off_reaches_everybody", C, "            u.keys.add(off, sizeof off, now);", "            (void)off;"),
    ("a_page_that_comes_late_is_not_taken_twice", C, "page.first != u.have", "false"),
    ("the_list_of_settings_comes_in_pages", C, "(u.asks % kMostAsks ? kAskUs : kRestUs)", "1000000000"),
    ("a_list_that_never_ends_is_cut_off", C, "std::min<int>(u.total, kMostRows);", "std::min<int>(u.total, 200);"),
    ("a_list_that_never_ends_is_cut_off", C, "std::min<int>(u.total, kMostRows);", "u.total;"),
    ("the_list_of_the_sid_unit_fits", "conductor.h", "kMostRows = 512;", "kMostRows = 256;"),
    ("the_list_of_the_sid_unit_fits", C, "            soil(u, last);\n", ""),
    ("the_page_sets_a_value", C, "value < 0 || value > r->steps", "value < 0"),
    ("a_lost_value_is_sent_again", C, "                r.dirty = true;\n", ""),
    ("a_press_counts_once_and_never_late", C, "r.presses += now - u.pressed_at < kPressUs;", "r.presses += 1;"),
    ("what_the_unit_changes_is_shown", C, "    r.changed_at = now;\n    u.changed_at = now;", "    u.changed_at = now;"),
    ("a_whole_other_sound_makes_the_page_ask_again", C, "if (recent > kMostChanged) {", "if (false) {"),
    ("a_knob_is_not_dropped_by_the_answers_to_itself", C, "if (now < r->held_until) {", "if (false) {"),
    ("a_knob_for_one_unit_works_while_another_plays", C, "    if (used) {\n        return;\n    }\n    if (kind == 0x90) {", "    if (kind == 0x90) {"),
    ("a_tune_starts_pauses_and_stops", C, "phase == band::TUNE_PAUSED ? band::TUNE_RESUME", "false ? band::TUNE_RESUME"),
    ("an_order_for_a_tune_is_sent_until_it_arrives", C, "u.order = u.order && !arrived;", "u.order = false;"),
    ("an_order_for_a_tune_is_sent_until_it_arrives", C, "if (u.order && now > u.order_until) {", "if (false) {"),
    ("all_units_hear_the_same_beat", T, "b.number = running_ ? beat(now, start) : 0;", "b.number = running_ ? beat(now, start) + 1 : 0;"),
    ("who_plays_is_shown_for_a_moment", C, "now - u.played_at[k] < 1000000", "true"),
    ("a_lost_controller_is_sent_again", C, "        u.keys.sent(arrived);", "        u.keys.sent(true);"),
    ("nothing_hangs_after_playing_over_a_bad_radio", C, "                r.dirty = true;\n", ""),
    ("a_radio_that_never_confirms_does_not_block", C, "now - u.flight_at > kFlightUs", "false"),
    ("a_unit_may_not_speak_for_another", C, "|| memcmp(h.id, from, sizeof h.id) != 0", ""),
    ("half_a_message_counts_as_bad", C, "    bad_ += !good;\n", ""),
    ("nonsense_from_the_radio_does_no_harm", C, "    bad_ += !good;\n", ""),
    ("the_page_hears_all_about_a_unit", J, "band::PLAYED_RADIO, \"here\"", "band::PLAYED_PAGE, \"here\""),
    ("the_page_hears_all_about_a_unit", J, "voice[0].known && voice[1].known && voice[2].known", "voice[0].known"),
    ("an_address_elsewhere_is_not_a_link", J, "return hotspot && mask && (ip & mask) == (hotspot & mask) && ip != hotspot && host != 0 && host != ~mask;", "return ip;"),
    ("names_from_outside_cannot_break_the_text", J, "clean_utf8(called, band::kNameSize - 1)).str(\"mark\"",
     "std::string(called)).str(\"mark\""),
    ("names_from_outside_cannot_break_the_text", J, "const std::string name = clean_utf8(r.name, sizeof r.name - 1);",
     "const std::string name = r.name;"),
    ("the_page_runs_the_band", J, "        c.step(n, now);\n", ""),
    ("nonsense_from_the_page_is_refused", J, " || v->valuedouble != v->valueint", ""),
    ("the_page_runs_the_band", J, "    if (strlen(s) != 12) {", "    if (false) {"),
    ("nonsense_from_the_page_is_refused", J, "whole(body, \"index\", 0, list.count() - 1, index)",
     "whole(body, \"index\", -1, 99, index)"),
    ("a_knob_is_learned_changed_and_removed", J, "serial->valuedouble != book.serial", "false"),
    ("a_knob_is_learned_changed_and_removed", J, "        learned = k.learned();\n", ""),
    ("learning_ends_with_the_page_that_asked", J, "(page != kNobody && learner != kNobody && page != learner)", "false"),
    ("learning_ends_with_the_page_that_asked", J, "page == kNobody || book.learner == kNobody || page == book.learner", "true"),
    ("learning_ends_with_the_page_that_asked", J, "k.learning() && now > learn_until", "false"),
    ("the_page_and_the_clock", J, "    c.clock_kept();\n", ""),
    ("the_page_and_the_clock", J, "v.beat_us / 1000", "v.beat_us"),
    ("what_a_knob_can_do", J, "press ? 0 : tempo ? knobs::kFastest : knobs::kFull", "knobs::kFull"),
    ("eight_keyboards_have_a_place", S, "at = used_[i] < used_[at] ? i : at;", "at = 0;"),
    ("eight_keyboards_have_a_place", S, "if (id && id_[i] == id) {", "if (id_[i] == id) {"),
    ("only_what_is_new_calls_the_page", C, "    u.changed_at = now;\n    news_++;\n}\n\n// What the unit told while", "    u.changed_at = now;\n}\n\n// What the unit told while"),
    ("only_what_is_new_calls_the_page", C, "void Conductor::leaves(Unit &u)\n{\n    news_++;", "void Conductor::leaves(Unit &u)\n{"),
    ("beats_come_at_their_time", T, "start = at_ + n * 6000000000LL / tempo_;", "start = at_ + n * (6000000000LL / tempo_);"),
    ("another_tempo_does_not_jump", T, "now - (now - start) * tempo_ / tempo", "start"),
    ("another_tempo_before_the_first_beat_keeps_it", T, "now >= start ? now - (now - start) * tempo_ / tempo : start",
     "now - (now - start) * tempo_ / tempo"),
    ("taps_make_a_tempo", T, "if (taps_ && now - tap_[taps_ - 1] > kTapGap) {", "if (false) {"),
    ("taps_make_a_tempo", T, "std::copy(tap_ + 1, tap_ + kTaps, tap_);", ""),
    ("limits", T, "if (running_ || beats < 1", "if (beats < 1"),
    ("a_beat_is_told_often_enough", T, "again_ = kAgain + 1;", "again_ = 0;"),
    ("the_message_is_on_the_shared_clock", T, "static_cast<uint64_t>(start + shared)", "static_cast<uint64_t>(start + shared * 0)"),
    ("what_is_not_in_the_list_passes", K, "(k.channel == 0 || k.channel == channel)", "true"),
    ("a_button_acts_when_it_goes_down", K, "const bool pressed = down && changed;", "const bool pressed = down;"),
    ("a_knob_for_the_tempo", K, "bool jump = false;", "bool jump = true;"),
    ("a_knob_picks_the_value_up", K, "jump = s.kind == band::SETTING_LEVEL;", "jump = true;"),
    ("ranges_backwards_and_jumps", K, "    m.flags = k.flags;\n", ""),
    ("a_pad_switches_back_and_forth", K, "k.mode == Mode::Hold ? !changed : !pressed", "!pressed"),
    ("a_setting_can_be_a_press_or_a_wheel", K, "if (s.kind == band::SETTING_PRESS) {", "if (false) {"),
    ("a_setting_can_be_a_press_or_a_wheel", K, "jump = s.kind == band::SETTING_LEVEL;", ""),
    ("a_unit_that_is_away_is_left_alone", K, "if (!out.about(k.unit, k.setting, s)) {", "if (!out.about(k.unit, k.setting, s) && false) {"),
    ("a_knob_for_the_tempo", K, "k.target == Target::Tempo ? 60 : 0", "k.target == Target::Tempo ? 90 : 0"),
    ("learning_takes_the_next_thing", K, "if (candidate_ != number || candidate_channel_ != channel) {", "if (false) {"),
    ("learning_takes_the_next_thing", K, "run(slot, pos, out, true);", "(void)slot;"),
    ("learning_leaves_all_notes_off_alone", K, "} else if (number >= 120) {", "} else if (false) {"),
    ("an_instrument_without_a_list_is_told_apart_from_a_silent_one", "errand.cpp", "a.missing = p->status_code == 404;", ""),
    ("an_instrument_without_a_list_is_told_apart_from_a_silent_one", "errand.cpp", "p->status_code == 404;", "true;"),
    ("an_instrument_without_a_list_is_told_apart_from_a_silent_one", "errand.cpp", "(a.missing ? missing : failed)", "failed"),
    ("half_a_list_does_not_pass_for_all_of_it", "errand.cpp", "    if (!whole) {", "    if (false) {"),
    ("an_errand_brings_the_list", "errand.cpp", "    a.begun = true;\n", ""),
    ("one_knob_can_move_several_things", K, "    if (of_source >= kMaxPerSource) {\n        return Added::TooMany;\n    }\n    if (stays",
     "    if (stays"),
    ("there_is_room_for_64", K, "if (stays >= kMaxKnobs) {", "if (count_ >= kMaxKnobs) {"),
    ("stored_nonsense_is_put_right_or_left_out", K, "|| k.low >= k.high", ""),
    ("a_tune_is_chosen_by_its_number", C, "        t.id = id;\n", ""),
    ("a_tune_is_chosen_by_its_number", C, "id == 0 || song < 0 || song > UINT8_MAX", "song < 0 || song > UINT8_MAX"),
    ("a_tune_is_chosen_by_its_number", C, "id == 0 || song < 0 || song > UINT8_MAX", "id == 0"),
    ("a_tune_is_chosen_by_its_number", C, "u->abilities & band::CAN_TUNES ? Result::Ok : Result::Refused", "Result::Ok"),
    ("only_a_unit_on_the_hotspot_is_asked_for_its_tunes", J, " && ip != hotspot && host != 0 && host != ~mask", ""),
    ("only_a_unit_on_the_hotspot_is_asked_for_its_tunes", J, "(ip & mask) == (hotspot & mask) &&", "ip &&"),
    ("only_a_unit_on_the_hotspot_is_asked_for_its_tunes", J, "    return on_hotspot(ip, hotspot, mask) ? ip : 0;", "    return ip;"),
    ("only_a_unit_on_the_hotspot_is_asked_for_its_tunes", J, "!id_from(id, who) || !c.is(place, who)", "!id_from(id, who)"),
    ("only_a_unit_on_the_hotspot_is_asked_for_its_tunes", "conductor.h", "in_band(place) && unit_[place - 1].here ? unit_[place - 1].ip : 0", "in_band(place) ? unit_[place - 1].ip : 0"),
    # Free units, see docs/band-protocol.md
    ("a_free_unit_is_added_with_one_press", C, "            u.free_at = now;\n            invite(u, now);\n", "            arrives(u, now);\n"),
    ("a_free_unit_is_added_with_one_press", C, "return u.used && (u.here || u.come_until); });", "return u.used && u.here; });"),
    ("a_free_unit_is_added_with_one_press", C, "        u.used = u.always = true;", "        u.used = true;"),
    ("the_only_one_in_the_band_is_played", C, "    choose_the_only_one(now);\n", ""),
    ("the_only_one_in_the_band_is_played", C, "            if (only) {\n                return;\n            }\n", ""),
    ("a_free_unit_that_is_switched_off_is_no_longer_shown", C, "(f.free ? kFreeUs : ms(kUnitGoneMs))", "ms(kUnitGoneMs)"),
    ("a_free_unit_that_is_switched_off_is_no_longer_shown", C, "        news_ += f.used && quiet;\n", ""),
    ("free_units_are_called_now_and_then_and_at_once", C, "    if (!calls_) {  // else it goes on already", "    {"),
    ("free_units_are_called_now_and_then_and_at_once", C, "        calls_ = kMostCalls;\n", ""),
    ("an_invitation_that_gets_lost_is_sent_again", C, "u.invited = u.invited || arrived;", "u.invited = true;"),
    ("an_invitation_that_gets_lost_is_sent_again", C, "        u.invite_at = now + u.invite_gap;\n", ""),
    ("a_confirmation_that_gets_lost_does_no_harm", C, "    u.come_until = u.free_at = u.asks_at = u.invite_at = 0;\n", ""),
    ("a_unit_that_restarts_on_its_way_is_invited_again", C, "            u->invited = false;\n", ""),
    ("a_unit_that_restarts_on_its_way_is_invited_again", C, "            u->invite_until = u->come_until;\n", ""),
    ("one_that_does_not_come_is_said_and_can_be_tried_again", C, "        u.late = true;\n", ""),
    ("one_that_does_not_come_is_said_and_can_be_tried_again", C, "!u->out && u->been && u->always &&", "!u->out && u->always &&"),
    ("one_of_ours_that_gave_up_waiting_comes_back_by_itself", C, "        invite(*u, now);  // it had", "        // it had"),
    ("one_of_ours_that_gave_up_waiting_comes_back_by_itself", C, "        u.invite_at = now + kInviteRest;\n", ""),
    ("one_that_was_set_to_solo_by_hand_stays_so", C, "(!u->always || !h.place)", "!u->always"),
    ("one_that_another_band_has_taken_is_left_there", C, "        u->out = u->elsewhere = true;", "        u->out = true;"),
    ("one_that_another_band_has_taken_is_left_there", C, "    } else if (u->elsewhere || (", "    } else if (false || ("),
    ("one_that_another_band_has_taken_is_left_there", C, "    if (!u->elsewhere) {\n        // It is told", "    if (true) {\n        // It is told"),
    ("one_that_is_not_always_connected_stays_until_a_restart", C, "|| u.elsewhere || !u.always;", "|| u.elsewhere;"),
    ("one_that_is_not_always_connected_stays_until_a_restart", C, "u.tell_welcome = u.tell_welcome || !arrived;", "u.tell_welcome = false;"),
    ("one_that_is_not_always_connected_stays_until_a_restart", C, "    if (u && ghost(*u) && h.place && !(u->always && f.band == band_)) {", "    if (false) {"),
    ("one_that_is_not_always_connected_stays_until_a_restart", C, "    w.flags = u.always ? 0 : band::JOIN_FOR_NOW;\n", ""),
    ("a_removed_unit_hears_of_it_whenever_it_comes", C, "            memcpy(more.removed[i], removed_[i].id, sizeof more.removed[i]);\n", ""),
    ("a_removed_unit_hears_of_it_whenever_it_comes", C, "        r->used = false;  // so it knows\n", ""),
    ("a_unit_is_removed_while_it_plays", C, "if (r.used && now < r.tell_until && now >= r.tell_at) {", "if (false) {"),
    ("the_list_of_removed_units_is_short", C, "one.tell_until < r->tell_until", "one.tell_until > r->tell_until"),
    ("somebody_speaks_for_a_unit_that_plays", C, "        if (now - u->heard < kReallyFree) {\n            return;", "        if (false) {\n            return;"),
    ("each_gets_a_name_by_its_kind", C, "            memcpy(more.unit[i].called, u.called, sizeof u.called);\n", ""),
    ("each_gets_a_name_by_its_kind", C, "        if (u.used && !u.called[0]) {", "        if (false) {"),
    ("one_that_is_not_in_the_band_gives_its_place_when_it_is_full", C, "!(off && unit_[i].free_at)", "true"),
    ("two_of_a_kind_are_told_apart", J, "std::all_of(name + n - 4, name + n, hex)", "true"),
    ("the_page_adds_names_and_removes", J, "cJSON_IsBool(on)", "on"),
    ("the_page_adds_names_and_removes", J, "cJSON_IsString(cJSON_GetObjectItemCaseSensitive(body, \"name\"))", "true"),
    ("the_page_adds_names_and_removes", J, "clean_utf8(text(body, \"name\"), band::kNameSize - 1)", "std::string(text(body, \"name\"))"),
    ("the_whole_keyboard_goes_through_to_a_real_unit", C, "if (d < 0 || d >= kDevices || status < 0x80 || status >= 0xf0) {", "if (d < 0 || d >= kDevices || status < 0x80 || status >= 0xe0) {"),
    ("an_older_unit_that_was_removed_can_come_back", C, "if (h.place && !(before && now >= r->tell_until)) {", "if (h.place) {"),
    ("an_older_unit_that_is_not_always_connected_can_come_back", C, "        if (before) {  // that would", "        if (false) {  // that would"),
    ("an_older_unit_that_is_not_always_connected_can_come_back", C, "            if (before) {\n", "            if (false) {\n"),
    ("an_older_unit_that_is_not_always_connected_can_come_back", C, "        u.asks_at = 0;\n        news_++;\n", "        news_ += 0;\n"),
    ("going_back_to_older_firmware_keeps_the_band", C, "            out.unit[i].used = !ghost(u);\n", "            out.unit[i].used = true;\n"),
    ("going_back_to_older_firmware_keeps_the_band", C, "both && memcmp(more.unit[i].id, k.id, sizeof k.id) == 0 ?", "both ?"),
    ("going_back_to_older_firmware_keeps_the_band", C, "m->as & ~kOut : m->as;", "m->as : m->as;"),
    ("knobs_of_older_firmware_are_taken_over", K, "memcpy(k.unit, id[b.place - 1], sizeof k.unit);", "memcpy(k.unit, id[0], sizeof k.unit);"),
    ("knobs_of_older_firmware_are_taken_over", K, "        if (clean(k)) {  // not if", "        if (clean(k), true) {  // not if"),
    ("somebody_says_that_a_unit_that_is_off_is_free", C, " && !(u->always && f.band == band_)) {", ") {"),
    ("somebody_says_that_a_unit_that_is_off_is_free", C, "ghost(*u) && !u->always ? BYE_REMOVED", "ghost(*u) ? BYE_REMOVED"),
    ("made_up_free_ones_do_not_hide_a_real_one", C, "        if (!new_.take(now, kMostNew, kNewEvery)) {", "        if (false) {"),
    ("invitations_wait_for_the_keys", C, "if (u.invite_gap > kInviteFirst && keys_held()) {", "if (false) {"),
    ("an_invitation_that_gets_lost_is_sent_again", C, "std::min(u.invite_gap * 2, kInviteMost)", "u.invite_gap"),
    ("names_of_targets", K, "t = static_cast<Target>(i);", "t = Target::Unit;"),
    ("an_instrument_that_drops_out_gets_everything_back", C, "            if (played(u)) {\n                give(u, now, now);\n                u.given = true;\n                u.given_before = now;\n            }\n", ""),
    ("an_instrument_that_drops_out_gets_everything_back", C, "    if (!u->here) {\n        return false;  // one that is away", "    if (!u->here) {\n        hands_.empty();\n        return false;  // one that is away"),
    ("an_instrument_that_drops_out_gets_everything_back", H, "                out = n;\n                remove(i);\n                return true;", "                out = n;\n                return true;"),
    ("an_instrument_that_drops_out_gets_everything_back", H, "            if (c.pedal) {", "            if (false) {"),
    ("an_instrument_that_drops_out_gets_everything_back", H, "if (c.bend[ch] != kMiddle) {\n                    add(", "if (false) {\n                    add("),
    ("an_instrument_that_drops_out_gets_everything_back", H, "if (c.wheel[ch]) {\n                    add(", "if (false) {\n                    add("),
    ("an_instrument_that_drops_out_gets_everything_back", C, "    if (silent >= kDropUs) {\n        u.drops++;", "    if (silent >= kDropUs) {\n        u.drops += 2;"),
    ("an_instrument_that_drops_out_gets_everything_back", C, "        u.longest = std::max(u.longest, silent);\n", ""),
    ("an_instrument_that_drops_out_gets_everything_back", C, "if (silent < ms(band::kUnitGoneMs)) {  // longer", "if (true) {  // longer"),
    ("a_drop_that_lasts_is_counted_too", C, "gone && silent < ms(band::kUnitGoneMs) ? silent : 0", "gone ? silent : 0"),
    ("a_restart_that_nobody_saw_gets_the_keys_back", C, " || ahead > kContinues", ""),
    ("a_restart_that_nobody_saw_gets_the_keys_back", C, "if (!u.fresh && room(u, now) && !flies(u, MSG_MIDI)", "if (room(u, now) && !flies(u, MSG_MIDI)"),
    ("a_restart_that_nobody_saw_gets_the_keys_back", C, "        if (arrived && u.fresh) {", "        if (u.fresh) {"),
    ("saying_hello_again_does_not_strike_the_keys_again", C, " || ahead > kContinues", " || true"),
    ("saying_hello_again_does_not_strike_the_keys_again", C, " || ahead > kContinues", " || ahead == 0 || ahead > kContinues"),
    ("what_is_given_back_is_not_lost_again", C, "if (u.given) {  // KeySender", "if (false) {  // KeySender"),
    ("a_setup_that_does_not_fit_is_refused", "devices.h", "(p == 0 || part.low > s.part[p - 1].high)", "true"),
    ("a_setup_that_does_not_fit_is_refused", "devices.h", "ok = !same(part.target[before], target);", "ok = true;"),
    ("a_setup_that_does_not_fit_is_refused", "devices.h", "none == (target.chosen == 1)", "true"),
    ("a_setup_that_does_not_fit_is_refused", "devices.h", "ok = s.parts >= 1 && s.parts <= kParts;", "ok = s.parts <= kParts;"),
    ("a_setup_that_does_not_fit_is_refused", "devices.h", "part.count <= kTargets &&", ""),
    ("a_setup_that_does_not_fit_is_refused", "devices.h", "part.target[t] = {};", ";"),
    ("a_setup_that_does_not_fit_is_refused", C, "if (d < 0 || d >= kDevices || !devices::clean(clean)) {", "if (!devices::clean(clean)) {"),
    ("a_transpose_out_of_midi_plays_nothing", "devices.h", "return n >= 0 && n <= 127 ? n : -1;", "return n & 127;"),
    ("a_split_keyboard_plays_two_instruments", C, "const int key = devices::moved(note, target);\n        if (place && place == home_of(d)) {", "const int key = note;\n        if (place && place == home_of(d)) {"),
    ("a_split_keyboard_plays_two_instruments", "devices.h", "if (note >= s.part[p].low && note <= s.part[p].high) {", "if (note >= s.part[p].low) {"),
    ("a_layered_key_plays_both_and_ends_on_both", C, "for (int t = 0; t < n.count; t++) {\n            const uint8_t start[3]", "for (int t = 0; t < 1; t++) {\n            const uint8_t start[3]"),
    ("a_note_ends_when_the_last_device_lets_go_of_it", C, "if (!hands_.sounds(n.to[t].place, n.channel, n.to[t].note)) {\n                const uint8_t end[3]", "if (true) {\n                const uint8_t end[3]"),
    ("a_device_that_goes_leaves_the_keys_of_the_others", C, "const bool alone = (devices_of(place) & ~(1u << d)) == 0 && !hands_.holds(static_cast<uint8_t>(place));", "const bool alone = true;"),
    ("a_device_that_goes_leaves_the_keys_of_the_others", C, "        if (alone || (rest.msg[i][0] & 0xf0) == 0xb0) {", "        if (alone) {"),
    ("knobs_of_a_second_device_go_only_where_it_is_the_first", C, "(played || (devices_of(place) & ((1u << d) - 1)) == 0)", "true"),
    ("knobs_of_a_second_device_go_only_where_it_is_the_first", C, "(played || (devices_of(place) & ((1u << d) - 1)) == 0)", "played"),
    ("a_drop_gives_back_to_every_instrument_of_a_layer", N, "return devices_of(place) || hands_.holds(static_cast<uint8_t>(place)) || u.loop.any();", "return place == chosen_ || u.loop.any();"),
    ("a_drop_gives_back_to_every_instrument_of_a_layer", H, "if (note_[i].to[t].place == place) {\n                    add(", "if (true) {\n                    add("),
    ("choosing_another_leaves_what_another_device_plays_there", C, "end_there(was, notes, count, rest, !devices_of(was) && !hands_.holds(static_cast<uint8_t>(was)), now);", "end_there(was, notes, count, rest, true, now);"),
    ("choosing_another_leaves_what_another_device_plays_there", H, "if (n.to[t].place != place || (chosen_only && !n.to[t].chosen)) {", "if (n.to[t].place != place) {"),
    ("choosing_another_leaves_what_another_device_plays_there", C, "hands_.forget(static_cast<uint8_t>(was), true, [&](uint8_t channel, uint8_t note) {", "hands_.forget(static_cast<uint8_t>(0), true, [&](uint8_t channel, uint8_t note) {"),
    ("more_keys_than_anybody_holds_hang_nowhere", C, "            ends(dropped);  // more keys", "            (void)dropped;  // more keys"),
    ("a_second_device_plays_its_own_instrument", C, "const int place = target.chosen ? (in_band(chosen_) ? chosen_ : 0) : place_by_id(target.id);\n        const int key = devices::moved(note, target);\n        if (place && place == home_of(d)) {", "const int place = in_band(chosen_) ? chosen_ : 0;\n        const int key = devices::moved(note, target);\n        if (place && place == home_of(d)) {"),
    ("a_midi_bridge_is_called_by_its_gear", C, ": gear                         ? u.name\n", ""),
    ("a_midi_bridge_is_called_by_its_gear", C, ": u.kind == band::UNIT_GEAR    ? \"MIDI bridge\"\n", ""),
    ("all_notes_off_is_not_taken_back_after_a_drop", H, "} else if (kind == 0xb0 && (msg[1] == 120 || msg[1] == 123)) {\n            // All sound off and all notes off end the keys of that channel, as in KeyReceiver\n            for (int i = count_ - 1; i >= 0; i--) {\n                if (note_[i].device", "} else if (false) {\n            // All sound off and all notes off end the keys of that channel, as in KeyReceiver\n            for (int i = count_ - 1; i >= 0; i--) {\n                if (note_[i].device"),
    ("all_notes_off_is_not_taken_back_after_a_drop", H, "(msg[1] == 120 || msg[1] == 123)) {\n            // All sound off and all notes off end the keys of that channel, as in KeyReceiver\n            for (int i = count_ - 1; i >= 0; i--) {\n                if (note_[i].device", "msg[1] == 120) {\n            // All sound off and all notes off end the keys of that channel, as in KeyReceiver\n            for (int i = count_ - 1; i >= 0; i--) {\n                if (note_[i].device"),
    ("all_notes_off_is_not_taken_back_after_a_drop", H, "(msg[1] == 120 || msg[1] == 123)) {\n            // All sound off and all notes off end the keys of that channel, as in KeyReceiver\n            for (int i = count_ - 1; i >= 0; i--) {\n                if (note_[i].device", "msg[1] == 123) {\n            // All sound off and all notes off end the keys of that channel, as in KeyReceiver\n            for (int i = count_ - 1; i >= 0; i--) {\n                if (note_[i].device"),
    ("a_key_pressed_as_a_drop_ends_is_struck_once", H, "            if (note_[i].at > before) {\n                continue;\n            }\n", ""),
    ("a_key_pressed_as_a_drop_ends_is_struck_once", C, "std::max(u.keys_at - kLateUs - 1, u.failed_at)", "std::max(u.keys_at, u.failed_at)"),
    ("a_key_pressed_as_a_drop_ends_is_struck_once", C, "std::max(u.keys_at - kLateUs - 1, u.failed_at)", "std::max(u.keys_at - kLateUs, u.failed_at)"),
    ("a_key_pressed_as_a_drop_ends_is_struck_once", C, "std::max(u.keys_at - kLateUs - 1, u.failed_at)", "u.keys_at - kLateUs - 1"),
    ("a_key_pressed_as_a_drop_ends_is_struck_once", C, "            u.failed_at = u.keys_at;\n", ""),
    ("a_key_pressed_as_a_drop_ends_is_struck_once", C, "give(u, now, u.given_before);\n            }", "give(u, now, u.keys_at);\n            }"),
    ("what_waits_can_be_given_up", O, "        count_ = 0;\n", ""),
    ("what_waits_while_the_radio_cannot_start_ends_right", O, "    out.clear();\n    band.radio_lost(now);", "    band.radio_lost(now);"),
    ("what_waits_while_the_radio_cannot_start_ends_right", O, "    out.clear();\n    band.radio_lost(now);", "    out.clear();"),
    ("what_waits_while_the_radio_cannot_start_ends_right", C, "        if (u.used) {  // as when the radio forgets to tell, in tick()", "        if (false) {"),
    ("what_waits_while_the_radio_cannot_start_ends_right", C, "            lose_flights(u, now);\n        }\n        u.flights = u.dead = 0;", "        }\n        u.flights = u.dead = 0;"),
    ("a_radio_that_stops_after_a_late_word_owes_nothing", C, "        u.flights = u.dead = 0;  // a radio that stops tells nothing more\n", ""),
    ("a_late_word_from_the_radio_is_not_taken_for_another_message", C, "    const int waiting = std::min(radio_.forget(u.id), u.flights - u.dead);", "    const int waiting = 0;"),
    ("a_late_word_from_the_radio_is_not_taken_for_another_message", C, "    u.flights = u.dead = keep;", "    u.flights = u.dead = 0;"),
    ("a_late_word_from_the_radio_is_not_taken_for_another_message", C, "    if (k < u->dead) {\n        drop_oldest(*u, k + 1);", "    if (false) {\n        drop_oldest(*u, k + 1);"),
    ("a_late_word_from_the_radio_is_not_taken_for_another_message", O, "        count_ = kept;\n        return gone;", "        count_ = kept + gone;\n        return gone;"),
    ("a_word_that_never_comes_costs_one_message", C, "    while (u->flights > 1 && u->flight_number[0] != number) {", "    while (false) {"),
    ("words_that_never_come_for_a_while", C, "    return std::find(u.flight + u.dead, u.flight + u.flights, type)", "    return std::find(u.flight, u.flight + u.flights, type)"),
    ("words_that_never_come_for_a_while", N, "        const int live = u.flights - u.dead;", "        const int live = u.flights;"),
    ("words_that_never_come_for_a_while", C, "    drop_oldest(u, u.dead - kFlights);  // the oldest", "    (void)0;  // the oldest"),
    ("a_late_word_from_the_radio_is_not_taken_for_another_message", C, "    if (u.flights == u.dead) {\n        u.flight_at = now;", "    if (u.flights == 0) {\n        u.flight_at = now;"),
    ("one_that_is_removed_hears_it_at_once", C, "    leaves(*u);  // first, as that drops what waits for it\n", ""),
    ("what_waits_for_one_that_goes_away_is_dropped", C, "    give_up(u, false, now_);\n    u.failures = 0;", "    u.failures = 0;"),
    ("a_key_pressed_again_after_a_change_ends_where_it_began", C, "        if (old.count || old.own_place) {", "        if (false) {"),
    ("pressure_on_a_key_is_moved_with_the_key", C, "    if (kind == 0xa0) {", "    if (false) {"),
    ("pressure_on_a_key_is_moved_with_the_key", C, "            const uint8_t pressure[3] = {status, n.to[t].note, d2};", "            const uint8_t pressure[3] = {status, d1, d2};"),
    ("the_chosen_one_and_the_same_one_fixed_are_one_note", C, "                out[i].chosen = out[i].chosen && target.chosen == 1;\n", ""),
    ("an_instrument_can_be_layered_with_itself", "devices.h", " && a.transpose == b.transpose;", ";"),
    ("an_unplugged_keyboard_holds_nothing", C, "    if (d != 0 && !device_[d].plugged) {\n        return 0;", "    if (false) {\n        return 0;"),
    ("a_device_told_unplugged_first_lets_go_too", C, "        let_go(d, now);  // what the one before held", "        (void)0;  // what the one before held"),
    ("a_device_told_unplugged_first_lets_go_too", C, "    if (d != 0 && !device_[d].plugged) {\n        return;  // late from one that is gone", "    if (false) {\n        return;  // late from one that is gone"),
    ("keys_from_a_unit_never_come_back_to_it", C, "        if (place && place == home_of(d)) {\n            continue;", "        if (false) {\n            continue;"),
    ("keys_from_a_unit_never_come_back_to_it", C, "    return home ? places & ~(1u << (home - 1)) : places;", "    return places;"),
    ("what_is_plugged_into_a_unit_is_a_device_of_the_band", C, "return free_device() ? band::PORT_COPY : band::PORT_KEEP;", "return band::PORT_KEEP;"),
    ("what_is_plugged_into_a_unit_is_a_device_of_the_band", C, "            if (target.chosen ? chosen_ == place : memcmp(target.id, u.id, 6) == 0) {", "            if (false) {"),
    ("what_is_plugged_into_a_unit_is_a_device_of_the_band", C, "            plays_[d].part[0].target[0].chosen = 0;\n", ""),
    ("what_is_plugged_into_a_unit_is_a_device_of_the_band", C, "    case MSG_MIDI: {\n        Midi m;\n        good = decode(f.content, f.len, m);\n        if (good) {", "    case MSG_MIDI: {\n        Midi m;\n        good = decode(f.content, f.len, m);\n        if (false) {"),
    ("a_unit_without_a_port_is_not_told_about_it", C, "    if (can && !u.fresh && use != u.port_told", "    if (!u.fresh && use != u.port_told"),
    ("a_unit_that_restarts_is_asked_for_its_port_again", C, "            u.port_told = kPortUnknown;  // it is told again after each WELCOME\n", ""),
    ("the_device_of_a_unit_that_leaves_lets_go", C, "    unplug_port(u, now_);\n    u.port_told = kPortUnknown;", "    u.port_told = kPortUnknown;"),
    ("a_key_at_the_end_of_a_drop_whose_message_is_doubted_is_struck_twice_at_most", C, "            u.given = false;\n            missed_some(u, now);", "            u.given = false;\n            give(u, now, u.keys_at);\n            missed_some(u, now);"),
    ("a_key_at_the_end_of_a_drop_whose_message_is_doubted_is_struck_twice_at_most", C, "        give(u, now, u.given_before);\n        u.given = true;\n    }", "        give(u, now, u.given_before);\n        u.given = true;\n    }\n    give(u, now, u.failed_at);"),
    ("a_key_after_a_rest_is_struck_once", C, "        u->sure_at = now;  // until here there was nothing it could have lost\n", ""),
    ("a_bad_radio_does_not_strike_the_keys_again", C, "now - since >= ms(band::kKeysGoneMs)) {", "now - since >= ms(1)) {"),
    ("a_short_gap_costs_no_held_key", C, "now - since >= ms(band::kKeysGoneMs)) {", "false) {"),
    ("a_short_gap_costs_no_held_key", C, "now - since >= ms(band::kKeysGoneMs)) {", "now - since >= ms(1000)) {"),
    ("one_that_says_goodbye_has_not_dropped_out", C, "            u->heard = 0;  // it was not lost\n", ""),
    ("a_drop_that_lasts_is_counted_too", C, "u.drops + gone", "u.drops"),
    ("a_drop_that_lasts_is_counted_too", C, "std::max(u.longest, gone && silent < ms(band::kUnitGoneMs) ? silent : 0)", "u.longest"),
    ("everybody_hears_of_the_new_channel_first", C, "moving_ && now - moving_at_ < kMoveUs ? kMoveEvery : ", "false ? kMoveEvery : "),
    ("everybody_hears_of_the_new_channel_first", C, "    if (moving_ && channel != moving_) {", "    if (false) {"),
    ("everybody_hears_of_the_new_channel_first", C, "return now - moving_at_ >= kMoveUs;", "return true;"),
    ("a_move_that_comes_to_nothing_is_taken_back", C, "if (moving_ && now - moving_at_ >= kMovedUs) {", "if (false) {"),
    ("a_move_that_comes_to_nothing_is_taken_back", C, " || !anybody_here()) {", ") {"),
    ("one_bad_instrument_does_not_slow_down_the_others", N, "static constexpr int kBad = 3;", "static constexpr int kBad = 30000;"),
    ("one_bad_instrument_does_not_slow_down_the_others", C, "devices_of(place_of(*u)) ? kBadPauseChosen : kBadPause", "kBadPauseChosen"),
    ("a_radio_that_does_not_send_is_started_again", W, "return told == told_ && ", "return "),
    ("a_radio_that_does_not_send_is_started_again", W, "much(more - (full - full_))", "bad"),
    ("a_radio_that_does_not_send_is_started_again", W, " && bad_ < kFullLooks", ""),
    ("a_radio_that_does_not_send_is_started_again", W, " && n >= (tried - tried_) / 2", ""),
    ("a_radio_that_does_not_send_is_started_again", W, "(dead_ < kBadLooks && bad_ < kFullLooks) || ", ""),
    ("a_radio_that_does_not_send_is_started_again", W, "(started_at_ && now - started_at_ < kEvery)", "false"),
    ("a_real_unit_that_hears_nothing_is_not_spoken_to_all_the_time", N, "static constexpr int kBad = 3;", "static constexpr int kBad = 30000;"),
    ("a_real_unit_that_drops_out_gets_everything_back", C, "            if (u.given) {  // KeySender", "            if (false) {  // KeySender"),
    ("a_value_set_while_nothing_arrives_is_not_taken_back", C, "                r.held_until = now + kHoldUs;\n", ""),
    ("a_slow_instrument_holds_up_only_its_own_lists", U, "if (!item_[i].begun && !served(item_[i].who)) {", "if (!item_[i].begun) {"),
    ("a_slow_instrument_holds_up_only_its_own_lists", U, "                item_[i].begun = true;\n", ""),
    ("one_instrument_does_not_take_all_the_room", U, " || his >= kRoom / 2) {", ") {"),
    ("one_instrument_does_not_take_all_the_room", U, "if (count_ == kRoom || ", "if ("),
    ("who_is_in_the_band_is_written_at_once", V, "rested || at_once", "rested"),
    ("who_is_in_the_band_is_written_at_once", V, "        waits_ = hurry_ = false;\n", ""),
    ("everything_else_is_written_when_it_has_rested", V, "hurry_ && !playing", "!playing"),
    ("everything_else_is_written_when_it_has_rested", V, "            changed_at_ = now;\n", "            changed_at_ = waits_ ? changed_at_ : now;\n"),
    ("nothing_is_written_at_once_while_somebody_plays", V, " && !playing", ""),
    ("a_flood_of_presses_is_not_written_each_time", V, " && now - written_at_ >= kRest", ""),
    ("add_remove_and_always_are_urgent", C, "                give_keyboard(place_of(*u));\n            }\n            changes_++;\n            urgent_++;\n", "                give_keyboard(place_of(*u));\n            }\n            changes_++;\n"),
    ("add_remove_and_always_are_urgent", C, "            give_keyboard(place);\n        }\n        changes_++;\n        urgent_++;\n", "            give_keyboard(place);\n        }\n        changes_++;\n"),
    ("add_remove_and_always_are_urgent", C, "        give_keyboard(0);\n    }\n    changes_++;\n    urgent_++;\n", "        give_keyboard(0);\n    }\n    changes_++;\n"),
    ("add_remove_and_always_are_urgent", C, "        u->welcome_at = now;\n        changes_++;\n        urgent_++;\n", "        u->welcome_at = now;\n        changes_++;\n"),
    ("an_invitation_that_gets_lost_comes_again", C, "        u.invite_at = now + u.invite_gap;\n", "        u.invite_at = u.come_until;\n"),
    ("the_main_board_restarts_right_after_add", C, "        u.late = !u.been;\n", ""),
    ("another_band_takes_a_real_unit", C, "        u->out = u->elsewhere = true;\n", ""),
    ("a_real_unit_that_is_in_only_for_now", C, "    w.flags = u.always ? 0 : band::JOIN_FOR_NOW;", "    w.flags = 0;"),
    ("a_real_unit_is_removed_while_it_is_off", C, "            if (now >= r->tell_at) {\n                tell_removed(*r, now);\n            }\n            return;\n", ""),
    ("a_real_unit_restarts_on_its_way_into_the_band", C, "u->invited && now - u->invite_at >= kReallyFree", "false"),
    ("a_real_unit_is_removed_while_it_plays", C, "        r->tell_until = now + kTellUs;\n        tell_removed(*r, now);\n", ""),
    # The loops
    ("somebody_plays_with_a_loop", C, "    hear(place, whole, at_ ? at_ : now);\n", ""),
    ("somebody_plays_with_a_loop", C, "            u.looped = false;\n            pump(u, now);", "            u.looped = false;"),
    ("somebody_plays_with_a_loop", L, "(past && !named) ? 0 : loop_json::", "(past && !named) ? 0 : 1 + loop_json::"),
    ("the_first_key_starts_the_band", L, "    band_.start_clock(static_cast<int64_t>(beat_0));", "    band_.start_clock(now_);"),
    ("the_first_key_starts_the_band", L, "            s.channel = i.msg[0] & 15;\n", ""),
    ("the_first_key_starts_the_band", L, "o.channel_open = o.channel_open || !looper_.recording(i);", "o.channel_open = o.channel_open;"),
    ("what_one_holds_the_other_does_not_end", C, "    if (!u->loop.share(whole)) {", "    if (false) {"),
    ("what_one_holds_the_other_does_not_end", C, "    if (!hands_.share(static_cast<uint8_t>(place), devices_of(place), out)) {", "    if (false) {"),
    ("what_one_holds_the_other_does_not_end", H, "return !(pedal_ && pedal_channel_ == channel);", "return true;"),
    ("what_one_holds_the_other_does_not_end", H, "            msg[2] = wheel_[channel];\n", ""),
    ("what_one_holds_the_other_does_not_end", H, "            msg[1] = pressure_[channel];\n", ""),
    ("what_one_holds_the_other_does_not_end", H, "            msg[2] = static_cast<uint8_t>(bend_[channel] >> 7);\n", ""),
    ("what_one_holds_the_other_does_not_end", C, "    if (alone && !u->loop.any()) {", "    if (alone) {"),
    ("what_one_holds_the_other_does_not_end", C, "return chosen_ && hands_.holds(static_cast<uint8_t>(chosen_)); }", "return chosen_ && unit_[chosen_ - 1].keys.holding(); }"),
    ("what_one_holds_the_other_does_not_end", C, "||\n            u.loop.holding());", ");"),
    ("a_loop_plays_on_when_another_is_chosen", C, "    if (alone && !u->loop.any()) {", "    if (alone) {"),
    ("a_loop_plays_on_when_another_is_chosen", C, "        send_key(place, end, sizeof end, now);\n    }\n    for (int i = 0; i < rest.count; i++) {\n        // Alone", "        (void)end;\n    }\n    for (int i = 0; i < rest.count; i++) {\n        // Alone"),
    ("a_loop_plays_on_when_another_is_chosen", L, "changes != clock_changes_ || now_ >= beat_at_;", "now_ >= beat_at_;"),
    ("a_recording_ends_what_the_fingers_held", C, "            hear(place, end, now);\n        }\n        for (int i = 0; i < rest.count; i++) {\n            hear(place, rest.msg[i], now);", "            (void)end;\n        }\n        for (int i = 0; i < rest.count; i++) {\n            hear(place, rest.msg[i], now);"),
    ("a_recording_ends_what_the_fingers_held", C, "            hear(place, rest.msg[i], now);\n", ""),
    ("a_real_unit_that_drops_out_gets_its_loop_back", C, "    u.loop.take(msg, now);\n", ""),
    ("a_real_unit_that_drops_out_gets_its_loop_back", N, "return devices_of(place) || hands_.holds(static_cast<uint8_t>(place)) || u.loop.any();", "return devices_of(place) || hands_.holds(static_cast<uint8_t>(place));"),
    ("nothing_hangs_with_loops_over_a_bad_radio", C, "    if (!hands_.share(static_cast<uint8_t>(place), devices_of(place), out)) {", "    if (devices_of(place) && !msg[2]) {"),
    ("one_comes_right_after_another_has_gone", L, "        looper_.stop_at_once(track, static_cast<uint64_t>(now_), *this);\n        deliver();  // while", "        deliver();  // while"),
    ("loops_belong_to_the_instrument", L, "                looper_.empty(i, static_cast<uint64_t>(now_), *this);\n", ""),
    ("loops_belong_to_the_instrument", L, "(gone || at_once || (late", "(at_once || (late"),
    ("loops_belong_to_the_instrument", L, "        memcmp(owner_[track].id, id, 6) != 0) {", "        false) {"),
    ("loops_belong_to_the_instrument", L, "        s.early = static_cast<int32_t>(get32(f + 12));\n", ""),
    ("loops_belong_to_the_instrument", L, "i == 0 || (i < kPlaces && owner_[i].is != Owner::Is::Nobody);", "true;"),
    ("one_comes_right_after_another_has_gone", L, "    } else if (o.is == Owner::Is::Nobody && there) {", "    } else if (there) {"),
    ("loops_survive_a_restart", L, "const bool late = now - o.changed_at >= kQuietUs", "const bool late = now - o.changed_at >= 0"),
    ("loops_survive_a_restart", L, " || now - o.since >= kLatestUs;", ";"),
    ("loops_survive_a_restart", L, "        owner_[track].stored = as_of;\n", ""),
    ("loops_survive_a_restart", L, "(gone || at_once || (late", "(gone || (late"),
    ("loops_survive_a_restart", L, "        set_options(stored_options_);\n", ""),
    ("loops_without_a_place_to_keep_them", L, "    if (is == Files::Is::NotYet) {\n        return;", "    if (false) {\n        return;"),
    ("a_lead_in_and_a_retry", L, "        f[8] = o.metronome;", "        f[8] = 0;"),
    ("a_lead_in_and_a_retry", L, "    looper_.metronome = o.metronome;\n", ""),
    ("a_lead_in_and_a_retry", L, "    looper_.lead_in = o.lead_in;\n", ""),
    ("any_file_can_be_read", L, "now && f[8] != 0};", "f[8] != 0};"),
    ("any_file_can_be_read", L, "is_ours(f, size, \"QLO3\", kOptionsSize) && f[8] <= 1;", "is_ours(f, size, \"QLO3\", kOptionsSize);"),
    ("every_change_the_file_holds_makes_the_song_unsaved", L, "    add(renames_);\n", ""),
    ("every_change_the_file_holds_makes_the_song_unsaved", L, "            renames_ += o.named && strcmp(o.called, called[i]) != 0;\n", ""),
    ("every_change_the_file_holds_makes_the_song_unsaved", L, "                past_brought_ += looper_.song_steps() - past;\n", ""),
    ("a_take_that_is_called_off_leaves_the_song_saved", L, "add(looper_.song_steps() - past_brought_);", "add(looper_.past_changes() - past_brought_);"),
    ("a_take_that_is_called_off_leaves_the_song_saved", "common/band_looper.cpp", "      unused_changes_++;\n    }\n", "    }\n"),
    ("a_take_that_is_called_off_leaves_the_song_saved", "common/band_looper.cpp", "    unused_changes_++;\n    if (take", "    if (take"),
    ("every_change_the_file_holds_makes_the_song_unsaved", L,
     "                brought_ += looper_.changes() - was;  // it takes along", "                (void)was;  // it takes along"),
    ("a_song_brings_its_tempo_and_bar", L, "        take_clock(songs_.song());\n        sets_due(", "        sets_due("),
    ("a_song_brings_its_tempo_and_bar", L, "s.beats != clock.beats() && clock.set_beats(s.beats);", "false;"),
    ("the_keys_of_one_that_is_removed_end_in_the_loops", C, "    hands_.forget(static_cast<uint8_t>(place), false, off);", "    hands_.forget(static_cast<uint8_t>(place), false, [](uint8_t, uint8_t) {});"),
    ("a_loop_comes_back_also_when_another_is_chosen_meanwhile", C, "u.given = u.given && u.loop.any();", "u.given = false;"),
    ("a_key_of_the_player_and_a_loop_comes_back_once", H, " || besides(key_[i].channel, key_[i].note)", ""),
    ("loops_without_a_place_to_keep_them", L, "                o.again_at = now + kAgainUs;\n", ""),
    ("loops_without_a_place_to_keep_them", L, "    kept_ = is != Files::Is::Broken;\n", ""),
    ("any_file_can_be_read", L, " && qsid::crc32(file, size - 4) == get32(file + size - 4)", ""),
    ("any_file_can_be_read", L, " && memcmp(f + 4, id, sizeof id) == 0;", ";"),
    ("any_file_can_be_read", L, "slot >= band::kSlots || bars < 1 || bars > band::kMaxPatternBars || ", "slot >= band::kSlots || "),
    ("any_file_can_be_read", L, "            if (band::get_event(f + at, e)) {", "            if (band::get_event(f + at, e) || true) {"),
    ("any_file_can_be_read", L, " && f[4] >= 1 && f[4] <= Looper::kMostLeadIn && f[5] <= band::kMaxPatternBars) {", ") {"),
    ("any_file_can_be_read", L, " && f[4] <= Looper::kMostLeadIn && f[5]", " && f[5]"),
    ("any_file_can_be_read", L, " && f[4] >= 1 && f[4]", " && f[4]"),
    ("any_file_can_be_read", L, "&& f[8] <= band::kTracks;", ";"),
    ("a_full_inbox_never_loses_an_end", I, "open_ + starts + kSpare;", "0;"),
    ("a_full_inbox_never_loses_an_end", I, "        if (ends && !was) {\n            return;", "        if (false) {\n            return;"),
    ("pads_work_the_loops", C, "memcmp(k.unit, kNobody, sizeof kNobody) == 0 ? chosen_ : place;", "chosen_;"),
    ("pads_work_the_loops", L, "        if (!looper_.recording(track)) {\n            choose(track);\n        }\n", ""),
    ("pads_work_the_loops", L, "        if (!looper_.taken(track)) {\n            choose(track);\n        }\n", ""),
    ("pads_work_the_loops", C, "    if (ear_) {\n        ear_->panic();\n    }\n", ""),
    ("recording_chooses_the_instrument", L, "    if (!problem && plays) {", "    if (false) {"),
    ("loops_follow_the_clock_of_the_band", T, "        changes_++;\n", ""),
    ("the_page_is_told_at_a_measured_pace", L, " || now - notes_at_ < kNotesUs)) {", ")) {"),
    ("the_page_is_told_at_a_measured_pace", L, "(notes == shown_notes_ || now", "(now"),
    ("a_unit_that_comes_back_without_a_port_gives_up_its_device", C, "        if (!(h.abilities & band::CAN_PORT)) {\n            unplug_port(*u, now);", "        if (false) {\n            unplug_port(*u, now);"),
    ("port_is_told_once", C, "            u.port_told = u.port_flying;\n", ""),
    ("a_pad_held_on_another_ends_when_its_unit_goes_quiet", C, "            port_keys_[d].tick(now, out);\n", "            (void)out;\n"),
    ("a_port_without_room_stays_with_its_unit", C, "return free_device() ? band::PORT_COPY : band::PORT_KEEP;", "return band::PORT_COPY;"),
    ("a_loop_records_the_keyboard_on_its_instrument", C, "            hear(n.own_place, start, at_);\n", ""),
    ("a_late_word_from_the_radio_is_not_taken_for_another_message", N, "        uint16_t flight_number[2 * kFlights];", "        uint8_t flight_number[2 * kFlights];"),
    ("a_loop_records_a_second_device", C, "    if (d != 0 && !device_[d].plugged) {\n        return;  // late from one that is gone", "    if (d != 0) {\n        return;  // late from one that is gone"),
    ("a_loop_on_the_one_not_chosen_records_a_split_and_a_layer", L, "    if (track < 0 || track >= kPlaces || owner_[track].is != Owner::Is::Ready) {\n        return;\n    }\n    if (i.what == Inbox::Item::What::Order) {", "    if (track < 0 || track >= kPlaces || owner_[track].is != Owner::Is::Ready) {\n        return;\n    }\n    if (i.what != Inbox::Item::What::Order && band_.chosen() != i.place) {\n        return;\n    }\n    if (i.what == Inbox::Item::What::Order) {"),
    ("a_loop_records_the_wheels_and_the_pulled_out_keyboard_of_its_instrument", C, "        hear(home, whole, at_);  // it plays them itself", "        (void)home;  // it plays them itself"),
    ("a_loop_records_the_wheels_and_the_pulled_out_keyboard_of_its_instrument", C, "            hear(n.own_place, end, now);\n", ""),
    ("two_keys_on_one_note_end_in_the_loop_with_the_last", N, "        if ((kind == 0x80 || (kind == 0x90 && !msg[2])) &&", "        if (false &&"),
    ("two_keys_on_one_note_end_in_the_loop_with_the_last", H, "            if (n.own_place == place && n.channel == channel && n.own_note == note) {", "            if (false) {"),
    ("a_loop_records_the_keyboard_on_its_instrument", C, "        if (place == home && key >= 0) {\n            return key;", "        if (false) {\n            return key;"),
    ("a_busy_instrument_with_slow_words_loses_nothing", C, "    u->flight_at = now;\n    u->lost += !arrived;", "    u->lost += !arrived;"),
    ("a_stray_word_changes_nothing", C, "        return;  // given up so long ago", "        give_up(*u, true, now);\n        return;  // given up so long ago"),
    ("what_one_holds_the_other_does_not_end", C, "    if (!u->loop.share(whole)) {\n        return true;", "    if (false) {\n        return true;"),
    ("a_loop_plays_on_when_another_is_chosen", C, "rest.of(hands_, played & ~devices_of(was));", "rest.of(hands_, 0);"),
    ("a_loop_note_as_a_drop_ends_is_struck_once", N, "u.loop.give(u.keys, now, before, room", "u.loop.give(u.keys, now, now, room"),
    ("all_sound_off_ends_the_notes_of_the_loops_for_good", C, "        u->loop.take(whole, now);", ""),
    ("loops_that_move_are_read_once_they_are_stored", L, " && !leaving(owner_[i].id);", ";"),
    # A song as a MIDI file
    ("a_song_goes_out_and_comes_back_as_a_midi_file", G, "    open_ = true;\n    serial_++;", "    serial_++;"),
    ("a_hostile_midi_file_changes_nothing", G, "{\n    open_ = staged_ = false;\n    return room_.file;", "{\n    return room_.file;"),
    ("a_hostile_midi_file_changes_nothing", G, " || cJSON_GetArraySize(list) > r.parts()", ""),
    ("a_hostile_midi_file_changes_nothing", G, "one->valuedouble < band::kTracks)", "one->valuedouble <= band::kTracks)"),
    ("a_hostile_midi_file_changes_nothing", G, " || (programs && !cJSON_IsBool(programs))", ""),
    ("a_hostile_midi_file_changes_nothing", G, " || one->valuedouble != one->valueint", ""),
    ("a_song_goes_out_and_comes_back_as_a_midi_file", G, "    open_ = staged_ = false;  // once", "    staged_ = false;  // once"),
    ("a_song_waits_for_the_loops_being_read", L, "busy = owner_[i].is == Owner::Is::Loading ? kLoading :", "busy = false ? kLoading :"),
    ("a_song_waits_for_the_loops_being_read", L, "    if (busy || there != staged_for) {", "    if (false) {"),
    ("a_song_waits_for_the_loops_of_one_that_leaves", L, "owner_[i].is == Owner::Is::Leaving && !busy ? kLeaving", "false && !busy ? kLeaving"),
    ("a_song_waits_for_the_loops_of_one_that_leaves", L, "    if (busy || there != staged_for) {", "    if (busy) {"),
    ("a_song_takes_the_place_of_all_loops", "common/band_midi_file.cpp", "  l.clear_all(now, host);\n  for (int track = 0; track < kTracks; track++) {",
     "  for (int track = 0; track < kTracks; track++) {"),
    ("a_song_goes_out_and_comes_back_as_a_midi_file", G, "        if (s.entries == 0) {", "        if (false) {"),
    ("a_midi_file_from_elsewhere_plays_on_the_instruments", G, "whole(body, \"play\", 0, s.entries - 1, entry)", "whole(body, \"play\", 0, s.entries, entry)"),
    ("a_midi_file_from_elsewhere_plays_on_the_instruments", G, "        l.stop_song(now);", "        ;"),
    ("a_midi_file_from_elsewhere_plays_on_the_instruments", G, "        l.play_song(&room_.song, entry, now, bar);", "        ;"),
    ("a_song_goes_out_and_comes_back_as_a_midi_file", G, "    if (date > 0) {\n        s.date = date;\n    }", "    s.date = date;"),
    ("a_song_goes_out_and_comes_back_as_a_midi_file", L, "names[i] = u.called[0] ? u.called : u.name;", "names[i] = u.name;"),
    ("a_song_goes_out_and_comes_back_as_a_midi_file", L, "            songs_.copy(looper_, track, slot);\n", ""),
    ("every_change_the_file_holds_makes_the_song_unsaved", G, "    band::Song &s = room_.out;\n    s = room_.song;", "    band::Song &s = room_.song;\n    room_.out = s;"),  # the file is one save behind
    ("a_download_changes_nothing", G, "    band::Song &s = room_.out;\n    s = room_.song;", "    band::Song &s = room_.out;\n    s = room_.song;\n    room_.song.date = date ? date : room_.song.date;"),
    ("a_download_changes_nothing", G, "room_.check, room_.written,", "room_.reader, room_.written,"),
    ("a_song_is_loaded_by_its_serial", G, "    if (static_cast<uint32_t>(serial) != serial_) {", "    if (false) {"),
    ("a_song_is_loaded_by_its_serial", G, "    serial_++;\n", ""),
    ("a_song_goes_only_to_instruments_that_are_there", G, "        if (to[i] >= 0 && !(ready >> to[i] & 1)) {", "        if (false) {"),
    ("a_song_goes_only_to_instruments_that_are_there", L, "(owner_[i].is == Owner::Is::Ready ? 1u << i : 0u)", "(1u << i)"),
    ("the_page_hears_what_the_song_does", L, "    for (const char *c = v.song.title; *c; c++) {", "    for (const char *c = v.song.title; false; c++) {"),
    ("the_page_hears_what_the_song_does", L, "v.song.playing | v.song.entries << 1 | (v.song.entry & 0xFF) << 9", "v.song.playing | v.song.entries << 1"),
    ("a_song_waits_for_the_loops_being_read", L, "        if (i >= kPlaces || owner_[i].is != Owner::Is::Ready) {", "        if (i >= kPlaces) {"),
    ("every_change_the_file_holds_makes_the_song_unsaved", L, "    add(looper_.changes() - brought_);\n", ""),
    ("every_change_the_file_holds_makes_the_song_unsaved", L, "    add(static_cast<uint32_t>(tempo_));\n", ""),
    ("every_change_the_file_holds_makes_the_song_unsaved", L, "        settings_changes_ += settings_sum() != sounds;", "        (void)sounds;"),
    ("every_change_the_file_holds_makes_the_song_unsaved", L, "            brought_ += looper_.changes() - was;  // what an instrument brings", "            (void)was;  // what an instrument brings"),
    ("loops_that_are_back_after_a_restart_are_not_saved", L, "started_ = copied_ = song_state();  // the loops that come back", "started_ = song_state();  // the loops that come back"),
    ("every_change_the_file_holds_makes_the_song_unsaved", G, "        s.tempo = static_cast<uint16_t>(tempo);\n", ""),
    ("what_was_meant_for_another_song_is_refused", L, "    if (const char *const other = loop_json::other_song(body, opened_)) {", "    if (const char *const other = nullptr) {"),
    ("what_was_meant_for_another_song_is_refused", L, "    const char *problem = loop_json::other_song(data, opened_);", "    const char *problem = nullptr;"),
    ("songs_are_saved_opened_and_new", L, "                saved_ = copied_ = song_state();  // the name only", "                // the name only"),
    ("all_notes_off_after_a_change_leaves_the_note_another_device_holds", C, "            } else if (!hands_.sounds(n.to[t].place, n.channel, n.to[t].note)) {", "            } else {"),
    ("what_a_device_holds_goes_back_where_it_plays_no_more", C, "    const uint32_t left = before & ~places_of(d);", "    const uint32_t left = 0;"),
    ("what_a_device_holds_goes_back_where_it_plays_no_more", C, "            if ((!others || (m[0] & 0xf0) == 0xb0) && !pedal_held) {", "            if ((m[0] & 0xf0) == 0xb0 && !pedal_held) {"),
    ("what_a_device_holds_goes_back_where_it_plays_no_more", C, "            if ((!others || (m[0] & 0xf0) == 0xb0) && !pedal_held) {", "            if (true) {"),
    ("a_device_is_known_by_what_it_is", C, "k.product == v.product && ", ""),
    ("a_device_is_known_by_what_it_is", C, "memcmp(k.name, v.name, sizeof v.name) == 0 &&\n", "\n"),
    ("a_device_is_known_by_what_it_is", C, "    return k.plugged == v.plugged && ", "    return "),
    ("setups_on_the_board", "setups.cpp", "    if (pending_len_ == len_ && memcmp(room_.work, room_.text, len_) == 0) {", "    if (false) {"),
    ("setups_on_the_board", "setups.cpp", "    memcpy(room_.text, room_.work, pending_len_ + 1);\n    len_ = pending_len_;\n    room_.doc = room_.check;\n    serial_++;\n    unstored_ = true;", "    unstored_ = true;"),
    ("setups_on_the_board", "setups.cpp", "    unstored_ = false;\n    serial_++;\n    return true;", "    serial_++;\n    return true;"),
    ("setups_on_the_board", "setups.cpp", ".flag(\"unstored\", ok_ && unstored_)", ""),
    ("setups_on_the_board", "setups.cpp", "    if (!store_again()) {  // a change of the one in use", "    if (!store_again() && false) {  // a change of the one in use"),
    ("the_rooms_fit_in_the_external_memory", "loops/song_json.h", "    band::LoopRoom store;", "    band::LoopStore store;"),
    ("undo_takes_back_the_tempo_and_the_name", L, "is(\"tempo\") ? band::Looper::What::Tempo : band::Looper::What::Beats", "band::Looper::What::Beats"),
    ("undo_takes_back_the_tempo_and_the_name", L, "(is(\"tempo\") && tempo != tempo_now) || (is(\"beats\") && beats != beats_now)", "is(\"tempo\") || is(\"beats\")"),
    ("undo_takes_back_the_tempo_and_the_name", L, "        tempo_ = tempo;  // what the step keeps is from before\n", ""),
    ("undo_takes_back_the_tempo_and_the_name", L, "        looper_.keep_song(is(\"tempo\") ?", "        if (false) looper_.keep_song(is(\"tempo\") ?"),
    ("undo_takes_back_the_tempo_and_the_name", L, "            looper_.keep_song(band::Looper::What::Title);\n", ""),
    ("undo_takes_back_the_tempo_and_the_name", L, "    if (what == What::Title) {", "    if (false) {"),
    ("undo_takes_back_the_tempo_and_the_name", L, "        tempo_ = band_.clock().tempo();\n", ""),
    ("undo_takes_back_the_tempo_and_the_name", L, "    put32(out, static_cast<uint32_t>(tempo_));", "    put32(out, 0);"),
    ("undo_waits_while_loops_are_read", L, "past ? (busy() ?", "past ? (false ?"),
    ("undo_waits_while_loops_are_read", "looping.h", "if (o.is == Owner::Is::Loading || o.is == Owner::Is::Leaving) {\n                return true;",
     "if (o.is == Owner::Is::Leaving) {\n                return true;"),
    ("pads_work_the_loops", L, "            looper_.undo(static_cast<uint64_t>(now_), *this);  // of the whole song, as on the page\n", ""),
    ("a_hostile_midi_file_changes_nothing", G, "        if (!cJSON_IsNumber(one) || ", "        if ("),
    ("songs_are_saved_opened_and_new", L, "        saved_ = copied_ = changes;  // what changed", "        copied_ = changes;  // what changed"),
    ("songs_are_saved_opened_and_new", L, "            songs_.title()[0] = 0;\n", ""),
    ("a_recovery_copy_of_a_song_that_was_not_saved", L, "|| changes == copied_) {", ") {"),
    ("a_recovery_copy_of_a_song_that_was_not_saved", L, "    if (!take_file()) {\n        return;  // the web server has it, next time", "    if (false) {\n        return;  // the web server has it, next time"),
    # What is in no saved song: after a restart, with an instrument that joins, and what is dropped
    ("loops_that_are_back_after_a_restart_are_not_saved", L, "name_[0] ? dirty_ || song_state() != saved_ : has_content() && !is_back();", "dirty_ || song_state() != saved_;"),
    ("loops_that_are_back_after_a_restart_are_not_saved", L, "name_[0] ? dirty_ || song_state() != saved_ : has_content() && !is_back();", "!name_[0] || dirty_ || song_state() != saved_;"),
    ("loops_that_are_back_after_a_restart_are_not_saved", L, "    if (content_at_ != looper_.changes()) {", "    if (content_at_ == 0) {"),
    ("loops_that_an_instrument_brings_are_not_saved", L, "        } else {\n            dirty_ = true;\n        }", "        }"),
    ("loops_that_an_instrument_brings_are_not_saved", L, "return x.sum && x.sum == o.sum && memcmp(x.id, id, sizeof id) == 0;", "return memcmp(x.id, id, sizeof id) == 0;"),
    ("loops_that_an_instrument_brings_are_not_saved", L, "return x.sum && x.sum == o.sum && memcmp(x.id, id, sizeof id) == 0;", "return false;"),
    ("loops_that_an_instrument_brings_are_not_saved", L, "g.sum = o.stored == mark(i) ? o.sum : 0;", "g.sum = o.sum;"),
    ("loops_that_an_instrument_brings_are_not_saved", L, "        owner_[track].sum = sum;\n", ""),
    ("loops_that_an_instrument_brings_are_not_saved", L, "    o.sum = good ? get32(f + end) : 0;\n", ""),
    ("loops_that_an_instrument_brings_are_not_saved", L, "        dirty_ = joined != joined_;", "        dirty_ = false;"),
    ("loops_that_an_instrument_brings_are_not_saved", L, "        memset(gone_, 0, sizeof gone_);\n        memset(left_, 0, sizeof left_);\n        songs_.keep_sets();", "        memset(left_, 0, sizeof left_);\n        songs_.keep_sets();"),
    ("loops_that_an_instrument_brings_are_not_saved", L, "    opened_++;\n    memset(gone_, 0, sizeof gone_);\n", "    opened_++;\n"),
    ("what_was_not_saved_can_be_brought_back", L, "    opened_++;\n", ""),
    ("what_was_not_saved_can_be_brought_back", L, "        put_by(was_unsaved);\n        list.set_open(\"\");", "        list.set_open(\"\");"),
    ("what_was_not_saved_can_be_brought_back", L, "    put_by(was_unsaved);\n    if (copy", "    if (copy"),
    ("what_was_not_saved_can_be_brought_back", L, "        dropped_[own_] = true;\n", ""),
    ("what_was_not_saved_can_be_brought_back", L, "its && i != own_ && (id", "its && (id"),
    ("what_was_not_saved_can_be_brought_back", L, "its > room_.songs.copy(best).id", "its < room_.songs.copy(best).id"),
    ("what_was_not_saved_can_be_brought_back", L, "if (its && i != own_ && (id ? its == id : ", "if (its && i != own_ && (id ? true : "),
    ("what_was_not_saved_can_be_brought_back", L, "other == own_ ? -1 : other", "other"),
    ("no_copy_goes_without_a_word", L, "(dropped_[i] == dropped_[best] && id < room_.songs.copy(best).id)", "(dropped_[i] == dropped_[best] && id > room_.songs.copy(best).id)"),
    ("a_copy_of_the_open_song_beside_one_that_waits", L, "dropped_[i] > dropped_[best] || ", ""),
    ("no_copy_goes_without_a_word", L, "!id || i == own_ || id == except", "!id || i == own_"),
    ("no_copy_goes_without_a_word", L, "if (!cJSON_IsNumber(over) || over->valuedouble != list.copy(place).id) {", "if (false) {"),
    ("no_copy_goes_without_a_word", L, "over->valuedouble != list.copy(place).id", "false"),
    ("no_copy_goes_without_a_word", L, "if (warned_ != list.copy(place).id || now - warned_at_ < kCopyUs) {", "if (false) {"),
    ("no_copy_goes_without_a_word", L, "|| now - warned_at_ < kCopyUs", ""),
    ("no_copy_goes_without_a_word", L, "} else if (page && warned_", "} else if (warned_"),
    ("nothing_is_done_when_the_copy_can_not_be_kept", L, "if (cJSON_IsFalse(how)) {", "if (false) {"),
    ("nothing_is_done_when_the_copy_can_not_be_kept", L, "(!cJSON_IsString(how) || (strcmp", "(false && (strcmp"),
    ("nothing_is_done_when_the_copy_can_not_be_kept", L, "(how && how->valuestring[0] == 'l')", "false"),
    ("nothing_is_done_when_the_copy_can_not_be_kept", L, "if (no_room_) {\n        return size", "if (false) {\n        return size"),
    ("nothing_is_done_when_the_copy_can_not_be_kept", L, "!list.loaded() || (!no_room_ && ", "!list.loaded() || (true && "),
    ("a_copy_of_the_open_song_beside_one_that_waits", L, "copied_ = changes;\n        own_ = place;", "copied_ = changes;"),
    ("a_copy_of_the_open_song_beside_one_that_waits", L, "    copy_at_ = now + kCopyUs;\n    const size_t", "    const size_t"),
    ("a_copy_of_the_open_song_beside_one_that_waits", L, "    int place = free_copy();\n    if (place < 0) {\n        place = oldest_copy();\n        if (warned_", "    int place = oldest_copy() < 0 ? free_copy() : oldest_copy();\n    if (place < 0) {\n        place = oldest_copy();\n        if (warned_"),
    ("notes_in_another_pattern_than_the_first_are_not_saved", L, "slot < band::kSlots && !has;", "slot < 1 && !has;"),
    ("new_leaves_no_copy_when_nothing_is_unsaved", L, "    if (!unsaved) {\n        drop_own_copy();\n    } else if (own_ >= 0) {", "    if (!unsaved) {\n    } else if (own_ >= 0) {"),
    ("a_copy_with_an_instrument_away_stays", L, "if (copy && !songs_.left_out()) {", "if (copy) {"),
    ("save_does_not_drop_the_loops_of_an_instrument_that_is_away", L, "if (lost && !as_new && !cJSON_IsTrue(", "if (false && !cJSON_IsTrue("),
    ("save_does_not_drop_the_loops_of_an_instrument_that_is_away", L, "if (lost && !as_new && !cJSON_IsTrue(", "if (lost && !cJSON_IsTrue("),
    ("save_does_not_drop_the_loops_of_an_instrument_that_is_away", L, "!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, \"without\"))", "!cJSON_GetObjectItemCaseSensitive(body, \"without\")"),
    ("save_does_not_drop_the_loops_of_an_instrument_that_is_away", L, "        memcpy(left_, left_here, sizeof left_);\n", ""),
    ("save_does_not_drop_the_loops_of_an_instrument_that_is_away", L, "        memset(left_, 0, sizeof left_);\n        songs_.keep_sets();", "        songs_.keep_sets();"),
    ("save_does_not_drop_the_loops_of_an_instrument_that_is_away", L, "    memset(left_, 0, sizeof left_);\n    back_.on = false;\n    note_sounds();", "    back_.on = false;\n    note_sounds();"),
    ("save_does_not_drop_the_loops_of_an_instrument_that_is_away", L, "g.loops = g.loops || has_loops(i);", "g.loops = true;"),
    ("save_does_not_drop_the_loops_of_an_instrument_that_is_away", L, "            g->loops = false;\n", "            ;\n"),
    ("save_does_not_drop_the_loops_of_an_instrument_that_is_away", L, "memcpy(g.called, o.called, sizeof g.called);", ""),
    ("save_does_not_drop_the_loops_of_an_instrument_that_is_away", L, "left_[track] == loops", "true"),
    ("loops_that_an_instrument_brings_are_not_saved", L, "left_[track] && left_[track] == loops", "false"),
    ("a_restart_opens_the_song_again_that_was_open", L, "has_content() && !is_back()", "has_content()"),
    ("a_restart_opens_the_song_again_that_was_open", L, "if (list.load() && list.was_open() >= 0) {", "if (list.load() && false) {"),
    ("a_restart_opens_the_song_again_that_was_open", L, "if (!back_.on || song_state() != started_) {", "if (!back_.on) {"),
    ("a_restart_opens_the_song_again_that_was_open", L, "sum[i] != back_.sum[i] || song_json", "song_json"),
    ("a_restart_opens_the_song_again_that_was_open", L, "all = all && (!back_.sum[i] || (", "all = all && (true || ("),
    ("a_restart_opens_the_song_again_that_was_open", L, "return all && back_.same && !looper_.clock().running();", "return all && back_.same;"),
    ("a_restart_opens_the_song_again_that_was_open", L, "        songs_.take_song(looper_);\n        take_clock(songs_.song());\n", "        songs_.take_song(looper_);\n"),
    ("a_restart_opens_the_song_again_that_was_open", L, "        songs_.take_song(looper_);\n        take_clock", "        take_clock"),
    ("a_restart_opens_the_song_again_that_was_open", L, "        snprintf(songs_.title(), band::Song::kTitle, \"%s\", back_.name);\n        settle(back_.name", "        settle(back_.name"),
    ("a_restart_opens_the_song_again_that_was_open", L, "settle(back_.name, false);", "settle(back_.name, true);"),
    ("a_restart_opens_the_song_again_that_was_open", L, "        list.set_open(to, sound_);\n        Held g", "        Held g"),
    ("a_restart_opens_the_song_again_that_was_open", L, "        list.set_open(name_, sound_);\n        out.str", "        out.str"),
    ("a_restart_opens_the_song_again_that_was_open", L, "    if (back_.joined != joined_) {\n        compare();", "    if (fresh) {\n        compare();"),
    ("a_song_deleted_while_it_is_waited_for_is_gone", L, "            back_.on = false;  // its loops are in no song now\n", ""),
    ("a_song_deleted_while_it_is_waited_for_is_gone", L, "return back_.on && is_song(n, back_.name);", "return false;"),
    ("a_song_is_waited_for_whatever_is_done_with_the_others", L, "return back_.on && is_song(n, back_.name);", "return back_.on;"),
    ("a_song_is_waited_for_whatever_is_done_with_the_others", L, "return back_.on && is_song(n, back_.name);", "return false;"),
    ("a_song_is_waited_for_whatever_is_done_with_the_others", L, "        if (open || waits_for) {\n            list.set_open(to);", "        if (true) {\n            list.set_open(name_);"),
    ("a_song_is_waited_for_whatever_is_done_with_the_others", L, "        if (open || waits_for) {\n            list.set_open(to);", "        if (open) {\n            list.set_open(to);"),
    ("a_song_is_waited_for_whatever_is_done_with_the_others", L, "        if (open || waits_for) {\n            list.set_open(\"\");", "        if (true) {\n            list.set_open(\"\");"),
    ("a_song_is_waited_for_whatever_is_done_with_the_others", L, "            snprintf(back_.name, sizeof back_.name, \"%s\", to);\n", ""),
    ("a_song_is_waited_for_whatever_is_done_with_the_others", L, "        room_.songs.set_open(\"\");  // the one", "        // the one"),
    ("a_loop_that_sounds_otherwise_is_not_the_one_of_the_song", L, "sum[i] != back_.sum[i] || song_json::sound_of(looper_.settings(i)) != back_.sound[i]", "sum[i] != back_.sum[i]"),
    ("a_loop_that_sounds_otherwise_is_not_the_one_of_the_song", G, "static_cast<uint32_t>(voices) << 16 | static_cast<uint16_t>(early)", "static_cast<uint32_t>(voices) << 16"),
    ("a_loop_that_sounds_otherwise_is_not_the_one_of_the_song", G, "static_cast<uint32_t>(voices) << 16 | static_cast<uint16_t>(early)", "static_cast<uint16_t>(early)"),
    ("a_song_whose_file_sounds_otherwise_is_open_again_too", L, "sound == song_list::List::kUnknown ? songs_.peeked_sound(i) : sound;", "songs_.peeked_sound(i) + 0 * sound;"),
    ("a_song_whose_file_sounds_otherwise_is_open_again_too", L, "    if (joined_ != sound_joined_ && take_file()) {", "    if (false) {"),
    ("how_an_instrument_sounded_that_is_away_is_not_forgotten", L, "sound_[i] == list.kUnknown ? list.open_sound(i) : sound_[i];", "sound_[i];"),
    ("a_song_whose_file_sounds_otherwise_is_open_again_too", L, "owner_[i].is == Owner::Is::Ready && has_loops(i);\n        sound_", "has_loops(i) && false;\n        sound_"),
    ("what_is_known_of_the_open_song_is_checked", L, "        list.set_open(name_, sound_);\n        out.str", "        list.set_open(name_);\n        out.str"),
    ("a_sound_that_was_not_saved_is_not_the_one_of_the_song", L, "        if (!name_[0] || unsaved()) {\n            return;  // only", "        if (!name_[0]) {\n            return;  // only"),
    ("a_sound_that_was_not_saved_is_not_the_one_of_the_song", L, "        if (!open) {  // a copy", "        if (false) {  // a copy"),
    ("what_is_done_while_the_song_is_read_again_stays", L, "    Held g(loops_);\n    if (look()) {", "    Held g(loops_);\n    if (true) {"),
    ("a_loop_of_another_length_is_not_the_one_of_the_song", G, "static_cast<uint8_t>(slot), static_cast<uint8_t>(p.bars()),", "static_cast<uint8_t>(slot), 0,"),
    ("a_song_that_comes_late_is_read_again_and_waits_for_a_take", L, "if (!fresh && !read()) {", "if (false) {"),
    ("a_song_that_comes_late_is_read_again_and_waits_for_a_take", L, "has_loops(i))) && !looper_.recording(i);", "has_loops(i)));"),
    ("loops_are_compared_a_pattern_at_a_time", L, "    for (int track = 0; track < band::kTracks; track++) {\n        for (int slot = 0; slot < band::kSlots; slot++) {\n            Held g(loops_);\n            sum[track]", "    for (int track = 0; track < band::kTracks; track++) {\n        Held g(loops_);\n        for (int slot = 0; slot < band::kSlots; slot++) {\n            sum[track]"),
    ("a_recovery_copy_of_a_song_that_was_not_saved", L, "        room_.songs.drop_copy(own_);\n", ""),
    ("why_a_song_can_not_be_saved", L, "    return has_content() ? \"This song is larger", "    return true ? \"This song is larger"),
    ("why_a_song_can_not_be_saved", L, "    if (songs_.song().scenes || songs_.song().entries) {\n        return true;", "    if (false) {\n        return true;"),
    ("a_key_on_the_port_ends_in_the_take_when_another_is_chosen", H, "            if (!n.count && !n.own_place) {", "            if (!n.count) {"),
    ("all_notes_off_ends_the_keys_in_the_take", H, "                    remove(i);\n                    ended(n);", "                    remove(i);"),
    ("all_notes_off_ends_the_keys_in_the_take", C, "hands_.control(static_cast<uint8_t>(d), whole, heard_end);", "hands_.control(static_cast<uint8_t>(d), whole, [](const Hands::Note &) {});"),
    ("all_notes_off_ends_the_keys_in_the_take", C, "            hear(n.to[t].place, end, at_ ? at_ : now);\n", ""),
    ("all_notes_off_on_the_port_ends_the_keys_in_the_take", C, "            hear(n.own_place, end, at_ ? at_ : now);\n", ""),
    ("all_notes_off_after_a_change_ends_where_the_key_began", C, "                send_key(n.to[t].place, end, sizeof end, now);  // the loop hears it there too\n", ""),
    ("all_notes_off_after_a_change_ends_where_the_key_began", C, "            if (places >> (n.to[t].place - 1) & 1) {\n                hear(", "            if (true) {\n                hear("),
    # The notation
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "    if (s.n == 0 || s.n > 5 || (s.n > 1 && s.p[0] == '0')) {", "    if (s.n == 0 || s.n > 5) {"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "if (s.n < 1 || s.n > static_cast<size_t>(kKeyLen) || s.p[0] < 'a' || s.p[0] > 'z') {", "if (s.n < 1 || s.n > static_cast<size_t>(kKeyLen)) {"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "\"none\", \"backwards\", \"jump\"", "\"none\", \"backwards\""),
    ("names_are_cut_where_a_letter_ends", "notation.cpp", "    const std::string clean = clean_utf8(std::string(s.p, s.n).c_str(), N - 1);", "    const std::string clean(s.p, s.n);"),
    ("names_in_quotes_are_cleaned", "notation.cpp", "    copy(to, Piece{clean.data(), clean.size()});", "    copy(to, s);"),
    ("a_doc_that_does_not_fit_is_not_written", "notation.cpp", "    return clean_utf8(s, size - 1) == s;  // as read() makes them", "    return true;  // as read() makes them"),
    ("a_doc_that_does_not_fit_is_not_written", "notation.cpp", "        if (c < 0x20 || c == 0x7f || c == '\"') {\n            return false;", "        if (c < 0x20 || c == 0x7f) {\n            return false;"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "    if (keys != keys_target(x.does) && x.does != Does::None) {", "    if (false) {"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "    if ((!moved && x.transpose) ||", "    if ((false) ||"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "x.low >= x.high", "x.low > x.high"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "        if (none && line.count != 1) {", "        if (false) {"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "b.low <= s.high && s.low <= b.high;", "b.low < s.high && s.low < b.high;"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "            if (same_source(b, s) || overlap) {", "            if (overlap) {"),
    ("a_doc_that_does_not_fit_is_not_written", "notation.cpp", "    if (next != doc.targets) {", "    if (false) {"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "                if (c == '\"') {\n                    return \"a quote inside a word\";", "                if (false) {\n                    return \"a quote inside a word\";"),
    ("bytes_that_are_not_text_are_refused", "notation.cpp", "                if (c < 0x20 || c >= 0x7f) {", "                if (c < 0x20 || c == 0x7f) {"),
    ("the_limits_of_a_file", "notation.cpp", "        if (line.n > kMostLine) {", "        if (line.n > kMostLine + 1) {"),
    ("the_limits_of_a_file", "notation.cpp", "        if (no > kMostLines) {\n            if", "        if (no > kMostLines + 1) {\n            if"),
    ("a_line_too_long_to_write_loses_the_names_of_its_settings", "notation.cpp", "        if (o.full || o.n - start <= kMostLine) {", "        if (true) {"),
    ("each_target_and_word", "notation.cpp", "        o.add(\" %+d\", t.transpose);", "        o.add(\" %d\", t.transpose);"),
    ("each_target_and_word", "notation.cpp", "        if (t.channel != 1) {", "        if (true) {"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "        } else if (version != kVersion) {", "        } else if (false) {"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "        if (find_key(out, key, true) >= 0 || find_key(out, key, false) >= 0 || later.has(key)) {", "        if (find_key(out, key, true) >= 0 || later.has(key)) {"),
    ("the_first_ten_mistakes_are_kept", "notation.cpp", "    if (m.count < kMostMistakes) {", "    if (m.count < kMostMistakes - 1) {"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "(words & (kToggle | kHold)) != (kToggle | kHold)", "true"),
    ("lines_may_come_in_any_order_and_with_windows_ends", "notation.cpp", "        if (n && text[start + n - 1] == '\\r') {", "        if (false) {"),
    ("the_limits_of_a_file", "notation.cpp", "    if (!text || len > kMostBytes) {", "    if (!text) {"),
    # Lines kept for later, CR alone
    ("lines_not_built_yet_are_kept", "notation.cpp", "        return later.has(s);\n    }\n    const Piece head", "        return false;\n    }\n    const Piece head"),
    ("lines_not_built_yet_are_kept", "notation.cpp", "    while (i > 0 && doc.later_line[i - 1].at > at) {", "    while (false) {"),
    ("lines_not_built_yet_are_kept", "notation.cpp", "                        out.targets = l.first;  // nothing of it runs", "                        (void)l;"),
    ("lines_not_built_yet_are_kept", "notation.cpp", "                        if (rest_fits(i + 1)) {", "                        if (true) {"),
    ("lines_not_built_yet_are_kept", "notation.cpp", "        if (find_key(out, key, true) >= 0 || find_key(out, key, false) >= 0 || later.has(key)) {", "        if (find_key(out, key, true) >= 0 || find_key(out, key, false) >= 0) {"),
    ("lines_not_built_yet_are_kept", "notation.cpp", "                    copy(later.key[later.n++], tk.t[1]);", "                    later.n++;"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "    return find_key(doc, dev, true) >= 0 && !what.starts(\"keys\") &&", "    return find_key(doc, dev, true) >= 0 &&"),
    ("a_file_with_a_mistake_is_refused_as_a_whole", "notation.cpp", "    return (head.is(\"band\") || find_key(doc, head, false) >= 0) && !what.starts(\"voice\") &&", "    return !what.starts(\"voice\") &&"),
    ("lines_that_end_in_cr_alone_are_said_once", "notation.cpp", "            mistake(m, no, bad);\n            header = true;", "            mistake(m, no, bad);"),
    ("lines_that_end_in_cr_alone_are_said_once", "notation.cpp", "                if (c == '\\r') {\n                    return kLoneCr;\n                }\n                if (c < 0x20 || c >= 0x7f) {", "                if (c < 0x20 || c >= 0x7f) {"),
    ("lines_kept_for_later_are_shown_and_stay", "setups.cpp", "(l >= doc.lines || doc.later_line[k].at < doc.line[l].at)", "true"),
    ("lines_kept_for_later_are_shown_and_stay", "setups.cpp", "    case Why::Later:\n", "    case Why::Later: break;\n"),
    ("a_change_on_the_page_goes_into_the_text", "setups.cpp", "(line.source.low != ns.low && line.source.high != ns.high)", "true"),
    ("a_change_on_the_page_goes_into_the_text", "setups.cpp", "                    commented[old] = true;\n", "\n"),
    ("devices_are_found_by_maker_and_product", "setups.cpp", "    const std::string clean = clean_utf8(std::string(from, strnlen(from, size)).c_str(), N - 1);", "    const std::string clean(from, strnlen(from, size) < N - 1 ? strnlen(from, size) : N - 1);"),
    # The setups on the board
    ("the_keys_lines_of_a_setup_play", "setups.cpp", "                memcpy(to.id, u->id, sizeof to.id);", "                (void)u;"),
    ("keys_without_a_line_play_the_chosen_one_and_what_does_not_fit", "setups.cpp", "        if (line.source.low > next) {\n            gap(next, line.source.low - 1);", "        if (false) {\n            gap(next, line.source.low - 1);"),
    ("instruments_are_found_by_kind_and_name_then_by_kind", "setups.cpp", "            if (count == 1) {\n                a.place_of[i]", "            if (count >= 1) {\n                a.place_of[i]"),
    ("instruments_are_found_by_kind_and_name_then_by_kind", "setups.cpp", "if (strcmp(called, doc.instrument[i].name) == 0 || strcmp(own, doc.instrument[i].name) == 0) {", "if (strcmp(called, doc.instrument[i].name) == 0) {"),
    ("devices_are_found_by_maker_and_product", "setups.cpp", "(pass == 1 || strcmp(name, want.name) == 0)", "(true)"),
    ("devices_are_found_by_maker_and_product", "setups.cpp", "if (dev.plugged && !taken[d] &&", "if (dev.plugged &&"),
    ("keys_without_a_line_play_the_chosen_one_and_what_does_not_fit", "setups.cpp", "                mark(state, Is::NotBuilt, Why::Targets, 0);", "                (void)state;"),
    ("keys_without_a_line_play_the_chosen_one_and_what_does_not_fit", "setups.cpp", "            a.line[keep[kept]] = State{Is::NotBuilt, Why::Parts, 0};", "            a.line[keep[kept]] = State{};"),
    ("keys_without_a_line_play_the_chosen_one_and_what_does_not_fit", "setups.cpp", "            mark(a.line[l], Is::NotBuilt, Why::Channel, 0);", "            (void)l;"),
    ("a_change_on_the_page_goes_into_the_text", "setups.cpp", "                if (j != k || memcmp(buf, mine, k) != 0) {", "                if (true) {"),
    ("a_change_on_the_page_goes_into_the_text", "setups.cpp", "        if (number == first_gone) {\n            mappings();", "        if (false) {\n            mappings();"),
    ("a_change_on_the_page_goes_into_the_text", "setups.cpp", "!(plain && carried == 0) && p < plays.parts", "p < plays.parts"),
    ("what_the_text_does_not_have_is_declared", "setups.cpp", "    const int after = last_declared ? last_declared : header;", "    const int after = header;"),
    ("what_the_text_does_not_have_is_declared", "setups.cpp", "        snprintf(key, sizeof key, \"%.*s-%s\", static_cast<int>(room), base, end);", "        snprintf(key, sizeof key, \"%.*s\", static_cast<int>(room), base);"),
    ("an_instrument_that_waits_keeps_its_place", "setups.cpp", "            if (high - low + 1 >= most && high >= low) {", "            if (most == 0) {"),
    ("names_of_setups_are_hostile", "setups.cpp", "c == '-' || c == '_')) {", "c == '-' || c == '_' || c == '.' || c == '/')) {"),
    ("names_of_setups_are_hostile", "setups.cpp", "    if (n < 1 || n > static_cast<size_t>(kNameLen)) {\n        return false;", "    if (n < 1) {\n        return false;"),
    ("setups_on_the_board", "setups.cpp", "    if (strcmp(names_[i], active_) == 0) {\n        return \"This setup is in use", "    if (false) {\n        return \"This setup is in use"),
    ("setups_on_the_board", "setups.cpp", "    if (i < 0 && count_ == kMost) {", "    if (false) {"),
    ("a_broken_file_never_stops_the_board", "setups.cpp", "        broken_ = true;\n        room_.mistakes.count = 1;", "        room_.mistakes.count = 1;"),
    ("setups_on_the_board", "setups.cpp", "    if (count_ == 0) {\n        if (!files_.write(kFirst", "    if (false) {\n        if (!files_.write(kFirst"),
    ("random_setups_go_into_the_text_and_come_back", "setups.cpp", "Control::Keys && l.source.channel == 0; }", "Control::Keys; }"),
    ("random_setups_go_into_the_text_and_come_back", "setups.cpp", "            to.transpose = x.transpose;", "            to.transpose = 0;"),
    # The switch of the instrument, setting 6
    ("a_switch_that_is_off_keeps_the_port_from_the_start", C, "if (!(u.abilities & band::CAN_PORT) || u.keeps_port) {\n        return band::PORT_KEEP;",
     "if (!(u.abilities & band::CAN_PORT)) {\n        return band::PORT_KEEP;"),
    ("the_switch_on_the_card_keeps_the_keyboard_on_its_instrument", C, "        switched(*u, now);  // at once.", "        (void)0;  // at once."),
    ("the_switch_on_the_card_keeps_the_keyboard_on_its_instrument", C, "            u.port_told = kPortUnknown;  // PORT goes again after every CHANGED of its switch\n", ""),
    ("the_port_stays_shut_while_port_0_waits", C, "    if (off) {\n        unplug_port(u, now);\n    }\n}", "}"),
    ("the_switch_on_the_instrument_lets_go_at_once", C, "    switched(u, now);\n    if (!u.list || v.count < 2) {", "    if (!u.list || v.count < 2) {"),
    ("the_last_move_of_the_switch_counts", C, "    switched(u, now);\n}\n\n// Settings ---", "}\n\n// Settings ---"),
    ("a_switch_that_is_off_keeps_the_port_from_the_start", C, "        news_++;\n        switched(u, now);\n", "        news_++;\n"),
    ("a_switch_that_is_off_keeps_the_port_from_the_start", C, "    u.keeps_port = u.keeps_port && u.asking;", ""),
    ("the_switch_holds_while_its_list_is_read_again", C, "    if (u.asking) {\n        return;  // its list is on its way", "    if (false) {\n        return;  // its list is on its way"),
    ("the_port_stays_shut_while_port_0_waits", C, "|| u.keeps_port || asked(u) == band::PORT_KEEP", "|| asked(u) == band::PORT_KEEP"),
    ("what_a_port_sends_after_its_switch_went_off_is_dropped", C, "(n != band::SET_SHARES_PORT || (u.abilities & band::CAN_PORT))", "true"),
    ("the_page_hears_all_about_a_unit", J, "        j.num(\"shares\", shares.value ? 1 : 0);", "        j.num(\"shares\", 1);"),
    ("a_new_keyboard_gets_on_the_stored_shelf_after_a_failed_write", S, "behind_ = behind_ || shelf.find(id) < 0;", "behind_ = shelf.find(id) < 0;"),
    ("a_new_keyboard_gets_on_the_stored_shelf_after_a_failed_write", S, "        behind_ = !list();\n        return !behind_;", "        behind_ = false;\n        return list();"),
    ("a_new_keyboard_gets_on_the_stored_shelf_after_a_failed_write", S, "return !behind_ || save_list(list);", "return save_list(list);"),
    ("port_0_goes_at_once_when_the_switch_is_set_off_on_the_page", C, "        switched(*u, now);  // at once. From the page, so no device is in the middle of a message\n        pump(*u, now);\n",
     "        switched(*u, now);  // at once. From the page, so no device is in the middle of a message\n"),
    ("a_switch_that_is_back_before_the_next_look_is_told", "../main/band_unit.cpp", "                switch_answer_ = listed_row(band::SET_SHARES_PORT);\n", ""),
    ("a_switch_that_is_back_before_the_next_look_is_told", "../main/band_unit.cpp", "(now_[i] != told_[i] || i == switch_answer_)", "now_[i] != told_[i]"),
]


def remove(path):
    """A virus scanner can hold a fresh file for a moment, and Windows then refuses to delete it."""
    for _ in range(50):
        try:
            return os.remove(path)
        except PermissionError:
            time.sleep(0.1)
    os.remove(path)


def copy(path, folder):
    """A virus scanner may still hold the file of the bug before."""
    for left in range(20, -1, -1):
        try:
            shutil.copy(path, folder)
            return
        except PermissionError:
            if not left:
                raise
            time.sleep(0.1)


# Where main.js makes an i: named(label, 'x'), a fader with its name, a row of the figures
MADE = (r"\bnamed\(.*?, '(\w+)'\)", r"\bfader\(.*?\bname: '(\w+)'", r"statRow\(\w+, [^,]+, [^,]+(?:, (?:delay|lost|drops)')?, '(\w+)'")
NO_HELP = {"unit"}  # what a unit tells about itself, this board has no words for it


def help_problems(files):
    """An i without a text, and a text without an i."""
    texts = set(re.findall(r"^  '(\w+)': \['", files["help.js"], re.M))
    asked = set(re.findall(r'data-help="(\w+)"', files["index.html"]))
    for made in MADE:
        asked |= set(re.findall(made, files["main.js"]))
    return ["no help text: " + name for name in sorted(asked - texts - NO_HELP)] + \
           ["a help text that nothing shows: " + name for name in sorted(texts - asked)]


def check_help(bugs):
    sys.path.insert(0, os.path.join(PROJECT, "tools"))
    import web_parts
    files = web_parts.page(PROJECT, True)
    found = help_problems(files)
    if not bugs or found:
        return found
    planted = [("help.js", "  'voices': ['", "  'loud': ['"), ("index.html", 'data-help="beats"', 'data-help="meter"'),
               ("main.js", "named('Voices', 'voices')", "named('Voices', 'parts')"), ("main.js", "'stat_lost'", "'stat_gone'")]
    for name, original, bug in planted:
        if files[name].count(original) != 1 or not help_problems(dict(files, **{name: files[name].replace(original, bug)})):
            found.append("not noticed in %s: %s" % (name, bug))
    return found


def from_git(name, commit, files):
    """The folder they are in now, or None if git does not have them."""
    folder = os.path.join(WORK, "before", name)
    os.makedirs(folder, exist_ok=True)
    for path in files:
        try:
            done = subprocess.run(["git", "-C", TOP, "show", commit + ":" + path], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        except OSError:
            return None
        if done.returncode:
            return None
        with open(os.path.join(folder, os.path.basename(path)), "wb") as f:
            f.write(done.stdout)
    return folder


def find_cjson():
    home = os.path.expanduser("~").replace("\\", "/")
    found = glob.glob(home + "/.platformio/packages/framework-espidf*/components/json/cJSON")
    return found[0] if found else ""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--bugs", action="store_true")
    parser.add_argument("--from", dest="first", type=int, default=0, help="with --bugs: begin at this bug, after one that stopped the list")
    parser.add_argument("filter", nargs="?", default="")
    parser.add_argument("--cjson", default=find_cjson())
    args = parser.parse_args()
    if not os.path.isfile(os.path.join(args.cjson, "cJSON.c")):
        sys.exit("cJSON.c not found, name its folder with --cjson")
    parser_folder = os.path.join(os.path.dirname(os.path.dirname(args.cjson)), "http_parser")
    os.makedirs(WORK, exist_ok=True)
    problems = check_help(args.bugs)
    if problems:
        sys.exit("\n".join(problems))

    def run(command, limit=None):
        try:
            done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True, timeout=limit)
        except subprocess.TimeoutExpired:
            return 1, "took too long"
        return done.returncode, done.stdout

    def build(source, name, mine=MINE, warn=True, more=()):
        out = os.path.join(WORK, name + ".o")
        language = ["-x", "c", "-w"] if source.endswith(".c") else ["-std=c++17", "-O1"] + (["-Wall", "-Wextra"] if warn else ["-w"])
        folders = [mine, HERE, os.path.join(PROJECT, "main"), os.path.join(TOP, "common"),
                   os.path.join(TOP, "tests"), args.cjson, MINE]
        if os.path.basename(source) in ERRAND:
            more = ["-I" + os.path.join(HERE, "errand_stub"), "-I" + parser_folder]
        code, text = run([args.cxx] + language + list(more) + ["-I" + f for f in folders] + ["-c", source, "-o", out])
        if code or text:
            print(text)
        return None if code else out

    def link(objects, name):
        exe = os.path.join(WORK, name + ".exe")
        code, text = run([args.cxx, "-static"] + objects + ["-o", exe])
        if code:
            sys.exit(text)
        return exe

    cjson = os.path.join(args.cjson, "cJSON.c")
    http = os.path.join(parser_folder, "http_parser.c")
    tests = sorted(glob.glob(os.path.join(HERE, "*_test.cpp")))
    mine = [os.path.join(MINE, s) for s in SOURCES]
    common = [os.path.join(TOP, "common", s) for s in ("band_looper.cpp", "band_midi_file.cpp", "band_pattern.cpp", "band_protocol.cpp", "band_song.cpp",
                                                         "qsid_crc.cpp", "qsid_instrument.cpp")]
    objects = {f: build(f, "t_" + os.path.basename(f)) for f in mine + OTHERS + common + [cjson, http] + tests}
    for name, (commit, files, names) in BEFORE.items():
        folder = from_git(name, commit, files)
        if not folder:
            print("NOT RUN: the tests with older firmware, git does not have %s" % commit, flush=True)
            objects = {f: o for f, o in objects.items() if "before" not in os.path.basename(f)}
            break
        renamed = ["-D%s=%s_%s" % (n, n, commit) for n in names]
        for f in [os.path.join(HERE, "before_%s.cpp" % name)] + sorted(glob.glob(os.path.join(folder, "*.cpp"))):
            objects["before " + f] = build(f, "before_%s_%s" % (name, os.path.basename(f)), folder, False, renamed)
    if None in objects.values():
        return 1
    exe = link(list(objects.values()), "tests")
    if not args.bugs:
        code, text = run([exe] + ([args.filter] if args.filter else []))
        print(text.rstrip())
        return code

    # A line that is not there any more would end the list in the middle, an hour later
    for number, (test, name, original, _) in enumerate(BUGS):
        with open(os.path.join(TOP if name.startswith("common/") else MINE, name), encoding="utf-8") as f:
            times = f.read().count(original)
        if times != 1:
            sys.exit("bug %d (%s): found %d times in %s: %s" % (number, test, times, name, original))

    missed = tried = 0
    for number, (test, name, original, bug) in enumerate(BUGS):
        if number < args.first or (args.filter not in test and args.filter not in name):
            continue
        tried += 1
        code, text = run([exe, test])
        if code:
            sys.exit("%s must pass without a bug first:\n%s" % (test, text))
        # Also in a folder below, as loops/song_json.cpp
        path = os.path.normpath(os.path.join(TOP if name.startswith("common/") else MINE, name))
        home, name = os.path.dirname(path), os.path.basename(path)
        with open(os.path.join(home, name), encoding="utf-8") as f:
            source = f.read()
        # A header next to a source is found first, so all of them go along
        folder = os.path.join(WORK, "bug")
        os.makedirs(folder, exist_ok=True)
        for f in glob.glob(os.path.join(folder, "*", "")):
            shutil.rmtree(f)  # the headers below of a bug before
        for f in glob.glob(os.path.join(MINE, "*.h")) + glob.glob(os.path.join(home, "*.h")) + mine:
            copy(f, folder)
        with open(os.path.join(folder, name), "w", encoding="utf-8") as f:
            f.write(source.replace(original, bug))
        # A header in a folder below, as loops/song_json.h, is included by that path
        below = os.path.relpath(home, MINE)
        if name.endswith(".h") and below != "." and not below.startswith(".."):
            os.makedirs(os.path.join(folder, below), exist_ok=True)
            for f in glob.glob(os.path.join(home, "*.h")):
                copy(f, os.path.join(folder, below))
            with open(os.path.join(folder, below, name), "w", encoding="utf-8") as f:
                f.write(source.replace(original, bug))
        swapped = dict(objects)
        for f in mine + tests if name.endswith(".h") else [os.path.join(home, name)]:
            planted = f if f in tests and f != path else os.path.join(folder, os.path.basename(f))
            swapped[f] = build(planted, "bug_" + os.path.basename(f), folder, False)
        if None in swapped.values():
            sys.exit("bug %d (%s) does not build" % (number, test))
        code, text = run([link(list(swapped.values()), "bug%d" % number), test], 60)
        remove(os.path.join(WORK, "bug%d.exe" % number))
        missed += code == 0
        print("%s  %s: %s" % ("caught" if code else "MISSED", test, original.strip().splitlines()[0][:70]), flush=True)
    print("%d bugs planted, %d caught, %d missed" % (tried, tried - missed, missed))
    return 1 if missed or not tried else 0


if __name__ == "__main__":
    sys.exit(main())
