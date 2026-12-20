#!/usr/bin/env python3
# =============================================================================
# File:        draw_activities.py
# Description: Draws what happens in the band for each thing a player does:
#              the same small map six times, with only the parts in use lit.
# Status:      Complete listing
# Requires:    matplotlib
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
# =============================================================================
import os
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.patches import Rectangle, Circle, FancyBboxPatch, Polygon

OUT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
fig, ax = plt.subplots(figsize=(20, 18.6))
KEYS, NOTES, LOOP, CLOCK = "#ff7f0e", "#9467bd", "#2ca02c", "#1f77b4"
OFF, OFFT = "#d9d9d9", "#767676"


def words(x, y, s, size=11, colour="black", weight="normal", ha="left", z=8):
    ax.text(x, y, s, fontsize=size, color=colour, weight=weight, ha=ha, va="center", zorder=z)


def arrow(pts, colour, n=None, at=None, dashed=False):
    for p, q in zip(pts, pts[1:]):
        assert p[0] == q[0] or p[1] == q[1], "diagonal run %s %s" % (p, q)
    (px, py), (x, y) = pts[-2], pts[-1]
    dx, dy = (x > px) - (x < px), (y > py) - (y < py)
    body = pts[:-1] + [(x - 1.6 * dx, y - 1.6 * dy)]
    xs, ys = zip(*body)
    ax.plot(xs, ys, color="white", lw=8, zorder=9)
    ax.plot(xs, ys, color=colour, lw=4, zorder=10, ls=(0, (2, 1)) if dashed else "-")
    ax.add_patch(Polygon([(x, y), (x - 2.4 * dx - 1.3 * dy, y - 2.4 * dy - 1.3 * dx),
                          (x - 2.4 * dx + 1.3 * dy, y - 2.4 * dy + 1.3 * dx)], fc=colour, ec="none", zorder=11))
    if n:
        tx, ty = at
        ax.add_patch(Circle((tx, ty), 1.75, fc="white", ec=colour, lw=2.4, zorder=20))
        words(tx, ty, str(n), 12, weight="bold", ha="center", z=21)


def card(x, y, w, h, colour, on, name, size=12.5):
    ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle="round,pad=0.25", fc=colour if on else OFF,
                                ec="#111" if on else "#aaa", lw=1.5, zorder=4))
    words(x + w / 2, y + h - 2.6, name, size, "white" if on else OFFT, "bold", "center")


def chip(x, y, w, text, state, on=False):
    """state: None is off, else the fill colour"""
    ax.add_patch(Rectangle((x, y), w, 4, fc=state or "#00000000", ec="#ffffff" if state else "#999", lw=1.2, zorder=6))
    words(x + w / 2, y + 2, text, 10 if w > 8 else 8.8, "white" if state else "#b5b5b5" if on else OFFT, "bold" if state else "normal", "center")


def keyboard(x, y, on, name):
    ax.add_patch(FancyBboxPatch((x, y), 15, 10, boxstyle="round,pad=0.25", fc="#3a3a3a" if on else OFF,
                                ec="#111" if on else "#aaa", lw=1.5, zorder=4))
    words(x + 7.5, y + 7.8, name, 10, "white" if on else OFFT, "bold", "center")
    for i in range(8):
        ax.add_patch(Rectangle((x + 1.2 + i * 1.6, y + 0.8), 1.5, 5, fc="white", ec="#222" if on else "#aaa", zorder=5))


LIVE, PLAY, PAUSE = "#ff7f0e", "#2ca02c", "#8a6d00"


DONE, COMING = ("WORKS", "#2ca02c", "white"), ("BEING BUILT", "#dddddd", "black")


def panel(x, y, letter, title, state, lines, keys=False, main=False, loops=None, clock=None, sid=None, drum=None,
          sidkeys=False, drumkeys=False, arrows=()):
    """sid and drum: (text and colour of the loop chip, colour of the sound chip) or None if not in use"""
    ax.add_patch(Rectangle((x - 2.5, y - 14.5), 116, 62.5, fc="#fafafa", ec="#cccccc", lw=1.2, zorder=0))
    words(x, y + 44, letter + "  " + title, 16, weight="bold")
    ax.add_patch(FancyBboxPatch((x + 90, y + 42.6), 21, 2.8, boxstyle="round,pad=0.2", fc=state[1], ec="none", zorder=5))
    words(x + 100.5, y + 44, state[0], 9.5, state[2], "bold", "center")
    keyboard(x, y + 14, keys, "Keyboard")
    card(x + 27, y + 2, 22, 34, "#26262b", main, "Main board")
    chip(x + 29, y + 20, 18, loops[0] if loops else "loops", loops[1] if loops else None, main)
    chip(x + 29, y + 9, 18, "clock", clock, main)
    for key, name, colour, base in (("sid", "SID", "#1d3a5f", 21), ("drum", "Synth", "#5b2a6e", 2)):
        s = sid if key == "sid" else drum
        card(x + 68, y + base, 22, 15, colour, s is not None, name)
        loop, sound = s if s else (None, None)
        chip(x + 69.2, y + base + 2, 11.6, loop[0] if loop else "loop", loop[1] if loop else None, s is not None)
        chip(x + 81.8, y + base + 2, 7.2, "sound", sound, s is not None)
    keyboard(x + 97, y + 23.5, sidkeys, "Own keys")
    keyboard(x + 97, y + 4.5, drumkeys, "Own keys")
    for pts, colour, n, at, *rest in arrows:
        arrow([(x + a, y + b) for a, b in pts], colour, n, (x + at[0], y + at[1]) if at else None, *rest)
    for i, t in enumerate(lines):
        words(x, y - 3.8 - i * 3.5, t, 11.3, "#222")


words(0, 211, "What happens when you play", 28)
words(0, 205.5, "The same map six times. Lit parts are in use, grey parts are not. Any other instrument works like the two shown. State of 2026-12-20.", 13.5, "#444")

L, R = 0, 122
IN, OUTS, OUTD = [(15.3, 19), (26.6, 19)], [(49.4, 31), (67.6, 31)], [(49.4, 7), (67.6, 7)]
panel(L, 150, "A", "Play an instrument directly", DONE, [
    "1  The keyboard plugged into an instrument plays that one. Works on the SID.",
    "No main board is needed. While it is in the band its own keys play too."],
    sid=(None, LIVE), sidkeys=True, arrows=[([(96.6, 28.5), (90.6, 28.5)], KEYS, None, None)])
ax.add_patch(Circle((L + 93.6, 150 + 32.6), 1.75, fc="white", ec=KEYS, lw=2.4, zorder=20))
words(L + 93.6, 150 + 32.6, "1", 12, weight="bold", ha="center", z=21)
panel(R, 150, "B", "Play any instrument from the main board", DONE, [
    "1  Pick an instrument, then play the main keyboard. Works with the SID.",
    "2  Your notes go out by radio at once, and only that instrument sounds."],
    keys=True, main=True, sid=(None, LIVE),
    arrows=[(IN, KEYS, 1, (20.8, 19)), (OUTS, NOTES, 2, (57.5, 31))])
panel(L, 83, "C", "Record on the main board, push it out", COMING, [
    "1  Play a part. You hear it on the instrument (B), and the main board records it.",
    "2  The finished loop is copied to the instrument.    3  It plays it by itself, on the beat."],
    keys=True, main=True, loops=("records", LIVE), clock=CLOCK, sid=(("plays", PLAY), PLAY),
    arrows=[(IN, KEYS, 1, (20.8, 19)), (OUTS, LOOP, 2, (55, 31)), ([(49.4, 24.5), (67.6, 24.5)], CLOCK, 3, (61, 24.5), True)])
panel(R, 83, "D", "Record on an instrument, share it", ("PLANNED", "#dddddd", "black"), [
    "1  Someone plays the instrument's own keys, and it records the loop.",
    "2  The main board gets a copy. It can now start, stop or edit it, and use it in a song."],
    main=True, loops=("gets a copy", PLAY), clock=CLOCK, drum=(("records", LIVE), LIVE), drumkeys=True,
    arrows=[([(96.6, 9.5), (90.6, 9.5)], KEYS, None, None),
            ([(67.6, 13), (58, 13), (58, 22), (49.4, 22)], LOOP, 2, (58, 17.5)),
            ([(49.4, 6), (67.6, 6)], CLOCK, None, None, True)])
ax.add_patch(Circle((R + 93.6, 83 + 13.6), 1.75, fc="white", ec=KEYS, lw=2.4, zorder=20))
words(R + 93.6, 83 + 13.6, "1", 12, weight="bold", ha="center", z=21)
panel(L, 16, "E", "Take over a part", COMING, [
    "1  Press its pad: the loop pauses.    2  You play the part live, the rest goes on.",
    "Press the pad again and the loop comes back on the next bar."],
    keys=True, main=True, clock=CLOCK, sid=(("paused", PAUSE), LIVE), drum=(("plays", PLAY), PLAY),
    arrows=[(IN, KEYS, 1, (20.8, 19)), (OUTS, NOTES, 2, (58, 31)), (OUTD, CLOCK, None, None, True)])
panel(R, 16, "F", "Play the whole song", COMING, [
    "1  The tracker says which loop each instrument plays, and from which bar.",
    "2  The clock keeps all of them together. Any part can still be taken over (E)."],
    main=True, loops=("tracker", PLAY), clock=CLOCK, sid=(("plays", PLAY), PLAY), drum=(("plays", PLAY), PLAY),
    arrows=[([(49.4, 22), (58.5, 22), (58.5, 31), (67.6, 31)], LOOP, 1, (58.5, 26.5)),
            ([(49.4, 11), (63, 11), (63, 24.5), (67.6, 24.5)], CLOCK, 2, (63, 18), True),
            ([(58.5, 22), (58.5, 13.5), (67.6, 13.5)], LOOP, None, None),
            ([(49.4, 7), (67.6, 7)], CLOCK, None, None, True)])

for i, (c, t, d) in enumerate([(KEYS, "Keys by USB", "-"), (NOTES, "Live notes by radio", "-"),
                               (LOOP, "Loops and song by radio", "-"), (CLOCK, "Clock by radio", (0, (2, 1)))]):
    x = [0, 40, 92, 152][i]
    ax.plot([x, x + 7], [-5, -5], color=c, lw=4.5, ls=d)
    words(x + 8.5, -5, t, 12.5)
words(195, -5, "Orange box: you, live", 12.5, "#b85500", "bold")

ax.set_xlim(-4, 238)
ax.set_ylim(-9, 215)
ax.set_aspect("equal")
ax.axis("off")
fig.savefig(os.path.join(OUT, "activities.png"), dpi=100, bbox_inches="tight", facecolor="white")
