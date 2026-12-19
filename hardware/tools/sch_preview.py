#!/usr/bin/env python3
# =============================================================================
# File:        sch_preview.py
# Description: Renders the QuantumSID schematic (as drawn by gen_quantumsid.py)
#              to a PNG so the wiring can be checked without Fusion.
# Status:      Complete listing
# Requires:    matplotlib, gen_quantumsid.py in the same folder
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: CERN-OHL-S-2.0
# =============================================================================
import importlib.util
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("g", os.path.join(HERE, "gen_quantumsid.py"))
g = importlib.util.module_from_spec(spec)
spec.loader.exec_module(g)
G = g.G


def T(x, y, rot, ox, oy):
    """Symbol-local mm -> sheet grid units."""
    return g.rot_xy(x / G, y / G, rot, ox, oy)


def main():
    fig, ax = plt.subplots(figsize=(17, 11))
    # symbols
    for name, (ds, dev, value, *_r) in g.PARTS.items():
        ox, oy, rot = g.SCH_PLACE[name]
        pins, half_w, top, rows, plen = g.symbol_pins(ds)
        small = g.DEVICESETS[ds].get("small", False)
        if small and rows == 1:
            y1, y2 = G / 2, -G / 2
        else:
            y1, y2 = top + G, top - (rows - 1) * G - G
        corners = [(-half_w, y1), (half_w, y1), (half_w, y2), (-half_w, y2), (-half_w, y1)]
        pts = [T(x, y, rot, ox, oy) for x, y in corners]
        ax.plot([p[0] for p in pts], [p[1] for p in pts], color="#b22", lw=1.2)
        for pn, (px, py, prot) in pins.items():
            inner = px + (2 * G if not small else G) * (1 if prot == "R0" else -1)
            a, b = T(px, py, rot, ox, oy), T(inner, py, rot, ox, oy)
            ax.plot([a[0], b[0]], [a[1], b[1]], color="#b22", lw=1.0)
            if not small or ds == "SPEAKER":
                lx, ly = T(inner + (0.3 * G if prot == "R0" else -0.3 * G), py, rot, ox, oy)
                ax.text(lx, ly, pn, fontsize=6.5, va="center",
                        ha="left" if prot == "R0" else "right", color="#444")
        tl = T(-half_w, y1, rot, ox, oy)
        ax.text(ox - (half_w / G) if rot == "R0" else ox + 0.7, (oy + y1 / G + 0.35) if rot == "R0" else oy + 0.3,
                f"{name}", fontsize=8, color="black", weight="bold")
        ax.text(ox - (half_w / G) if rot == "R0" else ox + 0.7, (oy + y2 / G - 0.8) if rot == "R0" else oy - 0.6,
                value, fontsize=7, color="#333")
    # nets
    for net, sl in g.sch_segments().items():
        for seg in sl:
            for (a, b) in seg["wires"]:
                ax.plot([a[0], b[0]], [a[1], b[1]], color="#2a7", lw=1.1)
            for (x, y) in seg["junctions"]:
                ax.plot(x, y, "o", color="#2a7", ms=4.5)
            if seg["label"]:
                x, y = seg["label"]
                ax.text(x, y + 0.15, net, fontsize=6.5, color="#2a7")
            for (sname, (x, y)) in seg["supplies"]:
                if g.SUPPLIES[net] == "down":
                    ax.plot([x, x], [y, y - 0.5], color="#b22", lw=1)
                    for hw, yy in ((0.5, -0.5), (0.3, -0.7), (0.1, -0.9)):
                        ax.plot([x - hw, x + hw], [y + yy, y + yy], color="#b22", lw=1)
                    ax.text(x - 0.5, y - 1.5, net, fontsize=6.5, color="#b22")
                else:
                    ax.plot([x, x], [y, y + 0.5], color="#b22", lw=1)
                    ax.plot([x - 0.5, x + 0.5], [y + 0.5, y + 0.5], color="#b22", lw=1)
                    ax.text(x - 0.6, y + 0.75, net, fontsize=6.5, color="#b22")
    for (txt, x, y, size) in g.SCH_TEXT:
        ax.text(x, y, txt, fontsize=size * 4.2, color="#666")
    ax.set_aspect("equal")
    ax.set_xlim(-14, 50)
    ax.set_ylim(-12, 22)
    ax.axis("off")
    fig.savefig(os.path.join(os.path.dirname(HERE), "quantumsid_v0_1_schematic.png"), dpi=110,
                bbox_inches="tight")


if __name__ == "__main__":
    main()
