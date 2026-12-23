# skin_keys_test.py
# Description: the Skin sheet with real key presses, on the page of the SID, the Looper and the Arranger
# Status: complete
# Required: Python 3.7 or later, standard library only, an installed Brave, g++ on the PATH for the mock
#           of the Looper
#
# A page test sends its events straight to an element and the browser does nothing by itself with
# them. Here the keys come in through the DevTools protocol like those of a keyboard, so Escape
# closes a dialog only if no script of the page takes it, and a key that the sheet does not want
# goes on to whatever the page does with it. That is how the keys pressed in the sheet once moved
# the cursor of the loop behind it and wrote notes into it.
#
#   python main_board/tools/skin_keys_test.py
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import socket
import subprocess
import sys
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.dirname(os.path.dirname(HERE))
ROOT = os.path.dirname(os.path.dirname(WEB))
SCRATCH = os.path.join(WEB, ".pio", "skin_keys")  # git ignores it
sys.path.insert(0, os.path.join(ROOT, "docs", "manuals", "tools"))
import cdp  # noqa: E402

LOOPS_MOCK = [os.path.join(HERE, "mock_loops.py"), "--demo"]
PAGES = [
    ("SID", [os.path.join(WEB, "tools", "mock_server.py")], "/#play", False),
    ("Looper", LOOPS_MOCK, "/#loops", True),
    ("Arranger", LOOPS_MOCK, "/#arranger", True),
]
KEYS = {"ArrowRight": 39, "ArrowLeft": 37, "ArrowDown": 40, "ArrowUp": 38, "Home": 36, "End": 35,
        "Escape": 27, "Enter": 13, "Delete": 46, "z": 90}
TEXT = {"Enter": "\r", "z": "z"}

# Where the cursor of the loop is and every note of the loops this page has
LOOP = "JSON.stringify([cursor, [...document.querySelectorAll('.loop-row')].map((r) => r.textContent)])"
NOTES = "document.querySelectorAll('.loop-row .note[style*=\"--v\"]').length"
SHEET = "!!document.getElementById('skins')?.open"
FOCUS = "document.activeElement.dataset.pick || document.activeElement.id"
SKIN = "document.documentElement.dataset.skin"

failed = 0


def check(what, good, more=""):
    global failed
    failed += not good
    print("%s %s%s" % ("ok  " if good else "FAIL", what, "" if good else ": %s" % (more,)), flush=True)


def press(browser, key):
    of = dict(key=key, code="KeyZ" if key == "z" else key, windowsVirtualKeyCode=KEYS[key])
    if key in TEXT:
        browser.call("Input.dispatchKeyEvent", type="keyDown", text=TEXT[key], **of)
    else:
        browser.call("Input.dispatchKeyEvent", type="rawKeyDown", **of)
    browser.call("Input.dispatchKeyEvent", type="keyUp", **of)
    time.sleep(0.3)


def said(browser, wanted):
    """What the browser hands a screen reader: name, description and the names of the groups around
    every element of a role, from the accessibility tree"""
    nodes = {n["nodeId"]: n for n in browser.call("Accessibility.getFullAXTree")["nodes"]}

    def value(n, what):
        return n.get(what, {}).get("value", "")
    found = []
    for n in nodes.values():
        if n.get("ignored") or value(n, "role") != wanted:
            continue
        around, up = [], nodes.get(n.get("parentId"))
        while up:
            if not up.get("ignored") and value(up, "role") in ("group", "radiogroup"):
                around.append(value(up, "name"))
            up = nodes.get(up.get("parentId"))
        found.append((value(n, "name"), value(n, "description"), around))
    return found


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def wait_for(ask, seconds):
    end = time.time() + seconds
    while time.time() < end:
        if ask():
            return True
        time.sleep(0.25)
    return False


def answers(url):
    try:
        with urllib.request.urlopen(url, timeout=2) as r:
            return r.status == 200
    except OSError:
        return False


def go_through(name, browser, loops):
    js = browser.js
    js("[...document.querySelectorAll('dialog[open]')].forEach((d) => d.close())")
    js("document.getElementById('skin-key').focus()")
    press(browser, "Enter")
    check(name + ": Enter on the Skin key opens the sheet, with the focus on the picked skin",
          js(SHEET) and js(FOCUS) == js(SKIN), js(FOCUS))
    around = [a for _, _, a in said(browser, "radio") if "Skin" in a]
    check(name + ": a screen reader is told that the last four are for colour blind eyes",
          len(around) == 17 and around == [["Skin"]] * 13 + [["For colour blind eyes", "Skin"]] * 4, around)
    about = [d for n, d, _ in said(browser, "dialog") if n == "Skin"]
    check(name + ": and that a pick shows at once", len(about) == 1 and "at once, there is no OK" in about[0], about)
    if loops:
        check(name + ": the loop behind the sheet has notes", js(NOTES) > 0)
    before = js(LOOP) if loops else None
    first = js(SKIN)
    press(browser, "ArrowRight")
    second = js(SKIN)
    check(name + ": an arrow key picks the next skin", second != first and js(FOCUS) == second, second)
    moved = ["ArrowRight"] if loops and js(LOOP) != before else []
    for key in ("End", "ArrowDown", "ArrowUp", "ArrowLeft", "Home"):
        press(browser, key)
        if loops and js(LOOP) != before:  # after each one, as Home takes the cursor back to where it began
            moved.append(key)
    check(name + ": Home picks the first one", js(SKIN) == "default" and js(FOCUS) == "default", js(SKIN))
    if loops:
        check(name + ": those keys leave the cursor of the loop where it is", not moved, " ".join(moved))
        before = js(LOOP)
        press(browser, "z")
        press(browser, "Delete")
        press(browser, "z")
        check(name + ": letters and Delete change nothing in the loop", js(LOOP) == before)
    press(browser, "Escape")
    check(name + ": Escape closes the sheet and the Skin key has the focus",
          not js(SHEET) and js(FOCUS) == "skin-key", js(FOCUS))
    key = [d for n, d, _ in said(browser, "button") if n == "Skin"]
    check(name + ": the Skin key says which one is shown now", key == ["Now Default"], key)
    if loops:  # or the two checks above would pass on a page that has no loop to change
        js("document.activeElement.blur()")
        now = js(LOOP)
        press(browser, "z")
        check(name + ": with the sheet closed the same letter writes a note", js(LOOP) != now)


def main():
    os.makedirs(SCRATCH, exist_ok=True)
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1", PYTHONUTF8="1", TMP=SCRATCH, TEMP=SCRATCH)
    for name, mock, path, loops in PAGES:
        port = free_port()
        base = "http://localhost:%d" % port
        server = subprocess.Popen([sys.executable, mock[0], "--port", str(port)] + mock[1:], env=env, stdin=subprocess.DEVNULL,
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            if not wait_for(lambda: answers(base + "/"), 120):  # the mock of the Looper builds its program first
                check(name + ": the mock answers", False, base)
                continue
            with cdp.Browser(SCRATCH) as browser:
                browser.size(1920, 1080)
                browser.call("Emulation.setFocusEmulationEnabled", enabled=True)
                browser.go(base + path)
                ready = "!!document.getElementById('skin-key')" + (" && document.querySelectorAll('.loop-row').length > 0" if loops else "")
                if not wait_for(lambda: browser.js(ready), 20):
                    check(name + ": the page is there", False, path)
                    continue
                if loops:
                    check(name + ": it is the view to test", browser.js("view") == name.lower(), browser.js("view"))
                go_through(name, browser, loops)
        finally:
            server.kill()  # the one started above, by its own process
            server.wait()
    print("%d failed" % failed if failed else "all passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
