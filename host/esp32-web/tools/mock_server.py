#!/usr/bin/env python3
# mock_server.py
# Description: serves web/ on this PC with made-up data, to work on the page without a board
# Status: complete
# Required: Python 3.7 or later, standard library only
#
#   python tools/mock_server.py            then open http://localhost:8080
#   --port 8090         another port
#   --no-module         as if the sound module did not answer
#   --sound-off         as if the module had given up on starting its sound
#   --no-keyboard       as if nothing was ever plugged into the USB port
#   --empty             an empty tune library
#   --first-start       no Wi-Fi chosen yet: the hotspot is on and the setup opens by itself
#   --wifi-away         the chosen Wi-Fi cannot be reached, so the hotspot is on
#   --no-live           refuses live connections, as the small browser of a phone might
#   --setup split       start with three parts (single, split or channels)
#   --sounds 125        a longer list of factory sounds
#   --common PATH       the field table and the sounds of another checkout
#   --frozen            a clock that stands still and made-up values that never change, so that
#                       the screenshots of docs/manuals come out the same on every build
#
# The made-up keyboard can be worked from the address bar or a script:
#   /__midi?b0,74,64;90,60,100   sends these messages, as if it had
#   /__plug?2                    0 unplugs it, 1 to 3 plug in different ones
#   /__refuse?1                  the module refuses sounds from now on, 0 for no longer
#   /__lengths                   the lengths that are waiting are worked out
#   /__full?1                    the profile in use cannot be saved, 0 for no longer
#   /__far?1                     the keyboard at the main board plays this one, 0 for another one
#   /__guest?1                   there is no room for a profile of the keyboard at the main board
#   /__band?added                a main board adds this one, removed takes it out, away is gone for longer
#   /__crowd?1                   all places for pages are taken: a live connection is opened and closed at once. 0 for
#                                no longer. The answer: when each of them was asked for, in seconds. 2: nothing answers
#                                a live connection, as if the board was gone
#   /__pages                     how many live connections are open, and the notes that are held
#   /__odd?1                     a network nearby has markup in its name, 0 for a plain name again
#
# With the hotspot on, a request under a name that is not the board's gets the portal page:
#   curl -H "Host: captive.apple.com" http://localhost:8080/hotspot-detect.html
#
# http://localhost:8080/?test clicks through the page and lists what passed. Start the
# server again before a second run, the test changes the made-up data.
#
# The field table and the factory sounds are read from common/, so the page shows the
# real ones. Titles and authors are made up. No sound comes out of this.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import base64
import hashlib
import json
import math
import os
import random
import re
import socket
import struct
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, quote, unquote, urlparse

import mock_midi

HERE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.join(HERE, "..", "web")
tested = threading.Event()

parser = argparse.ArgumentParser(description="Serves the QuantumSID page with made-up data")
parser.add_argument("--port", type=int, default=8080)
parser.add_argument("--no-module", action="store_true")
parser.add_argument("--sound-off", action="store_true")
parser.add_argument("--no-keyboard", action="store_true")
parser.add_argument("--old-module", action="store_true", help="a module that does not know the BOARD command")
parser.add_argument("--empty", action="store_true")
parser.add_argument("--first-start", action="store_true")
parser.add_argument("--wifi-away", action="store_true")
parser.add_argument("--no-live", action="store_true")
parser.add_argument("--skin", type=int, default=0, help="the skin that the band shows on this instrument, by its number in web/skin.js")
parser.add_argument("--setup", choices=["single", "split", "channels"], default="single")
parser.add_argument("--sound", default="", help="name of the sound that part 1 starts with")
parser.add_argument("--sounds", type=int, default=0, help="make up factory sounds until there are this many")
parser.add_argument("--common", default=os.path.join(HERE, "..", "..", "..", "common"))
parser.add_argument("--frozen", action="store_true", help="a clock that stands still and fixed made-up values, for the manual")
args = parser.parse_args()
COMMON = args.common

# --frozen: the time and the dice of the screenshots of the manual
FROZEN_AT, FROZEN_SEED = 1798200000.0, 7


def mock_time():
    """The time of the player, the demo and the voices. It stands still with --frozen."""
    return FROZEN_AT if args.frozen else time.time()


# Field table and factory sounds from common/ ------------------------------


def source(name):
    with open(os.path.join(COMMON, name), encoding="utf-8") as f:
        return re.sub(r"//[^\n]*", "", f.read())


def value(text, names):
    """A C++ brace list as a Python value. Only ever used on this repository's own files."""
    text = text.replace("{", "[").replace("}", "]").replace("nullptr", "None")
    return eval(text, {"__builtins__": {}}, names)  # noqa: S307


def read_fields():
    code = source("qsid_instrument.cpp")
    names = {"kNameSize": 16, "kAttackSteps": 8, "ARP_PATTERN_COUNT": 11}
    for i, kind in enumerate(["FIELD_U8", "FIELD_S8", "FIELD_U16", "FIELD_S16", "FIELD_TEXT"]):
        names[kind] = i
    for control in ["slider", "select", "toggle", "text"]:
        names["CTRL_" + control.upper()] = control
    for name, body in re.findall(r"constexpr const char \*(k\w+)\[\] = (\{.*?\});", code, re.S):
        names[name] = value(body, {})
    table = re.search(r"kInstrumentFields\[\] = (\{.*?\n\});", code, re.S).group(1)
    for macro, params in (("OSC_FIELDS", "n, title"), ("STEP_FIELDS", "n")):
        body = re.search(r"#define %s\(%s\)(.*?)\n\n" % (macro, params), code, re.S).group(1)
        body = body.replace("\\\n", "\n")

        def expand(call, body=body):
            out = re.sub(r'"\s*#n\s*"', call.group(1), body)
            return re.sub(r"\btitle\b", lambda _: call.group(2) or "", out)

        table = re.sub(macro + r'\((\d)(?:, ("[^"]*"))?\)', expand, table)
    table = re.sub(r"\b\w*AT\([^)]*\)", "0", table)
    keys = ["key", "label", "group", "unit", "names", "offset", "type", "control", "decimals", "min", "max"]
    out = []
    for row in value(table, names):
        field = dict(zip(keys, row))
        del field["offset"], field["type"]
        if field["names"] is None:
            del field["names"]
        out.append(field)
    return out


def read_presets():
    waves = ["SILENT", "TRIANGLE", "SAW", "TRIANGLE_SAW", "PULSE", "PULSE_TRIANGLE", "PULSE_SAW",
             "PULSE_TRIANGLE_SAW", "NOISE"]
    arps = ["OFF", "OCTAVE", "FIFTH", "MAJOR", "MINOR", "MAJOR_OCTAVE", "MINOR_OCTAVE", "SUS4",
            "DIMINISHED", "SEVENTH", "MINOR_SEVENTH"]
    names = {"WAVE_" + w: i for i, w in enumerate(waves)}
    names.update({"ARP_" + a: i for i, a in enumerate(arps)})
    names.update(kDry=0, kFilt=1, kRing=2, kSync=4, MODE_POLY=0, MODE_STACK2=1, MODE_STACK3=2,
                 FILTER_LOW=1, FILTER_BAND=2, FILTER_HIGH=4, kPeak=7, STEP_SAME=0, STEP_SILENT=9)
    no_filter = [1, 1024, 0, 0, [0, 9, 0, 6], 0, 0, 10]
    still = [0, 55, 0, 0, 0, 25]

    def osc(wave, env, routing=0, semitones=0, cents=0, width=2048, depth=0, rate=10):
        return dict(wave=wave, pulse_width=width, pwm_depth=depth, pwm_rate=rate, attack=env[0],
                    decay=env[1], sustain=env[2], release=env[3], semitones=semitones, cents=cents,
                    filter=routing & 1, ring=routing >> 1 & 1, sync=routing >> 2 & 1)

    def stack(name, mode, o1, o2, o3, f=no_filter, m=still, t=(0, 20, [])):
        v = dict(name=name, mode=mode, velocity_loudness=0, velocity_brightness=0)
        for n, o in enumerate((o1, o2, o3), 1):
            v.update({"osc%d_%s" % (n, key): x for key, x in o.items()})
        v.update(filter_mode=f[0], cutoff=f[1], resonance=f[2], filter_amount=f[3],
                 filter_attack=f[4][0], filter_decay=f[4][1], filter_sustain=f[4][2],
                 filter_release=f[4][3], key_track=f[5], filter_lfo_depth=f[6], filter_lfo_rate=f[7])
        v.update(vibrato_depth=m[0], vibrato_rate=m[1], vibrato_delay=m[2], glide=m[3],
                 arp_pattern=m[4], arp_rate=m[5], attack_steps=t[0], attack_step_ms=t[1])
        steps = list(t[2]) + [[0, 0]] * 8
        for n in range(8):
            v["step%d_wave" % (n + 1)], v["step%d_pitch" % (n + 1)] = steps[n]
        return v

    def poly(name, o, f=no_filter, m=still, t=(0, 20, [])):
        return stack(name, 0, o, dict(o, cents=8), dict(o, cents=-8), f, m, t)

    def touch(loudness, brightness, v):
        return dict(v, velocity_loudness=loudness, velocity_brightness=brightness)

    names.update(osc=osc, stack=stack, poly=poly, touch=touch, kNoFilter=no_filter, kStill=still,
                 kUnused=osc(0, [0, 0, 0, 0]))
    body = re.search(r"kPresets\[\] = (\{.*?\n\});", source("qsid_presets.cpp"), re.S).group(1)
    return [dict(id=i, name=v["name"], group=group, saved=False, values=v)
            for i, (group, v) in enumerate(value(body, names))]


def more_presets(presets, wanted):
    """Copies under made-up names, to see how the page copes with a longer list."""
    groups = list(dict.fromkeys(p["group"] for p in presets))
    groups += ["Choir and voice", "Bells", "Sequences", "Game effects"]
    out = list(presets)
    for i in range(len(presets), wanted):
        old = presets[i % len(presets)]
        name = "%s %d" % (old["name"][:11], i)
        out.append(dict(id=i, name=name, group=groups[i % len(groups)], saved=False,
                        values=dict(old["values"], name=name)))
    return out


FIELDS = read_fields()
PRESETS = more_presets(read_presets(), args.sounds)


# Made-up data --------------------------------------------------------------

TUNES = [
    ("Harbour Lights", "Mika Solberg", "1987 Northpier", 3, 1, 1),
    ("Copper Moon", "D. Faulkner", "1988 Tin Robot", 1, 1, 1),
    ("Glasshouse Run", "Petra Voss", "1991 Larkfield", 5, 1, 1),
    ("Night Bus 49", "Mika Solberg", "1989 Northpier", 1, 1, 1),
    ("The Clockmaker's Daughter", "Owen Tarrant & Petra Voss", "1990 Larkfield", 12, 1, 1),
    ("Rainproof", "Juno Halloran", "2016 Juno Halloran", 1, 2, 1),
    ("Saltwater Arcade", "D. Faulkner", "1986 Tin Robot", 7, 1, 2),
    ("Zwölf Uhr Mittags", "Jörg Ahlbrecht", "1992 Blaupause", 2, 1, 1),
    ("Paper Tigers", "Elsie Marlowe", "2003 Quietwave", 1, 2, 1),
    ("Low Orbit Picnic", "Juno Halloran", "2019 Juno Halloran", 1, 2, 1),
    ("Furnace Level 2", "Owen Tarrant", "1988 Larkfield", 4, 1, 1),
    ("Magnolia Drive", "Elsie Marlowe", "2005 Quietwave", 1, 3, 3),
    ("Sixty Three Doors", "Petra Voss", "1990 Larkfield", 63, 1, 1),
    ("Tin Robot Theme", "D. Faulkner", "1985 Tin Robot", 1, 0, 0),
    ("Velvet Static", "Nils Okafor", "2021 Quietwave", 1, 2, 1),
    ("Last Tram Home", "Mika Solberg", "1990 Northpier", 2, 1, 1),
]


# How long the songs are, by tune: how, length and loop in ms. What is not here is "known" with a
# length made up from its number. "wait" comes out when the test or somebody asks for /__lengths
LENGTHS = {5: [("about", 203000, 198000)], 4: [("none", 0, 0)], 10: [("wait", 0, 0)], 14: [("known", 41000, 0)]}


def make_lengths(tune):
    made = [("known", 1000 * (95 + 37 * (tune["id"] * 5 + n) % 320), 1000 * (60 + 11 * n)) for n in range(tune["songs"])]
    made[:1] = LENGTHS.get(tune["id"], made[:1])
    if len(made) == 63:
        made[-2:] = [("crash", 0, 0), ("late", 0, 0)]  # only for /api/lengths?id=, as in songs_json() in main/lengths.cpp
    return made


def make_tune(i, row):
    title, author, year, songs, chip, clock = row
    name = re.sub(r"[^A-Za-z0-9]+", "_", title)
    return dict(id=i + 1, name=name, title=title, author=author, year=year, songs=songs, first=1,
                size=2900 + 731 * (i * 7 % 13), chip=chip, clock=clock, sids=1, rsid=False)


# Keyboards that can be plugged in: name, vendor, product. The first two share their numbers.
KEYBOARDS = [None, ("Mini Keys 25", 0x1234, 0x0001), ("Mini Keys 49", 0x1234, 0x0001), ("Pocket Pads 16", 0x4321, 0x0042)]
FAR_KEYBOARD = ("Stage 61", 0x5678, 0x0061)  # at the main board of the band
RANGES = dict(volume=(0, 255), chip=(0, 2), curve=(0, 19), digiboost=(0, 1), mute=(0, 7), songlength=(5, 3600),
              autonext=(0, 1), shuffle=(0, 1), repeat=(0, 2), midichannel=(0, 16), transpose=(-36, 36), light=(0, 100), band=(0, 1),
              silent=(0, 1), bandkeys=(0, 1), skin=(0, 63))
SETUP_ERROR = "That setup does not work"


class Board:
    """What the two boards would know."""

    def __init__(self):
        self.lock = threading.RLock()
        self.clients = []
        self.crowd, self.turned_away = 0, []
        self.tunes = [] if args.empty else [make_tune(i, t) for i, t in enumerate(TUNES)]
        self.next_id = 100
        self.library_serial = 1
        self.lengths_serial = len(self.tunes)
        self.lengths = {t["id"]: dict(found=make_lengths(t), typed={}, serial=i + 1) for i, t in enumerate(self.tunes)}
        if not args.empty:
            self.lengths[9]["typed"][1] = 150
        self.song_end = None
        self.scanned_last = []
        self.presets = list(PRESETS) + [
            dict(id=1000, name="Harbour Keys", group="Your sounds", saved=True,
                 values=dict(PRESETS[2]["values"], name="Harbour Keys"))]
        self.next_preset = 1001
        self.presets_serial = 1
        self.settings = dict(volume=180, chip=0, curve=0, digiboost=0, mute=0, songlength=180,
                             autonext=1, shuffle=0, repeat=1, midichannel=0, transpose=0, light=25, band=0, silent=0, bandkeys=1, skin=args.skin)
        self.setup = dict(mode=args.setup, voices=3, split=[48, 72], channels=[1, 2, 3],
                          transpose=[0, 0, 0], on=[1, 1, 1])
        start = {"single": [9, 0, 0], "split": [16, 0, 21], "channels": [2, 9, 21]}[args.setup]
        start[0] = next((i for i, p in enumerate(PRESETS) if p["name"] == args.sound), start[0])
        self.parts = [dict(preset=p, edited=False, values=dict(PRESETS[p]["values"])) for p in start]
        self.state = "stopped"
        self.tune = None
        self.demo = False
        self.song = 1
        self.mutes = {}  # by tune and song, as in main/mutes.cpp
        self.started = 0.0
        self.paused_at = 0.0
        self.notice = ""
        self.loads = 0
        self.refuse = False
        self.trouble = {}
        self.stats_asked = 0
        self.sound_demo, self.demo_page, self.demo_from = -1, None, 0  # the sound that plays its phrase
        self.keyboard = None if args.no_keyboard else KEYBOARDS[1]
        self.midi = mock_midi.Midi(self, FIELDS)
        first = self.midi.make_profile("Standard", "", 0, 0)
        if not args.no_keyboard:
            self.midi.profiles.clear()
            first = self.midi.make_profile("Mini Keys 25", *KEYBOARDS[1])
            self.midi.make_profile("Live set", *KEYBOARDS[1])
            self.midi.make_profile("Stage Piano 88", "Stage Piano 88", 0x0BAD, 0x0088)
        self.midi.active, self.midi.maps = first, first["maps"]
        if not args.no_keyboard:
            for m in (dict(source="controller", number=20, channel=1, target="field", name="cutoff"),
                      dict(source="controller", number=21, channel=1, target="field", name="resonance"),
                      dict(source="touch", channel=1, target="field", name="filter_lfo_depth"),
                      dict(source="key", number=36, channel=10, target="play")):
                self.midi.add(self.midi.make(m), True)
        self.wifi = dict(hotspot=False, hotspotName="QuantumSID-4C7A", joined=True, joining=False,
                         network="Example network", address="192.168.1.50", host="quantumsid",
                         signal=-52, problem="", scanning=False, resting=False)
        if args.first_start or args.wifi_away:
            self.wifi.update(hotspot=True, joined=False, address="", signal=0)
        if args.first_start:
            self.wifi["network"] = ""
        self.networks = [dict(name="Example network", signal=-52, secure=True),
                         dict(name="Upstairs guest", signal=-67, secure=False),
                         dict(name="Neighbour 2.4", signal=-81, secure=True)]
        self.scanned = not args.first_start
        self.band = dict(state="off", network="", id="", name="", place=0, removed=False, free=True, forNow=False,
                         plays=dict(keyboard=False, page=False, band=False), keyboard="", found=[])
        self.home = dict(self.wifi)
        self.notes = {}
        if self.tunes:
            self.play(5, 3)
            if self.state == "loading":
                self.state, self.started = "playing", mock_time() - 74

    # Player

    def ms(self):
        if self.state == "playing":
            return int((mock_time() - self.started) * 1000)
        return int(self.paused_at * 1000) if self.state == "paused" else 0

    def play(self, tune_id, song=0):
        found = [t for t in self.tunes if t["id"] == tune_id]
        if not found:
            return
        self.tune, self.demo, self.notice = found[0], False, ""
        self.song = song or self.tune["first"]
        if args.no_module:
            self.state, self.notice = "stopped", "The sound module is not connected"
            return
        if args.sound_off:
            self.state = "stopped"
            return
        # Loading takes a moment, and a newer request ends it
        self.loads += 1
        self.state = "loading"
        self.settings["mute"] = self.mutes.get((tune_id, self.song), 0)
        threading.Timer(0.15, self.loaded, [self.loads]).start()

    def loaded(self, number):
        with self.lock:
            if self.state == "loading" and self.loads == number:
                self.state, self.started = "playing", mock_time()
                self.tell(self.state_json())

    # The length of tunes

    def length_of(self, tune_id, song):
        """How, length and loop, as Record::of() in main/length.cpp has it."""
        own = self.lengths.get(tune_id)
        if not own or not 1 <= song <= len(own["found"]):
            return ("none", 0, 0)
        how, ms, loop = own["found"][song - 1]
        typed = own["typed"].get(song, 0) * 1000
        return ("typed", typed, loop if ms else typed) if typed else ("none" if how in ("late", "crash") else how, ms, loop)

    def lengths_changed(self, tune_id):
        self.lengths_serial += 1
        self.lengths[tune_id]["serial"] = self.lengths_serial

    def lengths_json(self, query):
        """None if there is no such tune."""
        first = {t["id"]: t["first"] for t in self.tunes}
        if "id" in query:
            number = int(query["id"][0])
            if number not in first:
                return None
            own = self.lengths[number]
            songs = [self.length_of(number, n + 1)[:2] + own["found"][n][:2] for n in range(len(own["found"]))]
            return dict(id=number, first=first[number], songs=songs)
        since = int(query.get("since", ["0"])[0])
        news = [i for i in first if self.lengths[i]["serial"] > since]
        return dict(serial=self.lengths_serial, tunes=[[i, self.length_of(i, first[i])[1], self.length_of(i, first[i])[0]] for i in news])

    def scan(self):
        """What was waiting is worked out."""
        for number, own in self.lengths.items():
            for n, (how, _, _) in enumerate(own["found"]):
                if how == "wait":
                    own["found"][n] = ("known", 83000 + 1000 * n, 80000)
                    self.scanned_last.insert(0, dict(id=number, song=n + 1, end="loops", ms=83000, loopMs=80000, workMs=4200, ranMs=166000))
                    self.lengths_changed(number)

    def type_length(self, body):
        number, song, seconds = body["id"], body["song"], body["seconds"]
        if number not in self.lengths:
            return "That tune is no longer in the library"
        if not 1 <= song <= len(self.lengths[number]["found"]) or not 0 <= seconds <= 3600:
            return "Enter a time from 0:01 to 60:00"
        self.lengths[number]["typed"][song] = seconds
        if not seconds and self.lengths[number]["found"][song - 1][0] in ("late", "crash"):
            self.lengths[number]["found"][song - 1] = ("wait", 0, 0)
        self.lengths_changed(number)
        return None

    def song_over(self):
        """The same as SongEnd in main/length.cpp."""
        how, length, loop = self.length_of(self.tune["id"], self.song) if self.tune else ("none", 0, 0)
        ms = self.ms()
        if self.state != "playing" or self.demo or not self.settings["autonext"] or not length:
            self.song_end = None
            return self.state == "playing" and not self.demo and bool(self.settings["autonext"]) and ms >= self.settings["songlength"] * 1000
        now = (self.tune["id"], self.song, self.started, how, length, loop)
        if not self.song_end or self.song_end[0] != now:
            end = length if ms <= length else length + -(-(ms - length) // loop) * loop if loop else ms
            self.song_end = (now, end)
        return ms >= max(self.song_end[1], 1000)

    def step(self, by):
        if not self.tunes:
            return
        ids = [t["id"] for t in self.tunes]
        at = ids.index(self.tune["id"]) if self.tune and self.tune["id"] in ids else -1
        self.play(ids[(at + by) % len(ids)])

    def player_action(self, body):
        what = body.get("do")
        if what == "play":
            self.play(body["id"], body.get("song", 0))
        elif what == "song" and self.tune:
            self.play(self.tune["id"], body["song"])
        elif what == "pause" and self.state in ("playing", "loading"):
            self.paused_at = mock_time() - self.started if self.state == "playing" else 0
            self.state = "paused"
        elif what == "resume":
            if self.state == "paused":
                self.started, self.state = mock_time() - self.paused_at, "playing"
            elif self.tune:
                self.play(self.tune["id"], self.song)
        elif what == "stop":
            self.state, self.notice = "stopped", ""
        elif what == "next":
            self.step(1)
        elif what == "previous":
            self.step(-1)
        elif what == "demo":
            self.tune, self.demo, self.notice = None, True, ""
            self.settings["mute"] = 0
            self.song, self.state, self.started = 1, "playing", mock_time()

    # Sounds

    def sound_action(self, body):
        part = self.parts[body.get("part", 0)]
        what = body.get("do")
        found = [p for p in self.presets if p["id"] == body.get("preset")]
        name = re.sub(r"[^\x20-\x7e]", "?", str(body.get("name", "")))[:15]
        if what in ("load", "setup", "quiet"):
            self.sound_demo = -1
        if what == "quiet":
            return None
        if what == "demo":
            if not found:
                return "That sound is no longer there"
            if args.no_module:
                return "The module does not answer, so nothing would be heard"
            self.sound_demo, self.demo_page, self.demo_from = found[0]["id"], body.get("page"), mock_time()
            if self.state != "stopped":
                self.state, self.notice = "stopped", "Stopped by a key"
        elif what == "load" and found:
            part.update(preset=found[0]["id"], edited=False, values=dict(found[0]["values"]))
        elif what == "setup":
            new = dict(self.setup, **{k: v for k, v in body.items() if k in self.setup})
            ok = (new["mode"] in ("single", "split", "channels") and new["voices"] in (1, 2, 3)
                  and 0 <= new["split"][0] <= new["split"][1] <= 127 and all(1 <= c <= 16 for c in new["channels"])
                  and all(-36 <= t <= 36 for t in new["transpose"]) and all(o in (0, 1) for o in new["on"]))
            if not ok:
                return SETUP_ERROR
            self.setup = new
        elif what == "load":
            return "That sound is no longer there"
        elif what in ("save", "duplicate") and not found:
            part["values"]["name"] = name
            self.presets.append(dict(id=self.next_preset, name=name, group="Your sounds", saved=True,
                                     values=dict(part["values"])))
            part.update(preset=self.next_preset, edited=False)
            self.next_preset += 1
            self.presets_serial += 1
        elif what == "save":
            found[0]["values"] = dict(part["values"])
            part["edited"] = False
        elif what == "rename" and found:
            found[0]["name"] = found[0]["values"]["name"] = part["values"]["name"] = name
            self.presets_serial += 1
        elif what == "delete" and found and found[0]["saved"]:
            self.presets.remove(found[0])
            self.presets_serial += 1
            for p in self.parts:
                if p["preset"] == found[0]["id"]:
                    p.update(preset=0, edited=True)
        elif what == "import":
            part["values"].update(body["values"], name=name)
            part["edited"] = True
        return None

    # What the keyboard's controls reach, called by mock_midi.py

    def part_of(self, m):
        return 0 if self.setup["mode"] == "single" else m["part"]

    def value_of(self, m):
        if m["target"] == "field":
            return self.parts[self.part_of(m)]["values"][m["name"]]
        return self.setup["on"][self.part_of(m)] if m["target"] == "part" else self.settings[m["target"]]

    def set_value(self, m, v):
        part = self.part_of(m)
        if m["target"] == "field":
            self.parts[part]["values"][m["name"]] = v
            self.parts[part]["edited"] = True
            self.tell(dict(type="fields", set=[[part, m["name"], v]]))
        elif m["target"] == "part":
            self.setup["on"][part] = v
            self.tell(self.sound_json())
        else:
            self.settings[m["target"]] = v

    def lifted(self):
        pass  # heard on the module only, the page keeps the sound's own value

    def press(self, m):
        what, part = m["target"], self.part_of(m)
        ids = [p["id"] for p in self.presets]
        if what in ("octaveup", "octavedown"):
            v = self.settings["transpose"] + (12 if what == "octaveup" else -12)
            if -36 <= v <= 36:
                self.settings["transpose"] = v
        elif what in ("nextsound", "previoussound"):
            at = ids.index(self.parts[part]["preset"]) if self.parts[part]["preset"] in ids else 0
            self.sound_action(dict(do="load", part=part, preset=ids[(at + (1 if what == "nextsound" else -1)) % len(ids)]))
        elif what == "sound" and m["sound"] in ids:
            self.sound_action(dict(do="load", part=part, preset=m["sound"]))
        elif what == "play":
            if self.state == "stopped" and not self.tune:
                self.step(1)
            else:
                self.player_action(dict(do="pause" if self.state in ("playing", "loading") else "resume"))
        elif what in ("stop", "nexttune", "previoustune"):
            self.player_action(dict(do=what.replace("tune", "")))
        elif what == "nextsong" and self.tune:
            self.play(self.tune["id"], self.song % self.tune["songs"] + 1)
        self.tell(self.sound_json())

    def plays_now(self):
        """The keyboard here goes first, then the one at the main board."""
        return self.keyboard or (FAR_KEYBOARD if self.band["keyboard"] else None)

    def keyboard_sends(self, data):
        """Messages as the keyboard would send them. The page sees them all in its monitor."""
        shown = [3]
        for message in data:
            status, a, b = (message + [0, 0])[:3]
            shown += [0 if self.keyboard else 2, status, a, b]
            kind = status & 0xF0
            if not self.midi.feed(status, a, b) and kind in (0x80, 0x90):
                if kind == 0x90 and b:
                    self.sound_demo = -1
                    if self.state != "stopped":
                        self.state, self.notice = "stopped", "Stopped by a key"
                    self.notes[a] = b
                else:
                    self.notes.pop(a, None)
        self.tell_binary(shown)
        self.tell(self.state_json())

    # What the page is told

    def state_json(self):
        t = self.tune or {}
        module = not args.no_module
        size = sum(x["size"] for x in self.tunes)
        how, length, _ = self.length_of(t.get("id", 0), self.song)
        return dict(
            type="state",
            player=dict(state=self.state, id=t.get("id", 0), demo=self.demo, song=self.song,
                        songs=1 if self.demo else t.get("songs", 0),
                        title="Built-in demo" if self.demo else t.get("title", ""),
                        author=t.get("author", ""), year=t.get("year", ""), name=t.get("name", ""),
                        ms=self.ms(), length=length, lengthIs=how, notice=self.notice, clock=0 if self.demo else t.get("clock", 0),
                        chip=self.settings["chip"] or (2 if t.get("chip") == 2 else 1)),
            settings=self.settings,
            module=dict(dict(connected=module, matches=module, soundOff=args.sound_off, version="0.1.0", protocol=1, sids=1,
                        flash=4194304, maxTune=65662, state=1 if self.state == "playing" else 0,
                        cpu=31, underruns=0, dropped=0, badFrames=0, timeouts=0, restarts=0,
                        worstUs=1240), **self.trouble.get("module", {})),
            usb=dict(state="ready" if self.keyboard else "empty", ever=not args.no_keyboard,
                     name=self.keyboard[0] if self.keyboard else "", errors=0, recoveries=0),
            midi=self.midi.state_json(),
            wifi=self.wifi,
            band=self.band,
            library=dict(ok=True, ready=True, count=len(self.tunes), serial=self.library_serial,
                         lengths=self.lengths_serial,
                         total=12451840, used=262144 + size),
            sound=dict(presets=self.presets_serial, demo=self.sound_demo),
            system=dict(version="0.1.0", build="1a2b3c4", uptime=4211, heap=182000, heapLow=151000))

    def stats_json(self):
        self.stats_asked += 1
        known = not args.no_module and not args.old_module and self.stats_asked > 1  # the first one only makes the board ask
        module = dict(tooOld=args.old_module, known=known)
        asked = min(self.stats_asked, 2) if args.frozen else self.stats_asked
        if known:
            module.update(chip=2350, revision=2, cores=2, hz=150000000, temperature=313 + asked % 3, worst=543,
                          uptime=4205, restart="", lineErrors=0, lostBytes=0)
        own = dict(revision=2, cores=2, hz=240000000, flash=16777216, load=[14, 3] if asked > 1 else [-1, -1],
                   temperature=446, heap=182000, heapLow=151000, psram=6100000, psramTotal=7340032, uptime=4211, restart="",
                   reset=dict(reason=1, raw=[1, 1]), sensor=dict(missed=0, longest=21),
                   hotspotDevices=1 if self.wifi["hotspot"] else -1)
        module.update(self.trouble.get("figures", {}) if known else {})
        own.update(self.trouble.get("board", {}))
        jobs = [(number, n + 1) for number, one in self.lengths.items() for n, f in enumerate(one["found"]) if f[0] == "wait"]
        number, song = jobs[0] if jobs else (0, 0)
        scan = dict(waiting=len({j[0] for j in jobs}), paused=False, off=False, crashes=0, crashedId=0, crashedSong=0, stackFree=3100, id=number, song=song, workMs=2600 if jobs else 0,
                    done=len(self.scanned_last), last=self.scanned_last[:16])
        scan.update(self.trouble.get("lengths", {}))
        figures = dict(module=module, board=own, lengths=scan)
        if self.settings["band"] and self.band["network"]:
            figures["radio"] = dict(dict(gaps=0, longestMs=0, restarts=0), **self.trouble.get("radio", {}))
        return figures

    def sound_json(self):
        refused = "The module refused this sound: Value out of range" if self.refuse else ""
        return dict(type="sound", setup=self.setup, parts=[dict(p, problem=refused) for p in self.parts])

    def tell(self, *messages):
        for m in messages:
            data = json.dumps(m).encode()
            for c in list(self.clients):
                c.send(1, data)

    def tell_binary(self, data):
        for c in list(self.clients):
            c.send(2, bytes(data))

    # Three voices that move like a tune would

    def registers(self):
        regs = bytearray(25)
        voices = []
        if self.state == "playing":
            t = mock_time() - self.started
            beat = int(t * 7.5)
            into = t * 7.5 - beat
            chord = [[0, 3, 7, 12], [-4, 0, 3, 8], [3, 7, 10, 15], [-2, 2, 5, 10]][beat // 16 % 4]
            bass = [0, 0, 12, 0, 7, 0, 12, 10][beat % 8]
            lead = [12, 15, 19, 15, 24, 22, 19, 17, 15, 17, 19, 12, 14, 15, 7, 10][beat // 2 % 16]
            wobble = math.sin(t * 36) * 0.18
            voices = [(33 + chord[0] + bass, 0x41, 0.5 + 0.35 * math.sin(t * 1.3), math.exp(-into * 1.1)),
                      (57 + chord[int(t * 50) % 4], 0x21, 0, 0.62),
                      (57 + lead + wobble, 0x41 if beat // 16 % 2 else 0x11, 0.28 + 0.2 * math.sin(t * 2.1),
                       0.55 + 0.45 * math.exp(-((t * 3.75) % 1) * 2))]
            cutoff = int(700 + 520 * math.sin(t * 0.9))
            regs[21], regs[22] = cutoff & 7, cutoff >> 3
            regs[23], regs[24] = 0x93, 0x1F
        elif self.sound_demo >= 0:
            v = next((p["values"] for p in self.presets if p["id"] == self.sound_demo), self.parts[0]["values"])
            step = int((mock_time() - self.demo_from) / 0.6)
            chord = [(60, 64, 67), (57, 60, 64), (57, 60, 65), (59, 62, 67)][step % 4]
            for i in range(v["mode"] + 1 if v["mode"] else 3):  # not the board's phrase, only something that moves
                n = i + 1 if v["mode"] else 1
                voices.append((chord[0 if v["mode"] else i], v["osc%d_wave" % n] << 4 | 1,
                               v["osc%d_pulse_width" % n] / 4096.0, 0.7))
            if step >= 5:
                self.sound_demo = -1
        elif self.notes and self.setup["mode"] != "single":
            for i, note in enumerate(list(self.notes)[-3:]):
                v = self.parts[i]["values"]
                voices.append((note, v["osc1_wave"] << 4 | 1, v["osc1_pulse_width"] / 4096.0, 0.8))
        elif self.notes:
            v = self.parts[0]["values"]
            held = list(self.notes)[-3:]
            if v["mode"]:
                held = [held[-1]] * (v["mode"] + 1)
            for i, note in enumerate(held):
                n = i + 1 if v["mode"] else 1
                voices.append((note + v["osc%d_semitones" % n] + v["osc%d_cents" % n] / 100.0,
                               v["osc%d_wave" % n] << 4 | 1, v["osc%d_pulse_width" % n] / 4096.0, 0.8))
            regs[21], regs[22] = v["cutoff"] & 7, v["cutoff"] >> 3
            regs[23], regs[24] = v["resonance"] << 4 | v["osc1_filter"], v["filter_mode"] << 4 | 15
        env = [0, 0, 0]
        for i, (note, control, pulse, level) in enumerate(voices[:3]):
            if self.settings["mute"] >> i & 1:
                continue
            f = min(65535, int(440 * 2 ** ((note - 69) / 12.0) * 16777216 / 985248))
            width = int(max(0.02, min(0.98, pulse)) * 4096)
            struct.pack_into("<HHBBB", regs, i * 7, f, width, control, 0x09, 0xA8)
            env[i] = int(max(0, min(1, level)) * 255)
        return bytes([2, 0]) + bytes(regs) + bytes(env)

    def run(self):
        tick = 0
        riff = [60, 63, 67, 70, 72, 67]
        while True:
            time.sleep(0.04)
            tick += 1
            with self.lock:
                if not self.clients:
                    continue
                self.tell_binary(self.registers())
                if self.keyboard and tick % 12 == 0 and self.state == "playing" and not args.frozen:
                    # Only for the monitor. Real ones would stop the tune.
                    n = riff[tick // 12 % len(riff)]
                    self.tell_binary([3, 0, 0x80, riff[(tick // 12 - 1) % len(riff)], 0,
                                      0, 0x90, n, random.randint(60, 118)])
                if tick % 25 == 0:
                    if self.song_over():
                        if self.settings["repeat"] == 2:
                            self.play(self.tune["id"], self.song)
                        else:
                            self.step(1)
                    self.tell(self.state_json())


board = Board()


class Client:
    """One WebSocket connection, only what the page uses of RFC 6455."""

    def __init__(self, connection):
        self.connection = connection
        self.lock = threading.Lock()
        self.page = None  # the number the page made up for itself

    def send(self, opcode, data):
        head = bytes([0x80 | opcode])
        if len(data) < 126:
            head += bytes([len(data)])
        elif len(data) < 65536:
            head += struct.pack(">BH", 126, len(data))
        else:
            head += struct.pack(">BQ", 127, len(data))
        try:
            with self.lock:
                self.connection.sendall(head + data)
        except OSError:
            if self in board.clients:
                board.clients.remove(self)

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
            with board.lock:
                if first & 15 == 2 and data[:1] == b"\x01":
                    self.notes(data[1:])
                elif first & 15 == 1:
                    self.change(json.loads(data.decode()))

    def notes(self, data):
        for i in range(0, len(data) - 2, 3):
            status, note, velocity = data[i:i + 3]
            if status & 0xF0 == 0x90 and velocity:
                if board.state != "stopped" or board.sound_demo >= 0:
                    if board.state != "stopped":
                        board.state, board.notice = "stopped", "Stopped by a key"
                    board.sound_demo = -1
                    board.tell(board.state_json())
                board.notes[note] = velocity
            else:
                board.notes.pop(note, None)

    def change(self, m):
        if "page" in m:
            self.page = m["page"]
            return
        field = next(f for f in FIELDS if f["key"] == m["field"])
        v = max(field["min"], min(field["max"], int(m["value"])))
        board.parts[m["part"]]["values"][m["field"]] = v
        board.parts[m["part"]]["edited"] = True
        board.tell(dict(type="fields", set=[[m["part"], m["field"], v]]))


CSP = ("default-src 'self'; connect-src 'self' ws:; img-src 'self' data:; "
       "style-src 'self' 'unsafe-inline'; base-uri 'none'; form-action 'none'")
TYPES = {".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8",
         ".js": "text/javascript; charset=utf-8"}


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *_):
        pass

    def reply(self, code, data, kind="application/json"):
        if not isinstance(data, bytes):
            data = json.dumps(data).encode()
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Content-Security-Policy", CSP)
        self.send_header("Cache-Control", "no-store" if self.path.startswith("/api/") else "no-cache")  # as the board does
        self.end_headers()
        self.wfile.write(data)

    def portal_page(self):
        """The one from main/portal.cpp, leading to this server instead of the board."""
        with open(os.path.join(HERE, "..", "main", "portal.cpp"), encoding="utf-8") as f:
            source = f.read().split("const char kPage[] =")[1].split(";\n", 1)[0]
        page = "".join(json.loads(s) for s in re.findall(r'"(?:[^"\\]|\\.)*"', source))
        return page.replace("http://192.168.4.1/", "http://localhost:%d/" % args.port).encode()

    def do_GET(self):
        url = urlparse(self.path)
        if self.headers.get("Host", "").split(":")[0] not in ("localhost", "127.0.0.1", "192.168.4.1", "quantumsid.local", "quantumsid-ab12.local"):
            if board.wifi["hotspot"]:
                return self.reply(200, self.portal_page(), TYPES[".html"])
            return self.reply(403, dict(error="Open this board by its address or as quantumsid.local"))
        with board.lock:
            lists = {"/api/fields": lambda: dict(curves=20, fields=FIELDS, targets=mock_midi.targets_json()),
                     "/api/midi": lambda: board.midi.json(),
                     "/api/presets": lambda: [dict({k: p[k] for k in ("id", "name", "group", "saved")},
                                                   mode=p["values"]["mode"]) for p in board.presets],
                     "/api/tunes": lambda: board.tunes,
                     "/api/state": board.state_json, "/api/sound": board.sound_json,
                     "/api/stats": board.stats_json,
                     "/api/wifi": lambda: dict(board.wifi, networks=board.networks if board.scanned else [])}
            answer = lists[url.path]() if url.path in lists else None
        if answer is not None:
            return self.reply(200, answer)
        if url.path == "/api/lengths":
            with board.lock:
                answer = board.lengths_json(parse_qs(url.query))
            return self.reply(200, answer) if answer else self.reply(404, dict(error="That tune is no longer in the library"))
        if url.path == "/ws":
            return self.reply(403, {}) if args.no_live else self.websocket()
        if url.path in ("/__midi", "/__plug", "/__refuse", "/__full", "/__far", "/__guest", "/__band", "/__stats", "/__lengths", "/__odd", "/__crowd", "/__pages"):
            return self.reply(200, self.work(url.path, url.query))
        if url.path == "/__done":  # the page test is over
            tested.set()
            return self.reply(200, {})
        if url.path == "/__wait":  # holds back the page's load event for a screenshot
            if url.query == "test":
                tested.wait(120)
            else:
                time.sleep(2.5)
            return self.reply(200, b"<svg xmlns='http://www.w3.org/2000/svg'/>", "image/svg+xml")
        if url.path == "/__help":
            return self.reply(200, ("setTimeout(() => { for (const d of $$('details')) d.open = true;"
                                    " const i = $$('.info[data-help=\"%s\"]').find((b) => b.offsetParent);"
                                    " i.click(); }, 1200);"
                                    % re.sub(r"\W", "", url.query)).encode(), TYPES[".js"])
        if url.path == "/__chord":
            notes = re.sub(r"[^\d,]", "", url.query)
            return self.reply(200, ("setInterval(() => { for (const n of [%s]) if (socket && sound && !heldKeys.has('shot' + n))"
                                    " press('shot' + n, n); wordsAt = 0; }, 50);"
                                    % notes).encode(), TYPES[".js"])
        if url.path == "/__map":
            what, turn = (unquote(url.query) + "&").split("&")[:2]
            return self.reply(200, ("""setTimeout(() => {
                const box = $$('[data-map="%s"]').find((b) => b.getClientRects().length);
                if (!box.closest('.deck')) box.scrollIntoView({ block: 'center' });
                marks.get(box).click();
                if (!'%s') return;
                if (mapper.step === 'set') listen();
                setTimeout(() => fetch('/__midi?%s'), 500); }, 900);"""
                                    % (re.sub(r"[^\w ]", "", what), turn and 1, re.sub(r"[^\w,;]", "", turn))).encode(), TYPES[".js"])
        if url.path == "/__tab":
            return self.reply(200, ("setTimeout(() => { openBrowser(true); showTab('%s'); }, 800);"
                                    % re.sub(r"\W", "", url.query)).encode(), TYPES[".js"])
        if url.path == "/__find":
            words, notes, kind = (re.sub(r"[^\w ,]", "", unquote(url.query)) + ",,").split(",")[:3]
            return self.reply(200, ("setTimeout(() => { Object.assign(finding, { words: '%s', notes: '%s' || 'all', kind: '%s' });"
                                    "$('find').value = finding.words; for (const r of $$('#find-notes input')) r.checked = r.value === finding.notes;"
                                    "openBrowser(true); showFound(); }, 900);" % (words, notes, kind)).encode(), TYPES[".js"])
        if url.path == "/__fold":
            return self.reply(200, b"setTimeout(() => { openBrowser(false); scrollTo(0, %d); }, 900);" % int(url.query or 0), TYPES[".js"])
        if url.path == "/__edit":
            return self.reply(200, b"setTimeout(() => editMap(%d), 1200);" % int(url.query or 0), TYPES[".js"])
        if url.path == "/__join":  # with --first-start: the password asked for, or the network joined
            return self.reply(200, ("""setTimeout(() => { chooseNetwork({ name: 'Example network', secure: true });
                if ('%s') { $('join-pass').value = 'password'; $('join').requestSubmit(); } }, 900);"""
                                    % ("done" if url.query == "done" else "")).encode(), TYPES[".js"])
        if url.path == "/__phone":  # the page in a phone's width, headless browsers stop at about 500
            page = re.sub(r"[^a-z=]", "", url.query)
            page = "&" + page if "=" in page else page and "#" + page
            return self.reply(200, ("<!DOCTYPE html><body style='margin:0'><iframe src='/?shot%s' style='border:0;"
                                    "display:block;width:390px;height:100vh'></iframe>" % page).encode(), TYPES[".html"])
        name = "index.html" if url.path == "/" else url.path.lstrip("/")
        path = os.path.join(HERE if name == "page_test.js" else WEB, os.path.basename(name))
        kind = TYPES.get(os.path.splitext(path)[1])
        if not kind or not os.path.isfile(path):
            return self.reply(404, dict(error="No such page"))
        with open(path, "rb") as f:
            data = f.read()
        query = parse_qs(url.query, keep_blank_values=True)
        if "chord" in query:  # piano keys shown as held, for a picture: /?chord=48,55
            data = data.replace(b"</body>", b"<script src='/__chord?%s'></script></body>"
                                % re.sub(r"[^\d,]", "", query["chord"][0]).encode())
        if "find" in query:  # the list of sounds with a filter in use, for a picture: /?find=pad,chords,Basses
            data = data.replace(b"</body>", b"<script src='/__find?%s'></script></body>"
                                % quote(query["find"][0]).encode())
        if "fold" in query:  # the list of sounds away, for a picture: /?fold#sounds. fold=400 scrolls, to be seen in a frame
            data = data.replace(b"</body>", b"<script src='/__fold?%d'></script></body>" % int(query["fold"][0] or 0))
        if "help" in query:  # the first help with this name open, for a picture: /?help=cutoff#sounds
            data = data.replace(b"</body>", b"<script src='/__help?%s'></script></body>"
                                % re.sub(r"\W", "", query["help"][0]).encode())
        if "edit" in query:  # one control open for changes, for a picture: /?edit=2#midi
            data = data.replace(b"</body>", b"<script src='/__edit?%d'></script></body>" % int(query["edit"][0] or 0))
        if "join" in query:  # a step of the first setup, for a picture: /?join=ask or /?join=done
            data = data.replace(b"</body>", b"<script src='/__join?%s'></script></body>" % query["join"][0].encode())
        if "tab" in query:  # a tab of the panel, for a picture: /?tab=knobs#sounds
            data = data.replace(b"</body>", b"<script src='/__tab?%s'></script></body>"
                                % re.sub(r"\W", "", query["tab"][0]).encode())
        if "map" in query:  # the dialog beside a control, for a picture: /?map=field%20cutoff&turn=b0,22,60#sounds
            data = data.replace(b"</body>", b"<script src='/__map?%s&%s'></script></body>" % (
                quote(query["map"][0]).encode(), quote(query.get("turn", [""])[0]).encode()))
        if "shot" in query:
            data = data.replace(b"</body>", b"<img src='/__wait' alt='' style='display:none'></body>")
        if "test" in query:
            data = data.replace(b"</body>", b"<script src='/page_test.js'></script>"
                                b"<img src='/__wait?test' alt='' style='display:none'></body>")
        return self.reply(200, data, kind)

    def work(self, path, query):
        """What a hand on the keyboard would do. Answers with what went to the module."""
        with board.lock:
            board.midi.sent.clear()
            if path == "/__midi":
                board.keyboard_sends([[int(m.split(",")[0], 16)] + [int(n) & 127 for n in m.split(",")[1:]]
                                      for m in query.split(";")])
            elif path == "/__stats":  # figures that are not well, as JSON, and how often they were asked for
                board.trouble = json.loads(unquote(query) or "{}")
                board.tell(board.state_json())
                return dict(asked=board.stats_asked)
            elif path == "/__lengths":
                board.scan()
            elif path == "/__pages":
                return [len(board.clients), len(board.notes)]
            elif path == "/__crowd":
                board.crowd, away, board.turned_away = int(query or 0), board.turned_away, []
                return away
            elif path == "/__refuse":
                board.refuse = query == "1"
            elif path == "/__full":
                board.midi.unsaved = board.midi.active if query == "1" else None
                board.midi.changed()
            elif path == "/__band":
                if query == "added":  # on the page of the main board
                    board.settings["band"] = 1
                    board.band.update(state="in", network="QuantumBand-12AB", id="0200000012AB", name="Rehearsal room", place=1,
                                      removed=False, free=False, forNow=True)
                elif query == "removed":
                    board.settings["band"] = 0
                    board.band.update(state="off", place=0, removed=True, free=True, forNow=False, keyboard="")
                elif query == "away":
                    board.band.update(state="looking", free=True)
            elif path == "/__guest":
                board.midi.guest = query == "1"
                board.midi.changed()
            elif path == "/__odd":
                # Markup that a page must show as it is. Never in the screenshots of the manual
                board.networks[1]["name"] = "Upstairs <b>guest</b><img src=x onerror=\"document.title='hit'\">" if query == "1" else "Upstairs guest"
            else:
                if path == "/__far":
                    board.band["keyboard"] = FAR_KEYBOARD[0] if query == "1" else ""
                else:
                    board.keyboard = KEYBOARDS[int(query)]
                board.notes.clear()
                if board.plays_now():
                    board.midi.plugged(board.plays_now())
                else:
                    board.midi.rest()
                    board.midi.learning = None
            board.tell(board.state_json(), board.sound_json())
            return dict(sent=list(board.midi.sent))

    def websocket(self):
        if board.crowd == 2:
            self.close_connection = True
            while board.crowd == 2:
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
        if board.crowd:
            board.turned_away.append(time.time())
            self.close_connection = True
            return
        client = Client(self.connection)
        with board.lock:
            client.send(1, json.dumps(board.state_json()).encode())
            client.send(1, json.dumps(board.sound_json()).encode())
            if args.frozen and board.keyboard and board.state == "playing":  # the riff of run() at once, the same each time
                riff, dice = [60, 63, 67, 70, 72, 67], random.Random(FROZEN_SEED)
                client.send(2, bytes([3] + [b for i, n in enumerate(riff) for b in (0, 0x80, riff[i - 1], 0, 0, 0x90, n, dice.randint(60, 118))]))
            board.clients.append(client)
        try:
            client.serve()
        except OSError:
            pass
        with board.lock:
            board.notes.clear()
            if board.midi.learner in (None, client.page):
                board.midi.learning = None
            if client in board.clients:
                board.clients.remove(client)
            if client.page is not None and client.page == board.demo_page:
                board.sound_demo = -1
        self.close_connection = True

    def do_POST(self):
        url = urlparse(self.path)
        size = int(self.headers.get("Content-Length", 0))
        data = self.rfile.read(min(size, 4 << 20))
        if self.headers.get("X-QuantumSID") is None:
            return self.reply(403, dict(error="This request did not come from the page"))
        with board.lock:
            if url.path == "/api/tunes":
                return self.add_tune(parse_qs(url.query).get("name", ["tune.sid"])[0], data)
            if url.path == "/api/update":  # an ESP32 image starts with this byte
                return self.reply(200, {}) if data[:1] == b"\xe9" else self.reply(
                    400, dict(error="This is not firmware for this board"))
            body = json.loads(data.decode())
            problem = None
            if url.path == "/api/player":
                board.player_action(body)
            elif url.path == "/api/settings":
                for key, v in body.items():
                    if key not in RANGES or isinstance(v, bool) or not RANGES[key][0] <= v <= RANGES[key][1]:
                        problem = "That setting does not take this value"
                        break
                    board.settings[key] = v
                    if key == "mute" and board.tune:
                        board.mutes[(board.tune["id"], board.song)] = v
            elif url.path == "/api/sound":
                problem = board.sound_action(body)
                board.tell(board.state_json(), board.sound_json())
            elif url.path == "/api/midi":
                problem = board.midi.action(body)
                board.tell(board.sound_json())
            elif url.path == "/api/wifi":
                self.wifi(body)
            elif url.path == "/api/band":
                problem = self.band(body)
            elif url.path == "/api/tunes/edit":
                problem = self.edit_tunes(body)
            else:
                return self.reply(404, dict(error="No such page"))
            board.tell(board.state_json())
        return self.reply(400, dict(error=problem)) if problem else self.reply(200, {})

    def band(self, body):
        """The main board is heard after a moment, and lets this one in a little later."""
        if body["do"] == "look":
            board.wifi["scanning"] = True
        elif body["do"] == "forget":
            board.band.update(state="off", network="", id="", name="", place=0, keyboard="", removed=False, free=True, forNow=False)
            board.wifi.update(board.home, resting=False)
        elif body["do"] == "choose" and re.fullmatch("QuantumBand-[0-9A-F]{4}", str(body.get("name"))) and re.fullmatch("[0-9A-F]{12}", str(body.get("id"))):
            board.band.update(state="looking", network=body["name"], id=body["id"], place=0, removed=False, free=False)
            board.wifi.update(hotspot=True, joined=False, address="", signal=0, resting=True)
        else:
            return "That request makes no sense"

        def later(step):
            with board.lock:
                if body["do"] == "look":
                    board.wifi["scanning"] = False
                    board.band["found"] = [dict(name="QuantumBand-12AB", id="0200000012AB", signal=-48),
                                           dict(name="QuantumBand-12AB", id="0200000099AB", signal=-60),
                                           dict(name="QuantumBand-90EF", id="0200000090EF", signal=-80)]
                elif board.band["state"] != "off" and step == 1:
                    board.band.update(state="waiting", name="Rehearsal room")
                elif board.band["state"] != "off":
                    board.band.update(state="in", place=1, keyboard=FAR_KEYBOARD[0], plays=dict(keyboard=False, page=False, band=True))
                    board.wifi.update(hotspot=False, address="192.168.4.3", host="quantumsid-ab12")
                    board.midi.plugged(board.plays_now())
                    board.tell(board.sound_json())
                board.tell(board.state_json())

        for step in (1, 2) if body["do"] == "choose" else (1,) if body["do"] == "look" else ():
            threading.Timer(0.6 * step, later, [step]).start()
        return None

    def wifi(self, body):
        """Both take a moment. With the password "wrong password" joining fails."""
        if body["do"] == "scan":
            board.wifi["scanning"] = True

            def found():
                with board.lock:
                    board.wifi["scanning"], board.scanned = False, True
                    board.tell(board.state_json())

            threading.Timer(0.6, found).start()
        if body["do"] == "forget":
            board.wifi.update(network="", joined=False, joining=False, hotspot=True, address="", signal=0)
        if body["do"] != "join":
            return
        old = dict(board.wifi)
        board.wifi.update(network=body["name"], joined=False, joining=True, problem="")

        def done():
            with board.lock:
                if body.get("password") == "wrong password":
                    board.wifi.update(old, joining=False, hotspot=True, problem="The network refused the password")
                else:
                    board.wifi.update(joined=True, joining=False, address="192.168.1.50", signal=-52)
                board.tell(board.state_json())

        threading.Timer(5 if args.no_live else 0.6, done).start()

    def edit_tunes(self, body):
        what = body["do"]
        if what == "length":
            return board.type_length(body)
        if what == "delete":
            for number in body["ids"]:
                board.lengths.pop(number, None)
            board.tunes = [t for t in board.tunes if t["id"] not in body["ids"]]
        elif what == "rename":
            for t in board.tunes:
                if t["id"] == body["id"]:
                    t["name"] = re.sub(r"(?i)(?<=.)\.sid$", "", body["name"])
        elif what == "order":
            board.tunes.sort(key=lambda t: body["ids"].index(t["id"]))
        elif what == "erase":
            board.tunes = []
            board.lengths = {}
        board.library_serial += 1
        return None

    def add_tune(self, name, data):
        if len(data) < 124 or data[:4] not in (b"PSID", b"RSID"):
            return self.reply(400, dict(error="This is not a SID tune"))
        songs, first = struct.unpack(">HH", data[14:18])
        flags = struct.unpack(">H", data[118:120])[0]

        def words(at):
            return data[at:at + 32].split(b"\0")[0].decode("latin-1")

        name = re.sub(r"(?i)(?<=.)\.sid$", "", name)
        board.tunes.append(dict(id=board.next_id, name=name, title=words(22), author=words(54),
                                year=words(86), songs=songs, first=first, size=len(data),
                                chip=flags >> 4 & 3, clock=flags >> 2 & 3, sids=1, rsid=data[:1] == b"R"))
        board.lengths[board.next_id] = dict(found=[("wait", 0, 0)] * songs, typed={}, serial=0)
        board.lengths_changed(board.next_id)
        board.next_id += 1
        board.library_serial += 1
        board.tell(board.state_json())
        return self.reply(200, dict(id=board.next_id - 1))


threading.Thread(target=board.run, daemon=True).start()
print("http://localhost:%d" % args.port, flush=True)
try:
    ThreadingHTTPServer(("127.0.0.1", args.port), Handler).serve_forever()
except KeyboardInterrupt:
    pass
