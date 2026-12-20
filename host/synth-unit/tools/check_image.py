# check_image.py
# Description: fails if the finished image contains a path of the computer it was built on
# Status: complete
# Required: Python 3.7 or later. platformio.ini runs it after every build
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
"""python tools/check_image.py IMAGE [IMAGE ...]

Looks for the folder of the repository, the home folder and PlatformIO's folder, with either kind
of slash and in any case. Such a path names the user of the computer, and images get published.
"""
import os
import re
import sys


def folders(project):
    """The places a path could come from. Worked out here, so that none of them is in the repository."""
    home = os.path.expanduser("~")
    return [os.path.abspath(os.path.join(project, "..", "..")), home,
            os.environ.get("PLATFORMIO_CORE_DIR") or os.path.join(home, ".platformio")]


def paths_in(image, project):
    with open(image, "rb") as f:
        data = f.read().replace(b"\\", b"/").lower()
    found = set()
    for folder in folders(project):
        start = folder.replace("\\", "/").rstrip("/").lower().encode("utf-8")
        if len(start) > 3:  # not the root of a disk
            found.update(m.group().decode("ascii", "replace") for m in re.finditer(re.escape(start) + rb"[ -~]*", data))
    return sorted(found)


def check(image, project):
    found = paths_in(image, project)
    for path in found:
        print("%s contains the path %s" % (os.path.basename(image), path))
    return not found


if "Import" in globals():  # started by PlatformIO
    Import("env")  # noqa: F821

    def after_build(target, source, env):
        image = str(target[0])
        if check(image, env.subst("$PROJECT_DIR")):
            print("No path of this computer in the image")
            return 0
        os.remove(image)  # or the next build would take it for a good one
        return 1

    env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", after_build)  # noqa: F821
elif __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    unit = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    sys.exit(not all([check(image, unit) for image in sys.argv[1:]]))
