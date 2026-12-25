#!/usr/bin/env python3
# page_heap_test.py
# Description: PC tests of page_heap.py: which board it restarts and when it refuses to, and that a
#              browser it can not talk to does not stay open
# Status: complete
# Required: Python 3.7 or later, standard library only
#
#   python tools/bench/page_heap_test.py
#
# No board, no serial port and no browser is used: the answers of the board, esptool and the browser
# are made up here.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import copy
import io
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = Path(HERE).parents[1]
sys.path.insert(0, HERE)
import page_heap as P  # noqa: E402

MAC = "aa:bb:cc:00:12:ff"  # of the chip. Its network has the next one, which ends in 12:00
UNIT = dict(name="SID", here=True, players=[], tune=dict(phase="paused"))
STATE = dict(type="state", clock=dict(running=False), wifi=dict(hotspotName="QuantumBand-1200"), band=dict(units=[UNIT]),
             loops=dict(tracks=[None, dict(state="stopped"), dict(state="empty")], song=dict(playing=False)))
STATS = dict(board=dict(uptime=9, playing=False))
failed = []


def check(what, got, want):
    print("%s %s: %s" % ("ok  " if got == want else "FAIL", what, got))
    if got != want:
        failed.append(what)


def attempt(state=STATE, figures=STATS, mac=MAC, anyway=False, later=None, chip="esp32s3"):
    """What restart() said when it refused, "" if it went through, and how often esptool ran"""
    ran, asked = [], []

    def ask(_, what):
        asked.append(what)
        return (later if later and len(asked) > 4 else state) if what == "state" else figures

    def run(command, **_):
        ran.append(command)
        if chip is None or command[command.index("--chip") + 1] not in ("auto", chip):  # it leaves the board in its bootloader then
            return subprocess.CompletedProcess(command, 2, "A fatal error occurred: no such chip")
        return subprocess.CompletedProcess(command, 0, "esptool.py v4\nMAC: %s\nHard resetting" % mac if mac else "nothing")

    P.ask, P.subprocess.run = ask, run
    P.glob.glob, P.os.path.exists = lambda _: ["esptool.py"], lambda _: True
    try:
        P.restart("PORT", "board", anyway)
        return "", len(ran)
    except SystemExit as e:
        return str(e), len(ran)


def with_change(change):
    state = copy.deepcopy(STATE)
    change(state)
    return state


def restarts():
    check("the main board at rest", attempt(), ("", 1))
    said, ran = attempt(mac="aa:bb:cc:00:12:01")
    check("another board on that port is noticed", ("is not the main board" in said, ran), (True, 1))
    said, ran = attempt(mac="aa:bb:cc:00:12:01", chip="esp32")
    check("another kind of chip starts again too", ("is not the main board" in said, ran), (True, 1))
    said, ran = attempt(chip=None)
    check("when esptool fails it says what to do", ("reset key" in said and "fatal error" in said, ran), (True, 1))
    check("an answer without an address counts as another board", "is not the main board" in attempt(mac="")[0], True)

    # In all of these esptool must not even run, since that restarts the board
    def in_use(what, state=STATE, figures=STATS, word="", **more):
        said, ran = attempt(state, figures, **more)
        check(what, (said.startswith("no restart: ") and word in said, ran), (True, 0))

    in_use("no answer", None, word="does not answer")
    in_use("no figures", figures=None, word="does not answer")
    in_use("a SID answers", with_change(lambda s: s["wifi"].update(hotspotName="QuantumSID-1200")), word="not a main board")
    clock = with_change(lambda s: s["clock"].update(running=True))
    in_use("the clock runs", clock, word="the clock runs")
    in_use("the clock starts while it looks", later=clock, word="the clock runs")
    in_use("the song plays", with_change(lambda s: s["loops"]["song"].update(playing=True)), word="the song plays")
    in_use("a loop waits for its take", with_change(lambda s: s["loops"]["tracks"][1].update(state="armed")), word="a loop")
    in_use("somebody plays the SID", with_change(lambda s: s["band"]["units"][0].update(players=["keyboard"])), word="SID is being played")
    in_use("a tune plays", with_change(lambda s: s["band"]["units"][0].update(tune=dict(phase="playing"))), word="plays a tune")
    in_use("a key is only held", figures=dict(board=dict(playing=True)), word="holds a key")
    check("told to, it restarts all the same", attempt(clock, anyway=True), ("", 1))
    check("but never another board", attempt(clock, mac="aa:bb:cc:00:12:01", anyway=True)[1], 1)
    check("nor without knowing which one", attempt(None, anyway=True)[1], 0)
    check("an instrument that is away does not count",
          attempt(with_change(lambda s: s["band"]["units"][0].update(here=False, players=["tune"], tune=None))), ("", 1))
    check("firmware that does not tell about held keys", attempt(figures=dict(board={})), ("", 1))


class Clock:
    """Nobody has to wait for the 3 s that the script looks"""
    now = 0

    def time(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds


class Brave:
    """In place of the process of a browser"""
    last = None

    def __init__(self, *_, **__):
        self.open, Brave.last = True, self

    def kill(self):
        self.open = False

    def wait(self):
        pass


def browsers():
    folder = ROOT / ".claude" / "scratch" / "page_heap" / "test"
    P.subprocess.Popen = Brave
    P.urllib.request.urlopen = lambda *_, **__: io.BytesIO(json.dumps([dict(type="page", webSocketDebuggerUrl="ws://x/y")]).encode())

    class Deaf:
        def __init__(self, *_):
            pass

        def call(self, method, **_):
            raise RuntimeError(method + " had no answer")

    def refuses(*_):
        raise ConnectionRefusedError

    for what, socket in (("the first call has no answer", Deaf), ("no connection", refuses)):
        P.R.Socket = socket
        try:
            P.Browser(folder, "brave")
            check(what, "no error", "an error")
        except (RuntimeError, OSError):
            check("%s, and the browser is closed" % what, Brave.last.open, False)
    shutil.rmtree(str(folder), ignore_errors=True)


if __name__ == "__main__":
    exists, listed, P.time = os.path.exists, P.glob.glob, Clock()
    restarts()
    os.path.exists, P.glob.glob = exists, listed
    browsers()
    print("%d failed" % len(failed) if failed else "all passed")
    sys.exit(1 if failed else 0)
