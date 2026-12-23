#!/usr/bin/env python3
# file_sheet_test.py
# Description: the File sheet of the Looper page as a screen reader and a keyboard have it: the names
#              and roles of the browser's accessibility tree, real key events, where the focus is,
#              and what the status regions say
# Status: complete
# Required: Python 3.7 or later, standard library only, an installed Brave (docs/manuals/tools/cdp.py),
#           mock_loops.py with a g++
#
#   python main_board/tools/file_sheet_test.py --scratch FOLDER
#   --touch             at 1024 x 768 with a coarse pointer, else 1920 x 1080
#   --mock PATH         mock_loops.py of another copy of the project, to see the checks fail there
#
# FOLDER gets the profile of the browser. No screen reader runs here: how one reads this out loud
# is for a person to hear.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import json
import os
import socket
import subprocess
import sys
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(HERE))))
sys.path.insert(0, os.path.join(ROOT, "docs", "manuals", "tools"))
import cdp  # noqa: E402

NASTY = "<img src=x onerror=1>"
KEYS = {"Enter": (13, "\r"), "Space": (32, " "), "Tab": (9, ""), "Escape": (27, ""), "KeyZ": (90, "z")}

# Before the page's own scripts: no offer of a guide, and a list of all that the regions say
START = """
localStorage.setItem('quantumsid-guide-offered', '1');
localStorage.setItem('quantumsid-song-view', 'looper');
window.heard = [];
addEventListener('DOMContentLoaded', () => {
  for (const id of ['said', 'alarm']) {
    const n = document.getElementById(id);
    if (n) new MutationObserver(() => { if (n.textContent) heard.push([id, n.textContent]); }).observe(n, { childList: true, characterData: true, subtree: true });
  }
});
"""


class Page:
    def __init__(self, browser):
        self.b = browser
        self.failed = self.passed = 0

    def key(self, name, shift=False):
        code, text = KEYS[name]
        more = dict(key={"Space": " ", "KeyZ": "z"}.get(name, name), code=name, windowsVirtualKeyCode=code, modifiers=8 if shift else 0)
        self.b.call("Input.dispatchKeyEvent", type="keyDown" if text else "rawKeyDown", **dict(more, **(dict(text=text) if text else {})))
        self.b.call("Input.dispatchKeyEvent", type="keyUp", **more)

    def write(self, text):
        self.b.call("Input.insertText", text=text)

    def tree(self):
        """(role, name, properties) of what a screen reader gets."""
        out = []
        for n in self.b.call("Accessibility.getFullAXTree")["nodes"]:
            if not n.get("ignored"):
                out.append((n.get("role", {}).get("value"), n.get("name", {}).get("value", ""),
                            {p["name"]: p["value"].get("value") for p in n.get("properties", [])}))
        return out

    def has(self, role, name):
        return any(r == role and n == name for r, n, _ in self.tree())

    def focus(self):
        """(role, name) of what has the focus. The page itself when it is lost."""
        got = [(r, n) for r, n, p in self.tree() if p.get("focused")]
        return next((g for g in got if g[0] != "RootWebArea"), got[0] if got else None)

    def put(self, name):
        """The focus on a key, by the name it has."""
        found = self.b.js("(() => { const k = [...document.querySelectorAll('#loops-screen button')].find((b) => (b.getAttribute('aria-label') || b.textContent) === %s);"
                          " k?.focus(); return !!k; })()" % json.dumps(name))
        if not found:
            raise RuntimeError("no key " + name)

    def heard(self):
        return self.b.js("heard")

    def test(self, what, act, check, wait=6):
        problem = ""
        try:
            if act:
                act()
            end = time.time() + wait
            ok = check()
            while not ok and time.time() < end:
                time.sleep(0.1)
                ok = check()
        except (RuntimeError, StopIteration, IndexError) as e:
            ok, problem = False, " " + str(e)[:200]
        self.passed += bool(ok)
        self.failed += not ok
        if ok:
            print("ok   " + what, flush=True)
        else:
            print("FAIL %s%s (focus: %s, heard: %s)" % (what, problem, self.focus(), self.heard()[-3:]), flush=True)


def tests(p):
    b = p.b
    row = lambda name: b.js("(() => { const r = [...document.querySelectorAll('.loop-songs tr')].find((r) => r.querySelector('.loop-name')?.textContent === %s);"
                            " return r && [r.getAttribute('aria-current'), r.cells[1].textContent, r.cells[0].textContent]; })()" % json.dumps(name))
    said = lambda words, where="said": [h for h in p.heard() if h == [where, words]]

    def file_key():
        return next(((n, q) for r, n, q in p.tree() if r == "button" and n.startswith("File")), ("", {}))

    def save_as(name):
        p.put("Save as")
        p.key("Enter")
        time.sleep(0.2)
        p.write(name)
        p.key("Enter")

    p.test("both regions are in the tree from the start, and empty", None,
           lambda: {"status", "alert"} <= {r for r, _, _ in p.tree()} and b.js("['said', 'alarm'].every((id) => document.getElementById(id)?.textContent === '')"))
    p.test("the File key says the song, that it opens a dialog and that it is closed", None,
           lambda: file_key()[0] == "File, Untitled" and file_key()[1].get("hasPopup") == "dialog" and file_key()[1].get("expanded") is False)
    p.test("Enter opens the dialog, and with no songs New has the focus", lambda: (p.put("File, Untitled"), p.key("Enter")),
           lambda: p.has("dialog", "File, Untitled") and p.focus() == ("button", "New") and file_key()[1].get("expanded") is True)
    p.test("the hidden input for a file is not in the tree, its key is", None,
           lambda: p.has("button", "Import MIDI") and not any(n == "MIDI file" for _, n, _ in p.tree()))
    p.test("Tab goes on to Save, which asks for a name in a dialog with that question as its name", lambda: (p.key("Tab"), p.key("Enter")),
           lambda: p.has("dialog", "Save this song as") and p.focus() == ("textbox", "Name"))
    p.test("typed, and Enter: saved, said once, and the focus is back on Save", lambda: (p.write("Verse idea"), p.key("Enter")),
           lambda: len(said("Saved as Verse idea")) == 1 and p.focus() == ("button", "Save") and file_key()[0] == "File, Verse idea")
    p.test("Escape closes, and the focus is back on the File key", lambda: p.key("Escape"),
           lambda: p.focus() == ("button", "File, Verse idea") and not p.has("dialog", "File, Verse idea") and file_key()[1].get("expanded") is False)
    p.test("Space opens it on the first song", lambda: p.key("Space"), lambda: p.focus() == ("button", "Open again Verse idea"))
    for name in ("Bridge", NASTY):
        p.test("Save as keeps " + name, lambda: save_as(name), lambda: len(said("Saved as " + name)) == 1 and p.focus() == ("button", "Save as"))
    p.test("nothing of a name is taken as a page", None, lambda: not b.js("!!document.querySelector('#loops-screen img, #said img')"))
    p.test("each key of a row says its word and then the song", None,
           lambda: all(p.has("button", w + " Bridge") for w in ("Open", "Rename", "Duplicate", "Export", "Delete")) and p.has("button", "Open again " + NASTY))
    p.test("the table has a name and heads of its columns", None,
           lambda: p.has("table", "Open a song") and [n for r, n, _ in p.tree() if r == "columnheader"] == ["Open", "Song", "Size", "Saved", "Change"])
    p.test("the open song is marked, and with words", None, lambda: row(NASTY) == ["true", NASTY + "open", "Open again"] and row("Bridge") == [None, "Bridge", "Open"])

    p.test("Open says so, and the focus stays in the row", lambda: (p.put("Open Verse idea"), p.key("Enter")),
           lambda: len(said("Opened Verse idea")) == 1 and p.focus() == ("button", "Open again Verse idea"))
    p.test("a change is said by the File key, in the row and on its key",
           lambda: b.js("command('transpose', 0, { by: 1 }, true)"),
           lambda: file_key()[0] == "File, Verse idea, not saved" and row("Verse idea") == ["true", "Verse ideaopen, not saved", "Open saved"]
           and p.focus() == ("button", "Open saved Verse idea"))
    p.test("Open saved asks first, on the key that changes nothing", lambda: p.key("Enter"),
           lambda: p.has("alertdialog", "Verse idea has changes that are not saved.") and p.focus() == ("button", "Cancel"))
    p.test("Escape is Cancel, and the focus is back in the row", lambda: p.key("Escape"),
           lambda: p.focus() == ("button", "Open saved Verse idea") and file_key()[0].endswith("not saved") and p.has("dialog", "File, Verse idea"))
    p.test("Don't save goes back to the saved one", lambda: (p.key("Enter"), time.sleep(0.3), p.key("Tab", shift=True), p.key("Enter")),
           lambda: file_key()[0] == "File, Verse idea" and p.focus() == ("button", "Open again Verse idea"))

    p.test("drawn again, the focus stays at its key", lambda: (p.put("Duplicate Bridge"), b.js("showShelf(); listSongs().then(showShelf)")),
           lambda: p.focus() == ("button", "Duplicate Bridge"))
    p.test("renamed, it stays in the row, which is at another place now",
           lambda: (p.put("Rename Bridge"), p.key("Enter"), time.sleep(0.3), p.write("Tail"), p.key("Enter")),
           lambda: len(said("Renamed to Tail")) == 1 and p.focus() == ("button", "Rename Tail"))
    p.test("a name that is taken is an alert, not a status", lambda: save_as("TAIL"),
           lambda: any(w == "alarm" and "already" in t for w, t in p.heard()) and not any(w == "said" and "already" in t for w, t in p.heard()))
    p.test("the same once more is said once more", lambda: save_as("TAIL"), lambda: len([t for w, t in p.heard() if w == "alarm" and "already" in t]) == 2)

    p.test("Delete asks by its text, on Cancel", lambda: (p.put("Delete Tail"), p.key("Enter")),
           lambda: p.has("alertdialog", "Delete Tail? This can not be undone.") and p.focus() == ("button", "Cancel"))
    p.test("Enter there keeps the song, and the focus is back on Delete", lambda: p.key("Enter"), lambda: p.focus() == ("button", "Delete Tail"))
    p.test("deleted, the next row has the focus", lambda: (p.key("Enter"), time.sleep(0.3), p.key("Tab", shift=True), p.key("Enter")),
           lambda: len(said("Deleted Tail")) == 1 and p.focus() == ("button", "Open again Verse idea"))
    p.test("with no row after it New has it", lambda: (p.put("Delete Verse idea"), p.key("Enter"), time.sleep(0.3), p.key("Tab", shift=True), p.key("Enter")),
           lambda: len(said("Deleted Verse idea")) == 1 and p.focus() == ("button", "New") and file_key()[0] == "File, Untitled, not saved")
    notes = b.js("state.loops.past.changes")
    p.test("a letter pressed in the sheet writes no note", lambda: (p.key("KeyZ"), time.sleep(1.2)), lambda: b.js("state.loops.past.changes") == notes)

    # A take. Nothing is said while it is counted in or recorded, and the last message comes after it
    recording = "['armed', 'recording', 'over'].includes(loopAt(3).state)"
    b.js("command('record', 3, { on: true })")
    p.test("a take begins", None, lambda: b.js(recording))
    before = len(p.heard())
    p.test("and saving in the middle of it says nothing", lambda: (save_as("In a take"), time.sleep(1.5)),
           lambda: b.js("songNow().name") == "In a take" and b.js(recording) and len(p.heard()) == before, wait=1)
    p.test("until it is over", lambda: b.js("command('record', 3, { on: false })"), lambda: len(said("Saved as In a take")) == 1 and not b.js(recording))

    # A file from this computer
    def choose():
        node = b.call("Runtime.evaluate", expression="document.querySelector('[data-do=songFile]')")["result"].get("objectId", "")
        b.call("DOM.setFileInputFiles", files=[p.midi], objectId=node)
    b.js("fetch('/api/song.mid?date=0').then((r) => r.arrayBuffer()).then((a) => { window.sheetFile = [...new Uint8Array(a)]; })")
    with open(p.midi, "wb") as f:
        f.write(bytes(b.js("sheetFile")))
    p.test("a file that came in has the focus on its heading", choose, lambda: p.focus() and p.focus()[0] == "heading" and p.focus()[1].startswith("sheet.mid"))
    p.test("left again, the File key has it", lambda: (p.key("Tab"), p.key("Tab"), p.key("Enter")), lambda: p.focus()[1].startswith("File, "))
    p.test("no message was put on the page as anything but text", None, lambda: b.js("[...document.querySelectorAll('#said, #alarm')].every((n) => !n.children.length)"))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--scratch", required=True)
    parser.add_argument("--touch", action="store_true")
    parser.add_argument("--mock", default=os.path.join(HERE, "mock_loops.py"))
    a = parser.parse_args()
    scratch = os.path.abspath(a.scratch)
    os.makedirs(scratch, exist_ok=True)
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    mock = subprocess.Popen([sys.executable, os.path.abspath(a.mock), "--port", str(port), "--demo"], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        url = "http://localhost:%d/" % port
        for _ in range(240):  # it builds the looper first
            try:
                urllib.request.urlopen(url, timeout=2).read()
                break
            except OSError:
                time.sleep(0.5)
        with cdp.Browser(scratch, coarse=a.touch) as b:
            b.size(*((1024, 768) if a.touch else (1920, 1080)))
            b.call("Emulation.setFocusEmulationEnabled", enabled=True)
            b.call("Page.addScriptToEvaluateOnNewDocument", source=START)
            b.go(url + "#loops", settle=4)
            p = Page(b)
            p.midi = os.path.join(scratch, "sheet.mid")
            tests(p)
    finally:
        mock.kill()
        mock.wait()
    print("%d of %d passed" % (p.passed, p.passed + p.failed))
    return p.failed > 0


if __name__ == "__main__":
    sys.exit(main())
