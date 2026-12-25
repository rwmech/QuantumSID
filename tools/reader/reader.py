# reader.py
# Description: drives a web page as somebody does who hears it instead of seeing it. It starts Brave
#              without a window, presses real keys and prints as text what a screen reader has to work
#              with: the control with the focus, the items in reading order, the lists of headings,
#              landmarks and controls, and every message of a live region with its time. No pictures
# Status: complete, tried out on the pages of the SID and of the main board
# Required: Python 3.7 or later, standard library only. Brave. The page has to be served already,
#           such as by host/esp32-web/tools/mock_server.py
#
#   python tools/reader/reader.py start http://localhost:8080/     starts, and stays in the background
#   python tools/reader/reader.py "key Tab" "key Enter" "next 3"   one or more commands, each answered
#   python tools/reader/reader.py stop                             closes the Brave it started
#   python tools/reader/reader.py prompt http://localhost:8080/    the same by hand, a command per line
#   python tools/reader/reader.py check http://localhost:8080/ "press Song"   check only, exit 1 on a fault
#
# Options of start, prompt and check: --width 1280 --height 900, --touch, --name x for several at once
# (then also with the commands), --brave PATH, --folder PATH for the profile
#
# Commands:
#   key Tab, key Shift+Tab, key q, key Ctrl+z    a key as somebody presses it who has a reader. In browse
#                      mode the reader keeps letters, arrows, Enter and Space, in focus mode the page gets them
#                      A sign goes by the name of its key too: Backquote, Shift+Backquote, Semicolon, Quote, BracketLeft
#   raw q              the same key straight to the page, as without a reader
#   mode [browse|focus|auto]    says or sets the mode, as the reader's own key does. auto is the start
#   type some words    text into the field that has the focus
#   next [N], prev [N] the next items in reading order. next h, b, k, f, t, l, g, d: the next heading,
#                      button, link, form field, table, list, graphic, landmark
#   top                back to the start of the page
#   press WORDS        goes to the first control whose name begins with these words, and activates it
#   find WORDS         goes there and reads it, without pressing
#   act                activates the item the reader is at
#   focus              the control that has the focus, with name, role, state, value, description
#   headings, landmarks, controls, tables, images    the lists of the reader. controls WORDS: those with WORDS
#   read [N]           the page from here on, N items, 40 without a number
#   tabs [N]           presses Tab until it is back at the start, and lists every stop
#   wait SECONDS       listens, and prints what live regions say meanwhile
#   said               everything that was said since the start, with times
#   file PATH          answers a file window that the page has opened
#   open URL           another page, reload: the same one again
#   check              faults that a program can find: controls without a name, names of one letter,
#                      the same name twice, no heading, nothing with the focus
#
# How this differs from a real screen reader. It is built from the accessibility tree of Brave,
# which is what NVDA, JAWS and Narrator read too, but:
#   - nothing is spoken. Whether speech is interrupted, too long or talks over the music is not seen
#   - the words and their order are like those of NVDA, not the same. Each reader has its own
#   - browse and focus mode follow the rules of NVDA for roles (source/browseMode.py there), in short
#     form. JAWS, Narrator, VoiceOver and TalkBack differ, and swipes on glass are not in here. Escape goes
#     to the page at once, NVDA leaves focus mode with the first one
#   - `press` and `act` in browse mode do a click by script. A reader asks the browser for the default action
#   - a live region is noticed when its text changes. Readers leave out some of these, such as regions
#     that appear together with their text, those are marked "appeared with its text"
#   - errors of a reader itself, braille and voice control are not in here
#   So a pass here means that a reader has what it needs. It does not mean that it is pleasant to use.
#
# Safety: the port for the commands is open to this PC only and wants the word in session.json. The
# profile is in .claude/scratch/reader of the repo, which git ignores. Only the Brave that was started
# here is closed, by its own process
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import base64
import json
import os
import re
import secrets
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve()
FOLDER = HERE.parents[2] / ".claude" / "scratch" / "reader"
BRAVES = ["C:/Program Files/BraveSoftware/Brave-Browser/Application/brave.exe", "/usr/bin/brave-browser",
          "/Applications/Brave Browser.app/Contents/MacOS/Brave Browser"]
COARSE = "--blink-settings=primaryPointerType=2,availablePointerTypes=2,primaryHoverType=1,availableHoverTypes=1"

# What the page does by itself. It runs in a world of its own, so the page neither sees nor changes it
WATCH = r"""
(() => {
  const IMPLIED = { status: 'polite', alert: 'assertive', log: 'polite' };
  const level = (e) => {
    const said = e.getAttribute('aria-live');
    if (said) return said;
    const role = e.getAttribute('role');
    return role ? IMPLIED[role] || '' : e.localName === 'output' ? 'polite' : '';
  };
  const regionOf = (n) => {
    for (let e = n.nodeType === 1 ? n : n.parentElement; e; e = e.parentElement) if (level(e)) return e;
    return null;
  };
  const hidden = (e) => !e.isConnected || e.closest('[aria-hidden="true"], [inert]') || !e.checkVisibility({ visibilityProperty: true });
  const was = new WeakMap(), out = new WeakSet(), due = new Set();  // what it said last, and which were not on the screen then
  let timer = 0;
  const words = (e) => (hidden(e) ? '' : (e.innerText || e.textContent || '').replace(/\s+/g, ' ').trim());
  const look = () => {
    timer = 0;
    for (const e of due) {
      const now = words(e), before = was.get(e);
      was.set(e, now);
      const how = level(e);
      if (now && now !== before && how !== 'off') said(JSON.stringify({ how, words: now, fresh: before === undefined || out.has(e) }));
      if (hidden(e)) out.add(e); else out.delete(e);
    }
    due.clear();
  };
  const all = () => document.querySelectorAll('[aria-live], [role=status], [role=alert], [role=log], output');
  const start = () => {
    for (const e of all()) {
      was.set(e, words(e));
      if (hidden(e)) out.add(e);
    }
    new MutationObserver((list) => {
      for (const m of list) {
        const r = regionOf(m.target);
        if (r) due.add(r);
        for (const n of m.addedNodes) if (n.nodeType === 1) for (const e of [n, ...n.querySelectorAll('[aria-live], [role=status], [role=alert], [role=log], output')]) if (level(e)) due.add(e);
        // A part of the page that is shown or hidden takes the regions in it along
        if (m.type === 'attributes') for (const e of m.target.querySelectorAll('[aria-live], [role=status], [role=alert], [role=log], output')) due.add(e);
      }
      if (due.size && !timer) timer = setTimeout(look, 60);
    }).observe(document, { subtree: true, childList: true, characterData: true, attributes: true, attributeFilter: ['hidden', 'class', 'style', 'open', 'aria-hidden'] });
  };
  if (document.readyState === 'loading') addEventListener('DOMContentLoaded', start); else start();
})();
"""

KEYS = {  # name: (code, number of the key, text)
    "Tab": ("Tab", 9, ""), "Enter": ("Enter", 13, "\r"), "Escape": ("Escape", 27, ""), "Space": ("Space", 32, " "),
    "Backspace": ("Backspace", 8, ""), "Delete": ("Delete", 46, ""), "Insert": ("Insert", 45, ""), "Home": ("Home", 36, ""), "End": ("End", 35, ""),
    "PageUp": ("PageUp", 33, ""), "PageDown": ("PageDown", 34, ""),
    "ArrowLeft": ("ArrowLeft", 37, ""), "ArrowUp": ("ArrowUp", 38, ""), "ArrowRight": ("ArrowRight", 39, ""), "ArrowDown": ("ArrowDown", 40, ""),
    "-": ("Minus", 189, "-"), "=": ("Equal", 187, "="), "[": ("BracketLeft", 219, "["), "]": ("BracketRight", 221, "]"), "?": ("Slash", 191, "?"),
    ";": ("Semicolon", 186, ";"), "'": ("Quote", 222, "'"), "\\": ("Backslash", 220, "\\"), "`": ("Backquote", 192, "`"),
}
for n in range(1, 13):
    KEYS["F%d" % n] = ("F%d" % n, 111 + n, "")
# The signs by the name of their key too, so that nobody has to get a quote or a backslash through a shell
SIGNS = {code: key for key, (code, _, _) in KEYS.items() if len(key) == 1 and key != "?"}
SIGNS.update(Slash="/", Comma=",", Period=".")
KEYS.update({"/": ("Slash", 191, "/"), ",": ("Comma", 188, ","), ".": ("Period", 190, ".")})
SHIFTED = dict(zip("-=[];'\\`/,.", '_+{}:"|~?<>'))  # what they write with Shift, on a US keyboard
SHORT = {"Left": "ArrowLeft", "Right": "ArrowRight", "Up": "ArrowUp", "Down": "ArrowDown", "Esc": "Escape", "Del": "Delete"}
MODIFIERS = {"alt": 1, "ctrl": 2, "meta": 4, "shift": 8}

CONTROLS = {"button", "link", "textbox", "searchbox", "combobox", "listbox", "slider", "spinbutton", "checkbox", "radio", "switch", "tab",
            "menuitem", "menuitemcheckbox", "menuitemradio", "option", "ColorWell", "DateTime", "InputTime", "Date", "DisclosureTriangle"}
FIELDS = CONTROLS - {"link", "tab", "option", "menuitem", "menuitemcheckbox", "menuitemradio"}
LANDMARKS = {"banner", "navigation", "main", "region", "complementary", "contentinfo", "search", "form"}
AROUND = LANDMARKS | {"group", "list", "table", "grid", "treegrid", "dialog", "alertdialog", "application", "tablist", "tabpanel", "toolbar", "radiogroup", "menu",
                      "status", "alert", "log", "note", "figure", "article"}
WHOLE = CONTROLS | {"image", "img", "heading", "progressbar", "meter", "math", "Canvas", "application", "gridcell", "cell", "columnheader", "rowheader", "LayoutTableCell"}
CELLS = {"gridcell", "cell", "columnheader", "rowheader"}
# From the rules of NVDA: these take the keys as soon as they have the focus
TAKES_KEYS = {"combobox", "textbox", "searchbox", "listbox", "option", "slider", "spinbutton", "tab", "menu", "menubar", "menuitem", "menuitemcheckbox", "menuitemradio",
              "tree", "treeitem", "gridcell", "columnheader", "rowheader", "row", "radio", "application", "grid", "treegrid"}
JUMPS = {"h": {"heading"}, "b": {"button", "DisclosureTriangle"}, "k": {"link"}, "f": FIELDS, "e": {"textbox", "searchbox"}, "c": {"combobox", "listbox"}, "x": {"checkbox", "switch"},
         "r": {"radio"}, "g": {"image", "img"}, "o": {"application"}}
INTO = {"t": {"table", "grid", "treegrid"}, "l": {"list"}, "d": LANDMARKS}
SPOKEN = {"textbox": "edit", "searchbox": "search edit", "combobox": "combo box", "listbox": "list box", "spinbutton": "spin button", "checkbox": "check box",
          "radio": "radio button", "image": "graphic", "img": "graphic", "heading": "heading", "gridcell": "cell", "contentinfo": "footer landmark", "banner": "banner landmark",
          "navigation": "navigation landmark", "main": "main landmark", "region": "region", "complementary": "complementary landmark", "group": "grouping", "tablist": "tab control",
          "columnheader": "column header", "rowheader": "row header", "DisclosureTriangle": "button", "RootWebArea": "document"}


class Socket:
    """The DevTools protocol over a web socket. Answers go to who asked, the rest to `heard`."""

    def __init__(self, port, url, heard):
        self.s = socket.create_connection(("127.0.0.1", port))
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall(("GET /%s HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
                        "Sec-WebSocket-Version: 13\r\n\r\n" % (url.split("/", 3)[3], key)).encode())
        self.f = self.s.makefile("rb")
        while self.f.readline() not in (b"\r\n", b""):
            pass
        self.n, self.answers, self.heard, self.gone = 0, {}, heard, False
        self.ready, self.sending = threading.Condition(), threading.Lock()
        threading.Thread(target=self.listen, daemon=True).start()

    def listen(self):
        try:
            while True:
                out = b""
                while True:
                    a, b = self.f.read(2)
                    n = b & 127
                    if n == 126:
                        n = struct.unpack(">H", self.f.read(2))[0]
                    elif n == 127:
                        n = struct.unpack(">Q", self.f.read(8))[0]
                    out += self.f.read(n)
                    if a & 128:
                        break
                m = json.loads(out.decode("utf-8"))
                if "id" in m:
                    with self.ready:
                        self.answers[m["id"]] = m
                        self.ready.notify_all()
                else:
                    self.heard(m["method"], m.get("params", {}))
        except (ValueError, OSError):
            with self.ready:
                self.gone = True
                self.ready.notify_all()

    def send(self, method, params):
        with self.sending:
            self.n += 1
            n = self.n
            data = json.dumps(dict(id=n, method=method, params=params)).encode()
            size = len(data)
            head = bytes([0x81]) + (bytes([128 | size]) if size < 126 else b"\xfe" + struct.pack(">H", size) if size < 65536 else b"\xff" + struct.pack(">Q", size))
            self.s.sendall(head + b"\0\0\0\0" + data)
        return n

    def call(self, method, timeout=20, **params):
        n = self.send(method, params)
        with self.ready:
            if not self.ready.wait_for(lambda: n in self.answers or self.gone, timeout):
                raise RuntimeError(method + " had no answer in %d s" % timeout)
            if n not in self.answers:
                raise RuntimeError("Brave has gone")
            m = self.answers.pop(n)
        if "error" in m:
            raise RuntimeError(method + ": " + m["error"].get("message", "refused"))
        return m["result"]


class Node:
    __slots__ = ("role", "name", "description", "value", "props", "dom", "attributes", "children", "parent", "ignored", "tag")


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


class Reader:
    def __init__(self, url, folder, brave=None, width=1280, height=900, touch=False, before=""):
        """before: a script that runs before those of the page, such as to set what the browser remembers."""
        self.start = time.time()
        self.said, self.told, self.chooser = [], 0, None
        self.mode, self.fixed, self.at, self.focused = "browse", False, None, None
        shutil.rmtree(str(folder), ignore_errors=True)
        os.makedirs(str(folder / "tmp"))
        exe = brave or next((b for b in BRAVES if os.path.exists(b)), None)
        if not exe:
            raise SystemExit("Brave was not found, name it with --brave")
        debug = free_port()
        self.brave = subprocess.Popen(
            [exe, "--headless=new", "--mute-audio", "--no-first-run", "--disable-background-networking", "--disable-component-update", "--disable-sync",
             "--force-renderer-accessibility", "--autoplay-policy=no-user-gesture-required", "--user-data-dir=" + str(folder / "profile"),
             "--remote-debugging-port=%d" % debug, "--remote-allow-origins=http://127.0.0.1:%d" % debug, "--window-size=%d,%d" % (width, height)] + ([COARSE] if touch else []) + ["about:blank"],
            env=dict(os.environ, TMP=str(folder / "tmp"), TEMP=str(folder / "tmp")), stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        where = None
        for _ in range(150):
            try:
                with urllib.request.urlopen("http://127.0.0.1:%d/json" % debug, timeout=2) as reply:
                    where = [t for t in json.loads(reply.read().decode()) if t["type"] == "page"][0]["webSocketDebuggerUrl"]
                break
            except (OSError, ValueError, IndexError):
                time.sleep(.1)
        if not where:
            self.brave.kill()
            raise SystemExit("Brave did not start")
        self.web = Socket(debug, where, self.heard)
        call = self.web.call
        for domain in ("Page", "Runtime", "DOM", "Accessibility"):
            call(domain + ".enable")
        call("Emulation.setDeviceMetricsOverride", width=width, height=height, deviceScaleFactor=1, mobile=False)
        call("Emulation.setFocusEmulationEnabled", enabled=True)
        call("Page.setInterceptFileChooserDialog", enabled=True)
        call("Browser.setDownloadBehavior", behavior="allow", downloadPath=str(folder / "downloads"))
        call("Runtime.addBinding", name="said", executionContextName="reader")
        call("Page.addScriptToEvaluateOnNewDocument", source=WATCH, worldName="reader")
        if before:
            call("Page.addScriptToEvaluateOnNewDocument", source=before)
        self.open(url)

    # What the page does by itself ------------------------------------------------------------

    def heard(self, method, p):
        if method == "Runtime.bindingCalled" and p.get("name") == "said":
            m = json.loads(p["payload"])
            self.say(m["how"], m["words"] + ("   [appeared with its text, some readers miss that]" if m["fresh"] else ""))
        elif method == "Page.javascriptDialogOpening":
            yes = p["type"] in ("alert", "beforeunload")
            self.say("window of the browser", (p.get("message") or p["type"]) + ("   [answered yes]" if yes else "   [answered no]"))
            self.web.send("Page.handleJavaScriptDialog", dict(accept=yes))
        elif method == "Page.fileChooserOpened":
            self.chooser = p.get("backendNodeId")
            self.say("window of the browser", "File picker. Answer it with: file PATH")
        elif method == "Runtime.exceptionThrown":
            self.say("fault in the page", p["exceptionDetails"].get("exception", {}).get("description", "")[:200])

    def say(self, how, words):
        self.said.append((time.time() - self.start, how, words))

    def news(self):
        out = ["   %7.2f s  %s: %s" % one for one in self.said[self.told:]]
        self.told = len(self.said)
        return out

    # The accessibility tree --------------------------------------------------------------------

    def tree(self):
        """All nodes, the root first, with the attributes of the page that the tree of Brave leaves out."""
        dom, tags, todo = {}, {}, [self.web.call("DOM.getDocument", depth=-1, pierce=True)["root"]]
        while todo:
            d = todo.pop()
            a = d.get("attributes") or []
            dom[d["backendNodeId"]] = dict(zip(a[::2], a[1::2]))
            tags[d["backendNodeId"]] = d.get("localName", "")
            todo += d.get("children", []) + d.get("shadowRoots", [])
        raw = {n["nodeId"]: n for n in self.web.call("Accessibility.getFullAXTree")["nodes"]}
        made = {}

        def value(n, what):
            return n.get(what, {}).get("value", "")

        for key, n in raw.items():
            m = made[key] = Node()
            m.ignored, m.role = n.get("ignored", False), value(n, "role") or "none"
            m.name, m.description = " ".join(str(value(n, "name")).split()), " ".join(str(value(n, "description")).split())
            m.value, m.dom = value(n, "value"), n.get("backendDOMNodeId")
            m.props = {p["name"]: p["value"].get("value") for p in n.get("properties", [])}
            m.attributes, m.tag = dom.get(m.dom, {}), tags.get(m.dom, "")
            m.children, m.parent = [], None
        root = None
        for key, n in raw.items():
            for c in n.get("childIds", []):
                if c in made:
                    made[key].children.append(made[c])
                    made[c].parent = made[key]
        for key, n in raw.items():
            if made[key].parent is None and not n.get("parentId"):
                root = root or made[key]
        return root, list(made.values())

    @staticmethod
    def above(n):
        while n.parent:
            n = n.parent
            if not n.ignored:
                yield n

    @staticmethod
    def has_control(n):
        todo = list(n.children)
        while todo:
            c = todo.pop()
            if not c.ignored and (c.role in CONTROLS or c.role in ("heading", "table", "list")):
                return True
            todo += c.children
        return False

    def items(self, root):
        """What a reader stops at with the down arrow, in reading order."""
        out = []

        def walk(n):
            if not n.ignored:
                if n.role in ("StaticText", "InlineTextBox"):
                    if n.name:
                        out.append(n)
                    return
                if n.role in WHOLE and not (n.role in CELLS | {"heading"} and self.has_control(n)):
                    if n.role not in ("Canvas",) or n.name:
                        out.append(n)
                    return
            for c in n.children:
                walk(c)

        walk(root)
        return out

    @staticmethod
    def states(n):
        p, a, out = n.props, n.attributes, []
        if "pressed" in p:
            out.append({"true": "pressed", "mixed": "partly pressed"}.get(str(p["pressed"]).lower(), "not pressed"))
        if "checked" in p:
            out.append({"true": "checked", "mixed": "partly checked"}.get(str(p["checked"]).lower(), "not checked"))
        if "expanded" in p and n.role != "combobox":
            out.append("expanded" if p["expanded"] else "collapsed")
        if p.get("selected"):
            out.append("selected")
        if a.get("aria-current", "false") not in ("false", ""):
            out.append("current " + a["aria-current"].replace("true", "")) if a["aria-current"] != "true" else out.append("current")
        if p.get("disabled"):
            out.append("unavailable")
        if p.get("readonly") and n.role != "RootWebArea":
            out.append("read only")
        if p.get("required"):
            out.append("required")
        if str(p.get("invalid", "false")).lower() not in ("false", ""):
            out.append("invalid entry")
        if p.get("hasPopup") and n.role not in ("combobox",):
            out.append("opens " + str(p["hasPopup"]))
        for what in ("row", "col"):
            if a.get("aria-%sindex" % what):
                out.append({"row": "row ", "col": "column "}[what] + a["aria-%sindex" % what])
        return out

    def spoken(self, n):
        if n.role == "StaticText":
            return n.name
        role = SPOKEN.get(n.role, n.role)
        if n.role == "heading":
            role += " level %s" % n.props.get("level", "?")
        elif n.role == "button" and "pressed" in n.props:
            role = "toggle button"
        said = [n.name or ("" if n.role in CELLS | {"group"} else "[no name]"), n.attributes.get("aria-roledescription") or role] + self.states(n)
        value = n.attributes.get("aria-valuetext") or n.value
        if value not in ("", None) and str(value) != n.name:
            said.append("value " + str(value))
        elif n.role in ("textbox", "searchbox"):
            said.append("blank")
        if n.description and n.description != n.name:
            said.append("description: " + n.description)
        if n.props.get("keyshortcuts"):
            said.append("key " + str(n.props["keyshortcuts"]))
        return ", ".join(s for s in said if s)

    def around(self, n):
        """The parts of the page an item is in, the outermost first."""
        out = []
        for p in self.above(n):
            if p.role in AROUND and (p.name or p.role not in ("region", "form", "group", "status", "note", "alert", "log", "tabpanel")):
                out.append(p)
        return out[::-1]

    def entered(self, n, before):
        was = {p.dom for p in (self.around(before) if before else [])}
        words = []
        for p in self.around(n):
            if p.dom not in was:
                size = ""
                if p.role in ("list", "table", "grid"):
                    kind = {"listitem"} if p.role == "list" else {"row"}
                    size = " with %d %s" % (self.count(p, kind), "items" if p.role == "list" else "rows")
                words.append((p.name + " " if p.name else "") + SPOKEN.get(p.role, p.role) + size + (", description: " + p.description if p.description else ""))
        return "".join("(%s) " % w for w in words)

    @staticmethod
    def count(n, kind):
        return sum(1 if not c.ignored and c.role in kind else Reader.count(c, kind) for c in n.children)

    # Where the reader is -----------------------------------------------------------------------

    def focus_of(self, root, nodes):
        """The node with the focus, or None if that is the page itself."""
        found = [n for n in nodes if n.props.get("focused") and n is not root and not n.ignored]
        if not found:
            return None
        n = found[-1]
        active = n.attributes.get("aria-activedescendant")
        if active:
            n = next((m for m in nodes if m.attributes.get("id") == active and not m.ignored), n)
        return n

    def place(self, items):
        """The index of the item the reader is at, and whether that item is gone."""
        if not self.at or not items:
            return -1, False
        dom, words, index = self.at
        for i, n in enumerate(items):
            if n.dom == dom:
                return i, False
        near = sorted((abs(i - index), i) for i, n in enumerate(items) if self.spoken(n) == words)
        if near:
            return near[0][1], False  # drawn again with the same words, a reader often finds that again
        return min(index, len(items) - 1), True

    def go(self, items, i):
        self.at = (items[i].dom, self.spoken(items[i]), i)

    def settle(self, seconds=.25):
        time.sleep(seconds)

    def after_key(self, before):
        """What a reader says after a key: the focus if it moved, or what is different about it."""
        self.settle()
        root, nodes = self.tree()
        now = self.focus_of(root, nodes)
        out = []
        old_dom, old_words = before
        if now is None:
            if old_dom is not None:
                out.append("FOCUS LOST: no control has the focus any more, the next Tab begins somewhere else")
            self.focused = (None, "")
        else:
            words = self.spoken(now)
            old = next((n for n in nodes if n.dom == old_dom), None)
            if now.dom != old_dom:
                out.append("focus: " + self.entered(now, old) + words)
                self.set_mode(now, out)
                items = self.items(root)
                for i, n in enumerate(items):
                    if n is now or n in self.above(now) or now in self.above(n):
                        self.go(items, i)
                        break
            elif words != old_words:
                out.append("now: " + words)
            self.focused = (now.dom, words)
        return out or ["nothing is said about the focus"]

    def set_mode(self, n, out):
        if self.fixed:
            return
        inside = any(p.role in ("application", "toolbar", "menu", "menubar", "grid", "treegrid") for p in self.above(n))
        mode = "focus" if n.role in TAKES_KEYS or inside else "browse"
        if mode != self.mode:
            out.append("   [%s mode]" % mode)
        self.mode = mode

    def current(self):
        root, nodes = self.tree()
        n = self.focus_of(root, nodes)
        return (n.dom, self.spoken(n)) if n else (None, "")

    # Commands ------------------------------------------------------------------------------------

    def open(self, url):
        self.web.call("Page.navigate", url=url)
        for _ in range(100):
            time.sleep(.1)
            if self.web.call("Runtime.evaluate", expression="document.readyState", returnByValue=True)["result"].get("value") == "complete":
                break
        self.settle(1.5)
        self.mode, self.at, self.focused = "browse", None, None
        root, _ = self.tree()
        return ["page: " + (root.name or "[no title]")]

    def do(self, line):
        """One command, answered in lines of text."""
        what, _, rest = line.strip().partition(" ")
        rest = rest.strip()
        do = getattr(self, "do_" + what, None)
        if not do:
            return ["not a command: " + what]
        try:
            return do(rest) + self.news()
        except RuntimeError as e:
            return ["the browser: " + str(e)] + self.news()

    def strike(self, name):
        parts = re.split(r"\+(?=.)", name)
        flags, key = 0, parts[-1]
        for m in parts[:-1]:
            if m.lower() not in MODIFIERS:
                raise RuntimeError("not a modifier: " + m)
            flags |= MODIFIERS[m.lower()]
        key = SHORT.get(key, SIGNS.get(key, key))
        if key == " ":
            key = "Space"
        if key in KEYS:
            code, number, text = KEYS[key]
            if flags & 8 and key in SHIFTED:
                text = SHIFTED[key]
            shown = " " if key == "Space" else text if len(key) == 1 else key
        elif re.fullmatch("[A-Za-z0-9]", key):
            code, number, text = ("Digit" if key.isdigit() else "Key") + key.upper(), ord(key.upper()), key.upper() if flags & 8 and not key.isdigit() else key
            shown = text
        else:
            raise RuntimeError("not a key: " + key)
        if flags & 7:
            text = ""
        p = dict(modifiers=flags, key=shown, code=code, windowsVirtualKeyCode=number)
        if not flags & 6:  # with it the browser takes Ctrl C, X and V for itself, and the page never hears of them
            p["nativeVirtualKeyCode"] = number
        self.web.call("Input.dispatchKeyEvent", type="keyDown" if text else "rawKeyDown", **(dict(p, text=text, unmodifiedText=text) if text else p))
        self.web.call("Input.dispatchKeyEvent", type="keyUp", **p)
        return flags, key

    def do_raw(self, rest):
        before = self.focused or self.current()
        self.strike(rest)
        return self.after_key(before)

    def do_key(self, rest):
        """In browse mode the reader keeps what it needs for itself."""
        if self.mode == "browse" and "+" not in rest.replace("Shift+", ""):
            key = rest.replace("Shift+", "")
            key = SHORT.get(key, SIGNS.get(key, key))
            back = rest.startswith("Shift+")
            if key in ("ArrowDown", "ArrowUp"):
                return ["[the reader keeps this key: %s item]" % ("next" if key == "ArrowDown" else "previous")] + self.step(1 if key == "ArrowDown" else -1, "")
            if key in ("ArrowLeft", "ArrowRight"):
                return ["[the reader keeps this key: it reads the item letter by letter]"]
            if key in ("Enter", "Space", " "):
                return ["[the reader keeps this key: it activates the item it is at]"] + self.do_act("")
            if key in ("Home", "End", "PageUp", "PageDown", "Delete", "Backspace"):
                return ["[the reader keeps this key, the page does not get it]"]
            if len(key) == 1:
                if key.lower() in JUMPS or key.lower() in INTO:
                    return ["[the reader keeps this key: it jumps]"] + self.step(-1 if back else 1, key.lower())
                return ["[the reader keeps this key, the page does not get it]"]
        return self.do_raw(rest)

    def do_mode(self, rest):
        if rest in ("browse", "focus"):
            self.mode, self.fixed = rest, True
        elif rest == "auto":
            self.fixed = False
        return [self.mode + " mode" + (", set by hand" if self.fixed else ", follows the focus")]

    def do_type(self, rest):
        before = self.focused or self.current()
        self.web.call("Input.insertText", text=rest)
        return self.after_key(before)

    def step(self, by, kind):
        root, _ = self.tree()
        items = self.items(root)
        if not items:
            return ["the page has nothing to read"]
        i, gone = self.place(items)
        out = ["PLACE LOST: the item the reader was at is gone, it goes on nearby"] if gone else []
        before = items[i] if i >= 0 else None
        if gone:
            i -= by  # what stands there now is new
        j = i + by
        while 0 <= j < len(items):
            n = items[j]
            if not kind or n.role in JUMPS.get(kind, ()) or (kind in INTO and self.first_in(n, INTO[kind], items[j - by] if 0 <= j - by < len(items) else None)):
                break
            j += by
        if not 0 <= j < len(items):
            return out + ["no more of these" if kind else "the end of the page" if by > 0 else "the start of the page"]
        self.go(items, j)
        return out + [self.entered(items[j], before) + self.spoken(items[j])]

    def first_in(self, n, kinds, neighbour):
        mine = {p.dom for p in self.above(n) if p.role in kinds}
        return bool(mine - {p.dom for p in (self.above(neighbour) if neighbour else ())})

    def do_next(self, rest, by=1):
        out, kind = [], rest if rest and not rest.isdigit() else ""
        if kind and kind not in JUMPS and kind not in INTO:
            return ["not a kind of item: " + kind]
        for _ in range(min(int(rest), 200) if rest.isdigit() else 1):
            out += self.step(by, kind)
        return out

    def do_prev(self, rest):
        return self.do_next(rest, -1)

    def do_top(self, rest):
        self.at = None
        return ["start of the page"]

    def do_read(self, rest):
        root, _ = self.tree()
        items = self.items(root)
        i, gone = self.place(items)
        out, before = ["PLACE LOST: the item the reader was at is gone"] if gone else [], items[i] if i >= 0 else None
        for n in items[i + 1:i + 1 + (int(rest) if rest.isdigit() else 40)]:
            out.append(self.entered(n, before) + self.spoken(n))
            before = n
            self.go(items, items.index(n))
        return out or ["the end of the page"]

    def do_act(self, rest):
        root, _ = self.tree()
        items = self.items(root)
        i, gone = self.place(items)
        if i < 0:
            return ["the reader is at the start of the page, on nothing"]
        if gone:
            return ["PLACE LOST: the item the reader was at is gone, nothing was pressed"]
        n = items[i]
        if n.props.get("disabled"):
            return [self.spoken(n)]
        old = self.focused or self.current()
        code = """function(press) {
          const e = this.nodeType === 1 ? this : this.parentElement;
          const c = e.closest('a, button, input, select, textarea, summary, [tabindex], label') || e;
          if (!press) c.focus();
          else if (!c.matches('input:not([type=checkbox]):not([type=radio]):not([type=button]):not([type=file]), select, textarea')) c.click();
        }"""
        thing = self.web.call("DOM.resolveNode", backendNodeId=n.dom)["object"]["objectId"]
        for press in (False, True):  # the focus goes there first, so that a loss of it is seen
            self.web.call("Runtime.callFunctionOn", functionDeclaration=code, objectId=thing, userGesture=True, arguments=[dict(value=press)])
            if not press:
                before = self.current()
        out = self.after_key(before)
        if self.focused[0] == before[0] != old[0] and self.focused[0] is not None:  # it is where the reader is, only the mode may be new
            root, nodes = self.tree()
            self.set_mode(self.focus_of(root, nodes), out)
        return out

    def do_find(self, rest):
        root, _ = self.tree()
        items = self.items(root)
        for wanted in (lambda n: n.name.lower() == rest.lower(), lambda n: n.name.lower().startswith(rest.lower()), lambda n: rest.lower() in n.name.lower()):
            for i, n in enumerate(items):
                if n.role in CONTROLS | {"application", "gridcell"} and wanted(n):
                    self.go(items, i)
                    return [self.entered(n, None) + self.spoken(n)]
        return ["no control is called " + rest]

    def do_press(self, rest):
        out = self.do_find(rest)
        return out if out[0].startswith("no control") else out + self.do_act("")

    def do_focus(self, rest):
        root, nodes = self.tree()
        n = self.focus_of(root, nodes)
        if not n:
            self.focused = (None, "")
            return ["no control has the focus"]
        self.focused = (n.dom, self.spoken(n))
        return ["focus: " + self.entered(n, None) + self.spoken(n)]

    def listed(self, wanted, rest=""):
        root, _ = self.tree()
        out = []

        def walk(n):
            if not n.ignored and wanted(n) and rest.lower() in n.name.lower():
                out.append(n)
            for c in n.children:
                walk(c)
        walk(root)
        return out

    def do_headings(self, rest):
        return ["%s%s  %s" % ("  " * (int(n.props.get("level", 1)) - 1), n.props.get("level"), n.name or "[empty]") for n in self.listed(lambda n: n.role == "heading")] or ["no headings"]

    def do_landmarks(self, rest):
        return [self.spoken(n) for n in self.listed(lambda n: n.role in LANDMARKS)] or ["no landmarks"]

    def do_tables(self, rest):
        return ["%s, %d rows" % (self.spoken(n), self.count(n, {"row"})) for n in self.listed(lambda n: n.role in ("table", "grid", "treegrid"))] or ["no tables"]

    def do_images(self, rest):
        return [self.spoken(n) for n in self.listed(lambda n: n.role in ("image", "img", "Canvas"))] or ["no graphics"]

    def do_controls(self, rest):
        return [self.spoken(n) for n in self.listed(lambda n: n.role in CONTROLS and n.role != "option", rest)] or ["none"]

    def do_tabs(self, rest):
        most, out, seen = int(rest) if rest.isdigit() else 400, [], {}
        for i in range(most):
            before = self.focused or self.current()
            self.strike("Tab")
            time.sleep(.03)
            root, nodes = self.tree()
            n = self.focus_of(root, nodes)
            self.focused = (n.dom, self.spoken(n)) if n else (None, "")
            if n is None:
                out.append("-- the end of the page --")
                if out.count(out[-1]) > 1:
                    break
                continue
            if n.dom in seen:
                out.append("-- back at stop %d%s --" % (seen[n.dom], ": Tab does not get away from here" if n.dom == before[0] else ""))
                break
            old = next((m for m in nodes if m.dom == before[0]), None)
            seen[n.dom] = len(seen) + 1
            out.append("%3d  %s%s" % (len(seen), self.entered(n, old), self.spoken(n)))
        return out

    def do_wait(self, rest):
        try:
            time.sleep(min(max(float(rest or 1), 0), 120))
        except ValueError:
            return ["wait how many seconds?"]
        before = self.focused or self.current()
        root, nodes = self.tree()
        n = self.focus_of(root, nodes)
        self.focused = (n.dom, self.spoken(n)) if n else (None, "")
        if before[0] is not None and n is None:
            return ["FOCUS LOST while nothing was pressed"]
        if n and before[0] == n.dom and self.spoken(n) != before[1]:
            return ["the focus is now: " + self.spoken(n)]
        return []

    def do_said(self, rest):
        self.told = len(self.said)
        return ["%7.2f s  %s: %s" % one for one in self.said] or ["nothing was said"]

    def do_file(self, rest):
        if not self.chooser:
            return ["no file window is open"]
        self.web.call("DOM.setFileInputFiles", files=[str(Path(rest).resolve())], backendNodeId=self.chooser)
        self.chooser = None
        self.settle(1)
        return ["file given"]

    def do_open(self, rest):
        return self.open(rest)

    def do_reload(self, rest):
        return self.open(self.web.call("Runtime.evaluate", expression="location.href", returnByValue=True)["result"]["value"])

    def faults(self):
        """(kind, words) of what a program can find without judging it."""
        root, nodes = self.tree()
        out = []
        if not root.name:
            out.append(("title", "the page has no title"))
        html = next((n for n in nodes if n.tag == "html"), None)
        if html and not html.attributes.get("lang"):
            out.append(("language", "the page does not say its language"))
        shown = [n for n in nodes if not n.ignored]
        controls = [n for n in shown if n.role in CONTROLS and n.role != "option"]
        for n in controls:
            path = ", in " + self.around(n)[-1].name if self.around(n) and self.around(n)[-1].name else ""
            who = "%s <%s id=%s data-do=%s data-help=%s>%s" % (n.role, n.tag, n.attributes.get("id"), n.attributes.get("data-do"), n.attributes.get("data-help"), path)
            if not n.name:
                out.append(("no name", who))
            elif not re.search(r"\w\w", n.name) and n.role not in ("option", "tab"):
                out.append(("short name", '"%s" %s' % (n.name, who)))
            if n.role == "slider" and "aria-valuetext" not in n.attributes and re.fullmatch(r"-?[\d.]+", str(n.value or "")):
                out.append(("bare number", '"%s" says %s without a unit' % (n.name, n.value)))
        for n in shown:
            if n.role in ("dialog", "alertdialog") and not n.name:
                out.append(("no name", "%s id=%s" % (n.role, n.attributes.get("id"))))
        same = {}
        for n in controls:
            if n.name:
                same.setdefault((n.role, n.name, tuple(p.name for p in self.around(n))), []).append(n)
        out += [("same name", '%d times "%s", %s' % (len(v), k[1], k[0])) for k, v in same.items() if len(v) > 1]
        for n in shown:
            if n.role in ("generic", "none") and n.props.get("focusable") and "tabindex" in n.attributes and n.attributes["tabindex"] != "-1":
                out.append(("no role", "<%s id=%s class=%s> takes the focus" % (n.tag, n.attributes.get("id"), n.attributes.get("class"))))
            if n.role in ("image", "img") and not n.name:
                out.append(("no name", "graphic <%s class=%s>" % (n.tag, n.attributes.get("class"))))
        levels = [int(n.props.get("level", 0)) for n in self.listed(lambda n: n.role == "heading")]
        if 1 not in levels:
            out.append(("headings", "no heading of level 1"))
        for a, b in zip(levels, levels[1:]):
            if b > a + 1:
                out.append(("headings", "level %d comes right after level %d" % (b, a)))
        for t in (n for n in shown if n.role in ("table", "grid")):
            if not any(p for p in [t.name]):
                out.append(("no name", t.role))
        return out

    def do_check(self, rest):
        return ["%-11s %s" % f for f in self.faults()] or ["no faults that a program can find"]

    def close(self):
        try:
            self.web.call("Browser.close", timeout=5)
        except (RuntimeError, OSError):
            pass
        try:
            self.brave.wait(10)
        except subprocess.TimeoutExpired:
            self.brave.kill()  # the one started here


# One command per call: the reader stays in the background and takes lines over a port of this PC ----


def serve(reader, folder):
    word = secrets.token_hex(16)
    with socket.socket() as door:
        door.bind(("127.0.0.1", 0))
        door.listen(1)
        with open(str(folder / "session.json"), "w", encoding="utf-8") as f:
            json.dump(dict(port=door.getsockname()[1], word=word), f)
        door.settimeout(3600)  # left alone for an hour it closes by itself
        while True:
            try:
                s, _ = door.accept()
            except socket.timeout:
                break
            with s:
                s.settimeout(5)
                try:
                    asked = json.loads(s.makefile("rb").readline(65536).decode("utf-8"))
                    if not isinstance(asked, dict) or not secrets.compare_digest(str(asked.get("word")), word):
                        continue
                    line = str(asked.get("line", ""))
                    out = ["closed"] if line == "stop" else reader.do(line)
                    s.settimeout(30)
                    s.sendall(json.dumps(out).encode())
                except (OSError, ValueError):
                    continue
            if line == "stop":
                break
    os.remove(str(folder / "session.json"))


def tell(folder, line):
    try:
        with open(str(folder / "session.json"), encoding="utf-8") as f:
            at = json.load(f)
        with socket.create_connection(("127.0.0.1", at["port"]), timeout=300) as s:
            s.sendall(json.dumps(dict(word=at["word"], line=line)).encode() + b"\n")
            out = s.makefile("rb").read()
        return json.loads(out.decode("utf-8")) if out else ["the reader did not take that"]
    except (OSError, ValueError):
        raise SystemExit("no reader is running, start one with: start URL")


def main():
    for out in (sys.stdout, sys.stderr):
        out.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser(description="hears a web page instead of seeing it, see the top of this file")
    parser.add_argument("lines", nargs="+", help="start URL, prompt URL, check URL, or commands")
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=900)
    parser.add_argument("--touch", action="store_true")
    parser.add_argument("--name", default="one")
    parser.add_argument("--brave")
    parser.add_argument("--folder", default=str(FOLDER))
    args = parser.parse_args()
    if not re.fullmatch(r"[a-z0-9-]+", args.name):
        parser.error("a name has only a to z, 0 to 9 and -")
    folder, first = Path(args.folder).resolve() / args.name, args.lines[0]
    if first in ("start", "prompt", "check", "serve") and len(args.lines) >= 2:
        if first == "start":
            if (folder / "session.json").exists():
                raise SystemExit("a reader of that name is running already, or was not stopped: stop it, or remove " + str(folder / "session.json"))
            more = ["--width", str(args.width), "--height", str(args.height), "--name", args.name, "--folder", args.folder] + (["--touch"] if args.touch else []) + (["--brave", args.brave] if args.brave else [])
            quiet = dict(stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, close_fds=True)
            if os.name == "nt":
                quiet["creationflags"] = 0x00000008 | 0x00000200  # on its own, without a window
            child = subprocess.Popen([sys.executable, str(HERE), "serve", args.lines[1]] + more, **quiet)
            for _ in range(300):
                time.sleep(.1)
                if (folder / "session.json").exists():
                    print("\n".join(tell(folder, "read 1")))
                    return
                if child.poll() is not None:
                    break
            raise SystemExit("the reader did not start")
        reader = Reader(args.lines[1], folder, args.brave, args.width, args.height, args.touch)
        try:
            if first == "serve":
                serve(reader, folder)
            elif first == "prompt":
                for line in sys.stdin:
                    if line.strip() in ("stop", "quit"):
                        break
                    if line.strip():
                        print("\n".join(reader.do(line)), flush=True)
            else:
                for line in args.lines[2:]:
                    print("\n".join(reader.do(line)))
                found = reader.faults()
                print("\n".join("%-11s %s" % f for f in found) or "no faults that a program can find")
                sys.exit(1 if any(kind in ("no name", "no role", "title", "language") for kind, _ in found) else 0)
        finally:
            reader.close()
        return
    for line in args.lines:
        print("> " + line)
        print("\n".join("  " + w for w in tell(folder, line)))


if __name__ == "__main__":
    main()
