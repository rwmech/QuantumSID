#!/usr/bin/env python3
# mock_loops.py
# Description: the page of the main board on this PC with the looper in it. The band is the made-up
#              one of mock_main.py, the looper and its clock are the real ones, compiled for the PC
# Status: complete for loops and a song as a MIDI file, as the board answers. The firmware has them too, in main_board/looping.cpp. That part, which
#         gives the keyboard to the instrument that records, is not in here
# Required: Python 3.7 or later, mock_main.py, main_board/loops/run.py with a g++ and cJSON
#
#   python main_board/tools/mock_loops.py   then open http://localhost:8082/#loops
#   --port 8090         another port
#   --cxx g++           the compiler
#   --demo              loops to look at, and the clock runs
#   Everything else goes to mock_main.py
#
# From the address bar or a script, besides what mock_main.py has:
#   /__key?2,60,100,30           a key of the instrument at place 2, pressed 30 ms ago. Velocity 0 lets go
#   /__played                    what the looper has sent to the instruments since: time, place, 3 bytes
#
# mock_main.py is not changed. What this file would put into the page while it serves is in
# PATCHES, empty since the page has the looper itself.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import json
import math
import os
import random
import struct
import subprocess
import sys
import threading
import time
from http.server import ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "loops"))
import run as loops  # noqa: E402

parser = argparse.ArgumentParser(add_help=False)
parser.add_argument("--port", type=int, default=8082)
parser.add_argument("--cxx", default="g++")
parser.add_argument("--demo", action="store_true")
mine, rest = parser.parse_known_args()

# mock_main.py starts its server at the end. Everything before that is wanted here
sys.argv = [sys.argv[0]] + rest
with open(os.path.join(HERE, "mock_main.py"), encoding="utf-8") as f:
    exec(compile(f.read().split("\nthreading.Thread(target=band.run")[0], "mock_main.py", "exec"), globals())

# (in which file, text that is there once, what comes in its place)
PATCHES = []

# What a pad can do with loops, as main_board/knobs.h has it
TARGETS += [dict(name=n, kind="press", unit=False, adds=False, low=0, high=0)  # noqa: F821, from mock_main.py
            for n in ("looprecord", "loopstop", "loopmute", "looptake", "loopundo")]


class Engine:
    """The program of loops/loop_host.cpp. One question, one answer."""

    def __init__(self):
        self.program = subprocess.Popen([loops.build_host(mine.cxx)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, universal_newlines=True, bufsize=1)
        self.sent = []

    @staticmethod
    def now():
        return time.perf_counter_ns() // 1000 + 1000000

    def ask(self, what, *more):
        self.program.stdin.write(" ".join(map(str, (what, self.now()) + more)) + "\n")
        self.program.stdin.flush()
        answer = self.program.stdout.readline()
        if not answer:
            raise SystemExit("the looper has stopped, the last question was " + what)
        return answer[:-1]

    def take(self, text):
        """Messages of the looper. The keys light up on the Live page, as those of a person do."""
        for one in filter(None, text.split(";")):
            at, track, status, a, b = one.split()
            self.sent.append([int(at), int(track) + 1, int(status, 16), int(a), int(b)])
            if status[0] == "9" and int(b):
                band.lights |= 1 << int(track)
        del self.sent[:-20000]

    def tell(self, what, *more):
        self.take(self.ask(what, *more))

    def request(self, what, data):
        """What is wrong, or None, and the number the loop has now."""
        sent, wrong, changed = self.ask(what, data).split("\t")
        self.take(sent)
        return wrong or None, int(changed)


class LoopBand(Band):  # noqa: F821, it comes from mock_main.py
    def state_json(self):
        s = json.loads(engine.ask("S"))
        beat = s["beat"] + s["since"] * s["tempo"] / 6e9
        whole = max(math.floor(beat), 0)
        self.running, self.tempo, self.beats = s["running"], s["tempo"], s["beats"]
        out = Band.state_json(self)  # noqa: F821
        out["clock"] = dict(running=s["running"], tempo=s["tempo"], beats=s["beats"], beat=whole, ms=round((beat - whole) * 6e6 / s["tempo"]))
        out["loops"] = s["loops"]
        return out

    def set_tempo(self, tempo):
        engine.tell("M", tempo, self.beats)

    def clock(self, body):
        what = body.get("do")
        if what == "run" and not self.running:
            engine.tell("R", engine.now() + 50000)
        elif what in ("run", "stop"):
            engine.tell("H")
        elif what == "beats" and not self.running and isinstance(body.get("beats"), int) and 1 <= body["beats"] <= 9:
            engine.tell("M", self.tempo, body["beats"])
        else:
            return Band.clock(self, body)  # noqa: F821
        self.state_json()
        return None

    def keyboard_sends(self, data):
        Band.keyboard_sends(self, data)  # noqa: F821
        if self.chosen:
            engine.tell("K", self.chosen - 1, *data, engine.now())

    def listen(self):
        """The task of the radio, so to say."""
        told = ""
        while True:
            time.sleep(0.004)
            with self.lock:
                engine.tell("T")
                now = engine.ask("S").split('"loops"')[1]
                if now != told:  # what a round of the loop changes by itself, and notes that came in
                    told = now
                    self.tell()


MOST_FILE = 512 * 1024  # as band::kMostFile


def instruments():
    """As Looping::instruments() has them: [track, drums, name] and the name of each track."""
    names = [None] * 12
    for u in band.units:
        names[u["place"] - 1] = u["name"]
    return [[u["place"] - 1, u["kind"] == "sampler", u["name"]] for u in band.units], names


class LoopHandler(Handler):  # noqa: F821
    def do_GET(self):
        url = urlparse(self.path)
        if url.path == "/api/song.mid":
            date = int((parse_qs(url.query).get("date") or ["0"])[0] or 0)
            with band.lock:
                data = bytes.fromhex(engine.ask("W", date, json.dumps(instruments()[1])))
            if not data:
                return self.reply(507, dict(error="The loops are more than fits in a MIDI file of 512 KB"))
            return self.reply(200, data, "audio/midi")
        if url.path == "/api/loop":
            q = parse_qs(url.query)
            with band.lock:
                data = bytes.fromhex(engine.ask("P", int(q.get("track", ["-1"])[0]), int(q.get("slot", ["-1"])[0])))
            return self.reply(200, data, "application/octet-stream") if data else self.reply(404, dict(error="There is no such loop"))
        name = url.path.lstrip("/") or "index.html"
        if name in ("index.html", "main.js"):
            text = web_parts.page(PROJECT, True)[name]  # noqa: F821
            for file, old, new in PATCHES:
                if file == name:
                    if text.count(old) != 1:
                        raise SystemExit("%s has changed, look at PATCHES: %s" % (name, old))
                    text = text.replace(old, new)
            if name == "index.html" and url.query == "test":
                text = text.replace("</body>", '<script src="/loops_test.js"></script>\n</body>')
            return self.reply(200, text.encode(), TYPES[os.path.splitext(name)[1]])  # noqa: F821
        if name == "loops_test.js":
            with open(os.path.join(HERE, name), encoding="utf-8") as f:
                return self.reply(200, f.read().encode(), TYPES[".js"])  # noqa: F821
        return Handler.do_GET(self)  # noqa: F821

    def do_POST(self):
        if self.path in ("/api/song", "/api/song/load"):
            return self.song()
        if not self.path.startswith("/api/loop"):
            return Handler.do_POST(self)  # noqa: F821
        data = self.rfile.read(min(int(self.headers.get("Content-Length", 0)), 1 << 16))
        if self.headers.get("X-QuantumSID") is None:
            return self.reply(403, dict(error="This request did not come from the page"))
        with band.lock:
            if self.path == "/api/loop":
                problem, changed = engine.request("E", data.hex())
            else:
                problem, changed = engine.request("C", json.dumps(json.loads(data.decode())))
            band.tell()
        return self.reply(400, dict(error=problem)) if problem else self.reply(200, dict(changed=changed))

    def song(self):
        size = int(self.headers.get("Content-Length", 0))
        most = MOST_FILE if self.path == "/api/song" else 1 << 16
        if self.headers.get("X-QuantumSID") is None or not 0 < size <= most:
            self.close_connection = True  # as the board does: what was not read is not waited for
            if self.headers.get("X-QuantumSID") is None:
                return self.reply(403, dict(error="This request did not come from the page"))
            return self.reply(413, dict(error="This is not a MIDI file, or it is larger than 512 KB"))
        data = self.rfile.read(size)
        with band.lock:
            if self.path == "/api/song":
                answer = engine.ask("O", data.hex(), json.dumps(instruments()[0]))
                return self.reply(400, dict(error=answer[1:])) if answer.startswith("!") else self.reply(200, json.loads(answer))
            try:
                body = json.dumps(json.loads(data.decode()))
            except ValueError:
                return self.reply(400, dict(error="That request makes no sense"))
            ready = sum(1 << track for track, _, _ in instruments()[0])
            sent, wrong, left = engine.ask("L", ready, body).split("\t")
            engine.take(sent)
            band.tell()
        return self.reply(400, dict(error=wrong)) if wrong else self.reply(200, json.loads(left))

    def work(self, what, query):
        if what == "key":
            place, key, velocity, ago = (list(map(int, query.split(","))) + [0])[:4]
            engine.tell("K", place - 1, 0x90 if velocity else 0x80, key, velocity, engine.now() - ago * 1000)
            return {}
        if what == "played":
            sent, engine.sent = engine.sent, []
            return sent
        return Handler.work(self, what, query)  # noqa: F821


def event(at, length, key, velocity, column=0, kind=0):
    return struct.pack("<Q", at | length << 21 | kind << 42 | column << 45 | key << 48 | velocity << 55)


def put(track, bars, events):
    """As the page does it, see loop_json.h: each change names the number the loop had."""
    changed = json.loads(engine.ask("S"))["loops"]["tracks"][track]["changed"]
    wrong, changed = engine.request("C", json.dumps(dict(do="length", track=track, bars=bars, changed=changed)))
    assert not wrong, wrong
    for i in range(0, len(events), 256):
        part = events[i:i + 256]
        head = bytes([track, 0]) + struct.pack("<HI", len(part), changed) + bytes(8)
        wrong, changed = engine.request("E", (head + b"".join(b"\2" + bytes(8) + e for e in part)).hex())
        assert not wrong, wrong


def demo():
    """Four instruments with a loop each. All of it made up here."""
    dice = random.Random(7)
    chords = [(57, 60, 64), (57, 60, 65), (55, 60, 64), (55, 59, 62)]
    sid = []
    for bar, (root, chord) in enumerate(zip((45, 41, 48, 43), chords)):
        t = bar * 3840
        for i, step in enumerate((0, 3, 6, 8, 11, 14)):
            sid.append(event(t + step * 240 + (0, 0, 70, 0, 235, 0)[i] % 236, 440, root + (0, 0, 12, 0, 7, 12)[i], 100 - i * 4))
        for i, step in enumerate((4, 12)):
            sid.append(event(t + step * 240 + i * 50, 700, chord[1 + i], 72 - i * 6, 1))
        sid += [event(t + s * 240, 0, 74, 40 + s * 5, 0, 1) for s in range(0, 16, 2)]
    for step, key in ((2, 76), (4, 77), (6, 76), (10, 72), (18, 69), (20, 72), (24, 77), (30, 76), (34, 79), (38, 76), (42, 72), (50, 74), (54, 71), (58, 74)):
        sid.append(event(step * 240, 700, key, 90 + step % 14, 2))
    put(0, 4, sid)
    put(1, 1, [event(s * 240, 120, 36, 118) for s in (0, 6, 8, 14)] + [event(s * 240, 120, 38, 112, 1) for s in (4, 12)]
        + [event(s * 240 + dice.randrange(30), 100, 42, 58 + dice.randrange(30), 2) for s in range(16)])
    put(2, 4, [event(b * 3840 + s * 240, 900, k, 80 - j * 3, j) for b, c in enumerate(chords) for s in (0, 6, 10) for j, k in enumerate(c)])
    put(3, 8, [event(b * 3840, 3800, k - 12, 60, j) for b, c in enumerate(chords) for j, k in enumerate(c)])
    for track in (0, 1, 2):
        engine.request("C", json.dumps(dict(do="play", track=track)))
    engine.tell("R", engine.now() - 2500000)
    engine.request("C", json.dumps(dict(do="take", track=2, on=True)))
    engine.request("C", json.dumps(dict(do="mute", track=1, on=False)))


engine = Engine()
band = LoopBand()
band.state_json()
if band.units:
    for unit, name in zip(band.units, ("SID", "Drums", "Piano")):
        unit["name"] = name
    if mine.demo:
        band.units[2]["here"] = True
        band.act(dict(do="add", id=band.found[0]["id"]))
        band.unit(4)["name"] = "Synth"
        band.unit(1)["tune"].update(phase="none", name="", ms=0)
        demo()
for work in (band.run, band.listen):
    threading.Thread(target=work, daemon=True).start()
print("http://localhost:%d/#loops" % mine.port, flush=True)
try:
    ThreadingHTTPServer(("127.0.0.1", mine.port), LoopHandler).serve_forever()
except KeyboardInterrupt:
    pass
