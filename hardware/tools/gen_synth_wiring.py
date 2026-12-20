#!/usr/bin/env python3
# =============================================================================
# File:        gen_synth_wiring.py
# Description: Draws the jumper wiring for the synth of the band:
#              ESP32-S3 dev board + MAX98357A breakout + speaker.
#              Writes hardware/synth_unit/wiring.png and wiring.svg.
#              Every wire is listed once in WIRES; the script stops if a wire
#              names a pin that does not exist or uses one pin twice.
# Status:      Complete listing
# Requires:    matplotlib
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: CERN-OHL-S-2.0
# =============================================================================
import os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle, Circle, FancyBboxPatch

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "synth_unit")

# Pin order as seen from above, component side up. Two pins of one name get a letter here.
AMP = ["LRC", "BCLK", "DIN", "GAIN", "SD", "GND", "VIN"]
ESP_L = ["3V3a", "3V3b", "RST", "4", "5", "6", "7", "15", "16", "17", "18", "8", "3", "46",
         "9", "10", "11", "12", "13", "14", "5V", "GND"]
ESP_R = ["GNDa", "TX", "RX", "1", "2", "42", "41", "40", "39", "38", "37", "36", "35", "0",
         "45", "48", "47", "21", "20", "19", "GNDb", "GNDc"]

pins = {}


def column(part, names, x, y0, pitch):
    for i, n in enumerate(names):
        pins[(part, n)] = (x, y0 - i * pitch)


column("AMP", AMP, 34, 66, 3.2)
column("ESP", ESP_L, 80, 82, 3.2)
column("ESP", ESP_R, 104, 82, 3.2)

A, E = "AMP", "ESP"
# number, from, to, colour name, colour, bend points between the two pins
WIRES = [
    (1, (E, "5V"), (A, "VIN"), "red", "#d62728", [(50, "A"), (50, "B")]),
    (2, (E, "4"), (A, "BCLK"), "yellow", "#d9a400", [(58, "A"), (58, "B")]),
    (3, (E, "5"), (A, "LRC"), "green", "#2ca02c", [(54, "A"), (54, "B")]),
    (4, (E, "6"), (A, "DIN"), "blue", "#1f77b4", [(62, "A"), (62, "B")]),
    (5, (E, "GND"), (A, "GND"), "black", "#222222", [(46, "A"), (46, "B")]),
]


def check():
    used = {}
    for n, a, b, *_ in WIRES:
        for p in (a, b):
            assert p in pins, "wire %d: no such pin %s" % (n, p)
            assert p not in used, "pin %s used by wires %s and %d" % (p, used.get(p), n)
            used[p] = n
    return used


def route(a, b, bends):
    (ax, ay), (bx, by) = pins[a], pins[b]
    pts = [(ax, ay)]
    for x, y in bends:
        y = by if y == "B" else ay if y == "A" else y
        pts.append((x, y))
    pts.append((bx, by))
    for p, q in zip(pts, pts[1:]):
        assert abs(p[0] - q[0]) < 1e-6 or abs(p[1] - q[1]) < 1e-6, "diagonal run %s %s" % (p, q)
    return pts


def label(n):
    return {"3V3a": "3V3", "3V3b": "3V3", "GNDa": "G", "GNDb": "G", "GNDc": "G"}.get(n, n)


def main():
    used = check()
    fig, ax = plt.subplots(figsize=(18, 14))

    def board(x, y, w, h, colour):
        ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.3", fc=colour, ec="#111", lw=1.5, zorder=3))

    def usb(x, y, w, h, text, tx, ty):
        ax.add_patch(Rectangle((x, y), w, h, fc="#c8c8c8", ec="#444", zorder=5))
        ax.text(tx, ty, text, fontsize=10, ha="center", va="center", zorder=6)

    board(19, 44.5, 17, 24, "#5b2a6e")
    ax.text(22.5, 56.5, "MAX98357A", color="white", fontsize=13, ha="center", va="center", weight="bold",
            zorder=6, rotation=90)
    board(78, 13, 28, 72, "#26262b")
    ax.text(92, 60, "ESP32-S3\nN16R8", color="white", fontsize=13, ha="center", va="center", weight="bold", zorder=6)
    ax.text(92, 57, "antenna at top", color="#dddddd", fontsize=9, ha="center", va="top", zorder=6)
    ax.add_patch(Rectangle((85, 70), 14, 14, fc="#b9b9b9", ec="#444", zorder=4))
    ax.text(92, 77, "WROOM-1", fontsize=9, ha="center", va="center", zorder=6)
    usb(83, 9, 7, 4, "COM", 86.5, 11)
    usb(94, 9, 7, 4, "USB", 97.5, 11)

    for (part, n), (x, y) in pins.items():
        on = (part, n) in used
        ax.add_patch(Circle((x, y), 0.85, fc="#ffd34d" if on else "#777", ec="#111", lw=0.8, zorder=8))
        right_edge = part == A or x > 92
        ax.text(x + (-1.5 if right_edge else 1.5), y, label(n), color="#ffe680" if on else "#aaaaaa", fontsize=9.5,
                ha="right" if right_edge else "left", va="center", weight="bold" if on else "normal", zorder=7)

    # Lower wires are drawn first, so that the gap shows where they cross
    for n, a, b, cname, colour, bends in WIRES:
        pts = route(a, b, bends)
        ax.plot([p[0] for p in pts], [p[1] for p in pts], color="white", lw=7, zorder=9, solid_joinstyle="round")
        ax.plot([p[0] for p in pts], [p[1] for p in pts], color=colour, lw=3.6, zorder=10, solid_joinstyle="round")
        tx, ty = 71, pins[a][1]
        ax.add_patch(Circle((tx, ty), 1.35, fc="white", ec=colour, lw=2, zorder=12))
        ax.text(tx, ty, str(n), fontsize=10, ha="center", va="center", weight="bold", zorder=13)

    # speaker on the amp's own terminal
    ax.add_patch(Rectangle((4, 51), 6, 9, fc="#444", ec="#111", zorder=5))
    ax.text(7, 55.5, "4 or 8\nohm\nspeaker", color="white", fontsize=8, ha="center", va="center", zorder=6)
    for y, s in ((57.5, "+"), (53.5, "-")):
        ax.plot([10, 19], [y, y], color="#333", lw=2.5, zorder=8)
        ax.text(14, y + 0.4, s, fontsize=11, ha="center", va="bottom")

    ax.text(86.5, 8.4, "PC or\ncharger", fontsize=10, ha="center", va="top")
    ax.text(98.5, 8.4, "MIDI keyboard\n(OTG, see notes)", fontsize=10, ha="center", va="top")

    ax.text(4, 99, "QuantumSID synth wiring", fontsize=24, va="center")
    ax.text(4, 95, "5 jumpers, no resistors or diodes. Boards seen from above. "
            "Wire by the printed pin names, not by position.", fontsize=12, color="#444", va="center")

    y = -1
    ax.text(4, y, "Wire list", fontsize=13, weight="bold", va="top")
    names = {A: "Amp", E: "ESP32"}
    for i, (n, a, b, cname, colour, _) in enumerate(WIRES):
        cx, cy = 4 + (i // 3) * 33, y - 4 - (i % 3) * 3
        ax.plot([cx, cx + 3], [cy, cy], color=colour, lw=4)
        ax.text(cx + 4, cy, "%d  %s %s to %s %s (%s)" % (n, names[a[0]], label(a[1]), names[b[0]], label(b[1]), cname),
                fontsize=10.5, va="center")
    ax.text(72, y, "Do not connect", fontsize=13, weight="bold", color="#b00000", va="top")
    for i, t in enumerate(["No amp before the 5V pin reads about 5 V, measured with COM plugged in",
                           "Amp GAIN and SD stay empty",
                           "Neither speaker terminal goes to GND",
                           "USB-OTG pads bridged: no computer or charger on the port USB"]):
        ax.text(72, y - 4 - i * 3, t, fontsize=10.5, va="center", color="#b00000")

    ax.set_xlim(2, 126); ax.set_ylim(-15.5, 102); ax.set_aspect("equal"); ax.axis("off")
    os.makedirs(OUT, exist_ok=True)
    for ext in ("png", "svg"):
        fig.savefig(os.path.join(OUT, "wiring." + ext), dpi=110, bbox_inches="tight", facecolor="white",
                    metadata={"Date": None} if ext == "svg" else None)


if __name__ == "__main__":
    main()
