#!/usr/bin/env python3
# =============================================================================
# File:        preview.py
# Description: Renders a top-view preview of the QuantumSID board with
#              unrouted nets drawn as dashed airwires
# Status:      Complete listing
# Requires:    matplotlib, gen_quantumsid.py in the same folder
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: CERN-OHL-S-2.0
# =============================================================================
import importlib.util, os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle, Circle

spec = importlib.util.spec_from_file_location("g", os.path.join(os.path.dirname(__file__), "gen_quantumsid.py"))
g = importlib.util.module_from_spec(spec); spec.loader.exec_module(g)

fig, ax = plt.subplots(figsize=(10, 7.2))
ax.add_patch(Rectangle((0, 0), g.BOARD_W, g.BOARD_H, fc="#1f5f3a", ec="k"))
for name, (ds, dev, val, lcsc, _s, (bx, by, rot)) in g.PARTS.items():
    pkg = g.DEVICESETS[ds]["devices"][dev][0]
    _p, _sm, gr = g.PACKAGES[pkg][0]()
    for (layer, x1, y1, x2, y2, w) in gr:
        a = g.rot_xy(x1, y1, rot, bx, by); b = g.rot_xy(x2, y2, rot, bx, by)
        ax.plot([a[0], b[0]], [a[1], b[1]], color="white" if layer == 21 else "#9ad", lw=0.8)
    ax.text(bx, by, name, color="yellow", fontsize=8, ha="center", va="center", weight="bold")
for (part, pad, x, y, w, h) in g.pad_boxes():
    ax.add_patch(Rectangle((x - w / 2, y - h / 2), w, h, fc="#d4a74a", ec="none"))
for (hx, hy) in g.HOLES:
    ax.add_patch(Circle((hx, hy), g.HOLE_DRILL / 2, fc="black"))
# airwires: chain each net's pads in order of nearest neighbour
cols = {"GND": "#888", "+5V": "red", "VHOST": "orange", "+3V3": "magenta"}
pads = {(p, n): (x, y) for (p, n, x, y, w, h) in g.pad_boxes()}
for net, members in g.NETS.items():
    pts = []
    for part, pin in members:
        ds, dev = g.PARTS[part][0], g.PARTS[part][1]
        pad = g.DEVICESETS[ds]["devices"][dev][1][pin].split()[0]
        pts.append(pads[(part, pad)])
    for a, b in zip(pts, pts[1:]):
        ax.plot([a[0], b[0]], [a[1], b[1]], color=cols.get(net, "cyan"), lw=0.6, ls="--")
for (txt, x, y, s) in g.SILK_TEXT:
    ax.text(x, y, txt, color="white", fontsize=s * 6)
ax.set_xlim(-2, g.BOARD_W + 2); ax.set_ylim(-2, g.BOARD_H + 2); ax.set_aspect("equal")
ax.set_title("QuantumSID v0.1, top view (mm), dashed = unrouted nets")
fig.savefig(os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "quantumsid_v0_1_preview.png"), dpi=130, bbox_inches="tight")
