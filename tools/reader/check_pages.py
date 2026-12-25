# check_pages.py
# Description: the checks for people who hear a page or use only the keyboard, on every screen and open
#              sheet of the SID, the main board, the synth and the MIDI bridge. It starts the mocks and a
#              Brave of its own, without a window and without sound, and closes what it started
# Status: complete
# Required: Python 3.7 or later, Brave, g++ on the PATH for the mock of the Looper, reader.py beside this file
#
#   python tools/reader/check_pages.py                      everything
#   python tools/reader/check_pages.py names sounds         only these parts
#   python tools/reader/check_pages.py press --only sid     only one page: sid, band, looper, bridge or synth
#
# Parts:
#   names    what reader.py check finds, on each screen, tab, open sheet and window. Each screen has one
#            heading of level 1 that says which one it is, and opening it gives at most 1 message
#   press    every control is pressed with a real key, and the focus must not fall off the page
#   sounds   choosing a sound with the keyboard gives at most 2 messages
#   tasks    adding an instrument, one that goes and comes back, the guide, the help, the digits, the tempo,
#            what plays, the volume, a search, the keyboard, going to another screen, the first setup,
#            the name of an instrument, messages at the same moment, the fold key in a low window,
#            the i that Tab only passes, on the Looper too, another pattern and another view, a scan
#            that nobody asked for,
#            the keys of the Skin sheet that set every instrument, joining a Wi-Fi, a connection that
#            drops, the window that maps a knob, the list of sounds
#   assist   the settings under Assistance: on, off, after a reload and in a browser that keeps nothing
#
# Ends with 1 if something is wrong. What is known and belongs to a part of the page that another
# change has open is in KNOWN: it is printed and does not fail. Take a line out there once it is mended.
#
# Options: --only PAGE, --width, --height, --touch, --folder PATH, --brave PATH, --show for each press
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

sys.path.insert(0, str(Path(__file__).resolve().parent))
import reader as R  # noqa: E402

REPO = Path(__file__).resolve().parents[2]
WEB = REPO / "host" / "esp32-web"
SMALL = REPO / "docs" / "manuals" / "tools" / "mock_small.py"
MOCKS = {
    "sid": [WEB / "tools" / "mock_server.py"],
    "band": [WEB / "main_board" / "tools" / "mock_main.py"],
    "looper": [WEB / "main_board" / "tools" / "mock_loops.py", "--demo", "--songs"],
    "bridge": [SMALL, "--manual", "bridge"],
    "synth": [SMALL, "--manual", "synth"],
}
GUIDE = "document.getElementById('guide-key').click()"
SKIN = "document.getElementById('skin-key').click()"
# (page, name, address, what to do there first, whether every control is pressed as well)
SCREENS = [
    ("sid", "Player", "#play", "", True),
    ("sid", "Player, a tune ticked", "#play", "document.querySelector('#tunes tbody input[type=checkbox]:not(:checked)').click()", False),
    ("sid", "Sounds", "#sounds", "$('tab-key-sounds').click()", True),
    ("sid", "Sounds, Filter", "#sounds", "$('tab-key-filter').click()", False),
    ("sid", "Sounds, Stats", "#sounds", "$('tab-key-stats').click()", False),
    ("sid", "Sounds, Knobs", "#sounds", "$('tab-key-knobs').click()", False),
    ("sid", "MIDI", "#midi", "", True),
    ("sid", "Settings", "#settings", "", True),
    ("sid", "Guide", "#play", GUIDE, False),
    ("sid", "Skin", "#play", SKIN, False),
    ("sid", "Question", "#sounds", "ask('Save as', { value: 'Example', yes: 'Save' })", False),
    ("sid", "Mapping", "#sounds", "$$('#sounds-screen .map-key').find((e) => e.checkVisibility()).click()", False),
    ("sid", "Wi-Fi setup", "#setup", "", False),
    ("band", "Live", "#live", "", True),
    ("band", "Live, everything open", "#live", "$$('#units .links .key[aria-expanded], #units .tune-name').filter((e) => e.checkVisibility()).forEach((e) => e.click())", False),
    ("band", "Knobs", "#knobs", "", True),
    ("band", "Settings", "#settings", "", True),
    ("band", "Guide", "#live", GUIDE, False),
    ("band", "Skin", "#live", SKIN, False),
    ("looper", "Looper", "#looper", "", True),
    ("looper", "Arranger", "#arranger", "", True),
    ("looper", "Tracker", "#tracker", "", True),
    ("looper", "File sheet", "#looper", "$$('[data-do=shelf]')[0].click()", True),  # the last one, as it opens other songs
    ("bridge", "MIDI bridge", "", "", True),
    ("synth", "Synth", "", "", True),
]
AREAS = {  # the headings of level 2 that a screen has at least, one for each area
    "Player": ["Live view of the sound chip", "Tunes", "Playback"],
    "Sounds": ["Panel with the list of sounds", "The three voices, live", "Piano", "Playback"],
    "Live": ["Clock", "Setup", "Instruments nearby"],
    "Looper": ["Clock", "Song", "Loops"],
    "Arranger": ["Clock", "Song", "Scenes"],
    "Tracker": ["Clock", "Song", "Order", "Rows"],  # and Scenes, on a tablet behind its tab
}
UNDER = {"Live": ["SID", "Drums"], "Looper": ["Pattern", "SID", "Drums", "Piano", "Synth"]}  # and of level 3
KNOWN = [  # (screen, kind of fault, words in it): waits for the change that has the part open
]
FAILS = ("no name", "no role", "title", "language")
QUIET = "try { localStorage.setItem('quantumsid-guide-offered', '1'); } catch (e) { }"
FORGETS = "Object.defineProperty(window, 'localStorage', { get() { throw new DOMException('refused', 'SecurityError'); } });"

# In the page: the controls of what is open, in the order of the page, each with words to find it again
LIST = r"""(() => {
  const open = [...document.querySelectorAll('dialog[open]')].pop() || document;
  const seen = {};
  window.checkList = [...open.querySelectorAll('button, a[href], summary, select, input')].filter((e) =>
    !e.disabled && e.tabIndex >= 0 && e.checkVisibility({ visibilityProperty: true }) && !e.closest('[inert]'));
  return window.checkList.map((e) => {
    const words = (e.getAttribute('aria-label') || e.labels?.[0]?.textContent || e.textContent || e.title || '').replace(/\s+/g, ' ').trim().slice(0, 60);
    const key = e.localName + ' ' + (e.id || e.dataset.do || e.dataset.help || e.dataset.tour || '') + ' "' + words + '"';
    seen[key] = (seen[key] || 0) + 1;
    return { key, n: seen[key], kind: e.type || e.localName, href: e.getAttribute('href') || '', away: e.target === '_blank' || e.hasAttribute('download') };
  });
})()"""
AT = r"""(() => { const e = document.activeElement; return !e || e === document.body || e === document.documentElement ? '' :
  e.localName + '#' + e.id + ' "' + (e.getAttribute('aria-label') || e.textContent || '').replace(/\s+/g, ' ').trim().slice(0, 50) + '"'; })()"""
TOPS = r"""[...document.querySelectorAll('h1, h2, h3, h4, [role=heading]')].filter((e) => e.checkVisibility() && e.getAttribute('role') !== 'none' && !e.closest('[aria-hidden=true]') &&
  (e.getAttribute('aria-level') || e.localName.slice(1)) === '1').map((e) => e.textContent.replace(/\s+/g, ' ').trim())"""
# Controls whose name leaves out words that are printed on them (WCAG 2.5.3): "Add Drums to the band" has those
# of "Add to the band", in their order. Numbers do not count
APART = r"""(() => {
  const plain = (s) => s.toLowerCase().replace(/[^\p{L}\p{N}]+/gu, ' ').trim();
  const shown = (n) => n.nodeType === 3 ? n.data : n.nodeType !== 1 || n.getAttribute('aria-hidden') === 'true' || n.matches('.sr, svg') || !n.checkVisibility() ? '' : [...n.childNodes].map(shown).join(' ');
  return [...document.querySelectorAll('button[aria-label], a[aria-label]')].filter((e) => e.checkVisibility() && !e.closest('[aria-hidden=true]'))
    .map((e) => [plain(shown(e)), plain(e.getAttribute('aria-label'))]).filter(([words, name]) => {
      let rest = name.split(' ');
      return words.split(' ').filter((w) => /^\p{L}{2,}$/u.test(w)).some((w) => { const i = rest.indexOf(w); rest = rest.slice(i + 1); return i < 0; });
    }).map((both) => both.join(' / '));
})()"""
# Something lies over the page and wants Escape
OVER = "!!document.querySelector('dialog[open], #guide-card:not([hidden]), #mapper:not([hidden]), :popover-open')"


class Pages:
    def __init__(self, args):
        self.args, self.running, self.faults, self.known, self.passed = args, {}, [], [], 0
        self.reader, self.before = None, None

    def address(self, page):
        if page not in self.running:
            port, line = R.free_port(), MOCKS[page]
            folder = Path(self.args.folder) / "tmp"
            os.makedirs(str(folder), exist_ok=True)
            env = dict(os.environ, TMP=str(folder), TEMP=str(folder), PYTHONDONTWRITEBYTECODE="1", PYTHONUTF8="1")
            mock = subprocess.Popen([sys.executable, str(line[0]), "--port", str(port)] + line[1:], cwd=str(line[0].parent), env=env,
                                    stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            self.running[page] = ("http://localhost:%d/" % port, mock)
            for _ in range(300):  # the one of the Looper builds its C++ first
                try:
                    urllib.request.urlopen("http://localhost:%d/" % port, timeout=2).read()
                    break
                except OSError:
                    if mock.poll() is not None:
                        raise SystemExit("the mock of %s has ended" % page)
                    time.sleep(.4)
            else:
                raise SystemExit("the mock of %s does not answer" % page)
        return self.running[page][0]

    def open(self, page, where="", before=QUIET):
        """A fresh page. before runs ahead of its scripts and says what the browser remembers."""
        url = self.address(page)
        if self.reader is None or self.before != before:
            if self.reader:
                self.reader.close()
            self.reader = R.Reader("about:blank", Path(self.args.folder) / "check", self.args.brave, self.args.width, self.args.height, self.args.touch, before)
            self.before = before
        self.reader.open("about:blank")
        self.reader.open(url + where)

    def close(self):
        """The next part gets a Brave and mocks of its own: press has worked every control, those under
        Assistance and the filters of the lists too, and the page and the board remember them."""
        if self.reader:
            self.reader.close()
        for _, mock in self.running.values():
            mock.kill()  # the ones started here
            mock.wait()
        self.reader, self.running = None, {}

    def js(self, code, wait=False):
        r = self.reader.web.call("Runtime.evaluate", expression=code, returnByValue=True, awaitPromise=wait)
        if "exceptionDetails" in r:
            raise RuntimeError("%s: %s" % (code[:90], r["exceptionDetails"].get("exception", {}).get("description", "")[:200]))
        return r["result"].get("value")

    def key(self, name, wait=.3):
        self.reader.strike(name)
        time.sleep(wait)

    def focus(self, selector):
        self.js("document.querySelector(%s).focus()" % json.dumps(selector))

    def mark(self):
        return len(self.reader.said)

    def said(self, since):
        return [w for t, how, w in self.reader.said[since:] if how in ("polite", "assertive")]

    def heard(self, since, words, seconds=8):
        end = time.time() + seconds
        while time.time() < end:
            if any(re.search(words, w) for w in self.said(since)):
                return True
            time.sleep(.1)
        return False

    def fetch(self, path):
        self.js("fetch(%s).then((r) => r.status)" % json.dumps(path), True)

    def test(self, name, good, more=""):
        if good:
            self.passed += 1
            print("ok    " + name)
        else:
            self.faults.append(name)
            print("FAIL  %s: %s" % (name, more))
        sys.stdout.flush()

    def fault(self, screen, kind, words):
        if any(s in screen and k == kind and w in words for s, k, w in KNOWN):
            self.known.append((screen, kind, words))
            print("known %s: %s, %s" % (screen, kind, words))
        else:
            self.test("%s: %s" % (screen, kind), False, words)

    # What the tree of the page says ------------------------------------------------------------

    def names(self):
        for page, name, where, do, every in SCREENS:
            if self.args.only not in (None, page):
                continue
            since = self.mark() if self.reader else 0
            self.open(page, where)
            if not do if page == "looper" else every:
                time.sleep(1.5)
                loose, tops = self.said(since), self.js(TOPS)
                if len(loose) > 1:
                    self.fault("%s, %s" % (page, name), "talks", "%d messages when it opens: %s" % (len(loose), loose[:8]))
                if len(tops) != 1 or name.split()[-1] not in tops[0]:
                    self.fault("%s, %s" % (page, name), "heading", "of level 1: %s" % tops)
                areas = self.js(TOPS.replace("=== '1'", "=== '2'"))
                missing = [a for a in AREAS.get(name, []) if a not in areas]
                if missing:
                    self.fault("%s, %s" % (page, name), "heading", "of level 2 is missing: %s" % missing)
                under = self.js(TOPS.replace("=== '1'", "=== '3'"))
                missing = [a for a in UNDER.get(name, []) if a not in under]
                if missing:
                    self.fault("%s, %s" % (page, name), "heading", "of level 3 is missing: %s" % missing)
                twice = sorted({a for a in tops + areas + under if (tops + areas + under).count(a) > 1})
                if twice:
                    self.fault("%s, %s" % (page, name), "heading", "stands there twice: %s" % twice)
            if do:
                self.js("void (%s)" % do)
                time.sleep(.8)
            apart = self.js(APART)
            if apart:
                self.fault("%s, %s" % (page, name), "name", "without the words that are printed on it: %s" % apart[:8])
            found = [f for f in self.reader.faults() if f[0] in FAILS]
            bad = [w for t, how, w in self.reader.said[since:] if how == "fault in the page"]
            for kind, words in found:
                self.fault("%s, %s" % (page, name), kind, words)
            self.test("%s, %s: the page runs without a fault" % (page, name) if found else "%s, %s" % (page, name), not bad, bad)

    # Every control is pressed --------------------------------------------------------------------

    def press(self):
        for page, name, where, do, every in SCREENS:
            if not every or self.args.only not in (None, page):
                continue
            self.open(page, where)
            if do:
                self.js("void (%s)" % do)
                time.sleep(.8)
            controls, lost, pressed, home = self.js(LIST), [], 0, self.js("location.href")
            for c in controls:
                if c["away"] or c["href"] and not c["href"].startswith("#") or c["kind"] == "file":
                    continue
                at = next((i for i, d in enumerate(self.js(LIST)) if d["key"] == c["key"] and d["n"] == c["n"]), None)
                if at is None and do:  # Escape has closed what this is about
                    self.js("void (%s)" % do)
                    time.sleep(.8)
                    at = next((i for i, d in enumerate(self.js(LIST)) if d["key"] == c["key"] and d["n"] == c["n"]), None)
                if at is None:
                    continue
                self.js("window.checkList[%d].focus()" % at)
                if c["kind"] in ("range", "select-one"):
                    key = "Down"
                else:
                    key = "Space" if c["kind"] in ("checkbox", "radio") else "Enter"
                self.reader.strike(key)
                pressed += 1
                time.sleep(.5)  # the answer of the board, and the message with the new state
                now = self.js(AT)
                if not now:
                    time.sleep(.3)
                    now = self.js(AT)
                if not now:
                    lost.append(c["key"])
                if self.args.show:
                    print("   %-70s %s" % (c["key"], now or "LOST"))
                for _ in range(3):  # out of what it has opened. The focus has to come back from there too
                    if not self.js(OVER):
                        break
                    self.key("Escape", .3)
                    if not self.js(AT):
                        lost.append(c["key"] + ", then Escape")
                if self.js("location.href") != home:
                    self.js("location.href = %s" % json.dumps(home))
                    time.sleep(.3)
            if name == "File sheet":  # back to the song of the demo, for the parts that follow
                self.js("act('/api/songs', { do: 'open', name: 'Night drive', unsaved: 'lose' })", True)
            self.test("%s, %s: %d controls pressed, the focus stays on the page" % (page, name, pressed), pressed and not lost, "%d lost it: %s" % (len(lost), lost))

    # Choosing a sound ------------------------------------------------------------------------------

    def sounds(self):
        if self.args.only not in (None, "sid"):
            return
        self.open("sid", "#sounds")
        self.js("if (!$('find').checkVisibility()) $('browse').click()")  # folded away on a tablet
        time.sleep(.5)
        self.js("$('tab-key-sounds').click()")
        for wanted in ("Piano", "Upright Bass"):
            self.js("(() => { const f = $('find'); f.value = %s; f.dispatchEvent(new Event('input', { bubbles: true })); f.focus(); })()" % json.dumps(wanted))
            time.sleep(.6)
            self.key("Down")
            since = self.mark()
            self.key("Enter", 2.5)
            said = self.said(since)
            self.test("choosing %s gives at most 2 messages" % wanted, 1 <= len(said) <= 2, "%d: %s" % (len(said), said[:6]))
        self.js("$$('#sounds-screen input[type=range]').find((e) => e.checkVisibility()).focus()")
        since = self.mark()
        for _ in range(5):
            self.key("Right", .15)
        time.sleep(1)
        said = self.said(since)
        self.test("a fader that is moved is said by itself and not by the page as well", len(said) <= 1, said[:6])

    # The tasks of docs/screen-readers.md --------------------------------------------------------------

    def passing(self):
        """Tab onto an i says its name and nothing of its text. Enter and Space open it, Escape closes it."""
        for page, where in (("sid", "#sounds"), ("band", "#live"), ("looper", "#looper")):
            if self.args.only not in (None, page):
                continue
            self.open(page, where)
            time.sleep(1.8)
            self.js("""(() => { const all = [...document.querySelectorAll('a[href], button, input, select')].filter((e) => e.tabIndex >= 0 && !e.disabled && e.type !== 'radio' && e.checkVisibility());
              all[all.findIndex((e, i) => i > 8 && e.matches('.info')) - 1].focus(); })()""")
            since = self.mark()
            for _ in range(4):
                self.key("Tab", .1)
                if self.js("document.activeElement.matches('.info')"):
                    break
            time.sleep(1)
            root, nodes = self.reader.tree()
            n = self.reader.focus_of(root, nodes)
            words = self.reader.spoken(n) if n else "nothing"
            self.test("%s: Tab onto an i says no more than its name" % page, words.startswith("Help: ") and "description" not in words and "expanded" not in words and not self.said(since), "%s | %s" % (words, self.said(since)))
            for key in ("Enter", "Space"):
                since = self.mark()
                self.key(key, .8)
                self.test("%s: %s reads its text, once" % (page, key), len(self.said(since)) == 1 and self.js("document.activeElement.getAttribute('aria-expanded')") == "true", self.said(since))
                self.key("Escape", .4)
                self.test("%s: Escape closes it and stays there" % page, self.js("document.getElementById('help').hidden && document.activeElement.matches('.info[aria-expanded=false]')"), self.js(AT))

    def patterns(self):
        """Another pattern, and through the views back to the Looper: no loose values, and the heading goes along."""
        self.open("looper", "#looper")
        time.sleep(1.8)
        since = self.mark()
        self.js("$$('[data-do=pattern][aria-pressed=false]').find((e) => e.checkVisibility()).focus()")
        self.key("Enter", 1)
        self.test("looper: another pattern says one thing at most", len(self.said(since)) <= 1, self.said(since))
        for view in ("arranger", "tracker", "looper"):
            self.js("$$('[data-do=view][data-view=%s]').find((e) => e.checkVisibility()).focus()" % view)
            since = self.mark()
            self.key("Enter", 1)
            self.test("looper: the heading of level 1 is that of the %s" % view, self.js(TOPS) == [view.capitalize()], self.js(TOPS))
            self.test("looper: going to the %s says one thing at most" % view, len(self.said(since)) <= 1, self.said(since))

    def skins(self):
        """The two keys that set the skin of every instrument are off once they have done it. The focus stays in the sheet."""
        self.open("band", "#live")
        self.js("void (%s)" % SKIN)
        time.sleep(.4)
        self.key("Right", .4)
        for key in ("skins-band-use", "skins-band-free"):
            self.focus("#" + key)
            self.key("Enter", 1.5)
            self.test("band: #%s has done it" % key, self.js("document.getElementById('%s').matches(':disabled, [aria-disabled=true]')" % key))
            self.test("band: and the focus stays in the Skin sheet", self.js("document.activeElement !== document.body && document.getElementById('skins').contains(document.activeElement)"), self.js(AT))

    def wifi(self, page):
        """Look for networks, a password that is refused, and the right one."""
        self.open(page, "#settings")
        time.sleep(1.8)
        if page == "band":  # it does not look while an instrument plays
            self.js("tell(unitAt(1), 'tune', { what: 'stop' })", True)
            time.sleep(.8)
        self.focus("#wifi-scan")
        since = self.mark()
        self.key("Enter")
        self.words("%s: it is said how many networks were found" % page, since, r"^(\d+ networks?|No network) found$")
        name = self.js("$('networks').querySelector('button').textContent")
        self.focus("#networks button")
        self.key("Enter", .5)
        root, nodes = self.reader.tree()
        n = self.reader.focus_of(root, nodes)
        self.test("%s: the field for the password says for which network" % page, bool(n) and name in n.name and self.js("document.activeElement.id") == "join-pass", n and n.name)
        for password, words, what in (("wrong password", "^The network refused the password$", "a refusal"), ("right password", " has joined %s\\b" % re.escape(name), "that it has joined")):
            self.js("$('join-pass').value = %s" % json.dumps(password))
            since = self.mark()
            self.key("Enter")
            there = self.heard(since, words, 6)
            time.sleep(1.5)
            said = self.said(since)
            self.test("%s: %s is said" % (page, what), there, said)
            self.test("%s: and only that it was joining before" % page, len(said) <= 2 and said[-1:] and re.search(words, said[-1]) and all(w.startswith("Joining ") for w in said[:-1]), said)
            if what == "a refusal":
                self.test("%s: the form is still open, with the focus in the password" % page, self.js("document.activeElement.id === 'join-pass' && $('join').checkVisibility()"), self.js(AT))
            else:
                self.test("%s: and the focus is on the heading of the Wi-Fi" % page, self.js("document.activeElement.id") == "wifi-title", self.js(AT))

    def drops(self, page):
        """A link that is gone for a moment is not said, one that stays away is, and then that it is back."""
        self.open(page, "#settings")
        time.sleep(1.8)
        since = self.mark()
        for _ in range(2):
            self.js("socket.close()")
            time.sleep(2)
        self.test("%s: a short drop of the connection is shown and not said" % page, not self.said(since), self.said(since))
        self.js("window.connects = connect; connect = () => {}; socket.close()")
        time.sleep(3.5)
        self.test("%s: nor one of 3.5 s" % page, not self.said(since) and self.js("$('offline').checkVisibility()"), self.said(since))
        self.test("%s: after 5 s it is said" % page, self.heard(since, "^Lost the connection", 4), self.said(since))
        self.js("connect = window.connects; connect()")
        self.words("%s: and that it is back" % page, since, "^Connected again", 2)
        # An error at the same moment as the loss, or as the return, is heard too
        time.sleep(1.2)
        since = self.mark()
        self.js("connect = () => {}; socket.close()")
        time.sleep(1)
        self.js("toast('Error twelve', true); clearTimeout(lossTimer); sayLoss()")
        time.sleep(.5)
        said = self.said(since)
        self.test("%s: an error at the moment of the loss is said with it" % page, bool(said) and "Error twelve" in said[-1] and "Lost the connection" in said[-1] and ".." not in said[-1], said)
        time.sleep(1.2)
        since = self.mark()
        self.js("toast('Error nine', true); showOffline(false)")
        time.sleep(.5)
        self.test("%s: and one at the moment of the return stays" % page, self.js("$('alarm').textContent") == "Error nine" and any("Error nine" in w for w in self.said(since)), [self.js("$('alarm').textContent"), self.said(since)])
        self.js("connect = window.connects; connect()")
        time.sleep(1)
        self.crowd(page)
        self.kept(page)

    def crowd(self, page):
        """A board without a place for one more page opens the connection and closes it at once."""
        self.open(page, "#settings")
        time.sleep(1.8)
        since = self.mark()
        self.fetch("/__crowd?1")
        self.js("window.notice = []; window.looks = new MutationObserver(() => notice.push(!$('offline').hidden)); looks.observe($('offline'), { attributes: true, attributeFilter: ['hidden'] }); socket.close()")
        time.sleep(12.5)
        seen = self.js("looks.disconnect(); [notice, $('offline').checkVisibility()]")
        away = self.js("fetch('/__crowd?0').then((r) => r.json())", True)
        waits = [round(b - a, 1) for a, b in zip(away, away[1:])]
        self.test("%s: turned away by a full board, the notice stays" % page, seen == [[True], True], seen)
        self.test("%s: and it waits longer each time, up to 4 s" % page, len(waits) == 4 and all(abs(w - o) < .6 for w, o in zip(waits, (1, 2, 4, 4))), waits)
        self.test("%s: and the loss is said once" % page, len(self.said(since)) == 1 and self.said(since)[0].startswith("Lost the connection"), self.said(since))
        self.words("%s: and that it is back when there is a place" % page, since, "^Connected again", 2)

    def kept(self, page):
        """A browser keeps the pages that were left for the Back key. They give up their place on the board, and Back connects again."""
        ask = lambda path: json.loads(urllib.request.urlopen(self.address(page) + path, timeout=5).read().decode())
        watch = "window.kept = true; window.notice = 0; new MutationObserver(() => { if (!$('offline').hidden) notice += 1; }).observe($('offline'), { attributes: true, attributeFilter: ['hidden'] }); 0"
        where, open_ = "#sounds" if page == "sid" else "#settings", []
        self.open(page, where)
        for n in range(7):
            self.reader.web.call("Page.navigate", url=self.address(page) + "?n=%d%s" % (n, where))
            time.sleep(1.5)
            open_.append(ask("__pages")[0])
            self.js(watch)
            if page == "sid" and n == 6:  # with a key of the piano held
                self.js("press('KeyA', 60)")
                time.sleep(.3)
                held = ask("__pages")[1]
        self.reader.web.call("Page.navigate", url=self.address(page) + "?n=7" + where)
        time.sleep(1.5)
        open_.append(ask("__pages")[0])
        self.test("%s: pages that were left hold no place on the board" % page, open_ == [1] * 8, open_)
        if page == "sid":
            self.test("sid: and a key that was held is let go", held == 1 and ask("__pages")[1] == 0, (held, ask("__pages")))
        since = self.mark()
        self.js("history.back()")
        time.sleep(2)
        back = self.js("[window.kept === true, window.notice, !!socket, $('offline').hidden, !document.querySelector('#piano .down'), location.search]")
        self.test("%s: Back brings the kept page, which connects at once and shows no loss" % page, back == [True, 0, True, True, True, "?n=6"] and ask("__pages")[0] == 1, (back, ask("__pages")))
        self.test("%s: and says nothing of it" % page, not self.said(since), self.said(since))
        # Left while it waited for the next try, and back when the board has a place again. Then the board is away once more
        ask("__crowd?1")
        self.js("socket.close()")
        time.sleep(3)  # the words come 5 s after the loss
        self.reader.web.call("Page.navigate", url="about:blank")
        time.sleep(5)
        tried = len(ask("__crowd?0"))
        since = self.mark()
        self.js("history.back()")
        time.sleep(3)
        back = self.js("[window.kept === true, !!socket, $('offline').hidden]")
        self.test("%s: a try that was waiting is not made twice, and no loss is said when it is back at once" % page, tried > 1 and back == [True, True, True] and ask("__pages")[0] == 1 and not self.said(since), (tried, back, ask("__pages"), self.said(since)))
        # Back, and nothing answers any more
        self.reader.web.call("Page.navigate", url="about:blank")
        time.sleep(1)
        ask("__crowd?2")
        since = self.mark()
        self.js("history.back()")
        time.sleep(1)
        begun, limit = self.js("[window.kept === true, !socket, $('offline').hidden]"), time.time() + 7
        while time.time() < limit and self.js("$('offline').hidden"):
            time.sleep(.2)
        self.test("%s: Back to a board that does not answer shows the loss after 5 s" % page, begun == [True, True, True] and time.time() < limit, (begun, round(limit - time.time(), 1)))
        self.test("%s: and says it" % page, self.heard(since, "^Lost the connection", 7), self.said(since))
        ask("__crowd?0")
        self.words("%s: and that it is back" % page, since, "^Connected again", 9)
        self.js("socket.close()")
        time.sleep(2)
        self.test("%s: and it still comes back from a loss after that" % page, self.js("!!socket && $('offline').hidden") and ask("__pages")[0] == 1, ask("__pages"))
        # A page that is loaded while nothing answers a live connection. The first try goes on for 15 s, and the notice does not wait for it
        self.reader.web.call("Page.navigate", url="about:blank")
        time.sleep(1)
        ask("__crowd?2")
        since, limit = self.mark(), time.time() + 8
        self.reader.web.call("Page.navigate", url=self.address(page) + "?gone" + ("#sounds" if page == "sid" else "#live"))
        while time.time() < limit and not self.js("typeof $ === 'function' && !!$('offline') && !$('offline').hidden"):
            time.sleep(.2)
        self.test("%s: a page that gets no connection from the start shows it after 5 s" % page, 1 < limit - time.time() < 4, round(limit - time.time(), 1))
        self.test("%s: and says it then" % page, self.heard(since, "^Lost the connection", 1.5), self.said(since))
        time.sleep(12)  # the first try is over, and the state comes the other way
        said = [w for w in self.said(since) if not w.startswith("Lost the connection")]
        self.test("%s: and does not read out what fills the page meanwhile" % page, self.js("!!state") and not said, said)
        ask("__crowd?0")
        self.words("%s: until it is back" % page, since, "^Connected again", 12)

    def window(self, page, where):
        """Tab goes round in the window that maps a knob, both ways. Escape leaves it."""
        self.open(page, where)
        time.sleep(1.2)
        self.js("$$('.map-key').filter((e) => e.checkVisibility() && e.tabIndex >= 0)[3].focus()")
        came = self.js(AT)
        self.key("Enter", .6)
        inside = "!$('mapper').hidden && $('mapper').contains(document.activeElement)"
        for key in ("Tab", "Shift+Tab"):
            at = []
            for _ in range(self.js("$$('button, input, select', $('mapper')).filter((e) => e.checkVisibility()).length") * 2 + 2):
                self.key(key, .12)
                at.append(self.js(inside))
            self.test("%s: %s stays in the window that maps a knob" % (page, key), len(at) > 4 and all(at), self.js(AT))
        self.key("Escape", .5)
        self.test("%s: Escape closes it, back on the knob" % page, self.js("$('mapper').hidden") and self.js(AT) == came, self.js(AT))

    def sounds_said(self):
        """The list of sounds: the kind is said when it is another one, and how many notes only once."""
        self.open("sid", "#sounds")
        time.sleep(1.8)
        if self.js("!$('sound-list').checkVisibility()"):
            self.js("$('browse').click()")
            time.sleep(.5)
        self.js("$('tab-key-sounds').click()")
        time.sleep(.4)
        self.js("$$('#sound-list .pick').find((e) => e.tabIndex === 0).focus()")
        self.key("Home", .4)
        kinds, texts = [], []
        for _ in range(12):
            kind = self.js("document.activeElement.closest('li').dataset.kind")
            root, nodes = self.reader.tree()
            n = self.reader.focus_of(root, nodes)
            kinds.append(kind)
            texts.append(self.reader.spoken(n))
            self.key("Down", .15)
        again = [w for k, before, w in zip(kinds[1:], kinds, texts[1:]) if (k + ". " in w) != (k != before)]
        self.test("sounds: the kind is said when it is another one", len(set(kinds)) > 1 and not again, again[:3])
        notes = [w for w in texts if len(re.findall(r"\b(?:\d+|one|two|three) notes?\b", w, re.I)) > 1]
        self.test("sounds: how many notes is said once", not notes, notes[:2])

    def unknown_length(self):
        """A tune whose length is not known plays on, and the live connection with it. The mock once stopped there."""
        self.open("band", "#live")
        time.sleep(1.5)
        self.js("tell(unitAt(1), 'tune', { what: 'play', tune: 4 })", True)
        time.sleep(1.5)
        before = self.js("state.system.uptime")
        time.sleep(4)
        self.test("band: with a tune of unknown length the board still tells its state", self.js("state.system.uptime") - before >= 3, [before, self.js("state.system.uptime")])

    def writing(self):
        """Letters write notes from anywhere on the Looper or, set under Assistance, only in the steps."""
        notes = "JSON.stringify(copyNow().events)"
        for value, first, second in (("anywhere", "z", "x"), ("steps", "c", "v")):  # others, as the same note again changes nothing
            self.open("looper", "#settings")
            self.choose("steps", value)
            for view, cell in (("looper", ".loop-sheet [tabindex='0']"), ("tracker", ".trk-body [tabindex='0']")):
                self.open("looper", "#" + view)
                time.sleep(2)
                self.key("Escape")
                self.focus("[data-do=metronome]")
                was, row = self.js(notes), self.js("cursor.row")
                self.key(first, 1)
                self.test("Letters write notes, %s: a letter on a key of the %s %s" % (value, view, "writes" if value == "anywhere" else "does nothing"), (self.js(notes) != was) == (value == "anywhere"))
                self.key("Down")
                self.test("and an arrow moves the cursor", self.js("cursor.row") != row, self.js("cursor.row"))
                self.focus(cell)
                was = self.js(notes)
                self.key(second, 1)
                self.test("and in the steps it writes", self.js(notes) != was)
        self.open("looper", "#settings")
        self.choose("steps", "anywhere")

    def unasked(self):
        """What a scan shows later, without anybody pressing Scan now, is not said. Out of the band and in again."""
        self.open("band", "#live")
        time.sleep(1.8)
        self.focus("#scan")
        since = self.mark()
        self.key("Enter")
        self.heard(since, "found|wants to join")
        time.sleep(1)
        place, gone = self.js("(() => { const u = units().find((one) => one.kind === 'sid'); return [u.place, u.id]; })()")
        self.js("cards.get(%d).card.querySelector('.links').lastElementChild.focus()" % place)
        self.key("Enter", .5)
        self.focus("#ask-yes")
        since = self.mark()
        self.key("Enter")
        time.sleep(4)
        said = self.said(since)
        there = "units().find((one) => one.id === '%s')" % gone
        self.test("band: Remove takes the SID out of the band", not self.js("!!" + there))
        self.test("band: after Remove no scan is said that nobody asked for", not any("found" in w or "nearby" in w or "wants to join" in w for w in said), said)
        since = self.mark()
        self.js("document.querySelector('#near [data-id=\"%s\"] button').click()" % gone)
        self.test("band: a SID that is added again joins", self.heard(since, "has joined as instrument", 20), self.said(since))
        time.sleep(1)
        self.test("band: and has the keys for its tunes", self.js("cards.get(%s.place).play.checkVisibility()" % there))

    def song_stops(self):
        since = self.mark()
        self.open("looper", "#looper")
        time.sleep(2.3)
        self.test("looper: opening it says nothing", not self.said(since), self.said(since))
        self.js("$$('[data-do=songPlay]')[0].focus()")
        self.key("Enter", 2.5)
        since = self.mark()
        for key in ("songStop", "halt"):
            self.js("$$('[data-do=%s]')[0].focus()" % key)
            self.key("Enter", 1.5)
            self.test("looper: %s keeps the focus" % key, self.js("document.activeElement.dataset.do") == key, self.js(AT))
        self.test("looper: and no step is said after them", not any("step" in w for w in self.said(since)), self.said(since))
        self.js("$$('[data-box=rows]')[0].focus()")
        since = self.mark()
        self.key("Down", .8)
        cell = self.js("document.activeElement.getAttribute('aria-label') || ''")
        self.test("looper: a cell of the steps says its step first, and nothing else says it too", re.match(r"(Bar 1, beat )?1\.2, ", cell) and not self.said(since), (cell, self.said(since)))

    def tasks(self):
        self.passing()
        for page, where in (("sid", "#sounds"), ("band", "#live")):
            if self.args.only in (None, page):
                self.wifi(page)
                self.drops(page)
                self.window(page, where)
        if self.args.only in (None, "sid"):
            self.sounds_said()
        if self.args.only in (None, "band"):
            self.unknown_length()
            self.skins()
        if self.args.only in (None, "looper"):
            self.patterns()
            self.writing()
            self.song_stops()
        if self.args.only in (None, "band"):
            self.band()
        if self.args.only in (None, "sid"):
            self.sid()

    def tempo(self):
        """A number is typed into the tempo. Enter leaves the focus there, Tab goes to the next control."""
        self.open("band", "#live")
        self.focus("#tempo-type")
        self.js("$('tempo-type').select()")
        for key in ("9", "7"):
            self.key(key, .1)
        self.key("Enter", 1)
        self.test("Enter in the tempo takes it and stays there", self.js("document.activeElement.id === 'tempo-type' && state.clock.tempo === 9700"), self.js(AT))
        self.key("Tab", .5)
        self.test("Tab goes on to the next key", self.js("document.activeElement.id") == "faster", self.js(AT))
        self.key("Enter", 1)
        self.test("which stays under the focus", self.js("document.activeElement.id === 'faster' && state.clock.tempo === 9800"), self.js(AT))

    def band(self):
        self.tempo()
        self.open("band", "#live")
        self.fetch("/__free?0")
        time.sleep(1.5)
        self.focus("#scan")
        since = self.mark()
        self.key("Enter")
        self.heard(since, "found|wants to join")
        time.sleep(.5)
        self.test("with nobody nearby Scan now says who wants to join", any("Drums 00F2 wants to join" in w for w in self.said(since)) and not any("No instruments found" in w for w in self.said(since)), self.said(since))
        time.sleep(15)
        since = self.mark()
        self.fetch("/__free")
        self.test("what turns up nearby is said", self.heard(since, "nearby"), self.said(since))
        since = self.mark()
        self.focus("#scan")
        self.key("Enter", 1)
        self.test("Scan now keeps the focus while it looks", "#scan" in self.js(AT), self.js(AT))
        self.test("and says what it found", self.heard(since, r"^\d+ instruments? found", 20), self.said(since))
        since = self.mark()
        name = self.js("$('near').querySelector('button').getAttribute('aria-label')")
        self.focus("#near button")
        self.key("Enter")
        self.test(name + ": it is said who has joined", self.heard(since, r"has joined as instrument \d", 20), self.said(since))
        time.sleep(.6)
        self.test("and the focus is on its card", bool(self.js("!!document.activeElement.closest('#units .unit')")), self.js(AT))
        since = self.mark()
        self.fetch("/__here?2,0")
        time.sleep(3)
        self.test("an instrument that is away for 3 s is not said", not self.said(since), self.said(since))
        self.test("after 5 s it is", self.heard(since, "has gone", 8), self.said(since))
        since = self.mark()
        self.fetch("/__here?2,1")
        self.test("and that it is back", self.heard(since, "is back", 8), self.said(since))
        chosen = "state.band.chosen"
        self.js("$$('#units .number')[0].click()")
        time.sleep(.8)
        self.focus("nav a")
        since = self.mark()
        self.key("2", .8)
        self.test("a digit chooses an instrument from anywhere on Live", self.js(chosen) == 2, self.js(chosen))
        self.test("and says so", self.heard(since, "^You play", 3), self.said(since))
        self.guide()
        self.offer("band", "#live")
        self.name()
        self.at_once()
        self.band_plays()
        self.unasked()

    def name(self):
        """Enter leaves the field, so that what is typed next is no part of the name."""
        self.open("band", "#live")
        time.sleep(1)
        self.js("$$('#units .number')[0].click()")
        time.sleep(.8)
        for key in ("Enter", "Escape"):
            self.focus("#units .name")
            self.js("document.activeElement.select()")
            self.key("x" if key == "Enter" else "y", .1)
            self.key(key, 1)
            self.test("%s leaves the name for its card" % key, self.js("!document.activeElement.matches('.name') && !!document.activeElement.closest('#units .unit')"), self.js(AT))
            self.test("and the name is x", self.js("[units()[0].name, $$('#units .name')[0].value]") == ["x", "x"], self.js("units()[0].name"))
            self.test("nothing else was pressed", self.js("state.band.chosen") == 1)
        self.key("2", 1)
        self.test("and a digit after it chooses", self.js("units()[0].name + ' ' + state.band.chosen") == "x 2", self.js("units()[0].name + ' ' + state.band.chosen"))

    def at_once(self):
        """Results and errors at the same moment: no error is lost."""
        since = self.mark()
        self.js("say('Error one', true); say('Saved'); say('Error two', true)")
        time.sleep(2.5)
        said = " / ".join(self.said(since))
        self.test("two errors and a result at the same moment are all said", all(w in said for w in ("Error one", "Error two", "Saved")), said)
        since = self.mark()
        self.js("hush = () => true; say('Error three', true); say('Error four', true); say('Kept')")
        time.sleep(.8)
        self.test("nothing is said while it has to be silent", not self.said(since), self.said(since))
        self.js("hush = () => false")
        time.sleep(1.5)
        said = " / ".join(self.said(since))
        self.test("and afterwards no error is missing", all(w in said for w in ("Error three", "Error four", "Kept")), said)

    def words(self, name, since, words, most=1):
        """It is said, and not more than that."""
        there = self.heard(since, words, 6)
        time.sleep(.8)
        said = self.said(since)
        self.test(name, there and len(said) <= most, said)

    def steps(self, selector):
        """Each press of an arrow moves a fader by one step, and its words are those of its value."""
        self.focus(selector)
        at = [self.js("Number(document.activeElement.value)")]
        for key in ("Down", "Down", "Down", "Up", "Up"):
            self.key(key, .15)
            at.append(self.js("Number(document.activeElement.value)"))
        self.test("%s: a press of an arrow is one step" % selector, [b - a for a, b in zip(at, at[1:])] == [-1, -1, -1, 1, 1], at)
        self.test("%s: and it has words for its value" % selector, bool(re.search(r"\d", self.js("document.activeElement.getAttribute('aria-valuetext')") or "")))

    def click(self, x, y):
        for what in ("mouseMoved", "mousePressed", "mouseReleased"):
            self.reader.web.call("Input.dispatchMouseEvent", type=what, x=x, y=y, button="none" if what == "mouseMoved" else "left", clickCount=1)
        time.sleep(.4)

    def keyboard(self, page):
        since = self.mark()
        self.fetch("/__plug?0")
        self.words("%s: that the keyboard is unplugged is said" % page, since, "is unplugged$")
        since = self.mark()
        self.fetch("/__plug?1")
        self.words("%s: and that it is connected" % page, since, "is connected$")

    def lamps(self, page):
        self.js("window.lampsThen = null; { const was = showOffline; window.showOffline = (on) => { was(on); if (on) window.lampsThen = $$('.lamps li').map((e) => e.textContent + (e.classList.contains('on') ? ' lit' : '')); }; }")
        self.js("socket.close()")
        time.sleep(.5)
        lamps = self.js("window.lampsThen")
        self.test("%s: without a connection no lamp says that something is connected" % page, bool(lamps) and all("not known" in w and "lit" not in w for w in lamps), lamps)
        time.sleep(3)

    def go(self, page, name):
        """To another screen with the link at the top: what stands there is no news."""
        self.focus("nav a[href='#%s']" % name)
        since = self.mark()
        self.key("Enter", 2.2)
        said = self.said(since)
        self.test("%s: going to %s says nothing by itself" % (page, name), not said, said)

    def sid_plays(self):
        self.open("sid", "#play")
        time.sleep(1.8)
        self.js("$$('#tunes .tune').find((e) => !e.closest('tr.playing')).focus()")
        title = self.js("document.activeElement.textContent")
        since = self.mark()
        self.key("Enter")
        self.words("Enter on a tune says which one plays, once", since, "^Plays " + re.escape(title) + "$")
        self.test("and its key is the current one, alone", self.js("$$('#tunes .tune[aria-current=true]').map((e) => e.textContent)") == [title])
        for selector, words in (("#toggle", "^Paused, " + re.escape(title)), ("#toggle", "^Plays " + re.escape(title)), ("#next", "^Plays "), ("#stop", "^Stopped$")):
            self.focus(selector)
            since = self.mark()
            self.key("Enter")
            self.words("%s says what is so then" % selector, since, words)
        since = self.mark()
        self.js("post('/api/player', { do: 'next' })", True)
        time.sleep(2)
        self.test("a tune that starts in another way is not said", not self.said(since), self.said(since))
        self.steps("#volume")
        self.focus("#search")
        since = self.mark()
        for key in ("e", "Backspace", "e"):
            self.key(key, .1)
        self.words("a search of the tunes says how many", since, r"^(\d+ tunes?|No tune) found$")
        self.go("sid", "midi")
        since = self.mark()
        self.fetch("/__midi?90,60,100;80,60,0")
        self.words("Stopped by a key is said on every screen", since, "^Stopped by a key$")
        self.go("sid", "sounds")
        self.keyboard("sid")
        self.lamps("sid")
        self.low()
        self.open("sid", "#setup")
        self.focus("#setup-leave")
        self.key("Enter", .8)
        self.test("Go on without Wi-Fi leaves the focus on the page", bool(self.js(AT)), "lost")

    def low(self):
        """A window as low as a laptop leaves it: the key that folds the panel is not over the logo."""
        size = lambda w, h: self.reader.web.call("Emulation.setDeviceMetricsOverride", width=w, height=h, deviceScaleFactor=1, mobile=False)
        size(1366, 590)
        time.sleep(.5)
        key, logo = "JSON.stringify($('browse').getBoundingClientRect())", "document.querySelector('.mark').getBoundingClientRect().bottom"
        for name in ("open", "folded"):
            self.test("1366x590, panel %s: its key is under the header" % name, self.js("$('browse').getBoundingClientRect().top >= " + logo), self.js(key))
            self.js("$('browse').click()")
            time.sleep(.4)
        size(self.args.width, self.args.height)

    def band_plays(self):
        self.open("band", "#live")
        time.sleep(1.8)
        for words in ("^Paused on ", " plays ", "^Paused on "):
            self.focus("#units .tune-box .pair .key")
            since = self.mark()
            self.key("Enter")
            self.words("band: the key of the tune says %s" % words.strip("^ "), since, words)
        self.focus("#units .tune-name")
        self.test("band: the key that opens the tunes says that they are closed", self.js("document.activeElement.getAttribute('aria-expanded')") == "false")
        self.key("Enter", 1.5)
        self.test("band: it opens them and the focus goes there", self.js("$$('#units .tune-name')[0].getAttribute('aria-expanded') === 'true' && $$('#units .unit-tunes')[0].contains(document.activeElement)"), self.js(AT))
        self.focus(".tune-list li:nth-child(2) button")
        title = self.js("document.activeElement.querySelector('b').textContent")
        since = self.mark()
        self.key("Enter")
        self.words("band: Enter on a tune says which one plays, once", since, " plays " + re.escape(title) + "$")
        self.focus("#units .unit-tunes input")
        since = self.mark()
        self.key("e")
        self.words("band: a search of the tunes says how many", since, r"^\d+ tunes? found")
        self.steps("[id^=volume-]")
        place = self.js("Number(document.activeElement.id.slice(7))")
        self.fetch("/__here?%d,0" % place)
        time.sleep(.8)
        self.js("document.activeElement.scrollIntoView({ block: 'center' })")
        volume = "$('volume-%d').value" % place
        value, at = self.js(volume), self.js("(() => { const r = document.activeElement.getBoundingClientRect(); return [r.left + 12, r.top + r.height / 2]; })()")
        self.click(*at)
        self.test("the volume of an instrument that has gone takes no click", self.js(volume) == value, "%s and not %s" % (self.js(volume), value))
        self.fetch("/__here?%d,1" % place)
        time.sleep(1.5)
        self.go("band", "knobs")
        self.go("band", "live")
        self.keyboard("band")
        self.lamps("band")
        name = self.js("$$('#units .unit-group')[0].getAttribute('aria-label')")
        self.js("$$('#units .unit')[0].querySelector('.links').lastElementChild.focus()")
        self.key("Enter", .5)
        root, nodes = self.reader.tree()
        named = [n.name for n in nodes if n.role == "dialog" and not n.ignored]
        self.test("the question to remove one has its words as its name", "Remove %s from the band?" % name in named, named)
        self.focus("#ask-yes")
        since = self.mark()
        self.key("Enter")
        self.words("that it is out of the band is said", since, name + " is out of the band")
        self.test("and the focus is not on the next one", self.js("document.activeElement.id") == "plays", self.js(AT))

    def sid(self):
        self.sid_plays()
        self.open("sid", "#play")
        self.guide()
        self.offer("sid", "#play")
        self.open("sid", "#sounds")
        time.sleep(1)
        for key, wanted in (("Enter", "abc"), ("Escape", None)):
            self.js("void ask('Name', { value: 'abc', yes: 'Save' }).then((r) => { window.answer = r; })")
            time.sleep(.3)
            self.key(key, .4)
            self.test("%s in the field of a question %s" % (key, "takes what is typed" if wanted else "cancels"), self.js("answer") == wanted, self.js("answer"))
        since = self.mark()
        self.js("$$('#sounds-screen .info').find((e) => e.checkVisibility()).focus()")
        time.sleep(1)
        self.test("an i that is reached says no more than its name", not self.said(since), self.said(since))
        self.key("Enter", .8)
        self.test("and its text when it is pressed", len(self.said(since)) == 1, self.said(since))
        self.focus("nav a")

    def guide(self):
        """The sheet and a tour: the focus goes to the words, Tab stays inside, and afterwards it is on the page."""
        there = "document.getElementById('guide-sheet').matches(':popover-open')"
        self.focus("#guide-key")
        self.key("Enter", .5)
        self.test("Guide puts the focus into its sheet", self.js("document.getElementById('guide-sheet').contains(document.activeElement)"), self.js(AT))
        self.focus("#guide-sheet .guide-pick")
        self.key("Escape", .5)
        self.test("Escape closes it, back on the key", not self.js(there) and self.js("document.activeElement.id") == "guide-key", self.js(AT))
        self.key("Enter", .5)
        self.js("[...document.querySelectorAll('#guide-sheet button')].pop().focus()")
        self.key("Tab", .5)
        self.test("it does not stay open behind who leaves it with Tab", not self.js(there) and self.js(AT), self.js(AT))
        self.focus("#guide-key")
        self.key("Enter", .5)
        self.focus("#guide-sheet .guide-pick")
        self.key("Enter", 1)
        inside = "document.getElementById('guide-card').contains(document.activeElement)"
        self.test("the focus is on the heading of the tour", self.js("document.activeElement.id === 'guide-title'"), self.js(AT))
        stays = True
        for _ in range(8):
            self.key("Tab", .05)
            stays = stays and self.js(inside)
        for _ in range(8):
            self.key("Shift+Tab", .05)
            stays = stays and self.js(inside)
        self.test("Tab stays in its card", stays, self.js(AT))
        self.focus("#guide-card .strong")
        self.key("Enter", .5)
        self.test("Next goes to the heading of the next step", self.js("document.activeElement.id === 'guide-title'"), self.js(AT))
        self.key("Escape", .6)
        self.test("Escape ends it and the focus is on the page", bool(self.js(AT)), "lost")

    def offer(self, page, where):
        """The guide on a first visit."""
        for words in ("No, thanks", "Show me around"):
            before, was = self.reader, len(self.reader.said) if self.reader else 0
            self.open(page, where, "localStorage.removeItem('quantumsid-guide-offered');")
            was = was if self.reader is before else 0
            time.sleep(2.5)
            if not self.js("!!document.querySelector('#guide-offer:not([hidden])')"):
                self.test("%s: the guide is offered on a first visit" % page, False, "no offer")
                continue
            said = [w for t, how, w in self.reader.said[was:] if "New here?" in w and w.startswith("The page of ")]
            self.test("%s: a first visit says once what the page is and that there is a guide" % page, len(said) == 1, said)
            self.js("$$('#guide-offer button').find((b) => b.textContent === %s).focus()" % json.dumps(words))
            self.key("Enter", .8)
            if words[0] == "S":
                self.key("Escape", .6)
            self.test("%s: after %s the focus is on the page" % (page, words), bool(self.js(AT)), "lost")

    # Assistance ------------------------------------------------------------------------------------

    def assist(self):
        for page in ("sid", "band"):
            if self.args.only not in (None, page):
                continue
            wanted = ["spoken", "letters", "tabs"] if page == "sid" else ["spoken", "digits", "steps", "tabs", "speech", "hear", "ear", "words", "tones"]
            first = {"spoken": "all", "letters": "anywhere", "digits": "anywhere", "steps": "anywhere", "tabs": "off", "speech": "normal", "hear": "off", "ear": "off", "words": "off", "tones": "off"}
            self.open(page, "#settings")
            shown = self.js("$$('#assist fieldset').filter((f) => f.checkVisibility()).map((f) => f.querySelector('input:checked').name.slice(7) + ' ' + f.querySelector('input:checked').value)")
            self.test("%s: Assistance has its settings, all as before" % page, shown == ["%s %s" % (n, first[n]) for n in wanted], shown)
            self.test("%s: each has a line of help" % page, self.js("$$('#assist fieldset').every((f) => $(f.getAttribute('aria-describedby')).textContent.length > 20)"))
            self.test("%s: which comes before the choices" % page, self.js("$$('#assist fieldset').every((f) => $(f.getAttribute('aria-describedby')).compareDocumentPosition(f.querySelector('input')) & 4)"))
            if page == "sid":
                self.letters()
                self.results()
            else:
                self.digits()
                self.spoken()
            self.tabs(page, "#sounds" if page == "sid" else "#live")
            self.open(page, "#settings")
            for name in wanted:  # back, as they were
                self.choose(name, first[name])
            self.open(page, "#settings", FORGETS)
            self.choose("tabs", "on")
            self.test("%s: a browser that keeps nothing takes the choice too" % page, self.js("assist('tabs')") == "on")
            self.open(page, "#settings", FORGETS)
            self.test("%s: and is as before after a reload" % page, self.js("assist('tabs')") == "off")
            bad = [w for t, how, w in self.reader.said if how == "fault in the page"]
            self.test("%s: without a fault in the page" % page, not bad, bad)

    def choose(self, name, value):
        """With the keys, as somebody does who can not see the page."""
        self.js("document.querySelector('#assist input[name=assist-%s]:checked').focus()" % name)
        for _ in range(3):
            if self.js("assist('%s')" % name) == value:
                return
            self.key("Down", .2)
        raise RuntimeError("%s does not go to %s" % (name, value))

    def letters(self):
        count = "(() => { const was = press; window.presses = 0; window.press = (...a) => { window.presses++; return was(...a); }; })()"
        for value, wanted in (("anywhere", 1), ("piano", 0)):
            self.open("sid", "#settings")
            self.choose("letters", value)
            self.open("sid", "#sounds")  # the choice lasts over a reload
            self.js(count)
            self.focus("nav a")
            self.key("a")
            self.test("Letters play notes, %s: A on a link plays %d notes" % (value, wanted), self.js("presses") == wanted, self.js("presses"))
            folded = "document.getElementById('browse-box').checkVisibility()"
            before = self.js(folded)
            self.key("b")
            self.test("and B %s the list" % ("folds" if wanted else "leaves"), (self.js(folded) != before) == bool(wanted))
            if self.js(folded) != before:
                self.key("b")
            self.focus("#keys-fold")
            for _ in range(2):  # the guide mark of the keys comes first
                self.key("Tab")
            self.test("Tab reaches the piano, which passes the letters on", self.js("document.activeElement.id + ' ' + document.activeElement.getAttribute('role')") == "piano application", self.js(AT))
        self.focus("#piano")
        self.key("a")
        self.test("in the piano A plays", self.js("presses") == 1, self.js("presses"))

    def digits(self):
        self.open("band", "#settings")
        self.choose("digits", "list")
        self.open("band", "#live")
        self.js("$$('#units .number')[0].click()")
        time.sleep(.8)
        self.focus("nav a")
        self.key("2", .8)
        self.test("Digits, only in the list: 2 on a link does nothing", self.js("state.band.chosen") == 1, self.js("state.band.chosen"))
        self.focus("#units .number")
        self.key("2", .8)
        self.test("and chooses in the list", self.js("state.band.chosen") == 2, self.js("state.band.chosen"))

    def results(self):
        """Results only on the SID: what somebody does under Band stays, the keyboard is left out."""
        self.open("sid", "#settings")
        self.choose("spoken", "results")
        time.sleep(1.8)
        since = self.mark()
        self.fetch("/__band?added")
        self.test("Results only on the SID: what comes of Band is said", self.heard(since, "^In the band of", 4), self.said(since))
        self.fetch("/__band?removed")
        time.sleep(1.5)
        since = self.mark()
        self.fetch("/__plug?0")
        time.sleep(3.5)
        self.fetch("/__plug?1")
        time.sleep(1.5)
        self.test("and nothing of the keyboard", not self.said(since), self.said(since))
        self.choose("spoken", "all")

    def spoken(self):
        for value in ("results", "all"):
            self.open("band", "#settings")
            self.choose("spoken", value)
            self.open("band", "#live")
            self.fetch("/__free?0")
            time.sleep(.5)
            since = self.mark()
            self.fetch("/__here?2,0")
            self.fetch("/__free")
            time.sleep(7)
            self.fetch("/__here?2,1")
            time.sleep(1.5)
            said = self.said(since)
            if value == "results":
                self.test("Results only: nothing is said about who comes and goes", not said, said)
                self.js("(() => { const u = units()[2]; return post('/api/band', { do: 'remove', place: u.place, id: u.id }); })()", True)
                time.sleep(2)
                self.test("nor of one that was removed on another page", self.js("units().length") == 2 and not self.said(since), self.said(since))
                since = self.mark()
                self.focus("#unit-next")
                self.key("Enter", 1)
                self.test("but a result is", self.heard(since, "^You play", 3), self.said(since))
            else:
                self.test("With who joins and leaves: nearby, gone and back are said", len(said) == 3, said)

    def tabs(self, page, where):
        counts = {}
        for value in ("off", "on"):
            self.open(page, "#settings")
            self.choose("tabs", value)
            self.open(page, where)
            self.focus("nav a")
            self.key("Tab")
            counts[value] = self.js("""(() => { const all = $$('a[href], button, input, select, [tabindex="0"]').filter((e) => e.tabIndex >= 0 && !e.disabled && e.checkVisibility() && !e.closest('[aria-hidden=true]'));
              const radios = new Set(all.filter((e) => e.type === 'radio').map((e) => e.name)); return all.filter((e) => e.type !== 'radio').length + radios.size; })()""")
        self.test("%s: fewer stops for Tab, %d and not %d" % (page, counts["on"], counts["off"]), counts["on"] < .8 * counts["off"])
        stay = """$$(SMALL_KEYS).filter((e) => e.checkVisibility() && e.tabIndex >= 0 && !e.closest('#sound-list')).map((e) =>
          ($$('[data-map]').some((b) => marks.get(b) === e && (b.disabled || b.querySelector('input:disabled, select:disabled'))) ? 'Off: ' : '') + e.getAttribute('aria-label'))"""
        still = self.js(stay)
        if page == "sid":
            self.open("sid", "#play")
            time.sleep(1)
            self.focus("nav a")
            self.key("Tab")
            still += self.js(stay)
            self.open(page, where)
            self.focus("nav a")
            self.key("Tab")
        off = [w for w in still if w.startswith("Off: ") or w in ("Help: Clock", "Help: Volume and mute")]
        self.test("%s: no small key of a control that is off or of a heading stays" % page, not off, off)
        if self.args.show:
            print("   still a stop: %s" % still)
        # That of a control that is off comes back with it
        lost = self.js("""(() => { const seen = new Set(); for (const c of $$('a[href], button, input, select')) if (!c.matches(SMALL_KEYS) && c.checkVisibility()) { for (const h of helpsNear(c)) seen.add(h); seen.add(mapKeyOf(c)); }
          return $$(SMALL_KEYS).filter((e) => e.checkVisibility() && e.tabIndex < 0 && !e.closest('#sound-list') && !e.dataset.tour && !seen.has(e)).map((e) => e.getAttribute('aria-label')); })()""")
        self.test("%s: everything left out has another way" % page, not lost, lost)
        control = "[id^=volume-]" if page == "band" else "[data-map='field cutoff'] input"
        self.js("$$(%s).find((e) => e.checkVisibility()).focus()" % json.dumps(control))
        here = self.js(AT)
        if page == "sid":
            since = self.mark()
            self.key("Shift+F1", .6)
            self.test("Shift and F1 on the cutoff reads its help", len(self.said(since)) == 1 and self.js("helpOpen?.dataset.help") == "cutoff", self.said(since))
            self.test("and the focus stays there", self.js(AT) == here, self.js(AT))
            self.key("Escape")
        self.js("window.passed = 0; addEventListener('keydown', (e) => { if (e.key === 'F2' && !e.shiftKey) window.passed += 1; })")
        self.key("F2")
        self.test(page + ": F2 alone is left to the Looper", self.js("window.passed") == 1)
        self.key("Shift+F2", .8)
        self.test("%s: F2 opens the window that maps a knob" % page, self.js("!$('mapper').hidden && $('mapper').contains(document.activeElement)"), self.js(AT))
        self.key("Escape", .5)
        self.test("%s: and the focus comes back to the control" % page, self.js(AT) == here, self.js(AT))


def main():
    for out in (sys.stdout, sys.stderr):
        out.reconfigure(encoding="utf-8", errors="replace")
    every = ["names", "press", "sounds", "tasks", "assist"]
    parser = argparse.ArgumentParser(description="the pages without eyes and without a mouse, see the top of this file")
    parser.add_argument("parts", nargs="*", help=", ".join(every) + ". All without one")
    parser.add_argument("--only", choices=sorted(MOCKS))
    parser.add_argument("--width", type=int, default=1280)
    parser.add_argument("--height", type=int, default=900)
    parser.add_argument("--touch", action="store_true")
    parser.add_argument("--show", action="store_true")
    parser.add_argument("--brave")
    parser.add_argument("--folder", default=str(R.FOLDER))
    args = parser.parse_args()
    if set(args.parts) - set(every):
        parser.error("parts are " + ", ".join(every))
    pages = Pages(args)
    try:
        for part in args.parts or every:
            print("== " + part)
            getattr(pages, part)()
            pages.close()
    finally:
        pages.close()
    print("%d passed, %d failed, %d known and open" % (pages.passed, len(pages.faults), len(pages.known)))
    sys.exit(1 if pages.faults else 0)


if __name__ == "__main__":
    main()
