#!/usr/bin/env python3
# =============================================================================
# File:        gen_architecture.py
# Description: Draws the pictures of docs/architecture.md and fills in its table
#              of parts. What is "in the repo" and what is "being written" comes
#              from git, see repo_facts.py. Stops if a pin, a number, a task or a
#              path no longer agrees with the code.
# Status:      Complete listing
# Requires:    Python 3.7 or later, standard library only, git on the PATH, and an
#              installed Brave, Chrome, Edge or Chromium for the PNG files
# Usage:       python docs/tools/gen_architecture.py [--no-png] [--check]
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
# =============================================================================
import argparse
import math
import os
import re
import sys

sys.dont_write_bytecode = True
from repo_facts import PARTS, PINS, ROOT, SILOS, Repo  # noqa: E402
from svgkit import *  # noqa: E402,F403

DOCS = os.path.join(ROOT, "docs")
OUT = os.path.join(DOCS, "architecture")
PAGE = os.path.join(DOCS, "architecture.md")

# Change this line when more has been tested on the boards.
TESTED = "On real boards only sound and link are tested."
FW_FOLDER, ESP_FOLDER = "firmware/src/", "host/esp32-web/main/"
IN_REPO, WRITING = "in the repo", "being written"

repo = Repo()
N = repo.numbers()
named = set()       # every path that a picture or the page shows

PENCIL = "M8 0h2v1h1v2h-1v1h-1v1h-1v1h-1v1h-1v1h-3v-3h1v-1h1v-1h1v-1h1v-1h1v-1h1z"


# Shared pieces -------------------------------------------------------------


def title_bar(p, title, line):
    p.path("M26 49V25h14v24h8V25h9v24h8V25h6v24h8V25h3v24h5", ACCENT, 3)
    p.text(102, 47, title, 29, HEAD, GROUND, strong=True)
    p.stripes(1112, 22, 30, 1.3)
    p.text(26, 80, line, 17, QUIET, GROUND)


def legend(p, x, y):
    if all(repo.built(part) for part in PARTS):  # nothing is dashed, so there is nothing to explain
        p.text(x, y, "All of this code is in the repo. " + TESTED, 15, VALUE, GROUND)
        return
    p.rect(x, y - 14, 26, 18, RAISED, EDGE, 3)
    p.text(x + 34, y, IN_REPO, 15, TEXT, GROUND)
    x += 130
    p.rect(x, y - 14, 26, 18, WELL, QUIET, 3, dash="4 3")
    p.path(PENCIL, fill=QUIET, extra=' transform="translate(%g %g) scale(1.2)"' % (x + 7, y - 11))
    p.text(x + 34, y, WRITING, 15, TEXT, GROUND)
    p.text(x + 150, y, TESTED, 15, VALUE, GROUND)


def pad(p, part, x, y, w, h, icon=None, name=None, sub=(), size=17, top=False):
    """One function in a silo. Solid if it is in the repo, dashed with a pencil if not."""
    done = repo.built(part)
    back = RAISED if done else WELL
    p.rect(x, y, w, h, back, EDGE if done else QUIET, 5, dash=None if done else "5 4")
    if not done:
        p.path(PENCIL, fill=QUIET, extra=' transform="translate(%g %g) scale(1.2)"' % (x + w - 18, y + 7))
    left = x + 12
    if icon:
        p.icon(icon, x + 11, y + 12 if top else y + (h - 18) / 2, 2, ACCENT if done else QUIET)
        left = x + 46
    room = x + w - 8 - left
    high = size + len(sub) * 19
    base = y + 12 + size - 3 if top else y + (h - high) / 2 + size - 2
    p.text(left, base, name or PARTS[part][0], size, HEAD, back, strong=True, room=room - (0 if done else 16))
    p.lines(left, base + 19, sub, 15, 19, fill=QUIET, on=back, room=room)
    return done


def silo(p, x, y, w, h, name, sub, strong=False, vents=True):
    p.rect(x, y, w, h, PANEL, STRONG_EDGE if strong else EDGE, 6, 2 if strong else 1)
    p.path("M%g %gh%g" % (x + 6, y + 50, w - 12), LINE)
    for i in range(4 if vents and w > 250 else 0):
        p.path("M%g %gh26" % (x + w - 38, y + 16 + i * 6), LINE, 2)
    p.text(x + 12, y + 23, name, 20, HEAD, strong=True, room=w - (56 if w > 250 else 18))
    p.text(x + 12, y + 42, sub, 15, QUIET, room=w - 24 if len(sub) < 24 else w - 14)


def folder(p, x, y, path, on=PANEL, fill=VALUE, anchor="start"):
    """Names a folder of the repo, and has it checked."""
    named.add(path)
    width = text_width(path, 15)
    left = x if anchor == "start" else x - width - 30
    p.icon("folder", left - 4, y - 15, 2, QUIET)
    p.text(left + 24, y, path, 15, fill, on)


def chevron(p, x, y, up=True, colour=ACCENT):
    s = -1 if up else 1
    p.path("M%g %gl7 %gl7 %g" % (x - 7, y - 3 * s, 7 * s, -7 * s), colour, 3)


# Signals -------------------------------------------------------------------


def pulse(x, y, w, high, cycles, duty):
    points, step = [], w / cycles
    for i in range(cycles):
        a = x + i * step
        points += [(a, y - high), (a + step * duty, y - high), (a + step * duty, y + high), (a + step, y + high)]
    return points


def saw(x, y, w, high, cycles):
    points, step = [], w / cycles
    for i in range(cycles):
        points += [(x + i * step, y + high), (x + (i + 1) * step, y - high)]
    return points


def triangle(x, y, w, high, cycles):
    step = w / cycles / 2
    return [(x + i * step, y + (high if i % 2 == 0 else -high)) for i in range(cycles * 2 + 1)]


def mixed(x, y, w, high):
    return [(x + i, y - high * (0.55 * math.sin(i / 9.0) + 0.3 * math.sin(i / 4.1 + 1) + 0.15 * math.sin(i / 1.9)))
            for i in range(0, int(w) + 1, 2)]


def low_pass(x, y, w, h):
    points = []
    for i in range(0, int(w) + 1, 2):
        f = 10 ** (i / w * 2.1 - 1.35)
        gain = 1 / math.sqrt((1 - f * f) ** 2 + (f / 2.2) ** 2)
        points.append((x + i, min(y + h, y + h * 0.42 - 9.5 * 2 * math.log10(gain))))
    return points


def blocks(p, x, y, sizes, colour, high=16):
    for size in sizes:
        p.rect(x, y, size, high, colour, "none", 2)
        x += size + 6


# Pictures ------------------------------------------------------------------


def overview():
    p = Picture("overview", 1072, "QuantumSID: what runs where", (
        "Five devices side by side. On the host side, which can be swapped for any board, a web browser and a MIDI "
        "keyboard connect to an ESP32-S3. One serial link goes from there to the sound module: an RP2350-Zero that "
        "makes the sound, then an amplifier and a speaker."))
    title_bar(p, "What runs where", "Read it from left to right. Every wire passes a screen that shows what travels on it.")

    top, bottom = 112, 1026
    p.rect(20, top, 590, bottom - top, "#14110f", LINE, 10)
    p.rect(640, top, 540, bottom - top, "#1a130d", STRONG_EDGE, 10, 2)
    p.text(40, top + 32, "The host side", 21, HEAD, "#14110f", strong=True)
    p.text(40, top + 54, "One example. Any board with a serial port can take its place.", 15, QUIET, "#14110f")
    p.text(660, top + 32, "QuantumSID, the sound module", 21, ACCENT, "#1a130d", strong=True)
    p.text(660, top + 54, "Makes all the sound itself. The same for every host.", 15, QUIET, "#1a130d")

    high_y, low_y, sh = 186, 886, 98
    sy, se = 336, 832

    # Devices
    silo(p, 40, sy, 180, 236, "Web browser", "PC, tablet, phone")
    p.scope(54, sy + 66, 152, 62)
    for i, (colour, wave) in enumerate(((V1, pulse(62, sy + 78, 134, 5, 6, 0.4)), (V2, saw(62, sy + 97, 134, 5, 8)),
                                        (V3, triangle(62, sy + 116, 134, 5, 7)))):
        p.trace(wave, colour, 1.8)
    for i, word in enumerate(("Player", "Sound editor", "MIDI setup")):
        p.icon(("cassette", "faders", "din")[i], 56, sy + 146 + i * 28, 1.6)
        p.text(84, sy + 160 + i * 28, word, 16, TEXT)

    silo(p, 40, sy + 268, 180, 228, "MIDI keyboard", "with a USB plug")
    kx, ky = 54, sy + 342
    for i in range(8):
        p.rect(kx + i * 19, ky, 18, 84, ACCENT if i == 3 else "#3d3731", "#6f645a", 2)
    for i in (0, 1, 3, 4, 5):
        p.rect(kx + 12 + i * 19, ky, 12, 50, "#0b0a09", "#201c18", 2)
    p.lines(54, ky + 112, ("Keys, pedal,", "knobs and pads"), 16, 21)

    x, w = 270, 310
    silo(p, x, sy, w, se - sy, "ESP32-S3", "runs the page, reads the keyboard")
    rows = [("web", "aerial", "Web server", ("sends the page, takes your clicks",)),
            ("library", "cassette", None, ("your .sid files, in its flash",)),
            ("playlist", "list", None, ("next, shuffle, repeat",)),
            ("bank", "faders", None, ("ready-made sounds and yours",)),
            ("midi", "din", "Keyboard input", ("notes, transpose, knobs",)),
            ("link", "link", None, ("packs, checks, tries again",))]
    for i, (part, icon, name, sub) in enumerate(rows):
        pad(p, part, x + 12, sy + 62 + i * 72, w - 24, 60, icon, name, sub)

    x, w = 660, 320
    silo(p, x, sy, w, se - sy, "RP2350-Zero", "plays tunes and notes as a C64 would", strong=True)
    pad(p, "output", x + 12, sy + 62, w - 24, 59, "wave", None, ("{:,} samples a second".format(N["rate"]),))
    chevron(p, x + w / 2, sy + 131)
    sid_y = sy + 141
    pad(p, "sid", x + 12, sid_y, w - 24, 142, "chip", "SID chip, in software", ("%d voices and one filter" % N["voices"],), top=True)
    p.scope(x + 24, sid_y + 62, 176, 68)
    p.trace(pulse(x + 32, sid_y + 75, 158, 6, 7, 0.35), V1, 2)
    p.trace(saw(x + 32, sid_y + 96, 158, 6, 9), V2, 2)
    p.trace(triangle(x + 32, sid_y + 117, 158, 6, 8), V3, 2)
    p.scope(x + 212, sid_y + 62, 84, 68)
    p.trace(low_pass(x + 217, sid_y + 66, 74, 58), TRACE, 2)
    half = (w - 34) / 2
    for i in (0, 1):
        chevron(p, x + 12 + half / 2 + i * (half + 10), sid_y + 153)
    pad(p, "tune", x + 12, sid_y + 163, half, 82, None, None, ("runs the .sid file", "like a C64"))
    pad(p, "synth", x + 22 + half, sid_y + 163, half, 82, None, None, ("turns keys into", "SID settings"), 16)
    p.text(x + w / 2, sid_y + 266, "One at a time. A key stops the tune.", 15, VALUE, PANEL, anchor="middle")
    pad(p, "reader", x + 12, sy + 62 + 5 * 72, w - 24, 60, "link", None, ("drops damaged messages",))

    silo(p, 1010, sy, 150, 170, "Amplifier", "MAX98357A")
    p.trace(mixed(1026, sy + 90, 118, 22), TRACE, 2.5)
    p.lines(1022, sy + 136, ("makes it strong", "for a speaker"), 15, 19, fill=QUIET)
    p.rect(1010, sy + 216, 150, 280, PANEL, EDGE, 6)
    cx, cy = 1085, sy + 324
    for r, fill in ((62, "#0b0a09"), (52, "#2b2520"), (44, "#171310"), (20, "#3d3731")):
        p.add('<circle cx="%g" cy="%g" r="%g" fill="%s" stroke="%s"/>' % (cx, cy, r, fill, EDGE))
    p.text(cx, sy + 426, "Speaker", 20, HEAD, strong=True, anchor="middle")
    p.text(cx, sy + 448, "4 or 8 ohm", 15, QUIET, anchor="middle")
    p.wire([(cx, sy + 170), (cx, sy + 216)], TRACE, 4)

    # Screens on the wires
    def screen(x, y, w, plain, technical, edge=GLASS, h=sh):
        p.scope(x, y, w, h, edge)
        p.text(x + 14, y + 64, plain, 17, HEAD, SCOPE, strong=True, room=w - 22)
        p.text(x + 14, y + 85, technical, 15, TRACE, SCOPE, room=w - 22)

    screen(40, high_y, 360, "Page, clicks and tune files", "Wi-Fi")
    blocks(p, 56, high_y + 18, (50, 12, 74, 12, 30, 12, 90), TRACE)
    screen(40, low_y, 360, "Notes and knob moves", "USB MIDI")
    for i, (a, b, size) in enumerate(((0, 18, 40), (46, 8, 26), (80, 24, 60), (150, 14, 34), (196, 4, 70), (276, 18, 36))):
        p.rect(56 + a, low_y + 10 + b, size, 7, TRACE, "none", 2)
    screen(430, low_y, 370, "Commands and notes, answers back", "Serial link (UART), 3 wires, 1 Mbit/s", ACCENT, 126)
    p.text(444, low_y + 111, "Both ends share this code:", 15, VALUE, SCOPE)
    folder(p, 648, low_y + 111, "common/", SCOPE)
    blocks(p, 446, low_y + 12, (26, 60, 12, 40, 100, 12), ACCENT, 12)
    blocks(p, 486, low_y + 30, (12, 12, 90, 12, 64), TRACE, 12)
    chevron_x = 446 + 250 + 6 * 6 + 12
    p.path("M%g %gl7 6l-7 6" % (chevron_x, low_y + 12), ACCENT, 3)
    p.path("M458 %gl-7 6l7 6" % (low_y + 30), TRACE, 3)
    screen(800, high_y, 360, "The finished sound, as numbers", "I2S, 3 wires")
    p.trace(pulse(816, high_y + 20, 328, 6, 22, 0.5), TRACE, 1.6)
    p.trace(pulse(816, high_y + 38, 328, 6, 2, 0.5), TRACE, 1.6)

    up, down = high_y + sh + 3, low_y - 3
    p.wire([(130, sy), (130, up)], start=True)
    p.wire([(330, up), (330, sy)], start=True)
    p.wire([(130, se), (130, down)])
    p.wire([(330, down), (330, se)])
    p.wire([(510, se), (510, down)], ACCENT, 7, start=True)
    p.wire([(720, down), (720, se)], ACCENT, 7, start=True)
    p.wire([(880, sy), (880, up)])
    p.wire([(1085, up), (1085, sy)])

    p.text(830, low_y + 28, "Also plays with no host", 17, HEAD, "#1a130d", strong=True)
    p.lines(830, low_y + 51, ("Plug the module into a PC by USB, open", "a serial terminal and type demo to hear", "its built-in tune."),
            15, 20, fill=QUIET, on="#1a130d")
    legend(p, 26, 1056)
    return p


def rp2350():
    p = Picture("rp2350", 952, "Inside the RP2350-Zero", (
        "Core 0 reads the serial wire and the USB console and hands messages to core 1 through a queue. Core 1 carries "
        "them out and makes the sound: a command desk, then the tune player or the keyboard synth, the SID chip in "
        "software, a block maker and the sound output to the amplifier."))
    title_bar(p, "Inside the RP2350-Zero",
              "The chip has two processor cores. Core 0 talks to the outside. Core 1 makes the sound and never waits.")
    ms = N["block"] * 1000.0 / N["rate"]
    pin = {name: gp for gp, name, _, _ in PINS}

    # Outside
    p.rect(20, 172, 126, 59, PANEL, EDGE, 6)
    p.text(32, 196, "Your PC", 17, HEAD, strong=True)
    p.text(32, 216, "USB", 15, QUIET)
    p.rect(20, 243, 126, 372, PANEL, EDGE, 6)
    p.text(32, 270, "Any host", 17, HEAD, strong=True)
    p.text(134, 299, "GP%d in" % pin["kPinUartRx"], 15, VALUE, anchor="end")
    p.text(134, 331, "GP%d out" % pin["kPinUartTx"], 15, VALUE, anchor="end")
    p.text(134, 595, "GP%d busy" % pin["kPinBusy"], 15, VALUE, anchor="end")
    p.lines(32, 382, ("Serial wire,", "1 Mbit/s"), 15, 20, fill=QUIET)

    # Core 0
    silo(p, 186, 112, 300, 448, "Core 0", "talks to the outside")
    pad(p, "console", 198, 172, 276, 59, "console", None, ("type test commands",))
    pad(p, "reader", 198, 243, 276, 100, "link", None, ("puts messages together", "and drops damaged ones"))
    pad(p, "led", 198, 355, 276, 59, "lamp", None, ("GP%d: idle, playing, fault" % pin["kPinLed"],))
    pad(p, "fault", 198, 426, 276, 82, "shield", None, ("silence and a restart if", "anything hangs"))
    folder(p, 204, 541, FW_FOLDER)

    # Core 1
    silo(p, 640, 112, 540, 692, "Core 1", "makes the sound", strong=True)
    p.text(664, 191, "Over and over: make %.1f ms of sound, then carry out one message." % ms, 16, VALUE, room=500)

    def group(y, h, path):
        p.rect(652, y, 516, h, "#171310", LINE, 6)
        folder(p, 664, y + 22, path, "#171310")

    group(208, 246, "engine/")
    pad(p, "desk", 664, 243, 492, 82, "list", None, ("does what the message says, and decides", "whether a tune or the keyboard has the SID"))
    pad(p, "tune", 664, 352, 240, 90, "c64", None, ("a small C64 that runs", "the .sid file"))
    pad(p, "synth", 916, 352, 240, 90, "piano", None, ("sounds, voices, glide,", "vibrato, filter moves"))
    group(472, 160, "third_party/resid16/")
    pad(p, "sid", 664, 506, 492, 116, "chip", "SID chip, in software", (), top=True)
    p.lines(710, 552, ("%d voices and one filter," % N["voices"], "6581 or 8580 sound"), 15, 19, fill=QUIET, on=RAISED)
    p.scope(916, 518, 140, 92)
    p.trace(pulse(924, 538, 124, 7, 6, 0.35), V1, 2)
    p.trace(saw(924, 564, 124, 7, 8), V2, 2)
    p.trace(triangle(924, 590, 124, 7, 7), V3, 2)
    p.scope(1068, 518, 76, 92)
    p.trace(low_pass(1073, 526, 66, 76), TRACE, 2)
    group(650, 142, FW_FOLDER)
    pad(p, "mixer", 664, 686, 240, 94, "steps", None, ("blocks of %d samples," % N["block"], "made %d ahead" % (N["blocks"] - 1)))
    pad(p, "output", 928, 686, 228, 94, "wave", None, ("timed by hardware,", "not by a core"))
    for x, y in ((784, 338), (1036, 338), (784, 464), (1036, 464), (784, 641)):
        chevron(p, x, y, up=False)
    p.path("M912 727l7 7l-7 7", ACCENT, 3)

    # Wires
    p.wire([(146, 201), (186, 201)], TRACE, 4, start=True)
    p.wire([(146, 294), (186, 294)], ACCENT, 5)
    p.wire([(186, 326), (146, 326)], TRACE, 5)
    p.wire([(474, 270), (664, 270)], ACCENT, 6)
    p.wire([(664, 316), (474, 316)], TRACE, 6)
    p.text(563, 254, "messages", 16, HEAD, GROUND, anchor="middle")
    p.text(563, 342, "answers", 16, HEAD, GROUND, anchor="middle")
    p.text(563, 362, "%d can wait" % N["queue_in"], 15, QUIET, GROUND, anchor="middle")
    p.text(563, 381, "each way", 15, QUIET, GROUND, anchor="middle")
    p.wire([(640, 590), (146, 590)], TRACE, 4)
    p.text(390, 613, "on while a tune plays or is paused", 15, QUIET, GROUND, anchor="middle")

    # Out to the amplifier
    p.scope(800, 846, 380, 88)
    p.trace(pulse(816, 862, 348, 5, 24, 0.5), TRACE, 1.5)
    p.text(814, 897, "To the amplifier", 17, HEAD, SCOPE, strong=True)
    p.text(814, 918, "I2S: GP%d and GP%d clocks, GP%d sound" % (
        pin["kPinI2sBclk"], pin["kPinI2sLrclk"], pin["kPinI2sDin"]), 15, TRACE, SCOPE, room=352)
    p.wire([(1042, 780), (1042, 843)], TRACE, 4)

    # Why
    p.rect(20, 660, 580, 214, PANEL, LINE, 6)
    p.text(36, 690, "Why it is built like this", 18, HEAD, strong=True)
    facts = (("Core 1 never waits for core 0. A slow terminal or a full", "wire must not make the sound stutter."),
             ("%d blocks wait ahead, %.0f ms. That covers a slow moment, and" % (N["blocks"] - 1, ms * (N["blocks"] - 1)),
              "keeps the delay after a key press short."),
             ("engine/ knows nothing about the board, so a PC can run and", "test the same files."))
    for i, pair in enumerate(facts):
        p.rect(37, 711 + i * 52, 8, 8, ACCENT, r=0)
        p.lines(56, 720 + i * 52, pair, 16, 21)
    legend(p, 26, 922)
    return p


def esp32():
    p = Picture("esp32", 936, "Inside the ESP32-S3", (
        "Core 0 runs the web server, which passes clicks to the tune library, the playlist, the sound bank, the "
        "keyboard profiles and the settings. Core 1 is the short way for the keyboard: USB driver, keyboard rules, serial link. The serial link "
        "to the sound module spans both cores."))
    title_bar(p, "Inside the ESP32-S3, the example host",
              "Core 0 looks after the web page. Core 1 is a fast lane that keys have to themselves.")
    esp = {name: pin for _, _, pin, name in PINS if name}
    gp = {name: n for n, _, _, name in PINS if name}

    p.rect(20, 172, 130, 128, PANEL, EDGE, 6)
    p.text(32, 202, "Browser", 18, HEAD, strong=True)
    p.text(32, 224, "Wi-Fi", 15, QUIET)
    p.rect(20, 566, 130, 70, PANEL, EDGE, 6)
    p.text(32, 596, "Keyboard", 18, HEAD, strong=True)
    p.text(32, 618, "USB MIDI", 15, QUIET)

    silo(p, 186, 112, 828, 366, "Core 0", "the web page and everything that may take a moment")
    silo(p, 186, 506, 828, 146, "Core 1", "keys only", strong=True, vents=False)
    p.rect(424, 166, 382, 286, "#171310", LINE, 6)
    pad(p, "web", 200, 172, 190, 128, None, None, ("sends the page,", "takes your clicks,", "shows what plays"))
    pad(p, "wifi", 200, 312, 190, 126, None, None, ("its own hotspot,", "or joins your", "network"))
    for i, (part, icon, sub) in enumerate((
            ("library", "cassette", "your .sid files, and how long they are"),
            ("playlist", "list", "picks a tune and sends it over"),
            ("bank", "faders", "ready-made sounds and your own"),
            ("profiles", "piano", "knobs, sounds and split of each one"),
            ("settings", "steps", "volume, chip type and the rest"))):
        pad(p, part, 436, 172 + i * 56, 358, 50, icon, None, (sub,))
    folder(p, 206, 465, ESP_FOLDER)
    pad(p, "usb", 200, 566, 250, 70, "piano", None, ("finds it and reads it",))
    pad(p, "midi", 490, 566, 304, 70, "din", None, ("channel, transpose, knobs",))

    # The serial link has work on both cores
    done = repo.built("link")
    back = RAISED if done else WELL
    p.rect(846, 172, 154, 464, back, EDGE if done else QUIET, 5, dash=None if done else "5 4")
    if not done:
        p.path(PENCIL, fill=QUIET, extra=' transform="translate(982 179) scale(1.2)"')
    p.text(858, 200, "Serial link", 17, HEAD, back, strong=True)
    p.lines(858, 372, ("One question", "at a time, then", "it waits for", "the answer."), 15, 20, fill=QUIET, on=back)
    p.lines(858, 548, ("Notes go", "straight out."), 15, 20, fill=VALUE, on=back)
    for y, name, way in ((236, "kPinModuleTx", "out"), (282, "kPinModuleRx", "in"), (328, "kPinModuleBusy", "busy")):
        p.text(990, y + 5, "%d %s" % (esp[name], way), 15, VALUE, back, anchor="end")

    p.rect(1060, 172, 120, 230, PANEL, STRONG_EDGE, 6, 2)
    p.text(1072, 202, "Module", 18, HEAD, strong=True)
    for y, name in ((236, "kPinModuleTx"), (282, "kPinModuleRx"), (328, "kPinModuleBusy")):
        p.text(1072, y + 5, "GP%d" % gp[name], 15, VALUE)
    p.lines(1072, 366, ("Plus a", "ground wire"), 15, 19, fill=QUIET)

    p.wire([(150, 236), (200, 236)], TRACE, 4, start=True)
    p.wire([(390, 236), (424, 236)], TRACE, 4, start=True)
    p.wire([(806, 270), (846, 270)], TRACE, 4, start=True)
    p.wire([(1000, 236), (1060, 236)], ACCENT, 5)
    p.wire([(1060, 282), (1000, 282)], TRACE, 5)
    p.wire([(1060, 328), (1000, 328)], TRACE, 4)
    p.wire([(150, 601), (200, 601)], ACCENT, 6)
    p.wire([(450, 601), (490, 601)], ACCENT, 6)
    p.wire([(794, 601), (846, 601)], ACCENT, 6)
    p.wire([(640, 566), (640, 452)], TRACE, 4)
    p.text(656, 498, "knobs you assigned", 15, QUIET, GROUND)

    p.rect(20, 680, 400, 196, PANEL, LINE, 6)
    p.text(36, 710, "Kept after power-off", 18, HEAD, strong=True)
    p.icon("floppy", 37, 728, 2)
    p.lines(72, 742, ("Tunes, your own sounds and the", "keyboard profiles: %.1f MB of flash" % (N["tunes_size"] / 1048576.0)), 16, 21)
    p.icon("steps", 37, 786, 2)
    p.lines(72, 800, ("Settings and your Wi-Fi network,", "in a separate part of flash"), 16, 21)

    p.rect(440, 680, 740, 196, PANEL, LINE, 6)
    p.text(456, 710, "Why it is built like this", 18, HEAD, strong=True)
    facts = (("A key goes from the USB port to the serial wire without waiting for the web", "page, for flash or for an answer."),
             ("A tune is sent in pieces of %d bytes, so a key pressed during a load still" % N["chunk"], "gets through."),
             ("Another host needs only the serial link. The rest of this board is extra.",))
    for i, pair in enumerate(facts):
        p.rect(457, 731 + i * 52, 8, 8, ACCENT, r=0)
        p.lines(476, 740 + i * 52, pair, 16, 21, room=696)
    legend(p, 26, 912)
    return p


def step(p, number, part, x, y, w, name, *sub):
    """One numbered step of a story. Dashed like any other part that is not in the repo."""
    h = 82
    done = repo.built(part)
    back = RAISED if done else WELL
    p.rect(x, y, w, h, back, EDGE if done else QUIET, 5, dash=None if done else "5 4")
    if not done:
        p.path(PENCIL, fill=QUIET, extra=' transform="translate(%g %g) scale(1.2)"' % (x + w - 18, y + 7))
    badge(p, number, x + 24, y + h / 2)
    top = y + (h - 17 - 19 * len(sub)) / 2 + 15
    p.text(x + 48, top, name, 17, HEAD, back, strong=True, room=w - (74 if not done else 56))
    p.lines(x + 48, top + 19, sub, 15, 19, fill=QUIET, on=back, room=w - 56)


def badge(p, number, x, y):
    p.add('<circle cx="%g" cy="%g" r="14" fill="%s"/>' % (x, y, ACCENT))
    p.text(x, y + 6, str(number), 17, "#1a0b00", ACCENT, strong=True, anchor="middle")


def story(name, title, line, description, device, draw_hand, hand_text, wire_name, host, module, heard, back):
    """Four lanes. The steps go down the host and up the module, so no wire has to cross a lane."""
    p = Picture(name, 600 if back else 560, title, description)
    title_bar(p, title, line)
    top, low = 112, 474
    rows = (178, 276, 374)
    silo(p, 20, top, 214, 226 if back else low - top, device, hand_text[0])
    badge(p, 1, 44, 188)
    p.text(66, 194, hand_text[1], 17, HEAD, strong=True, room=164)
    draw_hand(p, 36, 216)
    silo(p, 284, top, 310, low - top, "ESP32-S3", "the example host")
    silo(p, 664, top, 310, low - top, "RP2350-Zero", "the sound module", strong=True)
    silo(p, 1024, top, 156, low - top, "Speaker", "through the amp")
    number = 2
    for y, (part, what, sub) in zip(rows if len(host) == 3 else (rows[0], rows[2]), host):
        step(p, number, part, 296, y, 286, what, *sub)
        number += 1
    for y, (part, what, sub) in zip(reversed(rows), module):
        step(p, number, part, 676, y, 286, what, *sub)
        number += 1
    if len(host) == 3:
        chevron(p, 439, 268, up=False)
        chevron(p, 439, 366, up=False)
    else:
        p.wire([(439, 260), (439, 374)], ACCENT, 4)
    for y in (268, 366):
        chevron(p, 819, y)
    p.scope(1038, 182, 128, 84)
    p.trace(mixed(1046, 224, 112, 28), TRACE, 2.5)
    badge(p, number, 1050, 300)
    p.lines(1074, 306, heard, 16, 21, fill=HEAD, room=104)
    p.wire([(234, 219), (296, 219)], TRACE, 4)
    p.wire([(582, 415), (676, 415)], ACCENT, 7)
    p.wire([(962, 219), (1024, 219)], TRACE, 4)
    p.text(259, 204, wire_name, 15, TRACE, GROUND, anchor="middle")
    p.text(629, 398, "serial", 15, VALUE, GROUND, anchor="middle")
    p.text(999, 204, "I2S", 15, TRACE, GROUND, anchor="middle")
    if back:
        label, words, draw_back = back
        p.rect(20, 364, 214, low - 364, PANEL, EDGE, 6)
        draw_back(p)
        p.wire([(819, low), (819, 506), (127, 506), (127, low)], TRACE, 4)
        p.text(473, 530, label, 16, HEAD, GROUND, anchor="middle")
        p.text(473, 550, words, 15, QUIET, GROUND, anchor="middle")
    legend(p, 26, p.height - 14 if back else p.height - 30)
    return p


def follow_play():
    def button(p, x, y):
        p.rect(x, y + 14, 182, 82, "#060505", EDGE, 6)
        for i, shape in enumerate(("M0 0v28M6 14l18-14v28z", "M2 0l24 14l-24 14z", "M2 2h24v24h-24z")):
            lit = i == 1
            p.rect(x + 8 + i * 57, y + 22, 52, 62, ACCENT if lit else RAISED, "#ffa660" if lit else EDGE, 4)
            p.path(shape, "#1a0b00" if lit else TEXT, 3 if i == 0 else 1, "#1a0b00" if lit else TEXT,
                   ' transform="translate(%g %g)"' % (x + 20 + i * 57, y + 39))

    def live(p):
        p.text(32, 390, "Web page", 17, HEAD, strong=True)
        p.scope(34, 402, 186, 60)
        p.trace(pulse(42, 414, 170, 5, 8, 0.4), V1, 1.8)
        p.trace(saw(42, 432, 170, 5, 10), V2, 1.8)
        p.trace(triangle(42, 450, 170, 5, 9), V3, 1.8)

    return story(
        "follow-play", "You press play on a tune", "The tune lives on the ESP32. The module gets a copy and plays it by itself.", (
            "The web page asks the ESP32 for a tune. The ESP32 reads the file, sends it to the module in pieces and says "
            "play. The module checks it, runs the tune's own code on a C64 in software, and the SID chip makes the sound. "
            "The module sends a live view of the voices back to the page."),
        "Web page", button, ("the player", "Press play"), "Wi-Fi",
        (("library", "Read the file", ("from flash, up to 64 KB",)),
         ("playlist", "Send it over", ("in pieces of %d bytes," % N["chunk"], "each one is answered")),
         ("link", "Say play", ("once the whole file is there",))),
        (("desk", "Check the file", ("a damaged one is refused",)),
         ("tune", "Run the tune", ("a .sid file is a C64 program,", "so a C64 in software runs it")),
         ("sid", "Make the sound", ("the program sets the SID,", "the SID makes the waves"))),
        ("You hear", "the tune"),
        ("Live view of the three voices", "through the ESP32, %d times a second while a page is open" % N["view"], live))


def follow_key():
    def keys(p, x, y):
        for i in range(9):
            p.rect(x + i * 20, y + 6, 19, 98, ACCENT if i == 4 else "#3d3731", "#6f645a", 2)
        for i in (0, 1, 3, 4, 5, 7):
            p.rect(x + 13 + i * 20, y + 6, 13, 60, "#0b0a09", "#201c18", 2)

    def stopped(p):
        p.text(32, 390, "Web page", 17, HEAD, strong=True)
        p.scope(34, 402, 186, 60)
        p.text(46, 438, "Stopped by a key", 16, VALUE, SCOPE, room=170)

    return story(
        "follow-key", "You press a key on the MIDI keyboard", "The shortest way through both chips. A key always wins over a tune.", (
            "The keyboard sends a note over USB. The ESP32 applies channel and transpose and writes it straight to the "
            "serial wire. The module stops a tune if one is playing, gives the note a voice, and the SID chip makes the "
            "sound. The web page is told that the tune was stopped by a key."),
        "MIDI keyboard", keys, ("with a USB plug", "Press a key"), "USB",
        (("midi", "Apply your rules", ("which channel, how far to", "transpose, is it a button")),
         ("link", "Send it at once", ("no queue, and no waiting", "for an answer"))),
        (("desk", "Stop the tune", ("if one is playing or paused,", "and tell the host")),
         ("synth", "Give it a voice", ("up to %d notes at once, each" % N["voices"], "with the sound you picked")),
         ("sid", "Make the sound", ("the voice and the filter", "start to move"))),
        ("You hear", "the note"),
        ("\"A key stopped the tune\"", "through the ESP32, only if one was playing or paused", stopped))


def follow_slider():
    def slider(p, x, y):
        p.scope(x, y + 8, 182, 108)
        p.trace(low_pass(x + 10, y + 20, 162, 88), TRACE, 2.5)
        for i, (label, part) in enumerate((("Cutoff", 0.62), ("Resonance", 0.35))):
            yy = y + 152 + i * 50
            p.text(x, yy, label, 15, TEXT)
            p.rect(x, yy + 14, 182, 6, WELL, LINE, 3)
            p.rect(x, yy + 14, 182 * part, 6, "#b55f20", r=3)
            p.rect(x + 182 * part - 7, yy + 7, 14, 20, "#5b5148", GROUND, 2)
            p.rect(x + 182 * part - 2, yy + 7, 4, 20, ACCENT, r=0)

    return story(
        "follow-slider", "You move a slider in the sound editor", "The sound changes while you hold a note. Both chips check the value against one table.", (
            "The web page sends the newest value to the ESP32. The ESP32 changes its copy of the sound and sends the whole "
            "sound to the module. The module checks every value, notes that are sounding follow, and the SID chip makes "
            "the new sound."),
        "Web page", slider, ("the sound editor", "Move a slider"), "Wi-Fi",
        (("bank", "Change the sound", ("the ESP32 keeps the copy you", "are working on")),
         ("link", "Send the whole sound", ("%d bytes, always the newest," % N["sound_size"], "never a queue of old ones"))),
        (("desk", "Check every value", ("one out of range, and the", "whole sound is refused")),
         ("synth", "Move the held notes", ("they follow within 2 ms," if N["control"] == 500 else "they follow,", "without a new start")),
         ("sid", "Make the sound", ("with the new setting",))),
        ("You hear", "it change"), None)


def shared():
    p = Picture("shared", 664, "What both chips share", (
        "The folder common/ is built into both chips: the message list, packing and checksum, the sound tables and the "
        "factory sounds. The host uses each one to send, the module uses the same one to receive."))
    title_bar(p, "What both chips share", "One folder is built into both, so a message means the same at each end. Build both from one version.")
    silo(p, 20, 112, 330, 448, "ESP32-S3", "or any other host")
    silo(p, 850, 112, 330, 448, "RP2350-Zero", "the sound module", strong=True)
    p.rect(420, 112, 360, 448, "#171310", STRONG_EDGE, 6, 2)
    p.text(434, 135, "Shared code", 20, HEAD, "#171310", strong=True)
    folder(p, 434, 157, "common/", "#171310")
    rows = (("messages", "list", ("has a number for each", "message"), ("knows what to send",), ("knows what it was sent",)),
            ("frames", "shield", ("marks the end, adds a", "checksum"), ("packs each message",), ("drops a damaged one",)),
            ("tables", "faders", ("name, limits and unit of", "every slider"), ("the page builds its sliders", "from this table"),
             ("refuses a value outside", "the limits")),
            ("presets", "piano", ("piano, brass, bass,", "drums and more"), ("fills the list of sounds",),
             ("has them ready at power-on,", "even with no host")))
    for i, (part, icon, sub, left, right) in enumerate(rows):
        y = 176 + i * 94
        pad(p, part, 432, y, 336, 84, icon, None, sub)
        for x, words in ((36, left), (866, right)):
            p.rect(x, y, 298, 84, "#171310", LINE, 5)
            p.lines(x + 16, y + (47 if len(words) == 1 else 37), words, 16, 21, fill=TEXT, on="#171310", room=274)
        p.wire([(432, y + 42), (334, y + 42)], ACCENT, 4)
        p.wire([(768, y + 42), (866, y + 42)], ACCENT, 4)
    p.text(26, 596, "The tests on a PC use the same folder, and so does the stand-in server for working on the page without a board:",
           16, QUIET, GROUND)
    folder(p, 30, 626, "tests/", GROUND)
    folder(p, 134, 626, "host/esp32-web/tools/", GROUND)
    legend(p, 560, 626)
    return p


PICTURES = [overview, rp2350, esp32, follow_play, follow_key, follow_slider, shared]


# Page ----------------------------------------------------------------------


def table():
    rows = []
    for heading, parts in SILOS:
        rows += ["", heading + ":", "", "| Part | What it does | Where to change it | State |", "|---|---|---|---|"]
        for part in parts.split():
            name, what, where, _ = PARTS[part]
            rows.append("| %s | %s | `%s` | %s |" % (name, what, where, IN_REPO if repo.built(part) else WRITING))
    return "\n".join(rows) + "\n"


def update_page(write):
    """Fills in the table and collects the paths the page names. Returns a list of mistakes."""
    with open(PAGE, encoding="utf-8") as f:
        old = f.read()
    start, end = "<!-- parts: written by docs/tools/gen_architecture.py -->\n", "\n<!-- end of parts -->"
    if start not in old or end not in old:
        raise SystemExit("docs/architecture.md has lost the marks around its table of parts")
    new = old[:old.index(start) + len(start)] + table() + old[old.index(end):]
    if new != old and write:
        with open(PAGE, "w", encoding="utf-8", newline="\n") as f:
            f.write(new)
    named.update(re.findall(r"`([\w.-]+/[\w./-]*)`", new))
    return ["the table in docs/architecture.md is out of date, run this again without --check"] if new != old and not write else []


def main():
    parser = argparse.ArgumentParser(description="Draws the pictures of docs/architecture.md")
    parser.add_argument("--no-png", action="store_true", help="write only the SVG files")
    parser.add_argument("--check", action="store_true", help="check and write nothing")
    parser.add_argument("--scratch", default=os.path.join(ROOT, "build", "docs"), help="folder for the browser's files")
    parser.add_argument("--only", help="names of the pictures to draw, with commas")
    options = parser.parse_args()

    pictures = [draw() for draw in PICTURES]
    wrong = update_page(write=not options.check)
    wrong += [problem for p in pictures for problem in p.check()] + repo.check(named)
    for note in repo.notes:
        print("note:  " + note)
    for problem in wrong:
        print("wrong: " + problem)
    if wrong:
        raise SystemExit("%d mistakes, nothing drawn" % len(wrong))
    print("checked %d pictures, %d paths, %d pins" % (len(pictures), len(named), len(PINS)))
    if options.check:
        return
    os.makedirs(OUT, exist_ok=True)
    for p in pictures:
        if options.only and p.name not in options.only.split(","):
            continue
        path = os.path.join(OUT, p.name + ".svg")
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(p.svg())
        if not options.no_png:
            render_png(path, path[:-4] + ".png", p.height, options.scratch)
        print("wrote docs/architecture/" + p.name)


if __name__ == "__main__":
    main()
