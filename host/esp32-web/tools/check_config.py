# check_config.py
# Description: stops the build, and an upload, if the generated sdkconfig has another value than sdkconfig.defaults
# Status: complete
# Required: Python 3.7 or later. platformio.ini runs it on every run of PlatformIO
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
"""python tools/check_config.py DEFAULTS [MORE_DEFAULTS ...] GENERATED

ESP-IDF reads sdkconfig.defaults only for what the generated sdkconfig (sdkconfig.esp32s3 or
sdkconfig.mainboard under PlatformIO) does not have yet. A generated file from an older build keeps
its old values, and the image then quietly has, say, a smaller main stack or no rollback of
updates. This compares them and names every difference. The cure: delete the generated file and
build again.

With several defaults files a later one wins, as in ESP-IDF. Which ones an environment reads is
custom_sdkconfig_defaults in platformio.ini, and it has to agree with CMakeLists.txt.

The first version is host/midi-unit/tools/check_config.py. This one also runs when nothing is
built again, and before an upload, because it checks while PlatformIO reads its scripts: by then
ESP-IDF has written the generated file.
"""
import os
import re
import sys

SET = re.compile(r"^(CONFIG_\w+)=(.*)$")
UNSET = re.compile(r"^# (CONFIG_\w+) is not set$")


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


def differences(defaults, generated):
    want = {}
    for path in defaults:
        want.update(read(path))
    have = read(generated)
    found = []
    for name, value in want.items():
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

    project = env.subst("$PROJECT_DIR")  # noqa: F821
    names = env.GetProjectOption("custom_sdkconfig_defaults", "sdkconfig.defaults").split()  # noqa: F821
    defaults = [os.path.join(project, n) for n in names]
    generated = os.path.join(project, "sdkconfig." + env.subst("$PIOENV"))  # noqa: F821
    targets = set(COMMAND_LINE_TARGETS)  # noqa: F821
    # Not for what cleans up or changes the settings, as those are the ways out
    if not targets & {"clean", "cleanall", "fullclean", "menuconfig"}:
        if not os.path.isfile(generated):
            sys.stderr.write("check_config.py: %s was not written by ESP-IDF\n" % generated)
            env.Exit(1)  # noqa: F821
        if not check(defaults, generated):
            env.Exit(1)  # noqa: F821
        print("check_config.py: %s has every value of %s" % (os.path.basename(generated), " and ".join(names)))
elif __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    sys.exit(not check(sys.argv[1:-1], sys.argv[-1]))
