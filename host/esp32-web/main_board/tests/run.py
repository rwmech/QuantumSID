# run.py
# Description: builds and runs the PC tests of the main board, or proves that they can fail
# Status: complete, add a line to BUGS with every new test
# Required: Python 3.7 or later and a C++17 g++
# Usage: python main_board/tests/run.py [--bugs] [--cxx g++] [name filter]
#
# --bugs plants one bug at a time in a copy and checks that the named test goes red. Nothing
# in the source tree is changed. Work files go to .pio/main_tests.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import glob
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
MINE = os.path.dirname(HERE)
PROJECT = os.path.dirname(MINE)
TOP = os.path.dirname(os.path.dirname(PROJECT))
WORK = os.path.join(PROJECT, ".pio", "main_tests")
SOURCES = ["conductor.cpp", "knobs.cpp"]
OTHERS = [os.path.join(PROJECT, "main", "mapping.cpp"), os.path.join(TOP, "tests", "main.cpp")]

C, K, T = "conductor.cpp", "knobs.cpp", "clock.h"
# (test that must fail, file in main_board/, original text, text with the bug)
BUGS = [
    ("a_new_unit_waits_until_somebody_adds_it", C, "const band::Welcome later = {0,", "const band::Welcome later = {1,"),
    ("one_that_is_quiet_is_no_longer_found", C, "f.used = f.used && now - f.heard < ms(kUnitGoneMs);", ""),
    ("a_band_has_eight_places", C, "            return Result::Full;", "            return Result::Ok;"),
    ("units_are_known_again_after_a_restart", C, "if (kept.magic != Kept::kMagic) {", "if (false) {"),
    ("a_unit_that_restarts_is_back_at_once", C, "        u->arrivals.restart();\n", ""),
    ("away_and_back", C, "if (now - u.heard > ms(kUnitGoneMs)) {", "if (false) {"),
    ("one_that_says_bye_is_away_at_once", C, "        if (decode(f.content, f.len, bye)) {",
     "        if (!decode(f.content, f.len, bye)) {"),
    ("one_that_says_bye_is_away_at_once", C, "    if (u->left) {", "    if (false) {"),
    ("a_stranger_with_our_number_is_told_so", C, "encode(Bye{BYE_UNKNOWN}, content())", "encode(Bye{BYE_LEAVING}, content())"),
    ("forgetting_a_unit_tells_it", C, "band::Bye{band::BYE_REMOVED}", "band::Bye{band::BYE_UNKNOWN}"),
    ("a_band_next_door_is_left_alone", C, "    if (f.band != band_) {", "    if (false) {"),
    ("a_key_goes_out_at_once", C, "    u->keys.add(msg, len, now);\n    pump(*u, now);", "    u->keys.add(msg, len, now);"),
    ("a_key_goes_out_at_once", C, " && (p.played & ~band::PLAYED_RADIO)", ""),
    ("choosing_another_lets_go_of_everything", C, "        before->keys.let_go();\n", ""),
    ("choosing_another_lets_go_of_everything", C, "        if (!owned(channel, d1)) {", "        if (false) {"),
    ("next_skips_those_who_are_away", C, "if (unit_[n].used && unit_[n].here) {", "if (unit_[n].used) {"),
    ("a_key_that_became_a_knob_still_ends", C, "if (!owned(channel, d1)) {", "if (used || !owned(channel, d1)) {"),
    ("an_unplugged_keyboard_holds_nothing", C, "    if (u && u->here) {\n        u->keys.let_go();", "    if (u && u->here) {"),
    ("everything_off_reaches_everybody", C, "            u.keys.add(off, sizeof off, now);", "            (void)off;"),
    ("a_page_that_comes_late_is_not_taken_twice", C, "page.first != u.have", "false"),
    ("the_list_of_settings_comes_in_pages", C, "(u.asks % kMostAsks ? kAskUs : kRestUs)", "1000000000"),
    ("a_list_that_never_ends_is_cut_off", C, "std::min<int>(u.total, kMostRows);", "std::min<int>(u.total, 200);"),
    ("the_page_sets_a_value", C, "value < 0 || value > r->steps", "value < 0"),
    ("a_lost_value_is_sent_again", C, "                r.dirty = true;\n", ""),
    ("a_press_counts_once_and_never_late", C, "r.presses += now - u.pressed_at < kPressUs;", "r.presses += 1;"),
    ("what_the_unit_changes_is_shown", C, "            r->value = value;\n            r->changed_at = now;",
     "            r->value = value;"),
    ("a_whole_other_sound_makes_the_page_ask_again", C, "if (recent > kMostChanged) {", "if (false) {"),
    ("a_knob_is_not_dropped_by_the_answers_to_itself", C, "if (now < r->held_until) {", "if (false) {"),
    ("a_knob_for_one_unit_works_while_another_plays", C, "    } else if (used) {\n        return;\n    }", "    }"),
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
    ("nonsense_from_the_radio_does_no_harm", C, "std::min<int>(u.total, kMostRows);", "u.total;"),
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
    ("a_unit_that_is_away_is_left_alone", K, "if (!out.about(k.place, k.setting, s)) {", "if (!out.about(k.place, k.setting, s) && false) {"),
    ("a_knob_for_the_tempo", K, "k.target == Target::Tempo ? 60 : 0", "k.target == Target::Tempo ? 90 : 0"),
    ("learning_takes_the_next_thing", K, "if (candidate_ != number || candidate_channel_ != channel) {", "if (false) {"),
    ("learning_takes_the_next_thing", K, "run(slot, pos, out, true);", "(void)slot;"),
    ("one_knob_can_move_several_things", K, "    if (of_source >= kMaxPerSource) {\n        return Added::TooMany;\n    }\n    if (stays",
     "    if (stays"),
    ("there_is_room_for_64", K, "if (stays >= kMaxKnobs) {", "if (count_ >= kMaxKnobs) {"),
    ("stored_nonsense_is_put_right_or_left_out", K, "|| k.low >= k.high", ""),
    ("names_of_targets", K, "t = static_cast<Target>(i);", "t = Target::Unit;"),
]


def remove(path):
    """A virus scanner can hold a fresh file for a moment, and Windows then refuses to delete it."""
    for _ in range(50):
        try:
            return os.remove(path)
        except PermissionError:
            time.sleep(0.1)
    os.remove(path)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--bugs", action="store_true")
    parser.add_argument("filter", nargs="?", default="")
    args = parser.parse_args()
    os.makedirs(WORK, exist_ok=True)

    def run(command, limit=None):
        try:
            done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True, timeout=limit)
        except subprocess.TimeoutExpired:
            return 1, "took too long"
        return done.returncode, done.stdout

    def build(source, name, mine=MINE, warn=True):
        out = os.path.join(WORK, name + ".o")
        folders = [mine, HERE, os.path.join(PROJECT, "main"), os.path.join(TOP, "common"), os.path.join(TOP, "tests")]
        code, text = run([args.cxx, "-std=c++17", "-O1"] + (["-Wall", "-Wextra"] if warn else ["-w"])
                         + ["-I" + f for f in folders] + ["-c", source, "-o", out])
        if code or text:
            print(text)
        return None if code else out

    def link(objects, name):
        exe = os.path.join(WORK, name + ".exe")
        code, text = run([args.cxx, "-static"] + objects + ["-o", exe])
        if code:
            sys.exit(text)
        return exe

    tests = sorted(glob.glob(os.path.join(HERE, "*_test.cpp")))
    mine = [os.path.join(MINE, s) for s in SOURCES]
    common = [os.path.join(TOP, "common", s) for s in ("band_protocol.cpp", "qsid_crc.cpp", "qsid_instrument.cpp")]
    objects = {f: build(f, "t_" + os.path.basename(f)) for f in mine + OTHERS + common + tests}
    if None in objects.values():
        return 1
    exe = link(list(objects.values()), "tests")
    if not args.bugs:
        code, text = run([exe] + ([args.filter] if args.filter else []))
        print(text.rstrip())
        return code

    missed = tried = 0
    for number, (test, name, original, bug) in enumerate(BUGS):
        if args.filter not in test and args.filter not in name:
            continue
        tried += 1
        code, text = run([exe, test])
        if code:
            sys.exit("%s must pass without a bug first:\n%s" % (test, text))
        with open(os.path.join(MINE, name), encoding="utf-8") as f:
            source = f.read()
        if source.count(original) != 1:
            sys.exit("bug %d (%s): found %d times in %s: %s" % (number, test, source.count(original), name, original))
        # A header next to a source is found first, so all of them go along
        folder = os.path.join(WORK, "bug")
        os.makedirs(folder, exist_ok=True)
        for f in glob.glob(os.path.join(MINE, "*.h")) + mine:
            shutil.copy(f, folder)
        with open(os.path.join(folder, name), "w", encoding="utf-8") as f:
            f.write(source.replace(original, bug))
        swapped = dict(objects)
        for f in mine + tests if name.endswith(".h") else [os.path.join(MINE, name)]:
            planted = os.path.join(folder, os.path.basename(f)) if f in mine else f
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
