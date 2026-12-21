#!/usr/bin/env python3
# manual.py
# Description: makes the printed manuals and the guided tours of the pages from one source text
#              per manual, and checks that the two agree
# Status: complete
# Required: Python 3.7 or later, standard library only. For build: an installed Brave, Chrome or
#           Chromium (cdp.py), and the mock servers of host/esp32-web
#
#   python docs/manuals/tools/manual.py tours          writes the tours.js of every page
#   python docs/manuals/tools/manual.py check          fails if a tours.js is out of date, a source
#                                                      is wrong, or a PDF lacks a step
#   python docs/manuals/tools/manual.py build sid      screenshots, HTML and PDF of one manual
#       --out DIR        where the screenshots and the HTML go, docs/manuals/build/ by default
#       --keep-shots     use the screenshots of the last run
#       --pdf PATH       where the PDF goes, docs/manuals/NAME.pdf by default
#
# How a source is written: see docs/manuals/README.md.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import datetime
import html
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
MANUALS_DIR = os.path.dirname(HERE)
ROOT = os.path.dirname(os.path.dirname(MANUALS_DIR))
WEB = os.path.join(ROOT, "host", "esp32-web")

# One entry for each manual. `tours` is the file the page loads, `mock` serves the page with
# made-up data on a PC, `page` is the page file the selectors are checked against
MANUALS = {
    "sid": dict(source="sid.md", tours=os.path.join(WEB, "web", "tours.js"),
                mock=[os.path.join(WEB, "tools", "mock_server.py")], page=os.path.join(WEB, "web", "index.html")),
    "band": dict(source="band.md", tours=os.path.join(WEB, "web_main", "tours.js"),
                 mock=[os.path.join(WEB, "main_board", "tools", "mock_main.py")], page=os.path.join(WEB, "web_main", "index.html")),
}

TOURS_HEAD = """/*
 * tours.js
 * Description: the guided tours of this page, made from docs/manuals/%s by docs/manuals/tools/manual.py
 * Status: generated, do not edit. Change the manual and run the tool, so that page and print agree
 * Required: guide.js after it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

"""


# The source --------------------------------------------------------------

class Problem(Exception):
    pass


def attributes(text):
    """name=value, name="a value" and bare words, in order."""
    found = {}
    for m in re.finditer(r'(\w[\w-]*)(?:=(?:"([^"]*)"|(\S+)))?', text):
        found[m.group(1)] = m.group(2) if m.group(2) is not None else (m.group(3) if m.group(3) is not None else True)
    return found


def slug(text):
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")


class Manual:
    def __init__(self, name):
        self.name = name
        self.config = MANUALS[name]
        self.path = os.path.join(MANUALS_DIR, self.config["source"])
        with open(self.path, encoding="utf-8") as f:
            self.text = f.read().replace("\r\n", "\n")
        self.meta = {}
        self.blocks = []   # (kind, data) in order
        self.tours = []
        self.parse()

    def fail(self, line, message):
        raise Problem("%s line %d: %s" % (self.config["source"], line, message))

    def parse(self):
        lines = self.text.split("\n")
        i = 0
        tour = None       # the tour of the ### section that is open
        step = None       # the step that waits for its first paragraph
        want_intro = None
        chapter = None
        ids = set()

        def unique(n, ident):
            if ident in ids:
                self.fail(n, "the name %s is used twice" % ident)
            ids.add(ident)

        while i < len(lines):
            line = lines[i]
            n = i + 1
            m = re.match(r"<!--\s*(\w+)(.*?)-->\s*$", line)
            if m:
                kind, args = m.group(1), attributes(m.group(2))
                if kind == "manual":
                    self.meta.update(args)
                elif kind == "tour":
                    if not self.blocks or self.blocks[-1][0] != "h3":
                        self.fail(n, "a tour comes right under its ### heading")
                    ident = next(iter(args))
                    unique(n, "tour " + ident)
                    for need in ("area",):
                        if need not in args:
                            self.fail(n, "the tour %s has no %s" % (ident, need))
                    tour = dict(id=ident, title=self.blocks[-1][1]["text"], group=chapter or "", intro="",
                                area=args["area"], icon=args.get("icon", ""), inside=bool(args.get("inside")), go=args.get("go", ""), steps=[])
                    tour["anchor"] = self.blocks[-1][1]["id"]
                    self.blocks[-1][1]["tour"] = tour
                    self.tours.append(tour)
                    want_intro = tour
                elif kind == "step":
                    if not tour:
                        self.fail(n, "a step outside of a tour")
                    if not self.blocks or self.blocks[-1][0] != "h4":
                        self.fail(n, "a step comes right under its #### heading")
                    ident = next(iter(args))
                    unique(n, ident)
                    if "target" not in args:
                        self.fail(n, "the step %s has no target" % ident)
                    step = dict(id=ident, title=self.blocks[-1][1]["text"], text="", target=args["target"],
                                show=args.get("show", ""), optional=bool(args.get("optional")), number=len(tour["steps"]) + 1)
                    self.blocks[-1][1]["step"] = step
                    tour["steps"].append(step)
                elif kind == "shot":
                    ident = next(iter(args))
                    unique(n, "shot " + ident)
                    self.blocks.append(("shot", dict(id=ident, args=args, tour=tour, line=n, chapter=chapter)))
                elif kind == "index":
                    term = args.get("term") or next(iter(args))
                    self.blocks.append(("index", dict(term=term, id="ix-%d" % n)))
                elif kind == "page":
                    self.blocks.append(("page", {}))
                else:
                    self.fail(n, "unknown directive %s" % kind)
                i += 1
                continue
            if line.startswith("<!--"):  # a comment of the writer, which may run over lines
                while "-->" not in lines[i]:
                    i += 1
                i += 1
                continue
            h = re.match(r"(#{1,4}) (.+)$", line)
            if h:
                level = len(h.group(1))
                words = h.group(2).strip()
                if level == 1:
                    self.meta.setdefault("title", words)
                    i += 1
                    continue
                if level <= 3:
                    tour = None if level <= 3 else tour
                    step = None
                    want_intro = None
                if level == 2:
                    chapter = words
                ident = slug(words)
                base, k = ident, 2
                while ident in ids:
                    ident, k = "%s-%d" % (base, k), k + 1
                ids.add(ident)
                self.blocks.append(("h%d" % level, dict(text=words, id=ident)))
                i += 1
                continue
            if line.startswith("```"):
                body = []
                i += 1
                while i < len(lines) and not lines[i].startswith("```"):
                    body.append(lines[i])
                    i += 1
                self.blocks.append(("code", dict(text="\n".join(body))))
                i += 1
                continue
            if line.startswith("|"):
                rows = []
                while i < len(lines) and lines[i].startswith("|"):
                    rows.append([c.strip() for c in lines[i].strip().strip("|").split("|")])
                    i += 1
                if len(rows) < 2 or not all(re.match(r"^:?-+:?$", c) for c in rows[1]):
                    self.fail(n, "a table needs a line of dashes under its head")
                self.blocks.append(("table", dict(head=rows[0], rows=rows[2:])))
                continue
            if line.startswith("> "):
                body = []
                while i < len(lines) and lines[i].startswith(">"):
                    body.append(lines[i][1:].strip())
                    i += 1
                words = " ".join(b for b in body if b)
                label = re.match(r"([A-Z][\w ,]{1,30}):\s+", words)
                if not label:
                    self.fail(n, "a box starts with its label, such as Tip: or Not tried on a board:")
                self.blocks.append(("box", dict(label=label.group(1), text=words[label.end():])))
                continue
            if line.startswith("- "):
                items = []
                while i < len(lines) and (lines[i].startswith("- ") or lines[i].startswith("  ")):
                    if lines[i].startswith("- "):
                        items.append(lines[i][2:].strip())
                    else:
                        items[-1] += " " + lines[i].strip()
                    i += 1
                self.blocks.append(("list", dict(items=items)))
                continue
            img = re.match(r"!\[([^\]]*)\]\(([^)]+)\)\s*$", line)
            if img:
                self.blocks.append(("image", dict(alt=img.group(1), src=img.group(2))))
                i += 1
                continue
            if not line.strip():
                i += 1
                continue
            body = []
            while i < len(lines) and lines[i].strip() and not re.match(r"(#{1,4} |<!--|```|\||> |- |!\[)", lines[i]):
                body.append(lines[i].strip())
                i += 1
            words = " ".join(body)
            if step and not step["text"]:
                step["text"] = plain(words)
                self.blocks.append(("lead", dict(text=words, step=step)))
                step = None
            elif want_intro and not want_intro["intro"]:
                want_intro["intro"] = plain(words)
                self.blocks.append(("intro", dict(text=words, tour=want_intro)))
                want_intro = None
            else:
                self.blocks.append(("p", dict(text=words)))
        for t in self.tours:
            if not t["intro"]:
                raise Problem("%s: the tour %s has no words before its first step" % (self.config["source"], t["id"]))
            if not t["steps"]:
                raise Problem("%s: the tour %s has no steps" % (self.config["source"], t["id"]))
            for s in t["steps"]:
                if not s["text"]:
                    raise Problem("%s: the step %s has no words" % (self.config["source"], s["id"]))
                if len(s["text"]) > 330:
                    raise Problem("%s: the step %s is too long for the card on the page (%d characters, 330 at most)"
                                  % (self.config["source"], s["id"], len(s["text"])))


def plain(text):
    """What the page shows: the words without the marks of the source."""
    text = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", text)
    return text.replace("`", "")


def inline(text):
    """Escapes the text, then puts in code and links."""
    out = []
    for part in re.split(r"(`[^`]+`)", text):
        if part.startswith("`") and part.endswith("`") and len(part) > 1:
            out.append("<code>%s</code>" % html.escape(part[1:-1]))
        else:
            e = html.escape(part, quote=False)
            e = re.sub(r"\[([^\]]+)\]\(([^)\s]+)\)", lambda m: '<a href="%s">%s</a>' % (html.escape(m.group(2)), m.group(1)), e)
            out.append(e)
    return "".join(out)


# Tours for the page ------------------------------------------------------

def tours_js(manual):
    meta = manual.meta
    about = dict(name=meta.get("name", meta.get("title", "")), manual=meta.get("print", ""))
    tours = []
    for t in manual.tours:
        tours.append(dict(id=t["id"], title=t["title"], group=t["group"], intro=t["intro"], area=t["area"],
                          icon=t["icon"], inside=t["inside"], go=t["go"],
                          steps=[dict(id=s["id"], title=s["title"], text=s["text"], target=s["target"], show=s["show"],
                                      optional=s["optional"]) for s in t["steps"]]))
    text = TOURS_HEAD % manual.config["source"]
    text += "const GUIDE = %s;\n\n" % json.dumps(about, ensure_ascii=False)
    text += "const TOURS = [\n%s,\n];\n" % ",\n".join(json.dumps(t, ensure_ascii=False) for t in tours)
    return text


def write_tours(names):
    for name in names:
        manual = Manual(name)
        target = manual.config["tours"]
        text = tours_js(manual)
        old = open(target, encoding="utf-8").read() if os.path.exists(target) else None
        if old != text:
            with open(target, "w", encoding="utf-8", newline="\n") as f:
                f.write(text)
            print("wrote", os.path.relpath(target, ROOT))


# The PDF -----------------------------------------------------------------

def pdf_objects(data):
    """Number of each object and its text, for a PDF without object streams, as Chromium writes them."""
    found = {}
    for m in re.finditer(rb"(\d+) 0 obj\b(.*?)endobj", data, re.S):
        found[int(m.group(1))] = m.group(2)
    return found


def clean_info(data):
    """The browser writes its user agent, with the system of the PC, as the creator of the PDF.
    It is replaced by the name of this tool, padded to the same length so that no offset moves."""
    def swap(m):
        room = len(m.group(1))
        name = b"QuantumSID manual.py"[:room]
        return b"/Creator (" + name + b" " * (room - len(name)) + b")"
    return re.sub(rb"/Creator \(((?:[^()\\]|\\.)*)\)", swap, data, count=1)


def pdf_pages_and_dests(path):
    """Page count, and the page (counted from 1) of every named destination of the PDF."""
    with open(path, "rb") as f:
        data = f.read()
    objects = pdf_objects(data)
    # The order of the pages, from the tree of pages
    root_ref = re.search(rb"/Root (\d+) 0 R", data)
    catalog = objects[int(root_ref.group(1))]
    pages_ref = int(re.search(rb"/Pages (\d+) 0 R", catalog).group(1))
    order = []

    def walk(number):
        body = objects[number]
        if re.search(rb"/Type\s*/Pages\b", body):
            kids = re.search(rb"/Kids\s*\[([^\]]*)\]", body).group(1)
            for k in re.findall(rb"(\d+) 0 R", kids):
                walk(int(k))
        else:
            order.append(number)
    walk(pages_ref)
    page_of = {n: i + 1 for i, n in enumerate(order)}
    # Named destinations: in a /Dests dictionary of the catalog, or in a name tree
    dests = {}
    text = b" ".join(objects.values())
    for m in re.finditer(rb"/([A-Za-z0-9#_.-]+)\s*\[\s*(\d+) 0 R\s*/XYZ", text):
        dests[name_of(m.group(1))] = page_of.get(int(m.group(2)))
    for m in re.finditer(rb"\(((?:[^()\\]|\\.)*)\)\s*\[\s*(\d+) 0 R\s*/XYZ", text):
        dests[m.group(1).decode("latin-1")] = page_of.get(int(m.group(2)))
    return len(order), {k: v for k, v in dests.items() if v}


def name_of(raw):
    return re.sub(rb"#([0-9A-Fa-f]{2})", lambda m: bytes([int(m.group(1), 16)]), raw).decode("latin-1")


# HTML of the manual ------------------------------------------------------

def render(manual, shots, pages=None, logo=None):
    """The whole manual as one HTML page for print. `pages` has the page of every anchor, from
    the run before, for the contents and the index."""
    pages = pages or {}
    meta = manual.meta
    out = []
    chapters = []
    index = []
    stamp = meta.get("date") or datetime.date.today().isoformat()

    def page_no(ident):
        return '<span class="pno">%s</span>' % (pages.get(ident, "") if pages else "")

    body = []
    tour = None
    section = ""
    for kind, d in manual.blocks:
        if kind == "h2":
            chapters.append([d, []])
            body.append('<h2 id="%s"><span>%s</span></h2>' % (d["id"], inline(d["text"])))
            tour = None
        elif kind == "h3":
            if chapters:
                chapters[-1][1].append(d)
            tour = d.get("tour")
            section = d["text"]
            mark = ' <span class="tourmark" title="Also a guide on the page">%s</span>' % SIGNPOST if tour else ""
            body.append('<h3 id="%s">%s%s</h3>' % (d["id"], inline(d["text"]), mark))
        elif kind == "h4":
            s = d.get("step")
            if s:
                index.append((s["title"], s["id"], section))
                body.append('<h4 id="%s" class="step"><span class="no">%d</span>%s</h4>' % (s["id"], s["number"], inline(d["text"])))
            else:
                body.append('<h4 id="%s">%s</h4>' % (d["id"], inline(d["text"])))
        elif kind == "intro":
            body.append('<p class="intro">%s</p>' % inline(d["text"]))
        elif kind == "lead":
            body.append('<p class="lead"><span class="said">%s</span>%s</p>' % (SIGNPOST, inline(d["text"])))
        elif kind == "p":
            body.append("<p>%s</p>" % inline(d["text"]))
        elif kind == "list":
            body.append("<ul>%s</ul>" % "".join("<li>%s</li>" % inline(x) for x in d["items"]))
        elif kind == "table":
            head = "".join("<th>%s</th>" % inline(c) for c in d["head"])
            rows = "".join("<tr>%s</tr>" % "".join("<td>%s</td>" % inline(c) for c in r) for r in d["rows"])
            body.append('<table><thead><tr>%s</tr></thead><tbody>%s</tbody></table>' % (head, rows))
        elif kind == "box":
            cls = "careful" if d["label"].lower().startswith(("careful", "not tried", "warning")) else "tip" if d["label"].lower().startswith("tip") else "note"
            body.append('<aside class="box %s"><b>%s</b> %s</aside>' % (cls, html.escape(d["label"]), inline(d["text"])))
        elif kind == "code":
            body.append("<pre>%s</pre>" % html.escape(d["text"]))
        elif kind == "image":
            body.append('<figure class="image"><img src="%s" alt="%s"></figure>' % (html.escape(d["src"]), html.escape(d["alt"])))
        elif kind == "index":
            index.append((d["term"], d["id"], section))
            body.append('<a class="ixa" id="%s"></a>' % d["id"])
        elif kind == "page":
            body.append('<div class="pagebreak"></div>')
        elif kind == "shot":
            legend = [t for t in manual.tours if t["group"] == d["chapter"]] if d["args"].get("areas") else []
            body.append(figure(d, shots.get(d["id"]), legend, pages))

    toc = []
    for chapter, sections in chapters:
        toc.append('<li class="ch"><a href="#%s"><span>%s</span>%s</a></li>' % (chapter["id"], inline(chapter["text"]), page_no(chapter["id"])))
        for s in sections:
            toc.append('<li><a href="#%s"><span>%s</span>%s</a></li>' % (s["id"], inline(s["text"]), page_no(s["id"])))
    letters = []
    last = None
    for term, ident in index_entries(index):
        first = term[:1].upper() if term[:1].isalpha() else "0-9"
        if first != last:
            letters.append('<li class="letter">%s</li>' % html.escape(first))
            last = first
        letters.append('<li><a href="#%s"><span>%s</span>%s</a></li>' % (ident, inline(term), page_no(ident)))

    logo_html = '<img class="logo" src="%s" alt="">' % logo if logo else ""
    out.append("<!DOCTYPE html>")
    out.append('<html lang="en"><head><meta charset="utf-8"><title>%s</title>' % html.escape(meta.get("title", "")))
    out.append('<link rel="stylesheet" href="manual.css">')
    out.append("<style>@page { @bottom-left { content: \"%s\"; } }</style>" % css_string(meta.get("title", "")))
    out.append("</head><body>")
    out.append('<section class="cover"><div class="stripes"></div>%s<h1>%s</h1><p class="sub">%s</p>'
               '<p class="edition">Manual, edition of %s</p><p class="by">Robert Mech</p></section>'
               % (logo_html, inline(meta.get("title", "")), inline(meta.get("subtitle", "")), stamp))
    out.append('<section class="toc"><h2 class="plain">Contents</h2><ol>%s<li class="ch"><a href="#index"><span>Index of controls</span>%s</a></li></ol></section>'
               % ("".join(toc), page_no("index")))
    out.append('<main>%s</main>' % "\n".join(body))
    out.append('<section class="index"><h2 id="index"><span>Index of controls</span></h2><ul>%s</ul></section>' % "".join(letters))
    out.append('<section class="colophon"><p>%s</p></section>' % inline(meta.get("colophon", "")))
    out.append("</body></html>")
    return "\n".join(out)


def css_string(text):
    return text.replace("\\", "\\\\").replace('"', '\\"')


SIGNPOST = ('<svg viewBox="0 0 12 9" aria-hidden="true"><path d="M4 0h6v1h-6zM4 1h7v1h-7zM4 2h6v1h-6zM1 3h6v1h-6z'
            'M0 4h7v1h-7zM1 5h6v1h-6zM5 6h2v2h-2zM3 8h6v1h-6z"/></svg>')


def index_entries(index):
    """The index as a book has it: no leading "The", numbers first, and a term that is in
    several places named with the section it is in."""
    def bare(term):
        if term.lower().startswith("the "):
            term = term[4:]
        return term[:1].upper() + term[1:]
    count = {}
    for term, _, _ in index:
        count[bare(term).lower()] = count.get(bare(term).lower(), 0) + 1
    entries = []
    for term, ident, where in index:
        shown = bare(term)
        if count[shown.lower()] > 1 and where:
            shown += ", " + where[:1].lower() + where[1:] if not where[:2].isupper() else ", " + where
        entries.append((shown, ident))
    entries.sort(key=lambda e: (not e[0][:1].isdigit(), e[0].lower()))
    return entries


TEXT_MM = 172      # width of the text on an A4 page, manual.css
MAX_SHOT_MM = 190  # the highest a screenshot may be
DOT_MM = 5.6       # a number on a screenshot, .dot in manual.css


def figure(d, shot, legend=(), pages=None):
    caption = d["args"].get("caption", "")
    if legend:
        caption = (caption + " " if caption else "") + "".join(
            '<span class="key"><span class="dot">%d</span><span><a href="#%s">%s</a>%s</span></span>' % (
                i + 1, t["anchor"], inline(t["title"]), ", page %d" % pages[t["anchor"]] if pages and t["anchor"] in pages else "")
            for i, t in enumerate(legend))
    if not shot:
        return '<figure class="shot missing"><p>Screenshot %s is missing</p></figure>' % html.escape(d["id"])
    # As wide as the text, but never so tall that it leaves no room on its page, and a narrow
    # part of the page no larger than about its size on a screen
    W, H = shot["width"], shot["height"]
    if "mm" in d["args"]:
        mm = float(d["args"]["mm"])
    else:
        mm = min(TEXT_MM, 0.3 * W, MAX_SHOT_MM * W / H)
    mm = min(mm, TEXT_MM)
    # The numbers are as large on paper in every picture, so they are placed in millimetres:
    # at the top left corner of their ring, inside the frame and clear of each other
    room = (DOT_MM / 2 + 0.6) * W / mm

    def free(mx, my):
        return not any(abs(p - mx) < 2 * room and abs(q - my) < 2 * room for p, q in taken)
    taken = []
    marks = []
    for c in shot["callouts"]:
        x, y, w, h = c["rect"]
        marks.append('<span class="ring" style="left:%.3f%%;top:%.3f%%;width:%.3f%%;height:%.3f%%"></span>'
                     % (100 * x / W, 100 * y / H, 100 * w / W, 100 * h / H))
        mx, my = min(max(x, room), W - room), min(max(y, room), H - room)
        for _ in range(12):
            if free(mx, my):
                break
            if mx + 2 * room <= W - room:
                mx += 2 * room
            else:
                my = min(my + 2 * room, H - room)
        taken.append((mx, my))
        marks.append('<span class="dot" style="left:%.3f%%;top:%.3f%%">%d</span>' % (100 * mx / W, 100 * my / H, c["number"]))
    style = ' style="max-width:%.1fmm"' % mm if mm < TEXT_MM else ""
    return ('<figure class="shot"%s><div class="frame"><img src="%s" alt="">%s</div>%s</figure>'
            % (style, html.escape(shot["file"]), "".join(marks),
               "<figcaption>%s</figcaption>" % (caption if legend else inline(caption)) if caption else ""))


# Screenshots ---------------------------------------------------------------

def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Mock:
    def __init__(self, manual, scratch, options=()):
        self.manual = manual
        self.scratch = scratch
        self.options = list(options)
        self.process = None

    def __enter__(self):
        self.port = free_port()
        script = self.manual.config["mock"][0]
        env = dict(os.environ, PYTHONIOENCODING="utf-8")
        self.log = open(os.path.join(self.scratch, "mock.log"), "w")
        self.process = subprocess.Popen([sys.executable, script, "--port", str(self.port)] + self.options,
                                        cwd=os.path.dirname(os.path.dirname(script)), stdout=self.log, stderr=subprocess.STDOUT, env=env)
        for _ in range(100):
            try:
                with socket.create_connection(("127.0.0.1", self.port), timeout=0.2):
                    return self
            except OSError:
                time.sleep(0.1)
        raise SystemExit("the mock server did not start, see " + os.path.join(self.scratch, "mock.log"))

    def __exit__(self, *exc):
        if self.process and self.process.poll() is None:
            self.process.terminate()
            self.process.wait(10)
        self.log.close()


# Run in the page: the rectangle of every step that is on the screen, and where its number goes
MEASURE = r"""
((steps, clip) => {
  const out = [];
  const taken = [];
  for (const s of steps) {
    let node = null;
    try { node = document.querySelector(s.target); } catch (e) {}
    if (!node || !node.checkVisibility() || !node.getClientRects().length) continue;
    const r = node.getBoundingClientRect();
    const x = r.left - clip.x, y = r.top - clip.y;
    if (x + r.width < 0 || y + r.height < 0 || x > clip.width || y > clip.height) continue;
    let mx = Math.max(12, Math.min(clip.width - 12, x)), my = Math.max(12, Math.min(clip.height - 12, y));
    for (let i = 0; i < 8 && taken.some(([a, b]) => Math.abs(a - mx) < 24 && Math.abs(b - my) < 24); i++) mx += 26;
    taken.push([mx, my]);
    out.push({ number: s.number, id: s.id, rect: [x, y, r.width, r.height], mark: [mx, my] });
  }
  return out;
})
"""


def act(browser, steps_text):
    """The actions of a screenshot, separated by ;"""
    for part in [p.strip() for p in steps_text.split(";") if p.strip()]:
        what, _, arg = part.partition(":")
        if what == "click":
            browser.js("document.querySelector(%s).click()" % json.dumps(arg))
        elif what == "open":
            browser.js("document.querySelector(%s).open = true" % json.dumps(arg))
        elif what == "scroll":
            browser.js("document.querySelector(%s).scrollIntoView({block: 'start'})" % json.dumps(arg))
        elif what == "top":
            browser.js("scrollTo(0, %d)" % int(arg or 0))
        elif what == "wait":
            time.sleep(int(arg) / 1000)
        elif what == "tour":
            tour, _, step = arg.partition(":")
            browser.js("guide.start(guide.tours.find((t) => t.id === %s), %d)" % (json.dumps(tour), int(step or 0)))
        elif what == "sheet":
            browser.js("guide.sheet.showPopover()")
        elif what == "offer":
            browser.js("guide.offer.hidden = false")
        elif what == "fetch":
            browser.js("fetch(%s).then((r) => r.text())" % json.dumps(arg))
        else:
            raise Problem("unknown action %s" % what)
        time.sleep(0.25)


def take_shots(manual, out, scale):
    """Every screenshot of the manual, with the places of its call-outs. Returns them by name."""
    sys.path.insert(0, HERE)
    import cdp
    shots = {}
    scratch = os.path.join(out, "run")
    os.makedirs(scratch, exist_ok=True)
    wanted = [d for kind, d in manual.blocks if kind == "shot"]
    groups = {}
    for d in wanted:  # one mock server for each set of options, and one browser for each pointer
        key = (d["args"].get("mock", ""), bool(d["args"].get("touch")))
        groups.setdefault(key, []).append(d)
    logo = None
    for (options, touch), shots_here in groups.items():
        with Mock(manual, scratch, options.split()) as mock, cdp.Browser(scratch, coarse=touch) as browser:
            base = "http://localhost:%d" % mock.port
            # No offer of a tour in the pictures, unless a picture asks for it
            browser.size(1280, 800, 1)
            browser.go(base + "/#", settle=0.5)
            browser.js("localStorage.setItem('quantumsid-guide-offered', 'shot')")
            for d in shots_here:
                a = d["args"]
                width, height = [int(v) for v in a.get("size", "1440x900").split("x")]
                browser.size(width, height, scale)
                url = a.get("url") or "/" + (a.get("go") or (d["tour"]["go"] if d["tour"] else "#"))
                # A query of its own, so that the page loads anew and nothing is left from the shot before
                path, _, fragment = url.partition("#")
                url = path + ("&" if "?" in path else "?") + "shot-" + d["id"] + ("#" + fragment if fragment else "")
                browser.go(base + url, settle=float(a.get("settle", 2.0)))
                if a.get("do"):
                    act(browser, a["do"])
                    time.sleep(0.4)
                if a.get("hide"):  # bars fixed to the window that would cover the part in the picture
                    browser.js("document.querySelectorAll(%s).forEach((n) => { n.style.visibility = 'hidden'; })" % json.dumps(a["hide"]))
                tour = d["tour"]
                clip = dict(x=0, y=0, width=width, height=height)
                area = a.get("clip", tour["area"] if tour and "clip" not in a else "none")
                if area != "none":
                    margin = int(a.get("margin", 14))
                    r = browser.js("(() => { const n = document.querySelector(%s); n.scrollIntoView({block: 'nearest'});"
                                   " const r = n.getBoundingClientRect(); return [r.left, r.top, r.width, r.height]; })()" % json.dumps(area))
                    if not r:
                        raise Problem("shot %s: nothing at %s" % (d["id"], area))
                    time.sleep(0.3)
                    r = browser.js("(() => { const r = document.querySelector(%s).getBoundingClientRect(); return [r.left, r.top, r.width, r.height]; })()" % json.dumps(area))
                    x0, y0 = max(0, r[0] - margin), max(0, r[1] - margin)
                    x1, y1 = min(width, r[0] + r[2] + margin), min(height, r[1] + r[3] + margin)
                    clip = dict(x=x0, y=y0, width=x1 - x0, height=y1 - y0)
                steps = []
                if a.get("areas"):  # a whole screen, with a number on each of its tours
                    here = [t for t in manual.tours if t["group"] == d["chapter"]]
                    steps = [dict(number=i + 1, id=t["id"], target=t["area"]) for i, t in enumerate(here)]
                elif tour and a.get("callouts") != "no":
                    chosen = a.get("steps")
                    steps = [dict(number=s["number"], id=s["id"], target=s["target"]) for s in tour["steps"]
                             if not chosen or s["id"] in chosen.split(",")]
                callouts = browser.js("%s(%s, %s)" % (MEASURE, json.dumps(steps), json.dumps(clip))) if steps else []
                name = "%s.jpg" % d["id"]
                path = os.path.join(out, name)
                shot_clip(browser, path, clip, scale)
                shots[d["id"]] = dict(file=name, width=clip["width"], height=clip["height"], callouts=callouts)
                if logo is None and manual.meta.get("logo"):
                    logo = take_logo(browser, out, manual.meta["logo"])
    with open(os.path.join(out, "shots.json"), "w", encoding="utf-8") as f:
        json.dump(dict(shots=shots, logo=logo), f, indent=1)
    return shots, logo


def shot_clip(browser, path, clip, scale):
    import base64
    # The clip of captureScreenshot is in page coordinates, the measures are in the window's
    sx, sy = browser.js("[scrollX, scrollY]")
    data = browser.call("Page.captureScreenshot", format="jpeg", quality=86, captureBeyondViewport=False,
                        clip=dict(x=clip["x"] + sx, y=clip["y"] + sy, width=clip["width"], height=clip["height"], scale=1))["data"]
    with open(path, "wb") as f:
        f.write(base64.b64decode(data))


def take_logo(browser, out, selector):
    import base64
    browser.size(1280, 400, 6)
    browser.js("scrollTo(0, 0)")
    time.sleep(0.3)
    r = browser.js("(() => { const r = document.querySelector(%s).getBoundingClientRect(); return [r.left + scrollX, r.top + scrollY, r.width, r.height]; })()" % json.dumps(selector))
    data = browser.call("Page.captureScreenshot", format="png", captureBeyondViewport=False,
                        clip=dict(x=r[0] - 6, y=r[1] + 4, width=r[2] + 12, height=r[3] - 8, scale=1))["data"]
    with open(os.path.join(out, "logo.png"), "wb") as f:
        f.write(base64.b64decode(data))
    return "logo.png"


def build(name, out, keep, pdf_path, scale):
    sys.path.insert(0, HERE)
    import cdp
    manual = Manual(name)
    out = os.path.join(out, name)
    os.makedirs(out, exist_ok=True)
    shutil.copy(os.path.join(HERE, "manual.css"), os.path.join(out, "manual.css"))
    if keep and os.path.exists(os.path.join(out, "shots.json")):
        with open(os.path.join(out, "shots.json"), encoding="utf-8") as f:
            kept = json.load(f)
        shots, logo = kept["shots"], kept["logo"]
    else:
        shots, logo = take_shots(manual, out, scale)
    page = os.path.join(out, "manual.html")
    scratch = os.path.join(out, "run")
    os.makedirs(scratch, exist_ok=True)
    pages = {}
    draft = os.path.join(scratch, "draft.pdf")
    with cdp.Browser(scratch) as browser:
        for attempt in range(4):
            with open(page, "w", encoding="utf-8") as f:
                f.write(render(manual, shots, pages, logo))
            browser.go("file:///" + page.replace("\\", "/"), settle=0.8)
            browser.pdf(draft)
            count, found = pdf_pages_and_dests(draft)
            if found == pages:
                break
            pages = found
    os.makedirs(os.path.dirname(pdf_path), exist_ok=True)
    with open(draft, "rb") as f:
        data = clean_info(f.read())
    with open(pdf_path, "wb") as f:
        f.write(data)
    missing = check_pdf(manual, pdf_path)
    size = os.path.getsize(pdf_path)
    print("%s: %d pages, %d KB, %d tours with %d steps" % (os.path.relpath(pdf_path, ROOT), count, size // 1024,
                                                           len(manual.tours), sum(len(t["steps"]) for t in manual.tours)))
    if missing:
        raise SystemExit("the PDF lacks: " + ", ".join(missing))


# Checks --------------------------------------------------------------------

def check_pdf(manual, path):
    """The steps that have no page in the PDF."""
    if not os.path.exists(path):
        return ["the whole PDF " + os.path.relpath(path, ROOT)]
    _, dests = pdf_pages_and_dests(path)
    return [s["id"] for t in manual.tours for s in t["steps"] if s["id"] not in dests]


def check(names):
    bad = []
    for name in names:
        try:
            manual = Manual(name)
        except Problem as e:
            bad.append(str(e))
            continue
        target = manual.config["tours"]
        old = open(target, encoding="utf-8").read() if os.path.exists(target) else ""
        if old != tours_js(manual):
            bad.append("%s is not made from %s: run manual.py tours" % (os.path.relpath(target, ROOT), manual.config["source"]))
        with open(manual.config["page"], encoding="utf-8") as f:
            page = f.read()
        for t in manual.tours:
            marked = re.findall(r"data-guide=[\"']?([\w-]+)", t["area"])
            if any('data-guide="%s"' % m not in page for m in marked):
                bad.append("%s: the area of the tour %s is not marked in %s" % (name, t["id"], os.path.relpath(manual.config["page"], ROOT)))
        pdf = os.path.join(MANUALS_DIR, name + ".pdf")
        missing = check_pdf(manual, pdf)
        if missing:
            bad.append("%s lacks the steps %s: run manual.py build %s" % (os.path.relpath(pdf, ROOT), ", ".join(missing), name))
        else:
            count, _ = pdf_pages_and_dests(pdf)
            print("%s: %d tours, %d steps, all of them in %s (%d pages)" % (
                name, len(manual.tours), sum(len(t["steps"]) for t in manual.tours), os.path.relpath(pdf, ROOT), count))
    for b in bad:
        print("FAIL ", b)
    return not bad


def main():
    parser = argparse.ArgumentParser(description="manuals and guided tours from one source")
    parser.add_argument("what", choices=["tours", "check", "build"])
    parser.add_argument("names", nargs="*")
    parser.add_argument("--out", default=os.path.join(MANUALS_DIR, "build"))
    parser.add_argument("--keep-shots", action="store_true")
    parser.add_argument("--pdf")
    parser.add_argument("--scale", type=float, default=2)
    args = parser.parse_args()
    names = args.names or [n for n in MANUALS if os.path.exists(os.path.join(MANUALS_DIR, MANUALS[n]["source"]))]
    for n in names:
        if n not in MANUALS:
            raise SystemExit("no manual named %s, there are %s" % (n, ", ".join(MANUALS)))
    try:
        if args.what == "tours":
            write_tours(names)
        elif args.what == "check":
            sys.exit(0 if check(names) else 1)
        else:
            for n in names:
                build(n, args.out, args.keep_shots, args.pdf or os.path.join(MANUALS_DIR, n + ".pdf"), args.scale)
    except Problem as e:
        raise SystemExit(str(e))


if __name__ == "__main__":
    main()
