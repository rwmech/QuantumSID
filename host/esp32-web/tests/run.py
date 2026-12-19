# run.py
# Description: builds and runs the PC tests of the web player, or proves that they can fail
# Status: complete, add a line to BUGS with every new test
# Required: Python 3.7 or later, a C++17 g++, and cJSON from ESP-IDF, found where PlatformIO put it
# Usage: python tests/run.py [--bugs] [--cxx g++] [--cjson folder] [name filter]
#
# --bugs plants one bug at a time in a copy and checks that the named test goes red. Nothing
# in the source tree is changed. Work files go to .pio/tests.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import glob
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
TOP = os.path.dirname(os.path.dirname(PROJECT))
WORK = os.path.join(PROJECT, ".pio", "tests")
MAIN = os.path.join(PROJECT, "main")
SOURCES = []
FLAGS = ["-std=c++17", "-O1"]

# (test that must fail, file in main/, original text, text with the bug)
BUGS = [
    ("wire_counts_everything_that_waits", "timing.h", "free_at_ = std::max(free_at_, now) +", "free_at_ = now +"),
    ("wire_stays_bounded_in_a_flood", "timing.h", "if (waiting(now) > ahead)", "if (false)"),
    ("one_byte_now_and_then_is_not_enough", "timing.h", "return now < until_;", "return true;"),
    ("a_header_that_drips_ends_too", "timing.h", "void arrived(int64_t now) { last_ = now; }", "void arrived(int64_t) {}"),
    ("normal_requests_have_the_time_they_need", "timing.h", "|| now - last_ > kPause", ""),
    ("stored_order_is_used", "order.h", "std::sort(rank.begin(), rank.end());", ""),
    ("order_with_gaps_and_repeats", "order.h", "uint64_t(1) << 32 | ids[i]", "0"),
    ("order_of_2000_tunes_is_cheap", "order.h", "            from[at] = static_cast<uint16_t>(at);\n            at = next;",
     "            for (size_t k = 0; k < n; k++) list[at] = list[next];\n            from[at] = static_cast<uint16_t>(at);\n"
     "            at = next;"),
]


def find_cjson():
    home = os.path.expanduser("~").replace("\\", "/")
    found = glob.glob(home + "/.platformio/packages/framework-espidf*/components/json/cJSON")
    return found[0] if found else ""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("--cjson", default=find_cjson())
    parser.add_argument("--bugs", action="store_true")
    parser.add_argument("filter", nargs="?", default="")
    args = parser.parse_args()
    if not os.path.isfile(os.path.join(args.cjson, "cJSON.c")):
        sys.exit("cJSON.c not found, name its folder with --cjson")
    os.makedirs(WORK, exist_ok=True)

    def run(command):
        done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
        return done.returncode, done.stdout

    def build(source, name, first=(), warn=True):
        """Compiles one file. `first` are folders searched before main/."""
        out = os.path.join(WORK, name + ".o")
        folders = list(first) + [MAIN, os.path.join(HERE, "stub"), os.path.join(TOP, "common"),
                                 os.path.join(TOP, "tests"), args.cjson]
        language = ["-x", "c", "-w"] if source.endswith(".c") else FLAGS + (["-Wall", "-Wextra"] if warn else ["-w"])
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

    main_files = [os.path.join(MAIN, s) for s in SOURCES if os.path.isfile(os.path.join(MAIN, s))]
    test_files = sorted(glob.glob(os.path.join(HERE, "*_test.cpp")))
    fixed = [os.path.join(args.cjson, "cJSON.c"), os.path.join(TOP, "tests", "main.cpp")]
    fixed += sorted(glob.glob(os.path.join(TOP, "common", "*.cpp")))
    objects = {f: build(f, os.path.basename(f)) for f in fixed + main_files + test_files}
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
        with open(os.path.join(MAIN, name), encoding="utf-8") as f:
            source = f.read()
        if source.count(original) != 1:
            sys.exit("bug %d (%s): found %d times in %s: %s" % (number, test, source.count(original), name, original))
        folder = os.path.join(WORK, "bug")
        os.makedirs(folder, exist_ok=True)
        for old in glob.glob(os.path.join(folder, "*")):
            os.remove(old)
        planted = os.path.join(folder, name)
        with open(planted, "w", encoding="utf-8") as f:
            f.write(source.replace(original, bug))
        swapped = dict(objects)
        # A changed header is found before the one in main/ by the tests, which name it alone
        touched = test_files if name.endswith(".h") else [os.path.join(MAIN, name)]
        for f in touched:
            swapped[f] = build(planted if f not in test_files else f, "bug_" + os.path.basename(f), [folder], False)
        if None in swapped.values():
            sys.exit("bug %d (%s) does not build" % (number, test))
        code, text = run([link(list(swapped.values()), "bug%d" % number), test])
        os.remove(os.path.join(WORK, "bug%d.exe" % number))
        missed += code == 0
        print("%s  %s: %s" % ("caught" if code else "MISSED", test, original.strip().splitlines()[0][:70]))
    print("%d bugs planted, %d caught, %d missed" % (tried, tried - missed, missed))
    return 1 if missed or not tried else 0


if __name__ == "__main__":
    sys.exit(main())
