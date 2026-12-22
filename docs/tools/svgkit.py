#!/usr/bin/env python3
# =============================================================================
# File:        svgkit.py
# Description: Small SVG drawing kit for the QuantumSID pictures: the colours of
#              the web page, text, icons, wires and scope screens. It refuses a
#              picture with text that is too small, too faint or too long for its
#              box, text on text, a wire through text, or two wires that cross.
# Status:      Complete listing
# Requires:    Python 3.7 or later, standard library only. PNG output also needs
#              an installed Brave, Chrome, Edge or Chromium.
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
# =============================================================================
import os
import shutil
import subprocess
from xml.sax.saxutils import escape

WIDTH = 1200        # drawing units, every picture
SHOWN = 900         # pixels that GitHub gives a picture in a README
MIN_TEXT = 11.0     # smallest text in pixels at that width
FONT = "Bahnschrift, 'DIN Alternate', Roboto, 'Helvetica Neue', Arial, sans-serif"

# The same names and values as in host/esp32-web/web/app.css
GROUND, PANEL, WELL, RAISED = "#0d0b0a", "#1e1b18", "#0a0908", "#2d2824"
LINE, EDGE = "#38322d", "#564d45"
TEXT, QUIET, HEAD, VALUE = "#dad1c6", "#a3988b", "#e2d8cb", "#ffb27a"
ACCENT, STRONG, STRONG_EDGE = "#ff8526", "#42240f", "#c2631d"
V1, V2, V3, TRACE = "#00f0ff", "#ff3399", "#ffe81a", "#9fc6c9"
SCOPE, GRID, AXIS, GLASS = "#000000", "#0b2529", "#1d5a61", "#123c42"
STRIPES = ("#a2306c", "#c2631d", "#b5961d", "#157f88", "#4a423b")

# Pixel icons, 12 by 9. The first eight are the web page's own.
ICONS = {
    "cassette": "M0 1h12v1h-12zM0 2h1v6h-1zM2 2h8v1h-8zM11 2h1v6h-1zM2 3h1v2h-1zM5 3h2v2h-2zM9 3h1v2h-1zM2 5h8v1h-8zM3 7h6v1h-6zM0 8h12v1h-12z",
    "piano": "M0 0h12v1h-12zM0 1h1v6h-1zM3 1h2v4h-2zM7 1h2v4h-2zM11 1h1v6h-1zM4 5h1v2h-1zM8 5h1v2h-1zM0 7h12v1h-12z",
    "din": "M3 0h6v1h-6zM1 1h10v1h-10zM1 2h4v1h-4zM7 2h4v1h-4zM0 3h2v1h-2zM4 3h4v1h-4zM10 3h2v1h-2zM0 4h12v1h-12zM0 5h1v1h-1zM3 5h6v1h-6zM11 5h1v1h-1zM0 6h12v1h-12zM1 7h4v1h-4zM7 7h4v1h-4zM3 8h2v1h-2zM7 8h2v1h-2z",
    "faders": "M2 0h1v2h-1zM6 0h1v4h-1zM10 0h1v3h-1zM1 2h3v2h-3zM9 3h3v2h-3zM2 4h1v4h-1zM5 4h3v2h-3zM10 5h1v3h-1zM6 6h1v2h-1z",
    "floppy": "M1 0h10v1h-10zM1 1h1v2h-1zM8 1h3v1h-3zM8 2h2v1h-2zM1 3h10v1h-10zM1 4h4v2h-4zM7 4h4v2h-4zM1 6h10v1h-10zM1 7h4v2h-4zM7 7h4v2h-4z",
    "chip": "M2 1h1v1h-1zM4 1h1v1h-1zM7 1h1v1h-1zM9 1h1v1h-1zM1 2h10v1h-10zM1 3h2v2h-2zM10 3h1v3h-1zM1 5h1v1h-1zM1 6h10v1h-10zM2 7h1v1h-1zM4 7h1v1h-1zM7 7h1v1h-1zM9 7h1v1h-1z",
    "aerial": "M1 0h1v1h-1zM10 0h1v1h-1zM0 1h1v3h-1zM3 1h1v1h-1zM8 1h1v1h-1zM11 1h1v3h-1zM2 2h1v1h-1zM5 2h2v5h-2zM9 2h1v1h-1zM3 3h1v1h-1zM8 3h1v1h-1zM1 4h1v1h-1zM10 4h1v1h-1zM4 7h4v1h-4z",
    "sound": "M4 0h1v1h-1zM3 1h2v1h-2zM7 1h1v1h-1zM1 2h4v5h-4zM8 2h1v1h-1zM6 3h1v1h-1zM9 3h1v3h-1zM7 4h1v1h-1zM6 5h1v1h-1zM8 6h1v1h-1zM3 7h2v1h-2zM7 7h1v1h-1zM4 8h1v1h-1z",
}


def _bitmap(rows):
    path = ""
    for y, row in enumerate(rows.split("/")):
        x = 0
        while x < len(row):
            if row[x] == "#":
                end = x
                while end < len(row) and row[end] == "#":
                    end += 1
                path += "M%d %dh%dv1h-%dz" % (x, y, end - x, end - x)
                x = end
            x += 1
    return path


for _name, _rows in {
    "list": "##.########./............/##.########./............/##.######.../............/##.########./............/##.####.....",
    "link": "...##..##.../...##..##.../...##..##.../.##########./.##########./..########../...######.../.....##...../.....##.....",
    "c64": ".##########./.#........#./.#.##.....#./.#........#./.##########./............/############/#.#.#.#.#.##/############",
    "console": "############/#..........#/#.#........#/#..#.......#/#.#........#/#....###...#/#..........#/############/............",
    "lamp": ".....##...../.#...##...#./..#......#../....####..../.##.####.##./....####..../..#......#../.#...##...#./.....##.....",
    "shield": "..########../..########../..###..###../..###..###../..########../..###..###../...######.../....####..../.....##.....",
    "wave": "............/.####......./.#..#......./.#..#......./.#..#..#..../##..#..#..##/....#..#..#./....#..#..#./....####.##.",
    "steps": "............/##########../............/##########../............/##########../............/##########../............",
    "folder": "............/.####......./.#...#####../.#........#../.#........#../.#........#../.#........#../.##########../............",
    "page": "############/#.#.#......#/############/#..........#/#.###.####.#/#.###.####.#/#..........#/#.########.#/############",
    "speaker": "..########../..#......#../..#..##..#../..#......#../..#.####.#../..#.#..#.#../..#.####.#../..#......#../..########..",
}.items():
    ICONS[_name] = _bitmap(_rows)

# Letter widths of Helvetica and Arial in 1/1000 of the size, from space to ~
_W = [278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278] + [556] * 10 + [
    278, 278, 584, 584, 584, 556, 1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833,
    722, 778, 667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556, 333, 556,
    556, 500, 556, 556, 278, 556, 556, 222, 222, 500, 222, 833, 556, 556, 556, 556, 333, 500, 278, 556,
    500, 722, 500, 500, 500, 334, 260, 334, 584]


def text_width(text, size, strong=False):
    """Width in Arial. The fonts of the stack are as wide or narrower."""
    total = sum(_W[ord(c) - 32] for c in text)
    return total * size / 1000 * (1.06 if strong else 1)


def _light(colour):
    parts = [int(colour[i:i + 2], 16) / 255 for i in (1, 3, 5)]
    r, g, b = [c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4 for c in parts]
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


def contrast(a, b):
    high, low = sorted((_light(a), _light(b)), reverse=True)
    return (high + 0.05) / (low + 0.05)


class Picture:
    """Collects shapes, then checks and writes one SVG."""

    def __init__(self, name, height, title, description):
        self.name, self.height, self.title, self.description = name, height, title, description
        self.out, self.texts, self.wires, self.problems = [], [], [], []
        self.alt = description

    def add(self, markup):
        self.out.append(markup)

    def rect(self, x, y, w, h, fill="none", stroke="none", r=5, width=1, dash=None, extra=""):
        self.add('<rect x="%g" y="%g" width="%g" height="%g" rx="%g" fill="%s" stroke="%s" stroke-width="%g"%s%s/>' % (
            x, y, w, h, r, fill, stroke, width, ' stroke-dasharray="%s"' % dash if dash else "", extra))

    def path(self, d, stroke="none", width=1, fill="none", extra=""):
        self.add('<path d="%s" fill="%s" stroke="%s" stroke-width="%g" stroke-linejoin="round"%s/>' % (
            d, fill, stroke, width, extra))

    def text(self, x, y, text, size=15, fill=TEXT, on=PANEL, strong=False, anchor="start", room=None):
        """`y` is the base line, `on` the colour behind, `room` the width it must fit."""
        width = text_width(text, size, strong)
        left = x - {"start": 0, "middle": width / 2, "end": width}[anchor]
        if size * SHOWN / WIDTH < MIN_TEXT:
            self.problems.append("text too small: %r" % text)
        if contrast(fill, on) < 4.5:
            self.problems.append("contrast %.1f: %r" % (contrast(fill, on), text))
        if room is not None and width * 1.04 > room:
            self.problems.append("%.0f wide, room for %.0f: %r" % (width * 1.04, room, text))
        if left < 8 or left + width > WIDTH - 8 or y > self.height - 4:
            self.problems.append("runs off the picture: %r" % text)
        self.texts.append((left, y - size * 0.74, left + width, y + size * 0.2, text))
        self.add('<text x="%g" y="%g" font-size="%g" fill="%s"%s%s>%s</text>' % (
            x, y, size, fill, ' font-weight="600"' if strong else "",
            "" if anchor == "start" else ' text-anchor="%s"' % anchor, escape(text)))

    def lines(self, x, y, lines, size=15, step=None, **how):
        for i, line in enumerate(lines):
            self.text(x, y + i * (step or size * 1.3), line, size, **how)

    def icon(self, name, x, y, scale=2, fill=ACCENT):
        self.add('<path transform="translate(%g %g) scale(%g)" d="%s" fill="%s" shape-rendering="crispEdges"/>' % (
            x, y, scale, ICONS[name], fill))

    def wire(self, points, colour=TRACE, width=4, start=False, end=True, joins=(), dash=None):
        """A wire with right-angle bends. `joins` names wires it may touch."""
        for (ax, ay), (bx, by) in zip(points, points[1:]):
            if abs(ax - bx) > 0.01 and abs(ay - by) > 0.01:
                self.problems.append("diagonal wire at %g,%g" % (ax, ay))
        self.wires.append((points, set(joins)))
        points = list(points)
        heads = []
        if end:
            points[-1], head = self._head(points[-2], points[-1], width)
            heads.append(head)
        if start:
            points[0], head = self._head(points[1], points[0], width)
            heads.append(head)
        d = "M" + "L".join("%g %g" % p for p in points)
        self.path(d, GROUND, width + 5)
        self.path(d, colour, width, extra=' stroke-dasharray="%s"' % dash if dash else "")
        for head in heads:
            self.path(head, fill=colour)

    @staticmethod
    def _head(before, tip, width):
        size = 7 + width * 1.6
        dx = (tip[0] > before[0]) - (tip[0] < before[0])
        dy = (tip[1] > before[1]) - (tip[1] < before[1])
        bx, by = tip[0] - dx * size, tip[1] - dy * size
        half = size * 0.62
        return (bx + dx, by + dy), "M%g %gL%g %gL%g %gz" % (
            tip[0], tip[1], bx - dy * half, by - dx * half, bx + dy * half, by + dx * half)

    def scope(self, x, y, w, h, edge=GLASS):
        """Black glass with a faint grid."""
        self.rect(x - 3, y - 3, w + 6, h + 6, "#060505", "#453d36", 5)
        self.rect(x, y, w, h, SCOPE, "none", 2)
        d = "".join("M%g %gv%g" % (x + i, y, h) for i in range(20, int(w), 20))
        d += "".join("M%g %gh%g" % (x, y + i, w) for i in range(20, int(h), 20))
        self.path(d, GRID)
        self.rect(x, y, w, h, "none", edge, 2)

    def trace(self, points, colour, width=2.5):
        """A signal on a scope, with a glow."""
        d = "M" + "L".join("%.1f %.1f" % p for p in points)
        self.path(d, colour, width * 2.6, extra=' opacity="0.22" stroke-linecap="round"')
        self.path(d, colour, width, extra=' stroke-linecap="round"')

    def stripes(self, x, y, h, scale=1.0):
        for i, colour in enumerate(STRIPES):
            a = x + i * 8 * scale
            self.path("M%g %gh%gl%g %gh%gz" % (a + h * 0.32, y, 5 * scale, -h * 0.32, h, -5 * scale), fill=colour)

    def check(self):
        problems = list(self.problems)
        for i, a in enumerate(self.texts):
            for b in self.texts[i + 1:]:
                if a[0] < b[2] and b[0] < a[2] and a[1] < b[3] and b[1] < a[3]:
                    problems.append("text on text: %r and %r" % (a[4], b[4]))
        runs = [(n, p, q, joins) for n, (points, joins) in enumerate(self.wires) for p, q in zip(points, points[1:])]
        for n, p, q, _ in runs:
            x0, x1, y0, y1 = min(p[0], q[0]) - 3, max(p[0], q[0]) + 3, min(p[1], q[1]) - 3, max(p[1], q[1]) + 3
            for t in self.texts:
                if x0 < t[2] and t[0] < x1 and y0 < t[3] and t[1] < y1:
                    problems.append("wire %d runs through %r" % (n, t[4]))
            for m, r, s, joins in runs:
                if m > n and n not in joins:
                    if (x0 < max(r[0], s[0]) and min(r[0], s[0]) < x1 and
                            y0 < max(r[1], s[1]) and min(r[1], s[1]) < y1):
                        problems.append("wires %d and %d meet" % (n, m))
        return ["%s: %s" % (self.name, p) for p in problems]

    def svg(self):
        return "\n".join([
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d" role="img" '
            'aria-labelledby="title desc" font-family="%s">' % (WIDTH, self.height, WIDTH, self.height, FONT),
            "<!-- Generated by docs/tools/gen_architecture.py, do not edit.",
            "     Copyright (C) 2026 Robert Mech. SPDX-License-Identifier: GPL-3.0-or-later -->",
            '<title id="title">%s</title>' % escape(self.title),
            '<desc id="desc">%s</desc>' % escape(self.description),
            '<rect width="%d" height="%d" fill="%s"/>' % (WIDTH, self.height, GROUND),
        ] + self.out + ["</svg>", ""])


def find_browser():
    wanted = os.environ.get("QSID_BROWSER")
    if wanted:
        return wanted
    for folder in (os.environ.get("ProgramFiles", ""), os.environ.get("ProgramFiles(x86)", "")):
        for path in ("BraveSoftware/Brave-Browser/Application/brave.exe", "Google/Chrome/Application/chrome.exe",
                     "Microsoft/Edge/Application/msedge.exe"):
            if folder and os.path.isfile(os.path.join(folder, path)):
                return os.path.join(folder, path)
    for name in ("brave-browser", "google-chrome", "chromium", "chromium-browser"):
        if shutil.which(name):
            return shutil.which(name)
    return None


def render_png(svg_path, png_path, height, scratch, width=WIDTH, scale=2):
    """Draws the SVG in a headless browser whose files all stay in `scratch`."""
    browser = find_browser()
    if browser is None:
        raise SystemExit("no browser for the PNG files: set QSID_BROWSER, or use --no-png")
    temp = os.path.join(scratch, "tmp")
    os.makedirs(temp, exist_ok=True)
    page = os.path.join(scratch, "page.html")
    with open(page, "w", encoding="utf-8") as f:
        f.write('<!DOCTYPE html><meta charset="utf-8"><style>body{margin:0;background:%s}svg{display:block;'
                'width:%dpx;height:auto}</style>' % (GROUND, width))
        with open(svg_path, encoding="utf-8") as svg:
            f.write(svg.read())
    if os.path.exists(png_path):
        os.remove(png_path)
    high = -(-height * width // WIDTH)
    command = [browser, "--headless=new", "--mute-audio", "--no-first-run", "--disable-background-networking",
               "--disable-component-update", "--disable-sync", "--hide-scrollbars", "--disable-gpu",
               "--user-data-dir=" + os.path.join(scratch, "browser").replace("\\", "/"),
               "--window-size=%d,%d" % (width, high), "--force-device-scale-factor=%g" % scale,
               "--timeout=4000", "--screenshot=" + png_path.replace("\\", "/"),
               "file:///" + page.replace("\\", "/")]
    environment = dict(os.environ, TEMP=temp, TMP=temp, TMPDIR=temp)
    for _ in range(2):  # the first start with an empty profile can hang, the second one then works
        with open(os.path.join(scratch, "browser.log"), "w") as log:
            try:
                subprocess.run(command, env=environment, stdin=subprocess.DEVNULL, stdout=log, stderr=log, timeout=30)
            except subprocess.TimeoutExpired:
                pass  # run() has stopped the browser
        if os.path.exists(png_path):
            break
    if not os.path.exists(png_path):
        raise SystemExit("the browser wrote no " + png_path)
