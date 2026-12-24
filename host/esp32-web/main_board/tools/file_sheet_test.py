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
#   --view NAME         over the arranger or the tracker, else over the looper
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

# Before the page's own scripts: no offer of a guide, and a list of all that the regions say. The same
# text put there once more is no change to a screen reader
START = """
localStorage.setItem('quantumsid-guide-offered', '1');
localStorage.setItem('quantumsid-song-view', 'VIEW');
window.heard = [];
addEventListener('DOMContentLoaded', () => {
  for (const id of ['said', 'alarm']) {
    const n = document.getElementById(id);
    let was = '';
    if (n && !n.textContent) heard.empty = (heard.empty || 0) + 1;
    if (n) new MutationObserver(() => { if (n.textContent && n.textContent !== was) heard.push([id, n.textContent.trim()]); was = n.textContent; }).observe(n, { childList: true, characterData: true, subtree: true });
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

    def press(self, name, times=1):
        """With the mouse, where the key is now. Two are a double click, both at that place."""
        x, y = self.b.js("(() => { const k = [...document.querySelectorAll('#loops-screen button')].find((b) => (b.getAttribute('aria-label') || b.textContent) === %s);"
                         " k.scrollIntoView({ block: 'center' }); const r = k.getBoundingClientRect(); return [r.x + r.width / 2, r.y + r.height / 2]; })()" % json.dumps(name))
        for n in range(1, times + 1):
            for what in ("mousePressed", "mouseReleased"):
                self.b.call("Input.dispatchMouseEvent", type=what, x=x, y=y, button="left", buttons=1, clickCount=n)
            time.sleep(0.12)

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

    def walk(name, times, shift=False):
        """The names of what has the focus after each press."""
        out = []
        for _ in range(times):
            p.key(name, shift)
            out.append((p.focus() or ("", ""))[1])
        return out

    def save_as(name):
        p.put("Save as")
        p.key("Enter")
        time.sleep(0.2)
        p.write(name)
        p.key("Enter")

    p.test("both regions are in the tree from the start, and empty", None,
           lambda: {"status", "alert"} <= {r for r, _, _ in p.tree()} and b.js("heard.empty") == 2)
    p.test("the File key says the song, that it opens a dialog and that it is closed", None,
           lambda: file_key()[0] == "File, Untitled, not saved" and file_key()[1].get("hasPopup") == "dialog" and file_key()[1].get("expanded") is False)
    p.test("Enter opens the dialog, and with no songs New has the focus", lambda: (p.put("File, Untitled, not saved"), p.key("Enter")),
           lambda: p.has("dialog", "File, Untitled") and p.focus() == ("button", "New") and file_key()[1].get("expanded") is True)
    p.test("the hidden input for a file is not in the tree, its key is", None,
           lambda: p.has("button", "Import MIDI") and not any(n == "MIDI file" for _, n, _ in p.tree()))
    p.test("Tab goes on to Save, which asks for a name in a dialog with that question as its name", lambda: (p.key("Tab"), p.key("Enter")),
           lambda: p.has("dialog", "Save this song as") and p.focus() == ("textbox", "Name"))
    p.test("typed, and Enter: saved, said once, and the focus is back on Save", lambda: (p.write("Verse idea"), p.key("Enter")),
           lambda: len(said("Saved as Verse idea")) == 1 and p.focus() == ("button", "Save") and file_key()[0] == "File, Verse idea, saved")
    p.test("Escape closes, and the focus is back on the File key", lambda: p.key("Escape"),
           lambda: p.focus() == ("button", "File, Verse idea, saved") and not p.has("dialog", "File, Verse idea") and file_key()[1].get("expanded") is False)
    p.test("Space opens it on the open song", lambda: p.key("Space"), lambda: p.focus() == ("button", "Open again Verse idea"))
    for name in ("Bridge", NASTY):
        p.test("Save as keeps " + name, lambda: save_as(name), lambda: len(said("Saved as " + name)) == 1 and p.focus() == ("button", "Save as"))
    p.test("closed and opened, the focus is on the open song and not on the first", lambda: (p.put("Open Verse idea"), p.key("Enter"), time.sleep(0.6), p.key("Escape"), time.sleep(0.2), p.key("Enter")),
           lambda: p.focus() == ("button", "Open again Verse idea") and row("Bridge")[0] is None)
    p.test("Tab goes round in the sheet, from its last key to New", lambda: (p.put("Delete " + b.js("shelfList.songs[shelfList.songs.length - 1].name")), p.key("Tab")),
           lambda: p.focus() == ("button", "New"), wait=1)
    p.test("and back", lambda: p.key("Tab", shift=True), lambda: p.focus()[1].startswith("Delete ") and b.js("shelfOpen"), wait=1)
    p.test("the mouse can still go out of it, the clock works while it is open", lambda: b.js("document.querySelector('.loop-transport [data-do=metronome]').focus()"),
           lambda: b.js("shelfOpen && !!document.activeElement.closest('.loop-transport')"), wait=0)
    p.test("back to the last one", lambda: (p.put("Open " + NASTY), p.key("Enter")), lambda: p.focus() == ("button", "Open again " + NASTY))
    p.test("nothing of a name is taken as a page", None, lambda: not b.js("!!document.querySelector('#loops-screen img, #said img')"))
    p.test("each key of a row says its word and then the song", None,
           lambda: all(p.has("button", w + " Bridge") for w in ("Open", "Rename", "Duplicate", "Export", "Delete")) and p.has("button", "Open again " + NASTY))
    p.test("the table has a name and heads of its columns", None,
           lambda: p.has("table", "Open a song") and "Open/Song/Size/Saved/Change" in "/".join(n for r, n, _ in p.tree() if r == "columnheader"))  # the views have tables too
    p.test("the open song is marked, and with words", None, lambda: row(NASTY) == ["true", NASTY + "open", "Open again"] and row("Bridge") == [None, "Bridge", "Open"])

    p.test("Open says so, and the focus stays in the row", lambda: (p.put("Open Verse idea"), p.key("Enter")),
           lambda: len(said("Opened Verse idea")) == 2 and p.focus() == ("button", "Open again Verse idea"))
    p.test("a change is said by the File key, in the row and on its key",
           lambda: (time.sleep(1.5), b.js("command('transpose', 0, { by: 1 }, true)")),  # its notes have come again by then
           lambda: file_key()[0] == "File, Verse idea, not saved" and row("Verse idea") == ["true", "Verse ideaopen, not saved", "Open saved"]
           and p.focus() == ("button", "Open saved Verse idea"))
    p.test("Open saved asks first, on the key that changes nothing", lambda: p.key("Enter"),
           lambda: p.has("alertdialog", "Verse idea has changes that are not saved. Save them before the saved Verse idea is opened? If not, the board keeps a copy.") and p.focus() == ("button", "Cancel"))
    p.test("the rest of the sheet is not there for a screen reader while it asks", None,
           lambda: not any(p.has("button", n) for n in ("Save as", "New", "Close", "Open Bridge", "Delete Bridge")) and p.has("button", "Save") and p.has("dialog", "File, Verse idea"))
    p.test("Tab goes through the three answers and round again, and never out of the question", None,
           lambda: walk("Tab", 4) == ["Save", "Don't save", "Cancel", "Save"], wait=0)
    p.test("Shift and Tab the other way", None, lambda: walk("Tab", 4, shift=True) == ["Cancel", "Don't save", "Save", "Cancel"], wait=0)
    p.test("something on the page that is given the focus does not keep it", lambda: b.js("fileKey().focus()"), lambda: p.focus() == ("button", "Cancel") and b.js("!!question"))
    p.test("Tab comes back also when the focus was lost", lambda: (b.js("document.activeElement.blur()"), p.key("Tab")), lambda: p.focus() == ("button", "Save"), wait=1)
    p.test("Escape is Cancel then too, and the focus is back in the row", lambda: (b.js("document.activeElement.blur()"), p.key("Escape")),
           lambda: p.focus() == ("button", "Open saved Verse idea") and b.js("question === null && shelfOpen"), wait=1)
    p.test("asked again", lambda: (time.sleep(0.5), p.put("Open saved Verse idea"), p.key("Enter")), lambda: p.focus() == ("button", "Cancel"))
    p.test("Escape is Cancel, and the focus is back in the row", lambda: p.key("Escape"),
           lambda: p.focus() == ("button", "Open saved Verse idea") and file_key()[0].endswith("not saved") and p.has("dialog", "File, Verse idea"))
    p.test("Don't save goes back to the saved one", lambda: (p.key("Enter"), time.sleep(0.3), p.key("Tab", shift=True), p.key("Enter")),
           lambda: file_key()[0] == "File, Verse idea, saved" and p.focus() == ("button", "Open again Verse idea"))

    p.test("drawn again, the focus stays at its key", lambda: (p.put("Duplicate Bridge"), b.js("showShelf(); listSongs().then(showShelf)")),
           lambda: p.focus() == ("button", "Duplicate Bridge"))
    p.test("renamed, it stays in the row, which is at another place now",
           lambda: (p.put("Rename Bridge"), p.key("Enter"), time.sleep(0.3), p.write("Tail"), p.key("Enter")),
           lambda: len(said("Renamed to Tail")) == 1 and p.focus() == ("button", "Rename Tail"))
    p.test("another song gets the old name, and the first one is open again", lambda: (save_as("Bridge"), time.sleep(1), p.put("Open Verse idea"), p.key("Enter")),
           lambda: p.focus() == ("button", "Open again Verse idea") and row("Bridge"))
    p.test("deleted, the next row has the focus and not the Delete of the one that was renamed",
           lambda: (p.put("Delete Bridge"), p.key("Enter"), time.sleep(0.3), p.key("Tab", shift=True), p.key("Enter"), time.sleep(0.5)), lambda: not row("Bridge") and p.focus() == ("button", "Open Tail"))
    p.test("a name that is taken is an alert, not a status, and is still there to be changed", lambda: save_as("TAIL"),
           lambda: any(w == "alarm" and "already" in t for w, t in p.heard()) and not any(w == "said" and "already" in t for w, t in p.heard())
           and p.focus() == ("textbox", "Name") and b.js("document.activeElement.value") == "TAIL")
    p.test("the same once more is said once more", lambda: p.key("Enter"), lambda: len([t for w, t in p.heard() if w == "alarm" and "already" in t]) == 2)

    p.test("Escape leaves it, and the focus is back on Save as", lambda: p.key("Escape"), lambda: p.focus() == ("button", "Save as") and b.js("question") is None)

    p.test("Delete asks by its text, on Cancel", lambda: (p.put("Delete Tail"), p.key("Enter")),
           lambda: p.has("alertdialog", "Delete Tail? This can not be undone.") and p.focus() == ("button", "Cancel"))
    p.test("Enter there keeps the song, and the focus is back on Delete", lambda: p.key("Enter"), lambda: p.focus() == ("button", "Delete Tail"))
    p.test("deleted, the next row has the focus", lambda: (p.key("Enter"), time.sleep(0.3), p.key("Tab", shift=True), p.key("Enter")),
           lambda: len(said("Deleted Tail")) == 1 and p.focus() == ("button", "Open again Verse idea"))
    p.test("a double click on Open opens it, and the focus stays in the row", lambda: (time.sleep(0.5), p.press("Open " + NASTY, 2), time.sleep(0.5)),
           lambda: p.focus() == ("button", "Open again " + NASTY) and b.js("question") is None)
    p.test("one on the Delete of a song asks for that song and answers nothing", lambda: (time.sleep(0.5), p.press("Delete Verse idea", 2), time.sleep(0.3)),
           lambda: p.has("alertdialog", "Delete Verse idea? This can not be undone.") and p.focus() == ("button", "Cancel") and row("Verse idea"))
    p.test("Escape, and that one is open again", lambda: (p.key("Escape"), time.sleep(0.5), p.put("Open Verse idea"), p.key("Enter")), lambda: p.focus() == ("button", "Open again Verse idea"))
    p.test("with no row after it the one before has it", lambda: (p.put("Delete Verse idea"), p.key("Enter"), time.sleep(0.3), p.key("Tab", shift=True), p.key("Enter")),
           lambda: len(said("Deleted Verse idea")) == 1 and p.focus() == ("button", "Open " + NASTY) and file_key()[0] == "File, Untitled, not saved")
    p.test("and with none left New has it", lambda: (p.put("Delete " + NASTY), p.key("Enter"), time.sleep(0.3), p.key("Tab", shift=True), p.key("Enter")),
           lambda: len(said("Deleted " + NASTY)) == 1 and p.focus() == ("button", "New"))
    p.test("New says what it is before, and Save asks for a name first", lambda: (p.key("Enter"), time.sleep(0.3), p.key("Tab", shift=True), p.key("Tab", shift=True), p.key("Enter")),
           lambda: p.has("dialog", "Name of this song, before a new song begins") and p.focus() == ("textbox", "Name"))
    p.test("both are said in one message, and the focus is back on New", lambda: (p.write("First try"), p.key("Enter")),
           lambda: len(said("Saved as First try. A new song is open")) == 1 and not said("Saved as First try") and p.focus() == ("button", "New"))
    p.test("an empty song is not saved, with the reason, and the name is kept", lambda: save_as("Nothing"),
           lambda: ["alarm", "This song has no notes yet"] in p.heard() and p.focus() == ("textbox", "Name") and b.js("document.activeElement.value") == "Nothing")
    p.test("left, and First try is open again", lambda: (p.key("Escape"), time.sleep(0.3), p.put("Open First try"), p.key("Enter")), lambda: file_key()[0] == "File, First try, saved")
    time.sleep(1.5)  # its notes come, or there would be none to write to
    notes = b.js("state.loops.past.changes")
    p.test("a letter pressed in the sheet writes no note", lambda: (p.key("KeyZ"), time.sleep(1.2)), lambda: b.js("state.loops.past.changes") == notes)

    # A take. Nothing is said while it is counted in or recorded, and what there was comes after it
    recording = "['armed', 'recording', 'over'].includes(loopAt(3).state)"
    b.js("command('record', 3, { on: true })")
    p.test("a take begins", None, lambda: b.js(recording))
    before = len(p.heard())
    since = lambda: [h for h in p.heard()[before:] if h != ["said", "Recording"]]  # that it has begun is the one thing that is said
    p.test("and saving in the middle of it says nothing", lambda: (save_as("In a take"), time.sleep(1.5)),
           lambda: b.js("songNow().name") == "In a take" and b.js(recording) and not since(), wait=1)
    p.test("an error in the middle of it is only shown", lambda: (b.js("text($('toast'), '')"), b.js("send(3, '/api/loops', '{}')"), time.sleep(1.5)),
           lambda: not since() and b.js("$('toast').textContent !== ''") and b.js(recording), wait=1)
    p.test("both are said once it is over", lambda: b.js("command('record', 3, { on: false })"),
           lambda: len([t for w, t in since() if w == "said" and t.endswith("Saved as In a take")]) == 1 and len([w for w, _ in since() if w == "alarm"]) == 1 and not b.js(recording))

    b.js("command('record', 3, { on: true })")
    p.test("another take begins", None, lambda: b.js(recording))
    before = len(p.heard())
    lost = "Lost the connection to the board. Trying again."
    p.test("a connection that is back at once is not told", lambda: (b.js("socket.close()"), time.sleep(2)), lambda: b.js("!!socket") and b.js(recording) and not since(), wait=1)
    b.js("window.RealSocket = WebSocket; WebSocket = class { constructor() { setTimeout(() => this.onclose?.(), 50); } close() {} send() {} }; socket.close(); 0")
    p.test("one that stays away is, in the middle of a take", None, lambda: len(said(lost, "alarm")) == 1 and b.js(recording), wait=9)
    p.test("that it is back waits for the end of the take", lambda: (b.js("WebSocket = RealSocket; 0"), time.sleep(5)),
           lambda: b.js("!!socket") and b.js(recording) and not any("Connected again" in t for _, t in p.heard()), wait=1)
    p.test("and is said then", lambda: b.js("command('record', 3, { on: false })"), lambda: len([t for _, t in p.heard() if "Connected again" in t]) == 1 and not b.js(recording))

    # One that waits for the first key can wait for long, and a message only stands for a moment
    b.js("command('cut', 3); options({ firstKey: true })")
    time.sleep(1)
    p.test("a take waits for the first key", lambda: b.js("command('record', 3, { on: true })"), lambda: b.js("loopAt(3).state === 'armed' && loopAt(3).key"))
    before = len(p.heard())
    p.test("an error is said at once then", lambda: b.js("send(3, '/api/loops', '{}')"), lambda: [w for w, _ in p.heard()[before:]] == ["alarm"] and b.js("loopAt(3).state === 'armed'"))
    b.js("command('record', 3, { on: false }); options({ firstKey: false })")
    time.sleep(1)

    # A recovery copy: Throw away is for good. One of Verse idea waits from before
    kept = "songNow().copies.some((c) => c.name === 'In a take')"
    b.js("command('transpose', 0, { by: 1 }, true)")
    p.test("the song has changes", None, lambda: b.js("songNow().unsaved"))
    p.test("New keeps a copy of them", lambda: (p.put("New"), p.key("Enter"), time.sleep(0.5), p.key("Tab", shift=True), p.key("Enter")), lambda: b.js(kept))
    p.test("a key says which copy it throws away", lambda: (p.key("Escape"), time.sleep(0.5)), lambda: p.has("button", "Throw away the copy of In a take") and not b.js("shelfOpen"))
    p.test("and asks by its text, on Cancel", lambda: (p.put("Throw away the copy of In a take"), p.key("Enter")),
           lambda: p.has("alertdialog", "Throw away the copy of In a take? This can not be undone.") and p.focus() == ("button", "Cancel"))
    p.test("Escape keeps it, and the focus is back on that key", lambda: p.key("Escape"), lambda: p.focus() == ("button", "Throw away the copy of In a take") and not b.js("shelfOpen"))
    p.test("thrown away it is said which, and the focus is in the sheet",
           lambda: (p.key("Enter"), time.sleep(0.5), p.key("Tab", shift=True), p.key("Enter")),
           lambda: len(said("Thrown away the copy of In a take")) == 1 and p.focus() == ("button", "New") and b.js("shelfOpen") and not b.js(kept))
    p.test("In a take is open again", lambda: (p.put("Open In a take"), p.key("Enter")), lambda: file_key()[0] == "File, In a take, saved")
    time.sleep(1.5)

    # A file from this computer
    def choose():
        node = b.call("Runtime.evaluate", expression="document.querySelector('[data-do=songFile]')")["result"].get("objectId", "")
        b.call("DOM.setFileInputFiles", files=[p.midi], objectId=node)
    b.js("fetch('/api/song.mid?date=0').then((r) => r.arrayBuffer()).then((a) => { window.sheetFile = [...new Uint8Array(a)]; })")
    with open(p.midi, "wb") as f:
        f.write(bytes(b.js("sheetFile")))
    b.js("window.realFetch = fetch; fetch = async (url, more) => { if (url === '/api/song') await new Promise((done) => setTimeout(done, 1500)); return realFetch(url, more); }; 0")
    p.test("a file that comes in late leaves the focus to who types a name", lambda: (p.put("Import MIDI"), choose(), p.put("Save as"), p.key("Enter"), time.sleep(0.2), p.write("abc")),
           lambda: any("sheet.mid can be imported now" in t for w, t in p.heard() if w == "said") and p.focus() == ("textbox", "Name") and b.js("document.activeElement.value") == "abc")
    b.js("fetch = realFetch; 0")
    p.test("left again, the key for the import says Import", lambda: p.key("Escape"), lambda: p.has("button", "Import") and p.focus() == ("button", "Save as"))
    p.test("the name a question asks for is held too", lambda: (p.put("Save as"), p.key("Enter")), lambda: walk("Tab", 3) == ["Save", "Cancel", "Name"], wait=0)
    p.test("left with Escape", lambda: p.key("Escape"), lambda: p.focus() == ("button", "Save as"))
    p.test("a question that comes from the page and not from the sheet", lambda: (p.key("Escape"), time.sleep(0.5), b.js("command('transpose', 0, { by: 1 }, true)"), time.sleep(1), p.put("Import"), p.key("Enter")),
           lambda: p.focus() == ("button", "Cancel") and p.has("alertdialog", b.js("question.words")))
    p.test("goes back there with Escape, and the sheet it opened is closed", lambda: p.key("Escape"), lambda: p.focus() == ("button", "Import") and not b.js("shelfOpen"))
    p.test("the sheet is open again", lambda: (b.js("fileKey().focus()"), p.key("Enter")), lambda: b.js("shelfOpen") and p.has("button", "Import MIDI"))
    p.test("a file that came in has the focus on its heading", lambda: (p.put("Import MIDI"), choose()), lambda: p.focus() and p.focus()[0] == "heading" and p.focus()[1].startswith("sheet.mid"))
    p.test("a letter there writes no note", lambda: (b.js("window.notes = state.loops.past.changes; 0"), p.key("KeyZ"), time.sleep(1.2)), lambda: b.js("state.loops.past.changes === notes"))
    p.test("left again, the File key has it", lambda: (p.key("Tab"), p.key("Tab"), p.key("Enter")), lambda: p.focus()[1].startswith("File, "))
    p.test("no message was put on the page as anything but text", None, lambda: b.js("[...document.querySelectorAll('#said, #alarm')].every((n) => !n.children.length)"))

    # What lies on top closes first
    p.test("help that is open somewhere else goes when the sheet opens", lambda: (b.js("if (shelfOpen) openShelf(false); hideHelp(); looper().querySelector('.info[data-help=loop_views]').focus()"), p.key("Enter"), time.sleep(0.3), b.js("window.wasHelp = !!helpOpen; fileKey().focus()"), p.key("Enter"), time.sleep(0.5)),
           lambda: b.js("wasHelp && shelfOpen && !helpOpen"))
    p.test("so one Escape closes the sheet", lambda: p.key("Escape"), lambda: not b.js("shelfOpen") and p.focus()[1].startswith("File, "))

    # The sheet lies over the page and takes no room from it, also with many songs
    b.js("(async () => { while (shelfList.songs.length < 12) { await post('/api/songs', { do: 'duplicate', name: shelfList.songs[0].name }); await listSongs(); } })(); 0")
    time.sleep(2)
    places = "JSON.stringify([...looper().children].filter((n) => !n.matches('.loop-top') && n.getClientRects().length).map((n) => { const r = n.getBoundingClientRect(); return [n.className, Math.round(r.top + scrollY), Math.round(r.height)]; }))"
    for size in ((1024, 768), (1280, 800), (1366, 768)):
        b.size(*size)
        b.js("scrollTo(0, 0)")
        time.sleep(0.6)
        before = b.js(places)
        p.test("at %d with 12 songs nothing on the page moves or gets smaller when the sheet opens" % size[0], lambda: (b.js("fileKey().focus()"), p.key("Enter"), time.sleep(0.5)),
               lambda: b.js("shelfOpen && boxOf('shelf').querySelectorAll('.loop-name').length") >= 12 and b.js(places) == before)
        p.test("at %d it ends in the window" % size[0], None, lambda: b.js("boxOf('shelf').getBoundingClientRect().bottom <= innerHeight + 1"))
        p.test("at %d its last key can be reached" % size[0], lambda: b.js("[...boxOf('shelf').querySelectorAll('button')].pop().focus()"),
               lambda: b.js("(() => { const r = document.activeElement.getBoundingClientRect(), s = boxOf('shelf').getBoundingClientRect(); return boxOf('shelf').contains(document.activeElement) && r.bottom <= Math.min(s.bottom, innerHeight) + 1 && r.top >= s.top; })()"))
        p.test("at %d it closes again" % size[0], lambda: p.key("Escape"), lambda: not b.js("shelfOpen"))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--scratch", required=True)
    parser.add_argument("--touch", action="store_true")
    parser.add_argument("--view", default="looper", choices=("looper", "arranger", "tracker"))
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
            b.call("Page.addScriptToEvaluateOnNewDocument", source=START.replace("VIEW", a.view))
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
