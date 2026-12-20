# mock_midi.py
# Description: what main/mapping.cpp, profile.cpp and profiles.cpp do, for mock_server.py
# Status: complete
# Required: Python 3.7 or later, standard library only. Imported by mock_server.py
#
# A second copy of the rules, kept as close to the firmware as a page can tell. The table
# of targets is read from main/mapping.cpp. Change the rules there and here together:
# page_test.js checks the ones that show on the page.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import copy
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
MAX_MAPS = 64
MAX_PER_SOURCE = 8
MAX_PROFILES = 32
FULL = 16383
CENTRE = 8192
SOURCES = ["controller", "key", "touch", "bend"]
MODES = ["knob", "toggle", "hold"]
DIRECTS = ["vibrato", "bend", "sustain", "keyvolume", "brightness", "resonance"]
SETTINGS = ["volume", "chip", "curve", "transpose"]

NO_SUCH = "One of the controls in there does not exist"
STALE = "The list has changed meanwhile. Try again"
NONSENSE = "That request makes no sense"
PROBLEMS = {"full": "There is room for 64 controls. Remove one first",
            "toomany": "This knob already moves 8 things. Remove one of them first",
            "useless": "That does not go together"}


def read_targets():
    with open(os.path.join(HERE, "..", "main", "mapping.cpp"), encoding="utf-8") as f:
        table = re.search(r"kTargets\[\] = \{(.*?)\n\};", f.read(), re.S).group(1)
    rows = re.findall(r'\{"(\w+)", Kind::(\w+), (\w+), (\w+), (-?\d+), (-?\d+), (-?\d+), (-?\d+)\}', table)
    return {name: dict(name=name, kind=kind.lower(), part=part == "true", adds=adds == "true",
                       controller=int(controller), low=int(low), high=int(high), rest=int(rest))
            for name, kind, part, adds, controller, low, high, rest in rows}


TARGETS = read_targets()


def targets_json():
    return [{k: t[k] for k in ("name", "kind", "part", "adds", "low", "high")} for t in TARGETS.values()]


class Midi:
    """board gives: fields, settings, parts, setup, presets and what to do with each target."""

    def __init__(self, board, fields):
        self.board = board
        self.fields = {f["key"]: f for f in fields if f["control"] != "text"}
        self.maps = []
        self.serial = 1
        self.learning = None
        self.learner = None  # the page that asked
        self.unsaved = None
        self.guest = False  # the active profile is not stored
        self.candidate = None
        self.learned = 0
        self.learned_index = -1
        self.problem = ""
        self.touch = {}
        self.base = {}
        self.sent = []      # what would have gone to the module, for the test
        self.profiles = []
        self.next_id = 1
        self.active = None

    # One map

    def range_of(self, m):
        if m["target"] == "field":
            f = self.fields.get(m["name"])
            return (f["min"], f["max"]) if f else None
        t = TARGETS[m["target"]]
        return None if t["kind"] == "press" else (t["low"], t["high"])

    @staticmethod
    def adds(m):
        rests = m["source"] in ("touch", "bend") or (m["source"] == "controller" and m["number"] == 1)
        return rests and m["mode"] == "knob" and TARGETS[m["target"]]["adds"]

    def defaults(self, m):
        r = self.range_of(m)
        m["low"] = m["high"] = 0
        if not r:
            return
        if not self.adds(m):
            m["low"], m["high"] = r
        elif TARGETS[m["target"]]["kind"] == "direct":
            rest = TARGETS[m["target"]]["rest"]
            m["high"] = r[1] - rest if rest < r[1] else r[1] - r[0]
        else:
            m["high"] = (r[1] - r[0] + 1) // 2

    def make(self, j):
        """A clean map from a request, or None."""
        if not isinstance(j, dict) or j.get("source") not in SOURCES or j.get("target") not in TARGETS:
            return None
        m = dict(source=j["source"], number=0, channel=0, target=j["target"], part=0, mode=j.get("mode") or "knob",
                 low=0, high=0, name=str(j.get("name", ""))[:19], sound=-1, print=j.get("print", 0),
                 reversed=j.get("reversed") is True, jump=j.get("jump") is True, standard=j.get("standard") is True)
        if m["mode"] not in MODES:
            return None
        for key, low, high in (("number", 0, 127), ("channel", 0, 16), ("part", 0, 2), ("sound", -1, 32767)):
            if key in j:
                if isinstance(j[key], bool) or not isinstance(j[key], (int, float)) or not low <= j[key] <= high:
                    return None
                m[key] = int(j[key])
        t = TARGETS[m["target"]]
        self.defaults(m)
        for key in ("low", "high"):
            if key in j:
                if isinstance(j[key], bool) or not isinstance(j[key], (int, float)) or abs(j[key]) > 32767:
                    return None
                m[key] = int(j[key])
        if not t["part"]:
            m["part"] = 0
        if m["target"] != "sound":
            m["sound"] = m["print"] = 0
            if m["target"] != "field":
                m["name"] = ""
        if m["source"] in ("touch", "bend"):
            m["number"], m["mode"] = 0, "knob"
            if not t["adds"]:
                return None
        if t["kind"] == "press":
            m.update(mode="knob", low=0, high=0, reversed=False, jump=False)
            return m
        if m["source"] == "key" and m["mode"] == "knob":
            m["mode"] = "toggle"
        r = self.range_of(m)
        if not r:
            return None
        if self.adds(m):
            m["low"], m["jump"] = 0, False
            if not 1 <= m["high"] <= (r[1] if m["target"] == "bend" else r[1] - r[0]):
                self.defaults(m)
        elif m["low"] < r[0] or m["high"] > r[1] or m["low"] >= m["high"]:
            self.defaults(m)
        return m

    def to_json(self, m):
        out = {k: m[k] for k in ("source", "number", "channel", "target", "part", "mode", "low", "high", "name",
                                 "reversed", "jump", "standard")}
        if m["target"] == "sound":
            out.update(sound=m["sound"], print=m["print"])
        out["adds"] = self.adds(m)
        return out

    def standard(self):
        rows = [("controller", 1, "vibrato"), ("touch", 0, "vibrato"), ("bend", 0, "bend"), ("controller", 64, "sustain"),
                ("controller", 7, "keyvolume"), ("controller", 74, "brightness"), ("controller", 71, "resonance")]
        return [self.make(dict(source=s, number=n, target=t, standard=True)) for s, n, t in rows]

    # The list

    @staticmethod
    def same_source(a, b):
        return (a["source"], a["number"]) == (b["source"], b["number"]) and (
            a["channel"] == b["channel"] or not a["channel"] or not b["channel"])

    @staticmethod
    def same_target(a, b):
        if (a["target"], a["part"]) != (b["target"], b["part"]):
            return False
        if a["target"] == "sound":
            return a["sound"] == b["sound"] and a["name"] == b["name"]
        return a["target"] != "field" or a["name"] == b["name"]

    def changed(self):
        self.serial += 1

    def add(self, m, learned=False):
        m = dict(m, standard=False)
        raises = self.adds(m)

        def goes(old):
            if self.same_source(old, m) and self.same_target(old, m):
                return True
            return learned and ((self.same_source(old, m) and old["standard"]) or (
                self.same_target(old, m) and self.adds(old) == raises
                and (not raises or old["source"] == m["source"])))

        left = [old for old in self.maps if not goes(old)]
        if len(left) >= MAX_MAPS:
            return "full"
        if sum(self.same_source(old, m) for old in left) >= MAX_PER_SOURCE:
            return "toomany"
        for old in list(self.maps):
            if goes(old):
                self.quiet(old)
                self.maps.remove(old)
        self.maps.append(m)
        self.changed()
        return ""

    def quiet(self, m):
        if m.get("_amount"):
            m["_amount"] = 0
            if TARGETS[m["target"]]["kind"] == "direct":
                self.emit(m["target"], m["_channel"])
            else:
                self.board.lifted()
        elif not self.adds(m) and m["target"] in DIRECTS:
            for (target, channel) in list(self.base):
                if target == m["target"] and m["channel"] in (0, channel + 1):
                    del self.base[target, channel]
                    self.emit(target, channel)

    def rest(self):
        self.touch = {}
        for m in self.maps:
            self.quiet(m)
            m["_down"] = False

    # Messages

    def emit(self, target, channel):
        t = TARGETS[target]
        v = self.base.get((target, channel), t["rest"])
        v += sum(m.get("_amount", 0) for m in self.maps if m["target"] == target and m.get("_channel") == channel)
        v = max(t["low"], min(t["high"], v))
        if target == "bend":
            raw = v + CENTRE
            self.sent.append([0xE0 | channel, raw & 127, raw >> 7])
        else:
            self.sent.append([0xB0 | channel, t["controller"], v - t["low"]])

    def total(self, target, part=None, name=None):
        return sum(m.get("_amount", 0) for m in self.maps if m["target"] == target
                   and (part is None or m["part"] == part) and (name is None or m["name"] == name))

    @staticmethod
    def scale(m, pos):
        pos = FULL - pos if m["reversed"] else pos
        return m["low"] + ((m["high"] - m["low"]) * pos + FULL // 2) // FULL

    def set_to(self, m, pos, pressed, now):
        """The new value or None, as decide() in mapping.cpp."""
        if m["mode"] == "toggle":
            return (m["low"] if now - m["low"] > m["high"] - now else m["high"]) if pressed else None
        if m["mode"] == "hold":
            return self.scale(m, FULL if pos > FULL // 2 else 0)
        v = self.scale(m, pos)
        current = max(m["low"], min(m["high"], now))
        if m.get("_taken") and current != m.get("_wrote"):
            m["_taken"] = False
        last = m.get("_at")
        if not m.get("_taken"):
            m["_taken"] = m["jump"] or v == current or (last is not None and min(last, v) <= current <= max(last, v))
        m["_at"] = v
        if m["_taken"]:
            m["_wrote"] = v
            return v
        return None

    def run(self, m, channel, pos):
        t = TARGETS[m["target"]]
        down = pos > FULL // 2
        changed = down != m.get("_down", False)
        pressed = down and changed
        m["_down"] = down
        if self.adds(m):
            if m["source"] == "bend":
                amount = int((pos - CENTRE) * m["high"] / (CENTRE - 1))
            else:
                amount = (m["high"] * pos + FULL // 2) // FULL
            before = m.get("_channel")
            m["_amount"], m["_channel"] = -amount if m["reversed"] else amount, channel
            if t["kind"] == "direct":
                if before not in (None, channel):
                    self.emit(m["target"], before)
                self.emit(m["target"], channel)
            else:
                self.board.lifted()
            return
        news = True if m["mode"] == "knob" else changed if m["mode"] == "hold" else pressed
        if t["kind"] == "press":
            if pressed:
                self.board.press(m)
        elif not news:
            return
        elif t["kind"] == "direct":
            now = self.base.get((m["target"], channel), t["rest"])
            v = self.scale(m, pos) if m["mode"] == "knob" else self.set_to(m, pos, pressed, now)
            self.base[m["target"], channel] = now if v is None else v
            self.emit(m["target"], channel)
        else:
            v = self.set_to(m, pos, pressed, self.board.value_of(m))
            if v is not None:
                self.board.set_value(m, v)

    def spread(self, source, number, channel, pos, heard):
        used = False
        for m in list(self.maps):
            if (m["source"], m["number"]) == (source, number) and (
                    m["channel"] == channel + 1 if m["channel"] else heard):
                self.run(m, channel, pos)
                used = True
        return used

    def feed(self, status, a, b):
        """True if the message is used up."""
        kind, channel = status & 0xF0, status & 15
        only = self.board.settings["midichannel"]
        heard = not only or channel + 1 == only
        number = 0
        if kind in (0x80, 0x90):
            source, number, pos = "key", a, FULL if kind == 0x90 and b else 0
        elif kind == 0xB0:
            source, number, pos = "controller", a, b * 129
        elif kind in (0xA0, 0xD0):
            keys = self.touch.setdefault(channel, {})
            before = max(keys.values(), default=0)
            keys[a if kind == 0xA0 else -1] = b if kind == 0xA0 else a
            if max(keys.values()) == before:
                return True
            source, pos = "touch", max(keys.values()) * 129
        elif kind == 0xE0:
            source, pos = "bend", a | b << 7
        else:
            return False
        if self.learning and self.hear(source, number, channel, pos):
            return True
        return self.spread(source, number, channel, pos, heard)

    def hear(self, source, number, channel, pos):
        can_add = TARGETS[self.learning["target"]]["adds"]
        if source == "key":
            if pos:
                self.candidate = (number, channel)
                return True
            if self.candidate != (number, channel):
                return False
        elif source == "touch":
            if not can_add or pos < 24 * 129:
                return False
        elif source == "bend":
            if not can_add or abs(pos - CENTRE) < 1500:
                return False
        elif pos == 0 and any(m.get("_down") and m["source"] == source and m["number"] == number for m in self.maps):
            return False
        button = source == "key" or (source == "controller" and number != 1 and pos == FULL)
        m = dict(self.learning, source=source, number=number, channel=channel + 1, mode="toggle" if button else "knob",
                 reversed=False, jump=False, standard=False)
        self.defaults(m)
        m = self.make(m)
        result = self.add(m, True) if m else "useless"
        self.problem = PROBLEMS.get(result, "")
        self.learned_index = -1 if result else len(self.maps) - 1
        self.learned += 1
        self.learning = self.candidate = None
        if not result:
            m = self.maps[-1]
            m["_down"] = source == "controller" and pos > FULL // 2
            if m["mode"] == "knob" and TARGETS[m["target"]]["kind"] != "press":
                self.run(m, channel, pos)
        return True

    # Profiles

    def make_profile(self, name, device, vendor, product, maps=None):
        p = dict(id=self.next_id, name=name[:31], device=device, vendor=vendor, product=product,
                 maps=self.standard() if maps is None else maps, channel=0, transpose=0,
                 setup=None, parts=None, used=0)
        self.next_id += 1
        self.profiles.append(p)
        return p

    @staticmethod
    def same_device(p, device):
        return bool(p["device"]) and (p["device"], p["vendor"], p["product"]) == device

    def keep(self):
        """The active profile takes up what is set now."""
        if self.active:
            self.active.update(maps=[{k: v for k, v in m.items() if k[0] != "_"} for m in self.maps],
                               channel=self.board.settings["midichannel"], transpose=self.board.settings["transpose"],
                               setup=copy.deepcopy(self.board.setup), parts=copy.deepcopy(self.board.parts))

    def activate(self, p):
        self.keep()
        self.rest()
        self.learning = None
        self.active = p
        p["used"] = max(x["used"] for x in self.profiles) + 1
        self.maps = copy.deepcopy(p["maps"])
        self.board.settings.update(midichannel=p["channel"], transpose=p["transpose"])
        if p["parts"]:
            self.board.setup, self.board.parts = copy.deepcopy(p["setup"]), copy.deepcopy(p["parts"])
        self.changed()

    def plugged(self, device):
        """A keyboard was plugged in: its own profile, or a new one with the sounds in use."""
        if self.active and self.same_device(self.active, device):
            return
        mine = [p for p in self.profiles if self.same_device(p, device)]
        if mine:
            self.activate(max(mine, key=lambda p: p["used"]))
            return
        self.keep()
        maps = None
        if self.active and not self.active["device"]:
            maps = copy.deepcopy(self.active["maps"])
        p = self.make_profile(device[0], *device, maps=maps)
        p.update(setup=copy.deepcopy(self.board.setup), parts=copy.deepcopy(self.board.parts))
        self.activate(p)

    def own_name(self, wanted, device, skip=None):
        names = {p["name"] for p in self.profiles if p is not skip and self.same_device(p, device)}
        name, n = wanted[:31], 2
        while name in names:
            name = "%s %d" % (wanted[:28], n)
            n += 1
        return name

    def json(self):
        device = self.board.plays_now()
        profiles = [dict(id=0 if self.guest and p is self.active else p["id"], name=p["name"], device=p["device"], vendor=p["vendor"], product=p["product"],
                         active=p is self.active, here=self.same_device(p, self.device_of(self.active))
                         or p is self.active) for p in self.profiles]
        problem = "" if not self.unsaved else (
            "%s could not be saved. The storage is full or does not work. Delete a few tunes, it tries again by itself"
            % self.unsaved["name"])
        if self.guest:
            problem = ("%s plays from the main board and has no profile here. What its knobs do is forgotten with the next "
                       "keyboard. There is room for 32 profiles. Delete one to keep it" % self.active["name"])
        return dict(serial=self.serial, limit=MAX_MAPS, connected=device is not None, problem=problem, profiles=profiles,
                    channel=self.board.settings["midichannel"], transpose=self.board.settings["transpose"],
                    maps=[self.to_json(m) for m in self.maps])

    @staticmethod
    def device_of(p):
        return (p["device"], p["vendor"], p["product"])

    def state_json(self):
        what = self.learning
        if what:
            what = {k: what[k] for k in ("target", "part", "name", "sound")}
        return dict(serial=self.serial, learning=what, key=self.candidate[0] if self.candidate else -1,
                    learned=self.learned, index=self.learned_index, problem=self.problem,
                    waiting=[i for i, m in enumerate(self.maps) if "_at" in m and not m.get("_taken")])

    def action(self, body):
        """None, or what is wrong."""
        what = body.get("do")
        index = body.get("index")
        if what in ("edit", "remove", "only"):
            if body.get("serial") != self.serial:
                return STALE
            if not isinstance(index, int) or not 0 <= index < len(self.maps):
                return NONSENSE
        profile = next((p for p in self.profiles if p["id"] == body.get("id")), None)
        if what == "learn":
            m = self.make(dict(body, source="controller", number=20))
            if not m:
                return NONSENSE
            self.learning, self.candidate, self.learner = m, None, body.get("page")
        elif what == "cancel":
            if body.get("page") in (None, self.learner) or self.learner is None:
                self.learning = None
        elif what == "panic":
            self.board.notes.clear()
        elif what == "add" or what == "edit":
            m = self.make(body.get("map"))
            if not m:
                return NO_SUCH
            m["standard"] = False
            if what == "add":
                return PROBLEMS.get(self.add(m))
            if sum(self.same_source(o, m) for i, o in enumerate(self.maps) if i != index) >= MAX_PER_SOURCE:
                return PROBLEMS["toomany"]
            self.quiet(self.maps[index])
            self.maps[index] = m
            self.changed()
        elif what == "remove":
            self.quiet(self.maps[index])
            del self.maps[index]
            self.changed()
        elif what == "only":
            me = self.maps[index]
            for m in [m for m in self.maps if m is not me and self.same_source(m, me)]:
                self.quiet(m)
                self.maps.remove(m)
            self.changed()
        elif what == "reset":
            self.rest()
            self.maps = self.standard()
            self.board.settings.update(midichannel=0, transpose=0)
            self.changed()
        elif what == "import":
            return self.take(body.get("profile"))
        elif not profile:
            return NONSENSE
        elif what == "use":
            return self.use(profile)
        elif what == "rename":
            name = " ".join(str(body.get("name", "")).split())[:31]
            if not name:
                return "Give the profile a name"
            profile["name"] = name
            self.changed()
        elif what in ("duplicate", "copy"):
            self.keep()
            to = self.device_of(profile)
            if what == "copy":
                other = next((p for p in self.profiles if p["id"] == body.get("to")), None)
                if not other:
                    return NONSENSE
                to = self.device_of(other)
            return self.clone(profile, to, what == "duplicate")
        elif what == "delete":
            if profile is self.active:
                mine = [p for p in self.profiles if p is not profile and self.same_device(p, self.device_of(profile))]
                if mine:
                    self.activate(max(mine, key=lambda p: p["used"]))
                else:
                    return "A keyboard keeps its last profile. Reset it instead"
            self.profiles.remove(profile)
            self.changed()
        else:
            return NONSENSE
        return None

    def clone(self, p, device, activate):
        if len(self.profiles) >= MAX_PROFILES:
            return "There is room for 32 profiles. Delete one first"
        new = dict(copy.deepcopy(p), id=self.next_id, name=self.own_name(p["name"], device), used=0,
                   device=device[0], vendor=device[1], product=device[2])
        self.next_id += 1
        self.profiles.append(new)
        if activate:
            self.activate(new)
        self.changed()
        return None

    def use(self, p):
        here = self.board.plays_now()
        if here and not self.same_device(p, here):
            return self.clone(p, here, True)
        self.activate(p)
        return None

    def take(self, j):
        if not isinstance(j, dict) or j.get("type") != "quantumsid-keyboard" or not isinstance(j.get("maps"), list):
            return "That file holds no keyboard profile"
        if j.get("version") != 1:
            return "That file comes from a newer version"
        if len(j["maps"]) > MAX_MAPS:
            return "That file has more than 64 controls"
        maps = [self.make(m) for m in j["maps"]]
        if None in maps:
            return NO_SUCH
        for m in maps:
            if m["target"] == "sound":  # the numbers of another board mean nothing here
                saved = m["sound"] >= 1000 or (m["sound"] < 0 and not m["print"])
                m["sound"] = next((p["id"] for p in self.board.presets
                                   if p["saved"] == saved and p["name"] == m["name"]), -1)
        if len(self.profiles) >= MAX_PROFILES:
            return "There is room for 32 profiles. Delete one first"
        device = self.board.plays_now() or (
            (j["device"], j.get("vendor", 0), j.get("product", 0)) if j.get("device") else self.device_of(self.active))
        self.keep()
        p = self.make_profile(self.own_name(str(j.get("name") or "Imported"), device), *device, maps=maps)
        p.update(setup=copy.deepcopy(j.get("setup") or self.board.setup), parts=copy.deepcopy(self.board.parts),
                 channel=int(j.get("channel", 0)), transpose=int(j.get("transpose", 0)))
        for part, s in zip(p["parts"], j.get("sounds", [])):
            for key, v in s["values"].items():
                if key in self.fields:
                    part["values"][key] = max(self.fields[key]["min"], min(self.fields[key]["max"], int(v)))
            part["values"]["name"] = str(s.get("name", ""))[:15]
            part["edited"] = True
        self.activate(p)
        return None
