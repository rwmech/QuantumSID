# check_config.py
# Description: stops a build or an upload if the generated sdkconfig has another value than
#              sdkconfig.defaults and sdkconfig.defaults.<chip>
# Status: complete, tested on a PC by tests/run.py
# Required: Python 3.7 or later. platformio.ini runs it at the start of every run, after every
#           build and before every upload
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
"""python tools/check_config.py DEFAULTS GENERATED

ESP-IDF reads sdkconfig.defaults, and after it sdkconfig.defaults.<chip>, only for what the
generated sdkconfig (sdkconfig.esp32 or sdkconfig.esp32s3 under PlatformIO) does not have yet. A
generated file from an older build keeps its old values, and the image then quietly has, say, a
smaller main stack, no rollback of updates or no PSRAM. This compares them and names every
difference. The cure: delete the generated file and build again.

A change only to sdkconfig.defaults rebuilds nothing, so a check after the build alone would not
see it. That is why PlatformIO runs this at the start of every run as well, and before an upload.

Taken from check_config.py of the MIDI bridge, on its branch lane/midi and not on main yet, with
the file of the chip added.
"""
import os
import re
import sys

SET = re.compile(r"^(CONFIG_\w+)=(.*)$")
UNSET = re.compile(r"^# (CONFIG_\w+) is not set$")
TARGET = "CONFIG_IDF_TARGET"


def read(path):
    """Names with their values. A value of None stands for not set, as =n is written"""
    values = {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            m = SET.match(line)
            if m:
                values[m.group(1)] = None if m.group(2) == "n" else m.group(2)
                continue
            m = UNSET.match(line)
            if m:
                values[m.group(1)] = None
    return values


def wanted(defaults, have):
    """sdkconfig.defaults, and over it the file of the chip that the generated file was made for"""
    want = read(defaults)
    chip = (have.get(TARGET) or "").strip('"')
    if chip:
        own = defaults + "." + chip
        if os.path.exists(own):
            want.update(read(own))
    return want


def differences(defaults, generated):
    have = read(generated)
    if not have.get(TARGET):
        return ["%s does not say which chip it is for" % TARGET]
    found = []
    for name, value in wanted(defaults, have).items():
        if value is None:
            if have.get(name) is not None:
                found.append("%s should not be set, it is %s" % (name, have[name]))
        elif name not in have:
            found.append("%s is missing: not known, or something it depends on is off" % name)
        elif have[name] != value:
            found.append("%s is %s, should be %s" % (name, have[name] if have[name] is not None else "not set", value))
    return found


def check(defaults, generated):
    found = differences(defaults, generated)
    for line in found:
        print("%s: %s" % (os.path.basename(generated), line))
    if found:
        print("Delete %s and build again" % generated)
    return not found


if "Import" in globals():  # started by PlatformIO
    Import("env")  # noqa: F821

    def checked(env):
        project = env.subst("$PROJECT_DIR")
        generated = os.path.join(project, "sdkconfig." + env.subst("$PIOENV"))
        return check(os.path.join(project, "sdkconfig.defaults"), generated)

    def after_build(target, source, env):
        if not checked(env):
            return 1
        print("The generated sdkconfig has every value of sdkconfig.defaults")
        return 0

    # The builder of ESP-IDF has made or read the generated file before this script runs. On the
    # first build after a fresh checkout there is none yet, and the check after the build counts
    if os.path.exists(os.path.join(env.subst("$PROJECT_DIR"), "sdkconfig." + env.subst("$PIOENV"))):  # noqa: F821
        if not checked(env):  # noqa: F821
            env.Exit(1)  # noqa: F821
    env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", after_build)  # noqa: F821
    env.AddPreAction("upload", after_build)  # noqa: F821
elif __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(not check(sys.argv[1], sys.argv[2]))
