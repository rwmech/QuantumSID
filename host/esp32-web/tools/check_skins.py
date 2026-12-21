# check_skins.py
# Description: checks the contrast of every text and its ground in every skin, and that the voices stay apart
# Status: complete
# Required: Python 3 standard library. Runs in the build (tools/build_web.py) and alone
#
#   python tools/check_skins.py           lists the lowest text pair and large pair of each skin, exit 1 if one is too low
#   python tools/check_skins.py --all     lists every pair
#
# The colours come from the :root block of web/app.css (the default) and the [data-skin="id"]
# blocks of web/skins.css, with var() worked out as the browser does on the element that has
# data-skin. What is checked, as WCAG 2.2 counts contrast:
#   TEXT pairs    4.5 to 1 (AA), 7 to 1 in High contrast (AAA)
#   LARGE pairs   3 to 1: text of 24 px and more, and marks that are not text, like a voice on the
#                 scope. 4.5 to 1 in High contrast
#   voices        each of the three at least 30 apart from the others in CIELAB (Delta E 1976)
# A skin adds its own pairs with a comment "pairs: --a on --b, ..." in its block. The default is
# today's look: pairs it has below the bar are listed in KNOWN with their figure, and fail only if
# they get worse. The small pages of the synth and the MIDI bridge carry a few of these colours in
# their own code; they must be the same, see PAGES.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import math
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
TOP = os.path.dirname(os.path.dirname(PROJECT))

TEXT = [
    ("--text", "--ground"), ("--text", "--top"), ("--text", "--panel"), ("--text", "--raised"), ("--text", "--well"), ("--text", "--hover"),
    ("--quiet", "--ground"), ("--quiet", "--top"), ("--quiet", "--panel"), ("--quiet", "--raised"), ("--quiet", "--well"),
    ("--head", "--panel"), ("--head", "--ground"), ("--head", "--raised"),
    ("--value", "--panel"), ("--value", "--well"), ("--value", "--strong"), ("--value", "--ground"),
    ("--accent-ink", "--ground"), ("--accent-ink", "--panel"), ("--accent-ink", "--top"),
    ("--on-accent", "--accent"), ("--on-pick", "--pick"),
    ("--bad", "--ground"), ("--bad", "--top"), ("--bad", "--panel"),
    ("--ivory-text", "--ivory"), ("--ebony-text", "--ebony"),
    ("--map-quiet", "--panel"), ("--map-quiet", "--ground"),
    ("--trace", "--scope"), ("--value", "--scope"), ("--row-num", "--scope"), ("--row-vel", "--scope"),
    ("--v1", "--scope"), ("--v2", "--scope"), ("--v3", "--scope"),
    ("--on-voice", "--v1"), ("--on-voice", "--v2"), ("--on-voice", "--v3"),
    ("--rec-text", "--raised"), ("--on-rec", "--rec"), ("--bright", "--panel"),
]
LARGE = [
    ("--v1", "--panel"), ("--v2", "--panel"), ("--v3", "--panel"),
    ("--v1", "--raised"), ("--v2", "--raised"), ("--v3", "--raised"),
    ("--accent", "--top"), ("--accent", "--panel"), ("--dip-text", "--dip-body"), ("--fill", "--well"), ("--focus", "--ground"), ("--focus", "--panel"),
]
# Pairs of today's look that are below the bar, with what they have. They may not get worse
KNOWN = {("--on-rec", "--rec"): 4.0}
STRICT = {"contrast"}
APART = 30.0

# The small pages: file, and the variables in their style that must be those of the skin
PAGES = [os.path.join(TOP, "host", "synth-unit", "main", "synth_web.cpp"), os.path.join(TOP, "host", "midi-unit", "main", "bridge_web.cpp")]
PAGE_VARS = ["--top", "--text", "--quiet", "--accent", "--accent-ink", "--on-accent"]


def blocks(css, selector_re):
    out = {}
    for m in re.finditer(r"([^{}]+)\{([^{}]*)\}", re.sub(r"/\*(?!\s*pairs:).*?\*/", "", css, flags=re.S)):
        sel = m.group(1).strip()
        found = re.fullmatch(selector_re, sel)
        if found:
            body = m.group(2)
            props = dict((k.strip(), v.strip()) for k, v in re.findall(r"(--[\w-]+)\s*:\s*([^;]+);", body))
            pairs = []
            for line in re.findall(r"/\*\s*pairs:(.*?)\*/", body, re.S):
                pairs += [tuple(p.strip().split(" on ")) for p in line.split(",") if " on " in p]
            key = found.group(1) if found.groups() else "default"
            if key not in out:  # the first one, not those in @media further down
                out[key] = (props, pairs)
    return out


def resolve(props, name, seen=()):
    if name not in props:
        raise KeyError(name)
    value = props[name]
    if name in seen:
        raise ValueError("var() loop at " + name)
    return re.sub(r"var\((--[\w-]+)\)", lambda m: resolve(props, m.group(1), seen + (name,)), value)


def rgba(text):
    text = text.strip().lower()
    if text in ("transparent", "none"):
        return None
    if text.startswith("#"):
        h = text[1:]
        if len(h) in (3, 4):
            h = "".join(c * 2 for c in h)
        a = int(h[6:8], 16) / 255 if len(h) == 8 else 1.0
        return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), a)
    m = re.fullmatch(r"rgba?\(\s*([\d.]+)\s*,\s*([\d.]+)\s*,\s*([\d.]+)\s*(?:,\s*([\d.]+)\s*)?\)", text)
    if m:
        return (float(m.group(1)), float(m.group(2)), float(m.group(3)), float(m.group(4) or 1))
    m = re.fullmatch(r"(black|white)", text)
    if m:
        return (0, 0, 0, 1.0) if text == "black" else (255, 255, 255, 1.0)
    return None


def over(fg, bg):
    a = fg[3]
    return tuple(fg[i] * a + bg[i] * (1 - a) for i in range(3)) + (1.0,)


def luminance(c):
    def lin(v):
        v /= 255
        return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
    return 0.2126 * lin(c[0]) + 0.7152 * lin(c[1]) + 0.0722 * lin(c[2])


def ratio(a, b):
    la, lb = sorted((luminance(a), luminance(b)), reverse=True)
    return (la + 0.05) / (lb + 0.05)


def lab(c):
    def lin(v):
        v /= 255
        return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4
    r, g, b = (lin(v) for v in c[:3])
    x = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047
    y = 0.2126 * r + 0.7152 * g + 0.0722 * b
    z = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883

    def f(t):
        return t ** (1 / 3) if t > 0.008856 else 7.787 * t + 16 / 116
    return (116 * f(y) - 16, 500 * (f(x) - f(y)), 200 * (f(y) - f(z)))


def skins(web):
    with open(os.path.join(web, "app.css"), encoding="utf-8") as f:
        base = blocks(f.read(), r":root(?:, \[data-skin\])?")
    with open(os.path.join(web, "skins.css"), encoding="utf-8") as f:
        own = blocks(f.read(), r'\[data-skin="([\w-]+)"\]')
    default, _ = base["default"]
    out = {"default": (dict(default), [])}
    for name, (props, pairs) in own.items():
        merged = dict(default)
        merged.update(props)
        out[name] = (merged, pairs)
    return out


def colour(props, name, ground):
    c = rgba(resolve(props, name))
    if c is None:
        raise ValueError("%s is not a colour: %s" % (name, resolve(props, name)))
    return over(c, ground) if c[3] < 1 else c


def check(web, every=False, say=print):
    bad = []
    table = skins(web)
    for name, (props, extra) in table.items():
        strict = name in STRICT
        lowest = {}
        for kind, pairs, bar in (("text", TEXT + extra, 7.0 if strict else 4.5), ("large", LARGE, 4.5 if strict else 3.0)):
            for fg, bg in pairs:
                try:
                    g = colour(props, bg, (0, 0, 0, 1))
                    r = ratio(colour(props, fg, g), g)
                except KeyError as e:
                    bad.append("%s: %s is not set" % (name, e))
                    continue
                need = min(bar, KNOWN[(fg, bg)]) if name == "default" and (fg, bg) in KNOWN else bar
                if every:
                    say("  %-10s %-12s on %-10s %5.2f" % (name, fg, bg, r))
                if r + 1e-9 < need:
                    bad.append("%s: %s on %s is %.2f to 1, it needs %.1f" % (name, fg, bg, r, need))
                if kind not in lowest or r < lowest[kind][0]:
                    lowest[kind] = (r, fg, bg)
        voices = [lab(colour(props, v, colour(props, "--scope", (0, 0, 0, 1)))) for v in ("--v1", "--v2", "--v3")]
        apart = min(math.sqrt(sum((a - b) ** 2 for a, b in zip(voices[i], voices[j]))) for i, j in ((0, 1), (0, 2), (1, 2)))
        if apart < APART:
            bad.append("%s: two voices are only %.0f apart, they need %.0f" % (name, apart, APART))
        say("%-10s text %5.2f %-24s large %5.2f %-24s voices %3.0f apart" % (
            name, lowest["text"][0], lowest["text"][1] + " on " + lowest["text"][2],
            lowest["large"][0], lowest["large"][1] + " on " + lowest["large"][2], apart))
        for page in PAGES:
            bad += page_check(page, name, props)
    return bad + written_colours(web)


# Colours may be written only in the variable block of app.css and in skins.css. Anywhere else a
# skin could not change them
SHEETS = [("web", "app.css"), ("web_main", "main.css"), ("web_main", "loops.css")]
WRITTEN = re.compile(r"#[0-9a-fA-F]{3,8}\b|\b(?:rgba?|hsla?|hwb|lab|lch|oklab|oklch|color)\((?!\s*var\()|\b(?:white|black|red|green|blue|yellow|orange|gray|grey)\b")


def written_colours(web):
    out = []
    for folder, name in SHEETS:
        path = os.path.join(os.path.dirname(web), folder, name)
        if not os.path.isfile(path):
            continue
        css = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), open(path, encoding="utf-8").read(), flags=re.S)
        if name == "app.css":  # the block of the variables, the first one only
            m = re.search(r"^:root(?:, \[data-skin\])? \{[^{}]*\}", css, re.M)
            if m:
                css = css[:m.start()] + re.sub(r"[^\n]", " ", m.group(0)) + css[m.end():]
        for m in re.finditer(r"([^{}]*)\{([^{}]*)\}", css):
            for d in re.finditer(r"([\w-]+)\s*:\s*([^;]*)", m.group(2)):
                found = WRITTEN.search(d.group(2))
                if found and not d.group(1).startswith("--"):
                    line = css.count("\n", 0, m.start(2) + d.start()) + 1
                    out.append("%s/%s line %d: %s is written as a colour, take a variable" % (folder, name, line, found.group(0)))
    return out


def page_check(path, name, props):
    if not os.path.isfile(path):
        return []
    with open(path, encoding="utf-8") as f:
        text = f.read()
    sel = ":root" if name == "default" else "[data-skin=%s]" % name
    m = re.search(re.escape(sel) + r"\{([^}]*)\}", text)
    if not m:
        return ["%s has no colours for %s" % (os.path.basename(path), name)]
    have = dict(re.findall(r"(--[\w-]+):([^;}]+)", m.group(1)))
    out = []
    for v in PAGE_VARS:
        if v not in have:
            out.append("%s: %s has no %s" % (os.path.basename(path), name, v))
        elif name != "default" and rgba(have[v]) != rgba(resolve(props, v)):
            out.append("%s: %s has %s %s, skins.css %s" % (os.path.basename(path), name, v, have[v], resolve(props, v)))
    if name == "default":  # its own colours, close to the page of the SID: check them as they are
        page = dict(props)
        page.update(have)
        for fg, bg in (("--text", "--top"), ("--quiet", "--top"), ("--accent-ink", "--top"), ("--on-accent", "--accent")):
            r = ratio(colour(page, fg, (0, 0, 0, 1)), colour(page, bg, (0, 0, 0, 1)))
            if r < 4.5:
                out.append("%s: %s on %s is %.2f to 1" % (os.path.basename(path), fg, bg, r))
    return out


if __name__ == "__main__":
    problems = check(os.path.join(PROJECT, "web"), "--all" in sys.argv)
    for p in problems:
        print("FAIL " + p)
    sys.exit(1 if problems else 0)
