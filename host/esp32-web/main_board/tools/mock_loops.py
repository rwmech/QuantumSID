#!/usr/bin/env python3
# mock_loops.py
# Description: the page of the main board on this PC with the looper in it. The band is the made-up
#              one of mock_main.py, the looper and its clock are the real ones, compiled for the PC
# Status: complete for loops, songs kept on the board and a song as a MIDI file, as the board answers. The firmware has them too, in main_board/looping.cpp. That part, which
#         gives the keyboard to the instrument that records, is not in here
# Required: Python 3.7 or later, mock_main.py, main_board/loops/run.py with a g++ and cJSON
#
#   python main_board/tools/mock_loops.py   then open http://localhost:8082/#loops
#   --port 8090         another port
#   --cxx g++           the compiler
#   --demo              loops to look at, and the clock runs. With a song of five scenes for the Arranger
#   --songs             with --demo: three songs on the board, the last one is open
#   Everything else goes to mock_main.py. With --frozen there the clock of the looper stands still too
#
# From the address bar or a script, besides what mock_main.py has:
#   /__key?2,60,100,30           a key of the instrument at place 2, pressed 30 ms ago. Velocity 0 lets go
#   /__played                    what the looper has sent to the instruments since: time, place, 3 bytes
#   /__restart                   as if the board had restarted: a recovery copy of what is not saved
#                                stays, a saved song is open again and any other is new, and all numbers of a change begin elsewhere. The loops
#                                come back with their instruments. /__restart?empty: without any.
#                                /__restart?late: a saved song has its name again only after /__back
#                                /__restart?bare: there is no copy of it, as if the first note was only seconds ago
#   /__number?1000               the number of the open song after the next restart is that much higher than
#                                before, or lower with a minus. Without this it is any. A name that comes
#                                late makes it one more, as on the board
#   /__room?bytes                how much the partition of the songs holds, 12451840 as on the board
#   /__late                      the 30 s until the next recovery copy are over
#   /__sounds?n                  the song keeps the sounds of n instruments. There is no conductor in
#                                here to take them from, so the song has none until this says so
#   /__beat                      where beat 0 of the clock is, in microseconds of now, for the
#                                test of the click: {"now", "zero", "tempo", "running"}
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
import socket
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
parser.add_argument("--songs", action="store_true")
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
        self.program = subprocess.Popen([loops.build_host(mine.cxx)], stdin=subprocess.PIPE, stdout=subprocess.PIPE, universal_newlines=True, encoding="utf-8", bufsize=1)
        self.sent = []
        self.start()

    def start(self):
        """The numbers that tell a change begin somewhere else at each start, as on the board."""
        self.ask("Z", random.randrange(1, 1 << 30))

    @staticmethod
    def now():
        if args.frozen:  # noqa: F821, from mock_main.py: an hour after the start, for the screenshots of the manual
            return 3600000000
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
        """What is wrong, or None, the number the loop has now, and that of the song."""
        sent, wrong, changed, song = self.ask(what, data).split("\t")
        self.take(sent)
        return wrong or None, int(changed), int(song)


class LoopBand(Band):  # noqa: F821, it comes from mock_main.py
    def state_json(self):
        s = json.loads(engine.ask("S"))
        beat = s["beat"] + s["since"] * s["tempo"] / 6e9
        whole = max(math.floor(beat), 0)
        self.running, self.tempo, self.beats = s["running"], s["tempo"], s["beats"]
        out = Band.state_json(self)  # noqa: F821
        out["clock"] = dict(running=s["running"], tempo=s["tempo"], beats=s["beats"], beat=whole, ms=round((beat - whole) * 6e6 / s["tempo"]))
        who = [(u["place"], u["id"]) for u in self.units]
        was, self.who = getattr(self, "who", who), who
        if who != was:  # as Looping::follow(): a cell is of another instrument now, and loops go along
            engine.tell("V")
            for place, unit in was:
                if (place, unit) not in who:
                    shelf.leaves(place - 1, unit)
            for place, unit in who:
                if (place, unit) not in was:
                    shelf.joins(place - 1, unit)
            s = json.loads(engine.ask("S"))
        out["loops"] = s["loops"]
        shelf.look(s["loops"])
        return out

    def still_lights(self):
        """With --frozen the looper sends no notes, so the lamps of the loops that would are lit here."""
        tracks = json.loads(engine.ask("S"))["loops"]["tracks"]
        return Band.still_lights(self) | sum(1 << i for i, t in enumerate(tracks)  # noqa: F821
                                             if t["state"] in ("playing", "over") and not t["taken"] and not t["mute"])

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
                shelf.keep_copy()


MOST_FILE = 512 * 1024  # as band::kMostFile
LIST_BYTES = 5 + 64 * (10 + 48) + 4  # as song_list::kListBytes
COPY_HEAD = 64  # as song_list::kCopyHead
COPY_S = 30     # as Looping::kCopyUs


def bad_name(name):
    """As song_list::List::bad_name()."""
    if not isinstance(name, str) or not name:
        return "A song needs a name"
    if len(name.encode()) >= 48:
        return "That name is too long"
    if any(ord(c) < 32 or ord(c) == 127 for c in name) or name != name.strip(" "):
        return "A name can not have control characters, or a space at either end"
    if name[0] == "." or name[-1] == ".":
        return "A name can not begin or end with a dot"
    return None


class Shelf:
    """The songs kept on the board, as main_board/loops/song_list.h and Looping::shelf() keep them,
    in memory. Called with the lock of the band."""

    def __init__(self):
        self.songs = {}  # name in small letters: [name, data, date]
        self.room = 12451840
        self.name, self.dirty, self.saved = "", False, 0
        self.copies = [None, None]  # the recovery copies: None or dict(id, name, data, dropped)
        self.own, self.next_id = -1, 2  # the place of the one of what is open, or -1
        self.no_room, self.copy_size = False, 0
        self.warned, self.warned_at = 0, 0  # which one a page shows that it goes for the next copy
        self.opened, self.number, self.later = random.randrange(1, 1 << 30), 0, None  # number: of /__number
        self.files, self.gone = {}, {}  # by id: the loops kept with an instrument, and those it left with
        self.names, self.away = {}, {}  # by id: what it is called, and those whose loops the song has and that are not here
        self.parts = {}  # by the bytes of a file: {place - 1: name} of what has loops in it
        self.sounds = None  # of /__sounds
        self.copied, self.copy_at, self.look_at = -1, 0, 0

    def leaves(self, track, unit):
        sent, _, loops_ = engine.ask("B", track).rpartition(";")
        engine.take(sent)
        self.files[unit] = self.gone[unit] = loops_
        if loops_.strip("- "):
            self.away[unit] = self.names.get(unit, "an instrument")

    def joins(self, track, unit):
        loops_ = self.files.get(unit, "")
        for slot, one in enumerate(loops_.split()):
            if one != "-":
                engine.tell("I", track, slot, one)
        if loops_.strip("- ") and self.gone.get(unit) != loops_:
            self.dirty = True
        elif loops_.strip("- "):
            self.away.pop(unit, None)

    def changes(self):
        """As Looping::song_state()."""
        return int(engine.ask("U").split()[0])

    def content(self):
        return engine.ask("U").endswith("1")

    def unsaved(self):
        return self.dirty or self.changes() != self.saved if self.name else self.content()

    def why_not(self):
        return "This song is larger than a MIDI file of 512 KB, so it can not be written" if self.content() else "This song has no notes yet"

    def look(self, loops):
        song = loops["song"]
        song["name"], song["unsaved"], song["opened"] = self.name, self.unsaved(), self.opened
        song["keeps"] = not self.no_room and self.room_for(max(self.copy_size, 4096))
        song["over"] = self.copies[self.oldest()]["id"] if self.free_place() < 0 else 0
        song.pop("copy", None)
        song["copies"] = [dict(id=c["id"], name=c["name"], dropped=c["dropped"]) for c in self.waiting()]
        if not song["unsaved"] or not song["over"]:
            self.warned = 0
        elif self.warned != song["over"]:
            self.warned, self.warned_at = song["over"], time.monotonic()
        self.names.update((u["id"], u["name"]) for u in band.units)
        song["missing"] = list(self.away.values())
        if self.sounds is not None:
            song["sounds"] = self.sounds

    def free(self):
        return (self.room - LIST_BYTES - sum(len(s[1]) for s in self.songs.values())
            - sum(len(c["data"]) + COPY_HEAD for c in self.copies if c))

    def room_for(self, size):
        return self.free() >= size + COPY_HEAD + LIST_BYTES

    def waiting(self):
        """The copies that wait for an answer, the newest first."""
        return sorted((c for i, c in enumerate(self.copies) if c and i != self.own), key=lambda c: -c["id"])

    def free_place(self):
        """As Looping::free_copy()."""
        return self.own if self.own >= 0 else self.copies.index(None) if None in self.copies else -1

    def oldest(self, but=0):
        """As Looping::oldest_copy()."""
        all_ = [i for i, c in enumerate(self.copies) if c and i != self.own and c["id"] != but]
        return min(all_, key=lambda i: (not self.copies[i]["dropped"], self.copies[i]["id"])) if all_ else -1

    def keep(self, place, data):
        """Writes the copy of what is open. False if that did not work."""
        self.no_room = not data or not self.room_for(len(data))
        if self.no_room:
            return False
        self.copies[place] = dict(id=self.next_id, name=self.name, data=data, dropped=False)
        self.next_id += 1
        self.own, self.copy_size, self.copied = place, len(data), self.changes()
        return True

    def drop_own(self):
        if self.own >= 0:
            self.copies[self.own] = None
            self.own = -1

    def listing(self):
        songs = sorted(self.songs.values(), key=lambda s: s[0].lower())
        return dict(songs=[dict(name=n, size=len(d), date=t) for n, d, t in songs], free=self.free())

    def title(self, to):
        """As the board sets it: without a step of undo, so what was saved stays saved."""
        was = self.unsaved()
        engine.request("C", json.dumps({"do": "song", "title": to}))
        if not was:
            self.saved = self.changes()

    def written(self, date=0):
        data, names = bytes.fromhex(engine.ask("W", date, json.dumps(instruments()[1]))), instruments()[1]
        tracks = json.loads(engine.ask("F"))["tracks"]
        self.parts[data] = {i: names[i] or "an instrument" for i, slots in enumerate(tracks) if slots}
        return data

    def take_in(self, data):
        answer = engine.ask("O", data.hex(), json.dumps(instruments()[0]))
        if answer.startswith("!"):
            return answer[1:]
        ready = sum(1 << track for track, _, _ in instruments()[0])
        sent, wrong, _ = engine.ask("L", ready, json.dumps(dict(serial=json.loads(answer)["serial"], to=[]))).split("\t")
        engine.take(sent)
        return wrong or None

    def settle(self, name, unsaved):
        if name:  # else the file has one, or there is none
            self.title(name)
        self.name, self.saved, self.dirty = name, self.changes(), unsaved
        self.copied = self.saved
        self.opened += 1
        self.gone, self.away = {}, {}

    def make_way(self, body, opens=0):
        """As Looping::make_way(): None, or why what is open can not go."""
        if not self.unsaved():
            return None
        how = body.get("unsaved")
        if how is False:
            return "The open song was changed just now and is not saved, so nothing was done. Look and try again"
        if how not in (None, "copy", "lose"):
            return "That request makes no sense"
        if how == "lose" or not self.content():
            return None
        place = self.free_place()
        if place < 0:
            place = self.oldest(opens)
            if body.get("over") != self.copies[place]["id"]:
                return "Both places for copies are taken, so nothing was done. Save the open song first, or throw a copy away"
        data = self.written()
        if self.keep(place, data):
            return None
        return ("The board is full, so no copy of the open song could be kept, and nothing was done. Save it, or delete another song first" if data
                else "The open song is larger than a MIDI file of 512 KB, so no copy could be kept, and nothing was done")

    def put_by(self, unsaved):
        """As Looping::put_by()."""
        if not unsaved:
            self.drop_own()
        elif self.own >= 0:
            self.copies[self.own]["dropped"] = True
            self.own = -1

    def act(self, body):
        """What is wrong, or the answer."""
        what, name = body.get("do"), body.get("name")
        date = body.get("date") if isinstance(body.get("date"), int) else 0
        if what in ("save", "saveAs"):
            new = what == "saveAs" or not self.name
            to = name if new else self.name
            problem = bad_name(to)
            if problem:
                return problem
            if new and to.lower() in self.songs:
                return "There is a song of that name already"
            if new and len(self.songs) >= 64:
                return "The board keeps 64 songs. Delete one first"
            if self.away and not new and body.get("without") is not True:
                return ("This song has loops of an instrument that are not here, so it was not saved. Save it under another name, "
                        "or bring the instrument back and open the song again")
            if not self.written():
                return self.why_not()
            was = engine.ask("S")
            self.title(to)
            data = self.written(date)
            old = self.songs.get(to.lower())
            if self.free() + (len(old[1]) if old else 0) < 3 * len(data):
                engine.request("C", json.dumps({"do": "song", "title": json.loads(was)["loops"]["song"]["title"]}))
                return "The board is full. Delete a song first"
            self.songs[to.lower()] = [to, data, date or (old[2] if old else 0)]
            self.name, self.saved, self.dirty, self.gone, self.away = to, self.changes(), False, {}, {}
            self.drop_own()
            self.no_room = False
            return dict(name=to)
        wanted = body.get("copy")
        copy = next((c for c in self.waiting() if wanted in (None, c["id"])), None)
        if what in ("open", "recover"):
            if what == "open":
                song = self.songs.get(name.lower()) if isinstance(name, str) else None
                if not song:
                    return "There is no song of that name"
                as_, data = song[0], song[1]
            elif not copy:
                return "There is no copy to open"
            else:
                as_, data = copy["name"], copy["data"]
            was = self.unsaved()
            problem = self.make_way(body, copy["id"] if what == "recover" else 0) or self.take_in(data)
            if problem:
                return problem
            self.settle(as_, what == "recover")
            here = [track for track, _, _ in instruments()[0]]
            self.away = {track: name for track, name in self.parts.get(data, {}).items() if track not in here}
            self.put_by(was)
            if what == "recover" and not self.away:
                self.own, copy["dropped"] = self.copies.index(copy), False
            return dict(name=as_, missing=list(self.away.values()))
        if what == "new":
            was = self.unsaved()
            problem = self.make_way(body)
            if problem:
                return problem
            self.put_by(was)
            engine.tell("N")
            self.settle("", False)
            return {}
        if what == "rename":
            to = body.get("to")
            song = self.songs.get(name.lower()) if isinstance(name, str) else None
            if not song:
                return "There is no song of that name"
            problem = bad_name(to)
            if problem:
                return problem
            if to.lower() in self.songs and to.lower() != name.lower():
                return "There is a song of that name already"
            open_ = self.name and self.name.lower() == name.lower()
            del self.songs[name.lower()]
            self.songs[to.lower()] = [to, song[1], song[2]]
            if open_:
                self.name = to
                self.title(to)
            return {}
        if what == "duplicate":
            song = self.songs.get(name.lower()) if isinstance(name, str) else None
            if not song:
                return "There is no song of that name"
            for n in range(2, 100):
                made = "%s %d" % (song[0], n)
                if made.lower() not in self.songs:
                    break
            self.songs[made.lower()] = [made, song[1], song[2]]
            return dict(name=made)
        if what == "delete":
            if not isinstance(name, str) or name.lower() not in self.songs:
                return "There is no song of that name"
            del self.songs[name.lower()]
            if self.name and self.name.lower() == name.lower():
                self.title("")
                self.name, self.dirty = "", True
            self.no_room = False
            return {}
        if what == "forget":
            if copy:
                self.copies[self.copies.index(copy)] = None
                self.no_room = False
            return {}
        return "That request makes no sense"

    def keep_copy(self):
        if time.monotonic() < max(self.copy_at, self.look_at):
            return
        self.look_at = time.monotonic() + 0.5
        if not self.unsaved() or self.changes() == self.copied:
            return
        place = self.free_place()
        if place < 0:
            place = self.oldest()
            if self.warned != self.copies[place]["id"] or time.monotonic() < self.warned_at + COPY_S:
                return
        self.copy_at = time.monotonic() + COPY_S
        self.keep(place, self.written())

    def restart(self, empty, late=False, bare=False):
        again = self.songs.get(self.name.lower()) if self.name and not self.unsaved() and not empty else None
        if bare:
            self.drop_own()  # keep_copy() may have made one just now
        elif self.unsaved() and self.free_place() >= 0:
            self.keep(self.free_place(), self.written())
        self.own, self.no_room = -1, False
        for c in self.copies:
            if c:
                c["dropped"] = False
        engine.tell("N" if empty else "A")
        engine.start()
        self.opened = self.opened + self.number - (2 if again and not late else 1) if self.number else random.randrange(1, 1 << 30)  # settle() adds one
        self.number = 0
        self.settle("", False)
        self.later = again
        if not late:
            self.come_back()

    def come_back(self):
        again, self.later = self.later, None
        if again:  # the loops that come back are those of the song that was open, see Looping::bring_back()
            self.take_in(again[1])
            self.settle(again[0], False)


def instruments():
    """As Looping::instruments() has them: [track, drums, name] and the name of each track."""
    names = [None] * 12
    for u in band.units:
        names[u["place"] - 1] = u["name"]
    return [[u["place"] - 1, u["kind"] == "sampler", u["name"]] for u in band.units], names


NONSENSE = "That request makes no sense"
SONG_EDITS = ("setCell", "addScene", "copyScene", "deleteScene", "nameScene", "addEntry", "copyEntry", "deleteEntry",
              "moveEntry", "setEntry", "repeatSong")


def not_there(body):
    """What Looping::change() says about the instrument of a request, or None. It comes before all else."""
    if not isinstance(body, dict):
        return NONSENSE
    if body.get("do") in ("options", "song", "undo", "redo") + SONG_EDITS:
        return None
    who = [(body.get("track"), body.get("unit"))]
    if body.get("do") == "moveBars":  # the instrument where they go, too
        who.append((body.get("toTrack"), body.get("toUnit")))
    for track, unit in who:
        if isinstance(track, bool) or not isinstance(track, (int, float)) or not isinstance(unit, str):
            return NONSENSE
        if len(unit) != 12 or any(c not in "0123456789ABCDEF" for c in unit):
            return NONSENSE
        if not any(u["place"] == track + 1 and u["id"] == unit for u in band.units):
            return "That instrument is not at this place any more, so nothing was changed"
    return None


def other_song(body, data):
    """What loop_json::other_song() says, or None. The number of the open song is kept here and not in the engine."""
    if body is None:
        wrong = len(data) > 15 and data[15] and data[15] != shelf.opened % 255 + 1
    else:
        wrong = isinstance(body, dict) and "opened" in body and body["opened"] != shelf.opened
    return "Another song was opened meanwhile, so that was not done in it" if wrong else None


class LoopHandler(Handler):  # noqa: F821
    def do_GET(self):
        url = urlparse(self.path)
        if url.path == "/api/song.mid":
            date = int((parse_qs(url.query).get("date") or ["0"])[0] or 0)
            with band.lock:
                data = bytes.fromhex(engine.ask("W", date, json.dumps(instruments()[1])))
            if not data:
                with band.lock:
                    return self.reply(507, dict(error=shelf.why_not()))
            return self.reply(200, data, "audio/midi")
        if url.path in ("/api/song", "/api/patterns"):
            with band.lock:
                return self.reply(200, json.loads(engine.ask("G" if url.path == "/api/song" else "F")))
        if url.path == "/api/songs":
            with band.lock:
                return self.reply(200, shelf.listing())
        if url.path == "/api/songs/file":
            name = (parse_qs(url.query).get("name") or [""])[0]
            with band.lock:
                song = shelf.songs.get(name.lower())
            return self.reply(200, song[1], "audio/midi") if song else self.reply(404, dict(error="There is no song of that name"))
        if url.path == "/__beat":
            with band.lock:
                now = engine.now()
                s = json.loads(engine.ask("S"))
            zero = now - s["since"] - s["beat"] * 6e9 / s["tempo"] if s["running"] else None
            return self.reply(200, dict(now=now, zero=zero, tempo=s["tempo"], running=s["running"]))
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
            # ?test&only=bars runs only that part, ?test=arranger the test of the Arranger and
            # ?test=tracker that of the Tracker
            script = {"test": "loops_test.js", "test=arranger": "arrange_test.js", "test=tracker": "tracker_test.js"}.get(url.query.split("&")[0])
            if name == "index.html" and script:
                text = text.replace("</body>", '<script src="/%s"></script>\n</body>' % script)
            return self.reply(200, text.encode(), TYPES[os.path.splitext(name)[1]])  # noqa: F821
        if name in ("loops_test.js", "arrange_test.js", "tracker_test.js"):
            with open(os.path.join(HERE, name), encoding="utf-8") as f:
                return self.reply(200, f.read().encode(), TYPES[".js"])  # noqa: F821
        return Handler.do_GET(self)  # noqa: F821

    def do_POST(self):
        if self.path in ("/api/song", "/api/song/load"):
            return self.song()
        if self.path == "/api/songs":
            data = self.rfile.read(min(int(self.headers.get("Content-Length", 0)), 1 << 16))
            if self.headers.get("X-QuantumSID") is None:
                return self.reply(403, dict(error="This request did not come from the page"))
            try:
                body = json.loads(data.decode())
                assert isinstance(body, dict)
            except (ValueError, AssertionError):
                return self.reply(400, dict(error="That request makes no sense"))
            with band.lock:
                answer = shelf.act(body)
                band.tell()
            return self.reply(400, dict(error=answer)) if isinstance(answer, str) else self.reply(200, answer)
        if not self.path.startswith("/api/loop"):
            return Handler.do_POST(self)  # noqa: F821
        data = self.rfile.read(min(int(self.headers.get("Content-Length", 0)), 1 << 16))
        if self.headers.get("X-QuantumSID") is None:
            return self.reply(403, dict(error="This request did not come from the page"))
        with band.lock:
            if self.path == "/api/loop":
                problem, changed = other_song(None, data), 0
                if not problem:
                    problem, changed, _ = engine.request("E", data.hex())
                answer = dict(changed=changed)
            else:
                try:
                    body = json.loads(data.decode())
                except ValueError:
                    body = None
                problem = not_there(body) or other_song(body, data)
                if not problem:
                    problem, changed, song = engine.request("C", json.dumps(body))
                    answer = dict(changed=changed, song=song)
            band.tell()
        return self.reply(400, dict(error=problem)) if problem else self.reply(200, answer)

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
            was, left = shelf.unsaved(), "{}"
            wrong = shelf.make_way(json.loads(body))
            if not wrong:
                sent, wrong, left = engine.ask("L", ready, body).split("\t")
                engine.take(sent)
            if not wrong:
                shelf.settle("", True)  # from elsewhere: a new song that is not saved
                shelf.put_by(was)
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
        if what == "restart":
            with band.lock:
                shelf.restart(query == "empty", query == "late", query == "bare")
                for client in list(band.clients):  # and with it the connections, by which the page knows
                    try:
                        client.connection.shutdown(socket.SHUT_RDWR)
                    except OSError:
                        pass
            return {}
        if what == "back":
            with band.lock:
                shelf.come_back()
            return {}
        if what == "number":
            shelf.number = int(query)
            return {}
        if what == "room":
            shelf.room = int(query)
            return {}
        if what == "late":
            with band.lock:
                shelf.copy_at = shelf.look_at = 0
                shelf.warned_at -= COPY_S
            return {}
        if what == "sounds":
            shelf.sounds = int(query)
            return {}
        return Handler.work(self, what, query)  # noqa: F821


def event(at, length, key, velocity, column=0, kind=0):
    return struct.pack("<Q", at | length << 21 | kind << 42 | column << 45 | key << 48 | velocity << 55)


def put(track, bars, events, slot=0):
    """As the page does it, see loop_json.h: each change names the number the loop had."""
    changed = struct.unpack("<I", bytes.fromhex(engine.ask("P", track, slot))[:4])[0]
    wrong, changed, _ = engine.request("C", json.dumps(dict(do="length", track=track, slot=slot, bars=bars, changed=changed)))
    assert not wrong, wrong
    for i in range(0, len(events), 256):
        part = events[i:i + 256]
        head = bytes([track, slot]) + struct.pack("<HI", len(part), changed) + bytes(8)
        wrong, changed, _ = engine.request("E", (head + b"".join(b"\2" + bytes(8) + e for e in part)).hex())
        assert not wrong, wrong


def demo():
    """Four instruments with a loop each. All of it made up here."""
    def keep(name, day):  # what there is so far, saved on a day of December 2026 at 19:30 UTC
        if mine.songs:
            answer = shelf.act(dict(do="saveAs", name=name, date=1796067000 + day * 86400))
            assert isinstance(answer, dict), answer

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
    keep("First sketch", 4)
    # The other patterns of the song, and the song
    put(0, 4, [event(b * 3840 + s * 240, 700, 45 + (0, 7, 12)[i % 3], 90) for b in range(4) for i, s in enumerate((0, 6, 12))], 1)
    put(0, 4, [event(b * 3840 + s * 240, 240, c[i % 3] + 12 * (i % 2), 84 + i, i % 3) for b, c in enumerate(chords) for i, s in enumerate(range(0, 16, 2))], 2)
    put(1, 2, [event(s * 240, 120, 36, 118) for s in range(0, 32, 4)] + [event(s * 240, 100, 42, 70 + s, 2) for s in range(2, 32, 4)], 1)
    put(1, 1, [event(s * 240, 120, 38 + s % 3, 60 + s * 4, s % 2) for s in range(16)], 2)
    put(2, 4, [event(b * 3840, 3600, k, 70, j) for b, c in enumerate(chords) for j, k in enumerate(c)], 1)
    put(3, 4, [event(b * 3840 + s * 960, 900, chords[b][s % 3] + 12, 74) for b in range(4) for s in range(4)], 1)
    keep("Slow evening", 11)
    song = [dict(do="addScene", name=n) for n in ("Intro", "Verse", "Chorus", "Break", "Outro")]
    cells = ((1, -1, -1, 0), (0, 0, 0, -1), (2, 0, 0, 1), (-2, 2, 1, -1), (1, 1, -1, 0))
    song += [dict(do="setCell", scene=s, track=t, play=p) for s, row in enumerate(cells) for t, p in enumerate(row) if p != -1]
    song += [dict(do="addEntry", scene=s, bars=b) for s, b in ((0, 4), (1, 8), (2, 8), (1, 8), (2, 8), (3, 4), (2, 8), (4, 4))]
    for one in song:
        wrong, _, _ = engine.request("C", json.dumps(dict(one, changed=json.loads(engine.ask("G"))["changed"])))
        assert not wrong, wrong
    keep("Night drive", 19)
    for track in (0, 1, 2):
        engine.request("C", json.dumps(dict(do="play", track=track)))
    engine.tell("R", engine.now() - 2500000)
    engine.request("C", json.dumps(dict(do="take", track=2, on=True)))
    engine.request("C", json.dumps(dict(do="mute", track=1, on=False)))


engine = Engine()
shelf = Shelf()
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
shelf.copied = shelf.changes()
for work in (band.run, band.listen):
    threading.Thread(target=work, daemon=True).start()
print("http://localhost:%d/#loops" % mine.port, flush=True)
try:
    ThreadingHTTPServer(("127.0.0.1", mine.port), LoopHandler).serve_forever()
except KeyboardInterrupt:
    pass
