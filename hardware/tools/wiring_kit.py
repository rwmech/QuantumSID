#!/usr/bin/env python3
# =============================================================================
# File:        wiring_kit.py
# Description: Shared drawing code for jumper wiring pictures in the house
#              style of hardware/test_module/wiring.png: white background,
#              boards from above with their printed pin names, pins in use
#              yellow and unused ones grey, one colour per wire, right-angle
#              runs with a white gap where wires cross, a number on each wire,
#              a numbered wire list and a red "Do not connect" list.
#              Used by gen_recorder_wiring.py and gen_line_out_wiring.py.
#              Every wire names its two ends; the sheet stops if a pin does not
#              exist, takes two wires, or a run is not straight.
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

# Pin order of an ESP32-S3 N16R8 dev board (DevKitC-1 layout) seen from above, antenna at top.
# Two pins of one name get "#" and a letter; only the part before "#" is printed.
S3_LEFT = ["3V3#a", "3V3#b", "RST", "4", "5", "6", "7", "15", "16", "17", "18", "8", "3", "46",
           "9", "10", "11", "12", "13", "14", "5V", "GND"]
S3_RIGHT = ["G#a", "TX", "RX", "1", "2", "42", "41", "40", "39", "38", "37", "36", "35", "0",
            "45", "48", "47", "21", "20", "19", "G#b", "G#c"]

# ESP32-DevKitC V4 (ESP32-WROOM-32, 38 pins), headers J2 and J3 as in Espressif's user guide.
WROOM_LEFT = ["3V3", "EN", "VP", "VN", "IO34", "IO35", "IO32", "IO33", "IO25", "IO26", "IO27", "IO14",
              "IO12", "GND#a", "IO13", "D2", "D3", "CMD", "5V"]
WROOM_RIGHT = ["GND#b", "IO23", "IO22", "TX", "RX", "IO21", "GND#c", "IO19", "IO18", "IO5", "IO17",
               "IO16", "IO4", "IO0", "IO2", "IO15", "D1", "D0", "CLK"]

# The PCM5102A module that is sold most, purple, six pins on one edge, as printed there.
DAC_PINS = ["SCK", "BCK", "DIN", "LCK", "GND", "VIN"]
AMP_PINS = ["LRC", "BCLK", "DIN", "GAIN", "SD", "GND", "VIN"]

YELLOW_PIN, GREY_PIN = "#ffd34d", "#777777"


def printed(name):
    return name.split("#")[0]


class Sheet:
    def __init__(self, size=(19, 14)):
        self.pins = {}      # (part, name) -> (x, y, side of the label)
        self.boards = []
        self.boxes = []
        self.texts = []
        self.wires = []
        self.lines = []
        self.size = size

    # side: where the printed name stands next to the pin: "l", "r", "u" or "d"
    def column(self, part, names, x, y0, pitch, side):
        for i, n in enumerate(names):
            self.pins[(part, n)] = (x, y0 - i * pitch, side)

    def row(self, part, names, x0, y, pitch, side):
        for i, n in enumerate(names):
            self.pins[(part, n)] = (x0 + i * pitch, y, side)

    def at(self, part, name):
        x, y, _ = self.pins[(part, name)]
        return x, y

    def board(self, x, y, w, h, colour, title, tx, ty, sub="", rotation=0, size=13):
        self.boards.append((x, y, w, h, colour, title, tx, ty, sub, rotation, size))

    def box(self, x, y, w, h, text, tx, ty, size=10, colour="#c8c8c8", textcolour="black"):
        self.boxes.append((x, y, w, h, text, tx, ty, size, colour, textcolour))

    def line(self, xs, ys, colour="#333333", lw=2.5):
        self.lines.append((xs, ys, colour, lw))

    def text(self, x, y, s, **kw):
        self.texts.append((x, y, s, kw))

    # a and b are pins (part, name), or ("split", wire number, (x, y)) for a branch off another wire.
    # via: the corners between them. tag: where the number sits. say: the line in the wire list.
    def wire(self, n, a, b, cname, colour, via, tag, say):
        self.wires.append(dict(n=n, a=a, b=b, cname=cname, colour=colour, via=via, tag=tag, say=say))

    def _point(self, end):
        if end[0] == "split":
            return end[2]
        assert end in self.pins, "no such pin %s" % (end,)
        return self.at(*end)

    def check(self):
        used = {}
        numbers = set()
        for w in self.wires:
            assert w["n"] not in numbers, "wire number %d twice" % w["n"]
            numbers.add(w["n"])
            for end in (w["a"], w["b"]):
                if end[0] == "split":
                    continue
                assert end in self.pins, "wire %d: no such pin %s" % (w["n"], end)
                assert end not in used, "pin %s used by wires %s and %d" % (end, used.get(end), w["n"])
                used[end] = w["n"]
            pts = [self._point(w["a"])] + list(w["via"]) + [self._point(w["b"])]
            for p, q in zip(pts, pts[1:]):
                assert abs(p[0] - q[0]) < 1e-6 or abs(p[1] - q[1]) < 1e-6, \
                    "wire %d: diagonal run %s %s" % (w["n"], p, q)
            w["pts"] = pts
        return used

    def render(self, out_dir, stem, title, subtitle, lists, xlim, ylim, list_top, cols=3, col_w=36):
        """lists: (x, top, heading, colour, lines) for each list beside the wire list."""
        used = self.check()
        fig, ax = plt.subplots(figsize=self.size)

        for x, y, w, h, colour, t, tx, ty, sub, rot, size in self.boards:
            ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.3", fc=colour, ec="#111", lw=1.5,
                                        zorder=3))
            ax.text(tx, ty, t, color="white", fontsize=size, ha="center", va="center", weight="bold", zorder=6,
                    rotation=rot)
            if sub:
                ax.text(tx, ty - 3, sub, color="#dddddd", fontsize=9, ha="center", va="top", zorder=6)
        for x, y, w, h, t, tx, ty, size, colour, tc in self.boxes:
            ax.add_patch(Rectangle((x, y), w, h, fc=colour, ec="#444", zorder=5))
            ax.text(tx, ty, t, fontsize=size, ha="center", va="center", zorder=6, color=tc)

        for (part, n), (x, y, side) in self.pins.items():
            on = (part, n) in used
            ax.add_patch(Circle((x, y), 0.85, fc=YELLOW_PIN if on else GREY_PIN, ec="#111", lw=0.8, zorder=8))
            c, wt = ("#ffe680", "bold") if on else ("#aaaaaa", "normal")
            if side in ("l", "r"):
                ax.text(x + (-1.5 if side == "l" else 1.5), y, printed(n), color=c, fontsize=9.5,
                        ha="right" if side == "l" else "left", va="center", weight=wt, zorder=7)
            else:
                ax.text(x, y + (1.6 if side == "u" else -1.6), printed(n), color=c, fontsize=8.5, ha="center",
                        va="bottom" if side == "u" else "top", rotation=90, weight=wt, zorder=7)

        for w in self.wires:
            xs, ys = [p[0] for p in w["pts"]], [p[1] for p in w["pts"]]
            ax.plot(xs, ys, color="white", lw=7, zorder=9, solid_joinstyle="round", solid_capstyle="butt")
            ax.plot(xs, ys, color=w["colour"], lw=3.6, zorder=10, solid_joinstyle="round")
            for end in (w["a"], w["b"]):
                if end[0] == "split":
                    ax.add_patch(Circle(end[2], 1.0, fc=w["colour"], ec="#111", lw=1.2, zorder=11))
            tx, ty = w["tag"]
            ax.add_patch(Circle((tx, ty), 1.35, fc="white", ec=w["colour"], lw=2, zorder=12))
            ax.text(tx, ty, str(w["n"]), fontsize=10, ha="center", va="center", weight="bold", zorder=13)

        for xs, ys, colour, lw in self.lines:
            ax.plot(xs, ys, color=colour, lw=lw, zorder=8)
        for x, y, s, kw in self.texts:
            ax.text(x, y, s, zorder=14, **kw)

        x0 = xlim[0] + 2
        ax.text(x0, ylim[1] - 3, title, fontsize=24, va="center")
        ax.text(x0, ylim[1] - 7, subtitle, fontsize=12, color="#444", va="center")

        ax.text(x0, list_top, "Wire list", fontsize=13, weight="bold", va="top")
        rows = (len(self.wires) + cols - 1) // cols
        for i, w in enumerate(self.wires):
            cx, cy = x0 + (i // rows) * col_w, list_top - 4 - (i % rows) * 3
            ax.plot([cx, cx + 3], [cy, cy], color=w["colour"], lw=4)
            ax.text(cx + 4, cy, "%d  %s (%s)" % (w["n"], w["say"], w["cname"]), fontsize=10.5, va="center")
        for lx, top, head, colour, items in lists:
            ax.text(lx, top, head, fontsize=13, weight="bold", color=colour, va="top")
            for i, t in enumerate(items):
                ax.text(lx, top - 4 - i * 3, t, fontsize=10.5, va="center", color=colour)

        ax.set_xlim(*xlim)
        ax.set_ylim(*ylim)
        ax.set_aspect("equal")
        ax.axis("off")
        os.makedirs(out_dir, exist_ok=True)
        fig.savefig(os.path.join(out_dir, stem + ".png"), dpi=110, bbox_inches="tight", facecolor="white")
        plt.close(fig)


def s3_board(sheet, part, x, y_top):
    """An ESP32-S3 N16R8 dev board with its pin columns, left column at x, first pin at y_top."""
    sheet.column(part, S3_LEFT, x, y_top, 3.2, "r")
    sheet.column(part, S3_RIGHT, x + 24, y_top, 3.2, "l")
    sheet.board(x - 2, y_top - 69, 28, 72, "#26262b", "ESP32-S3\nN16R8", x + 12, y_top - 22, "antenna at top")
    sheet.box(x + 5, y_top - 12, 14, 14, "WROOM-1", x + 12, y_top - 5, 9, "#b9b9b9")
    sheet.box(x + 3, y_top - 73, 7, 4, "COM", x + 6.5, y_top - 71)
    sheet.box(x + 14, y_top - 73, 7, 4, "USB", x + 17.5, y_top - 71)


def dac_board(sheet, part, x, y, order, jack="left"):
    """The purple PCM5102A module, its six pins in a column at x from y down, labels to the left.
    order: the pins from top to bottom as the module lies in the picture."""
    sheet.column(part, order, x, y, 3.2, "l")
    sheet.board(x - 19, y - 18.5, 21, 21.5, "#4b2a7b", "PCM5102A", x - 15.5, y - 8, rotation=90)
    if jack == "left":
        sheet.box(x - 25, y - 12.5, 6.5, 9, "line\nout", x - 21.75, y - 8, 9, "#c8c8c8")
