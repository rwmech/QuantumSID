#!/usr/bin/env python3
# mock_main.py
# Description: serves the page of the main board on this PC with a made-up band, to work without boards
# Status: complete for live playing
# Required: Python 3.7 or later, standard library only, tools/web_parts.py
#
#   python main_board/tools/mock_main.py   then open http://localhost:8081
#   --port 8090         another port
#   --empty             nobody is in the band yet, one is nearby and one wants to join
#   --alone             nobody at all
#   --no-keyboard       nothing in the USB port
#   --first-start       no Wi-Fi chosen yet: the setup opens by itself
#   --old-units         units that tell neither volume, mute, voices nor who plays
#   --frozen            a clock that stands still and made-up values that never change, so that
#                       the screenshots of docs/manuals come out the same on every build
#
# The made-up keyboard and the units can be worked from the address bar or a script:
#   /__midi?b0,74,64;90,60,100   sends these messages, as if it had
#   /__plug?0                    unplugs it, 1 plugs it in
#   /__here?2,0                  the unit at place 2 goes away, 1 brings it back
#   /__is?2,elsewhere            how it is: away, here, joining, late or elsewhere
#   /__near                      another unit wants to join
#   /__gear                      a free MIDI bridge is nearby, with the name of its gear
#   /__pads?1                    pads are plugged into the port of the SID, 0 takes them out again
#   /__free                      another free unit is nearby, /__free?0 takes all of them away
#   /__deaf?1                    units that are added do not come, 0 and they do
#   /__known?A0B0C0000001        that one was here before, by the name Old friend
#   /__scans                     how often Scan now was pressed
#   /__swap?1                    another unit takes the place of the one at place 1
#   /__freeze                    the pages that are open hear nothing more, as if the Wi-Fi had gone
#   /__crowd?1                   all places for pages are taken: a live connection is opened and closed at once. 0 for
#                                no longer. The answer: when each of them was asked for, in seconds. 2: nothing answers
#                                a live connection, as if the board was gone
#   /__pages                     how many live connections are open
#   /__radio?3                   the radio had to be started that often
#   /__crash?1a2b3c4             it got stuck and kept a trace of it, with that version. Nothing after the ? takes it back
#   /__nolist?1                  the tunes cannot be asked for, 2: half of the list, 3: with entries that are none
#   /__oldsid?1                  a second SID joins at place 4 that cannot list its tunes, 0 takes it out again
#   /__slow?0.5                  the list takes that long. The answer is how often it was asked for
#   /__reading?1,1               the list of the settings of the unit at place 1 is read again, as after its restart, 0 has it in
#   /__log                       what the main board has sent to the units, and forgets it
#   /__setups                    the setups as the mock has them: their texts, the one in use
#   /__setups?broken             the one in use is broken, as if its file was damaged
#   /__setups?unstored           the last change of the one in use could not be stored, until the next change
#
# http://localhost:8081/?test clicks through the page and lists what passed. Start the server
# again before a second run, the test changes the made-up data.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import base64
import hashlib
import json
import os
import random
import re
import socket
import struct
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(PROJECT, "tools"))
import web_parts  # noqa: E402

SETUP_NAME = re.compile(r"^[A-Za-z0-9_-]{1,24}$")
# The example of docs/mapper.md, as a setup that is on the board
EXAMPLE_SETUP = """quantumband 1
device kb49 = 1234:5678 "Example 49"
instrument sid = sid "SID"
instrument bass = synth "Synth"

kb49:*:keys0..59   -> bass -12      # a split, the lower part an octave down
kb49:*:keys60..127 -> sid
kb49:1:cc74    -> sid:1-filter-cutoff#4105 20..100%
kb49:2:keys -> sid
"""

parser = argparse.ArgumentParser(description="Serves the page of the main board with a made-up band")
parser.add_argument("--port", type=int, default=8081)
parser.add_argument("--empty", action="store_true")
parser.add_argument("--alone", action="store_true")
parser.add_argument("--no-keyboard", action="store_true")
parser.add_argument("--first-start", action="store_true")
parser.add_argument("--old-units", action="store_true")
parser.add_argument("--frozen", action="store_true", help="a clock that stands still and fixed made-up values, for the manual")
args = parser.parse_args()

# --frozen: the time and the dice of the screenshots of the manual
FROZEN_AT, FROZEN_SEED = 1798200000.0, 7


def mock_time():
    """The time of the beat, the tunes and the uptime. It stands still with --frozen."""
    return FROZEN_AT if args.frozen else time.time()


def mock_dice():
    """Made-up figures, the same ones on every call with --frozen."""
    return random.Random(FROZEN_SEED) if args.frozen else random

FULL = 16383
MAX_UNITS = 8
MAX_MAPS = 64
MAX_PER_SOURCE = 8
NONSENSE = "That request makes no sense"
KINDS = dict(sid="SID", sampler="Drums", synth="Synth", gear="MIDI bridge", other="Instrument")
TARGETS = [
    dict(name="unit", kind="press", unit=True), dict(name="nextunit", kind="press", unit=False),
    dict(name="previousunit", kind="press", unit=False),
    dict(name="setting", kind="value", unit=True, low=0, high=FULL),
    dict(name="tune", kind="press", unit=True), dict(name="tunestop", kind="press", unit=True),
    dict(name="tempo", kind="value", unit=False, low=30, high=300), dict(name="tap", kind="press", unit=False),
    dict(name="run", kind="press", unit=False), dict(name="stop", kind="press", unit=False),
]
for t in TARGETS:
    t.update(adds=False, low=t.get("low", 0), high=t.get("high", 0))


def row(number, name, kind, low, high, value):
    return dict(number=number, name=name, kind=kind, low=low, high=high, value=value)


def make_unit(place, name, kind, **more):
    u = dict(place=place, id="%012X" % (0xA0B0C0000000 + place), name=name, kind=kind, version="0.2.0", here=True, always=True, mark="%04X" % place, late=False, coming=0, elsewhere=False,
             address="192.168.4.%d" % (place + 1), players=[], tune=None, serial=1, notes=0, own=0,
             sent=4000 * place, lost=3 * place, missed=place, repeated=1, delay=900 + 220 * place, worst=4200,
             drops=place - 1, longest=12300 if place < 3 else 125000)
    u["rows"] = [row(1, "Volume", "value", 0, 255, 180), row(2, "Mute", "switch", 0, 1, 0)]
    u.update(more)
    if kind == "sid" and not u["tune"]:  # it tells what it plays when it joins
        u["tune"] = dict(phase="none", id=0, name="", song=1, songs=1, ms=0, length=0)
    return u


TITLES = ("Night Ferry", "<i>Not</i> markup", "Harbour Lights", "Copper Wire", "Slow Tram")


def library():
    """The tunes on the SID, as its /api/tunes has them: (id, title, author, songs, length in ms)."""
    first = [(n + 1, name, "Example Author" if n % 2 else "Somebody Else", 3 if n == 2 else 1, 0 if n == 3 else 61000 + 30500 * n) for n, name in enumerate(TITLES)]
    return first + [(n, "Filler %d" % n, "Example Author", 255 if n == 250 else 1, 90000) for n in range(6, 251)]


def how_long(number, ms):
    """What the SID's /api/lengths says of a tune: ms and how. Some of each kind, and one that the
    page must not show, a time while it is still worked out."""
    if number == 5:
        return ms, "about"
    if number == 6:
        return 95000, "typed"
    if number == 7:
        return 12000, "wait"
    return ms, "known" if ms else "none"


def old_sid(on):
    """A SID whose firmware has no list of its tunes: the main board passes its 404 on."""
    band.units = [u for u in band.units if u["place"] != 4]
    if on:
        band.units.append(make_unit(4, "SID 2", "sid", lists=False))


def make_units():
    sid = make_unit(1, "SID", "sid")
    sid["tune"] = dict(phase="playing", id=3, name="Harbour Lights", song=1, songs=3, ms=47000, length=203000)
    # The switch of its port, setting 6: the SID offers it, the drums do not, so both cards are tested
    sid["rows"] += [row(3, "Voice 1", "switch", 0, 1, 1), row(4, "Voice 2", "switch", 0, 1, 1), row(5, "Voice 3", "switch", 0, 1, 0),
                    row(6, "Band uses the keyboard here", "switch", 0, 1, 1),
                    row(16, "Filter cutoff", "value", 0, 2047, 900), row(17, "Filter resonance", "value", 0, 15, 8),
                    row(18, "Chip model", "choice", 0, 2, 1), row(19, "Transpose", "value", -36, 36, 36),
                    row(20, "Louder samples", "switch", 0, 1, 0), row(21, "Next sound", "press", 0, 1, 0),
                    row(22, "Attack of oscillator 1", "value", 0, 15, 2), row(23, "Decay of oscillator 1", "value", 0, 15, 9)]
    drums = make_unit(2, "Drums", "sampler")
    drums["rows"] += [row(16, "Room", "value", 0, 100, 25)]
    keys = make_unit(3, "Glass keys", "synth", here=False)  # a name somebody has typed
    units = [sid, drums, keys]
    if args.old_units:
        for u in units:
            u["rows"], u["serial"] = [], 0
    return units


class Band:
    def __init__(self):
        self.lock = threading.RLock()
        self.clients = []
        self.crowd, self.turned_away = 0, []
        self.restarts = 0
        self.crashed = ""
        self.units = [] if args.empty or args.alone else make_units()
        self.found = [] if args.alone else [self.nearby("A0B0C00000F1", "synth", True), self.nearby("A0B0C00000F2", "sampler", False)]
        self.known = {}  # by id: what one was called that is free again
        self.deaf = False
        self.no_list = 0
        self.slow = self.lists = 0
        self.scans = 0
        self.chosen = 1 if self.units else 0
        self.light = 25
        self.skin = 0
        self.running = False
        self.tempo, self.beats, self.zero = 12000, 4, mock_time()
        self.taps = []
        self.keyboard = not args.no_keyboard
        self.plays = {d: [dict(low=0, high=127, to=[dict(id="chosen", transpose=0)])] for d in range(4)}
        if self.units:  # pads on a unit play that one at first
            self.plays[1] = [dict(low=0, high=127, to=[dict(id=self.units[0]["id"], transpose=0)])]
        self.pads = False
        self.plays_sent = 0
        ids = [u["id"] for u in self.units]
        self.maps = [] if not self.units else [
            self.map_of("controller", 20, "setting", ids[0], 16, "Filter cutoff"), self.map_of("key", 36, "unit", ids[0]),
            self.map_of("key", 37, "unit", ids[1])]
        self.serial = 1
        self.learning, self.learner, self.learned, self.index, self.problem, self.key = None, None, 0, -1, "", -1
        self.waiting = set()
        self.log = []
        self.wifi = dict(hotspot=True, hotspotName="QuantumBand-1A2B", joined=False, joining=False,
                         network="", address="", host="quantumband", signal=0, problem="", scanning=False)
        if not args.first_start:
            self.wifi.update(joined=True, network="Example network", address="192.168.1.51", signal=-52)
        self.scanned = False
        self.setups = {"Main": "quantumband 1\n", "Gig": EXAMPLE_SETUP}
        self.setup_in_use, self.setup_serial, self.setup_broken, self.setup_unstored = "Main", 1, False, False
        self.started = mock_time() - (4211 if args.frozen else 0)
        self.lights = 0

    @staticmethod
    def map_of(source, number, target, unit="", sound=0, name="", mode=None):
        t = next(x for x in TARGETS if x["name"] == target)
        return dict(source=source, number=number, channel=10 if source == "key" else 1, target=target, unit=unit, sound=sound, name=name,
                    mode=mode or ("toggle" if source == "key" else "knob"), low=t["low"], high=t["high"],
                    reversed=False, jump=False, adds=False)

    @staticmethod
    def nearby(id, kind, free, name=""):
        return dict(id=id, name=name, mark=id[-4:], kind=kind, version="0.2.0", free=free)

    def unit(self, place):
        return next((u for u in self.units if u["place"] == place), None)

    def owner(self, m):
        """The unit a knob belongs to, wherever it is in the band."""
        return next((u for u in self.units if u["id"] == m["unit"]), None)

    @staticmethod
    def setting(u, number):
        return next((r for r in u["rows"] if r["number"] == number), None) if u else None

    # The clock

    def beat(self):
        return (mock_time() - self.zero) * self.tempo / 6000 if self.running else 0

    def set_tempo(self, tempo):
        now, at = mock_time(), self.beat()
        self.tempo = tempo
        self.zero = now - at * 6000 / tempo

    def clock(self, body):
        what = body.get("do")
        if what == "run":
            self.running = not self.running
            self.zero = mock_time() + 0.05
        elif what == "stop":
            self.running = False
        elif what == "tempo":
            if not isinstance(body.get("tempo"), int) or not 3000 <= body["tempo"] <= 30000:
                return NONSENSE
            self.set_tempo(body["tempo"])
        elif what == "tap":
            now = time.time()
            self.taps = [t for t in self.taps if now - self.taps[-1] < 2][-4:] + [now]
            if len(self.taps) > 1:
                self.set_tempo(max(3000, min(30000, round(6000 * (len(self.taps) - 1) / (now - self.taps[0])))))
        elif what == "beats":
            if self.running or not 1 <= body.get("beats", 0) <= 9:
                return NONSENSE
            self.beats = body["beats"]
        else:
            return NONSENSE
        return None

    def set_light(self, body):
        most = dict(light=100, skin=63)
        if not body or any(k not in most or not isinstance(v, int) or isinstance(v, bool) or not 0 <= v <= most[k] for k, v in body.items()):
            return "That setting does not take this value"
        self.light = body.get("light", self.light)
        self.skin = body.get("skin", self.skin)
        return None

    # The units

    def set_value(self, u, number, value):
        r = self.setting(u, number)
        if not r or not u["here"] or not 0 <= value <= r["high"] - r["low"]:
            return "That instrument does not take this"
        if r["kind"] != "press":
            r["value"] = value
        u.setdefault("changed", {})[number] = value
        self.log.append(["set", u["place"], number, value])
        return None

    def choose(self, place):
        if self.chosen != place:
            self.log.append(["letgo", self.chosen])
        self.chosen = place

    def step(self, by):
        places = [u["place"] for u in self.units if u["here"]]
        if places:
            further = [p for p in places if (p > self.chosen if by > 0 else p < self.chosen)]
            if by > 0:
                self.choose(min(further or places))
            else:
                self.choose(max(further or places))

    def tune(self, place, what, tune=0, song=0):
        u = self.unit(place)
        if not u or not u["here"] or not u["tune"] or what not in ("toggle", "stop", "play"):
            return "That instrument does not take this"
        t = u["tune"]
        if what == "play":
            for number, title, _, songs, length in library():
                if number == tune:
                    t.update(phase="playing", id=tune, name=title, song=song or 1, songs=songs, ms=0, length=length)
            self.log.append(["play", place, tune, song])
            return None
        if what == "stop":
            t.update(phase="none", name="", ms=0)
        elif t["phase"] == "playing":
            t["phase"] = "paused"
        else:
            t.update(phase="playing", name=t["name"] or "Harbour Lights")
        self.log.append(["tune", place, what])
        return None

    def playing(self):
        """One of them plays: a tune, or a key less than 5 seconds ago."""
        return any(u["here"] and (time.time() - u["own"] < 5 or u["tune"] and u["tune"]["phase"] == "playing") for u in self.units)

    def swap(self, place):
        self.left = self.unit(place)
        self.units.remove(self.left)
        self.units.append(make_unit(place, "Other one", "synth", id="A0B0C0000F0F"))
        self.unit(place)["rows"] += [row(16, "Detune", "value", 0, 50, 7)]
        self.units.sort(key=lambda u: u["place"])

    def back(self, place):
        """The one that left comes back at another place."""
        self.units.append(dict(self.left, place=place))
        self.units.sort(key=lambda u: u["place"])

    def by_kind(self, kind):
        """SID, the second one SID 2."""
        names = [KINDS[kind]] + ["%s %d" % (KINDS[kind], n) for n in range(2, MAX_UNITS + 2)]
        return next(n for n in names if all(u["name"] != n for u in self.units))

    def invite(self, u):
        """It comes after a second. A deaf one does not, and that shows sooner than on the board."""
        u.update(here=False, late=False, coming=time.time() + (2 if self.deaf else 1))

    def arrive(self):
        for u in self.units:
            if u["coming"] and time.time() >= u["coming"]:
                u.update(coming=0, here=not self.deaf, late=self.deaf)

    def act(self, body):
        what, place = body.get("do"), body.get("place")
        if what in ("set", "tune", "remove", "rename", "always"):
            if not isinstance(body.get("id"), str) or len(body["id"]) != 12:
                return NONSENSE
            if not self.unit(place) or self.unit(place)["id"] != body["id"]:
                return "Another instrument is at that place by now, so nothing was changed"
        if what == "choose":
            if not self.unit(place):
                return "That instrument is not there any more"
            self.choose(place)
        elif what == "step":
            self.step(1 if body.get("by", 1) > 0 else -1)
        elif what == "scan":
            self.scans += 1
        elif what == "add":
            late = next((u for u in self.units if u["id"] == body.get("id")), None)
            if late:
                if late["elsewhere"]:
                    return "That instrument plays in another band. Remove it there, or switch it off and on"
                self.invite(late)
                return None
            new = next((f for f in self.found if f["id"] == body.get("id")), None)
            free = [n for n in range(1, MAX_UNITS + 1) if not self.unit(n)]
            if not new:
                return "That instrument is not there any more"
            if not free:
                return "The band is full. Remove an instrument first"
            self.found.remove(new)
            u = make_unit(free[0], new["name"] or self.by_kind(new["kind"]), new["kind"], id=new["id"], mark=new["mark"])
            self.units.append(u)
            self.units.sort(key=lambda u: u["place"])
            self.chosen = self.chosen or free[0]
            if new["free"]:
                self.invite(u)
        elif what == "rename":
            u = self.unit(place)
            if not isinstance(body.get("name"), str):
                return NONSENSE
            u["name"] = ""
            u["name"] = body["name"].encode()[:23].decode(errors="ignore") or self.by_kind(u["kind"])
        elif what == "always":
            if not isinstance(body.get("on"), bool):
                return NONSENSE
            self.unit(place)["always"] = body["on"]
        elif what == "remove":
            u = self.unit(place)
            self.units.remove(u)
            if u["here"]:
                self.found.append(self.nearby(u["id"], u["kind"], True))
            if self.chosen == place:
                self.chosen = 0
        elif what == "set":
            if not isinstance(body.get("value"), int):
                return NONSENSE
            return self.set_value(self.unit(place), body.get("number"), body["value"])
        elif what == "tune":
            return self.tune(place, body.get("what"), body.get("tune", 0), body.get("song", 0))
        elif what == "plays":
            return self.set_plays(body)
        elif what == "panic":
            self.log.append(["panic"])
        else:
            return NONSENSE
        return None

    def setups_json(self):
        """As setups.cpp has it, roughly: lines that are not keys of all channels are not built yet."""
        text = self.setups[self.setup_in_use]
        lines = []
        for at, line in enumerate(text.split("\n"), 1):
            words = line.split("#")[0].split()
            if len(words) < 3 or words[1] != "->":
                continue
            source = words[0].split(":")
            if len(source) == 3 and not source[2].startswith("keys"):
                lines.append(dict(at=at, is_="notbuilt", why="Not built yet: knobs, pads, bend and touch of a setup. The knob icons on the page work as before", text=line))
            elif len(source) == 3 and source[1] != "*":
                lines.append(dict(at=at, is_="notbuilt", why="Not built yet: keys of one MIDI channel. Keys of all channels, with *, play", text=line))
        for l in lines:
            l["is"] = l.pop("is_")
        broken = self.setup_broken
        return dict(serial=self.setup_serial, ok=True, active=self.setup_in_use, broken=broken, unstored=self.setup_unstored, names=sorted(self.setups),
                    mistakes=[dict(line=0, what="the file could not be read")] if broken else [], lines=[] if broken else lines, more=0)

    def setup_action(self, body):
        what, name = body.get("do"), body.get("name")
        if not isinstance(name, str) or not SETUP_NAME.match(name):
            return "A name has 1 to 24 letters A to Z, digits, - and _"
        found = next((n for n in self.setups if n.lower() == name.lower()), None)
        if what == "use":
            if not found:
                return "There is no setup with that name"
            self.setup_in_use, self.setup_broken, self.setup_unstored = found, False, False
        elif what == "new":
            if found:
                return "There is a setup with that name already"
            if len(self.setups) == 16:
                return "There are 16 setups. Delete one first"
            self.setups[name] = self.setups[self.setup_in_use]
            self.setup_in_use = name
        elif what == "delete":
            if not found:
                return "There is no setup with that name"
            if found == self.setup_in_use:
                return "This setup is in use. Use another one first"
            del self.setups[found]
        else:
            return NONSENSE
        self.setup_serial += 1
        return None

    def put_setup(self, name, data):
        """Read all or nothing. Only the first line is checked here, the board checks everything."""
        if not SETUP_NAME.match(name or ""):
            return 400, dict(error="A name has 1 to 24 letters A to Z, digits, - and _")
        if len(data) > 32768:
            return 413, dict(error="A setup is 32 KB at most")
        text = data.decode("utf-8", "surrogateescape")  # as it came, byte for byte
        if text.split("\n")[0].strip() != "quantumband 1":
            return 400, dict(error="The setup has mistakes. Nothing was changed", mistakes=[dict(line=1, what="the first line has to be: quantumband 1")], count=1)
        found = next((n for n in self.setups if n.lower() == name.lower()), None)
        if not found and len(self.setups) == 16:
            return 400, dict(error="There are 16 setups. Delete one first", mistakes=[], count=0)
        self.setups[found or name] = text
        if (found or name) == self.setup_in_use:
            self.setup_broken = False
        self.setup_serial += 1
        return 200, dict(mistakes=[], count=0)

    def set_plays(self, body):
        """As devices::clean() on the board: anything that does not fit is refused as a whole."""
        d, parts = body.get("device"), body.get("parts")
        if not isinstance(d, int) or isinstance(d, bool) or not 0 <= d <= 3 or not isinstance(parts, list) or not 1 <= len(parts) <= 4:
            return NONSENSE
        clean, last = [], -1
        for p in parts:
            if not isinstance(p, dict) or not isinstance(p.get("to"), list) or len(p["to"]) > 4:
                return NONSENSE
            low, high = p.get("low"), p.get("high")
            if not all(isinstance(n, int) and not isinstance(n, bool) and 0 <= n <= 127 for n in (low, high)) or low > high or low <= last:
                return NONSENSE
            last, to = high, []
            for t in p["to"]:
                tid, move = t.get("id") if isinstance(t, dict) else None, t.get("transpose") if isinstance(t, dict) else None
                if not isinstance(move, int) or isinstance(move, bool) or not -48 <= move <= 48:
                    return NONSENSE
                if not isinstance(tid, str) or not (tid == "chosen" or (re.fullmatch("[0-9A-F]{12}", tid) and tid != "0" * 12)) or any(x["id"] == tid and x["transpose"] == move for x in to):
                    return NONSENSE
                to.append(dict(id=tid, transpose=move))
            clean.append(dict(low=low, high=high, to=to))
        if self.setup_broken:
            return "The setup in use has mistakes. Load it again without them, or use another one"
        self.plays[d] = clean
        self.plays_sent += 1
        self.setup_serial += 1  # the board writes the keys lines into the text in use, the mock only says so
        return None

    # The knobs

    def midi_action(self, body):
        what = body.get("do")
        if what == "learn":
            if next((t["unit"] for t in TARGETS if t["name"] == body.get("target")), False) and not self.owner(dict(unit=body.get("unit"))):
                return "That instrument is not there any more"
            self.learning = {k: body.get(k, 0 if k == "sound" else "") for k in ("target", "unit", "sound", "name")}
            self.learner, self.key = body.get("page"), -1
            return None
        if what == "cancel":
            if self.learner == body.get("page"):
                self.learning = None
            return None
        if body.get("serial") != self.serial or not 0 <= body.get("index", -1) < len(self.maps):
            return "The list has changed meanwhile. Try again"
        i = body["index"]
        if what == "edit":
            self.maps[i] = dict(body["map"], adds=False)
        elif what == "remove":
            del self.maps[i]
        elif what == "only":
            mine = self.maps[i]
            self.maps = [m for m in self.maps if m is mine or (m["source"], m["number"]) != (mine["source"], mine["number"])]
        else:
            return NONSENSE
        self.serial += 1
        self.waiting.clear()
        return None

    def learn(self, source, number, channel, value):
        if source == "key" and value:
            self.key = number
            return
        if source == "key" and self.key != number:
            return
        want, self.learning, self.key = self.learning, None, -1
        button = source == "key" or value == 127
        m = self.map_of(source, number, want["target"], want["unit"], want["sound"], want["name"], "toggle" if button else "knob")
        m["channel"] = channel
        same = [x for x in self.maps if (x["source"], x["number"]) == (source, number)]
        self.problem, self.index = "", -1
        if len(self.maps) >= MAX_MAPS:
            self.problem = "There is room for 64 controls. Remove one first"
        elif len(same) >= MAX_PER_SOURCE:
            self.problem = "This knob already moves 8 things. Remove one of them first"
        else:
            self.maps = [x for x in self.maps if (x["target"], x["unit"], x["sound"]) != (m["target"], m["unit"], m["sound"])] + [m]
            self.index = len(self.maps) - 1
            self.serial += 1
            if m["target"] == "tempo":
                m["low"], m["high"] = 60, 180
        self.learned += 1

    def run_map(self, i, m, value):
        kind = next(t["kind"] for t in TARGETS if t["name"] == m["target"])
        u = self.owner(m)
        place = u["place"] if u else 0
        r = self.setting(u, m["sound"]) if m["target"] == "setting" else None
        if kind == "press" or (r and r["kind"] == "press"):
            if value < 64:
                return
            {"unit": lambda: u and self.choose(place), "nextunit": lambda: self.step(1), "previousunit": lambda: self.step(-1),
             "tune": lambda: self.tune(place, "toggle"), "tunestop": lambda: self.tune(place, "stop"),
             "tap": lambda: self.clock(dict(do="tap")), "run": lambda: self.clock(dict(do="run")), "stop": lambda: self.clock(dict(do="stop")),
             "setting": lambda: self.set_value(u, m["sound"], 1)}[m["target"]]()
            return
        if m["mode"] == "toggle":
            if value < 64:
                return
            now = round(r["value"] * FULL / (r["high"] - r["low"])) if r else self.tempo / 100
            at = m["low"] if now - m["low"] > m["high"] - now else m["high"]
        else:
            turned = 1 - value / 127 if m["reversed"] else value / 127
            at = m["low"] + (m["high"] - m["low"]) * turned
        if m["target"] == "tempo":
            self.set_tempo(int(round(at)) * 100)
        elif r:
            self.set_value(u, m["sound"], round(at / FULL * (r["high"] - r["low"])))

    def keyboard_sends(self, data):
        """One message. What is in the list is used up, the rest goes to the chosen unit."""
        status, a, b = data
        kind, channel = status & 0xF0, (status & 15) + 1
        source = {0x80: "key", 0x90: "key", 0xB0: "controller"}.get(kind)
        value = b if kind == 0xB0 else (127 if kind == 0x90 and b else 0)
        self.binary(bytes([3, 0, status, a, b]))
        if source and self.learning:
            self.learn(source, a, channel, value)
            return
        hits = [(i, m) for i, m in enumerate(self.maps) if source and (m["source"], m["number"]) == (source, a) and m["channel"] in (0, channel)]
        for i, m in hits:
            self.run_map(i, m, value)
        u = self.unit(self.chosen)
        if not hits and u and u["here"]:
            self.log.append(["midi", self.chosen, status, a, b])
            if kind == 0x90 and b:
                u["own"] = time.time()
                self.lights |= 1 << (self.chosen - 1)

    # What the page is told

    def unit_json(self, u):
        def pick(number):
            r = self.setting(u, number)
            return r and dict(value=r["value"], low=r["low"], high=r["high"])
        tune = u["tune"]
        players = list(u["players"])
        if time.time() - u["own"] < 1:
            players.append("here")
        if tune and tune["phase"] == "playing" and u["serial"]:
            players.append("tune")
        mute = self.setting(u, 2)
        voices = [self.setting(u, n) for n in (3, 4, 5)]
        shares = self.setting(u, 6)
        if u.get("reading"):  # what comes from its list is not known meanwhile
            mute, voices, shares = None, [None], None
        out = {k: u[k] for k in ("place", "id", "name", "kind", "version", "here", "address", "tune", "always", "mark")}
        out["is"] = "here" if u["here"] else "joining" if u["coming"] else "late" if u["late"] else "elsewhere" if u["elsewhere"] else "away"
        out.update(settings=0 if u.get("reading") else u["serial"], players=players, volume=None if u.get("reading") else pick(1), mute=mute["value"] if mute else None,
                   voices=[v["value"] for v in voices] if all(voices) else None, shares=shares["value"] if shares else None,
                   changed=list(u.pop("changed", {}).items()))
        return out

    def shares_pads(self):
        """The pads are plugged into the SID at place 1: its switch, setting 6, lets the band have them."""
        sid = self.unit(1)
        r = sid and self.setting(sid, 6)
        return not r or r["value"] == 1

    def state_json(self):
        beat = self.beat()
        whole = int(beat // 1)
        learning = self.learning and dict(self.learning)
        return dict(
            type="state",
            band=dict(chosen=self.chosen, full=len(self.units) >= MAX_UNITS, found=self.found,
                      known=[dict(id=i, name=n) for i, n in self.known.items()], units=[self.unit_json(u) for u in self.units],
                      devices=[dict(device=d, home=h, name=n, parts=self.plays[d]) for d, h, n, on in
                               ((0, 0, "Example Keys 49", self.keyboard), (1, 1, "Example Pads", self.pads and self.shares_pads())) if on]),
            clock=dict(running=self.running, tempo=self.tempo, beats=self.beats, beat=whole, ms=round((beat - whole) * 6e6 / self.tempo)),
            usb=dict(state="ready" if self.keyboard else "empty", name="Example Keys 49" if self.keyboard else "", ever=True, errors=0, recoveries=0),
            setups=dict(serial=self.setup_serial),
            midi=dict(serial=self.serial, learning=learning, key=self.key, learned=self.learned, index=self.index,
                      problem=self.problem, waiting=sorted(self.waiting)),
            settings=dict(light=self.light, skin=self.skin), wifi=self.wifi_json(), system=dict(version="0.1.0", build="1a2b3c4", uptime=int(mock_time() - self.started)))

    def wifi_json(self):
        w = self.wifi
        return dict(w, waits=bool(w["network"]) and not w["joined"] and not w["joining"] and any(u["here"] for u in self.units))

    def stats_json(self):
        d = mock_dice()
        trace = {}
        if self.crashed:  # as main/health.cpp writes it, the addresses are made up
            cores = [dict(task="IDLE0", pc=0x42001000, calls=[0x42001010]), dict(task="esp_timer", pc=0x42002000, calls=[0x42002010, 0x42002020])]
            trace = dict(restart="hang", trace=dict(build=self.crashed, elf="0123456ab", uptime=43860, cause=6, flags=1, core=1, cores=cores))
        return dict(bad=2, restarts=self.restarts, units=[{k: u[k] for k in ("place", "sent", "lost", "missed", "repeated", "delay", "worst", "drops", "longest")} for u in self.units],
                    board=dict(dict(load=[d.randint(18, 26), d.randint(4, 9)], temperature=d.randint(455, 470), heap=171000,
                               heapLow=152000, heapPlain=139000, heapPlainLow=120000, playing=self.running or any((u.get("tune") or {}).get("phase") == "playing" for u in self.units), pages=len(self.clients), slowestKey=700, keyLockWait=40, radioLockHold=180, hotspotDevices=len(self.units) + 1, hotspotRoom=14, uptime=int(mock_time() - self.started), restart="", reset=dict(reason=1, raw=[1, 1]), sensor=dict(missed=0, longest=21)), **trace))

    def still_lights(self):
        """With --frozen: the lamps of those that play, which their notes keep lit on the board."""
        return sum(1 << (u["place"] - 1) for u in self.units if u["here"] and u["tune"] and u["tune"]["phase"] == "playing")

    def tell(self):
        data = json.dumps(self.state_json()).encode()
        for c in list(self.clients):
            c.send(1, data)

    def binary(self, data):
        for c in list(self.clients):
            c.send(2, data)

    def run(self):
        last = time.time()
        told = 0
        while True:
            time.sleep(0.04)
            with self.lock:
                now = time.time()
                self.arrive()
                for u in self.units:
                    t = u["tune"]
                    if t and t["phase"] == "playing" and u["here"] and not args.frozen:
                        t["ms"] = int(t["ms"] + (now - last) * 1000)
                        if t["length"]:  # 0: not known
                            t["ms"] %= t["length"]
                        if int(now * 25) % 11 == 0:
                            self.lights |= 1 << (u["place"] - 1)
                last = now
                if args.frozen:
                    self.lights |= self.still_lights()
                if self.lights:
                    self.binary(bytes([4, self.lights]))
                    self.lights = 0
                if now - told > 1:
                    told = now
                    self.tell()


band = Band()


class Client:
    """One WebSocket connection, only what the page uses of RFC 6455."""

    def __init__(self, connection):
        self.connection = connection
        self.lock = threading.Lock()
        self.page = None

    def send(self, opcode, data):
        head = bytes([0x80 | opcode]) + (bytes([len(data)]) if len(data) < 126 else struct.pack(">BH", 126, len(data)))
        try:
            with self.lock:
                self.connection.sendall(head + data)
        except OSError:
            if self in band.clients:
                band.clients.remove(self)

    def exactly(self, n):
        data = b""
        while len(data) < n:
            more = self.connection.recv(n - len(data))
            if not more:
                raise OSError("closed")
            data += more
        return data

    def serve(self):
        while True:
            first, second = self.exactly(2)
            size = second & 127
            if size == 126:
                size = struct.unpack(">H", self.exactly(2))[0]
            elif size == 127 or not second & 128:
                return
            key = self.exactly(4)
            data = bytes(b ^ key[i % 4] for i, b in enumerate(self.exactly(size)))
            if first & 15 == 8:
                return
            if first & 15 == 1:
                self.page = json.loads(data.decode()).get("page")


CSP = ("default-src 'self'; connect-src 'self' ws:; img-src 'self' data:; "
       "style-src 'self' 'unsafe-inline'; base-uri 'none'; form-action 'none'")
TYPES = {".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8", ".js": "text/javascript; charset=utf-8"}


tested = threading.Event()  # set by the page test when it is over, see /__wait


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def reply(self, code, data, kind="application/json"):
        data = data if isinstance(data, bytes) else json.dumps(data).encode()
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store" if self.path.startswith("/api/") else "no-cache")  # as the board does
        self.send_header("Content-Security-Policy", CSP)
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        url = urlparse(self.path)
        if url.path == "/ws":
            return self.websocket()
        if url.path == "/__done":  # the page test is over
            tested.set()
            return self.reply(200, {})
        if url.path == "/__wait":  # holds back the load event of the page until the test is over
            tested.wait(900)
            return self.reply(200, b"<svg xmlns='http://www.w3.org/2000/svg'/>", "image/svg+xml")
        if url.path.startswith("/__"):
            with band.lock:
                answer = self.work(url.path[3:], url.query)
                band.tell()
            return self.reply(200, answer)
        if url.path == "/api/unit/tunes":
            band.lists += 1
            time.sleep(band.slow)
        with band.lock:
            if url.path == "/api/state":
                return self.reply(200, band.state_json())
            if url.path == "/api/fields":
                return self.reply(200, dict(targets=TARGETS))
            if url.path == "/api/midi":
                return self.reply(200, dict(serial=band.serial, maps=band.maps))
            if url.path == "/api/stats":
                return self.reply(200, band.stats_json())
            if url.path == "/api/setups":
                return self.reply(200, band.setups_json())
            if url.path == "/api/setup.txt":
                name = parse_qs(url.query).get("name", [""])[0]
                if name not in band.setups:
                    return self.reply(404, dict(error="There is no setup with that name"))
                return self.reply(200, band.setups[name].encode("utf-8", "surrogateescape"), "text/plain; charset=utf-8")
            if url.path == "/api/unit":
                u = band.unit(int(parse_qs(url.query).get("place", ["0"])[0]))
                return self.reply(200, dict(serial=u["serial"], id=u["id"], rows=u["rows"])) if u else self.reply(404, dict(error="No such unit"))
            if url.path in ("/api/unit/tunes", "/api/unit/lengths"):
                query = parse_qs(url.query)
                u = band.unit(int(query.get("place", ["0"])[0]))
                if not u or u["id"] != query.get("id", [""])[0] or not u["here"] or not u["address"]:
                    return self.reply(404, dict(error="That instrument is not on the network of this board"))
                if band.no_list == 1:
                    return self.reply(502, dict(error="The instrument does not answer"))
                if u.get("lists") is False:
                    return self.reply(404, dict(error="This instrument cannot list its tunes"))
                if url.path == "/api/unit/lengths":
                    return self.reply(200, dict(serial=1, tunes=[[n, *how_long(n, ms)] for n, _, _, _, ms in library()]))
                tunes = [dict(id=n, name="%d.sid" % n, title=title, author=author, year="1989", songs=songs, first=1) for n, title, author, songs, _ in library()]
                if band.no_list == 2:  # what came before it broke off
                    return self.reply(200, json.dumps(tunes)[:500].encode(), "application/json")
                # 3: what is no tune, and a year that is no text, which the search must not read as "[object Object]"
                odd = dict(id=251, name="251.sid", title="Odd Year", author="Example Author", year={"a": 1}, songs=1, first=1)
                return self.reply(200, [None, 7] + tunes + [odd] if band.no_list == 3 else tunes)
            if url.path == "/api/wifi":
                near = [dict(name="Example network", signal=-51, secure=True), dict(name="Neighbour", signal=-70, secure=True),
                        dict(name="Cafe", signal=-82, secure=False)]
                return self.reply(200, dict(band.wifi_json(), networks=near if band.scanned else []))
        name = url.path.lstrip("/") or "index.html"
        files = web_parts.page(PROJECT, True)
        if name == "page_test.js":
            with open(os.path.join(HERE, name), encoding="utf-8") as f:
                return self.reply(200, f.read().encode(), TYPES[".js"])
        if name not in files:
            return self.reply(404, dict(error="No such page"))
        text = files[name]
        if name == "index.html" and url.query == "test":
            text = text.replace("</body>", '<script src="/page_test.js"></script>\n'
                                "<img src='/__wait' alt='' style='display:none'>\n</body>")
        return self.reply(200, text.encode(), TYPES[os.path.splitext(name)[1]])

    def work(self, what, query):
        if what == "midi":
            for message in query.split(";"):
                status, a, b = message.split(",")
                band.keyboard_sends((int(status, 16), int(a), int(b)))
        elif what == "freeze":
            band.clients.clear()  # and nobody closes them
        elif what == "pages":
            return [len(band.clients), 0]
        elif what == "crowd":
            band.crowd, away, band.turned_away = int(query or 0), band.turned_away, []
            return away
        elif what == "radio":
            band.restarts = int(query)
        elif what == "crash":
            band.crashed = query
        elif what == "plug":
            band.keyboard = query == "1"
        elif what == "here":
            place, here = query.split(",")
            band.unit(int(place))["here"] = here == "1"
        elif what == "is":
            place, how = query.split(",")
            band.unit(int(place)).update(here=how == "here", late=how == "late", elsewhere=how == "elsewhere", coming=time.time() + 60 if how == "joining" else 0)
        elif what == "free":
            if query == "0":
                band.found = [f for f in band.found if not f["free"]]
            else:
                band.found.append(band.nearby("A0B0C00001%02X" % random.randint(0, 200), "sid", True))
        elif what == "deaf":
            band.deaf = query == "1"
        elif what == "nolist":
            band.no_list = int(query)
        elif what == "reading":
            place, on = query.split(",")
            band.unit(int(place))["reading"] = on == "1"
        elif what == "oldsid":
            old_sid(query == "1")
        elif what == "slow":
            band.slow = float(query)
            return band.lists
        elif what == "address":
            place, address = query.split(",")
            band.unit(int(place))["address"] = address
        elif what == "known":
            band.known[query] = "Old friend"
        elif what == "scans":
            return band.scans
        elif what == "away":  # the home network does not answer
            band.wifi.update(network="Example network", joined=False, joining=False, problem="The network was not found. This board only sees 2.4 GHz networks")
        elif what == "pads":
            band.pads = query == "1"
        elif what == "plays":
            return dict(sent=band.plays_sent, plays=band.plays)
        elif what == "gear":
            band.found.append(band.nearby("A0B0C00002%02X" % random.randint(0, 200), "gear", True, "Example Piano"))
        elif what == "near":
            band.found.append(band.nearby("A0B0C00000%02X" % random.randint(0, 200), "other", False, "<b>New</b> one"))
        elif what == "swap":
            band.swap(int(query))
        elif what == "back":
            band.back(int(query))
        elif what == "log":
            log, band.log = band.log, []
            return log
        elif what == "setups":
            if query in ("broken", "unstored"):
                setattr(band, "setup_" + query, True)
                band.setup_serial += 1
                band.tell()
            return dict(setups=band.setups, inUse=band.setup_in_use, serial=band.setup_serial)
        elif what == "passed":
            print(query, flush=True)
        return {}

    def websocket(self):
        if band.crowd == 2:
            self.close_connection = True
            while band.crowd == 2:
                time.sleep(.2)
            return
        key = self.headers.get("Sec-WebSocket-Key", "") + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
        self.send_response(101)
        self.send_header("Upgrade", "websocket")
        self.send_header("Connection", "Upgrade")
        self.send_header("Sec-WebSocket-Accept", base64.b64encode(hashlib.sha1(key.encode()).digest()).decode())
        self.end_headers()
        self.wfile.flush()
        self.connection.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        if band.crowd:
            band.turned_away.append(time.time())
            self.close_connection = True
            return
        client = Client(self.connection)
        with band.lock:
            client.send(1, json.dumps(band.state_json()).encode())
            band.clients.append(client)
        try:
            client.serve()
        except OSError:
            pass
        with band.lock:
            if band.learner in (None, client.page):
                band.learning = None
            if client in band.clients:
                band.clients.remove(client)
        self.close_connection = True

    def do_POST(self):
        size = int(self.headers.get("Content-Length", 0))
        data = self.rfile.read(min(size, 4 << 20))
        if self.headers.get("X-QuantumSID") is None:
            return self.reply(403, dict(error="This request did not come from the page"))
        with band.lock:
            if self.path == "/api/update":
                return self.reply(400, dict(error="This is firmware for the SID. This board is the main board"))
            if urlparse(self.path).path == "/api/setup":
                code, answer = band.put_setup(parse_qs(urlparse(self.path).query).get("name", [""])[0], data)
                band.tell()
                return self.reply(code, answer)
            body = json.loads(data.decode())
            change = {"/api/band": band.act, "/api/clock": band.clock, "/api/midi": band.midi_action, "/api/wifi": self.wifi, "/api/settings": band.set_light,
                      "/api/setups": band.setup_action}.get(self.path)
            if not change:
                return self.reply(404, dict(error="No such page"))
            problem = change(body)
            band.tell()
        return self.reply(400, dict(error=problem)) if problem else self.reply(200, {})

    @staticmethod
    def wifi(body):
        """All of them take a moment. With the password "wrong password" joining fails."""
        if body["do"] in ("scan", "join", "again") and band.playing():
            return "An instrument is playing, and this would take the radio away from it for a few seconds. Stop it first"
        if body["do"] == "scan":
            band.wifi.update(scanning=True, problem="")

            def found():
                with band.lock:
                    band.wifi["scanning"] = False
                    if band.playing():
                        band.wifi["problem"] = "The board did not look for networks, because an instrument started playing. Look again when nobody plays"
                    else:
                        band.scanned = True
                    band.tell()

            threading.Timer(0.6, found).start()
        if body["do"] == "forget":
            band.wifi.update(network="", joined=False, joining=False, address="", signal=0)
        if body["do"] in ("join", "again"):
            old = dict(band.wifi)
            band.wifi.update(network=body.get("name", old["network"]), joined=False, joining=True, problem="")

            def done():
                with band.lock:
                    if body.get("password") == "wrong password":
                        band.wifi.update(old, joining=False, problem="The network refused the password")
                    else:
                        band.wifi.update(joined=True, joining=False, address="192.168.1.51", signal=-52)
                    band.tell()

            threading.Timer(0.6, done).start()
        return None


threading.Thread(target=band.run, daemon=True).start()
print("http://localhost:%d" % args.port, flush=True)
try:
    ThreadingHTTPServer(("127.0.0.1", args.port), Handler).serve_forever()
except KeyboardInterrupt:
    pass
