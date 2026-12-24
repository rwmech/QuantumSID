# crash.py
# Description: says in functions and lines where a board was when it crashed or got stuck
# Status: complete, tried with made-up traces only
# Required: Python 3.7 or later, and the Xtensa toolchain that PlatformIO installed for ESP-IDF
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
"""python tools/crash/crash.py STATS [FIRMWARE.ELF] [--addr2line PROGRAM] [--anyway]

STATS: a file with the answer of /api/stats of the board, or - to read it from the input.
FIRMWARE.ELF: .pio/build/.../firmware.elf of the very build that crashed. Another build of the same
commit has its functions elsewhere, so the tool compares the hash in the trace and stops.
--anyway goes on with an ELF file that does not fit. The names are guesses then.
"""
import argparse
import glob
import hashlib
import json
import os
import re
import subprocess
import sys

PSEUDO, ABORT, CUT = 1, 2, 4  # CrashRecord::Flag in host/esp32-web/main/crash_record.h
# Of ESP-IDF, esp_private/panic_reason.h
ESP_IDF = {1: "a debug exception or the end of a stack was hit", 2: "a double exception", 3: "a kernel exception", 4: "a coprocessor exception",
           5: "the interrupt watchdog: core 0 did not take interrupts for 300 ms", 6: "the interrupt watchdog: core 1 did not take interrupts for 300 ms",
           7: "code or data in flash or PSRAM was used while the cache was off"}
# Of the CPU, reason[] in ESP-IDF's panic_arch.c
CPU = {0: "an instruction that does not exist", 2: "code was fetched from where there is none", 3: "a load or store failed", 6: "a division by zero",
       9: "a load or store at an odd address", 20: "a jump to where no code can be", 28: "a read from an address that is not allowed",
       29: "a write to an address that is not allowed"}
# soc_reset_reason_t of both chips
RAW = {1: "power on", 3: "restart by the software", 5: "deep sleep", 7: "watchdog of timer group 0", 8: "watchdog of timer group 1", 9: "watchdog of the RTC",
       11: "watchdog of timer group 0 or 1, one core", 12: "restart by the software, one core", 13: "watchdog of the RTC, one core", 14: "core 1 by core 0", 15: "brown-out",
       16: "watchdog of the RTC, whole chip", 17: "watchdog of timer group 1, one core", 18: "super watchdog", 19: "clock glitch", 21: "USB serial", 22: "USB JTAG", 23: "power glitch"}


def number(n, end=1 << 32):
    return type(n) is int and 0 <= n < end


def checked(stats):
    """The board in the answer of /api/stats. Whoever sent that may have sent anything"""
    def need(good, what):
        if not good:
            raise ValueError("this is not the answer of /api/stats: %s is missing or of another kind" % what)

    need(isinstance(stats, dict), "the whole of it")
    board = stats.get("board", stats)
    need(isinstance(board, dict), "board")
    need(isinstance(board.get("restart", ""), str), "board.restart")
    reset = board.get("reset")
    need(isinstance(reset, dict) and number(reset.get("reason")), "board.reset")
    raw = reset.get("raw")
    need(isinstance(raw, list) and len(raw) == 2 and all(map(number, raw)), "board.reset.raw")
    if "sensor" in board:
        s = board["sensor"]
        need(isinstance(s, dict) and number(s.get("missed")) and number(s.get("longest")), "board.sensor")
    trace = board.get("trace")
    if trace is not None:
        need(isinstance(trace, dict), "trace")
        for name in ("build", "elf"):
            need(isinstance(trace.get(name), str), "trace." + name)
        for name in ("cause", "flags"):
            need(number(trace.get(name)), "trace." + name)
        need(number(trace.get("uptime"), 1 << 64), "trace.uptime")
        cores = trace.get("cores")
        need(isinstance(cores, list) and cores, "trace.cores")
        need(number(trace.get("core"), len(cores)), "trace.core")
        for c in cores:
            need(isinstance(c, dict) and isinstance(c.get("task", ""), str) and number(c.get("pc")) and
                 isinstance(c.get("calls"), list) and all(map(number, c["calls"])), "a core in trace.cores")
    return board


def plain(text):
    """With everything but plain characters written out, so that nothing in it steers the terminal"""
    return "".join(c if " " <= c <= "~" else c.encode("unicode_escape").decode("ascii") for c in text)


def what_restarted(raw, trace):
    """From the reason of core 0 and whether the panic handler left something. The timeouts are
    those of ESP-IDF 5.4.0: esp_system/panic.c, port/soc/*/system_internal.c, the bootloader's 9 s"""
    if raw in (3, 12):
        return "The panic handler ran to its end and restarted the board." if trace else \
            "The firmware restarted itself, or crashed before the panic handler could store anything."
    if raw == 8 or raw == 17:
        return "The interrupt watchdog had to reset the chip, because the panic handler was not reached."
    if raw in (7, 11):
        return "The panic handler started and got stuck for 1 s" + (" after it had stored this." if trace else ", before it had stored anything.")
    if raw in (9, 13, 16):
        return "The panic handler had stored this, and then it or the restart after it got stuck." if trace else \
            "No crash was stored: the bootloader took longer than 9 s, or a restart that the firmware asked for got stuck for 1 s."
    if raw in (1, 15, 18, 23):
        return "The power was gone or too low."
    return "Reset by something else."


def cause(trace):
    if trace["flags"] & ABORT:
        return "the firmware gave up itself: abort(), assert() or a stack that ran over"
    names = ESP_IDF if trace["flags"] & PSEUDO else CPU
    return names.get(trace["cause"], "unknown") + " (%s %d)" % ("cause of ESP-IDF" if trace["flags"] & PSEUDO else "EXCCAUSE", trace["cause"])


def places(trace):
    """[(core, task, addresses)] with the core that crashed first"""
    cores = [(n, c.get("task", ""), [a for a in [c["pc"]] + c["calls"] if a]) for n, c in enumerate(trace["cores"])]
    return sorted(cores, key=lambda c: c[0] != trace["core"])


def packages():
    return os.path.join(os.environ.get("PLATFORMIO_CORE_DIR") or os.path.join(os.path.expanduser("~"), ".platformio"), "packages")


def find_addr2line():
    # All of them read the ELF file of either chip. The newest folder last
    found = sorted(glob.glob(os.path.join(packages(), "toolchain-xtensa*", "bin", "xtensa-*-elf-addr2line*")))
    return found[-1] if found else ""


def shorter(line):
    """Without the folders of this computer, so that it can be passed on"""
    return re.sub(r"(?:[A-Za-z]:)?[\\/][^:]*?[\\/](?=(?:components|host|common|engine|third_party)[\\/])", "", line)


def lines(program, elf, addresses):
    """{address: text} by addr2line, with what was inlined"""
    out = {}
    for address in dict.fromkeys(addresses):
        done = subprocess.run([program, "-pfiC", "-e", elf, "0x%08x" % address], stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)
        if done.returncode:
            raise ValueError("addr2line: " + " ".join(done.stderr.split()))
        out[address] = [shorter(line.strip()) for line in done.stdout.splitlines()]
    return out


def report(stats, elf="", program="", anyway=False):
    board = checked(stats)
    reset, trace = board["reset"], board.get("trace")
    raw = reset["raw"]
    out = ["Last restart: %s" % (board.get("restart") or "nothing special"),
           "Reasons of the chip: core 0 %d, %s. Core 1 %d, %s. ESP-IDF says %s" % (raw[0], RAW.get(raw[0], "unknown"), raw[1], RAW.get(raw[1], "unknown"), reset["reason"]),
           what_restarted(raw[0], trace)]
    if "sensor" in board:
        s = board["sensor"]
        out.append("Temperature sensor since this start: %d answers did not come, the slowest that came took %d us" % (s["missed"], s["longest"]))
    if not trace:
        return out + ["There is no trace of a crash."]
    when = "in the first second or before app_main()"
    if trace["uptime"]:
        when = "after %d h %d min %d s" % (trace["uptime"] // 3600, trace["uptime"] // 60 % 60, trace["uptime"] % 60)
    out += ["", "Firmware %s, ELF file %s..., %s" % (trace["build"] or "unknown", trace["elf"], when),
            "Core %d: %s" % (trace["core"], cause(trace))]
    if trace["flags"] & CUT:
        out.append("It crashed again while this was stored, so something may be missing.")
    named = {}
    if elf:
        with open(elf, "rb") as f:
            have = hashlib.sha256(f.read()).hexdigest()
        if not trace["elf"] or not have.startswith(trace["elf"]):
            if not anyway:
                raise ValueError("this ELF file has the hash %s..., the board ran %s. It is not the build that crashed" % (have[:9], trace["elf"] or "an unknown one"))
            out.append("This is not the ELF file of that build, so the names are guesses.")
        named = lines(program or find_addr2line(), elf, [a for _, _, some in places(trace) for a in some])
    for core, task, some in places(trace):
        out += ["", "Core %d, task %s" % (core, task or "unknown")]
        if not some:
            out.append("  where it was is not known")
        for a in some:
            text = named.get(a, [])
            if text and text[0].startswith("??") and a < 0x40060000:
                text = ["in the ROM of the chip"]
            out.append("  0x%08x  %s" % (a, text[0] if text else ""))
            out += ["              " + t for t in text[1:]]
    return [line.rstrip() for line in out]


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("stats")
    p.add_argument("elf", nargs="?", default="")
    p.add_argument("--addr2line", default="")
    p.add_argument("--anyway", action="store_true")
    a = p.parse_args()
    if a.elf and not (a.addr2line or find_addr2line()):
        sys.exit("no addr2line found, name it with --addr2line")
    try:
        if a.stats == "-":
            text = sys.stdin.read()
        else:
            with open(a.stats, encoding="utf-8") as f:
                text = f.read()
        try:
            stats = json.loads(text)
        except (ValueError, RecursionError) as e:
            raise ValueError("this is not the answer of /api/stats, which is JSON: %s" % e)
        said = [plain(line) for line in report(stats, a.elf, a.addr2line, a.anyway)]
    except (OSError, ValueError) as e:
        sys.exit("crash.py: " + plain(str(e)))
    print("\n".join(said))


if __name__ == "__main__":
    main()
