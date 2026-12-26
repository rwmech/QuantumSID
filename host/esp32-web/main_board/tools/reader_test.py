#!/usr/bin/env python3
# reader_test.py
# Description: goes through the three views of the Looper page as somebody does who hears them: with
#              real keys, and by the accessibility tree that a screen reader has. It lists what passed
# Status: complete for the steps, the order and the scenes, and what Assistance adds to them
# Required: Python 3.7 or later, tools/reader/reader.py of this repo, Brave, and what mock_loops.py
#           needs, a g++ on the PATH among it. The looper behind the page is the real one
#
#   python main_board/tools/reader_test.py                 1920 wide, exit code 1 if something failed
#   --width 1024 --height 768 --touch                      as a tablet
#   --reader FOLDER   where reader.py is      --folder FOLDER   for the profile of Brave
#
# Nothing here says how it sounds. Only a person with a screen reader finds that out.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import json
import os
import re
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[3]
parser = argparse.ArgumentParser()
parser.add_argument("--width", type=int, default=1920)
parser.add_argument("--height", type=int, default=1080)
parser.add_argument("--touch", action="store_true")
parser.add_argument("--reader", default=str(REPO / "tools" / "reader"))
parser.add_argument("--folder", default=str(REPO / ".claude" / "scratch" / "reader"))
args = parser.parse_args()
sys.path.insert(0, args.reader)
import reader as tool  # noqa: E402

failed, count = [], 0


def test(name, good, about=""):
    global count
    count += 1
    print(("ok    " if good else "FAIL  ") + name + ("" if good or not about else ": " + str(about)[:400]), flush=True)
    if not good:
        failed.append(name)


class Ears(tool.Reader):
    def js(self, code):
        r = self.web.call("Runtime.evaluate", expression=code, awaitPromise=True, returnByValue=True)
        if "exceptionDetails" in r:
            raise RuntimeError(r["exceptionDetails"].get("exception", {}).get("description", "")[:300])
        return r["result"].get("value")

    def until(self, code, seconds=8):
        end = time.time() + seconds
        while time.time() < end:
            if self.js("(() => { try { return !!(%s); } catch (e) { return false; } })()" % code):
                return True
            time.sleep(.05)
        return False

    def now(self):
        """What has the focus: role, name, and the grid or list it is in."""
        root, nodes = self.tree()
        n = self.focus_of(root, nodes)
        if n is None:
            return "", "", ""
        return n.role, n.name, next((p.name for p in self.above(n) if p.role in ("grid", "treegrid", "listbox")), "")

    def press(self, *keys):
        for key in keys:
            self.strike(key)
            time.sleep(.06)
        time.sleep(.15)
        return self.now()

    def asks(self, node, **what):
        """Accessibility.queryAXTree below the first element that fits the selector."""
        doc = self.web.call("DOM.getDocument")["root"]["nodeId"]
        at = self.web.call("DOM.querySelector", nodeId=doc, selector=node)["nodeId"]
        return [n for n in self.web.call("Accessibility.queryAXTree", nodeId=at, **what)["nodes"] if not n.get("ignored")]

    def cell(self):
        """All that the tree says of the element with the focus, to compare."""
        at = self.web.call("Runtime.evaluate", expression="document.activeElement")["result"]["objectId"]
        n = self.web.call("Accessibility.getPartialAXTree", objectId=at, fetchRelatives=False)["nodes"][0]
        return n.get("backendDOMNodeId"), json.dumps([n.get("role"), n.get("name"), n.get("description"), n.get("value"), n.get("properties")], sort_keys=True)

    def heard_since(self, start):
        return [words for when, how, words in self.said[start:] if how in ("polite", "assertive")]


SHOWN = "!document.getElementById('loops-screen').hidden && state?.loops && copyNow()"


def everything_named(ears, view):
    found = [f for f in ears.faults() if f[0] in ("no name", "no role", "title", "language", "short name")]
    test(view + ": every control, grid and table has a name", not found, found)


def one_stop(ears, selector, what):
    n = ears.js("document.querySelectorAll('%s [tabindex=\"0\"], %s[tabindex=\"0\"]').length" % (selector, selector))
    test(what + " has one stop for Tab", n == 1, n)


def in_and_out(ears, what, name, outside):
    """Tab leaves what has the focus, and Shift with Tab comes back to the same cell, which says all of its place."""
    was = ears.cell()[0]
    for key, back in (("Tab", "Shift+Tab"), ("Shift+Tab", "Tab")):
        there = ears.press(key)
        test("%s: %s leaves it" % (what, key), there[0] != "" and there[2] != name, there)
        test("%s: and %s comes back to the same cell" % (what, back), re.match(r"Bar \d+, beat ", ears.press(back)[1]) and ears.cell()[0] == was, ears.now())


def note(ears, what, grid):
    """Types a note, and undoes it. The focus is on a note cell of the grid."""
    start = len(ears.said)
    row = ears.js("document.activeElement.closest('[role=row]').getAttribute('aria-rowindex')")
    column = ears.js("document.activeElement.getAttribute('aria-colindex')")
    role, name, where = ears.press("c")
    test(what + ": after a note the focus is on a cell of the rows", role == "gridcell" and where == grid, (role, name, where))
    sel = '%s [role=row][aria-rowindex="%s"]' % (".trk-rows" if what == "Tracker" else ".loop-sheet", row)
    cells = [n["name"]["value"] for n in ears.asks(sel, role="gridcell")]
    test(what + ": the cell has the note as its name", any(re.match(r"E \d, velocity \d+", c) for c in cells), cells)
    said = ears.heard_since(start)
    test(what + ": the note is said once", len([w for w in said if re.match(r"E \d", w)]) == 1, said)
    start = len(ears.said)
    role, name, where = ears.press("Ctrl+z")
    ears.settle(.6)
    test(what + ": undo keeps the focus and is said", ears.now()[0] == "gridcell" and any(w.startswith("Undone") for w in ears.heard_since(start)), (ears.now(), ears.heard_since(start)))
    return column


def stays(ears, what, start_it, stop_it, seconds=5):
    """While the band plays nothing is said, and the cell with the focus stays as it is."""
    before = ears.cell()
    said = len(ears.said)
    ears.js(start_it)
    test(what + ": it plays", ears.until("state.clock.running"))
    ears.settle(1)
    lit = ears.js("rowsLit()")
    said_at_start = ears.heard_since(said)
    seen, rows = set(), {lit}
    end = time.time() + seconds
    while time.time() < end:
        seen.add(ears.cell())
        rows.add(ears.js("rowsLit()"))
        time.sleep(.15)
    test(what + ": the row that plays goes on", len(rows) > 3, rows)
    test(what + ": the cell with the focus stays the same in the tree", seen == {before}, (before, [s for s in seen if s != before][:2]))
    test(what + ": nothing is said meanwhile", ears.heard_since(said) == said_at_start and len(said_at_start) <= 1, ears.heard_since(said))
    test(what + ": nothing says that it is the current one", ears.js("document.querySelectorAll('#loops-screen [role=grid] :is([aria-current], [aria-live])').length") == 0)
    ears.js(stop_it)
    ears.until("!state.clock.running")


def take(ears, what):
    """That it is counted in and that it has begun, once each, and when it has ended what it has become."""
    ears.js("DO.choose(0)")
    ears.until("trackNow() === 0 && copyNow()")
    start = len(ears.said)
    ears.js("DO.record(0)")
    test(what + ": a take begins", ears.until("loopAt(0).state === 'recording' || loopAt(0).state === 'over'", 15))
    ears.js("toast('Something else')")
    ears.settle(1.5)
    test(what + ": the lead-in and the take are said once each, and nothing else while it lasts", ears.heard_since(start) == ["Lead-in", "Recording"], ears.heard_since(start))
    ears.js("DO.record(0)")
    ears.until("!['armed', 'recording', 'over'].includes(loopAt(0).state)")
    ears.settle(1.5)
    said = " ".join(ears.heard_since(start))
    test(what + ": then it is, and that nothing was played", re.search(r"Nothing recorded on ", said) and "Something else" in said, said)
    ears.until("inLine && copyNow()?.changed === loopAt(0).changed")
    start = len(ears.said)
    ears.js("DO.record(0)")
    test(what + ": one more take", ears.until("['recording', 'over'].includes(loopAt(0).state)", 15))
    for key in (61, 63):
        ears.js("(async () => { await fetch('/__key?1,%d,90'); })()" % key)
        ears.settle(.4)
        ears.js("(async () => { await fetch('/__key?1,%d,0'); })()" % key)
        ears.settle(.2)
    ears.js("DO.record(0)")
    ears.until("!['armed', 'recording', 'over'].includes(loopAt(0).state)")
    ears.settle(1.5)
    test(what + ": it says what the take has added, and not all there is", ears.heard_since(start)[-1:] and ears.heard_since(start)[-1].startswith("Recorded 2 notes on "), ears.heard_since(start))


def bars(ears, view):
    """A bar more and a bar less change the length of the loop, and say the new one."""
    was = ears.js("shownAt(trackNow()).bars")
    for do, then in (("moreBars", was + 1), ("lessBars", was)):
        ears.js("[...looper().querySelectorAll('[data-do=%s]')].find((n) => n.getClientRects().length).focus()" % do)
        start = len(ears.said)
        ears.press("Enter")
        ears.until("shownAt(trackNow()).bars === %d" % then)
        ears.settle(.5)
        test("%s: %s says the new length, and keeps the focus" % (view, ears.now()[1]), ears.heard_since(start) == ["%d bar%s" % (then, "" if then == 1 else "s")] and ears.now()[0] == "button",
             (ears.now(), ears.heard_since(start)))


def places(ears, what, moves):
    """Each key, and what the cell it goes to begins with: of its place what is new, and that first."""
    wrong = []
    for key, words in moves:
        name = ears.press(key)[1]
        if not re.match(words, name):
            wrong.append((key, words, name))
    test(what + ": a cell begins with what is new of its place", not wrong, wrong)
    steps = ".trk-rows" if what == "Tracker" else ".loop-sheet"
    heads = [n["name"]["value"] for role in ("rowheader", "columnheader") for n in ears.asks(steps, role=role)]
    test(what + ": and no header of a row or a column says it once more", not heads, heads)


def whole_bars(ears, view):
    """From the first step of a bar, Shift with Page up and down takes whole bars. The cursor is there, and has a bar on both sides."""
    places(ears, view + ", whole bars", [("Shift+PageDown", r"1 bar(, |$)"), ("Shift+PageDown", r"2 bars, "), ("Shift+PageUp", r"1 bar, "), ("Shift+PageUp", r"Beat 1, "), ("Shift+PageUp", r"1 bar, "), ("Shift+PageDown", r"Bar \d+, beat 1, ")])
    test(view + ": nothing is selected after the way back", ears.js("!anchor"))


def escape(ears, view, *places_):
    """Escape goes back to the cell with the cursor from the controls around the steps, from the top of the page and from nowhere."""
    where = ears.js("JSON.stringify(cursor)")
    wrong = []
    for place in ("[data-do=metronome]", "[data-do=tempo]", "header.top nav a", "#skin-key", ".loop-one .loop-edit .info") + places_:
        there = ears.js("(() => { const n = [...document.querySelectorAll('%s')].find((k) => k.getClientRects().length); n?.focus(); return document.activeElement === n; })()" % place.replace("'", '"'))
        now = ears.press("Escape")
        if not there or now[0] != "gridcell" or not re.match(r"(Block \d+, \w+, b|B)ar \d+, beat ", now[1]):
            wrong.append((place, there, now))
    ears.js("document.activeElement.blur()")
    now = ears.press("Escape")
    test(view + ": Escape goes back to the steps from everywhere", not wrong and now[0] == "gridcell" and ears.js("JSON.stringify(cursor)") == where, (wrong, now))


def sheet(ears, view):
    ears.js("DO.view(0, { dataset: { view: '%s' } })" % view.lower())
    ears.until("view === '%s' && copyNow()" % view.lower())
    ears.settle(.5)
    everything_named(ears, view)
    ears.js("moveTo({ row: 0, field: 0 }); SHEET.place(true)")
    grid = ears.now()[2]
    test(view + ": the steps are a grid with a name", re.match(r"Steps of .+, pattern \d", grid), ears.now())
    one_stop(ears, ".loop-sheet", view + ": the grid of the steps")
    in_and_out(ears, view + ", the steps", grid, "")
    for keys in (["ArrowDown"], ["ArrowRight"], ["End"], ["Home"], ["Ctrl+End"], ["Ctrl+Home"], ["PageDown"], ["PageUp"], ["Shift+ArrowDown"], ["Escape"]):
        role, name, where = ears.press(*keys)
        if role != "gridcell" or where != grid or not name:
            test(view + ": the focus after " + keys[0], False, (role, name, where))
            break
    else:
        test(view + ": the focus is on a cell with a name after each key", True)
    ears.js("moveTo({ row: 0, field: 0 }); fileKey().focus(); SHEET.place(true)")
    test(view + ": coming into the steps all of the place is said", re.match(r"Bar 1, beat 1, ", ears.now()[1]), ears.now())
    places(ears, view, [("ArrowDown", r"1\.2, (?!.*bar)"), ("ArrowRight", r"(no )?velocity"), ("PageDown", r"Bar 2, beat 1\.2, "), ("ArrowLeft", r"(?!Bar|.*beat)"), ("Shift+ArrowDown", r"2 steps, "), ("Shift+PageDown", r"1 bar and 2 steps, ")])
    start = len(ears.said)
    ears.press("Ctrl+c")
    ears.settle(.4)
    test(view + ": copy says how much", any(re.match(r"\d+ notes?( and .+)? copied, 1 bar and 2 steps$", w) for w in ears.heard_since(start)), ears.heard_since(start))
    ears.press("Escape")
    ears.js("moveTo({ row: perBar(), field: 0 }); SHEET.place(true)")
    whole_bars(ears, view)
    escape(ears, view, *([".arr-order button", ".arr-scenes input"] if view == "Arranger" else [".loop-list button"]))
    # The notes come after the cell got the focus, and maybe in other cells: then all of the place is said with them
    ears.js("moveTo({ row: 0, field: 0 }); SHEET.place(true); copies.clear(); showSheet(); loadLoops()")
    ears.until("copyNow()?.events.length")
    ears.settle(.4)
    test(view + ": when the notes have come, all of the place is said with the note", re.match(r"Bar 1, beat 1, (?!being read)", ears.now()[1]), ears.now())
    bars(ears, view)
    ears.js("moveTo({ row: 1, field: 0 }); SHEET.place(true)")
    note(ears, view, grid)


def tracker(ears):
    ears.js("DO.view(0, { dataset: { view: 'tracker' } })")
    test("Tracker: opened by its key, the cell with the cursor gets the focus", ears.until("document.activeElement.getAttribute('role') === 'gridcell'"), ears.now())
    ears.until("copyNow()")
    ears.settle(.5)
    test("Tracker: the first cell says all of its place with its note", re.match(r"(Block 1, \w+, b|B)ar 1, beat 1, [A-Z]\w+, (?!being)\w", ears.now()[1]), ears.now())
    # Here the notes come into the same cell. In the other two views it is another one, see sheet()
    ears.js("copies.clear(); showSheet(); loadLoops()")
    ears.until("copyNow()?.events.length")
    ears.settle(.4)
    test("Tracker: when the notes have come, all of the place is said with the note", re.match(r"(Block 1, \w+, b|B)ar 1, beat 1, [A-Z]\w+, (?!being)\w", ears.now()[1]), ears.now())
    everything_named(ears, "Tracker")
    role, name, grid = ears.now()
    rows, cols = [ears.js("Number(document.querySelector('.trk-body').getAttribute('%s'))" % a) for a in ("aria-rowcount", "aria-colcount")]
    test("Tracker: the rows are a grid that knows how large it is", rows > 100 and cols > 7 and grid, (rows, cols, grid))
    heads = [n["name"]["value"] for n in ears.asks(".trk-top", role="group")]
    test("Tracker: the instruments above it are groups with their names", len(heads) >= 4 and all(heads), heads)
    region = [n["name"]["value"] for n in ears.asks("body", role="region")]
    test("Tracker: the region has the name of the view", "Tracker" in region and "Looper" not in region, region)
    one_stop(ears, ".trk-body", "Tracker: the grid of the rows")
    in_and_out(ears, "Tracker, the rows", grid, "")
    wrong = []
    for key in ("ArrowDown", "ArrowRight", "ArrowRight", "ArrowRight", "Ctrl+ArrowRight", "Ctrl+ArrowLeft", "End", "Home", "PageDown", "PageUp", "Ctrl+End", "Ctrl+Home",
                "Shift+ArrowDown", "Escape", "Ctrl+a", "Escape"):
        role, name, where = ears.press(key)
        if role != "gridcell" or where != grid or not name:
            wrong.append((key, role, name, where))
    test("Tracker: the focus is on a cell with a name after each key", not wrong, wrong)
    ears.press("Ctrl+Home", "Home")
    who = ears.js("TRACKER.at().track + 0 === 0 ? nameOf(0) : ''")
    places(ears, "Tracker", [("ArrowDown", r"1\.2, (?!.*%s)" % who), ("ArrowUp", r"Beat 1, "), ("PageDown", r"Bar 2, beat 1, (?!.*%s)" % who), ("PageDown", r"Bar 3, beat 1, "), ("PageDown", r"Bar 4, beat 1, "),
                             ("PageDown", r"Block 2, \w+, bar 5, beat 1, "), ("Ctrl+ArrowRight", r"(?!Bar|Block)[A-Z]\w+, "), ("PageDown", r"Bar 6, beat 1, repeat, "), ("ArrowDown", r"1\.2, (?!repeat)"),
                             ("Shift+ArrowDown", r"2 steps, \w+, "), ("Shift+PageDown", r"1 bar and 2 steps|\d+ steps"), ("Escape", r".")])
    ears.press("Ctrl+Home", "Home", "PageDown", "PageDown", "PageDown", "PageDown", "PageDown")
    start = len(ears.said)
    ears.press("Shift+Space")
    ears.until("songAt() >= 0")
    ears.settle(.6)
    test("Tracker: Shift and Space say from which bar it plays", ears.heard_since(start) == ["Plays from bar 6"], ears.heard_since(start))
    ears.press("Space")
    ears.until("!state.clock.running")
    ears.settle(.6)
    test("Tracker: and Space that it stops", ears.heard_since(start) == ["Plays from bar 6", "Stopped at bar 6"], ears.heard_since(start))
    test("Tracker: Play song is not pressed then", ears.js("document.querySelector('[data-do=songPlay]').getAttribute('aria-pressed') !== 'true'"))
    ears.js("DO.songStop()")
    ears.settle(.5)
    ears.press("Ctrl+Home", "Home", "PageDown")
    whole_bars(ears, "Tracker")
    escape(ears, "Tracker", ".trk-list [tabindex=\"0\"]" if ears.js("!!document.querySelector('.trk-list').getClientRects().length") else ".trk-tabs button")
    # A place with a pattern, in the first instrument
    ears.press("Ctrl+Home", "Home")
    for _ in range(12):
        if "silent" not in ears.now()[1]:
            break
        ears.press("Ctrl+ArrowRight")
    ears.press("ArrowDown")
    note(ears, "Tracker", grid)
    for key, words in (("Insert", "A row put in"), ("Shift+Delete", "The row taken out")):
        start = len(ears.said)
        ears.press(key)
        test("Tracker: %s says what it did" % key, ears.now()[0] == "gridcell" and words in ears.heard_since(start), (ears.now(), ears.heard_since(start)))
    ears.press("Ctrl+z", "Ctrl+z")
    ears.settle(.5)
    bars(ears, "Tracker")
    was = ears.js("copyNow().events.length")
    ears.js("document.querySelector('[data-do=trkHere]').focus()")
    start = len(ears.said)
    ears.press("n")
    ears.settle(.5)
    test("Tracker: a letter writes with the focus on a key, which keeps it, and the note is said", ears.js("copyNow().events.length") == was + 1 and ears.now()[0] == "button" and any(w.startswith("A ") for w in ears.heard_since(start)),
         (was, ears.js("copyNow().events.length"), ears.now(), ears.heard_since(start)))
    ears.press("Ctrl+z")
    ears.settle(.5)
    test("Tracker: and undo takes it back", ears.js("copyNow().events.length") == was and ears.now()[0] == "button", (ears.js("copyNow().events.length"), ears.now()))
    ears.js("TRACKER.focus()")

    for place, what in ((".trk-list", "the order"), (".trk-grid", "the scenes")):
        if ears.js("!document.querySelector('%s').getClientRects().length" % place):  # one of two tabs where there is no room
            ears.js("[...document.querySelectorAll('.trk-tabs button')].find((b) => b.getAttribute('aria-pressed') === 'false').click()")
            ears.settle(.3)
        one_stop(ears, place, "Tracker: " + what)
        ears.js("document.querySelector('%s [tabindex=\"0\"]').focus()" % place)
        wrong = []
        for key in ("ArrowDown", "ArrowDown", "ArrowUp", "ArrowRight", "ArrowLeft"):
            role, name, _ = ears.press(key)
            if not role or not re.search(r"\w\w", name):
                wrong.append((key, role, name))
        test("Tracker: %s has names that make sense alone" % what, not wrong and re.search(r"Block|Scene|pattern|silent|goes on| in ", ears.now()[1]), (wrong, ears.now()))
    ears.js("TRACKER.focus()")


def assist(ears, **settings):
    """A setting under Assistance, as its choice there sets it."""
    for name, value in settings.items():
        ears.js("(() => { const n = document.querySelector('input[name=assist-%s][value=%s]'); n.checked = true; n.dispatchEvent(new Event('change', { bubbles: true })); })()" % (name, value))
    ears.settle(.3)


def says(ears, *keys, wait=.5):
    """What is said after these keys, without what the cell with the focus says."""
    start = len(ears.said)
    ears.press(*keys)
    ears.settle(wait)
    return ears.heard_since(start)


# What a key of the song could have changed behind something that lies over the page
SONG = """JSON.stringify([state.loops.past.changes, state.clock.running, state.loops.tracks.map((l) => l && [l.state, l.mute, l.slot]), trackNow(), cursor, !!anchor, view === 'tracker' && TRACKER.at(),
    copyNow()?.changed, copyNow()?.events.length, octave, $$('*', looper()).filter((n) => !n.closest('.loop-shelf')).reduce((sum, n) => sum + n.scrollTop, 0)])"""
KEYS_OF_SONG = ("Ctrl+z", "Ctrl+y", "Ctrl+v", "Ctrl+x", "Ctrl+k", "Alt+Down", "Ctrl+Up", "c", "Delete", "=", "]", "F2", "F9", "F11")


KEYS_THAT_SCROLL = ("Alt+Down", "Alt+Up", "PageDown", "PageUp", "End", "Home", "Ctrl+End", "Ctrl+Home", "ArrowDown", "ArrowUp", "Space")


def click_in(ears, code):
    """A real press of the mouse in the middle of the element that code gives."""
    x, y = ears.js("(() => { const r = (%s).getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2]; })()" % code)
    for kind in ("mousePressed", "mouseReleased"):
        ears.web.call("Input.dispatchMouseEvent", type=kind, x=x, y=y, button="left", buttons=1 if kind == "mousePressed" else 0, clickCount=1)


def scrolls_not(ears, view, kinds):
    """Behind what is open nothing scrolls, after a press of the mouse in the rows and with the focus on a cell. What is open does."""
    rows = ".trk-rows" if view == "Tracker" else ".loop-sheet"
    for what, opens, is_open in kinds:
        ears.js("scrollTo(0, 0); (() => { const r = looper().querySelector('%s'); r.scrollIntoView({ block: 'nearest' }); r.scrollTop = 600; })()" % rows)
        ears.settle(.3)
        click_in(ears, "[...looper().querySelectorAll('%s [role=gridcell]')].filter((n) => { const r = n.getBoundingClientRect(); return document.elementFromPoint(r.left + r.width / 2, r.top + r.height / 2) === n; }).slice(-9)[0]" % rows)
        ears.settle(.3)
        pressed = ears.js("inSteps() && !!pressedIn.closest('%s')" % rows)
        ears.js("document.activeElement.blur(); 0")
        ears.js("(() => { %s; })()" % opens)
        good, wrong = ears.until(is_open), []
        ears.settle(.6)
        for where, act in (("nowhere", "document.activeElement.blur()"), ("on a cell", "TRACKER.focus()" if view == "Tracker" else "SHEET.place(true)")):
            if where == "on a cell" and (what in ("the skins", "a question") or what == "the File sheet"):
                continue  # nothing behind these can have it, or the keys are for the steps
            ears.js(act + "; 0")
            all_of_it = "JSON.stringify([scrollY, %s])" % SONG
            before = ears.js(all_of_it)
            for key in KEYS_THAT_SCROLL:
                ears.strike(key)
                time.sleep(.2)
                if ears.js(all_of_it) != before:
                    wrong.append((where, key))
                    before = ears.js(all_of_it)
        ears.js("document.activeElement.blur(); 0")
        ears.press("Escape")
        ears.settle(.3)
        test("%s, behind %s: no key scrolls" % (view, what), pressed and good and not wrong and not ears.js(is_open), (pressed, good, wrong))


def scrolls_itself(ears, kinds):
    """What is open scrolls with the same keys when it is too long, here because it is made low."""
    for (what, opens, is_open), box in zip((kinds[0], kinds[2], kinds[4]), ("document.getElementById('guide-card')", "document.getElementById('skins')", "boxOf('shelf')")):
        ears.js("(() => { %s; })()" % opens)
        good = ears.until(is_open)
        ears.settle(.6)
        style = ears.js("(() => { const b = %s, was = b.getAttribute('style') || ''; b.style.cssText += '; max-height: 90px; min-height: 0; overflow: auto'; b.scrollTop = 0; return was; })()" % box)
        ears.settle(.3)
        inside = ears.js("%s.contains(document.activeElement)" % box)
        ears.strike("PageDown")
        ears.settle(.5)
        by = [ears.js(box + ".scrollTop")]
        if what == "a guide":  # and with the focus nowhere, after a press of the mouse in it
            ears.js(box + ".scrollTop = 0")
            click_in(ears, box + ".querySelector('p')")
            ears.js("document.activeElement.blur(); 0")
            ears.strike("PageDown")
            ears.settle(.5)
            by.append(ears.js(box + ".scrollTop"))
        ears.js("%s.setAttribute('style', %s)" % (box, json.dumps(style)))
        ears.press("Escape")
        ears.settle(.3)
        test("%s that is too long scrolls with Page down" % (what[0].upper() + what[1:]), good and inside and min(by) > 0 and not ears.js(is_open), (good, inside, by))


def over_it(ears, view):
    """With something over the page no key is for the song behind it, and one Escape closes that and does nothing else."""
    ears.js("DO.view(0, { dataset: { view: '%s' } })" % view.lower())
    ears.until("view === '%s' && copyNow()" % view.lower())
    ears.settle(.5)
    kinds = (("a guide", "[...looper().querySelectorAll('.guide-go')].find((n) => n.getClientRects().length).click()", "!document.getElementById('guide-card').hidden"),
             ("the list of guides", "document.getElementById('guide-key').click()", "document.getElementById('guide-sheet').matches(':popover-open')"),
             ("the skins", "document.getElementById('skin-key').click()", "!!document.getElementById('skins')?.open"),
             ("the window of a knob", "[...looper().querySelectorAll('.map-key')].find((n) => n.getClientRects().length).click()", "!document.getElementById('mapper').hidden"),
             ("the File sheet", "fileKey().click()", "shelfOpen"),
             ("a question", "askNow({ words: 'Is this a test?', keys: [['Yes', () => {}, 'lit'], ['Cancel', null]] })", "!!question"))
    for what, opens, is_open in kinds:
        for nowhere in (False, True):
            ears.js("%s; SHEET.place(true)" % ("TRACKER.focus()" if view == "Tracker" else "0"))
            ears.js("document.activeElement.blur(); 0")
            ears.js("(() => { %s; })()" % opens)
            good = ears.until(is_open)
            ears.settle(.6)
            if nowhere:
                ears.js("document.activeElement.blur(); 0")
            before, wrong = ears.js(SONG), []
            for key in KEYS_OF_SONG + (("Space", "Right") if nowhere else ()):
                ears.strike(key)
                time.sleep(.12)
                if not ears.js(is_open):
                    wrong.append(key + " closed it")
                    break
            ears.settle(.5)
            after = ears.js(SONG)
            test("%s, over it %s%s: no key is for the song behind it" % (view, what, ", with the focus nowhere" if nowhere else ""), good and not wrong and before == after, (good, wrong, [(a, b) for a, b in zip(json.loads(before), json.loads(after)) if a != b]))
            if nowhere:
                ears.js("document.activeElement.blur(); 0")
            ears.press("Escape")
            ears.settle(.3)
            test("%s, over it %s%s: one Escape closes it, and does no more" % (view, what, ", with the focus nowhere" if nowhere else ""),
                 not ears.js(is_open) and not ears.js("inSteps()") and ears.js(SONG) == before, (ears.js(is_open), ears.now()))
            if ears.js(is_open):
                ears.js("document.getElementById('skins')?.close(); openShelf(false); 0")
    if view != "Arranger":
        scrolls_not(ears, view, kinds)
    if view == "Tracker":
        scrolls_itself(ears, kinds)
    # A block that is dragged. The mouse is still down when Escape comes, and what it lets go of later moves nothing
    if view != "Arranger":
        return
    x, y = ears.js("(() => { const b = looper().querySelectorAll('.arr-block')[1]; b.scrollIntoView({ block: 'center' }); const r = b.getBoundingClientRect(); return [r.left + 20, r.top + 12]; })()")
    mouse = lambda kind, by: ears.web.call("Input.dispatchMouseEvent", type=kind, x=x + by, y=y, button="left", buttons=0 if kind == "mouseReleased" else 1, clickCount=1)
    order = ears.js("JSON.stringify(doc.order)")
    mouse("mousePressed", 0)
    for by in (10, 60, 200):
        mouse("mouseMoved", by)
    ears.js("document.activeElement.blur(); 0")
    drags = ears.js("ARRANGE.drags()")
    ears.press("Escape")
    now = ears.js("[ARRANGE.drags(), inSteps()]")
    mouse("mouseReleased", 200)
    ears.settle(.6)
    test("Arranger: one Escape ends a drag, with the focus nowhere too, and does no more", drags and now == [False, False] and ears.js("JSON.stringify(doc.order)") == order, (drags, now))


def last_round(ears):
    """Where Escape puts what is in sight, and what is said of a pick, a note in place of another, a mute, the help and Follow."""
    ears.js("DO.view(0, { dataset: { view: 'tracker' } })")
    ears.until("copyNow() && doc")
    ears.settle(.5)
    ears.js("TRACKER.focus()")
    ears.press("Ctrl+Home", "Home")
    at = "Math.round(looper().querySelector('.trk-rows').scrollTop)"
    far = ears.js("(() => { looper().querySelector('.trk-rows').scrollTop = 1500; document.activeElement.blur(); return %s; })()" % at)
    ears.settle(.5)
    now = ears.press("Escape")
    ears.settle(.3)
    test("Tracker: Escape with the focus nowhere goes to the cell, and what is in sight stays", far > 1000 and ears.js(at) == far and now[0] == "gridcell" and "ar 1, beat 1, " in now[1], (far, ears.js(at), now))
    ears.js("looper().querySelector('[data-do=metronome]').focus()")
    ears.press("Escape")
    test("Tracker: and from a control it shows the cell", ears.js(at) < 100 and ears.now()[0] == "gridcell", ears.js(at))

    # An empty cell beside a note. The second column of the drums has a note on beat 2 of bar 5
    ears.press("PageDown", "PageDown", "PageDown", "PageDown", "Ctrl+ArrowRight", "]")
    found = [ears.now()[1]]
    for how in ("full", "short"):
        assist(ears, speech=how)
        ears.press("ArrowDown", "ArrowUp")
        found.append(ears.now()[1])
    assist(ears, speech="normal")
    test("By ear: an empty cell names the note beside it, not in Short", all("empty here, " in f and "D 2 in note" in f for f in found[:2]) and "empty" not in found[2] and " in note" not in found[2], found)

    # The same for a step that a note goes on through, while others begin beside it. Bar 5 of the bass
    ears.press("Ctrl+Home", "Home", "PageDown", "PageDown", "PageDown", "PageDown", "]")
    check("By ear: and a held one, also when asked where", [ears.now()[1]] + says(ears, "`"), [r"Beat 2, held here, C 4 in note 2 and F 5 in note 3", r".* SID, pattern 1\. held here, C 4 in note 2 and F 5 in note 3\. .*"])
    assist(ears, speech="short")
    ears.press("ArrowDown", "ArrowUp")
    test("By ear: in Short it is only held", "held" in ears.now()[1] and "here" not in ears.now()[1], ears.now())
    assist(ears, speech="normal")
    twice = ears.js("(() => { const names = $$('button', looper()).filter((n) => n.checkVisibility() && /^(Mute|Only) /.test(n.getAttribute('aria-label') || '')).map((n) => n.getAttribute('aria-label')); return names.length ? names.filter((n, i) => names.indexOf(n) !== i) : ['none']; })()")
    test("Tracker: no two keys for Mute or Only have the same name", twice == [], twice)

    ears.press("Ctrl+Home", "Home")
    check("By ear: a note in place of another says so", says(ears, "c"), [r"E 4 in place of A 2"])
    ears.press("Ctrl+z")
    ears.settle(1)
    ears.press("Ctrl+Home", "Home")
    says(ears, "F11")
    ears.until("loopAt(0).mute")
    check("By ear: undo of a mute says how it is now", says(ears, "Ctrl+z", wait=1.5), [r"Undone: Mute of SID, now off"])
    check("By ear: and redo", says(ears, "Ctrl+y", wait=1.5), [r"Redone: Mute of SID, now on"])
    ears.press("Ctrl+z")
    ears.until("!loopAt(0).mute")

    # The help of the keys, from a cell and without another setting
    for view, name in (("tracker", "Keys of the rows"), ("looper", "Keys of the computer")):
        ears.js("DO.view(0, { dataset: { view: '%s' } })" % view)
        ears.until("view === '%s' && copyNow()" % view)
        ears.settle(.5)
        ears.js("DO.choose(1)")
        ears.until("trackNow() === 1 && copyNow()")
        ears.js(("TRACKER.focus()" if view == "tracker" else "SHEET.place(true)"))
        where, parts = ears.js("JSON.stringify([trackNow(), cursor])"), []
        for _ in range(7):
            parts += says(ears, "Shift+F1")
        test("%s: Shift and F1 in the steps reads the help of the keys" % view.capitalize(), len(parts) == 7 and parts[0].startswith(name + ". Part 1 of 6, ") and parts[5].startswith("Part 6 of 6, ") and parts[6] == parts[0]
             and ears.js("JSON.stringify([trackNow(), cursor])") == where and ears.now()[0] == "gridcell", ([p[:40] for p in parts], ears.now()))
        ears.js("DO.choose(0)")
        ears.until("trackNow() === 0 && copyNow()")

    # A bar of another loop, and the note after it
    ears.js("moveTo({ row: 1, field: 0 }); SHEET.place(true)")
    ears.settle(.4)
    ears.js("looper().querySelector('.loop-list [data-track=\"1\"] .loop-barkey').focus()")
    check("Looper: a bar of another loop leaves the steps", says(ears, "Enter"), [r"The steps stay at SID, pattern 2"])
    check("Looper: so the next note says all of its place", says(ears, "x"), [r"D 4, bar 1, beat 1\.2, SID, pattern 2"])
    check("Looper: and the one after it does not", says(ears, "x"), [r"D 4( in place of .+)?"])
    for _ in range(2):
        ears.press("Ctrl+z")
        ears.settle(1)
    ears.press("Escape", "Escape")

    # Follow goes off when the cursor goes elsewhere by hand
    for view in ("Looper", "Tracker"):
        ears.js("DO.view(0, { dataset: { view: '%s' } })" % view.lower())
        ears.until("view === '%s' && copyNow()" % view.lower())
        ears.settle(.5)
        if view == "Tracker":
            ears.js("TRACKER.focus(); playFrom(0)")
            ears.until("state.clock.running && songBar()")
        else:
            ears.js("picks.clear(); showLoops()")  # the pattern that is open on the board, which is the one that plays
            ears.until("copyNow()")
            ears.js("command('length', 0, { bars: 8, slot: slotOf(0) }, true)")
            ears.until("copyNow()?.bars === 8")
            ears.js("moveTo({ row: 0, field: 0 }); SHEET.place(true); follow = true; if (!state.clock.running) DO.run()")
            ears.until("state.clock.running")
            ears.settle(.5)
            ears.js("if (headOf(0) < 0) play(0)")
            ears.until("chasing() && !inWindow(7)")
        ears.settle(.8)
        ready = ears.js("[%s, page.first, page.bars, copyNow()?.bars, loopAt(0).state]" % ("follows" if view == "Tracker" else "chasing() && !inWindow(7)"))
        moves = ("End", "End") if view == "Looper" else ("ArrowDown", "ArrowDown")
        first = [w for w in says(ears, moves[0]) if "Follow" in w]
        second = [w for w in says(ears, moves[1]) if "Follow" in w]
        test("%s: Follow that goes off is said once" % view, ready[0] and (first, second) == (["Follow is off"], []), (first, second, ready))
        ears.js("DO.halt()")
        ears.until("!state.clock.running")
        ears.settle(.5)
        if view == "Looper":
            ears.press("Ctrl+z")
            ears.until("copyNow()?.bars !== 8")

    # The copy of a song that waits is opened while the sheet is open: its key goes, and the focus is in the sheet
    ears.js("DO.view(0, { dataset: { view: 'tracker' } })")
    ears.settle(.4)
    ears.js("command('transpose', 0, { by: 1 }, true)")
    ears.until("songNow().unsaved")
    ears.js("shelfAct({ do: 'new', unsaved: 'copy', over: 0 }).then(() => openShelf(true))")
    ears.until("shelfOpen && looper().querySelector('[data-do=recoverOpen]')")
    ears.settle(.6)
    ears.js("looper().querySelector('[data-do=recoverOpen]').focus()")
    ears.press("Enter")
    ears.until("!looper().querySelector('[data-do=recoverOpen]')")
    ears.settle(.8)
    inside = ears.js("[shelfOpen, boxOf('shelf').contains(document.activeElement)]")
    ears.press("Escape")
    test("File sheet: a copy that is opened beside it leaves the focus in the sheet, and Escape closes that", inside == [True, True] and ears.js("[shelfOpen, document.activeElement === fileKey()]") == [False, True], (inside, ears.now()))
    # And with the focus on a control of the page that a mouse has gone to
    ears.js("openShelf(true)")
    ears.settle(.5)
    ears.js("TRACKER.focus()")
    ears.press("Escape")
    test("File sheet: Escape from the steps closes the sheet too", not ears.js("shelfOpen"), ears.now())
    ears.until("copyNow() && doc")
    ears.js("command('transpose', 0, { by: -1 }, true)")  # the copy has kept it
    ears.settle(1)


def check(what, found, wanted):
    """Each one is a text or a pattern."""
    good = len(found) == len(wanted) and all(re.fullmatch(w, f) for f, w in zip(found, wanted))
    test(what, good, (found, wanted))


def by_ear(ears):
    """What somebody can switch on under Assistance, and the keys that go from note to note. In the song of --demo."""
    ears.js("clip = null; DO.view(0, { dataset: { view: 'tracker' } })")
    ears.until("copyNow() && doc")
    names = {n: ears.js("ASSIST.%s.choices[assist('%s')]" % (n, n)) for n in ("speech", "hear", "ear", "words", "tones")}
    test("By ear: all of it is as before until somebody changes it", list(names.values()) == ["Normal", "Off", "Hidden", "Hidden", "Off"]
         and ears.js("document.querySelector('.song-words').hidden && !document.querySelector('[data-do=earNext]')"), names)

    ears.js("TRACKER.focus()")
    ears.press("Ctrl+Home", "Home")
    places(ears, "By ear, Tracker", [("'", r"2\.3, E 3, "), ("'", r"Beat 4, A 3, "), ("'", r"Bar 2, beat 1, A 2, "), (";", r"Bar 1, beat 4, A 3, "), ("]", r"Bar 2, beat 1, "), ("]", r"Beat 2, empty"), ("ArrowDown", r"2\.2, "),
                                     ("[", r"Beat 2, "), ("[", r"Beat 1, "), ("ArrowRight", r"velocity 90"), ("'", r"2\.3, velocity 90"), ("\\", r"Beat 1, velocity 90")])
    check("By ear: at the start of the bar already, that is said", says(ears, "\\"), ["Start of the bar"])
    ears.press("Ctrl+Home", "Home")
    check("By ear: no note before the first, and the cursor stays", says(ears, ";"), ["No note before this"])
    check("By ear: no beat before the first", says(ears, "["), ["This is the first beat"])
    check("By ear: where am I", says(ears, "`"), [r"Block 1 of 8, Intro\. Bar 1 of 52, beat 1\. SID, pattern 2\. A 2, velocity 90\. The band stands still"])
    check("By ear: what is in this bar", says(ears, "Shift+`"), [r"Bar 1, SID, beat 1, A 2\. 2\.3, E 3\. 4, A 3"])
    says(ears, "F11")
    ears.until("loopAt(0).mute")
    check("By ear: a loop that is muted says so", says(ears, "`"), [r"Block 1 of 8, Intro\. Bar 1 of 52, beat 1\. SID, pattern 2, muted\. A 2, velocity 90\. The band stands still"])
    says(ears, "F11")
    ears.until("!loopAt(0).mute")
    where = ears.js("(() => { const h = looper().querySelector('.loop-one [data-show=where]'); return [h.textContent, h.getAttribute('aria-label')]; })()")
    test("By ear: the place is a beat in all that is said, and looks as before", where == ["Bar 1, step 1.1", "Bar 1, beat 1.1"], where)
    check("By ear: a longer note says how long", says(ears, "Ctrl+Shift+ArrowRight"), ["3 steps long"])
    ears.press("Ctrl+z")
    ears.settle(1)
    check("By ear: Delete says what is gone", says(ears, "Delete"), ["A 2 deleted"])
    ears.press("Ctrl+z")
    ears.settle(1)
    test("By ear: how long a note is, in words", ears.js("[10, 120, 240, 350, 480, 700].map((t) => longWords(t * step / 240))") ==
         ["less than half a step long", "half a step long", "1 step long", "1 and a half steps long", "2 steps long", "3 steps long"], ears.js("[10, 120, 240, 350, 480, 700].map(longWords)"))
    ears.press("Ctrl+ArrowRight")
    check("By ear: where nothing plays, that is said", says(ears, "Shift+Backquote"), ["Bar 1, Drums is silent"])
    ears.js("window.head_ = headOf; headOf = (t) => (t === trackNow() ? 0 : head_(t)); 0")
    check("By ear: what plays outside of the song is told apart from that", says(ears, "`"), [r"Block 1 of 8, Intro\. Bar 1 of 52, beat 1\. Drums, silent in this block\. Outside of the song its loop (plays|runs unheard), bar 1"])
    ears.js("headOf = head_; 0")
    test("By ear: the next note is behind the blocks where it is silent", ears.press("'")[1].startswith("Block 2, Verse, bar 5, beat 1, "), ears.now())
    check("By ear: a note through all of the bar is said once", says(ears, "Shift+`"), [r"Bar 5, Drums, F sharp 2, every step\. Beat 1, C 2\. 2, D 2\. 2\.3, C 2\. 3, C 2\. 4, D 2\. 4\.3, C 2"])
    ears.press("'", "'")
    before = ears.js("copyNow().events.length")
    ears.press("'", ";", "[", "]", "\\", "`", "Shift+`")
    test("By ear: none of these keys writes", ears.js("copyNow().events.length") == before)
    # A note off its step, once. The words for a mouse are not on the cell, or they are read as well
    ears.press("PageDown", "\\", "'", "'")
    late = json.loads(ears.cell()[1])
    test("By ear: how late a note is, is said once", "tick" in ears.now()[1] and "tick" not in json.dumps(late[2:]), late)
    ears.press("Shift+ArrowDown", "Shift+ArrowDown", "Escape")
    test("By ear: after Escape the cell says where it is and not how much was selected", re.match(r"Bar 6, beat ", ears.now()[1]), ears.now())

    # A paste into the repeat of a loop of one bar goes to where it plays first
    ears.press("Ctrl+Home", "Home", "Ctrl+ArrowRight", "'", "Ctrl+c", "PageDown", "ArrowDown")
    check("By ear: a paste into a repeat says where it went", says(ears, "Ctrl+v"), [r"Pasted 1 note at bar 5, beat 1\.2, and in its repeats"])
    check("By ear: a note typed into a repeat too", says(ears, "c"), [r"E 4 in place of C 2, at bar 5 and in its repeats"])
    ears.press("Ctrl+z")
    ears.settle(1)
    ears.press("Ctrl+z")
    ears.settle(1)
    ears.press("ArrowUp")
    says(ears, "Ctrl+v")
    ears.until("inLine && copyNow()?.changed >= 0")
    ears.settle(.5)
    check("By ear: undo calls it a paste", says(ears, "Ctrl+z", wait=1.2), [r"Undone: paste of 1 note, Drums, bar 6"])
    check("By ear: and redo too", says(ears, "Ctrl+y", wait=1.2), [r"Redone: paste of 1 note, Drums, bar 6"])
    ears.press("Ctrl+z")
    ears.settle(1)
    # What was changed in a pattern that the Looper does not show. The page can not see what undo did there, and does not wait for it
    steps = ears.js("state.loops.past.undos")
    ears.js("setView('looper'); command('transpose', 0, { by: 1, slot: 1 }, true)")
    ears.settle(1.2)
    more = ears.js("state.loops.past.undos") - steps
    late = ears.js("(async () => { const real = say, from = performance.now(); let at = 0; say = (w, b) => { if (/^Undone/.test(w)) at = performance.now() - from; real(w, b); };"
                   " DO.undo(); await until(() => at, 3000); say = real; return at; })()")
    test("By ear: an undo that the page can not see is said soon", more == 1 and 0 < late < 1000, (more, late))
    ears.js("setView('tracker'); TRACKER.focus()")
    ears.until("copyNow()")

    for how, first, then, bar in (("short", r"SID, A 2|Bar 1, 1, A 2", r"2\.3, E 3", r"Bar 1, SID, beat 1, A 2\. 2\.3, E 3\. 4, A 3"),
                                  ("full", r"(Block 1, Intro, b|B)ar 1, beat 1, (SID, )?A 2, velocity 90, 3 steps long", r"2\.3, E 3, velocity 90, 3 steps long",
                                   r"Bar 1, SID, beat 1, A 2 velocity 90\. 2\.3, E 3 velocity 90\. 4, A 3 velocity 90")):
        assist(ears, speech=how)
        there = [ears.press("Ctrl+Home", "Home", "PageDown", "PageUp")[1], ears.press("'")[1]]
        check("Speech, %s: what a cell says" % how, there, [first, then])
        check("Speech, %s: what is in this bar" % how, says(ears, "Shift+`"), [bar])
        ears.press("ArrowDown", "ArrowDown", "ArrowDown")
        test("Speech, %s: an empty step" % how, re.fullmatch(r"3\.2(, (held|empty))?", ears.now()[1]), ears.now())
    assist(ears, speech="normal")

    # Hear the note
    played = "fetch('/__played').then((r) => r.json())"
    ears.press("Ctrl+Home", "Home")
    ears.js(played)
    ears.press("'", "'")
    ears.settle(.6)
    test("Hear the note: off, nothing is played", ears.js(played) == [])
    assist(ears, hear="on")
    ears.press("'")
    notes, limit = [], time.time() + 10
    while len(notes) < 2 and time.time() < limit:  # each is told once, and the end of it comes when it comes
        notes += [n[1:] for n in ears.js(played)]
        ears.settle(.1)
    test("Hear the note: it is played on its instrument and ends by itself", [n[:3] for n in notes] == [[1, 0x90, 45], [1, 0x80, 45]], notes)
    ears.press("ArrowDown")
    ears.settle(.4)
    test("Hear the note: an empty step is silent", ears.js(played) == [])
    ears.press("Home")
    ears.settle(.6)
    ears.js(played)
    count_ = ears.js("state.loops.past.undos + '/' + state.loops.song.unsaved")
    ears.press("Shift+Space")
    ears.until("songAt() >= 0")
    ears.js("window.asked_ = 0; window.fetch_ = window.fetch_ || fetch; fetch = (u, o) => { if (/\"do\":\"hear\"/.test(o?.body)) asked_++; return fetch_(u, o); }; 0")
    ears.press("'", "'")
    ears.settle(.5)
    test("Hear the note: while the band runs the page asks for none", ears.js("asked_") == 0)
    ears.press("Space")
    ears.until("!state.clock.running")
    ears.press("'")
    ears.settle(.5)
    test("Hear the note: and when it stands still it does", ears.js("asked_") == 1, ears.js("asked_"))
    ears.js("DO.songStop()")
    ears.settle(.5)
    for turn in ("the first time", "the next time"):
        ears.js("DO.run()")
        ears.until("state.clock.running")
        ears.settle(.5)
        check("Hear the note: that the band runs is said once, " + turn, says(ears, "'", ";", "'", wait=1), ["The note is not played while the band runs"])
        ears.js("DO.halt()")
        ears.until("!state.clock.running")
        ears.settle(1.2)
    # A key would end a tune that plays, is being loaded, waits for its place or is paused
    at_once = "(async () => { quietTold = false; asked_ = 0; const u = unitAt(trackNow() + 1), was = u.tune; u.tune = { ...was, phase: '%s' }; const now = hearNow(); u.tune = was; await now; return asked_; })()"
    for phase, asks in (("none", 1), ("playing", 0), ("loading", 0), ("waiting", 0), ("paused", 0)):
        start = len(ears.said)
        n = ears.js(at_once % phase)
        ears.settle(.4)
        told = ears.heard_since(start)
        test("Hear the note, with a tune: " + phase, n == asks and told == ([] if asks else ["The note is not played while a tune is on there"]), (n, told))
    test("Hear the note: it is no step of undo and no change of the song", ears.js("state.loops.past.undos + '/' + state.loops.song.unsaved") == count_)
    ears.js("fetch = fetch_; 0")
    assist(ears, hear="off")

    # Enter while the song plays, in the first block: the instrument stops at the bar, and the song has it again in block 2
    ears.press("Ctrl+Home", "Home", "Shift+Space")
    ears.until("songAt() >= 0 && loopAt(0).state === 'playing'")
    check("Enter in a song: it says when it stops and when the song brings it back", says(ears, "Enter", wait=.3), [r"SID stops at the next bar\. The song brings it back at bar 5"])
    ears.until("loopAt(0).state === 'waiting'", 6)
    ears.settle(.4)
    ears.js("stopped = { track: -1, when: 0 }")
    check("Enter in a song: pressed again it says that it is silent", says(ears, "Enter", wait=.3), [r"SID is silent\. The song brings it back at bar 5"])
    test("Enter in a song: and the song does", ears.until("songAt() >= 4 && loopAt(0).state === 'playing'", 14))
    # At its end a song is for a moment at a bar that it does not have
    ears.js("window.at_ = songAt; songAt = () => totalBars(); 0")
    test("By ear: no bar behind the last one is said", says(ears, "`")[0].endswith("The song plays, bar 52"), ears.heard_since(0)[-1])
    ears.js("songAt = at_; 0")
    found = says(ears, "Space")
    check("Space: it says in which bar it stopped", found, [r"Stopped at bar [5-7]"])
    check("Space: and from where it plays again", says(ears, "Space", wait=1), ["Plays from bar 1"])
    ears.js("songAt = () => totalBars(); 0")
    check("Space: it never stops behind the last bar", says(ears, "Space"), ["Stopped at bar 52"])
    ears.js("songAt = at_; 0")
    ears.until("!state.clock.running")
    ears.js("DO.songStop()")
    ears.settle(.5)
    ears.js("DO.run()")
    ears.until("state.clock.running")
    check("Space: without a song there is no bar to say", says(ears, "Space"), ["Stopped"])

    # The song in words
    assist(ears, words="on", ear="on")
    lines = ears.js("[...document.querySelectorAll('.song-words [role=option]')].map((n) => n.textContent)")
    test("The song in words: a line for each block, who comes in and who stops", len(lines) == ears.js("doc.order.length") and "Drums comes in with pattern 1" in lines[1] and "Synth stops" in lines[1] and "ends there" in lines[-1], lines)
    test("The song in words: and who goes on", lines[2].endswith("Drums and Piano go on") and lines[5].endswith("SID goes on"), lines)
    for how, wanted in (("short", "Block 8, Outro. Piano out. 3 others change"), ("full", "SID goes on with pattern 3")):
        assist(ears, speech=how)
        line = ears.js("[...document.querySelectorAll('.song-words [role=option]')].map((n) => n.textContent)")[7 if how == "short" else 5]
        test("The song in words, %s" % how, line.endswith(wanted), line)
    assist(ears, speech="normal")
    ears.js("TRACKER.focus()")
    ears.press("ArrowRight")
    one_stop(ears, ".song-words", "The song in words")
    cut = ears.js("[...document.querySelectorAll('.trk-side section')].filter((n) => n.getClientRects().length).map((n) => n.scrollHeight - n.clientHeight)")
    test("The song in words: the order beside the rows keeps its keys", cut and max(cut) <= 0, cut)
    ears.js("document.querySelector('.song-words [tabindex=\"0\"]').focus()")
    before = ears.js("copyNow()?.events.length")
    ears.press("Home", "c", "'", "Delete")
    test("The song in words: no key writes there", ears.js("copyNow()?.events.length") == before and ears.now()[1].startswith("Block 1, "), ears.now())
    test("The song in words: the arrows go from block to block", ears.press("ArrowDown")[1].startswith("Block 2, Verse, bars 5 to 12. "), ears.now())
    test("The song in words: Enter goes to the block", re.match(r"Bar 5, beat 1, ", ears.press("Enter")[1]) and ears.now()[0] == "gridcell", ears.now())
    test("The song in words: and there to the notes, where letters are notes", ears.js("cursor.field") == 0 and "velocity 1" in ears.now()[1], (ears.js("cursor.field"), ears.now()))
    ears.js("DO.view(0, { dataset: { view: 'arranger' } })")
    ears.until("view === 'arranger' && copyNow()")
    ears.settle(.4)
    test("The song in words: on the Arranger too, and not on the Looper", ears.js("!document.querySelector('.song-words').hidden") and not ears.js("(setView('looper'), !document.querySelector('.song-words').hidden)"))
    ears.js("moveTo({ row: 0, field: 0 }); document.querySelector('[data-do=earNext]').focus()")
    start = len(ears.said)
    role, name, _ = ears.press("Enter")
    ears.settle(.5)
    test("By ear: the keys on the page do the same, keep the focus and say the cell", (role, name) == ("button", "Next note") and re.match(r"Bar 1, beat [\d.]+, .*velocity", " ".join(ears.heard_since(start))), (role, name, ears.heard_since(start)))
    assist(ears, words="off", ear="off")

    # Two keys with one name can not be told apart in the list of buttons of a screen reader
    for view in ("arranger", "tracker"):
        ears.js("DO.view(0, { dataset: { view: '%s' } })" % view)
        ears.settle(.5)
        names = ears.js("[...looper().querySelectorAll('button')].filter((b) => b.getClientRects().length).map((b) => b.getAttribute('aria-label') || b.textContent).filter((w) => /^(Copy|Delete|Paste)/.test(w))")
        test("%s: each Copy and Delete says of what" % view.capitalize(), names and len(names) == len(set(names)) and not {"Copy", "Delete", "Paste"} & set(names), names)

    # The help of the keys, one part after the other
    ears.js("document.querySelector('.info[data-help=trk_keys]').focus()")
    parts = []
    for _ in range(8):
        ears.press("Enter")
        parts.append(ears.js("document.getElementById('help-said').textContent"))
        if not parts[-1]:
            break
    test("The help of the keys comes in parts, and then it closes", len(parts) == 7 and not parts[-1] and all(p.startswith("Part %d of 6, " % (i + 1)) and len(p.split()) < 110 for i, p in enumerate(parts[:-1])), [(len(p.split()), p[:60]) for p in parts])

    # And with Shift and F1 from a control beside it, where the next help is another one
    assist(ears, tabs="on")
    ears.js("hideHelp(); document.querySelector('.loop-one [data-do=octaveUp]').focus()")
    parts = []
    for _ in range(12):
        ears.press("Shift+F1")
        parts.append(ears.js("document.getElementById('help-said').textContent"))
        if not parts[-1]:
            break
    test("Shift and F1: each help begins with its name", len(parts) > 7 and parts[0].startswith("Keys of the rows. Part 1 of 6, ") and parts[5].startswith("Part 6 of 6, ") and any(p.startswith("Edit step. How many") for p in parts[6:]), [p[:40] for p in parts])
    ears.js("hideHelp()")
    assist(ears, tabs="off")
    # The names that the texts under Assistance use are those of the page
    found = ears.js("[ASSIST.ear.help, HELP.loop_keys[0], HELP.trk_keys[0], ASSIST.steps.choices.anywhere]")
    test("Assistance: the texts name the helps and the views as the page does", found[1] in found[0] and found[2] in found[0] and all(v in found[3] for v in ("Looper", "Arranger", "Tracker")), found)

    # What somebody asks for during a take is said at once, and what the take has become at its end
    ears.js("DO.view(0, { dataset: { view: 'looper' } })")
    ears.settle(.4)
    ears.js("SHEET.place(true)")
    start = len(ears.said)
    ears.js("DO.record(0)")
    ears.until("loopAt(0).state === 'recording' || loopAt(0).state === 'over'", 15)
    ears.settle(1.2)
    found = [says(ears, "`", wait=.3), says(ears, "Shift+`", wait=.3)]
    during = ears.js("isOn.record(loopAt(0)) && state.clock.running")
    test("In a take: where am I and what is in the bar are said at once", during and [len(f) for f in found] == [1, 1] and re.search(r"It records, bar \d", found[0][0]) and found[1][0].startswith("Bar "), (during, found))
    ears.js("DO.record(0)")
    ears.until("!['armed', 'recording', 'over'].includes(loopAt(0).state)")
    ears.settle(1.5)
    test("In a take: and not once more at its end", re.fullmatch(r"(Nothing recorded|Recorded)[^.]* on SID", ears.heard_since(start)[-1]), ears.heard_since(start))
    ears.js("DO.halt()")
    ears.until("!state.clock.running")
    ears.settle(.5)
    ears.js("DO.view(0, { dataset: { view: 'tracker' } })")

    # Tones, for a take after a lead-in
    for on in ("off", "on"):
        assist(ears, tones=on)
        ears.js("CLICK.log.length = 0; CLICK.log.length")
        ears.js("record(0, { lead: true })")
        ears.until("loopAt(0).state === 'recording' || loopAt(0).state === 'over'", 15)
        ears.settle(1)
        ears.js("DO.record(0)")
        ears.until("!['armed', 'recording', 'over'].includes(loopAt(0).state)")
        ears.settle(.5)
        kinds = [k for k in ears.js("CLICK.log.map((c) => c.kind)") if k > 2]
        test("Tones for a take: " + on, kinds == ([3, 4] if on == "on" else []), ears.js("CLICK.log"))
        ears.js("DO.halt()")
        ears.until("!state.clock.running")
        ears.settle(.5)
    assist(ears, tones="off")

    another_song(ears)

    # Another song without an order, with the cursor in pattern 2: the pattern that is open on the board is shown
    ears.js("DO.view(0, { dataset: { view: 'tracker' } })")
    ears.until("copyNow()")
    ears.js("TRACKER.focus()")
    ears.press("Ctrl+Home", "Home")
    was = ears.js("[TRACKER.at().slot, openSlot(0)]")
    ears.js("shelfAct({ do: 'new', unsaved: 'lose' })")
    good = ears.until("doc && !doc.order.length && !TRACKER.inSong()")
    ears.settle(.6)
    now = ears.js("[TRACKER.at().slot, slotOf(TRACKER.track()), openSlot(TRACKER.track())]")
    test("Tracker: a song without an order shows the pattern that is open on the board", good and was[0] != was[1] and len(set(now)) == 1, (was, now))


def another_song(ears):
    """Another song begins at its first step, in the first column of notes, wherever the cursor was in the one before."""
    ears.js("shelfAct({ do: 'saveAs', name: 'By ear' })")
    ears.until("songNow().name === 'By ear' && !songNow().unsaved")
    for view in ("Tracker", "Looper"):
        ears.js("DO.view(0, { dataset: { view: '%s' } })" % view.lower())
        ears.until("view === '%s' && copyNow()" % view.lower())
        ears.settle(.5)
        for what, song in (("Open", "{ do: 'open', name: 'By ear' }"), ("New", "{ do: 'new', unsaved: 'lose' }")):
            if view == "Tracker":
                ears.js("TRACKER.focus()")
                ears.press("PageDown", "PageDown", "PageDown", "PageDown", "PageDown", "Home", "ArrowRight", "ArrowRight", "ArrowRight", "ArrowRight", "ArrowDown")
            else:
                ears.js("moveTo({ row: 1, field: 4 }); SHEET.place(true)")
            was, start = ears.js("[cursor.row > 0, cursor.field]"), len(ears.said)
            ears.js("shelfAct(%s)" % song)
            ears.settle(1.2)
            ears.until("copyNow()")
            ears.settle(.6)
            now = ears.js("[cursor.row, cursor.field, page.first].concat(view === 'tracker' ? [TRACKER.at().row, looper().querySelector('.trk-rows').scrollTop] : [])")
            cell, news = ears.now(), [w for w in ears.heard_since(start) if "gone" in w]
            test("%s: %s puts the cursor on the first step, in the first column of notes" % (view, what), was == [True, 4] and not any(now) and not news and "ar 1, beat 1, " in cell[1] and ", note " not in cell[1], (was, now, cell, news))
        ears.js("shelfAct({ do: 'open', name: 'By ear', unsaved: 'lose' })")
        ears.until("songNow().name === 'By ear' && doc?.order.length")
        ears.settle(1)


# What must not come along into another song, and what must stay with the same one
PLACE = "[cursor.row, cursor.field, page.first, trackNow(), slotOf(trackNow()), entry, cell.scene, view === 'tracker' ? TRACKER.at().row : 0, view === 'tracker' ? Math.round(looper().querySelector('.trk-rows').scrollTop) : 0]"
CUT = "window.connects = connect; connect = () => {}; socket.close()"


def asker(ears):
    """As another page does it."""
    from_ = ears.js("location.origin").replace("localhost", "127.0.0.1")  # looking the name up takes Windows 2 s each time

    def ask(path, body=None):
        data = None if body is None else json.dumps(body).encode()
        return json.loads(urllib.request.urlopen(urllib.request.Request(from_ + path, data, {"X-QuantumSID": "1", "Content-Type": "application/json"}), timeout=10).read().decode() or "{}")
    return ask


def comes_back(ears, read=True):
    ears.js("connect = window.connects; connect()")
    ears.until("!!socket && socket === linked", 10)
    if read:
        ears.until("copyNow() && doc && !songOld")
        ears.settle(1)


def without_a_connection(ears):
    """Another page opens a song while this one has no connection: as with one, nothing of before goes on in it. With the same song nothing jumps."""
    ask = asker(ears)

    def back():
        comes_back(ears)

    def start(view, song=True):
        ears.js("DO.view(0, { dataset: { view: '%s' } })" % view.lower())
        if song:
            ears.js("shelfAct({ do: 'open', name: 'By ear', unsaved: 'lose' })")
        ears.until("songNow().name === 'By ear' && !songNow().unsaved && copyNow() && doc?.order.length && !songOld")
        ears.settle(1)
        ears.js("clip = null")
        if view == "Tracker":
            ears.js("TRACKER.focus()")
            ears.press("PageDown", "PageDown", "PageDown", "PageDown", "PageDown", "Home", "ArrowRight", "ArrowRight", "ArrowRight", "ArrowRight", "ArrowDown", "Shift+ArrowDown", "Shift+ArrowDown")
        else:
            ears.js("moveTo({ row: 1, field: 4 }); SHEET.place(true)")
            ears.press("Shift+ArrowDown", "Shift+ArrowDown")
        if view == "Arranger":
            ears.js("entry = cell.scene = 1; showLoops()")
        ears.js("copySelected(); clip = clip || { ticks: 24, left: 0, right: 0, values: false, events: [] }")

    notes = "copyNow().events.filter(isNote).length"
    for what in ("{ do: 'saveAs', name: 'By ear' }", "{ do: 'open', name: 'By ear', unsaved: 'lose' }"):  # by_ear() may have saved it before
        ears.js("shelfAct(%s)" % what)
        ears.settle(1.5)
    ears.until("songNow().name === 'By ear' && !songNow().unsaved")
    ears.js("shelfAct({ do: 'saveAs', name: 'The other' })")
    ears.until("songNow().name === 'The other' && !songNow().unsaved")
    for view in ("Looper", "Arranger", "Tracker"):
        start(view)
        was = ears.js("[!!selection(), cursor.row > 0, cursor.field]")
        ears.js(CUT)
        ears.settle(.3)
        ask("/api/songs", {"do": "open", "name": "The other", "unsaved": "lose"})
        back()
        now, there = ears.js("[songNow().name, cursor.row, cursor.field, page.first, selection(), anchor]"), ears.js(notes)
        test("%s: a song that was opened without a connection begins at its first step, and nothing is selected" % view, was == [True, True, 4] and now == ["The other", 0, 0, 0, None, None], (was, now))
        ears.js("view === 'tracker' ? TRACKER.focus() : SHEET.place(true)")
        ears.press("Delete")
        ears.settle(.4)
        left = ears.js(notes)
        test("%s: and Delete is for that step alone" % view, there - 1 <= left <= there and there > 3, (there, left))
        test("%s: what was copied is still there" % view, ears.js("!!clip"))
        # The same song goes on: a loss, a restart of the board, and one after which the instruments are late
        for what in ("loss", "restart", "late restart"):
            start(view)
            ears.settle(.5)
            place, picked, cell = ears.js(PLACE), ears.js("selection()"), ears.cell()[0]
            if what == "loss":
                ears.js(CUT)
                ears.settle(.3)
            else:
                ears.js(CUT.replace("; socket.close()", ""))
                ask("/__restart" + ("?late" if "late" in what else ""))
                ears.until("!socket")
            back()
            if "late" in what:
                mid = ears.js(PLACE)
                ask("/__back")
                ears.until("songNow().name === 'By ear' && !songOld")
                ears.settle(1)
                test("%s: a restart after which the name of the song comes late: the cursor is where it was, but nothing is selected" % view, (view != "Looper" or place == mid) and place == ears.js(PLACE) and ears.js("songNow().name === 'By ear' && selection() === null") and (ears.now()[0] == "gridcell" if view == "Tracker" else ears.cell()[0] == cell), (place, mid, ears.js(PLACE), ears.js("selection()"), ears.now()))
            else:
                test("%s: after a %s with the same song nothing jumps, and the selection stays" % (view, what), place == ears.js(PLACE) and picked is not None and picked == ears.js("selection()") and ears.cell()[0] == cell, (place, ears.js(PLACE), picked, ears.js("selection()"), ears.now()))
    # A pattern that is picked and not open: it is still the one that is shown, or Delete would be for the open one
    start("Looper")
    ears.js("picks.set(trackNow(), (slotOf(trackNow()) + 1) % SLOTS); showLoops()")
    ears.settle(.6)
    slot = ears.js("slotOf(trackNow())")
    ears.js(CUT)
    ears.settle(.3)
    back()
    test("Looper: a pattern that is only shown is still shown after a loss", slot == ears.js("slotOf(trackNow())") and slot != ears.js("openSlot(trackNow())"), slot)
    # Half typed, and half dragged
    for kind, code in (("a block", "parts => document.querySelector('.trk-order [tabindex=\"0\"]:not(button)').focus()"), ("a scene", "parts => document.querySelector('.trk-grid [tabindex=\"0\"]').focus()")):
        start("Tracker")
        ears.js("document.querySelector('.trk-tabs [data-tab=%s]').click()" % ("order" if kind == "a block" else "scenes"))  # one of the two where there is no room
        ears.settle(.3)
        ears.js("(%s)(0)" % code)
        said = len(ears.said)
        if kind == "a block":
            ears.press("ArrowRight")  # to its bars, of which there can be more than 9. A number of a scene may be taken at once
        read = "(async () => { const s = await (await fetch('/api/song')).json(); return JSON.stringify([s.scenes, s.order]); })()"
        before = ears.js(read)  # both songs are the same
        ears.js("window.slower = setTimeout; window.setTimeout = (f, ms, ...a) => slower(f, ms > 500 && ms < 2000 ? ms * 20 : ms, ...a)")  # or it counts as typed before the song is there
        ears.press("1")
        ears.js(CUT + "; window.setTimeout = slower")
        ask("/api/songs", {"do": "open", "name": "The other", "unsaved": "lose"})
        back()
        ears.settle(3)
        after = ears.js(read)
        test("Tracker: a number half typed for %s is not for the song that was opened meanwhile, and that alone is said" % kind, before == after and any("the number was not set" in w for w in ears.heard_since(said)) and not any("another page" in w for w in ears.heard_since(said)), (before == after, ears.heard_since(said)))
    start("Arranger")
    ears.js("""(() => { const n = document.querySelector('.arr-chip'), r = n.getBoundingClientRect(), at = (type, x, y, on) => on.dispatchEvent(new PointerEvent(type, { bubbles: true, cancelable: true, pointerId: 1, pointerType: 'mouse', clientX: x, clientY: y, buttons: 1 }));
      at('pointerdown', r.x + 4, r.y + 4, n); at('pointermove', r.x + 40, r.y + 40, window); })()""")
    was = ears.js("ARRANGE.drags()")
    ears.js(CUT)
    ask("/api/songs", {"do": "open", "name": "The other", "unsaved": "lose"})
    back()
    test("Arranger: a drag from the song before ends", was and ears.js("!ARRANGE.drags() && !document.querySelector('.loop-ghost')"), was)
    ears.js("dispatchEvent(new PointerEvent('pointerup', { bubbles: true, pointerId: 1, pointerType: 'mouse' }))")  # the song is not read as long as something is pressed
    test("Arranger: and the song is read once the button is up", ears.until("!songOld && !pressed"))
    name = "document.querySelector('.arr-scenes [data-do=\"arrName\"]')"
    start("Arranger")
    ears.js("%s.focus()" % name)
    ears.web.call("Input.insertText", text="Half")
    typed = ears.js("%s.value.includes('Half')" % name)
    ears.js(CUT)
    ask("/api/songs", {"do": "open", "name": "The other", "unsaved": "lose"})
    before = ears.js("doc.scenes.map((s) => s.name).join()")
    back()
    ears.js("document.activeElement.blur()")
    ears.settle(.8)
    test("Arranger: a name half typed is not for it either", typed and before == ears.js("doc.scenes.map((s) => s.name).join()"), (typed, before, ears.js("doc.scenes.map((s) => s.name).join()")))


def help_and_guide(ears):
    """A help that was kept open goes when a guide starts. Else the first Escape was for the help, without a word, and the guide still held the arrows."""
    ears.js("DO.view(0, { dataset: { view: 'looper' } }); SHEET.place(true)")
    for what, code in (("a help", "[...document.querySelectorAll('#loops-screen .info')].find((n) => n.getClientRects().length)"),
                       ("the guide", "[...document.querySelectorAll('#loops-screen button')].find((n) => n.getAttribute('aria-label') === 'Guide: The chosen loop')")):
        ears.js("(%s).focus()" % code)
        at = ears.press("Enter")
        if what == "a help":
            kept = ears.js("!!helpOpen && helpKept")
    test("Looper: a guide starts with no help over the page", kept and at[:2] == ("heading", "The chosen loop") and ears.js("!helpOpen"), (kept, at))
    at = ears.press("Escape")
    test("Looper: and the first Escape ends it", at[:2] == ("button", "Guide: The chosen loop") and ears.js("!document.body.dataset.guide"), at)


# Holds the answer about the song, as a slow board does, until window.held is false
HOLD = "window.held = true; window.fetches ??= fetch; fetch = async (path, ...more) => { while (window.held && path === '/api/song') await new Promise((f) => setTimeout(f, 50)); return fetches(path, ...more); }"
# All notes of the first instruments, as the board has them
CHANGED = "(async () => { let all = ''; for (let t = 0; t < 4; t++) for (let s = 0; s < SLOTS; s++) all += await (await fetch('/api/loop?track=' + t + '&slot=' + s)).text(); return all; })()"
# Holds the answer to what opens a song, which is done by then, until window.late is false
LATE = "window.late = true; window.answers ??= fetch; fetch = async (path, ...more) => { const got = await answers(path, ...more); while (window.late && path === '/api/songs' && more[0]?.method) await new Promise((f) => setTimeout(f, 50)); return got; }"
# Does one after the other what changes a song, and lists what has changed the one on the board
TRIES = """(async () => {
  const wait = (ms) => new Promise((f) => setTimeout(f, ms)), s = slotOf(0), now = async () => [await %s, JSON.stringify((({ scenes, order, repeat }) => [scenes, order, repeat])(await (await fetch('/api/song')).json())),
    state.loops.tracks.slice(0, 4).map((l) => [l.slot, isOn.record(l), l.voices])].join();
  const what = { 'Delete of a block': () => editSong('deleteEntry', { entry: 0 }), 'a cell': () => editSong('setCell', { scene: 0, track: 0, play: 5 }), 'a new scene': () => editSong('addScene', {}),
    Repeat: () => editSong('repeatSong', { on: !doc.repeat }), 'the bars': () => barsCommand('sizeBars', { track: 0, slot: s, from: 0, count: 1 }, { was: 1, bars: 2, period: 1 }),
    Undo: () => backOrForth('undo'), Redo: () => backOrForth('redo'), 'another pattern': () => command('openPattern', 0, { slot: s + 3, was: s }),
    voices: () => command('sound', 0, { voices: loopAt(0).voices === 1 ? 2 : 1, early: 0 }), Record: () => toggle('record', 0) };
  const out = [strange > performance.now() ? 'held' : 'not held'];
  let was = await now();
  for (const name in what) {
    what[name]();
    await inLine;
    await wait(200);
    const is = await now();
    if (is !== was) out.push(name);
    was = is;
  }
  return out;
})()""" % CHANGED
OF_SONG = re.compile("another page|opened meanwhile|restarted|open again|within 30 seconds|Opened|not set")


def by_somebody_else(ears):
    """Another page opens a song, or the board restarts: it is told once, no note goes into a pattern that does not play there, and the cursor is where one expects it."""
    ask = asker(ears)
    song = lambda name: ask("/api/songs", {"do": "open", "name": name, "unsaved": "lose"} if name else {"do": "new", "unsaved": "lose"})  # noqa: E731
    news = lambda start: [w for w in ears.heard_since(start) if OF_SONG.search(w)]  # noqa: E731
    lost = lambda start: [w for w in ears.heard_since(start) if "was not made" in w]  # noqa: E731
    toasts = "document.querySelector('#toast.show')?.textContent"

    def open_(view, name="By ear"):
        ears.js("location.hash = '#loops'; DO.view(0, { dataset: { view: '%s' } })" % view.lower())
        ears.js("shelfAct({ do: 'open', name: '%s', unsaved: 'lose' })" % name)
        if not ears.until("songNow().name === '%s' && !songNow().unsaved && copyNow() && !opening && (view === 'looper' || (doc?.order.length && !songOld))" % name):  # the Looper reads no song
            raise RuntimeError("%s is not open in the %s" % (name, view))
        ears.settle(3.5)
        if view == "Tracker":
            ears.js("TRACKER.focus()")
            ears.press("Home")

    def no_copies():
        for c in ears.js("songNow().copies || []"):
            ask("/api/songs", {"do": "forget", "copy": c["id"]})
        ears.until("!songNow().copies?.length")

    def two_copies():
        no_copies()
        for key in (64, 65):
            ears.js("moveTo({ row: 0, field: 0 }); putNote(%d)" % key)
            ears.until("songNow().unsaved")
            ears.js("shelfAct({ do: 'open', name: 'By ear', unsaved: 'copy' })")
            ears.until("!songNow().unsaved && !opening && copyNow() && songNow().copies.length === %d" % (key - 63))
        ears.settle(3.5)

    def restart(how="", number=0):
        ears.js(CUT.replace("; socket.close()", ""))
        if number:
            ask("/__number?%d" % number)
        ask("/__restart" + how)
        ears.until("!socket")

    # What is told of a song that is opened elsewhere
    for view in ("Looper", "Arranger", "Tracker"):
        open_(view)
        start = len(ears.said)
        song("The other")
        ears.settle(1.5)
        seen = ears.js(toasts)
        ears.settle(3)
        test("%s: a song that another page opened is said once, and shown" % view, news(start) == ["The other was opened on another page"] and seen == "The other was opened on another page", (news(start), seen))
    start = len(ears.said)
    song("")
    ears.settle(2)
    test("a new one too", news(start) == ["A new song was opened on another page"], news(start))
    for screen in ("live", "settings"):
        ears.js("location.hash = '#%s'" % screen)
        ears.settle(.5)
        start = len(ears.said)
        song("By ear" if screen == "live" else "The other")
        ears.settle(3.5)  # there are 3 s between two
        test("and on the screen %s" % screen, len(news(start)) == 1 and news(start)[0].endswith("was opened on another page"), news(start))
    open_("Looper", "The other")
    for what, body, words in (("Open", "{ do: 'open', name: 'By ear', unsaved: 'lose' }, 'Opened '", ["Opened By ear"]), ("New", "{ do: 'new', unsaved: 'lose' }, 'A new song'", [])):
        start = len(ears.said)
        ears.js("shelfAct(%s)" % body)
        ears.settle(4.5)
        test("one's own %s is not told as another page's" % what, news(start) == words, news(start))
    open_("Looper")
    start = len(ears.said)
    ears.js(CUT)
    song("The other")
    ears.settle(9)  # the error that says so stands before such news too
    comes_back(ears)
    ears.settle(4)
    said = [(t, w) for t, how, w in ears.said[start:] if w == "Connected again" or OF_SONG.search(w)]
    test("after a loss it comes after Connected again, and leaves that a second", [w for _, w in said] == ["Connected again", "The other was opened on another page"] and said[1][0] - said[0][0] > .9, said)

    # A restart, with what is open now first and the copy after it
    open_("Tracker")
    no_copies()
    start = len(ears.said)
    restart()
    comes_back(ears)
    ears.settle(3)
    test("a restart is told, with the song that is open", news(start) == ["The board has restarted. By ear is open"], ears.heard_since(start))
    start = len(ears.said)
    restart("?late")
    comes_back(ears)
    ears.settle(3)
    ask("/__back")
    ears.settle(4)
    test("a name that comes late is told then", news(start) == ["The board has restarted. Untitled is open", "By ear is open again"], ears.heard_since(start))
    open_("Looper")
    no_copies()
    open_("Looper", "The other")
    for key in (60, 61):  # one copy from a change of song, and one from the restart
        ears.js("moveTo({ row: 0, field: 0 }); putNote(%d)" % key)
        ears.until("songNow().unsaved")
        if key == 60:
            ears.js("shelfAct({ do: 'open', name: 'By ear', unsaved: 'copy' })")
            ears.until("!songNow().unsaved && !opening && copyNow()")
            ears.settle(3.5)
    start = len(ears.said)
    restart()
    comes_back(ears, False)
    ears.until("copyNow()")
    ears.settle(1)  # of two results at the same moment the later one is said, see say()
    ears.js("moveTo({ row: 0, field: 0 }); putNote(62)")  # so there is something for the next copy
    ears.settle(5)
    said = news(start)
    test("the copy that will go is told after it, with what to do first", said == ["The board has restarted. Untitled is open, and a copy of By ear is under File", "To keep the older copy, of The other, open it within 30 seconds or save the open song. The next copy takes its place"], said)

    # Unsaved work and a restart: where it is, if there is a copy of it
    for how, name, before, words in (("", "By ear", False, ", and a copy of By ear is under File"), ("?bare", "By ear", False, ""), ("?bare", "By ear", True, ""), ("", "", False, ", and a copy of the song before it is under File")):
        open_("Looper")
        no_copies()
        if before:  # a copy that was there and known before the note
            ears.js("moveTo({ row: 0, field: 0 }); putNote(65)")
            ears.until("songNow().unsaved")
            ears.js("shelfAct({ do: 'open', name: 'By ear', unsaved: 'copy' })")
            ears.until("!songNow().unsaved && !opening && copyNow() && songNow().copies.length === 1")
        if not name:
            ears.js("shelfAct({ do: 'new' })")
            ears.until("!songNow().name && !opening && copyNow()?.events.length === 0")
        ears.js("moveTo({ row: 0, field: 0 }); putNote(66)")
        ears.until("songNow().unsaved")
        if how:  # the board has just written its own one, and that is to be gone too
            ask("/__late")
            ears.settle(1)
        start = len(ears.said)
        restart(how)
        comes_back(ears)
        ears.settle(3)
        test("after a restart %s" % ("a copy that is only of before is not named" if before else "the copy %s is named with its place" % ("of " + name if name else "of a song without a name") if words else "no copy is named if there is none"),
             news(start) == ["The board has restarted. Untitled is open" + words], ears.heard_since(start))
    # The name of before is not told as coming back when one opens the song oneself
    open_("Looper")
    no_copies()
    ears.js("moveTo({ row: 0, field: 0 }); putNote(67)")
    ears.until("songNow().unsaved")
    restart()
    comes_back(ears)
    ears.settle(3.5)
    start = len(ears.said)
    ears.js("shelfAct({ do: 'recover', copy: songNow().copies[0].id, unsaved: 'lose' }, 'Opened the copy of By ear')")
    ears.settle(4.5)
    test("the copy of before, opened by oneself, is told once", news(start) == ["Opened the copy of By ear"], news(start))
    open_("Looper")
    restart("?late")
    comes_back(ears)
    ears.settle(3.5)
    start = len(ears.said)
    ears.js("shelfAct({ do: 'open', name: 'By ear', unsaved: 'lose' }, 'Opened ')")
    ears.settle(4.5)
    test("and so is the song of before", news(start) == ["Opened By ear"], news(start))
    # The restart message waits for its turn, and names what was opened meanwhile
    open_("Looper")
    start = len(ears.said)
    ears.js(CUT)
    ears.settle(5.6)
    before = ears.js("songIs()")
    ask("/__restart")
    comes_back(ears, False)
    ears.until("songIs() !== %d" % before)
    song("The other")
    ears.settle(8)  # there are 3 s between two, and the first waits for the error before it
    test("what a restart message has named is not told once more", news(start) == ["The board has restarted. The other is open"], news(start))

    # The board writes its own copy while a question is open
    open_("Looper")
    no_copies()
    for key in (64, 65, 66):
        ears.js("moveTo({ row: 0, field: 0 }); putNote(%d)" % key)
        ears.until("songNow().unsaved")
        if key < 66:
            ears.js("shelfAct({ do: 'open', name: '%s', unsaved: 'copy' })" % ("The other" if key == 64 else "By ear"))
            ears.until("!songNow().unsaved && !opening && copyNow()")
            ears.settle(.5)
    ears.until("songNow().over")
    start = len(ears.said)
    ears.js("DO.shelfNew()")
    ears.settle(.5)
    asked, over = ears.js("!!question"), ears.js("songNow().over")
    # Not another one than the question names. No board does that while the same song is open, so it is made up here
    other = ears.js("(() => { const q = question, s = songNow(), was = s.over; s.over = s.copies.find((c) => c.id !== was).id; const gone = !q.still(); s.over = was; return gone && q.still(); })()")
    test("a question that names one copy does not stay when another one would go", other is True, other)
    ask("/__late")
    gone = ears.until("!songNow().over")
    ears.settle(1)
    test("the board's own copy takes no question back", asked and over and gone and ears.js("!!question"), (asked, over, gone, ears.heard_since(start)))
    ears.js("[...document.querySelectorAll('.loop-ask button')].find((n) => n.textContent === \"Don't save\").click()")
    test("and its answer still works", ears.until("!songNow().unsaved && !songNow().name"), ears.heard_since(start))
    ears.js("openShelf(false)")
    no_copies()

    # Words that come back after others that stood for a moment only
    ears.js("say('Some words')")
    ears.settle(.6)
    start = len(ears.said)
    ears.js("say('Other words'); setTimeout(() => say('Some words'), 30)")
    ears.settle(.8)
    test("two results within a moment are both read, also if the last is the one of before", ears.heard_since(start) == ["Other words", "Some words"], ears.heard_since(start) or "nothing")

    # Two copies of the same song, one from a restart and one from a change of song
    no_copies()
    for key in (64, 65):
        open_("Looper")
        ears.js("moveTo({ row: 0, field: 0 }); putNote(%d)" % key)
        ears.until("songNow().unsaved")
        if key == 64:
            restart()
            comes_back(ears)
        else:
            ears.js("shelfAct({ do: 'open', name: 'By ear', unsaved: 'copy' })")
            ears.until("!songNow().unsaved && !opening && copyNow()")
    ears.settle(.5)
    ears.js("openShelf(true)")
    ears.settle(1)
    names = ears.js("[...document.querySelectorAll('.loop-copy button')].map((n) => n.getAttribute('aria-label')).join(' | ')").split(" | ")
    test("File: the keys of two copies of one song have names of their own", sorted(names) == [key + " the copy of By ear " + why for key in ("Open", "Throw away") for why in ("from before the restart", "kept when another song was opened")], names)
    ears.js("openShelf(false)")
    no_copies()

    # Notes of the Tracker while the song is still to be read
    open_("Tracker")
    ears.js("copySelected(null, 'copied'); clip = clip || { ticks: 24, left: 0, right: 0, values: false, events: [] }")
    ears.js(CUT)
    song("The other")
    ears.js(HOLD)
    comes_back(ears, False)
    ears.until("copyNow() && performance.now() > strange")  # until then a key names the other song instead
    ears.js("TRACKER.focus()")
    before, start = ears.js(CHANGED), len(ears.said)
    ears.press("c", "Delete", "Ctrl+v", "Ctrl+x", "Ctrl+ArrowUp", "Alt+ArrowDown", "Alt+ArrowRight")
    ears.js("DO.twice(); DO.clear(); putValue(); DO.quantise(); change([{ in: { at: 0, length: 24, kind: 0, column: 0, a: 60, b: 90 } }])")
    ears.settle(.6)
    test("Tracker: as long as the song is not read no key changes a note", before == ears.js(CHANGED), ears.heard_since(start))
    told = [w for w in ears.heard_since(start) if "being read" in w]
    test("Tracker: and that is said once", told == ["The song is being read. Try again in a moment"], ears.heard_since(start))
    ears.js("window.held = false")
    ears.until("!songOld")
    ears.settle(.5)
    ears.press("Home", "c")
    ears.settle(.5)
    test("Tracker: once it is read they do", before != ears.js(CHANGED))
    # The same song is read again after each change on another page. That does not stop who types
    open_("Tracker")
    ears.js("window.held = true")
    ask("/api/loops", {"do": "nameScene", "scene": 0, "name": "Quick", "opened": ears.js("songIs()"), "changed": ears.js("songNumber")})
    old = ears.until("songOld && songReading")
    start = len(ears.said)
    ears.press("z", "x", "c", "v")
    ears.settle(1)
    said = ears.heard_since(start)
    test("Tracker: as the same song is read again no note that is typed is lost", old and ears.js("songOld && TRACKER.at().row") == 4 and len(said) >= 1 and "being read" not in " ".join(said), (old, ears.js("TRACKER.at().row"), said))
    ears.js("window.held = false")
    ears.until("!songOld")

    # Somebody types while another page opens a song: no note goes into that one before one can know
    for view in ("Looper", "Arranger", "Tracker"):
        open_(view)
        start = len(ears.said)
        song("The other")
        ears.until("songNow().name === 'The other' && copyNow()")
        ears.press("c", "v")
        ears.settle(.4)
        said, clean = ears.heard_since(start), not ears.js("songNow().unsaved")
        test("%s: who types while another page opens a song is told of it before a note can go into it" % view, clean and said == ["The other was opened on another page", "Another song was opened meanwhile, The other, so the last change was not made. Wait a second"], said)
        ears.settle(1.5)
        ears.press("c")
        test("%s: a moment later notes go in" % view, ears.until("songNow().unsaved"))
        # One's own Open stops nobody
        ears.js("shelfAct({ do: 'open', name: 'By ear', unsaved: 'lose' }, 'Opened ')")
        ears.until("songNow().name === 'By ear' && !songNow().unsaved && !opening && copyNow() && (view === 'looper' || (doc && !songOld && !unread))")
        start = len(ears.said)
        ears.press("c", "v")
        test("%s: after one's own Open they do so at once" % view, ears.until("songNow().unsaved") and "not made" not in " ".join(ears.heard_since(start)), ears.heard_since(start))

    # Nor does anything else change the song of somebody else before one can know: bars, blocks, scenes, undo
    open_("Arranger")
    song("The other")
    there = json.loads(ears.js("(async () => JSON.stringify(await (await fetch('/api/song')).json()))()"))
    ears.until("songNow().name === 'The other'")
    ask("/api/loops", {"do": "nameScene", "scene": 0, "name": "Theirs", "opened": ears.js("songIs()"), "changed": there["changed"]})  # there is something to undo
    ears.until("songNow().name === 'The other' && copyNow() && doc?.scenes[0].name === 'Theirs' && !songOld")
    did = ears.js(TRIES)
    test("Arranger: nor does a key change its blocks, scenes or bars, take its last step back or record into it", did == ["held"], did)
    ears.js("DO.mute(0)")
    test("Arranger: Mute works", ears.until("loopAt(0).mute"))
    ears.js("DO.mute(0)")
    ears.settle(1.5)
    did = ears.js(TRIES)
    test("Arranger: a moment later all of them do", did[0] == "not held" and len(did) == 11, did)
    ears.js("DO.stop(0); DO.halt()")
    ears.until("!state.clock.running && !isOn.record(loopAt(0))")

    # Two songs that others open while the news of one before them waits: the hold is for the last one
    open_("Looper")
    ears.js("SHEET.place(true)")
    start = len(ears.said)
    song("The other")
    ears.until("songNow().name === 'The other'")
    ears.settle(.5)
    song("By ear")
    ears.until("songNow().name === 'By ear'")
    song("The other")
    ears.until("songNow().name === 'The other' && copyNow()")
    ears.settle(1)
    ears.until("!news.length")
    ears.press("c")
    ears.settle(.3)
    test("of two songs that wait to be told the last one holds the notes back until it is", not ears.js("songNow().unsaved") and len(lost(start)) == 1 and len(news(start)) == 3, ears.heard_since(start))
    ears.settle(1)
    ears.press("c")
    test("and that ends", ears.until("songNow().unsaved"))
    ears.js("strange = Infinity; tellNews(() => '')")
    test("also if there was nothing to tell", ears.until("strange < performance.now()"))

    # Somebody types on: the hold ends a second after the last key that was refused
    open_("Looper")
    ears.js("SHEET.place(true)")
    start = len(ears.said)
    song("The other")
    ears.until("songNow().name === 'The other' && copyNow()")
    for _ in range(9):
        ears.strike("c")
        time.sleep(.5)
    test("who types on every half second puts no note into the song of somebody else", not ears.js("songNow().unsaved"), ears.heard_since(start))
    test("and is told every 3 s", len(lost(start)) == 2, ears.heard_since(start))
    ears.settle(.8)
    ears.press("c")
    test("a second after the last key notes go in", ears.until("songNow().unsaved"))

    # The same song opened again by others: the words are the same, and it is news all the same
    open_("Looper")
    ears.js("SHEET.place(true)")
    start = len(ears.said)
    for n in (1, 2):
        before = ears.js("songIs()")
        song("The other")
        ears.until("songIs() !== %d && songNow().name === 'The other' && copyNow()" % before)
        ears.press("c")
        ears.settle(.6)
        test("a song that others open %s is told to who types" % ("once" if n == 1 else "again within 3 s"), len(lost(start)) == n and not ears.js("songNow().unsaved"), ears.heard_since(start))

    # The answer to one's own Open is late, and somebody else opens another song before it is here
    no_copies()
    open_("Looper", "The other")
    ears.js("SHEET.place(true)")
    start = len(ears.said)
    ears.js(LATE)
    ears.js("void shelfAct({ do: 'open', name: 'By ear', unsaved: 'lose' }, 'Opened ')")
    ears.until("songNow().name === 'By ear' && copyNow()")
    song("The other")
    ears.until("songNow().name === 'The other' && copyNow()")
    ears.press("c")
    ears.settle(2)
    ears.press("c")
    ears.settle(.3)
    test("while one's own Open is not answered no note goes into any song that comes", not ears.js("songNow().unsaved") and ears.heard_since(start) == ["The song is being read. Try again in a moment"], ears.heard_since(start))
    ears.js("window.late = false")
    ears.until("!opening")
    ears.press("c")
    test("and then none into the one of somebody else before it is told", not ears.js("songNow().unsaved"), ears.heard_since(start))
    ears.settle(4)
    test("which it is", any("The other" in w for w in lost(start) + news(start)), ears.heard_since(start))
    ears.press("c")
    test("and after it they do", ears.until("songNow().unsaved"), ears.heard_since(start))
    start = len(ears.said)
    ears.js("window.late = true; void shelfAct({ do: 'open', name: 'By ear', unsaved: 'lose' }, 'Opened ')")
    ears.until("songNow().name === 'By ear' && copyNow()")
    ears.settle(.5)
    ears.js("window.late = false")
    ears.until("!opening")
    ears.press("c")
    test("one's own song takes notes as soon as the answer is here", ears.until("songNow().unsaved"), ears.heard_since(start))
    ears.settle(3.5)
    test("and is not told as another page's", not lost(start) and news(start) == ["Opened By ear"], ears.heard_since(start))
    # An answer that never comes: the page waits SONG_MS for it, 1.5 s here
    open_("Looper", "The other")
    ears.js("SHEET.place(true)")
    ears.js("window.realWait = setTimeout; setTimeout = (f, ms, ...more) => realWait(f, ms === SONG_MS ? 1500 : ms, ...more); window.late = true; void shelfAct({ do: 'open', name: 'By ear', unsaved: 'lose' })")
    ears.until("songNow().name === 'By ear' && copyNow()")
    ears.press("c")
    held = not ears.js("songNow().unsaved")
    ears.settle(6)
    ears.press("c")
    test("without an answer the wait has an end", held and ears.until("songNow().unsaved"), held)
    ears.js("setTimeout = window.realWait; window.late = false")
    ears.until("!acting")

    # With two copies that wait, the first note calls for the words about the one that will go
    for many_ in (False, True):
        open_("Looper")
        two_copies()
        ears.js("SHEET.place(true); moveTo({ row: 0, field: 0 })")
        start = len(ears.said)
        for _ in range(16 if many_ else 1):
            ears.strike("c")
            time.sleep(.4)
        ears.settle(1 if many_ else 3)
        said = [(t, w, how) for t, how, w in ears.said[start:]]
        at = [i for i, (_, w, how) in enumerate(said) if w.startswith("To keep the older copy of By ear, open it") and how == ("assertive" if many_ else "polite")]
        if many_:
            test("and who types on hears them within 6 s, as an error that the next note leaves alone", len(at) == 1 and said[at[0]][0] - said[0][0] < 6, said)
        else:
            test("the first note is heard before the words about the copy that goes", at == [1] and said[1][0] - said[0][0] > 1.4, said)
    no_copies()

    # The board refuses a change that was sent before the page knew of the other song
    open_("Tracker")
    start = len(ears.said)
    ears.js("window.reads = socket.onmessage; window.later = []; socket.onmessage = (e) => later.push(e)")
    song("The other")
    ears.press("c")
    ears.settle(.5)
    ears.js("(() => { socket.onmessage = reads; for (const e of later) reads.call(socket, e); })()")
    ears.settle(1.5)
    seen = ears.js(toasts)
    ears.settle(3)
    told = "Another song was opened meanwhile, so that was not done in it"
    test("a change that the board refuses for another song tells that song, and stays to be read", news(start) == [told] and seen == told, (news(start), seen))
    open_("Looper")
    start = len(ears.said)
    ears.js("toast('That did not work', true)")
    song("The other")
    time.sleep(1.5)
    seen = ears.js(toasts)
    ears.settle(2.5)
    test("an error stays to be read before such news", seen == "That did not work" and news(start) == ["The other was opened on another page"], (seen, news(start)))

    # A key while there is no connection, and the ones after it
    for view in ("Looper", "Tracker"):
        open_(view)
        if view == "Looper":
            ears.js("moveTo({ row: 0, field: 0 }); SHEET.place(true)")
        start = len(ears.said)
        ears.js(CUT)
        ears.settle(.2)
        ears.strike("q")
        ears.settle(.3)
        ears.strike("w")
        ears.settle(.2)
        comes_back(ears, False)
        ears.until("copyNow() && !unread" if view == "Tracker" else "copyNow()")
        ears.press("e")
        ears.settle(2)
        said = ears.heard_since(start)
        test("%s: a key that did nothing says so at once, and never after the next one" % view, said[:1] == ["The board is not connected, so nothing was changed"] and len(said) == 2 and "E 5" in said[1], said)
    ears.js(CUT)
    ears.settle(.2)
    start = len(ears.said)
    ears.js("window.hushed = hush; hush = () => true")  # as in a take: errors wait
    ears.strike("q")
    comes_back(ears, False)
    ears.settle(.5)
    ears.js("hush = hushed")
    ears.settle(1.5)
    test("a refusal that has not been said yet is dropped at a new connection", "not connected" not in " ".join(ears.heard_since(start)), ears.heard_since(start))
    ears.until("!unread && !songOld")
    start = len(ears.said)
    ears.js("hush = () => true; refuse(SONG_READ)")
    ears.press("e")
    ears.settle(.3)
    ears.js("hush = hushed")
    ears.settle(1.5)
    test("and when a later key has changed something", "being read" not in " ".join(ears.heard_since(start)) and any("E 5" in w for w in ears.heard_since(start)), ears.heard_since(start))
    # The notes of a pattern that is not the open one are not empty while they are read again
    open_("Tracker")
    ears.js("""(() => { window.fetched ??= fetch; window.slowly = true; fetch = async (path, ...more) => { if (slowly && /^\/api\\/(loop\\?|patterns|song$)/.test(path)) await new Promise((f) => setTimeout(f, path === '/api/song' ? 100 : 500)); return fetched(path, ...more); };
      window.names = []; window.watcher = setInterval(() => names.push(document.activeElement.getAttribute('aria-label')), 5); })()""")
    ears.js("command('openPattern', trackNow(), { slot: 12, was: openSlot(trackNow()) })")  # one that the song does not play
    ears.until("openSlot(trackNow()) === 12")
    ears.settle(2)
    mine = ears.js("[document.activeElement.says, TRACKER.at().slot !== openSlot(trackNow())]")
    ears.js("names.length = 0")
    ears.js(CUT)
    comes_back(ears)
    ears.settle(1.5)
    names = ears.js("clearInterval(watcher), slowly = false, [...new Set(names)]")
    test("Tracker: after a loss a note is never said to be empty", mine[1] and re.match(r"[A-G]( sharp)? \d", mine[0]) and not any("empty" in n for n in names), (mine, names))

    # The number after a restart: lower, higher, and just higher, which may as well be another song
    place = "[TRACKER.at().row, entry]"
    for number, same in ((-5, True), (5, False), (999, False), (1000, True), (50000000, True)):
        open_("Tracker")
        ears.press("PageDown", "PageDown", "PageDown", "PageDown", "PageDown", "ArrowDown")
        was, start = ears.js(place), len(ears.said)
        restart("", number)
        comes_back(ears)
        ears.settle(2)
        now, said = ears.js(place), news(start)
        test("a restart after which the song has the number %+d %s" % (number, "stays at the same place" if same else "counts as another song"),
             was[0] > 0 and (now == was and said == ["The board has restarted. By ear is open"] if same else now[0] == 0 and said == ["By ear was opened on another page"]), (was, now, said))

    # Who has moved while the name was late keeps that place, also when it is the one of before
    for what, keys in (("moves", ["ArrowDown"] * 3), ("moves and comes back", ["ArrowDown", "ArrowUp"])):
        open_("Tracker")
        ears.press("PageDown", "PageDown", "PageDown", "PageDown", "PageDown", "ArrowDown")
        restart("?late")
        comes_back(ears)
        ears.js("TRACKER.focus()")
        ears.press(*keys)
        waits = ears.js("awaited")
        ask("/__back")
        ears.until("songNow().name === 'By ear' && !songOld")
        ears.settle(1)
        test("Tracker: who %s before the name comes is not taken elsewhere" % what, waits is None and ears.js("TRACKER.at().row") < 8, (waits, ears.js(place)))
    for view, what, code in (("Tracker", "a change of view", "DO.view(0, { dataset: { view: 'looper' } })"),
                             ("Arranger", "a pick of a pattern", "DO.pattern(trackNow(), { dataset: { slot: 3 } })"),
                             ("Arranger", "a pick of an instrument", "DO.choose(trackNow() ? 0 : 1)")):
        open_(view)
        restart("?late")
        comes_back(ears)
        had = ears.js("!!awaited")
        ears.js(code)
        test("%s: %s ends the wait for the name" % (view, what), had and ears.js("awaited === null"), had)
        ask("/__back")
        ears.settle(1)
    ears.js("DO.choose(0)")
    open_("Looper")
    restart("?late")
    comes_back(ears)
    test("Looper: nothing waits there", ears.js("awaited === null"))
    ask("/__back")
    ears.settle(1)
    # Another song, while another screen is shown, and then a restart: it stays another song
    open_("Looper")
    ears.js("moveTo({ row: 5, field: 4 })")
    ears.js("location.hash = '#live'")
    ears.settle(.5)
    song("The other")
    ears.settle(1)
    restart("?late")
    ears.js("connect = window.connects; connect()")
    ears.until("!!socket", 10)
    ears.settle(1)
    ears.js("location.hash = '#loops'")
    ears.until("copyNow() && socket === linked")
    ears.settle(1)
    first = ears.js("[cursor.row, cursor.field, page.first]")
    test("Looper: a restart after another song was opened leaves it another song", first == [0, 0, 0], first)
    ask("/__back")
    ears.settle(1)
    # Another page opens a song during a take: its notes were in the song before, so nothing is said of it
    ears.js("window.ends = 0; window.realEnd = CLICK.end; CLICK.end = () => { ends++; };")
    assist(ears, tones="on")
    for keys, when in (((), "recording"), ((61, 63, 65), "recording"), ((), "armed")):
        open_("Looper")
        no_copies()
        if keys:  # two copies wait, so the first note calls for the words about them, which wait for their turn
            two_copies()
        ears.js("DO.choose(0)")
        ears.js("(async () => { if (!state.clock.running) await clock('run'); window.ends = 0; %s })()" % ("DO.lead(0)" if when == "armed" else "DO.record(0)"))
        began = ears.until("%s.includes(loopAt(0).state)" % (["armed"] if when == "armed" else ["recording", "over"]), 15)
        for key in keys:
            ask("/__key?1,%d,90" % key)
            ears.settle(.2)
            ask("/__key?1,%d,0" % key)
        had = ears.js("loopAt(0).events")
        ears.js("say('Something else')")
        ears.settle(.4)
        start = len(ears.said)
        song("The other")
        ears.settle(4)
        said = [(t, w) for t, _, w in ears.said[start:]]
        what = "a take that is counted in" if when == "armed" else "a take with notes" if keys else "a take without a note"
        test("another page opens a song during %s: that is said, then what waited, and nothing of the take" % what,
             began and [w for _, w in said] == ["The other was opened on another page", "Something else"] and said[1][0] - said[0][0] > .8, (began, had, said))
        test("and the tone for its end comes %s" % ("not, for it has not begun" if when == "armed" else "once"), ears.js("ends") == (0 if when == "armed" else 1), ears.js("ends"))
        ears.js("DO.halt()")
        ears.until("!state.clock.running")
    ears.js("CLICK.end = window.realEnd")
    assist(ears, tones="off")

    # Record ends a take at any time. Only a new one has to wait
    for why in ("while the song is read again after a loss", "while the song of another page is not told"):
        open_("Tracker")
        ears.js("(async () => { if (!state.clock.running) await clock('run'); DO.record(trackNow()); })()")
        began = ears.until("['recording', 'over'].includes(loopAt(trackNow()).state)", 15)
        if "loss" in why:
            ears.js(HOLD + "; " + CUT)
            ears.until("!socket")
            ears.settle(.5)  # or the page connects by itself too
            comes_back(ears, False)
            held = ears.until("unread")
        else:
            ears.js("strange = performance.now() + 20000")
            held = True
        ears.settle(.7)  # a second press within 0.6 s is for the first
        start = len(ears.said)
        ears.press("F9")
        ended = ears.until("!isOn.record(loopAt(trackNow()))", 3)
        test("Record ends a take %s" % why, began and held and ended and "Try again" not in " ".join(ears.heard_since(start)), (began, held, ended, ears.heard_since(start)))
        ears.settle(.7)
        ears.press("F9")
        ears.settle(.7)
        test("and does not begin one", not ears.js("isOn.record(loopAt(trackNow()))"), ears.heard_since(start))
        ears.js("window.held = false; strange = 0; DO.halt()")
        ears.until("!state.clock.running && !unread && !songOld")

    # In a tab that nobody sees the news waits, and so does the hold
    open_("Looper")
    ears.js("window.away = true; Object.defineProperty(document, 'hidden', { configurable: true, get: () => window.away })")
    start = len(ears.said)
    song("The other")
    ears.settle(4)
    test("a song that others open while the page is hidden is not told yet, and the notes wait", news(start) == [] and ears.js("strange === Infinity"), (news(start), ears.js("strange")))
    ears.js("window.away = false")
    ears.settle(.6)
    test("but as soon as the page is seen", news(start) == ["The other was opened on another page"] and ears.js("performance.now() < strange && strange < Infinity"), (news(start), ears.js("strange")))
    ears.settle(1)
    ears.js("delete document.hidden")
    test("and then notes go in", ears.js("strange < performance.now()"))

    # The mouse is down in the rows when another song comes
    open_("Tracker")
    ears.press("ArrowDown")
    ears.js("""(() => { const r = document.activeElement.getBoundingClientRect();
      window.mouse = (type, rows) => { const x = r.x + r.width / 2, y = r.y + r.height * (rows + .5);
        (document.elementFromPoint(x, y) || document.body).dispatchEvent(new PointerEvent(type, { bubbles: true, cancelable: true, pointerId: 1, pointerType: 'mouse', button: 0, buttons: type === 'pointerup' ? 0 : 1, clientX: x, clientY: y })); }; })()""")
    ears.js("mouse('pointerdown', 0); mouse('pointermove', 3)")
    had = ears.js("!!selection()")
    song("The other")
    ears.settle(1)
    ears.js("mouse('pointermove', 5)")
    test("Tracker: and a drag over its rows ends with the song", had and ears.js("selection() === null"), (had, ears.js("selection()")))
    ears.js("mouse('pointerup', 5)")
    ears.until("!songOld && !pressed")


def main():
    for out in (sys.stdout, sys.stderr):
        out.reconfigure(encoding="utf-8", errors="replace")
    port = tool.free_port()
    folder = Path(args.folder).resolve() / ("loops-%d" % args.width)
    mock = subprocess.Popen([sys.executable, str(HERE / "mock_loops.py"), "--demo", "--port", str(port)], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    ears = None
    try:
        url = "http://localhost:%d/" % port
        for _ in range(240):
            try:
                urllib.request.urlopen(url, timeout=2).read()
                break
            except OSError:
                if mock.poll() is not None:
                    raise SystemExit("the mock did not start")
                time.sleep(.5)
        ears = Ears(url + "#loops", folder, None, args.width, args.height, args.touch,
                    "localStorage.setItem('quantumsid-guide-offered', '1'); localStorage.setItem('quantumsid-song-view', 'looper');")
        if not ears.until(SHOWN, 20):
            raise SystemExit("the page did not come up")
        # Which row is lit, by its place on the page or its number
        ears.js("window.rowsLit = () => (view === 'tracker' ? document.querySelector('.trk-now').style.transform || document.querySelector('.trk-now').style.top : document.querySelector('.loop-row.playing')?.dataset.row ?? '')")
        ears.js("(async () => { if (state.clock.running) DO.halt(); })()")
        ears.until("!state.clock.running")
        sheet(ears, "Looper")
        ears.js("moveTo({ row: 0, field: 0 }); SHEET.place(true)")
        stays(ears, "Looper", "(() => { follow = true; if (loopAt(trackNow()).state === 'stopped') play(trackNow()); DO.run(); })()", "DO.halt()")
        take(ears, "Looper")
        ears.js("DO.halt()")
        ears.until("!state.clock.running")
        ears.js("DO.undo()")
        ears.settle(.6)
        sheet(ears, "Arranger")
        tracker(ears)
        ears.press("Home")
        stays(ears, "Tracker", "(() => { follows = true; playFrom(0); })()", "DO.songStop ? DO.songStop() : DO.halt(); DO.halt()", 8)
        for view in ("Looper", "Arranger", "Tracker"):
            over_it(ears, view)
        last_round(ears)
        by_ear(ears)
        without_a_connection(ears)
        help_and_guide(ears)
        by_somebody_else(ears)
        faults = [w for _, how, w in ears.said if how == "fault in the page"]
        test("no fault in the page", not faults, faults)
    finally:
        if ears:
            ears.close()
        mock.terminate()
        mock.wait(10)
    print("%d of %d passed" % (count - len(failed), count))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
