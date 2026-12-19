# check_pio.py
# Checks the hand-assembled PIO programs in src/pio_programs.h: assembles the
# text beside each word again and compares, then runs both programs in a small
# state machine model and decodes the pins the way the amp and the LED do.
# Entry point, wrap, side-set and shift settings are read from the calls in
# src/audio_out.cpp and src/status_led.cpp, so a mistake there is found as well.
# Every run also plants the mistakes in PLANTED and stops if one goes unnoticed.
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


def load_programs(text):
    programs, name = {}, None
    for line in text.splitlines():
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
                raise ProgramError("%s: instruction %s is out of order" % (name, index))
            code.append((int(word, 16), text, int(side), int(delay or 0)))
    return programs


# Program: the file that sets up its state machine, its names in pio_programs.h,
# and the PIO cycles that the clock divider counts on.
SETUPS = {
    "audio_i2s": ("audio_out.cpp", "kI2sProgram", "kI2sCyclesPerFrame"),
    "ws2812": ("status_led.cpp", "kWs2812Program", "kWs2812CyclesPerBit"),
}


def evaluate(expression, names):
    """Works out a C++ expression of numbers, known names, + and -."""
    total, sign = 0, 1
    for token in re.findall(r"[+-]|[^\s+-]+", expression):
        if token in "+-":
            sign = 1 if token == "+" else -1
            continue
        if re.match(r"^\d+u?$", token):
            value = int(token.rstrip("u"))
        elif token in names:
            value = names[token]
        else:
            raise ProgramError("cannot work out '%s' in '%s'" % (token, expression))
        total, sign = total + sign * value, 1
    return total


def load_settings(program, code_length, sources):
    """Reads how the C++ side sets up the state machine, with the program at 0."""
    file_name, program_name, cycles_name = SETUPS[program]
    header, source = sources["pio_programs.h"], re.sub(r"//.*", "", sources[file_name])
    names = {"offset": 0, "true": 1, "false": 0, program_name + ".length": code_length}
    for name, value in re.findall(r"^constexpr uint (k\w+) = (\d+);", header, re.M):
        names[name] = int(value)

    def call(function):
        found = re.findall(r"\b%s\(([^;]*)\);" % function, source)
        if len(found) != 1:
            raise ProgramError("%s: expected one call of %s, found %d" % (file_name, function, len(found)))
        return [argument.strip() for argument in found[0].split(",")]

    def values(function, first, count):
        arguments = call(function)
        if len(arguments) != first + count:
            raise ProgramError("%s: %s has %d arguments" % (file_name, function, len(arguments)))
        return [evaluate(argument, names) for argument in arguments[first:]]

    settings = {}
    settings["wrap_target"], settings["wrap"] = values("sm_config_set_wrap", 1, 2)
    settings["side_bits"], optional, directions = values("sm_config_set_sideset", 1, 3)
    settings["right"], settings["autopull"], settings["pull_bits"] = values("sm_config_set_out_shift", 1, 3)
    settings["entry"] = evaluate(call("pio_sm_init")[2], names)
    settings["cycles"] = names[cycles_name]
    if optional or directions:
        raise ProgramError("%s: side-set must be on every instruction and drive pins" % file_name)
    return settings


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
        raise ProgramError("cannot assemble '%s'" % text)
    delay_bits = 5 - side_bits
    if delay >> delay_bits:
        raise ProgramError("delay too long in '%s'" % text)
    return word | side << (8 + delay_bits) | delay << 8


def run(words, settings, fifo, cycles):
    """Runs the machine words. Returns (side, out pin) for every PIO cycle."""
    pc, x, pin, osr, left = settings["entry"], 0, 0, 0, 0
    side_bits, pull_bits = settings["side_bits"], settings["pull_bits"]
    if not 1 <= pull_bits <= 32:
        raise ProgramError("autopull threshold %d" % pull_bits)
    fifo, trace = list(fifo), []
    delay_bits = 5 - side_bits
    while len(trace) < cycles:
        word = words[pc]
        opcode, arg1, arg2 = word >> 13, word >> 5 & 7, word & 31
        field = word >> 8 & 31
        side, delay = field >> delay_bits, field & ((1 << delay_bits) - 1)
        next_pc = settings["wrap_target"] if pc == settings["wrap"] else (pc + 1) % 32
        if opcode == 0b011:
            if arg1 > 1 or arg2 != 1:
                raise ProgramError("OUT must move one bit to PINS or X")
            if left == 0 and settings["autopull"]:
                if not fifo:
                    break  # a real state machine stalls here with the pins held
                osr, left = fifo.pop(0), pull_bits
            if settings["right"]:
                bit, osr = osr & 1, osr >> 1
            else:
                bit, osr = osr >> 31 & 1, osr << 1 & 0xFFFFFFFF
            left = max(left - 1, 0)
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


def check_i2s(words, settings):
    frames = [(0x8001, 0x7FFE), (0x1234, 0xABCD), (0xFFFF, 0x0000), (0x5555, 0xAAAA)]
    trace = run(words, settings, [r << 16 | l for l, r in frames], 10000)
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
    if len(trace) - 1 != settings["cycles"] * len(frames):
        raise ProgramError("I2S: %d cycles for %d frames, the divider expects %d each"
                           % (len(trace) - 1, len(frames), settings["cycles"]))


def check_ws2812(words, settings):
    colour = 0xA5C30F
    trace = run(words, settings, [colour << 8], 10000)
    highs, count = [], 0
    for side, _ in trace + [(0, 0)]:
        if side:
            count += 1
        elif count:
            highs.append(count)
            count = 0
    want = [6 if colour >> (23 - i) & 1 else 3 for i in range(24)]
    if highs != want or len(trace) != 24 * settings["cycles"]:
        raise ProgramError("WS2812: high times %r in %d cycles" % (highs, len(trace)))


def check_words(name, program):
    for index, (word, text, side, delay) in enumerate(program["code"]):
        want = assemble(text, side, delay, program["side_bits"])
        if want != word:
            raise ProgramError("%s %d: '%s' is 0x%04x, the file has 0x%04x" % (name, index, text, want, word))


def check_model(name, words, settings):
    if name == "audio_i2s":
        check_i2s(words, settings)
    else:
        check_ws2812(words, settings)


def check_all(sources):
    programs = load_programs(sources["pio_programs.h"])
    if sorted(programs) != sorted(SETUPS):
        raise ProgramError("expected two programs, found %s" % sorted(programs))
    for name, program in programs.items():
        check_words(name, program)
        settings = load_settings(name, len(program["code"]), sources)
        # The model alone is happy with a side-set that is too wide for the LED.
        if settings["side_bits"] != program["side_bits"]:
            raise ProgramError("%s: %d side-set bits, the program has %d"
                               % (name, settings["side_bits"], program["side_bits"]))
        check_model(name, [c[0] for c in program["code"]], settings)
    return programs


# File, the text that is there, and a mistake to put in its place.
PLANTED = [
    ("pio_programs.h", "kI2sEntryPoint = 7", "kI2sEntryPoint = 0"),
    ("pio_programs.h", "kI2sSideSetBits = 2", "kI2sSideSetBits = 1"),
    ("pio_programs.h", "kI2sCyclesPerFrame = 64", "kI2sCyclesPerFrame = 32"),
    ("pio_programs.h", "0xe82e,", "0xe82f,"),
    ("audio_out.cpp", "offset + kI2sProgram.length - 1u", "offset + kI2sProgram.length - 2u"),
    ("audio_out.cpp", "sm_config_set_wrap(&config, offset,", "sm_config_set_wrap(&config, offset + 1,"),
    ("audio_out.cpp", "sm_config_set_out_shift(&config, false, true, 32)", "sm_config_set_out_shift(&config, true, true, 32)"),
    ("audio_out.cpp", "sm_config_set_out_shift(&config, false, true, 32)", "sm_config_set_out_shift(&config, false, false, 32)"),
    ("audio_out.cpp", "sm_config_set_out_shift(&config, false, true, 32)", "sm_config_set_out_shift(&config, false, true, 16)"),
    ("audio_out.cpp", "kI2sSideSetBits, false, false", "kI2sSideSetBits, true, false"),
    ("audio_out.cpp", "offset + kI2sEntryPoint", "offset"),
    ("pio_programs.h", "kWs2812SideSetBits = 1", "kWs2812SideSetBits = 2"),
    ("pio_programs.h", "kWs2812CyclesPerBit = 10", "kWs2812CyclesPerBit = 9"),
    ("status_led.cpp", "offset + kWs2812Program.length - 1u", "offset + kWs2812Program.length"),
    ("status_led.cpp", "sm_config_set_out_shift(&config, false, true, 24)", "sm_config_set_out_shift(&config, false, true, 32)"),
    ("status_led.cpp", "sm_config_set_out_shift(&config, false, true, 24)", "sm_config_set_out_shift(&config, true, true, 24)"),
    ("status_led.cpp", "pio_sm_init(kPio, kSm, offset, &config)", "pio_sm_init(kPio, kSm, offset + 1, &config)"),
]


def check_planted(sources, show):
    for name, good, bad in PLANTED:
        if sources[name].count(good) != 1:
            raise ProgramError("%s no longer has '%s' once: update PLANTED" % (name, good))
        try:
            check_all(dict(sources, **{name: sources[name].replace(good, bad)}))
        except (ProgramError, IndexError) as error:
            if show:
                print("check_pio: '%s' is noticed: %s" % (bad, str(error)[:90]))
            continue
        raise ProgramError("a planted mistake goes unnoticed: '%s' in %s" % (bad, name))


def missed_bits(sources, programs):
    """Flips every bit of every word in turn and lists what the model misses."""
    missed = []
    for name, program in programs.items():
        good = [c[0] for c in program["code"]]
        settings = load_settings(name, len(good), sources)
        for index in range(len(good)):
            for bit in range(16):
                bad = list(good)
                bad[index] ^= 1 << bit
                try:
                    check_model(name, bad, settings)
                    missed.append("%s %d bit %d" % (name, index, bit))
                except (ProgramError, IndexError):
                    pass
    return missed


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    sources = {}
    for name in ("pio_programs.h", "audio_out.cpp", "status_led.cpp"):
        with open(os.path.join(here, "..", "src", name), encoding="utf-8") as source:
            sources[name] = source.read()
    show = "--self-test" in sys.argv
    try:
        programs = check_all(sources)
        check_planted(sources, show)
    except ProgramError as error:
        sys.exit("check_pio: %s" % error)
    print("check_pio: both PIO programs and their setup behave as I2S and WS2812, "
          "%d planted mistakes noticed" % len(PLANTED))
    if show:
        missed = missed_bits(sources, programs)
        print("check_pio: single bit errors the model alone does not notice: %s" % (", ".join(missed) or "none"))


if __name__ == "__main__":
    main()
