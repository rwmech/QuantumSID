#!/usr/bin/env python3
# =============================================================================
# File:        draw_band.py
# Description: Draws the plan for several instruments played from one main
#              board: the units, the radio link, the web page and the audio.
# Status:      Complete listing
# Requires:    matplotlib
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
# =============================================================================
import os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle, Circle, FancyBboxPatch

OUT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
fig, ax = plt.subplots(figsize=(20, 17))


def card(x, y, w, h, colour, dashed=False):
    ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.3", fc=colour, ec="#111", lw=1.5,
                                ls="--" if dashed else "-", zorder=3))


def words(x, y, s, size=11, colour="white", weight="normal", ha="left", va="center", z=6):
    ax.text(x, y, s, fontsize=size, color=colour, weight=weight, ha=ha, va=va, zorder=z)


def wire(pts, colour, z=10):
    for p, q in zip(pts, pts[1:]):
        assert p[0] == q[0] or p[1] == q[1], "diagonal run %s %s" % (p, q)
    xs, ys = zip(*pts)
    ax.plot(xs, ys, color="white", lw=7.5, zorder=z, solid_joinstyle="round", solid_capstyle="butt")
    ax.plot(xs, ys, color=colour, lw=3.8, zorder=z + 0.5, solid_joinstyle="round")


def tag(x, y, n, colour):
    ax.add_patch(Circle((x, y), 1.5, fc="white", ec=colour, lw=2.2, zorder=20))
    words(x, y, str(n), 11, "black", "bold", "center", z=21)


def pin(x, y):
    ax.add_patch(Circle((x, y), 0.8, fc="#ffd34d", ec="#111", lw=0.8, zorder=15))


USB, RADIO, WEB, LINE = "#ff7f0e", "#9467bd", "#1f77b4", "#222222"

words(0, 117, "One keyboard, a band of boards", 27, "black")
words(0, 112.6, "Band: the main board plays every unit by radio. Solo: flip a unit's switch and it is an instrument by itself.", 13, "#444")

# keyboard and browser
card(0, 84, 24, 17, "#3a3a3a")
words(12, 97.8, "MIDI keyboard", 14, weight="bold", ha="center")
for i in range(10):
    ax.add_patch(Rectangle((2 + i * 2, 85.5), 1.9, 9.5, fc="white", ec="#222", zorder=5))
for i in (0, 1, 3, 4, 5, 7, 8):
    ax.add_patch(Rectangle((3.35 + i * 2, 89.2), 1.2, 5.8, fc="#111", zorder=6))
card(0, 43, 24, 17, "#3a3a3a")
words(12, 56.6, "Phone, tablet or PC", 13, weight="bold", ha="center")
words(12, 50, "One web page that\nlists every unit and\nopens its own page", 11, "#dddddd", ha="center")

# main board
card(38, 40, 30, 64, "#26262b")
words(53, 99.5, "Main board", 17, weight="bold", ha="center")
words(53, 95.5, "ESP32-S3, no speaker", 11, "#cccccc", ha="center")
for i, (a, b) in enumerate([("Pick", "which instrument you play"), ("Record and loop", "each part by itself"),
                            ("Take over", "pause a loop, play it live"), ("Tracker", "arrange the parts"),
                            ("Clock", "everyone starts together"), ("Hotspot", "all units join it")]):
    y = 85.5 - i * 8
    ax.add_patch(Rectangle((40.5, y), 25, 6.6, fc="#3c3c44", ec="#666", lw=1, zorder=4))
    words(42, y + 4.5, a, 12, "#ffe680", "bold")
    words(42, y + 1.9, b, 10.5)

wire([(24.3, 92), (37.7, 92)], USB)
tag(31, 92, 1, USB)
wire([(24.3, 50), (37.7, 50)], WEB)
tag(31, 50, 3, WEB)

# units
UNITS = [
    (90, "SID unit", "#1d3a5f", "SID sound", "Tunes, sounds, filter.\nRP2350 behind it today.", "ON YOUR BENCH NOW", "#2ca02c"),
    (70, "Drum unit", "#7a2e2e", "WAV player", "Loaded with a drum kit,\none sound for each key.", "NEW", "#d9a400"),
    (50, "Sample unit", "#5b2a6e", "WAV player", "Same firmware with\npiano, bass or anything.", "NEW", "#d9a400"),
    (30, "The next one", "#8a8a8a", "Any sound device", "Plugs in without changing\nthe main board.", "LATER", "#555555"),
]
wire([(68.3, 78), (76, 78)], RADIO)
wire([(76, 101), (76, 41)], RADIO)
wire([(68.3, 50), (81, 50), ], WEB)
wire([(81, 97), (81, 37)], WEB)
for y, name, colour, dev, text, state, sc in UNITS:
    later = state == "LATER"
    card(90, y, 48, 15, colour, later)
    words(92, y + 13, name, 15, weight="bold")
    ax.add_patch(FancyBboxPatch((117.5, y + 11.7), 18.5, 2.4, boxstyle="round,pad=0.2", fc=sc, ec="none", zorder=5))
    words(126.7, y + 12.9, state, 9, "black" if state == "NEW" else "white", "bold", "center")
    ax.add_patch(Rectangle((92, y + 0.9), 18, 9.6, fc="#26262b", ec="#111", zorder=4))
    words(101, y + 8.4, "ESP32-S3", 11.5, "#ffe680", "bold", "center")
    words(101, y + 4.2, "Looper, web page,\nSolo / Band switch", 10, ha="center")
    ax.add_patch(Rectangle((113, y + 0.9), 23, 9.6, fc="#00000055", ec="#111", zorder=4))
    words(124.5, y + 8.4, dev, 11.5, "#ffe680", "bold", "center")
    words(124.5, y + 4.2, text, 10, ha="center")
    ax.plot([110, 113], [y + 5.7] * 2, color="#ffd34d", lw=3, zorder=6)
    wire([(76, y + 11), (89.7, y + 11)], RADIO, 11)
    wire([(81, y + 7), (89.7, y + 7)], WEB, 11)
    pin(89.7, y + 11)
    pin(89.7, y + 7)
    if not later:
        ax.add_patch(Rectangle((92, y + 16), 24, 2.7, fc="#ffe1c2", ec=USB, lw=1.5, zorder=5))
        words(104, y + 17.3, {90: "or its own keyboard", 70: "or its own finger pads", 50: "or its own keyboard"}[y], 10, "black", ha="center")
        ax.plot([104, 104], [y + 15.3, y + 16], color=USB, lw=3.8, zorder=12)
        pin(104, y + 15.2)
    # speaker and line out
    ax.plot([138.3, 143], [y + 11.5] * 2, color="#444", lw=2.5, zorder=5)
    ax.add_patch(Rectangle((143, y + 8.9), 9.5, 5.2, fc="#444", ec="#111", zorder=5))
    words(147.7, y + 11.5, "speaker", 10, ha="center")
    x, into = {90: (160, 70), 70: (157, 66), 50: (157, 61), 30: (160, 57)}[y]
    wire([(138.3, y + 4), (x, y + 4), (x, into), (162.7, into)], LINE)
    pin(162.7, into)
    pin(138.3, y + 4)
    words(140, y + 5.9, "line out", 10, "#222")
tag(160, 84, 4, LINE)
tag(160, 45, 4, LINE)
tag(76, 91, 2, RADIO)
tag(81, 71, 3, WEB)
card(163, 52, 15, 24, "#3a3a3a")
words(170.5, 72.5, "Mixer", 14, weight="bold", ha="center")
for i in range(4):
    ax.plot([165.6 + i * 3.3] * 2, [57, 68.5], color="#999", lw=2, zorder=5)
    ax.add_patch(Rectangle((164.5 + i * 3.3, 59 + (i * 5) % 8), 2.2, 2, fc="#ffd34d", ec="#111", zorder=6))
words(170.5, 54, "optional", 10, "#cccccc", ha="center")
words(170.5, 48.8, "Plug in a cable and\nthat speaker goes off", 10, "#444", ha="center")

# how it plays
words(0, 24.5, "How a song comes together", 14, "black", "bold")
ROWS = [("Drums", "#7a2e2e", [(1, 8, "loop")]),
        ("SID bass", "#1d3a5f", [(2, 5, "loop"), (5, 7, "you play it live"), (7, 8, "loop")]),
        ("Samples", "#5b2a6e", [(3, 8, "loop")])]
x0, step = 14, 9.4
for b in range(1, 9):
    x = x0 + (b - 1) * step
    ax.plot([x, x], [6.5, 20.4], color="#bbb", lw=1, zorder=1)
    if b < 8:
        words(x + step / 2, 21.4, "bar %d" % b, 10, "#444", ha="center")
for r, (name, colour, parts) in enumerate(ROWS):
    y = 16.2 - r * 4.6
    words(0, y + 1.7, name, 12, "black")
    for a, b, t in parts:
        live = t != "loop"
        ax.add_patch(Rectangle((x0 + (a - 1) * step + 0.25, y), (b - a) * step - 0.5, 3.5,
                               fc="#ff7f0e" if live else colour, ec="#111", zorder=4))
        words(x0 + (a + b - 2) * step / 2, y + 1.7, t, 10.5, ha="center", weight="bold" if live else "normal")
words(0, 4, "One pad pauses that unit's loop so you can play it. Press it again and the loop comes back in on the next bar, in time.", 11, "#444")

# legend
words(90, 24.5, "Connections", 14, "black", "bold")
for i, (n, c, t) in enumerate([(1, USB, "USB: keys, pads and knobs, on any board"),
                               (2, RADIO, "ESP-NOW radio: MIDI and clock"),
                               (3, WEB, "Wi-Fi hotspot: web pages and updates"),
                               (4, LINE, "Audio cable, if you use a mixer")]):
    y = 20 - i * 4
    ax.plot([90, 94], [y, y], color=c, lw=4.5)
    words(95.2, y, "%d  %s" % (n, t), 11.5, "black")
words(143, 24.5, "Still to be measured", 14, "#b00000", "bold")
for i, t in enumerate(["Can the S3 make SID sound alone?", "Delay from key to sound by radio",
                       "How well loops stay in step"]):
    words(143, 20 - i * 4, t, 11.5, "#b00000")

ax.set_xlim(-2, 181)
ax.set_ylim(1, 120)
ax.set_aspect("equal")
ax.axis("off")
fig.savefig(os.path.join(OUT, "band.png"), dpi=100, bbox_inches="tight", facecolor="white")
