# run.py
# Description: builds and runs the PC tests of what is between the looper and the page, or proves
#              that they can fail. Also builds the program behind tools/mock_loops.py
# Status: complete, add a line to BUGS with every new test
# Required: Python 3.7 or later, a C++17 g++, and cJSON from ESP-IDF, found where PlatformIO put it
# Usage: python main_board/loops/run.py [--bugs] [--cxx g++] [name filter]
#
# --bugs plants one bug at a time in a copy and checks that the named test goes red. Work files
# go to .pio/loop_tests. The looper itself is tested in tests/ at the top.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import glob
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(os.path.dirname(HERE))
TOP = os.path.dirname(os.path.dirname(PROJECT))
WORK = os.path.join(PROJECT, ".pio", "loop_tests")
OTHERS = [os.path.join(PROJECT, "main", "text.cpp"), os.path.join(HERE, "song_list.cpp"), os.path.join(HERE, "song_edit.cpp"), os.path.join(HERE, "song_json.cpp")] + [os.path.join(TOP, "common", f) for f in
          ("band_looper.cpp", "band_midi_file.cpp", "band_pattern.cpp", "band_protocol.cpp", "band_song.cpp", "qsid_crc.cpp")]

# (test that must fail, original text in loop_json.cpp, text with the bug[, another file of loops/ or common/... in its place])
BUGS = [
    ("a_page_asks_to_hear_a_note", "    bool busy = l.clock().running();", "    bool busy = false;"),
    ("a_page_asks_to_hear_a_note", "        busy = busy || l.recording(i);", "        busy = busy || l.recording(track);"),
    ("a_page_asks_to_hear_a_note", '!whole(body, "velocity", 1, 127, velocity)', '!whole(body, "velocity", 0, 127, velocity)'),
    ("a_page_asks_to_hear_a_note", '!whole(body, "key", 0, 127, key)', '!whole(body, "key", 0, 255, key)'),
    ("a_page_asks_to_hear_a_note", "0x90 | l.settings(track).channel", "0x90"),
    ("the_page_hears_about_the_song", "        sounds += v.song.sounds >> i & 1;", "        sounds += v.song.sounds >> i & 3;"),
    ("the_page_hears_all_about_the_loops", "starts ? part.change_at() : part.origin();", "starts ? part.change_at() : 1;"),
    ("the_page_hears_all_about_the_loops", "starts ? part.change_at()", "false ? part.change_at()"),
    ("the_page_hears_all_about_the_loops", "    l.stay = stay;\n", ""),
    ("the_page_hears_all_about_the_loops", '"armed", "recording"', '"recording", "armed"'),
    ("a_pattern_in_bytes", "    if (size > room) {", "    if (false) {"),
    ("a_pattern_in_bytes", "p.count() >> 8", "0"),
    ("a_pattern_in_bytes", "uint32_t changed = l.changed(track, slot);", "uint32_t changed = 0;"),
    ("the_page_works_the_looper", 'is("mute") ? l.mute(', 'true ? l.mute('),
    ("the_page_works_the_looper", "l.stop(track, now);", "l.stop_at_once(track, now, host);"),
    ("the_page_works_the_looper", 'l.copy_bars(track, slot, a, b, c)', 'l.copy_bars(track, slot, b, a, c)'),
    ("nonsense_about_loops_is_refused", " || v->valuedouble != v->valueint", ""),
    ("nonsense_about_loops_is_refused", "    return cJSON_IsBool(v);", "    return v;"),
    ("the_page_works_the_looper", "        if (past->valuedouble != l.past_changes()) {", "        if (false) {"),
    ("nonsense_about_loops_is_refused", "        if (!cJSON_IsNumber(past)) {\n            return kNonsense;", "        if (!past) {\n            return kNonsense;"),
    ("the_page_hears_all_about_the_loops", "    v.past.changes = l.past_changes();", "    v.past.changes = 0;"),
    ("nonsense_about_loops_is_refused", '(has("leadIn") && !whole(body, "leadIn", 1, Looper::kMostLeadIn, lead_in))', '(has("leadIn") && !whole(body, "leadIn", 0, 99, lead_in))'),
    ("nonsense_about_loops_is_refused", '(has("metronome") && !flag(body, "metronome", metronome))', "false"),
    ("nonsense_about_loops_is_refused", "        if (lead && !cJSON_IsBool(lead)) {", "        if (false) {"),
    ("the_page_hears_all_about_the_loops", "    l.metronome = metronome;\n", ""),
    ("the_page_hears_all_about_the_loops", "    l.lead_in = static_cast<uint8_t>(lead_in);\n", ""),
    ("the_page_hears_all_about_the_loops", "const int64_t origin = takes ? l.take_starts(i) :", "const int64_t origin = false ? l.take_starts(i) :"),
    ("the_page_hears_all_about_the_loops", "l.record(track, now, host, cJSON_IsTrue(lead));", "l.record(track, now, host);"),
    ("the_page_hears_all_about_the_loops", ".flag(\"key\", t.key)", ".flag(\"key\", false)"),
    ("the_page_hears_all_about_the_loops", "        return l.retry(track, now, host) ? nullptr :", "        return l.retry(track, now, host) || true ? nullptr :"),
    ("nonsense_about_loops_is_refused", '(has("newBars") && !whole(body, "newBars", 0, band::kMaxPatternBars, new_bars)) ||', ""),
    ("nonsense_about_loops_is_refused", "    if (!cJSON_IsString(word)) {", "    if (!word) {"),
    ("a_change_is_for_the_loop_that_was_shown", "            if (!same_state(l, track, slot, changed->valuedouble)) {", "            if (false) {"),
    ("a_change_is_for_the_loop_that_was_shown", "    if (!same_state(l, track, slot, changed)) {", "    if (false) {"),
    ("a_change_is_for_the_loop_that_was_shown", "return (l.recording(track) && slot == l.slot(track)) || changed", "return changed"),
    ("only_the_pattern_of_a_take_takes_any_number", "l.recording(track) && slot == l.slot(track)", "l.recording(track)"),
    ("the_page_works_the_looper", "        if (on != l.recording(track)) {", "        if (true) {"),
    ("a_key_that_is_held_down_is_one_step_back", "list, count, data[14] & 1)", "list, count, false)"),
    ("a_key_that_is_held_down_is_one_step_back", 'slot, a, cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "more")))', "slot, a, false)"),
    ("a_place_without_an_instrument_takes_no_room", "        if (!t.there) {", "        if (false) {"),
    ("a_place_without_an_instrument_takes_no_room", 'j.flag("ready", t.ready)', 'j.flag("ready", true)'),
    ("events_from_the_page", "size != kEditHead + static_cast<size_t>(count) * kEditSize", "false"),
    ("events_from_the_page", " || size > kMostEditBytes", ""),
    ("events_from_the_page", "p[0] == 0 || p[0] > 3", "p[0] == 0"),
    ("events_from_the_page", "!Looper::valid(track, slot) || size", "size"),
    ("the_page_hears_about_the_song", ".num(\"entry\", v.song.entry)", ".num(\"entry\", 0)"),
    ("the_page_hears_about_the_song", ".flag(\"playing\", v.song.playing)", ".flag(\"playing\", false)"),
    ("the_answer_has_the_number_of_the_pattern_it_names", 'whole(body, "slot", 0, band::kSlots - 1, slot) ? slot : l.slot(track)', "l.slot(track)"),
    ("the_page_moves_and_edits_bars", '"title", "move", "nudge", "openPattern",', '"title", "nudge", "move", "openPattern",'),
    ("the_page_moves_and_edits_bars", "        if (!same_state(l, to_track, to_slot, changed->valuedouble)) {", "        if (false) {"),
    ("the_page_moves_and_edits_bars", "        if (l.recording(to_track)) {\n            return kRecords;", "        if (false) {\n            return kRecords;"),
    ("the_page_moves_and_edits_bars", 'count, by, cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(body, "more")))', "count, by, false)"),
    ("nonsense_about_bars_is_refused", "        if (!grid) {", "        if (false) {"),
    ("nonsense_about_bars_is_refused", '|| !flag(body, "copy", copy)) {', ") {"),
    ("nonsense_about_bars_is_refused", "        if (!cJSON_IsNumber(changed)) {\n            return kNonsense;\n        }\n        if (!same_state(l, to_track",
     "        if (!changed) {\n            return kNonsense;\n        }\n        if (!same_state(l, to_track"),
    ("the_page_hears_of_a_change_in_any_pattern", "    v.patterns = l.changes();\n", ""),
    ("the_page_hears_about_the_song", 'j.num("changed", v.song.changed)', 'j.num("changed", 0)'),
    # Scenes and order from the page
    ("scenes_and_order_from_the_page", "    std::copy_backward(ids.at + at, ids.at + s.entries, ids.at + s.entries + 1);\n    s.order[at] = entry;", "    s.order[at + 1] = entry;", "song_edit.cpp"),
    ("scenes_and_order_from_the_page", "play == band::kNothing ? -1 : play == band::kGoesOn ? -2 : play", "play == band::kNothing ? -1 : play", "song_edit.cpp"),
    ("scenes_and_order_from_the_page", "s.entries + 1);\n    std::copy_backward(ids.at", "s.entries);\n    std::copy_backward(ids.at", "song_edit.cpp"),
    ("scenes_and_order_from_the_page", "                s.order[i].scene--;\n", "", "song_edit.cpp"),
    ("scenes_and_order_from_the_page", "                erase(s, ids, i);\n", "", "song_edit.cpp"),
    ("scenes_and_order_from_the_page", "copy && !e.named ? s.scene_name[e.scene] : e.name", "e.name", "song_edit.cpp"),
    ("scenes_and_order_from_the_page", "copy ? s.scene[e.scene] : e.cells", "s.scene[e.scene]", "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", " || cJSON_GetArraySize(v) != band::kTracks", "", "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", "one->valuedouble < band::kSlots)", "one->valuedouble <= band::kSlots)", "song_edit.cpp"),
    ("scenes_and_order_from_the_page", "    memcpy(out, s.scene_name, scenes * Song::kName);\n", "", "song_edit.cpp"),
    ("scenes_and_order_from_the_page", "    s.repeat = in[0] != 0;\n", "", "song_edit.cpp"),
    ("scenes_and_order_from_the_page", "        l.keep_song(e.what);\n", "", "song_json.cpp"),
    ("a_song_edit_of_an_old_page_is_refused", "    if (changed->valuedouble != changed_) {", "    if (false) {", "song_json.cpp"),
    ("a_song_edit_of_an_old_page_is_refused", "!song_edit::is_edit(body) || !cJSON_IsNumber(changed)", "!song_edit::is_edit(body) || !changed", "song_json.cpp"),
    ("a_song_edit_of_an_old_page_is_refused", "    change();\n    changed_++;\n", "    change();\n", "song_json.cpp"),
    ("a_song_edit_that_changes_nothing_is_no_step", "    if (!e.same) {", "    if (true) {", "song_json.cpp"),
    ("song_edits_that_make_no_sense_are_refused", '!whole(body, "play", -2, band::kSlots - 1, play)', '!whole(body, "play", -2, band::kSlots, play)', "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", '!whole(body, "track", 0, band::kTracks - 1, e.track)', '!whole(body, "track", 0, band::kTracks, e.track)', "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", 'whole(body, "scene", 0, s.scenes - 1, e.scene)', 'whole(body, "scene", 0, s.scenes, e.scene)', "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", 'whole(body, "entry", 0, s.entries - 1, e.entry)', 'whole(body, "entry", 0, s.entries, e.entry)', "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", '!whole(body, "to", 0, s.entries - 1, e.to)', '!whole(body, "to", 0, s.entries, e.to)', "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", '!whole(body, "at", 0, s.entries, e.to)', '!whole(body, "at", 0, s.entries + 1, e.to)', "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", '(item(body, "bars") && !whole(body, "bars", 1, 255, e.bars))', '(item(body, "bars") && !whole(body, "bars", 0, 255, e.bars))', "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", '        if (!scene() || item(body, "cells")) {', "        if (!scene()) {", "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", '!scene() || !whole(body, "bars", 1, 255, e.bars)', '!scene() || !whole(body, "bars", 1, 256, e.bars)', "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", "    if (length >= Song::kName) {", "    if (false) {", "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", "        if (s.scenes >= band::kScenes) {", "        if (false) {", "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", '            return kNonsense;\n        }\n        return s.entries < band::kMostEntries ? nullptr : kOrderFull;\n    case What::EntryDelete', '            return kNonsense;\n        }\n        return nullptr;\n    case What::EntryDelete', "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", '        if (!cJSON_IsBool(item(body, "on"))) {', '        if (!item(body, "on")) {', "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", "in[1] > band::kScenes || ", "", "song_edit.cpp"),
    ("song_edits_that_make_no_sense_are_refused", "    if (size > room) {", "    if (false) {", "song_edit.cpp"),
    ("a_song_is_edited_and_undone_while_it_plays", "        l.song_changed(was, song_edit::moved(", "        if (false) l.song_changed(was, song_edit::moved(", "song_json.cpp"),
    ("a_song_is_edited_and_undone_while_it_plays", "    memcpy(ids.at, in + entries * 2, entries * 2);\n", "", "song_edit.cpp"),
    ("a_song_is_edited_and_undone_while_it_plays", "        std::rotate(ids.at + first, ids.at + middle, ids.at + last);\n", "", "song_edit.cpp"),
    ("a_song_is_edited_and_undone_while_it_plays", "    std::copy(ids.at + at + 1, ids.at + s.entries, ids.at + at);\n", "", "song_edit.cpp"),
    ("any_bytes_as_a_song_edit", 'whole(body, "scene", 0, s.scenes - 1, e.scene)', 'whole(body, "scene", 0, band::kScenes - 1, e.scene)', "song_edit.cpp"),
    ("the_page_opens_a_pattern", "        if (b != l.slot(track)) {", "        if (false) {"),
    ("the_page_opens_a_pattern", '!whole(body, "slot", 0, band::kSlots - 1, a) || !whole(body, "was"', '(a = slot, false) || !whole(body, "was"'),
    ("the_page_opens_a_pattern", "        if (l.recording(track)) {\n            return \"An instrument that records keeps its pattern", "        if (false) {\n            return \"An instrument that records keeps its pattern"),
    ("the_page_opens_a_pattern", "l.undos() ? kRecords :", "false ? kRecords :"),
    ("the_page_opens_a_pattern", "        if (Looper::valid(track) && !p.empty()) {", "        if (Looper::valid(track)) {"),
    ("songs_are_saved_found_and_listed", "    for (; *a && lower(*a) == lower(*b); a++, b++) {", "    for (; *a && *a == *b; a++, b++) {", "song_list.cpp"),
    ("songs_are_saved_found_and_listed", "    if (i >= 0 && as_new) {", "    if (false) {", "song_list.cpp"),
    ("the_board_keeps_64_songs_and_room_for_two_copies", "more + 2 * size + kListBytes", "more + kListBytes", "song_list.cpp"),
    ("song_names", "    if (name[0] == '.' || name[length - 1] == '.') {", "    if (name[0] == '.') {", "song_list.cpp"),
    ("songs_are_renamed_copied_and_deleted", "            keep--;  // not in the middle of a character\n", "", "song_list.cpp"),
    ("songs_are_renamed_copied_and_deleted", "    store_->drop(file);  // if it stays", "    // if it stays", "song_list.cpp"),
    ("the_song_that_is_open_is_known_after_a_restart", "memcmp(now, open_, sizeof now) != 0 && store_", "store_", "song_list.cpp"),
    ("the_song_that_is_open_is_known_after_a_restart", "if (*name && memcmp(now, open_, sizeof now) == 0) {", "if (*name) {", "song_list.cpp"),
    ("the_song_that_is_open_is_known_after_a_restart", "if (memcmp(now, open_, sizeof now) != 0 && store_->save(kOpen, now, sizeof now)) {", "if (memcmp(now, open_, sizeof now) != 0) {\n        store_->save(kOpen, now, sizeof now);", "song_list.cpp"),
    ("the_song_that_is_open_is_known_after_a_restart", "        put32(out + 8, entry_[i].date);\n", "", "song_list.cpp"),
    ("how_the_open_song_sounded_is_kept_with_it", "sound ? sound[i] : *name ? sound_[i] : kUnknown;", "sound ? sound[i] : sound_[i];", "song_list.cpp"),
    ("how_the_open_song_sounded_is_kept_with_it", "sound ? sound[i] : *name ? sound_[i] : kUnknown;", "sound ? sound[i] : kUnknown;", "song_list.cpp"),
    ("how_the_open_song_sounded_is_kept_with_it", "        sound_[i] = get32(open_ + kOpenSound + 4 * i);\n", "", "song_list.cpp"),
    ("how_the_open_song_sounded_is_kept_with_it", "            put32(out + kOpenSound + 4 * track, sound_[track]);\n", "", "song_list.cpp"),
    ("a_recovery_copy", "    put_name(c.name, name);\n    c.id = id;\n", "    c.id = id;\n", "song_list.cpp"),
    ("a_recovery_copy", "    next_id_++;\n", "", "song_list.cpp"),
    ("a_recovery_copy", "        next_id_ = std::max(next_id_, c.id + 1);\n", "", "song_list.cpp"),
    ("a_recovery_copy", "    memmove(data, data + kCopyHead, size);\n", "", "song_list.cpp"),
    ("a_recovery_copy", "        store_->drop(copy_path(place));\n        ask_free();\n", "        store_->drop(copy_path(place));\n", "song_list.cpp"),
    ("any_file_as_a_recovery_copy", " || get32(to + 8) != size - kCopyHead) {", ") {", "song_list.cpp"),
    ("any_file_as_a_recovery_copy", " && qsid::crc32(head, kCopyHead - 4) == get32(head + kCopyHead - 4)) {", ") {", "song_list.cpp"),
    ("any_file_as_a_recovery_copy", 'put_name(c.name, bad_name(name) ? "" : name);', "put_name(c.name, name);", "song_list.cpp"),
    ("a_recovery_copy_from_before_there_were_two", "    if (place == 0 && old_copy_) {\n        return size > 0;\n    }\n", "", "song_list.cpp"),
    ("a_recovery_copy_from_before_there_were_two", "    next_id_++;\n    if (place == 0 && old_copy_) {", "    next_id_++;\n    if (false) {", "song_list.cpp"),
    ("a_bad_entry_does_not_hide_a_good_one", "return o.used && o.place == e.place;", "return o.place == e.place;", "song_list.cpp"),
    ("a_broken_list_of_songs", "        if (++tries_ < kTries) {", "        if (true) {", "song_list.cpp"),
    ("a_broken_list_of_songs", "    if (unread_ || lost_) {\n        j.str(", "    if (lost_) {\n        j.str(", "song_list.cpp"),
    ("a_broken_list_of_songs", "        lost_ = true;\n        return true;\n    }\n    const int count", "        return true;\n    }\n    const int count", "song_list.cpp"),
    ("the_numbers_of_the_song_begin_elsewhere", "    changed_ = serial_ = n;", "    serial_ = n;", "song_json.cpp"),
    ("the_numbers_of_the_song_begin_elsewhere", "    changed_ = serial_ = n;", "    changed_ = n;", "song_json.cpp"),
    ("the_page_plays_the_song_from_a_bar", "        if (changed && !cJSON_IsNumber(changed)) {", "        if (false) {", "song_json.cpp"),
    ("the_page_plays_the_song_from_a_bar", "        if (changed && changed->valuedouble != changed_) {", "        if (false) {", "song_json.cpp"),
    ("the_page_plays_the_song_from_a_bar", "        if (cJSON_GetObjectItemCaseSensitive(body, \"bar\") && !whole(", "        if (cJSON_GetObjectItemCaseSensitive(body, \"bar\") && whole(", "song_json.cpp"),
    ("the_page_plays_the_song_from_a_bar", "        if (bar >= s.order[entry].bars) {", "        if (bar > s.order[entry].bars) {", "song_json.cpp"),
    ("the_page_plays_the_song_from_a_bar", "        l.play_song(&room_.song, entry, now, bar);", "        l.play_song(&room_.song, entry, now);", "song_json.cpp"),
    # Anything at any time
    ("anything_at_any_time_in_a_song_that_plays", "        l.song_changed(was, song_edit::moved(before, entries, room_.ids, room_.song.entries), now);", "        ;", "song_json.cpp"),
    ("anything_at_any_time_in_a_song_that_plays", "        l.keep_song(e.what);", "        ;", "song_json.cpp"),
    ("anything_at_any_time_with_takes", "      if (older && !empty && !take.over) {", "      if (false) {", "common/band_looper.cpp"),
    ("anything_at_any_time_with_takes", "  while (sounding_) end(0, when, out);\n  if (pedal_)", "  sounding_ = 0;\n  if (pedal_)", "common/band_looper.cpp"),
]


def find_cjson():
    home = os.path.expanduser("~").replace("\\", "/")
    found = glob.glob(home + "/.platformio/packages/framework-espidf*/components/json/cJSON")
    return found[0] if found else ""


def build(cxx, sources, exe, warn=True, others=None):
    """The program, or the words of the compiler. Built afresh each time, it takes a few seconds."""
    os.makedirs(WORK, exist_ok=True)
    cjson = find_cjson()
    if not cjson:
        return "cJSON was not found. It comes with ESP-IDF, which PlatformIO installs"
    folders = [HERE, os.path.join(PROJECT, "main"), os.path.join(TOP, "common"), os.path.join(TOP, "tests"), cjson]
    c = exe + ".cjson.o"  # one for each program, since several may be built at once
    flags = ["-std=c++17", "-O1", "-static", "-ftrapv", "-D_GLIBCXX_ASSERTIONS"] + (["-Wall", "-Wextra"] if warn else ["-w"]) + ["-I" + f for f in folders]
    env = dict(os.environ, TMP=WORK, TEMP=WORK)
    for command in ([cxx, "-x", "c", "-w", "-O1", "-c", os.path.join(cjson, "cJSON.c"), "-o", c], [cxx] + flags + sources + (OTHERS if others is None else others) + [c, "-o", exe]):
        done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True, env=env)
        if done.returncode or done.stdout:
            return done.stdout or "the compiler failed"
    return ""


def hold(path):
    """A lock on the file for as long as this process runs, or None if another one has it"""
    held = open(path, "a")
    try:
        if os.name == "nt":
            import msvcrt
            msvcrt.locking(held.fileno(), msvcrt.LK_NBLCK, 1)
        else:
            import fcntl
            fcntl.flock(held.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError:
        held.close()
        return None
    return held


HELD = []


def build_host(cxx="g++"):
    """Several mocks can run from one tree at once. Windows cannot write over a program that runs,
    so each takes one of 8 places, held for as long as it runs"""
    os.makedirs(WORK, exist_ok=True)
    for n in range(8):
        held = hold(os.path.join(WORK, "loop_host-%d.lock" % n))
        if not held:
            continue
        HELD.append(held)
        exe = os.path.join(WORK, "loop_host-%d.exe" % n)
        problem = build(cxx, [os.path.join(HERE, f) for f in ("loop_host.cpp", "loop_json.cpp")], exe)
        if problem:
            sys.exit(problem)
        return exe
    sys.exit("8 mocks run from this tree already")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--bugs", action="store_true")
    parser.add_argument("filter", nargs="?", default="")
    args = parser.parse_args()
    tests = [os.path.join(HERE, "loop_json_test.cpp"), os.path.join(HERE, "song_list_test.cpp"), os.path.join(HERE, "song_edit_test.cpp"), os.path.join(HERE, "song_random_test.cpp"), os.path.join(TOP, "tests", "main.cpp")]
    own = os.path.join(HERE, "loop_json.cpp")

    def run(source, name, what, instead=None):
        """instead: the file of OTHERS that source takes the place of, or None for loop_json.cpp"""
        exe = os.path.join(WORK, name + ".exe")
        others = [f for f in OTHERS if f != instead] if instead else None
        problem = build(args.cxx, tests + [source if not instead else own], exe, source == own, others if not instead else others + [source])
        if problem:
            sys.exit(problem)
        try:
            done = subprocess.run([exe] + ([what] if what else []), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True, timeout=60)
        except subprocess.TimeoutExpired:
            return 1, "it ran for more than 60 s"  # a planted endless loop
        return done.returncode, done.stdout

    code, text = run(own, "tests", args.filter if not args.bugs else "")
    if not args.bugs or code:
        print(text.rstrip())
        return code
    missed = tried = 0
    for number, (test, original, bug, *file) in enumerate(BUGS):
        if args.filter not in test:
            continue
        tried += 1
        path = os.path.join(TOP if file[0].startswith("common/") else HERE, *file[0].split("/")) if file else own
        with open(path, encoding="utf-8") as f:
            source = f.read()
        if source.count(original) != 1:
            sys.exit("bug %d (%s): found %d times: %s" % (number, test, source.count(original), original))
        planted = os.path.join(WORK, "bug.cpp")
        with open(planted, "w", encoding="utf-8") as f:
            f.write(source.replace(original, bug))
        code, text = run(planted, "bug%d" % number, test, path if file else None)
        missed += code == 0
        print("%s  %s: %s" % ("caught" if code else "MISSED", test, original.strip().splitlines()[0][:70]), flush=True)
    print("%d bugs planted, %d caught, %d missed" % (tried, tried - missed, missed))
    return 1 if missed or not tried else 0


if __name__ == "__main__":
    sys.exit(main())
