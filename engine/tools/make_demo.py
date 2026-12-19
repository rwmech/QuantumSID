#!/usr/bin/env python3
"""
File: make_demo.py
Description: Builds the demo tune: assembles demo_player.asm, adds the song
  below, and writes the PSID as a C++ array to engine/demo_tune.cpp. The music
  is original. It shows a filter sweep, pulse width modulation, an arpeggio and
  drums that share one voice with the chords.
Status: complete
Required libraries: none (Python 3.7 or newer)
Usage: python3 engine/tools/make_demo.py [--sid demo.sid]

Copyright (C) 2026 Robert Mech
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import pathlib
import re
import struct

HERE = pathlib.Path(__file__).resolve().parent
OUTPUT = HERE.parent / "demo_tune.cpp"

LOAD = 0x1000
SPEED = 6    # frames per row: 125 beats per minute with 4 rows to a beat
ROWS = 32    # rows per pattern, two bars
PAL_CLOCK = 985248

# ---------------------------------------------------------------------------
# Instruments
# ---------------------------------------------------------------------------

# The sound of each frame: (control register, note). The note is in semitones
# from the one played, or fixed if it is a name. ("loop", n) repeats from line n.
TRI, SAW, PULSE, NOISE = 0x11, 0x21, 0x41, 0x81


def chord(*offsets):
    return [(PULSE, n) for n in offsets] + [("loop", 0)]


# name: attack/decay, sustain/release, pulse start (0: runs on), pulse step,
# vibrato, frames
INSTRUMENTS = {
    "minor": (0x09, 0xA8, 0x06, 0x30, 0, chord(0, 3, 7)),
    "major": (0x09, 0xA8, 0x06, 0x30, 0, chord(0, 4, 7)),
    "seventh": (0x09, 0xA8, 0x06, 0x30, 0, chord(0, 4, 7, 10)),
    "kick": (0x08, 0x00, 0, 0, 0,
             [(NOISE, "C-6"), (PULSE, "G-3"), (TRI, "C-3"), (TRI, "G-2"), (TRI, "D-2"),
              (TRI, "A-1"), (TRI, "F-1"), ("loop", 6)]),
    "snare": (0x09, 0x00, 0, 0, 0,
              [(NOISE, "A-5"), (PULSE, "A-3"), (PULSE, "E-3"), (NOISE, "C-6"),
               (NOISE, "A-5"), (NOISE, "F-5"), ("loop", 5)]),
    "hat": (0x04, 0x00, 0, 0, 0, [(NOISE, "F#7"), (NOISE, "A#7"), ("loop", 1)]),
    "bass": (0x0A, 0x87, 0x08, 0x20, 0, [(PULSE, 12), (SAW, 0), ("loop", 1)]),
    "drone": (0x3A, 0xC9, 0x04, 0x18, 0, [(SAW, 0), (PULSE, 0), ("loop", 0)]),
    "lead": (0x1A, 0xA9, 0, 0x48, 1, [(PULSE, 0), ("loop", 0)]),
    "pad": (0x8B, 0xCB, 0, 0x28, 1, [(PULSE, 0), ("loop", 0)]),
}

# ---------------------------------------------------------------------------
# Song, in C minor. A pattern is a list of "note:rows", "-:rows" for a rest and
# "@name" to change the instrument.
# ---------------------------------------------------------------------------


def drums(first, second, fill=False):
    """A bar of drums with a chord stab between the hits, for two chords."""
    def bar(chord_name, last):
        kind, note = chord_name
        stab = f"@{kind} {note}:2 "
        return (f"@kick C-3:2 {stab}@snare C-3:2 {stab}@kick C-3:2 @kick C-3:1 @hat C-3:1 "
                + ("@snare C-3:1 C-3:1 C-3:2" if last else f"@snare C-3:2 {stab}"))
    return bar(first, False) + " " + bar(second, fill)


def bass(first, second):
    def bar(root):
        up = octave(root, 1)
        return f"{root}:2 {root}:1 {root}:1 {up}:2 {root}:2 {root}:2 {up}:1 {root}:1 {up}:2 {root}:2"
    return "@bass " + bar(first) + " " + bar(second)


def octave(note, by):
    return note[:2] + str(int(note[2]) + by)


PATTERNS = {
    "silence": "-:32",
    "hats": "@hat " + " ".join(["C-3:2 C-3:1 C-3:1"] * 8),
    "hats2": "@hat " + " ".join(["C-3:2 C-3:1 C-3:1"] * 6)
             + " @snare C-3:2 C-3:2 C-3:1 C-3:1 C-3:1 C-3:1",
    "drumsA1": drums(("minor", "C-4"), ("major", "G#3")),
    "drumsA2": drums(("minor", "F-3"), ("seventh", "G-3")),
    "drumsA3": drums(("minor", "F-3"), ("seventh", "G-3"), fill=True),
    "drumsB1": drums(("major", "D#4"), ("major", "A#3")),
    "bassA1": bass("C-2", "G#1"),
    "bassA2": bass("F-1", "G-1"),
    "bassB1": bass("D#2", "A#1"),
    "leadA1": "@lead C-5:3 G-4:3 D#5:2 D-5:6 C-5:2 G#4:3 C-5:3 A#4:2 G-4:8",
    "leadA2": "@lead F-4:3 G#4:3 C-5:2 F-5:4 D#5:2 D-5:2 D-5:3 B-4:3 G-4:2 B-4:4 D-5:4",
    "leadA3": "@lead D#5:3 D-5:3 C-5:2 G-5:6 F-5:2 D#5:3 C-5:3 G#4:2 A#4:4 C-5:4",
    "leadA4": "@lead F-5:2 G-5:2 G#5:4 G-5:2 F-5:2 D#5:4 D-5:6 D#5:2 D-5:4 B-4:4",
    "leadB1": "@lead G-5:4 A#5:2 G-5:2 F-5:4 D#5:4 D-5:4 F-5:2 D-5:2 A#4:8",
    "leadB2": "@lead C-5:2 D-5:2 D#5:2 F-5:2 G#5:4 G-5:4 F-5:3 D#5:3 D-5:2 G-5:8",
    "leadB3": "@lead A#5:6 G-5:2 D#5:4 G-5:4 F-5:6 D-5:2 F-5:4 A#5:4",
    "leadB4": "@lead G#5:3 G-5:3 F-5:2 D#5:4 C-5:4 B-4:6 D-5:2 G-5:8",
    "droneC": "@drone C-2:16 C-2:8 D#2:8",
    "droneG": "@drone F-1:16 G-1:16",
    "chordsC": "@minor C-4:8 C-4:8 @major G#3:8 G#3:8",
    "chordsG": "@minor F-3:8 F-3:8 @seventh G-3:8 G-3:4 @snare C-3:2 C-3:1 C-3:1",
    "padC": "@pad G-4:16 D#5:16",
    "padG": "@pad G#4:16 B-4:16",
}

# Filter programs: mode and volume, resonance and routing, start (high byte of
# the cutoff, 0 to carry on), lowest, highest, step per frame in 1/256.
LOW, BAND = 0x10, 0x20
FILTERS = {
    "open up": (LOW | 15, 0xF2, 0x06, 0x05, 0x78, 0x48),
    "go on": (LOW | 15, 0xF2, 0, 0x05, 0x78, 0x48),
    "groove": (LOW | 15, 0xC2, 0, 0x10, 0x60, 0xD8),
    "wide": (LOW | 15, 0x92, 0, 0x18, 0x90, 0x120),
    "all": (LOW | BAND | 15, 0xF7, 0x90, 0x0C, 0x91, 0xA0),
    "all on": (LOW | BAND | 15, 0xF7, 0, 0x0C, 0x91, 0xA0),
}

# Voice 1, voice 2, voice 3, filter.
SONG = [
    ("hats", "bassA1", "silence", "open up"),
    ("hats2", "bassA2", "silence", "go on"),
    ("drumsA1", "bassA1", "silence", "groove"),  # the song loops to here
    ("drumsA3", "bassA2", "silence", "groove"),
    ("drumsA1", "bassA1", "leadA1", "groove"),
    ("drumsA2", "bassA2", "leadA2", "groove"),
    ("drumsA1", "bassA1", "leadA3", "groove"),
    ("drumsA3", "bassA2", "leadA4", "groove"),
    ("drumsB1", "bassB1", "leadB1", "wide"),
    ("drumsA2", "bassA2", "leadB2", "wide"),
    ("drumsB1", "bassB1", "leadB3", "wide"),
    ("drumsA3", "bassA2", "leadB4", "wide"),
    ("chordsC", "droneC", "padC", "all"),
    ("chordsG", "droneG", "padG", "all on"),
]
SONG_LOOP = 2

# ---------------------------------------------------------------------------
# Notes
# ---------------------------------------------------------------------------

NAMES = ["C-", "C#", "D-", "D#", "E-", "F-", "F#", "G-", "G#", "A-", "A#", "B-"]
LAST_NOTE = 0x5F


def note_number(name):
    """C-0 is 1, since 0 is a rest."""
    number = 1 + NAMES.index(name[:2]) + 12 * int(name[2])
    if not 1 <= number <= LAST_NOTE:
        raise ValueError(f"note {name} is out of range")
    return number


def frequency(number):
    hertz = 440.0 * 2 ** ((number - note_number("A-4")) / 12)
    return min(65535, round(hertz * 2 ** 24 / PAL_CLOCK))


# ---------------------------------------------------------------------------
# A small 6502 assembler: labels, "name = value", .byte, and the instructions
# and addressing modes the player uses
# ---------------------------------------------------------------------------

IMPLIED = {"clc": 0x18, "sec": 0x38, "dex": 0xCA, "dey": 0x88, "inx": 0xE8, "iny": 0xC8,
           "pha": 0x48, "pla": 0x68, "rts": 0x60, "tax": 0xAA, "tay": 0xA8, "txa": 0x8A,
           "tya": 0x98}
BRANCHES = {"bpl": 0x10, "bmi": 0x30, "bcc": 0x90, "bcs": 0xB0, "bne": 0xD0, "beq": 0xF0}
# imm, zp, zpx, zpy, abs, absx, absy, (zp),y, accumulator
MODES = ["imm", "zp", "zpx", "zpy", "abs", "absx", "absy", "indy", "acc"]
OPCODES = {
    "adc": (0x69, 0x65, 0x75, None, 0x6D, 0x7D, 0x79, 0x71, None),
    "and": (0x29, 0x25, 0x35, None, 0x2D, 0x3D, 0x39, 0x31, None),
    "cmp": (0xC9, 0xC5, 0xD5, None, 0xCD, 0xDD, 0xD9, 0xD1, None),
    "cpx": (0xE0, 0xE4, None, None, 0xEC, None, None, None, None),
    "dec": (None, 0xC6, 0xD6, None, 0xCE, 0xDE, None, None, None),
    "inc": (None, 0xE6, 0xF6, None, 0xEE, 0xFE, None, None, None),
    "jmp": (None, None, None, None, 0x4C, None, None, None, None),
    "jsr": (None, None, None, None, 0x20, None, None, None, None),
    "lda": (0xA9, 0xA5, 0xB5, None, 0xAD, 0xBD, 0xB9, 0xB1, None),
    "ldx": (0xA2, 0xA6, None, 0xB6, 0xAE, None, 0xBE, None, None),
    "ldy": (0xA0, 0xA4, 0xB4, None, 0xAC, 0xBC, None, None, None),
    "lsr": (None, 0x46, 0x56, None, 0x4E, 0x5E, None, None, 0x4A),
    "sbc": (0xE9, 0xE5, 0xF5, None, 0xED, 0xFD, 0xF9, 0xF1, None),
    "sta": (None, 0x85, 0x95, None, 0x8D, 0x9D, 0x99, 0x91, None),
    "stx": (None, 0x86, None, 0x96, 0x8E, None, None, None, None),
}


class Assembler:
    def __init__(self, origin, symbols):
        self.origin = origin
        self.symbols = dict(symbols)

    def value(self, text):
        """The number an expression stands for, or None if it is not known yet."""
        text = re.sub(r"\$([0-9a-fA-F]+)", r"0x\1", text.strip())
        names = set(re.findall(r"\b[A-Za-z_]\w*", re.sub(r"0x[0-9a-fA-F]+", "", text)))
        if any(n not in self.symbols for n in names):
            return None
        return eval(text, {"__builtins__": {}}, self.symbols)  # our own source only

    def operand(self, text):
        if text == "a":
            return "acc", None
        if text.startswith("#"):
            return "imm", text[1:]
        if re.fullmatch(r"\(.*\),y", text):
            return "indy", text[1:-3]
        index = ""
        if text[-2:] in (",x", ",y"):
            index = text[-1]
            text = text[:-2]
        known = self.value(text)
        short = known is not None and known < 256
        return ("zp" if short else "abs") + index, text

    def assemble(self, source):
        for final in (False, True):
            out = bytearray()
            for number, line in enumerate(source.splitlines(), 1):
                try:
                    out += self.line(line.split(";")[0].rstrip(), len(out), final)
                except (ValueError, TypeError, KeyError, IndexError) as error:
                    raise SystemExit(f"demo_player.asm line {number}: {line}\n{error!r}")
        return bytes(out)

    def line(self, text, at, final):
        here = self.origin + at
        label = re.match(r"(\w+):", text)
        if label:
            if final and self.symbols[label[1]] != here:
                raise ValueError("label moved between the passes")
            self.symbols[label[1]] = here
            text = text[label.end():]
        text = text.strip()
        if not text:
            return b""
        define = re.fullmatch(r"(\w+)\s*=\s*(.+)", text)
        if define:
            self.symbols[define[1]] = self.value(define[2])
            return b""
        word, _, rest = text.partition(" ")
        rest = rest.strip()
        if word == ".byte":
            return bytes(int(self.value(v)) for v in rest.split(","))
        if word in IMPLIED:
            return bytes([IMPLIED[word]])
        if word in BRANCHES:
            target = self.value(rest)
            if target is None and not final:
                return b"\0\0"
            distance = target - (here + 2)
            if final and not -128 <= distance <= 127:
                raise ValueError("branch too far")
            return bytes([BRANCHES[word], distance & 0xFF])
        mode, expression = self.operand(rest)
        opcode = OPCODES[word][MODES.index(mode)]
        if opcode is None and mode.startswith("zp"):
            mode = "abs" + mode[2:]
            opcode = OPCODES[word][MODES.index(mode)]
        if opcode is None:
            raise ValueError("no such addressing mode")
        if mode == "acc":
            return bytes([opcode])
        value = self.value(expression)
        if value is None:
            if final:
                raise ValueError("unknown name")
            value = 0
        if mode.startswith("abs"):
            return bytes([opcode]) + struct.pack("<H", value)
        if not 0 <= value <= 255:
            raise ValueError("value does not fit a byte")
        return bytes([opcode, value])


# ---------------------------------------------------------------------------
# Putting it together
# ---------------------------------------------------------------------------

# Variables of the player and their sizes. They follow the code and are not part
# of the file.
VARIABLES = [("tick", 1), ("rows", 1), ("songpos", 1), ("temp", 1), ("wave", 1), ("flo", 1),
             ("fhi", 1), ("fclo", 1), ("fchi", 1), ("fdown", 1), ("fstep", 2), ("fbottom", 1),
             ("ftop", 1), ("length", 3), ("duration", 3), ("instr", 3), ("note", 3),
             ("gate", 3), ("wavepos", 3), ("vib", 3), ("vibtime", 3), ("pulselo", 3),
             ("pulsehi", 3), ("pstep", 3), ("pdown", 3), ("streamlo", 3), ("streamhi", 3)]


def encode_pattern(name, text):
    out = bytearray()
    names = list(INSTRUMENTS)
    total = 0
    length = None
    for word in text.split():
        if word.startswith("@"):
            out.append(0x60 + names.index(word[1:]))
            continue
        note, rows = word.split(":")
        if int(rows) != length:
            length = int(rows)
            out.append(0x80 + length)
        out.append(0 if note == "-" else note_number(note))
        total += length
    if total != ROWS:
        raise SystemExit(f"pattern {name} has {total} rows, it needs {ROWS}")
    return bytes(out)


def song_tables():
    """All data the player reads, as a list of (label, bytes), without the
    pattern addresses."""
    waves, notes, starts = bytearray(), bytearray(), []
    for frames in (i[5] for i in INSTRUMENTS.values()):
        start = len(waves)
        starts.append(start)
        for control, note in frames:
            if control == "loop":
                waves.append(0xFF)
                notes.append(start + note)
            else:
                waves.append(control)
                notes.append(0x80 | note_number(note) if isinstance(note, str) else note)
    instruments = list(INSTRUMENTS.values())
    filters = list(FILTERS.values())
    names = list(PATTERNS)
    numbers = [frequency(n) if n else 0 for n in range(128)]
    tables = [
        ("freqlo", bytes(n & 255 for n in numbers)),
        ("freqhi", bytes(n >> 8 for n in numbers)),
        ("wavetab", bytes(waves)), ("notetab", bytes(notes)), ("iwave", bytes(starts)),
        ("iad", bytes(i[0] for i in instruments)), ("isr", bytes(i[1] for i in instruments)),
        ("ipulse", bytes(i[2] for i in instruments)), ("istep", bytes(i[3] for i in instruments)),
        ("ivib", bytes(i[4] for i in instruments)),
        ("fmode", bytes(f[0] for f in filters)), ("froute", bytes(f[1] for f in filters)),
        ("fstart", bytes(f[2] for f in filters)), ("fmin", bytes(f[3] for f in filters)),
        ("fmax", bytes(f[4] for f in filters)), ("fsteplo", bytes(f[5] & 255 for f in filters)),
        ("fstephi", bytes(f[5] >> 8 for f in filters)),
    ]
    for voice in range(3):
        tables.append((f"order{voice + 1}", bytes(names.index(row[voice]) for row in SONG)))
    tables.append(("orderf", bytes(list(FILTERS).index(row[3]) for row in SONG)))
    return tables


def build():
    tables = song_tables()
    patterns = [encode_pattern(name, text) for name, text in PATTERNS.items()]
    size = sum(n for _, n in VARIABLES)
    symbols = {"SPEED": SPEED, "ROWS": ROWS, "SONG_LENGTH": len(SONG),
               "SONG_LOOP": SONG_LOOP, "VARS_SIZE": size}
    source = (HERE / "demo_player.asm").read_text(encoding="utf-8")

    # The first run gives the size of the code, the second one the real addresses.
    # Until then every table counts as unknown, so absolute addressing is used.
    far = {label: 0xFFF0 for label, _ in tables + VARIABLES + [("vars", 0)]}
    far.update(patternlo=0xFFF0, patternhi=0xFFF0)
    length = len(Assembler(LOAD, {**symbols, **far}).assemble(source))

    data = bytearray()
    at = LOAD + length
    for label, content in tables:
        symbols[label] = at + len(data)
        data += content
    starts = []
    first = at + len(data) + 2 * len(patterns)
    for pattern in patterns:
        starts.append(first)
        first += len(pattern)
    symbols["patternlo"] = at + len(data)
    data += bytes(s & 255 for s in starts)
    symbols["patternhi"] = at + len(data)
    data += bytes(s >> 8 for s in starts)
    data += b"".join(patterns)

    end = at + len(data)
    symbols["vars"] = end
    for label, count in VARIABLES:
        symbols[label] = end
        end += count
    code = Assembler(LOAD, symbols).assemble(source)
    if len(code) != length:
        raise SystemExit("the code changed size between the runs")
    return code + bytes(data)


def psid(program):
    def text(value):
        return value.encode("latin-1").ljust(32, b"\0")
    flags = 1 << 2 | 2 << 4  # PAL, 8580
    return (b"PSID" + struct.pack(">HHHHHHHI", 2, 0x7C, LOAD, LOAD, LOAD + 3, 1, 1, 0)
            + text("Quantum Drift") + text("Robert Mech") + text("2026 Robert Mech")
            + struct.pack(">HBBH", flags, 0, 0, 0) + program)


HEADER = """/*
 * File: demo_tune.cpp
 * Description: The demo tune as a PSID file. Made by engine/tools/make_demo.py:
 *   change the song there and run it again, do not edit this file.
 * Status: generated
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "demo_tune.h"

namespace qsid {

const uint8_t kDemoTune[] = {
%s
};

const size_t kDemoTuneSize = sizeof(kDemoTune);

}  // namespace qsid
"""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--sid", help="also write the tune as a .sid file")
    args = parser.parse_args()
    tune = psid(build())
    if args.sid:
        pathlib.Path(args.sid).write_bytes(tune)
    lines = ["    " + " ".join(f"0x{b:02X}," for b in tune[i:i + 12])
             for i in range(0, len(tune), 12)]
    # Bytes, because write_text() turns \n into \r\n on Windows, and can be told
    # not to only since Python 3.10.
    OUTPUT.write_bytes((HEADER % "\n".join(lines)).encode("utf-8"))
    seconds = len(SONG) * ROWS * SPEED / 50
    print(f"{len(tune)} bytes, {seconds:.0f} seconds before it loops")


if __name__ == "__main__":
    main()
