#!/usr/bin/env python3
# =============================================================================
# File:        repo_facts.py
# Description: What gen_architecture.py knows about the code: which files make up
#              each part, whether they are in the repository yet, and the numbers,
#              pins and tasks read from the sources. Looks at this checkout first,
#              then at every local branch and its worktree, so it also works while
#              parts of the project are still on their own branches.
# Status:      Complete listing
# Requires:    Python 3.7 or later, standard library only, git on the PATH
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
# =============================================================================
import os
import re
import subprocess

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ESP = "host/esp32-web/main/"
FW = "firmware/src/"

# id: (name, what it does, where to change it, files that do the work).
# A part counts as in the repo once all its files are committed on some branch.
# "?" marks a file that nobody has started yet. Take the mark off when it exists.
PARTS = {
    # ESP32-S3, the example host
    "page": ("Web page", "player, sound editor, MIDI setup, settings", "host/esp32-web/web/", [
        "host/esp32-web/web/index.html", "host/esp32-web/web/app.js", "host/esp32-web/web/app.css"]),
    "wifi": ("Wi-Fi", "its own hotspot, or joins your network", ESP, [ESP + "wifi.cpp", ESP + "name_service.cpp"]),
    "web": ("Web server", "serves the page and passes on what you click", ESP, [ESP + "web.cpp"]),
    "library": ("Tune library", "keeps your .sid files in the ESP32's flash", ESP, [
        ESP + "library.cpp", ESP + "storage.cpp"]),
    "lengths": ("Tune lengths", "runs each tune silently to find out how long it is", ESP, [
        ESP + "lengths.cpp", ESP + "length.cpp", "engine/tune_length.cpp", "engine/silent_sid.cpp"]),
    "playlist": ("Playlist", "sends a tune to the module, next, shuffle, repeat", ESP, [ESP + "player.cpp"]),
    "bank": ("Sound bank", "ready-made sounds and your own, sent to the module", ESP, [ESP + "sound.cpp"]),
    "usb": ("USB keyboard driver", "finds the MIDI keyboard and reads it", ESP, [ESP + "usb_midi.cpp"]),
    "midi": ("Keyboard rules", "channel, transpose, what each knob does, learning", ESP, [
        ESP + "midi.cpp", ESP + "mapping.cpp"]),
    "profiles": ("Keyboard profiles", "keeps the knobs, sounds and split of each keyboard", ESP, [
        ESP + "profile.cpp", ESP + "profiles.cpp"]),
    "settings": ("Settings", "volume, chip type and the rest, kept after power-off", ESP, [ESP + "settings.cpp"]),
    "link": ("Serial link", "packs messages, waits for answers, tries again", ESP, [ESP + "link.cpp"]),
    "start": ("Start-up", "starts all of the above in order", ESP, [ESP + "main.cpp"]),
    # RP2350, the sound module
    "reader": ("Message reader", "collects bytes from the serial wire, drops damaged messages", FW, [
        FW + "host_link.cpp", "common/qsid_frame.cpp"]),
    "console": ("USB text console", "type test commands from a PC", FW, [FW + "console.cpp"]),
    "led": ("Status light", "shows idle, playing or a fault", FW, [FW + "status_led.cpp"]),
    "fault": ("Crash guard", "goes silent, notes the cause, restarts", FW, [FW + "fault.cpp", FW + "main.cpp"]),
    "desk": ("Command desk", "carries out each message, decides who has the SID", "engine/", ["engine/engine.cpp"]),
    "tune": ("Tune player", "a small C64 in software that runs the .sid file", "engine/", [
        "engine/player.cpp", "engine/psid.cpp", "engine/c64.cpp", "engine/cpu6502.h"]),
    "demo": ("Demo tune", "built in, plays without any host", "engine/", ["engine/demo_tune.cpp"]),
    "synth": ("Keyboard synth", "turns notes and a sound into SID settings", "engine/", ["engine/synth.cpp"]),
    "sid": ("SID chip", "the C64 sound chip in software: 3 voices and a filter", "third_party/resid16/", [
        "engine/sid_chip.cpp", "third_party/resid16/sid.cc", "third_party/resid16/filter.cc"]),
    "mixer": ("Block maker", "cuts the sound into short blocks, adds the test tone", FW, [
        FW + "audio_core.cpp", FW + "test_tone.cpp"]),
    "output": ("Sound output", "feeds the blocks to the amplifier without a gap", FW, [FW + "audio_out.cpp"]),
    # Both
    "messages": ("Message list", "the number and shape of every message", "common/", ["common/qsid_protocol.h"]),
    "frames": ("Packing and checksum", "marks where a message ends and if it is damaged", "common/", [
        "common/qsid_frame.cpp", "common/qsid_crc.cpp"]),
    "tables": ("Sound tables", "every setting of a sound, its name and its limits", "common/", [
        "common/qsid_instrument.cpp"]),
    "presets": ("Factory sounds", "piano, brass, bass and the others", "common/", ["common/qsid_presets.cpp"]),
}

SILOS = [
    ("On the ESP32-S3, the example host", "page wifi web library lengths playlist bank usb midi profiles settings link start"),
    ("On the RP2350, the sound module",
     "reader console led fault desk tune demo synth sid mixer output"),
    ("Shared by both", "messages frames tables presets"),
]

# What the pictures say about the wires: module pin, its name in the firmware,
# ESP32 pin, its name there. None where the wire does not go to the ESP32.
PINS = [
    (0, "kPinUartTx", 16, "kPinModuleRx"),
    (1, "kPinUartRx", 17, "kPinModuleTx"),
    (2, "kPinBusy", 18, "kPinModuleBusy"),
    (9, "kPinI2sBclk", None, None),
    (10, "kPinI2sLrclk", None, None),
    (11, "kPinI2sDin", None, None),
    (16, "kPinLed", None, None),
]

# ESP32 tasks drawn in the pictures, and the core each runs on
TASKS = {"player": 0, "name": 0, "link": 0, "link_rx": 1, "sound": 0, "lengths": 0, "usb_lib": 1, "usb_midi": 1}

# Numbers that appear in the pictures, always taken from the code
NUMBERS = {
    "baud": ("common/qsid_protocol.h", r"kUartBaud = (\d+)"),
    "slots": ("common/qsid_protocol.h", r"kInstrumentSlots = (\d+)"),
    "parts": ("common/qsid_protocol.h", r"kPartCount = (\d+)"),
    "voices": ("common/qsid_protocol.h", r"kVoicesPerSid = (\d+)"),
    "rate": (FW + "board_config.h", r"kSampleRate = ([\d']+)"),
    "block": (FW + "board_config.h", r"kBlockFrames = (\d+)"),
    "blocks": (FW + "board_config.h", r"kBlockCount = (\d+)"),
    "queue_in": (FW + "audio_core.cpp", r"SpscQueue<Message, (\d+)> commands"),
    "queue_out": (FW + "audio_core.cpp", r"SpscQueue<Message, (\d+)> replies"),
    "control": ("engine/synth.cpp", r"kControlRate = (\d+)"),
    "chunk": (ESP + "player.cpp", r"kChunk = (\d+)"),
    "view": (ESP + "link.cpp", r"kMonitorHz = (\d+)"),
    "tunes_size": ("host/esp32-web/partitions.csv", r"(?m)^tunes,.*, (0x\w+)\s*$"),
    "sound_size": ("common/qsid_instrument.h", r"kInstrumentSize = (\d+)"),
}


def git(*arguments):
    return subprocess.run(("git", "-C", ROOT) + arguments, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          check=True).stdout.decode("utf-8")


class Repo:
    def __init__(self):
        refs = ["HEAD"] + git("for-each-ref", "--format=%(refname)", "refs/heads").split()
        self.committed_files = set()
        for ref in refs:
            self.committed_files.update(git("ls-tree", "-r", "--name-only", ref).splitlines())
        trees = [line[9:] for line in git("worktree", "list", "--porcelain").splitlines() if line.startswith("worktree ")]
        self.folders = [ROOT] + [t for t in trees if os.path.isdir(t) and not os.path.samefile(t, ROOT)]
        self.notes = []
        self.tasks = self._tasks()

    def committed(self, path):
        if path.endswith("/"):
            return any(f.startswith(path) for f in self.committed_files)
        return path in self.committed_files

    def on_disk(self, path):
        for folder in self.folders:
            full = os.path.join(folder, path)
            if os.path.exists(full):
                return full
        return None

    def read(self, path):
        full = self.on_disk(path)
        if full:
            with open(full, encoding="utf-8") as f:
                return f.read()
        for ref in git("for-each-ref", "--format=%(refname)", "refs/heads").split():
            try:
                return git("show", "%s:%s" % (ref, path))
            except subprocess.CalledProcessError:
                pass
        raise SystemExit("cannot find %s on this checkout or any branch" % path)

    def built(self, part):
        return all(self.committed(f.lstrip("?")) for f in PARTS[part][3])

    def _tasks(self):
        """ESP32 tasks and their cores, from every xTaskCreatePinnedToCore call."""
        seen = {}
        names = dict(re.findall(r"constexpr int (kCore\w+) = (\d);", self.read(ESP + "board.h")))
        folder = os.path.dirname(self.on_disk(ESP + "board.h") or "")
        for f in sorted(os.listdir(folder)) if folder else []:
            if f.endswith(".cpp"):
                with open(os.path.join(folder, f), encoding="utf-8") as source:
                    for task, core in re.findall(r'xTaskCreatePinnedToCore\([^;]*?"(\w+)"[^;]*?(\w+)\);', source.read()):
                        seen[task] = int(names.get(core, -1))
        return seen

    def numbers(self):
        found = {}
        for name, (path, pattern) in NUMBERS.items():
            match = re.search(pattern, self.read(path))
            if not match:
                raise SystemExit("%s no longer matches %s" % (path, pattern))
            found[name] = int(match.group(1).replace("'", ""), 0)
        return found

    def check(self, named_paths):
        """Compares what the pictures claim with the sources. Returns a list of mistakes."""
        wrong = []
        for part, (_, _, where, files) in PARTS.items():
            for f in files:
                started = self.committed(f.lstrip("?")) or self.on_disk(f.lstrip("?"))
                if not started and not f.startswith("?"):
                    wrong.append("part %r: there is no %s on any branch" % (part, f))
                if started and f.startswith("?"):
                    self.notes.append("%s exists now, take the ? off in repo_facts.py" % f[1:])
            named_paths = set(named_paths) | {where}
        for path in sorted(named_paths):
            if self.committed(path):
                continue
            if self.on_disk(path):
                self.notes.append("%s is in a worktree but not committed yet" % path)
            else:
                wrong.append("a picture or the page names %s, which is on no branch" % path)

        module = dict(re.findall(r"constexpr unsigned (kPin\w+) = (\d+);", self.read(FW + "board_config.h")))
        esp = dict(re.findall(r"(kPin\w+) = GPIO_NUM_(\d+);", self.read(ESP + "board.h")))
        for gp, name, pin, esp_name in PINS:
            if module.get(name) != str(gp):
                wrong.append("pins: the pictures say GP%d for %s, the firmware says %s" % (gp, name, module.get(name)))
            if pin is not None and esp.get(esp_name) != str(pin):
                wrong.append("pins: the pictures say ESP32 pin %d for %s, the code says %s" % (pin, esp_name, esp.get(esp_name)))
        wiring = set(re.findall(r'\(Z, "GP(\d+)"\), \(E, "(\d+)"\)', self.read("hardware/tools/gen_test_wiring.py")))
        if wiring != {(str(gp), str(pin)) for gp, _, pin, _ in PINS if pin is not None}:
            wrong.append("pins: hardware/tools/gen_test_wiring.py has other wires between the boards: %s" % sorted(wiring))
        both = re.search(r"kModuleBaud = (\d+)", self.read(ESP + "board.h"))
        if not both or int(both.group(1)) != self.numbers()["baud"]:
            wrong.append("the two ends of the serial link do not use the same speed")

        seen = self.tasks
        for task, core in TASKS.items():
            if seen.get(task) != core:
                wrong.append("tasks: the pictures put %r on core %d, the code says %s" % (task, core, seen.get(task)))
        for task in sorted(set(seen) - set(TASKS)):
            self.notes.append("task %r on core %d is in the code but not in the ESP32 picture" % (task, seen[task]))
        return wrong
