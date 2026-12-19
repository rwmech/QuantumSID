#!/usr/bin/env python3
# =============================================================================
# File:        gen_test_wiring.py
# Description: Draws the jumper wiring for the QuantumSID test module:
#              RP2350-Zero + MAX98357A breakout + ESP32-S3 dev board.
#              Writes hardware/test_module/wiring.png and wiring.svg.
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

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "test_module")

# Pin order as seen from above, component side up.
ZERO_L = ["5V", "GND", "3V3", "GP29", "GP28", "GP27", "GP26", "GP15", "GP14"]
ZERO_R = ["GP0", "GP1", "GP2", "GP3", "GP4", "GP5", "GP6", "GP7", "GP8"]
ZERO_B = ["GP13", "GP12", "GP11", "GP10", "GP9"]
AMP = ["LRC", "BCLK", "DIN", "GAIN", "SD", "GND", "VIN"]
ESP_L = ["3V3a", "3V3b", "RST", "4", "5", "6", "7", "15", "16", "17", "18", "8", "3", "46",
         "9", "10", "11", "12", "13", "14", "5V", "GND"]
ESP_R = ["GNDa", "TX", "RX", "1", "2", "42", "41", "40", "39", "38", "37", "36", "35", "0",
         "45", "48", "47", "21", "20", "19", "GNDb", "GNDc"]

pins = {}


def column(part, names, x, y0, pitch):
    for i, n in enumerate(names):
        pins[(part, n)] = (x, y0 - i * pitch)


column("ZERO", ZERO_L, 40, 78, 3.2)
column("ZERO", ZERO_R, 62, 78, 3.2)
for i, n in enumerate(ZERO_B):
    pins[("ZERO", n)] = (44.6 + i * 3.2, 43.5)
column("AMP", AMP, 20, 48, 3.2)
column("ESP", ESP_L, 92, 82, 3.2)
column("ESP", ESP_R, 116, 82, 3.2)

Z, A, E = "ZERO", "AMP", "ESP"
# number, from, to, colour name, colour, bend points between the two pins
WIRES = [
    (1, (Z, "5V"), (A, "VIN"), "red", "#d62728", [(2.2, 78), (2.2, 23), (25.5, 23), (25.5, "B")]),
    (2, (Z, "GP9"), (A, "BCLK"), "yellow", "#d9a400", [(None, 32), (31, 32), (31, "B")]),
    (3, (Z, "GP10"), (A, "LRC"), "green", "#2ca02c", [(None, 35), (34, 35), (34, "B")]),
    (4, (Z, "GP11"), (A, "DIN"), "blue", "#1f77b4", [(None, 38), (28, 38), (28, "B")]),
    (5, (Z, "GND"), (E, "GND"), "black", "#222222", [(35, "A"), (35, 88), (80, 88), (80, "B")]),
    (6, (A, "GND"), (E, "GNDb"), "brown", "#8c564b", [(28, "A"), (28, 3), (124, 3), (124, "B")]),
    (7, (Z, "GP0"), (E, "16"), "orange", "#ff7f0e", [(76, "A"), (76, "B")]),
    (8, (Z, "GP1"), (E, "17"), "purple", "#9467bd", [(73, "A"), (73, "B")]),
    (9, (Z, "GP2"), (E, "18"), "grey", "#7f7f7f", [(70, "A"), (70, "B")]),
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
        x = pts[-1][0] if x is None else x
        y = by if y in (None, "B") else ay if y == "A" else y
        pts.append((x, y))
    pts.append((bx, by))
    for p, q in zip(pts, pts[1:]):
        assert abs(p[0] - q[0]) < 1e-6 or abs(p[1] - q[1]) < 1e-6, "diagonal run %s %s" % (p, q)
    return pts


def label(n):
    return {"3V3a": "3V3", "3V3b": "3V3", "GNDa": "G", "GNDb": "G", "GNDc": "G"}.get(n, n)


def main():
    used = check()
    fig, ax = plt.subplots(figsize=(19, 14))

    def board(x, y, w, h, colour, title, sub, tx, ty):
        ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.3", fc=colour, ec="#111", lw=1.5, zorder=3))
        ax.text(tx, ty, title, color="white", fontsize=13, ha="center", va="center", weight="bold", zorder=6,
                rotation=0 if sub else 90)
        ax.text(tx, ty - 3, sub, color="#dddddd", fontsize=9, ha="center", va="top", zorder=6)

    def usb(x, y, w, h, text, tx, ty, va="center"):
        ax.add_patch(Rectangle((x, y), w, h, fc="#c8c8c8", ec="#444", zorder=5))
        ax.text(tx, ty, text, fontsize=10, ha="center", va=va, zorder=6)

    board(38, 41.5, 26, 39.5, "#1d3a5f", "RP2350-\nZero", "USB-C at top", 51, 67)
    usb(47.5, 79.5, 7, 4, "USB-C: PC\n(flash + power)", 51, 84.2, "bottom")
    board(5, 26.5, 17, 24, "#5b2a6e", "MAX98357A", "", 8.5, 38.5)
    board(90, 13, 28, 72, "#26262b", "ESP32-S3\nN16R8", "antenna at top", 104, 60)
    ax.add_patch(Rectangle((97, 70), 14, 14, fc="#b9b9b9", ec="#444", zorder=4))
    ax.text(104, 77, "WROOM-1", fontsize=9, ha="center", va="center", zorder=6)
    usb(95, 9, 7, 4, "COM", 98.5, 11)
    usb(106, 9, 7, 4, "USB", 109.5, 11)

    for (part, n), (x, y) in pins.items():
        on = (part, n) in used
        ax.add_patch(Circle((x, y), 0.85, fc="#ffd34d" if on else "#777", ec="#111", lw=0.8, zorder=8))
        c, w = ("#ffe680", "bold") if on else ("#aaaaaa", "normal")
        if part == Z and n in ZERO_B:
            ax.text(x, y + 1.6, label(n), color=c, fontsize=8.5, ha="center", va="bottom", rotation=90, weight=w, zorder=7)
        else:
            right_edge = (part == A) or (part == Z and n in ZERO_R) or (part == E and n in ESP_R and x > 100)
            ax.text(x + (-1.5 if right_edge else 1.5), y, label(n), color=c, fontsize=9.5,
                    ha="right" if right_edge else "left", va="center", weight=w, zorder=7)

    tags = {1: (2.2, 60), 2: (40, 32), 3: (40, 35), 4: (40, 38), 5: (66, 88), 6: (60, 3),
            7: (84, None), 8: (84, None), 9: (84, None)}
    for n, a, b, cname, colour, bends in WIRES:
        pts = route(a, b, bends)
        ax.plot([p[0] for p in pts], [p[1] for p in pts], color="white", lw=7, zorder=9, solid_joinstyle="round")
        ax.plot([p[0] for p in pts], [p[1] for p in pts], color=colour, lw=3.6, zorder=10, solid_joinstyle="round")
        tx, ty = tags[n]
        ty = pins[b][1] if ty is None else ty
        ax.add_patch(Circle((tx, ty), 1.35, fc="white", ec=colour, lw=2, zorder=12))
        ax.text(tx, ty, str(n), fontsize=10, ha="center", va="center", weight="bold", zorder=13)

    # speaker on the amp's own terminal
    ax.add_patch(Rectangle((-9, 33), 6, 9, fc="#444", ec="#111", zorder=5))
    ax.text(-6, 37.5, "4 or 8\nohm\nspeaker", color="white", fontsize=8, ha="center", va="center", zorder=6)
    for y, s in ((39.5, "+"), (35.5, "-")):
        ax.plot([-3, 5.2], [y, y], color="#333", lw=2.5, zorder=8)
        ax.text(-0.6, y + 0.4, s, fontsize=11, ha="center", va="bottom")

    ax.text(98.5, 8.6, "PC or\ncharger", fontsize=10, ha="center", va="top",
            bbox=dict(fc="white", ec="none", pad=1), zorder=14)
    ax.text(109.5, 8.6, "MIDI keyboard\n(OTG, see notes)", fontsize=10, ha="center", va="top",
            bbox=dict(fc="white", ec="none", pad=1), zorder=14)

    ax.text(-9, 99, "QuantumSID test module wiring", fontsize=24, va="center")
    ax.text(-9, 95, "9 female jumpers, no breadboard, no resistors or diodes. Boards seen from above. "
            "Wire by the printed pin names, not by position.", fontsize=12, color="#444", va="center")

    y = -1
    ax.text(-9, y, "Wire list", fontsize=13, weight="bold", va="top")
    names = {Z: "Zero", A: "Amp", E: "ESP32"}
    for i, (n, a, b, cname, colour, _) in enumerate(WIRES):
        cx, cy = -9 + (i // 3) * 33, y - 4 - (i % 3) * 3
        ax.plot([cx, cx + 3], [cy, cy], color=colour, lw=4)
        ax.text(cx + 4, cy, "%d  %s %s to %s %s (%s)" % (n, names[a[0]], label(a[1]), names[b[0]], label(b[1]), cname),
                fontsize=10.5, va="center")
    ax.text(92, y, "Do not connect", fontsize=13, weight="bold", color="#b00000", va="top")
    for i, t in enumerate(["No 5V or 3V3 wire between Zero and ESP32", "Amp GAIN and SD stay empty",
                           "Neither speaker terminal goes to GND"]):
        ax.text(92, y - 4 - i * 3, t, fontsize=10.5, va="center", color="#b00000")

    ax.set_xlim(-11, 131); ax.set_ylim(-12.5, 102); ax.set_aspect("equal"); ax.axis("off")
    os.makedirs(OUT, exist_ok=True)
    for ext in ("png", "svg"):
        fig.savefig(os.path.join(OUT, "wiring." + ext), dpi=110, bbox_inches="tight", facecolor="white",
                    metadata={"Date": None} if ext == "svg" else None)


if __name__ == "__main__":
    main()
