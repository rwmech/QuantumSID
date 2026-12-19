# run.py
# Builds and runs the PC tests of the firmware, then plants the bug that each one
# is for and checks that it goes red.
# Usage, from any folder: python firmware/tests/run.py [--cxx path/to/g++]
# Status: complete
# Required libraries: Python 3.7; any C++17 compiler that takes GCC's options
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FIRMWARE = os.path.dirname(HERE)
ROOT = os.path.dirname(FIRMWARE)
WORK = os.path.join(FIRMWARE, "build", "tests")
TESTS = ["core1_crash", "core0_crash", "overload", "names"]
COPIED = ["audio_out.h", "fault.cpp", "fault.h", "overload_guard.h", "sound_names.cpp", "sound_names.h",
          "status_led.h"]
CLAIM = "if (claimed.exchange(true, std::memory_order_acq_rel)) wait_for_reset();"

# Test, file, the text that is there, and the bug to put in its place.
BUGS = [
    ("core1_crash", "fault.cpp", CLAIM, "claimed.store(true);"),
    ("core0_crash", "fault.cpp", CLAIM, "claimed.store(true);"),
    ("core1_crash", "fault.cpp", "get_core_num() << 4", "0u << 4"),
    ("core1_crash", "fault.cpp", "return claimed.load(std::memory_order_acquire);", "return false;"),
    ("overload", "overload_guard.h", "late_for_us_ = 0;\n            return false;", "return false;"),
    ("overload", "overload_guard.h", "std::min(work_us - block_us_, slack_us_), slack_us_)", "0u, slack_us_)"),
    ("names", "sound_names.cpp", "number > 127", "number > 255"),
    ("names", "sound_names.cpp", "lower(text[length]) == lower(name[length])", "text[length] == name[length]"),
]


def build(cxx, name, change=None):
    """Compiles a copy of the sources, with one bug in it if asked."""
    folder = os.path.join(WORK, name)
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    for file_name in COPIED:
        with open(os.path.join(FIRMWARE, "src", file_name), encoding="utf-8") as source:
            text = source.read()
        if change and change[0] == file_name:
            if text.count(change[1]) != 1:
                sys.exit("run: %s no longer has '%s' once: update BUGS" % (file_name, change[1]))
            text = text.replace(change[1], change[2])
        with open(os.path.join(folder, file_name), "w", encoding="utf-8") as copy:
            copy.write(text)
    program = os.path.join(folder, "test.exe")
    common = os.path.join(ROOT, "common")
    command = [cxx, "-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-static", "-I" + folder,
               "-I" + os.path.join(HERE, "stand_ins"), "-I" + common, os.path.join(HERE, "test_firmware.cpp"),
               os.path.join(folder, "fault.cpp"), os.path.join(folder, "sound_names.cpp"),
               os.path.join(common, "qsid_presets.cpp"), os.path.join(common, "qsid_instrument.cpp"), "-o", program]
    # Compilers put their own temporary files there too.
    if subprocess.run(command, env=dict(os.environ, TMP=folder, TEMP=folder, TMPDIR=folder)).returncode:
        sys.exit("run: the tests do not build")
    return program


def main():
    cxx = "g++"
    if "--cxx" in sys.argv:
        cxx = sys.argv[sys.argv.index("--cxx") + 1]
    program = build(cxx, "good")
    for test in TESTS:
        if subprocess.run([program, test]).returncode:
            sys.exit("run: %s failed" % test)
    for number, (test, *change) in enumerate(BUGS):
        result = subprocess.run([build(cxx, "bug%d" % number, change), test], stdout=subprocess.PIPE,
                                universal_newlines=True)
        if result.returncode != 1:
            sys.exit("run: %s does not notice '%s'" % (test, change[2]))
        print("run: %-11s notices '%s'" % (test, change[2].split("\n")[0]))
    print("run: %d tests pass, %d planted bugs noticed" % (len(TESTS), len(BUGS)))


if __name__ == "__main__":
    main()
