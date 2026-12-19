# build.py
# Builds the RP2350 firmware with the tools PlatformIO has already installed.
# Usage, from any folder: python firmware/build.py [--clean] [--from-flash]
# --from-flash leaves code and tables in flash instead of copying them to RAM.
# Result: firmware/build/quantumsid.uf2 and a size report.
# Status: complete
# Required libraries: Python 3.7; ARM GCC, CMake and Ninja from PlatformIO; the
# pico-sdk submodule. Downloads nothing.
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BUILD = os.path.join(HERE, "build")
PACKAGES = os.environ.get("PLATFORMIO_PACKAGES_DIR") or os.path.join(
    os.path.expanduser("~"), ".platformio", "packages")
FLASH_SIZE = 2 * 1024 * 1024
RAM_START, RAM_SIZE = 0x20000000, 512 * 1024

sys.path.insert(0, os.path.join(HERE, "tools"))
import check_stack  # noqa: E402
import uf2  # noqa: E402


def tool(package, *parts):
    path = os.path.join(PACKAGES, package, *parts)
    for candidate in (path, path + ".exe"):
        if os.path.isfile(candidate):
            return candidate
    sys.exit("build: %s not found. Install it with PlatformIO, or set PLATFORMIO_PACKAGES_DIR." % path)


def run(*command):
    result = subprocess.run(command)
    if result.returncode:
        sys.exit(result.returncode)


def size_report(size_tool, elf, image_size, image_def, ram_note):
    listing = subprocess.run([size_tool, "-A", "-d", elf], stdout=subprocess.PIPE, check=True,
                             universal_newlines=True).stdout
    ram = 0
    for line in listing.splitlines():
        fields = line.split()
        if len(fields) == 3 and fields[1].isdigit() and fields[2].isdigit():
            name, size, address = fields[0], int(fields[1]), int(fields[2])
            if RAM_START <= address < RAM_START + RAM_SIZE and name != ".heap":
                ram = max(ram, address + size - RAM_START)
    print("flash  %7d of %7d bytes (%.1f%%)" % (image_size, FLASH_SIZE, 100.0 * image_size / FLASH_SIZE))
    print("RAM    %7d of %7d bytes (%.1f%%), %s" % (ram, RAM_SIZE, 100.0 * ram / RAM_SIZE, ram_note))
    print("boot   IMAGE_DEF at offset 0x%x, block loop closed" % image_def)


def main():
    unknown = set(sys.argv[1:]) - {"--clean", "--from-flash"}
    if unknown:
        sys.exit("build: unknown option %s" % ", ".join(sorted(unknown)))
    from_flash = "--from-flash" in sys.argv[1:]
    if "--clean" in sys.argv[1:]:
        shutil.rmtree(BUILD, ignore_errors=True)
    if not os.path.isfile(os.path.join(ROOT, "third_party", "pico-sdk", "pico_sdk_init.cmake")):
        sys.exit("build: pico-sdk is missing. Run: git submodule update --init third_party/pico-sdk, "
                 "then in that folder: git submodule update --init lib/tinyusb")
    cmake = tool("tool-cmake", "bin", "cmake")
    ninja = tool("tool-ninja", "ninja")
    size_tool = tool("toolchain-gccarmnoneeabi", "bin", "arm-none-eabi-size")

    run(sys.executable, os.path.join(HERE, "tools", "check_pio.py"))
    run(cmake, "-S", HERE, "-B", BUILD, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_MAKE_PROGRAM=" + ninja,
        "-DPICO_TOOLCHAIN_PATH=" + os.path.dirname(os.path.dirname(size_tool)),
        "-DPython3_EXECUTABLE=" + sys.executable,
        "-DQUANTUMSID_RUN_FROM_RAM=" + ("OFF" if from_flash else "ON"))
    run(cmake, "--build", BUILD)

    image = os.path.join(BUILD, "quantumsid")
    try:
        image_size, image_def = uf2.convert(image + ".bin", image + ".uf2", FLASH_SIZE)
    except uf2.ImageError as error:
        sys.exit("build: %s" % error)
    check_stack.check(tool("toolchain-gccarmnoneeabi", "bin", "arm-none-eabi-objdump"), image + ".elf")
    size_report(size_tool, image + ".elf", image_size, image_def, "apart from code" if from_flash else "code included")
    print("ready  " + os.path.relpath(image + ".uf2", ROOT))


if __name__ == "__main__":
    main()
