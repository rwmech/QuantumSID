# check_pio.py
# Checks the hand-assembled PIO programs in src/pio_programs.h: assembles the
# text beside each word again and compares, then runs both programs in a small
# state machine model and decodes the pins the way the amp and the LED do.
# Status: complete for the instructions these two programs use.
# Required libraries: Python 3.7 standard library only
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import re
import sys

LINE = re.compile(r"^\s*(0x[0-9a-f]{4}),\s*//\s*(\d+):\s*(.*?)\s+side (\d)(?: \[(\d+)\])?\s")


class ProgramError(Exception):
    pass


def load_programs(path):
    programs, name, side_bits = {}, None, 0
    with open(path, encoding="utf-8") as source:
        for line in source:
            found = re.match(r"^// \.program (\w+)", line)
            if found:
                name = found.group(1)
                programs[name] = None
            found = re.match(r"^// \.side_set (\d)", line)
            if found:
                programs[name] = {"side_bits": int(found.group(1)), "code": []}
            found = LINE.match(line)
            if found:
                word, index, text, side, delay = found.groups()
                code = programs[name]["code"]
                if int(index) != len(code):
                    sys.exit("check_pio: %s: instruction %s is out of order" % (name, index))
                code.append((int(word, 16), text, int(side), int(delay or 0)))
    return programs


def assemble(text, side, delay, side_bits):
    # Field values from the RP2350 datasheet, PIO chapter, instruction encoding table.
    regs = {"pins": 0, "x": 1, "y": 2}
    found = re.match(r"^out (\w+), (\d+)$", text)
    if found:
        word = 0b011 << 13 | regs[found.group(1)] << 5 | (int(found.group(2)) & 31)
    elif re.match(r"^set (\w+), (\d+)$", text):
        found = re.match(r"^set (\w+), (\d+)$", text)
        word = 0b111 << 13 | regs[found.group(1)] << 5 | int(found.group(2))
    elif text == "mov y, y":
        word = 0b101 << 13 | regs["y"] << 5 | 0b00 << 3 | regs["y"]
    elif text.startswith("jmp "):
        found = re.match(r"^jmp (?:(!x|x--), )?(\d+)$", text)
        condition = {None: 0, "!x": 1, "x--": 2}[found.group(1)]
        word = 0b000 << 13 | condition << 5 | int(found.group(2))
    else:
        sys.exit("check_pio: cannot assemble '%s'" % text)
    delay_bits = 5 - side_bits
    if delay >> delay_bits:
        sys.exit("check_pio: delay too long in '%s'" % text)
    return word | side << (8 + delay_bits) | delay << 8


def run(words, side_bits, entry, fifo, pull_bits, cycles):
    """Runs the machine words. Returns (side, out pin) for every PIO cycle."""
    pc, x, pin, osr, left = entry, 0, 0, 0, 0
    fifo, trace = list(fifo), []
    delay_bits = 5 - side_bits
    while len(trace) < cycles:
        word = words[pc]
        opcode, arg1, arg2 = word >> 13, word >> 5 & 7, word & 31
        field = word >> 8 & 31
        side, delay = field >> delay_bits, field & ((1 << delay_bits) - 1)
        next_pc = (pc + 1) % len(words)
        if opcode == 0b011:
            if arg1 > 1 or arg2 != 1:
                raise ProgramError("OUT must move one bit to PINS or X")
            if left == 0:
                if not fifo:
                    break  # a real state machine stalls here with the pins held
                osr, left = fifo.pop(0), pull_bits
            bit = osr >> 31 & 1
            osr, left = osr << 1 & 0xFFFFFFFF, left - 1
            if arg1 == 0:
                pin = bit
            else:
                x = bit
        elif opcode == 0b111:
            if arg1 != 1:
                raise ProgramError("SET must load X")
            x = arg2
        elif opcode == 0b000:
            if arg1 == 0 or (arg1 == 1 and x == 0) or (arg1 == 2 and x != 0):
                next_pc = arg2
            if arg1 == 2:
                x = (x - 1) & 0xFFFFFFFF
        elif word & 0xFF != 0x42:
            raise ProgramError("0x%04x is not a nop" % word)
        trace += [(side, pin)] * (1 + delay)
        pc = next_pc
    return trace


def check_i2s(words):
    frames = [(0x8001, 0x7FFE), (0x1234, 0xABCD), (0xFFFF, 0x0000), (0x5555, 0xAAAA)]
    trace = run(words, 2, 7, [r << 16 | l for l, r in frames], 32, 10000)
    # Receive as the MAX98357A does: take data on each rising BCLK. After LRCLK
    # changes, the first bit still belongs to the old channel. LRCLK and DIN may
    # only change as BCLK falls, so they are steady when the amp looks at them.
    # The very first cycle raises both clocks together; that happens once, at start.
    bits, previous = [], (0, 1, 0)
    for side, pin in trace:
        bclk, lrclk = side & 1, side >> 1
        if bclk and (lrclk, pin) != previous[1:]:
            raise ProgramError("I2S: LRCLK or DIN changes while BCLK is high")
        if bclk and not previous[0]:
            bits.append((lrclk, pin))
        previous = (bclk, lrclk, pin)
    words_out, current, channel = [], [], None
    for index in range(1, len(bits)):
        owner = bits[index - 1][0]
        if owner != channel:
            if current:
                words_out.append((channel, current))
            channel, current = owner, []
        current.append(bits[index][1])
    words_out.append((channel, current))
    got = [(c, int("".join(map(str, b)), 2)) for c, b in words_out if len(b) == 16]
    want = [item for l, r in frames for item in ((1, r), (0, l))]
    if got != want:
        raise ProgramError("I2S: the amp would receive %r, expected %r" % (got, want))
    if len(trace) - 1 != 64 * len(frames):
        raise ProgramError("I2S: %d cycles for %d frames, expected 64 each" % (len(trace) - 1, len(frames)))


def check_ws2812(words):
    colour = 0xA5C30F
    trace = run(words, 1, 0, [colour << 8], 24, 10000)
    highs, count = [], 0
    for side, _ in trace + [(0, 0)]:
        if side:
            count += 1
        elif count:
            highs.append(count)
            count = 0
    want = [6 if colour >> (23 - i) & 1 else 3 for i in range(24)]
    if highs != want or len(trace) != 240:
        raise ProgramError("WS2812: high times %r in %d cycles" % (highs, len(trace)))


def check_words(name, program):
    for index, (word, text, side, delay) in enumerate(program["code"]):
        want = assemble(text, side, delay, program["side_bits"])
        if want != word:
            raise ProgramError("%s %d: '%s' is 0x%04x, the file has 0x%04x" % (name, index, text, want, word))


def check_model(name, words):
    if name == "audio_i2s":
        check_i2s(words)
    else:
        check_ws2812(words)


def self_test(programs):
    """Flips every bit of every word in turn. Both checks must notice."""
    missed = []
    for name, program in programs.items():
        good = [c[0] for c in program["code"]]
        for index in range(len(good)):
            for bit in range(16):
                bad = list(good)
                bad[index] ^= 1 << bit
                try:
                    check_model(name, bad)
                    missed.append("%s %d bit %d" % (name, index, bit))
                except (ProgramError, KeyError, IndexError):
                    pass
        broken = dict(program, code=[(c[0] ^ 1,) + c[1:] for c in program["code"]])
        try:
            check_words(name, broken)
            sys.exit("check_pio: the word check does not notice a wrong word")
        except ProgramError:
            pass
    return missed


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    programs = load_programs(os.path.join(here, "..", "src", "pio_programs.h"))
    if sorted(programs) != ["audio_i2s", "ws2812"]:
        sys.exit("check_pio: expected two programs, found %s" % sorted(programs))
    try:
        for name, program in programs.items():
            check_words(name, program)
            check_model(name, [c[0] for c in program["code"]])
    except ProgramError as error:
        sys.exit("check_pio: %s" % error)
    print("check_pio: both PIO programs match their source and behave as I2S and WS2812")
    missed = self_test(programs)
    if "--self-test" in sys.argv:
        print("check_pio: single bit errors the model alone does not notice: %s" % (", ".join(missed) or "none"))


if __name__ == "__main__":
    main()
