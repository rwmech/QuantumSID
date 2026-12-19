#!/usr/bin/env python3
"""
File: mutate.py
Description: Proves the tests can fail. Plants one bug at a time in a copy of
  the source, builds it, and checks that the named test goes red. Nothing in
  the source tree is changed. Work files go to build/mutants.
Status: complete, add a line to BUGS with every new test
Required libraries: none (Python 3.8 or newer, and a C++17 g++)
Usage: python3 tests/mutate.py [--cxx g++] [name filter]

Copyright (C) 2026 Robert Mech
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
WORK = ROOT / "build" / "mutants"
INCLUDES = ["common", "engine", "third_party/resid16"]
FLAGS = ["-std=c++17", "-O1", "-w"]
SECONDS = 120

# (test that must fail, file, original text, text with the bug)
BUGS = [
    ("crc_known", "common/qsid_crc.cpp", "0x1021, 0x2042", "0x1021, 0x2043"),
    ("crc_known", "common/qsid_crc.cpp", "uint32_t c = ~crc;", "uint32_t c = crc;"),
    ("frame_known", "common/qsid_crc.h", "kCrc16Init = 0xFFFF", "kCrc16Init = 0x0000"),
    ("cobs_known", "common/qsid_frame.cpp", "(code == 0xFF && i + 1 < len)", "code == 0xFF"),
    ("cobs_rejects", "common/qsid_frame.cpp", "if (run > len - r) return 0;", ""),
    ("cobs_rejects", "common/qsid_frame.cpp", "if (b == 0) return 0;", ""),
    ("round_trip", "common/qsid_frame.cpp", "if (code != 0xFF && r < len)", "if (code != 0xFF)"),
    ("encoder_refuses", "common/qsid_frame.cpp", "len > kMaxPayload ||", ""),
    ("encoder_refuses", "common/qsid_frame.cpp", "out_size < len + 6", "out_size < len + 5"),
    ("resyncs", "common/qsid_frame.cpp", "  overflow_ = false;\n  // Extra", "  // Extra"),
    ("resyncs", "common/qsid_frame.cpp", "if (encoded == 0) return false;", ""),
    ("single_bit", "common/qsid_frame.cpp",
     "crc16(buf_, n - 2) == get_u16(buf_ + n - 2)", "true"),
    ("decoder_fuzz", "common/qsid_frame.cpp", "if (fill_ < sizeof(buf_))", "if (true)"),
    ("payload_layouts", "common/qsid_protocol.cpp", "put_u32(out + 13, in.flash_size)",
     "put_u32(out + 12, in.flash_size)"),
    ("tables_are_sane", "common/qsid_instrument.cpp", "OSC_AT(n, sync)", "OSC_AT(n, ring)"),
    ("right_member", "common/qsid_instrument.cpp", "((n) - 1) * sizeof(Oscillator)",
     "(3 - (n)) * sizeof(Oscillator)"),
    ("range_checked", "common/qsid_instrument.cpp", "v < f.min || v > f.max", "v > f.max"),
    ("random_blobs", "common/qsid_instrument.cpp",
     "if (value > field.max) value = field.max;", ""),
    ("names_are", "common/qsid_instrument.cpp", "if (n == kNameSize) return false;", ""),
    ("presets", "common/qsid_presets.cpp", '"Bright Piano"', '"Piano"'),
    ("presets", "common/qsid_presets.cpp", "{FILTER_HIGH, 1500", "{FILTER_NONE, 1500"),
    ("key_range", "common/qsid_instrument.cpp", "part.key_low <= part.key_high", "true"),

    # The filter: the old step order with the new limit, the old limit, and steps
    # that are too long.
    ("stable_at_the_highest", "third_party/resid16/filter.h",
     "        Vbp -= (w0_delta_t*Vhp >> 14);\n        Vlp -= (w0_delta_t*Vbp >> 14);",
     "        sound_sample old = Vbp; Vbp -= (w0_delta_t*Vhp >> 14);\n"
     "        Vlp -= (w0_delta_t*old >> 14);"),
    ("moves_the_sound", "third_party/resid16/filter.cc",
     "2*pi*16000*1.048576); // QuantumSID: was 4000", "2*pi*4000*1.048576);"),
    ("fast_path_matches", "third_party/resid16/filter.h",
     "cycle_count delta_t_flt = 8;", "cycle_count delta_t_flt = 11;"),
    ("prepared_attack", "third_party/resid16/sid.cc", "  e.rate_counter = 0;\n", ""),
    ("prepared_attack", "third_party/resid16/sid.cc", "    e.envelope_counter = 0xfe;", ""),
    ("reset_is_silent", "third_party/resid16/sid.cc",
     "extfilt.Vlp = extfilt.Vhp = filter.output();", ""),
    ("mute_keeps", "engine/sid_chip.cpp", "value = control_to_chip(reg / 7);", "{}"),

    ("decimal", "engine/cpu6502.h", "if (low > 9) low += 6;", "if (low > 10) low += 6;"),
    ("undocumented_pairs", "engine/cpu6502.h",
     "case 0xD7: compare(a, modify<&Cpu6502::dec>(zpx()))",
     "case 0xD7: compare(a, modify<&Cpu6502::dec>(zpy()))"),
    ("length_and_cycles", "engine/cpu6502.h",
     "if (((address ^ base) & 0xFF00) != 0) cycles++;", ""),
    ("indirect_jump", "engine/cpu6502.h",
     "((at & 0xFF00) | ((at + 1) & 0xFF))", "(at + 1)"),

    ("rejects_bad", "engine/psid.cpp", "offset < header || ", ""),
    ("header_fuzz", "engine/psid.cpp",
     "if (size - offset > 0x10000u - tune.load) return false;", ""),
    ("rsid_rules", "engine/psid.cpp", "if (tune.load < 0x07E8 || ", "if ("),
    ("call_rates", "engine/c64.cpp", "setup.ntsc ? 263u : 312u", "setup.ntsc ? 262u : 310u"),
    ("chip_detection", "engine/c64.cpp", "sid_sync(cycles - 1);", "sid_sync(cycles);"),
    ("chip_detection", "engine/c64.cpp", "LateWrite{cycles, reg, value}",
     "LateWrite{target_, reg, value}"),
    ("second_sid", "engine/c64.cpp", "if (!other_sid(address)) write_sid", "write_sid"),
    ("nmi_samples", "engine/c64.cpp", "if (nmi && !nmi_level_) nmi_pending_ = true;", ""),
    ("chained_timers", "engine/c64.cpp", "b.chained && a_times <= b.counter",
     "b.chained && a_times < b.counter"),
    ("broken_tunes", "engine/player.cpp",
     "if (quiet_cycles_ > kStuckCycles) return false;", ""),
    ("environment", "engine/player.cpp", "static_cast<uint8_t>(song_ - 1)",
     "static_cast<uint8_t>(song_)"),
]


def sources():
    found = []
    for pattern in ("common/*.cpp", "engine/*.cpp", "third_party/resid16/*.cc", "tests/*.cpp"):
        found += sorted(ROOT.glob(pattern))
    return found


def compile_one(cxx, source, output, includes):
    command = [cxx, *FLAGS, *(f"-I{i}" for i in includes), "-c", str(source), "-o", str(output)]
    return subprocess.run(command, capture_output=True, text=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("filter", nargs="?", default="")
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    includes = [ROOT / i for i in INCLUDES]

    objects = {}
    for source in sources():
        key = source.relative_to(ROOT).as_posix()
        objects[key] = WORK / (key.replace("/", "_") + ".o")
        built = compile_one(args.cxx, source, objects[key], includes)
        if built.returncode != 0:
            sys.exit(f"{key} does not build:\n{built.stderr}")

    def link_and_run(object_list, test):
        program = WORK / "mutant.exe"
        linked = subprocess.run(
            [args.cxx, "-static", *map(str, object_list), "-o", str(program)],
            capture_output=True, text=True)
        if linked.returncode != 0:
            return None, linked.stderr
        try:
            ran = subprocess.run([str(program), test], capture_output=True, text=True,
                                 timeout=SECONDS)
        except subprocess.TimeoutExpired:
            return 1, "ran too long"
        return ran.returncode, ran.stdout

    survived = 0
    tried = 0
    known_good = set()
    for number, (test, name, original, bug) in enumerate(BUGS):
        if args.filter not in test and args.filter not in name:
            continue
        tried += 1
        if test not in known_good:
            code, text = link_and_run(objects.values(), test)
            if code != 0:
                sys.exit(f"{test} must pass without a bug first:\n{text}")
            known_good.add(test)
        text = (ROOT / name).read_text(encoding="utf-8")
        if original not in text:
            sys.exit(f"bug {number} ({test}): text not found in {name}: {original}")
        folder = WORK / str(number)
        folder.mkdir(exist_ok=True)
        # A quoted include looks next to the including file first, so a changed
        # header needs a copy of everything. A changed source is built alone.
        header = name.endswith(".h")
        if header:
            for part in INCLUDES + ["tests"]:
                if (ROOT / part).is_dir():
                    shutil.copytree(ROOT / part, folder / part, dirs_exist_ok=True)
        mutant = folder / name
        mutant.parent.mkdir(parents=True, exist_ok=True)
        mutant.write_text(text.replace(original, bug, 1), encoding="utf-8")
        own = [folder / i for i in INCLUDES] if header else [(ROOT / name).parent]
        swapped = dict(objects)
        problem = ""
        for key in list(objects) if header else [name]:
            swapped[key] = folder / (pathlib.Path(key).name + ".o")
            built = compile_one(args.cxx, folder / key, swapped[key],
                                own if header else own + includes)
            if built.returncode != 0:
                problem = built.stderr
                break
        code = None
        if not problem:
            code, problem = link_and_run(swapped.values(), test)
        if code is None:
            print(f"BROKEN   {test}: the planted bug does not build: {bug!r}\n{problem[:600]}")
            survived += 1
        elif code == 0:
            print(f"MISSED   {test}: {name}: {original!r} -> {bug!r}")
            survived += 1
        else:
            print(f"caught   {test}: {original.strip()[:60]!r}")
    print(f"{tried} bugs planted, {tried - survived} caught, {survived} missed")
    return 1 if survived or not tried else 0


if __name__ == "__main__":
    sys.exit(main())
