#!/usr/bin/env python3
# reader_test.py
# Description: goes through the three views of the Looper page as somebody does who hears them: with
#              real keys, and by the accessibility tree that a screen reader has. It lists what passed
# Status: complete for the steps, the order and the scenes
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
        test("%s: and %s comes back to the same cell" % (what, back), re.match(r"Bar \d+, step ", ears.press(back)[1]) and ears.cell()[0] == was, ears.now())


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
    test(view + ": coming into the steps all of the place is said", re.match(r"Bar 1, step 1, ", ears.now()[1]), ears.now())
    places(ears, view, [("ArrowDown", r"1\.2, (?!.*bar)"), ("ArrowRight", r"(no )?velocity"), ("PageDown", r"Bar 2, step 1\.2, "), ("ArrowLeft", r"(?!Bar|.*step)"), ("Shift+ArrowDown", r"2 steps, "), ("Shift+PageDown", r"1 bar and 2 steps, ")])
    start = len(ears.said)
    ears.press("Ctrl+c")
    ears.settle(.4)
    test(view + ": copy says how much", any(re.match(r"\d+ notes?( and .+)? copied, 1 bar and 2 steps$", w) for w in ears.heard_since(start)), ears.heard_since(start))
    ears.press("Escape")
    bars(ears, view)
    ears.js("moveTo({ row: 1, field: 0 }); SHEET.place(true)")
    note(ears, view, grid)


def tracker(ears):
    ears.js("DO.view(0, { dataset: { view: 'tracker' } })")
    test("Tracker: opened by its key, the cell with the cursor gets the focus", ears.until("document.activeElement.getAttribute('role') === 'gridcell'"), ears.now())
    ears.until("copyNow()")
    ears.settle(.5)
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
    places(ears, "Tracker", [("ArrowDown", r"1\.2, (?!.*%s)" % who), ("ArrowUp", r"Step 1, "), ("PageDown", r"Bar 2, step 1, (?!.*%s)" % who), ("PageDown", r"Bar 3, step 1, "), ("PageDown", r"Bar 4, step 1, "),
                             ("PageDown", r"Block 2, \w+, bar 5, step 1, "), ("Ctrl+ArrowRight", r"(?!Bar|Block)[A-Z]\w+, "), ("PageDown", r"Bar 6, step 1, repeat, "), ("ArrowDown", r"1\.2, (?!repeat)"),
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
    test("Tracker: and Space that it stops", ears.heard_since(start) == ["Plays from bar 6", "Stopped"], ears.heard_since(start))
    test("Tracker: Play song is not pressed then", ears.js("document.querySelector('[data-do=songPlay]').getAttribute('aria-pressed') !== 'true'"))
    ears.js("DO.songStop()")
    ears.settle(.5)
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
