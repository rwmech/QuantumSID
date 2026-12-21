# gen_sounds.py
# Description: the factory sounds of the synth unit, written in plain units, and the program
#              that turns them into AMY patch strings in main/sound_table.cpp
# Status: complete
# Required: Python 3.7 or later, third_party/amy (submodule). No other packages.
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
"""Run it after every change here, then run tests/run.py:

    python host/synth-unit/tools/gen_sounds.py

All sounds were made for this project. None is taken from a Yamaha or Roland bank: those that
come with AMY have no licence of their own, see README.md. The FM sounds are written with the
parameters of a DX7 voice and go through AMY's own converter, so a DX7 style editor can later
work on the same numbers.
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
OUT = os.path.join(HERE, "..", "main", "sound_table.cpp")
sys.dont_write_bytecode = True  # the submodule stays as it is
sys.path.insert(0, os.path.join(REPO, "third_party", "amy"))
import amy  # noqa: E402
from amy import fm  # noqa: E402

msg = amy.message
amy.override_send = lambda m: None

NO_FX = "x0,0,0k0Z"


def captured(send):
    amy.log_patch()
    send()
    return amy.retrieve_patch()


def op(level, ratio=1.0, detune=0, rates=(95, 30, 25, 60), levels=(99, 80, 0, 0), vel=2,
       rate_scale=2, high_cut=0, fixed=None, low_cut=0, tremolo=0):
    """One operator. level 0 to 99, ratio to the note, detune -7 to 7, vel 0 to 7.
    high_cut: less of it towards the top keys, 0 to 99."""
    o = fm.DX7Operator()
    o.rates, o.levels = list(rates), list(levels)
    o.breakpoint, o.bp_depths, o.bp_curves = 39, [low_cut, high_cut], [0, 0]
    o.kbdratescaling, o.ampmodsens, o.keyvelsens, o.opamp = rate_scale, tremolo, vel, level
    if fixed is None:
        o.ratiotuning = True
        o.freq_coarse = int(ratio) if ratio >= 1 else 0
        base = o.freq_coarse if o.freq_coarse else 0.5
        o.freq_fine = int(round((ratio / base - 1) * 100))
    else:
        o.ratiotuning = False
        coarse, o.freq_fine = fixed
        o.freq_coarse = coarse
    o.freq_detune = 7 + detune
    return o


def dx(algorithm, feedback, ops, lfo_speed=35, vibrato=0, vibrato_delay=40, tremolo=0):
    """ops in the order 1 to 6."""
    v = fm.DX7Patch()
    v.ops = []
    for number, o in reversed(list(enumerate(ops, 1))):  # the converter wants op 6 first
        o.opnum = number
        v.ops.append(o)
    v.pitch_rates, v.pitch_levels = [99, 99, 99, 99], [50, 50, 50, 50]
    v.algo, v.feedback = algorithm, feedback
    v.lfospeed, v.lfodelay, v.lfowaveform = lfo_speed, vibrato_delay, 4
    v.pitchmodsens, v.lfopitchmoddepth = (3 if vibrato else 0), vibrato
    v.lfoampmoddepth = tremolo
    v.name = "QUANTUMSID"
    return captured(lambda: fm.AMYPatch.from_dx7(v).send_to_AMY(reset=False))


# AMY converts the waveform number of the LFO on its own. Both maps were checked: sine is sine.
def analog(waves, cutoff, env=0.0, track=0.5, q=0.7, amp=(5, 200, 0.8, 200), filt=None, lfo=5.0,
           lfo_delay=0, vibrato=0.0, pwm=0.0, wobble=0.0, vel_filter=0.0, level=1.0, filter24=True,
           port=0):
    """waves: list of (wave, level, octaves from the note, duty). env and wobble in octaves,
    amp and filt: attack ms, decay ms, sustain 0 to 1, release ms. Osc 0 is the filter and the
    loudness, osc 1 the LFO, the sounding ones follow."""
    filt = filt or amp
    eg = lambda e: "%d,1,%d,%g,%d,0" % e
    s = msg(osc=0, wave=amy.SILENT, filter_type=amy.FILTER_LPF24 if filter24 else amy.FILTER_LPF,
            amp="%g,0,1,1,0" % level, bp0=eg(amp), bp1=eg(filt), resonance=q, mod_source=1, chained_osc=2,
            filter_freq="%g,%g,%g,0,%g,%g" % (cutoff, track, vel_filter, env, wobble))
    s += msg(osc=1, wave=amy.TRIANGLE, freq=lfo, amp="1,0,0,1",
             bp0="%d,1,0,1,10000,1" % max(1, lfo_delay))
    for i, (wave, gain, octaves, duty) in enumerate(waves):
        a = dict(osc=2 + i, wave=wave, amp="%g,0,0,0" % gain, mod_source=1)
        if wave != amy.NOISE:
            a["freq"] = "%g,1,0,0,0,%g,1" % (440 * 2 ** octaves, vibrato)
        if wave == amy.PULSE:
            a["duty"] = "%g,0,0,0,0,%g" % (duty, pwm)
        if port:
            a["portamento"] = port
        if i + 1 < len(waves):
            a["chained_osc"] = 3 + i
        s += msg(**a)
    return s


def chorus(rate=0.5, depth=0.5, level=0.8, low=0, high=0):
    return "x%g,0,%gk%g,,%g,%gZ" % (low, high, level, rate, depth)


CENT = 1 / 1200.0


def drums():
    """One voice that holds every drum. A key starts its own oscillators, letting go does nothing.
    Built from sines and noise like the analog drum machines, so there are no samples in it."""
    oscs, keys = [], []

    def sine(key_list, hz, sweep, sweep_ms, length, gain):
        n = len(oscs)
        oscs.append(msg(osc=n, wave=amy.SINE, freq="%g,0,0,0,%g,0,0" % (hz, sweep), phase=0,
                        amp="%g,0,1,1,0" % gain, bp0="1,1,%d,0,0,0" % length,
                        bp1="0,1,%d,0,0,0" % sweep_ms))
        return n

    def noise(kind, hz, q, length, gain, attack=1):
        n = len(oscs)
        oscs.append(msg(osc=n, wave=amy.NOISE, filter_type=kind, filter_freq="%g,0,0,0,0" % hz, resonance=q,
                        amp="%g,0,1,1,0" % gain, bp0="%d,1,%d,0,0,0" % (attack, length)))
        return n

    def key(number, parts):
        # %%v is the velocity, which the kit scales to 0 to 1
        command = "".join("v%dl%%vi%%iZ" % p for p in parts)
        keys.append("io%d,0,0,1,0,%sZ" % (number, command))

    kick = sine(None, 46, 2.3, 60, 420, 1.0)
    click = noise(amy.FILTER_LPF, 2500, 0.7, 12, 0.35)
    for k in (35, 36):
        key(k, (kick, click))
    rim = noise(amy.FILTER_BPF, 1800, 5, 45, 1.0)
    key(37, (rim,))
    body = sine(None, 185, 0.5, 40, 130, 0.6)
    wires = noise(amy.FILTER_HPF, 1500, 0.7, 210, 0.6)
    for k in (38, 40):
        key(k, (body, wires))
    clap = noise(amy.FILTER_BPF, 1150, 1.6, 230, 1.0, attack=12)
    key(39, (clap,))
    closed = noise(amy.FILTER_HPF, 8000, 0.8, 55, 0.7)
    opened = noise(amy.FILTER_HPF, 7500, 0.8, 420, 0.6)
    key(42, (closed,))
    key(44, (closed,))
    key(46, (opened,))
    low = sine(None, 82, 0.8, 90, 380, 0.8)
    mid = sine(None, 118, 0.8, 80, 330, 0.8)
    high = sine(None, 168, 0.8, 70, 280, 0.8)
    for k in (41, 43):
        key(k, (low,))
    for k in (45, 47):
        key(k, (mid,))
    for k in (48, 50):
        key(k, (high,))
    crash = noise(amy.FILTER_HPF, 5200, 0.7, 1500, 0.5)
    for k in (49, 51, 57):
        key(k, (crash,))
    shape = "if3iv1in%dZ" % len(oscs)  # keys go through the list below, key up is ignored
    return shape + "".join(oscs) + "".join(keys) + NO_FX, len(oscs)


P, S, N, T = amy.PULSE, amy.SAW_UP, amy.NOISE, amy.TRIANGLE

# name, group, patch, voices, level, style of the demo, oscillators that take vibrato
SOUNDS = []


def add(name, group, patch, voices, level, style, vibrato=(), cutoff=0, oscs=None, lowest=0):
    SOUNDS.append((name, group, patch, voices, level, style, vibrato, cutoff, oscs, lowest))


def add_dx(name, group, patch, voices, level, style, fx=NO_FX):
    add(name, group, patch + fx, voices, level, style, vibrato=(0,))


def add_analog(name, group, voices, level, style, waves, cutoff, fx=NO_FX, **more):
    add(name, group, analog(waves, cutoff, **more) + fx, voices, level, style,
        vibrato=range(2, 2 + len(waves)), cutoff=cutoff)


# FM, written like DX7 voices ------------------------------------------------------------------

add_dx("Tine Piano", "Electric piano", dx(5, 4, [
    op(96, 1, 1, (96, 22, 18, 55), (99, 88, 0, 0), vel=2),
    op(60, 14, 0, (97, 52, 35, 60), (99, 60, 0, 0), vel=7, high_cut=30),
    op(95, 1, -2, (96, 20, 18, 55), (99, 88, 0, 0), vel=2),
    op(77, 1, 0, (96, 35, 22, 55), (99, 75, 0, 0), vel=6, high_cut=18),
    op(90, 1, 3, (95, 25, 20, 55), (99, 84, 0, 0), vel=3),
    op(72, 1, -3, (96, 40, 25, 55), (99, 70, 0, 0), vel=6, high_cut=24)]),
    8, 1.0, "Chords", chorus(0.6, 0.35, 0.5))
add_dx("Reed Piano", "Electric piano", dx(5, 3, [
    op(97, 1, 0, (96, 23, 20, 58), (99, 88, 0, 0), vel=3),
    op(79, 2, 1, (97, 36, 24, 58), (99, 80, 0, 0), vel=7, high_cut=28),
    op(88, 1, 2, (95, 23, 20, 58), (99, 88, 0, 0), vel=3),
    op(70, 3, 0, (97, 44, 28, 58), (99, 70, 0, 0), vel=7, high_cut=30),
    op(70, 1, 0, (99, 58, 40, 60), (99, 40, 0, 0), vel=5),
    op(66, 8, 0, (99, 62, 40, 60), (99, 40, 0, 0), vel=6, high_cut=30)]),
    8, 1.0, "Chords")
add_dx("FM Bass", "Bass", dx(2, 5, [
    op(99, 1, 0, (98, 30, 22, 68), (99, 90, 0, 0), vel=2),
    op(80, 1, 0, (98, 50, 30, 68), (99, 72, 50, 0), vel=5, high_cut=25),
    op(92, 0.5, 0, (98, 28, 22, 68), (99, 91, 0, 0), vel=2),
    op(76, 1, 1, (99, 48, 32, 68), (99, 70, 40, 0), vel=6, high_cut=25),
    op(62, 3, 0, (99, 60, 40, 68), (99, 50, 0, 0), vel=7, high_cut=25),
    op(50, 7, 0, (99, 66, 40, 68), (99, 40, 0, 0), vel=7, high_cut=30)]),
    6, 1.0, "Bass")
add_dx("Glass Bells", "Bells", dx(5, 2, [
    op(92, 1, 2, (97, 26, 20, 32), (99, 78, 0, 0), vel=3),
    op(76, 3.5, 0, (97, 28, 22, 32), (99, 72, 0, 0), vel=4, high_cut=20),
    op(86, 1, -3, (97, 24, 18, 32), (99, 78, 0, 0), vel=3),
    op(72, 3.5, 2, (97, 30, 22, 32), (99, 70, 0, 0), vel=5, high_cut=20),
    op(76, 4, 1, (98, 40, 28, 40), (99, 60, 0, 0), vel=4),
    op(60, 5.4, 0, (98, 44, 30, 40), (99, 55, 0, 0), vel=5, high_cut=20)]),
    8, 1.0, "Arpeggio", chorus(0.5, 0.4, 0.5))
add_dx("FM Brass", "Brass", dx(22, 6, [
    op(96, 1, 0, (72, 50, 30, 62), (99, 94, 90, 0), vel=2, rate_scale=0),
    op(78, 1, 0, (56, 40, 25, 60), (99, 88, 84, 0), vel=4, rate_scale=0, high_cut=15),
    op(92, 1, 2, (70, 50, 30, 62), (99, 94, 90, 0), vel=2, rate_scale=0),
    op(92, 1, -3, (70, 50, 30, 62), (99, 94, 90, 0), vel=2, rate_scale=0),
    op(88, 0.5, 0, (70, 50, 30, 62), (99, 94, 90, 0), vel=2, rate_scale=0),
    op(80, 1, 0, (52, 38, 25, 60), (99, 90, 85, 0), vel=4, rate_scale=0, high_cut=15)],
    vibrato=6, vibrato_delay=60),
    8, 1.0, "Brass")
add_dx("Drawbar Organ", "Organ", dx(32, 3, [
    op(94, 0.5, 0, (90, 70, 70, 75), (99, 99, 99, 0), vel=0, rate_scale=0),
    op(95, 1, 1, (90, 70, 70, 75), (99, 99, 99, 0), vel=0, rate_scale=0),
    op(90, 1.5, 0, (90, 70, 70, 75), (99, 99, 99, 0), vel=0, rate_scale=0),
    op(86, 2, -1, (90, 70, 70, 75), (99, 99, 99, 0), vel=0, rate_scale=0),
    op(86, 3, 0, (99, 46, 40, 75), (99, 60, 0, 0), vel=0, rate_scale=0),
    op(72, 4, 1, (90, 70, 70, 75), (99, 99, 99, 0), vel=0, rate_scale=0)],
    lfo_speed=40, vibrato=5, vibrato_delay=0),
    8, 1.0, "Chords", chorus(0.83, 0.4, 0.7))
add_dx("Wooden Mallets", "Mallets", dx(5, 0, [
    op(99, 1, 0, (99, 46, 34, 46), (99, 60, 0, 0), vel=3, rate_scale=3),
    op(66, 4, 0, (99, 58, 45, 50), (99, 40, 0, 0), vel=6, rate_scale=3, high_cut=25),
    op(80, 4, 0, (99, 56, 44, 50), (99, 50, 0, 0), vel=4, rate_scale=3, high_cut=20),
    op(50, 5, 0, (99, 66, 50, 50), (99, 30, 0, 0), vel=6, rate_scale=3),
    op(62, 10, 0, (99, 64, 55, 55), (99, 30, 0, 0), vel=6, rate_scale=3, high_cut=30),
    op(50, 1, 0, (99, 64, 55, 55), (99, 30, 0, 0), vel=4, rate_scale=3)]),
    8, 1.0, "Arpeggio")

# Analog style, one filter for each key ------------------------------------------------------------

add_analog("Warm Pad", "Pad", 6, 1.0, "Pad",
           [(P, 0.8, 0, 0.5), (S, 0.8, 6 * CENT, 0), (T, 0.6, -1, 0)], 520, env=1.6, track=0.4, q=0.9,
           amp=(700, 1500, 0.85, 900), filt=(1300, 2500, 0.6, 1200), lfo=0.45, pwm=0.3,
           fx=chorus(0.5, 0.5, 1))
add_analog("Glass Pad", "Pad", 6, 1.0, "Pad",
           [(P, 0.7, 0, 0.3), (P, 0.6, 1 - 5 * CENT, 0.4), (S, 0.4, 4 * CENT, 0)], 900, env=2.0, track=0.6,
           q=2.2, amp=(350, 1800, 0.7, 1300), filt=(60, 1600, 0.3, 1300), lfo=0.7, pwm=0.2, vel_filter=0.5,
           fx=chorus(0.83, 0.5, 1, low=-3))
add_analog("String Ensemble", "Strings", 6, 1.0, "Pad",
           [(S, 0.8, -5 * CENT, 0), (S, 0.8, 7 * CENT, 0), (P, 0.5, 0, 0.5)], 2600, env=0.6, track=0.5, q=0.7,
           amp=(220, 800, 0.85, 350), lfo=5.2, lfo_delay=600, vibrato=0.003, pwm=0.18,
           fx=chorus(0.83, 0.5, 1, low=-4))
add_analog("Analog Brass", "Brass", 6, 1.0, "Brass",
           [(S, 0.9, -4 * CENT, 0), (S, 0.9, 5 * CENT, 0)], 380, env=3.2, track=0.5, q=1.0,
           amp=(25, 400, 0.85, 160), filt=(70, 450, 0.55, 180), lfo=5.4, lfo_delay=700, vibrato=0.004,
           vel_filter=1.2, fx=chorus(0.5, 0.4, 0.6))
add_analog("Round Bass", "Bass", 4, 1.0, "Bass",
           [(S, 0.7, 0, 0), (P, 0.9, -1, 0.5)], 170, env=3.0, track=0.4, q=1.1,
           amp=(3, 500, 0.6, 90), filt=(2, 240, 0.12, 90), vel_filter=1.0)
add_analog("Rubber Bass", "Bass", 4, 1.0, "Bass",
           [(P, 0.9, 0, 0.42), (P, 0.5, -1, 0.5)], 150, env=3.4, track=0.3, q=2.6,
           amp=(3, 350, 0.5, 80), filt=(2, 190, 0.05, 80), vel_filter=1.2)

# Other ways of making sound -------------------------------------------------------------------------

# 24 sine waves for each key, with levels measured from a real piano by AMY's authors. AMY takes the
# highest oscillator a sound names as its size, so the last one is named. Without it the voices lie on
# top of each other, and a key takes the oscillators of the one before
add("Grand Piano", "Piano",
    msg(osc=0, wave=amy.INTERP_PARTIALS, amp="1,0,0,0", preset=0) + msg(osc=24, wave=amy.SINE) + NO_FX,
    8, 1.0, "Chords", oscs=25)
add("Nylon String", "Plucked",
    msg(osc=0, wave=amy.KS, feedback=0.996, duty=0.36, amp="1,0,1,1", bp0="1,1,4000,0.5,160,0",
        filter_type=amy.FILTER_LPF, resonance=0.7, filter_freq="1400,0.5,2,0,0") + NO_FX,
    8, 1.0, "Arpeggio", cutoff=1400, lowest=33)
kit, kit_oscs = drums()
add("Analog Drums", "Drums", kit, 1, 1.0, "Drums", oscs=kit_oscs)

# Loudness, worked out by tests/run.py --levels from the demos, so that they are about the same
LEVELS = {}
levels_file = os.path.join(HERE, "levels.txt")
if os.path.exists(levels_file):
    for line in open(levels_file, encoding="utf-8"):
        line = line.split("#")[0].strip()
        if line:
            number, name = line.split(None, 1)
            LEVELS[name] = float(number)

# What each sound takes on a chip without PSRAM, fixed and for each voice, measured by tests/memory_test.cpp and
# written by tests/run.py --sizes. engine.cpp leaves memory to the Wi-Fi with it
SIZES = {}
sizes_file = os.path.join(HERE, "sizes.txt")
if os.path.exists(sizes_file):
    for line in open(sizes_file, encoding="utf-8"):
        line = line.split("#")[0].strip()
        if line:
            fixed, voice, name = line.split(None, 2)
            SIZES[name] = (int(fixed), int(voice))

# Only in the bench image, for comparison. They are in AMY's own table, nothing of them is here.
UPSTREAM = [
    ("AMY DX E.Piano 1", "Electric piano", 138, 8, 8, "Chords", (0,)),
    ("AMY DX Bass 1", "Bass", 142, 8, 6, "Bass", (0,)),
    ("AMY DX Tub Bells", "Bells", 153, 8, 8, "Arpeggio", (0,)),
    ("AMY DX Brass 1", "Brass", 128, 8, 8, "Brass", (0,)),
    ("AMY DX Strings 1", "Strings", 131, 8, 8, "Pad", (0,)),
    ("AMY Juno Strings 3", "Strings", 21, 6, 6, "Pad", (2, 3, 4)),
    ("AMY Juno Synth Pad", "Pad", 47, 6, 6, "Pad", (2, 3, 4)),
    ("AMY Juno Funky 1", "Bass", 30, 6, 4, "Bass", (2, 3, 4)),
    ("AMY 808 samples", "Drums", 258, 32, 1, "Drums", ()),
]


def osc_count(patch):
    top = 0
    for part in patch.split("Z"):
        if part.startswith("v"):
            digits = ""
            for c in part[1:]:
                if not c.isdigit():
                    break
                digits += c
            top = max(top, int(digits))
    return top + 1


def base_vibrato(patch, osc):
    """The depth the patch itself gives the LFO, so the mod wheel can go back to it."""
    for part in patch.split("Z"):
        if part.startswith("v%d" % osc) and not part[len("v%d" % osc)].isdigit():
            found = re.search(r"f([-0-9.,]+)", part)
            coefs = found.group(1).split(",") if found else []
            return float(coefs[5] or 0) if len(coefs) > 5 else 0.0
    return 0.0


def main():
    lines = ["""/*
 * sound_table.cpp
 * Description: the factory sounds as AMY patch strings
 * Status: generated by tools/gen_sounds.py, change it there
 * Required: sounds.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "sounds.h"

namespace sounds {

const Sound kTable[] = {
    // name, group, patch, AMY's patch number, oscillators, voices, level, oscillators with
    // vibrato, its depth, cutoff, lowest key, demo, bytes without PSRAM fixed and for each voice"""]
    for name, group, patch, voices, level, style, vibrato, cutoff, oscs, lowest in SOUNDS:
        mask = sum(1 << o for o in vibrato)
        level = LEVELS.get(name, level)
        lines.append('    {"%s", "%s",' % (name, group))
        for at in range(0, len(patch), 96):
            lines.append('     "%s"' % patch[at:at + 96])
        lines.append("     , 0, %d, %d, %.3ff, 0x%02x, %.6ff, %d, %d, demo::Style::%s, %d, %d},"
                     % ((oscs or osc_count(patch), voices, level, mask,
                         base_vibrato(patch, min(vibrato, default=0)) + 0.0, cutoff, lowest, style)
                        + SIZES.get(name, (0, 0))))
    lines.append("#ifdef QSID_UPSTREAM_SOUNDS")
    for name, group, number, oscs, voices, style, vibrato in UPSTREAM:
        mask = sum(1 << o for o in vibrato)
        lines.append('    {"%s", "%s", nullptr, %d, %d, %d, %.3ff, 0x%02x, 0, 0, 0, demo::Style::%s, 0, 0},'
                     % (name, group, number, oscs, voices, LEVELS.get(name, 1.0), mask, style))
    lines.append("#endif")
    lines.append("};\nconst int kCount = sizeof kTable / sizeof kTable[0];\n\n}  // namespace sounds\n")
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))
    print("%d sounds, %d bytes of patches" % (len(SOUNDS), sum(len(s[2]) for s in SOUNDS)))


if __name__ == "__main__":
    main()
