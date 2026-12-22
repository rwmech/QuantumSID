# psram_pages.py
# Description: counts the pages of the external memory that the image of the main board takes, and
#              stops the build when they are more than main_board/tests/rooms_test.cpp counts
# Status: complete
# Required: Python 3.7 or later. platformio.ini runs it after the build of every environment, it
#           checks only the main board's
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
"""python tools/psram_pages.py FIRMWARE.ELF [ROOMS_TEST.CPP]

With CONFIG_SPIRAM_XIP_FROM_PSRAM, ESP-IDF 5.4 copies the code (.text) and the constants (.rodata)
into the external memory at the start, each in whole MMU pages of 64 KB
(components/esp_psram/mmu_psram_flash.c). Whatever they take is not there for the rooms of the
loops. rooms_test.cpp counts with kImagePages of them: an image that takes more would leave less
free than that test says, so the build stops and names the line to change. Fewer pages only print.
"""
import os
import re
import struct
import sys

PAGE = 64 * 1024
WANTED = ("_instruction_reserved_start", "_instruction_reserved_end", "_rodata_reserved_start", "_rodata_reserved_end")


def symbols(data, names):
    """Values of these symbols of a 32 bit little endian ELF file, by its section headers"""
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError("this is not a 32 bit little endian ELF file")
    shoff, = struct.unpack_from("<I", data, 0x20)
    shentsize, shnum = struct.unpack_from("<HH", data, 0x2E)
    sections = [struct.unpack_from("<IIIIIIIIII", data, shoff + i * shentsize) for i in range(shnum)]
    found = {}
    for s in sections:
        if s[1] != 2:  # SHT_SYMTAB
            continue
        strings = sections[s[6]]
        for at in range(s[4], s[4] + s[5], 16):
            name_at, value = struct.unpack_from("<II", data, at)
            start = strings[4] + name_at
            name = data[start:data.index(b"\0", start)].decode("ascii", "replace")
            if name in names:
                found[name] = value
    missing = [n for n in names if n not in found]
    if missing:
        raise ValueError("the image has no " + ", ".join(missing))
    return found


def taken(start, end):
    """Pages from start to end, and the bytes left in the last. As mmu_psram_flash.c counts on the
    ESP32-S3: from the start of the page, and both segments start 0x20 into theirs"""
    size = end - start // PAGE * PAGE
    count = (size + PAGE - 1) // PAGE
    return count, count * PAGE - size


def pages(data):
    """taken() of the code and of the constants of this ELF file"""
    s = symbols(data, WANTED)
    return (taken(s["_instruction_reserved_start"], s["_instruction_reserved_end"]),
            taken(s["_rodata_reserved_start"], s["_rodata_reserved_end"]))


def counted(rooms_test):
    with open(rooms_test, encoding="utf-8") as f:
        m = re.search(r"constexpr int kImagePages = (\d+);", f.read())
    if not m:
        raise ValueError("%s has no line constexpr int kImagePages = N;" % rooms_test)
    return int(m.group(1))


def check(elf, rooms_test):
    with open(elf, "rb") as f:
        (code, code_left), (constants, constants_left) = pages(f.read())
    want = counted(rooms_test)
    print("psram_pages.py: the image takes %d pages of the external memory, %d of code (%d bytes left in the last)"
          " and %d of constants (%d bytes left), rooms_test.cpp counts %d" % (code + constants, code, code_left, constants,
                                                                               constants_left, want))
    if code + constants > want:
        print("psram_pages.py: set kImagePages in %s to %d and run main_board/tests/run.py rooms" % (rooms_test, code + constants))
        return False
    return True


if "Import" in globals():  # started by PlatformIO
    Import("env")  # noqa: F821

    if env.subst("$PIOENV") == "mainboard":  # noqa: F821
        project = env.subst("$PROJECT_DIR")  # noqa: F821
        test = os.path.join(project, "main_board", "tests", "rooms_test.cpp")

        def after_link(target, source, env):
            if not check(str(target[0]), test):
                env.Exit(1)

        env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", after_link)  # noqa: F821
elif __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    sys.exit(not check(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else os.path.join(here, "main_board", "tests", "rooms_test.cpp")))
