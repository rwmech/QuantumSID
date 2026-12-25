# check_wraps.py
# Description: stops the build when the image can still get to a function of ESP-IDF that one of
#              ours takes the place of
# Status: complete
# Required: Python 3.7 or later. platformio.ini of all three firmwares runs it after the build
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
"""python tools/check_wraps.py FIRMWARE.ELF [FIRMWARE.ELF ...]

The linker option --wrap=NAME sends calls of NAME to __wrap_NAME. It says nothing if NAME is gone
in another ESP-IDF, and it leaves a call alone that is in the same source file as NAME. The linker
drops a function that nobody calls. So the image itself is the proof:

- __wrap_temp_sensor_get_raw_value is in it, or on another chip nothing of the sensor is, and
  temp_sensor_get_raw_value, which waits without a limit, is not (see main/chip_sensor.cpp)
- temp_sensor_sync_tsens_idx, which tells the function above its range, is not in it either. Only
  the driver of the sensor calls it, so an image without the driver has not even ours
- __wrap_esp_panic_handler is in it, in internal memory (see main/crash_trace.cpp). Where that is the
  image says itself, because each chip has it elsewhere
- __wrap_mem_malloc is in the image of the main board, known by its stage::start(). Without it what
  the web page is sent takes the internal memory (see main/net_memory.cpp). mem_malloc itself stays:
  ours calls it
"""
import struct
import sys

REPLACED = ("temp_sensor_get_raw_value", "temp_sensor_sync_tsens_idx")
PANIC = "__wrap_esp_panic_handler"
NETWORK = "__wrap_mem_malloc"
MAIN_BOARD = "_ZN5stage5startEv"
INTERNAL = ("_iram_text_start", "_iram_text_end")  # of ESP-IDF's linker script, for both chips


def symbols(data):
    """{name: address} of what this 32 bit little endian ELF file has"""
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        raise ValueError("this is not a 32 bit little endian ELF file")
    shoff, = struct.unpack_from("<I", data, 0x20)
    shentsize, shnum = struct.unpack_from("<HH", data, 0x2E)
    sections = [struct.unpack_from("<IIIIIIIIII", data, shoff + i * shentsize) for i in range(shnum)]
    found = {}
    for s in sections:
        if s[1] != 2:  # SHT_SYMTAB
            continue
        names = sections[s[6]][4]
        for at in range(s[4], s[4] + s[5], 16):
            name, value, _, _, _, section = struct.unpack_from("<IIIBBH", data, at)
            if section:  # defined here
                found[data[names + name:data.index(b"\0", names + name)].decode("ascii", "replace")] = value
    return found


def wrong(found, original_too=False):
    """What is not as it has to be, in words. original_too: the image for the fault test calls the
    function of ESP-IDF on purpose"""
    out = []
    sensor = "temperature_sensor_power_acquire" in found
    if sensor and "__wrap_" + REPLACED[0] not in found:
        out.append("__wrap_%s is missing, so the sensor is read by ESP-IDF or not at all" % REPLACED[0])
    for name in REPLACED:
        if name in found and not original_too:
            out.append("something still calls %s of ESP-IDF" % name)
    if MAIN_BOARD in found and NETWORK not in found:
        out.append("%s is missing, so what the network sends takes the internal memory" % NETWORK)
    unknown = [name for name in INTERNAL if name not in found]
    if PANIC not in found:
        out.append("%s is missing, so a crash leaves no trace" % PANIC)
    elif unknown:
        out.append("%s is missing, so nothing says whether %s is in the internal memory" % (" and ".join(unknown), PANIC))
    elif not found[INTERNAL[0]] <= found[PANIC] < found[INTERNAL[1]]:
        out.append("%s is at 0x%08x, outside of the internal memory" % (PANIC, found[PANIC]))
    return out


def check(path):
    try:
        with open(path, "rb") as f:
            found = symbols(f.read())
    except (OSError, ValueError, IndexError, struct.error) as e:
        print("check_wraps.py: %s can not be read as an ELF file, it may be cut off: %s" % (path, e))
        return False
    # Only the image for the fault test has this one
    out = wrong(found, "fault_test_image" in found)
    for line in out:
        print("check_wraps.py: " + line)
    if not out:
        print("check_wraps.py: the sensor, the panic handler and on the main board the network go through our functions")
    return not out


if "Import" in globals():  # started by PlatformIO
    Import("env")  # noqa: F821

    def after_link(target, source, env):
        if not check(str(target[0])):
            env.Exit(1)

    env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", after_link)  # noqa: F821
elif __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    sys.exit(0 if all([check(path) for path in sys.argv[1:]]) else 1)
