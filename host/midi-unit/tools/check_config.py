# check_config.py
# Description: fails the build if the generated sdkconfig has another value than sdkconfig.defaults
# Status: complete
# Required: Python 3.7 or later. platformio.ini runs it with every build and upload
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
"""python tools/check_config.py DEFAULTS GENERATED

ESP-IDF reads sdkconfig.defaults only for what the generated sdkconfig (sdkconfig.esp32s3 under
PlatformIO) does not have yet. A generated file from an older build keeps its old values, and the
image then quietly has, say, a smaller main stack or no rollback of updates. This compares the two
and names every difference. The cure: delete the generated file and build again.

The file works in any ESP-IDF project of PlatformIO, as a line in platformio.ini:
    extra_scripts = post:tools/check_config.py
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
    want = read(defaults)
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

    def places(env):
        project = env.subst("$PROJECT_DIR")
        return os.path.join(project, "sdkconfig.defaults"), os.path.join(project, "sdkconfig." + env.subst("$PIOENV"))

    def checked(target, source, env):
        defaults, generated = places(env)
        if not check(defaults, generated):
            return 1
        print("The generated sdkconfig has every value of sdkconfig.defaults")
        return 0

    # At once, with every pio run, upload included: a change to sdkconfig.defaults alone may rebuild
    # nothing, and the old image would be flashed. On the very first build the file comes later,
    # so it is checked again after the image and before an upload
    first_defaults, first_generated = places(env)  # noqa: F821
    if os.path.exists(first_generated) and not check(first_defaults, first_generated):
        env.Exit(1)  # noqa: F821
    env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", checked)  # noqa: F821
    env.AddPreAction("upload", checked)  # noqa: F821
elif __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    sys.exit(not check(sys.argv[1], sys.argv[2]))
