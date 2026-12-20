#!/usr/bin/env python3
# =============================================================================
# File:        draw_key_path.py
# Description: Draws the way of a key from the keyboard at the main board to
#              the speaker of the SID, and the way of a web page beside it.
#              Writes docs/key-path.png.
# Status:      Complete listing
# Requires:    matplotlib
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
# =============================================================================
import os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Circle, FancyBboxPatch

OUT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
USB, RADIO, WIRE, LINE, WEB = "#ff7f0e", "#9467bd", "#2ca02c", "#222222", "#1f77b4"
fig, ax = plt.subplots(figsize=(18, 8.6))


def words(x, y, s, size=11, colour="black", weight="normal", ha="center", z=8):
    ax.text(x, y, s, fontsize=size, color=colour, weight=weight, ha=ha, va="center", zorder=z)


def board(x, y, w, h, colour, name, text):
    ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.3", fc=colour, ec="#111", lw=1.5, zorder=3))
    words(x + w / 2, y + h - 3, name, 14, "white", "bold")
    words(x + w / 2, y + h / 2 - 1.5, text, 10.5, "#dddddd")


def wire(pts, colour, n, at):
    for p, q in zip(pts, pts[1:]):
        assert p[0] == q[0] or p[1] == q[1], "diagonal run %s %s" % (p, q)
    xs, ys = zip(*pts)
    ax.plot(xs, ys, color="white", lw=7.5, zorder=9, solid_joinstyle="round", solid_capstyle="butt")
    ax.plot(xs, ys, color=colour, lw=3.8, zorder=10, solid_joinstyle="round")
    ax.add_patch(Circle(at, 1.5, fc="white", ec=colour, lw=2.2, zorder=12))
    words(at[0], at[1], str(n), 11, weight="bold", z=13)


words(0, 69, "From a key to the sound", 25, ha="left")
words(0, 64.5, "Notes take the radio, web pages take the Wi-Fi of the main board. Both are in the air side by side.", 12.5, "#444", ha="left")

board(0, 38, 20, 18, "#3a3a3a", "MIDI keyboard", "keys and knobs")
board(34, 38, 26, 18, "#26262b", "Main board", "knows which instrument\nyou picked. Has the\nonly hotspot")
ax.add_patch(FancyBboxPatch((78, 34), 80, 27, boxstyle="round,pad=0.3", fc="#f2f2f2", ec="#888", lw=1.2, zorder=1))
words(118, 59, "SID", 14, weight="bold")
board(81, 38, 18, 18, "#26262b", "ESP32-S3", "knobs of this\nkeyboard, sounds")
board(108, 38, 18, 18, "#1d3a5f", "RP2350", "makes the\nSID sound")
board(139, 38, 16, 18, "#5b2a6e", "Amp", "and speaker")
board(33, 13, 28, 13, "#3a3a3a", "Phone, tablet or PC", "on the hotspot")

wire([(20.3, 47), (33.7, 47)], USB, 1, (27, 47))
wire([(60.3, 51), (80.7, 51)], RADIO, 2, (69.5, 51))
wire([(99.3, 47), (107.7, 47)], WIRE, 3, (103.5, 47))
wire([(126.3, 47), (138.7, 47)], LINE, 4, (133.5, 47))
wire([(47, 37.7), (47, 26.3)], WEB, 5, (47, 32))
wire([(60.3, 42), (80.7, 42)], WEB, 5, (69.5, 42))

words(0, 8.5, "The ways", 13, weight="bold", ha="left")
for i, (n, c, t) in enumerate([(1, USB, "USB: the key"), (2, RADIO, "ESP-NOW radio: the key, to the instrument you picked"),
                               (3, WIRE, "Serial wire: the note"), (4, LINE, "I2S wires: the sound"),
                               (5, WEB, "Wi-Fi: web pages and updates, through the main board")]):
    x, y = (0, 62, 104)[i // 2], 4.5 - (i % 2) * 3.5
    ax.plot([x, x + 3], [y, y], color=c, lw=4)
    words(x + 4, y, "%d  %s" % (n, t), 10.5, ha="left")

ax.set_xlim(-2, 168)
ax.set_ylim(-1, 72)
ax.set_aspect("equal")
ax.axis("off")
fig.savefig(os.path.join(OUT, "key-path.png"), dpi=100, bbox_inches="tight", facecolor="white")
