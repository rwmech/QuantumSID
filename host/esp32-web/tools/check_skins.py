# check_skins.py
# Description: checks the contrast of every text and its ground in every skin, and that the voices stay apart
# Status: complete
# Required: Python 3 standard library. Runs in the build (tools/build_web.py), in tests/run.py and alone
#
#   python tools/check_skins.py           lists the lowest text pair and large pair of each skin, and what colour blind
#                                         eyes can tell apart in each, exit 1 if one is too low
#   python tools/check_skins.py --all     lists every pair
#   python tools/check_skins.py --root R  checks the files of another copy of the repo, such as an old commit
#
# The colours come from the :root block of web/app.css (the default) and the [data-skin="id"]
# blocks of web/skins.css, with var() worked out as the browser does on the element that has
# data-skin. What is checked, as WCAG 2.2 counts contrast:
#   TEXT pairs    4.5 to 1 (AA), 7 to 1 in High contrast (AAA)
#   LARGE pairs   3 to 1: text of 24 px and more, and marks that are not text, like a voice on the
#                 scope. 4.5 to 1 in High contrast
#   voices        each of the three at least 30 apart from the others in CIELAB (Delta E 1976)
#   scenes        the eight colours of the scenes of a song at least 20 apart, the same way
#   eyes          the skins for colour blind eyes, protan, deutan, tritan and nocolor, once more as
#                 those eyes see them: every text and mark keeps its contrast, and the voices, the
#                 scenes and the pairs of TOLD stay apart, see EYES. For the other skins the same
#                 figures are only listed
#
# Where the pairs come from:
#   - every rule of app.css, main.css, loops.css, arrange.css and tracker.css of web_main, guide.css and skins.css that sets
#     both a colour and a background. A rule in skins.css that starts with [data-skin="id"] counts
#     for that skin only. A custom property set in a rule, such as --c of a group, is tried with
#     every value that any rule gives it
#   - TEXT and LARGE below, for text whose ground is set by another rule, such as text in a panel
#   - a comment "pairs: --a on --b, ..." in the block of a skin, for pairs that only it has
# A background is taken layer by layer: a gradient at its worst stop, a colour with alpha laid over
# what is below it, and what is left transparent over the skin's own --ground. A layer that is a
# thin line (1 to 3 px one way, like the corners of Quantum) holds no text and is left out.
#
# The default is today's look: pairs it has below the bar are listed in KNOWN with their figure,
# and fail only if they get worse. The small pages of the synth and the MIDI bridge carry a few of
# these colours in their own code; they must be the same, see PAGES, and the guided tour on them,
# which takes the rest from the fallback block of guide.css, is checked with those.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import itertools
import math
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(HERE)
TOP = os.path.dirname(os.path.dirname(PROJECT))

SCENES = ["--s%d" % n for n in range(1, 9)]  # arrange.js, tracker.js

# Text whose ground is set by another rule: (text, ground as CSS)
TEXT = [(fg, "var(%s)" % bg) for fg, bg in [
    ("--text", "--ground"), ("--text", "--top"), ("--text", "--panel"), ("--text", "--raised"), ("--text", "--well"), ("--text", "--hover"),
    ("--quiet", "--ground"), ("--quiet", "--top"), ("--quiet", "--panel"), ("--quiet", "--raised"), ("--quiet", "--well"),
    ("--head", "--panel"), ("--head", "--ground"), ("--head", "--raised"),
    ("--bright", "--pick"), ("--bright", "--panel"),  # loops.css: the word of a taken loop, in the chosen row too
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
    ("--text", "--scope"), ("--quiet", "--scope"),  # arrange.js: the names in the lanes
] + [("--on-scene", s) for s in SCENES]] + [
    # The panels and cards: a face or a pick over the panel, with every kind of text in them
    ("--text", "var(--face) var(--panel)"), ("--quiet", "var(--face) var(--panel)"), ("--head", "var(--face) var(--panel)"),
    ("--value", "var(--face) var(--panel)"), ("--text", "var(--face) var(--pick)"), ("--quiet", "var(--face) var(--pick)"),
    ("--text", "var(--sheen) var(--raised)"), ("--text", "var(--sheen) var(--well)"),
    ("--key-ink", "var(--sheen) var(--key-hover)"),  # .key:hover sets the ground only
    ("--value", "var(--pick)"), ("--text", "var(--pick)"), ("--head", "var(--pick)"),  # tracker.css: the block and the scene that are picked
]
LARGE = [(fg, "var(%s)" % bg) for fg, bg in [
    ("--v1", "--panel"), ("--v2", "--panel"), ("--v3", "--panel"),
    ("--l1", "--top"), ("--l2", "--top"), ("--l3", "--top"), ("--l4", "--top"), ("--l-ink", "--l0"),  # the band logo
    ("--v1", "--raised"), ("--v2", "--raised"), ("--v3", "--raised"),
    ("--accent", "--top"), ("--accent", "--panel"), ("--dip-text", "--dip-body"), ("--fill", "--well"), ("--focus", "--ground"), ("--focus", "--panel"),
] + [(s, "--scope") for s in SCENES]]
# Pairs of today's look that are below the bar, with what they have. They may not get worse
KNOWN = {("var(--on-rec)", "var(--rec)"): 4.0}
STRICT = {"contrast"}
APART = 30.0
SCENES_APART = 20.0
# What a colour blind person has to tell apart, by the colours it is drawn with
TOLD = [
    ("play, record and a key at rest", ["--accent", "--rec", "--raised"]),
    ("lit and quiet", ["--accent", "--quiet"]),
    ("a line that is on and one that is not", ["--accent", "--bad"]),
    ("a word and an error", ["--text", "--bad"]),
    ("a value and an error", ["--value", "--bad"]),
    ("a key pressed and not", ["--accent", "--key"]),
]
ROWS = ["--row-beat", "--row-first", "--row-playing", "--row-picked", "--row-cursor"]
# The kinds, each with a skin of the same id, and how far apart its colours are at least as those
# eyes see them: voices, all eight scenes, the first five of them, which most songs have, the pairs
# of TOLD, and the row that plays against the others. CIELAB, for nocolor the lightness only. The
# bars stand a little below what the four palettes reach. Eight greys that all take a black name
# and stand out from the black scope cannot be more than 6 apart, so there the number on the block tells
EYES = {
    "protan": (45.0, 24.0, 38.0, 34.0, 28.0),
    "deutan": (45.0, 24.0, 38.0, 34.0, 28.0),
    "tritan": (45.0, 22.0, 35.0, 34.0, 28.0),
    "nocolor": (14.0, 4.5, 10.0, 14.0, 6.0),
}
# The notes, in every skin: on the row of a beat, the first of a bar, the one that plays and the cell
# of the cursor. What is selected is written in --bright
ROWS_TEXT = [(fg, "var(%s)" % row) for fg in ("--v1", "--v2", "--v3", "--row-vel", "--value") for row in ("--row-beat", "--row-first", "--row-playing", "--row-cursor")]
ROWS_TEXT += [("--row-num", "var(--row-beat)"), ("--accent-ink", "var(--row-first)"), ("--bright", "var(--row-playing)")]
# Text that has to be read in those four on every row of steps, the one that plays included
EYES_TEXT = [(fg, "var(%s)" % row) for fg in ("--v1", "--v2", "--v3", "--row-vel", "--value") for row in ROWS]
GREY = 6  # nocolor: how much red, green and blue of a colour may differ, so that all eyes see one lightness
LINE = 3.0  # px: a background layer this thin one way is a line, not a ground for text
# Custom properties that the script of the page sets on an element, with every value it gives them.
# A rule that sets one itself, such as .group.osc1, uses its own
SET_BY_SCRIPT = {"--c": ["var(--v1)", "var(--v2)", "var(--v3)"],  # voices: app.js, main.js
                 "--sc": ["var(%s)" % s for s in SCENES]}  # scenes: arrange.js, tracker.js
# Rules that colour a mark and no text, held to 3 to 1 like the voices
NOT_TEXT = re.compile(r"\.guide-go\b")
# A control that is off needs no contrast (WCAG 2.2, 1.4.3, inactive components)
OFF = re.compile(r":disabled|\[disabled\]|\[aria-disabled")

# The sheets with rules, in the order the page loads them
SHEETS = [("web", "app.css"), ("web_main", "main.css"), ("web_main", "loops.css"), ("web_main", "arrange.css"), ("web_main", "tracker.css"), ("web", "guide.css"), ("web", "skins.css")]

# The small pages: file, and the variables in their style that must be those of the skin
PAGES = [os.path.join("host", "synth-unit", "main", "synth_web.cpp"), os.path.join("host", "midi-unit", "main", "bridge_web.cpp")]
PAGE_VARS = ["--top", "--text", "--quiet", "--accent", "--accent-ink", "--on-accent"]

COLOUR = re.compile(r"#[0-9a-fA-F]{3,8}\b|\brgba?\([^()]*\)|\b(?:transparent|black|white)\b")


def strip_comments(css, keep_pairs=False):
    if keep_pairs:
        return re.sub(r"/\*(?!\s*pairs:).*?\*/", "", css, flags=re.S)
    return re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), css, flags=re.S)


def blocks(css, selector_re):
    out = {}
    for m in re.finditer(r"([^{}]+)\{([^{}]*)\}", strip_comments(css, True)):
        sel = m.group(1).strip()
        found = re.fullmatch(selector_re, sel)
        if found:
            body = m.group(2)
            props = dict((k.strip(), v.strip()) for k, v in re.findall(r"(--[\w-]+)\s*:\s*([^;]+);", body))
            pairs = []
            for line in re.findall(r"/\*\s*pairs:(.*?)\*/", body, re.S):
                pairs += [(a.strip(), "var(%s)" % b.strip()) for a, b in
                          (p.strip().split(" on ") for p in line.split(",") if " on " in p)]
            key = found.group(1) if found.groups() else "default"
            if key not in out:  # the first one, not those in @media further down
                out[key] = (props, pairs)
    return out


def split_top(text, sep=","):
    """Splits at sep where it is not inside brackets."""
    parts, depth, start = [], 0, 0
    for i, c in enumerate(text):
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
        elif c == sep and depth == 0:
            parts.append(text[start:i])
            start = i + 1
    parts.append(text[start:])
    return [p.strip() for p in parts]


def resolve_all(props, value, alternatives=None, seen=(), most=64):
    """Every text that value can be with var() worked out. A name that the skin does not set is
    tried with each value that a rule gives it (alternatives), and its fallback if var() has one."""
    m = re.search(r"var\(\s*(--[\w-]+)\s*(?:,([^()]*(?:\([^()]*\)[^()]*)*))?\)", value)
    if not m:
        return [value]
    name, fallback = m.group(1), m.group(2)
    if name in seen:
        raise ValueError("var() loop at " + name)
    if name in props:
        options = [props[name]]
    elif alternatives and name in alternatives:
        options = alternatives[name]
    elif fallback is not None:
        options = [fallback.strip()]
    else:
        raise KeyError(name)
    out = []
    for option in options:
        for inner in resolve_all(props, option, alternatives, seen + (name,), most):
            out += resolve_all(props, value[:m.start()] + inner + value[m.end():], alternatives, seen, most)
            if len(out) >= most:
                return out[:most]
    return out


def resolve(props, name, seen=()):
    return resolve_all(props, "var(%s)" % name)[0]


def rgba(text):
    text = text.strip().lower()
    if text == "transparent":
        return (0, 0, 0, 0.0)
    if text == "none":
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
    if text in ("black", "white"):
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


# How a colour looks to somebody who is colour blind, at full strength. The three matrices are those
# for severity 1.0 of G. M. Machado, M. M. Oliveira and L. A. F. Fernandes, "A Physiologically-based
# Model for Simulation of Color Vision Deficiency", IEEE Transactions on Visualization and Computer
# Graphics 15 (6), 2009, from the authors' page
# https://www.inf.ufrgs.br/~oliveira/pubs_files/CVD_Simulation/CVD_Simulation.html (read 2026-12-23).
# They are for linear light: the model adds up the light of the three phosphors of a screen
SEEN_WITH = {
    "protan": ((0.152286, 1.052583, -0.204868), (0.114503, 0.786281, 0.099216), (-0.003882, -0.048116, 1.051998)),
    "deutan": ((0.367322, 0.860646, -0.227968), (0.280085, 0.672501, 0.047413), (-0.011820, 0.042940, 0.968881)),
    "tritan": ((1.255528, -0.076749, -0.178779), (-0.078411, 0.930809, 0.147602), (0.004733, 0.691367, 0.303900)),
}


def seen(c, kind):
    """The colour as somebody sees it who is protan, deutan or tritan, or sees no colour at all
    (nocolor: the grey of the same luminance). kind None is full colour vision."""
    if kind is None:
        return tuple(c[:3]) + (1.0,)

    def lin(v):
        v /= 255
        return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4

    def back(v):
        v = min(1.0, max(0.0, v))
        return 255 * (v * 12.92 if v <= 0.0031308 else 1.055 * v ** (1 / 2.4) - 0.055)
    if kind == "nocolor":
        return (back(luminance(c)),) * 3 + (1.0,)
    rgb = [lin(v) for v in c[:3]]
    return tuple(back(sum(m * v for m, v in zip(row, rgb))) for row in SEEN_WITH[kind]) + (1.0,)


def layers(background):
    """A resolved background as a list of layers from the top down, each a list of colours: the
    stops of a gradient, or the one colour of the ground. Thin lines are left out."""
    out = []
    for layer in split_top(background):
        gradient = re.search(r"(?:repeating-)?(?:linear|radial|conic)-gradient\(", layer)
        if gradient:
            depth, i = 1, gradient.end()
            while depth and i < len(layer):
                depth += {"(": 1, ")": -1}.get(layer[i], 0)
                i += 1
            inside, rest = layer[gradient.end():i - 1], layer[:gradient.start()] + layer[i:]
            size = re.search(r"/\s*([\d.]+)px\s+([\d.]+)px", rest)
            if not (size and min(float(size.group(1)), float(size.group(2))) <= LINE):
                stops = [rgba(c.group(0)) for c in COLOUR.finditer(inside)]
                if stops:
                    out.append(stops)
            layer = rest
        colours = [rgba(c.group(0)) for c in COLOUR.finditer(layer)]
        if colours:
            out.append([colours[-1]])
    return out


def grounds(background, ground):
    """Every colour that a text can have under it, with layers laid over each other."""
    found = [ground]
    for layer in reversed(layers(background)):
        found = [over(c, below) for c in layer for below in found][:256]
    return found


def worst(props, fg, bg, ground, alternatives=None, kind=None):
    """The lowest contrast of a text colour (CSS) on a background (CSS), and both colours. With a
    kind of colour blindness the lower one of full colour vision and of what those eyes see."""
    low = None
    for bg_text in resolve_all(props, bg, alternatives):
        for g in grounds(bg_text, ground):
            for fg_text in resolve_all(props, fg if fg.startswith("var(") or not fg.startswith("--") else "var(%s)" % fg, alternatives):
                c = rgba(fg_text)
                if c is None:
                    continue
                c = over(c, g) if c[3] < 1 else c
                r = min(ratio(c, g), ratio(seen(c, kind), seen(g, kind))) if kind else ratio(c, g)
                if low is None or r < low[0]:
                    low = (r, fg_text, g)
    return low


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


def rules(root, sheets=SHEETS):
    """(file, line, selector, skin or None, declarations) of every rule with declarations."""
    out = []
    for folder, name in sheets:
        path = os.path.join(root, "host", "esp32-web", folder, name)
        if not os.path.isfile(path):
            continue
        with open(path, encoding="utf-8") as f:
            css = strip_comments(f.read())
        for m in re.finditer(r"([^{}]*)\{([^{}]*)\}", css):
            sel = re.sub(r"\s+", " ", m.group(1)).strip()
            if sel.startswith("@") or re.fullmatch(r':root(?:, \[data-skin\])?|:where\(:root\)|\[data-skin="[\w-]+"\]', sel):
                continue
            decls = {}
            for d in re.finditer(r"([\w-]+)\s*:\s*([^;]*)", m.group(2)):
                decls[d.group(1).strip()] = d.group(2).strip().replace("!important", "").strip()
            skin = None
            parts = split_top(sel)
            tagged = [re.match(r'\[data-skin="([\w-]+)"\]', p) for p in parts]
            if all(tagged):
                names = {t.group(1) for t in tagged}
                skin = names.pop() if len(names) == 1 else None
            line = css.count("\n", 0, m.start(2)) + 1
            out.append(("%s/%s" % (folder, name), line, sel, skin, decls))
    return out


def element_values(all_rules):
    """Custom properties set on elements by the script, such as --c, with every value they get."""
    out = {}
    out = {k: list(v) for k, v in SET_BY_SCRIPT.items()}
    return out


def size_of(decls):
    m = re.search(r"([\d.]+)px", decls.get("font-size", "") or decls.get("font", ""))
    return float(m.group(1)) if m else 0.0


def rule_pairs(all_rules, skin):
    """(text, ground, large, where) of each rule that sets both, for that skin."""
    out = []
    for file, line, sel, only, decls in all_rules:
        if only is not None and only != skin:
            continue
        if not only and "[data-skin=" in sel:
            continue  # a rule for some skins, such as the previews of the sheet: they are skins themselves
        if OFF.search(sel):
            continue
        fg = decls.get("color")
        bg = decls.get("background-color") or decls.get("background") or decls.get("background-image")
        if not fg or not bg or fg in ("inherit", "currentColor", "currentcolor") or bg in ("inherit",):
            continue
        if not (fg.startswith("var(") or COLOUR.fullmatch(fg)):
            continue
        size = size_of(decls)
        weight = decls.get("font-weight", "")
        large = size >= 24 or (size >= 18.66 and weight.isdigit() and int(weight) >= 700) or bool(NOT_TEXT.search(sel))
        own = {k: v for k, v in decls.items() if k.startswith("--")}
        out.append((fg, bg, large, "%s line %d %s" % (file, line, sel), own))
    return out


def apart(props, names, kind):
    """The smallest distance between any two of these colours as that kind sees them, and the two."""
    scope = rgba(resolve(props, "--scope"))
    low = None
    for a, b in itertools.combinations(names, 2):
        x, y = (lab(seen(over(rgba(resolve(props, v)), scope), kind)) for v in (a, b))
        d = abs(x[0] - y[0]) if kind == "nocolor" else math.sqrt(sum((p - q) ** 2 for p, q in zip(x, y)))
        if low is None or d < low[0]:
            low = (d, a, b)
    return low


def eyes_see(props, kind):
    """(what, distance, one colour, the other, bar) of all that has to be told apart."""
    voices, scenes, five, told, rows = EYES[kind]
    found = [("voices",) + apart(props, ["--v1", "--v2", "--v3"], kind) + (voices,),
             ("scenes",) + apart(props, SCENES, kind) + (scenes,),
             ("the first five scenes",) + apart(props, SCENES[:5], kind) + (five,)]
    found += [(what,) + apart(props, names, kind) + (told,) for what, names in TOLD]
    found += [("the row that plays",) + apart(props, ["--row-playing", row], kind) + (rows,) for row in ("--row-beat", "--row-first")]
    return found


def check(web, every=False, say=print, root=None):
    root = root or os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(web))))
    bad = []
    table = skins(web)
    all_rules = rules(root)
    alternatives = element_values(all_rules)
    for name, (props, extra) in table.items():
        strict = name in STRICT
        kind = name if name in EYES else None
        ground = rgba(resolve(props, "--ground"))
        text_bar, large_bar = (7.0, 4.5) if strict else (4.5, 3.0)
        found = [(fg, bg, False, "list", {}) for fg, bg in TEXT + ROWS_TEXT + extra + (EYES_TEXT if kind else [])] + [(fg, bg, True, "list", {}) for fg, bg in LARGE]
        found += rule_pairs(all_rules, name)
        lowest = {}
        for fg, bg, large, where, own in found:
            try:
                low = worst(dict(props, **own), fg, bg, ground, alternatives, kind)
            except KeyError as e:
                bad.append("%s: %s is not set (%s)" % (name, e, where))
                continue
            if low is None:
                continue
            r = low[0]
            bar = large_bar if large else text_bar
            fg = "var(%s)" % fg if fg.startswith("--") else fg
            need = min(bar, KNOWN[(fg, bg)]) if name == "default" and (fg, bg) in KNOWN else bar
            label = "%s on %s" % (fg, bg)
            if every:
                say("  %-10s %-44s %5.2f  %s" % (name, label, r, where))
            if r + 1e-9 < need:
                bad.append("%s: %s is %.2f to 1, it needs %.1f (%s)" % (name, label, r, need, where))
            size = "large" if large else "text"
            if size not in lowest or r < lowest[size][0]:
                lowest[size] = (r, label)
        voices, scenes = apart(props, ["--v1", "--v2", "--v3"], None)[0], apart(props, SCENES, None)[0]
        if kind != "nocolor":  # that one is held in lightness, below
            if scenes < SCENES_APART:
                bad.append("%s: two scenes are only %.0f apart, they need %.0f" % (name, scenes, SCENES_APART))
            if voices < APART:
                bad.append("%s: two voices are only %.0f apart, they need %.0f" % (name, voices, APART))
        if kind:
            for what, d, a, b, bar in eyes_see(props, kind):
                if d < bar:
                    bad.append("%s: %s, %s and %s are %.1f apart for these eyes, they need %.0f" % (name, what, a, b, d, bar))
        if kind == "nocolor":
            for v, text in props.items():
                for c in (rgba(m.group(0)) for m in COLOUR.finditer(text)):
                    if c and max(c[:3]) - min(c[:3]) > GREY:
                        bad.append("%s: %s is %s, which is no grey" % (name, v, text))
        say("%-10s text %5.2f %-40s large %5.2f %-34s voices %3.0f apart" % (
            name, lowest["text"][0], lowest["text"][1], lowest["large"][0], lowest["large"][1], voices))
        for page in PAGES:
            bad += page_check(os.path.join(root, page), name, props, root)
    say("")
    say("As colour blind eyes see them, the closest two of each. CIELAB, nocolor: lightness only")
    say("%-10s %-8s %7s %7s %11s %13s   %s" % ("skin", "eyes", "voices", "scenes", "first five", "states, rows", "the closest of these"))
    for name, (props, _) in table.items():
        for kind in EYES:
            found = eyes_see(props, kind)
            low = min(found[3:], key=lambda f: f[1])
            say("%-10s %-8s %7.1f %7.1f %11.1f %13.1f   %s%s" % (name, kind, found[0][1], found[1][1], found[2][1], low[1], low[0],
                                                                "  <- made for these" if name == kind else ""))
    return bad + written_colours(root)


# Colours may be written only in the variable blocks of app.css and guide.css, and in skins.css.
# Anywhere else a skin could not change them
WRITTEN_IN = [("web", "app.css"), ("web_main", "main.css"), ("web_main", "loops.css"), ("web_main", "arrange.css"), ("web_main", "tracker.css"), ("web", "guide.css")]
WRITTEN = re.compile(r"#[0-9a-fA-F]{3,8}\b|\b(?:rgba?|hsla?|hwb|lab|lch|oklab|oklch|color)\((?!\s*var\()|\b(?:white|black|red|green|blue|yellow|orange|gray|grey)\b")


def written_colours(root):
    out = []
    for folder, name in WRITTEN_IN:
        path = os.path.join(root, "host", "esp32-web", folder, name)
        if not os.path.isfile(path):
            continue
        css = strip_comments(open(path, encoding="utf-8").read())
        # the block of the variables, the first one only
        m = re.search(r"^(?::root(?:, \[data-skin\])?|:where\(:root\)) \{[^{}]*\}", css, re.M)
        if m:
            css = css[:m.start()] + re.sub(r"[^\n]", " ", m.group(0)) + css[m.end():]
        for m in re.finditer(r"([^{}]*)\{([^{}]*)\}", css):
            for d in re.finditer(r"([\w-]+)\s*:\s*([^;]*)", m.group(2)):
                found = WRITTEN.search(d.group(2))
                if found and not d.group(1).startswith("--"):
                    line = css.count("\n", 0, m.start(2) + d.start()) + 1
                    out.append("%s/%s line %d: %s is written as a colour, take a variable" % (folder, name, line, found.group(0)))
    return out


def guide_fallback(root):
    """The variables that guide.css gives a page without app.css."""
    path = os.path.join(root, "host", "esp32-web", "web", "guide.css")
    if not os.path.isfile(path):
        return {}
    found = blocks(open(path, encoding="utf-8").read(), r":where\(:root\)")
    return found.get("default", ({}, []))[0]


def page_check(path, name, props, root):
    if not os.path.isfile(path):
        return []
    with open(path, encoding="utf-8") as f:
        text = f.read()
    sel = ":root" if name == "default" else "[data-skin=%s]" % name
    m = re.search(re.escape(sel) + r"\{([^}]*)\}", text)
    base = os.path.basename(path)
    if not m:
        return ["%s has no colours for %s" % (base, name)]
    have = dict(re.findall(r"(--[\w-]+):([^;}]+)", m.group(1)))
    out = []
    for v in PAGE_VARS:
        if v not in have:
            out.append("%s: %s has no %s" % (base, name, v))
        elif name != "default" and rgba(have[v]) != rgba(resolve(props, v)):
            out.append("%s: %s has %s %s, skins.css %s" % (base, name, v, have[v], resolve(props, v)))
    # The page as it is: its own colours, and for the rest what guide.css gives it
    page = dict(guide_fallback(root))
    default = re.search(r":root\{([^}]*)\}", text)
    if default:
        page.update(re.findall(r"(--[\w-]+):([^;}]+)", default.group(1)))
    page.update(have)
    ground = rgba(page.get("--top", "#000"))
    bar = 7.0 if name in STRICT else 4.5
    pairs = [("--text", "var(--top)"), ("--quiet", "var(--top)"), ("--accent-ink", "var(--top)"), ("--on-accent", "var(--accent)")]
    pairs = [(fg, bg, False) for fg, bg in pairs]
    pairs += [(fg, bg, large) for fg, bg, large, where, own in rule_pairs(rules(root, [("web", "guide.css")]), name)]
    for fg, bg, large in pairs:
        try:
            low = worst(page, fg, bg, ground)
        except KeyError as e:
            out.append("%s: %s has no %s, which the tour needs" % (base, name, e))
            continue
        if low and low[0] + 1e-9 < (3.0 if large and name not in STRICT else 4.5 if large else bar):
            out.append("%s: %s, %s on %s is %.2f to 1" % (base, name, fg, bg, low[0]))
    return out


if __name__ == "__main__":
    args = sys.argv[1:]
    top = TOP
    if "--root" in args:
        top = os.path.abspath(args[args.index("--root") + 1])
    problems = check(os.path.join(top, "host", "esp32-web", "web"), "--all" in args, root=top)
    for p in problems:
        print("FAIL " + p)
    sys.exit(1 if problems else 0)
