# check_image.py
# Description: fails if the finished image contains a path of the computer it was built on
# Status: complete
# Required: Python 3.7 or later. platformio.ini runs it after every build
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
"""python tools/check_image.py IMAGE [IMAGE ...]

Looks for the folder of the repository, the home folder and PlatformIO's folder, with either kind
of slash, and on Windows in any case. Such a path names the user of the computer, and images get
published. Only whole folder names at the start of a path count: with the repository in /src, the
".../src/newlib/..." of the toolchain is not a finding.
"""
import os
import re
import sys


def folders(project):
    """The places a path could come from. Worked out here, so that none of them is in the repository."""
    home = os.path.expanduser("~")
    return [os.path.abspath(os.path.join(project, "..", "..")), home,
            os.environ.get("PLATFORMIO_CORE_DIR") or os.path.join(home, ".platformio")]


def paths_in(data, places):
    data = data.replace(b"\\", b"/")
    found = set()
    for folder in places:
        start = folder.replace("\\", "/").rstrip("/").encode("utf-8")
        if not start or start.endswith(b":"):  # the root of a disk
            continue
        drive = start[1:2] == b":"
        # A drive letter starts a path wherever it stands, as in -IC:/. A slash only does if no
        # name is in front of it
        pattern = (b"" if drive else rb"(?<![\w.~+/-])") + re.escape(start) + rb"(?![\w.~+-])[ -~]*"
        found.update(m.group().decode("ascii", "replace")
                     for m in re.finditer(pattern, data, re.IGNORECASE if drive else 0))
    return sorted(found)


def check(image, project):
    with open(image, "rb") as f:
        found = paths_in(f.read(), folders(project))
    for path in found:
        print("%s contains the path %s" % (os.path.basename(image), path))
    return not found


if "Import" in globals():  # started by PlatformIO
    Import("env")  # noqa: F821

    def after_build(target, source, env):
        if not check(str(target[0]), env.subst("$PROJECT_DIR")):
            return 1
        print("No path of this computer in the image")
        return 0

    env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", after_build)  # noqa: F821
elif __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    unit = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    sys.exit(not all([check(image, unit) for image in sys.argv[1:]]))
