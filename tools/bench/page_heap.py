#!/usr/bin/env python3
# page_heap.py
# Description: measures how low the internal memory of the main board falls while its page loads,
#              and how soon the board lets go of a page whose browser was killed
# Status: complete, tried with the mock of the main board only, not yet with a board
# Required: Python 3.7 or later, Brave, a PC in the main board's network. For the restarts the
#           board's UART and the esptool that PlatformIO installs
#
#   python tools/bench/page_heap.py --label old --port COM9       three restarts, six loads after each
#   python tools/bench/page_heap.py --label new --port COM9       the same with the other firmware
#   python tools/bench/page_heap.py --table                       only what was measured so far
#
#   --browsers 2     that many browsers load the page at the same moment
#   --runs 3, --loads 6, --board 192.168.4.1, --brave PATH, --out PATH
#   without --port   no restart: one run on the board as it is. The lowest values are then those
#                    since its last start
#
# Identify the port first, it is opened as given. Each load is a whole one, without the browser's
# cache. The lowest values of a board only ever fall, so each restart gives one series.
#
# In the table: "low" is all of the internal memory, "plain" what is left of it for malloc(), without
# the 32 KB that ESP-IDF keeps back, "-" with firmware that does not say. "load" is the time until
# the page was there with all its files, the middle one and the longest.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import glob
import json
import os
import shutil
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools" / "reader"))
import reader as R  # noqa: E402

VIEWS = ("#looper", "#arranger", "#tracker")


def stats(address):
    """The stats of the board, or None if it does not answer"""
    try:
        with urllib.request.urlopen("http://%s/api/stats" % address, timeout=4) as reply:
            return json.loads(reply.read().decode("utf-8"))
    except (OSError, ValueError):
        return None


def restart(port):
    home = os.path.expanduser("~").replace("\\", "/") + "/.platformio"
    tools = sorted(glob.glob(home + "/packages/tool-esptoolpy*/esptool.py"))
    pythons = [p for p in (home + "/penv/Scripts/python.exe", home + "/penv/bin/python") if os.path.exists(p)]
    if not tools or not pythons:
        sys.exit("esptool of PlatformIO was not found. Restart the board by hand and leave --port out")
    done = subprocess.run([pythons[0], tools[-1], "--chip", "esp32s3", "--port", port, "--after", "hard_reset", "chip_id"],
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    if done.returncode:
        sys.exit("no restart: " + done.stdout[-300:])


class Browser:
    """A Brave without a window and without sound, with a profile of its own"""

    def __init__(self, folder, exe):
        shutil.rmtree(str(folder), ignore_errors=True)
        os.makedirs(str(folder / "tmp"))
        debug = R.free_port()
        self.brave = subprocess.Popen(
            [exe, "--headless=new", "--mute-audio", "--no-first-run", "--disable-background-networking", "--disable-component-update",
             "--disable-sync", "--user-data-dir=" + str(folder / "profile"), "--remote-debugging-port=%d" % debug,
             "--remote-allow-origins=http://127.0.0.1:%d" % debug, "about:blank"],
            env=dict(os.environ, TMP=str(folder / "tmp"), TEMP=str(folder / "tmp")),
            stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        where = None
        for _ in range(150):
            try:
                with urllib.request.urlopen("http://127.0.0.1:%d/json" % debug, timeout=2) as reply:
                    where = [t for t in json.loads(reply.read().decode()) if t["type"] == "page"][0]["webSocketDebuggerUrl"]
                break
            except (OSError, ValueError, IndexError):
                time.sleep(.1)
        if not where:
            self.brave.kill()
            sys.exit("Brave did not start")
        self.count = 0
        self.web = R.Socket(debug, where, self.heard)
        for domain in ("Page", "Runtime", "Network"):
            self.web.call(domain + ".enable")
        self.web.call("Network.setCacheDisabled", cacheDisabled=True)

    def heard(self, method, params):
        if method == "Page.javascriptDialogOpening":  # the page asks before it leaves loops that are not saved
            self.web.send("Page.handleJavaScriptDialog", dict(accept=True))

    def js(self, code):
        return self.web.call("Runtime.evaluate", expression=code, returnByValue=True)["result"].get("value")

    def go(self, board, view):
        # Another part after # alone would not load the page again. The board does not look at what follows ?
        self.count += 1
        self.web.call("Page.navigate", url="http://%s/?load=%d%s" % (board, self.count, view))

    def loaded(self, seconds=40):
        """Milliseconds until all files were there, None if they were not within that time"""
        end = time.time() + seconds
        while time.time() < end:
            ms = self.js("location.search === '?load=%d' && performance.timing.loadEventEnd > 0 ? performance.timing.loadEventEnd - performance.timing.navigationStart : 0" % self.count)
            if ms:
                return ms
            time.sleep(.2)
        return None

    def kill(self):
        self.brave.kill()  # the one started here. Its connections are cut off without a goodbye
        self.brave.wait()


def measure(args, exe, run):
    if args.port:
        restart(args.port)
    end, first = time.time() + 180, None
    while time.time() < end and not first:
        first = stats(args.board)
        if first and args.port and first["board"]["uptime"] > 180:
            first = None  # not restarted yet
        if not first:
            time.sleep(3)
    if not first:
        sys.exit("the board does not answer at %s" % args.board)
    if args.port:
        time.sleep(15)
    start = stats(args.board) or first
    folder = REPO / ".claude" / "scratch" / "page_heap"
    browsers, rows, times = [], [], []
    try:
        for n in range(args.browsers):
            browsers.append(Browser(folder / ("brave-%d" % n), exe))
        for load in range(args.loads):
            for b in browsers:
                b.go(args.board, VIEWS[load % len(VIEWS)])
            times += [b.loaded() for b in browsers]
            time.sleep(5)
            now = stats(args.board)
            if now:
                rows.append(now["board"])
        last = stats(args.board) or {}
    finally:
        for b in browsers:
            b.kill()
    # How long the killed pages keep their places. Another device with the page open counts as well
    before = start["board"].get("pages")
    gone, killed = None, time.time()
    while before is not None and time.time() < killed + 40:
        now = stats(args.board)
        if now and now["board"].get("pages", 0) <= before:
            gone = round(time.time() - killed, 1)
            break
        time.sleep(.5)
    end = (stats(args.board) or last or start)
    return dict(label=args.label, run=run, browsers=args.browsers, restarted=bool(args.port), start=start["board"], loads=rows,
                times=times, gone=gone, end=end["board"], units=end.get("units", []), at=time.strftime("%Y-%m-%d %H:%M:%S"))


def table(path):
    if not path.is_file():
        sys.exit("nothing measured yet")
    kb = lambda b, key: "%5.1f" % (b[key] / 1024) if b and key in b else "    -"  # noqa: E731
    print("label         browsers run | after start: low plain | after the loads: low plain | free again | load s: middle longest failed | "
          "most sockets pages refused | killed pages gone after s | radio lost worst ms")
    for line in path.read_text(encoding="utf-8").splitlines():
        r = json.loads(line)
        a, b = r["start"], r["end"]
        times = sorted(t for t in r["times"] if t)
        print("%-13s %8d %3d | %16s %s | %20s %s | %10s | %14s %7s %6d | %12s %5s %7s | %25s | %10d %8.1f" % (
            r["label"], r["browsers"], r["run"], kb(a, "heapLow"), kb(a, "heapPlainLow"), kb(b, "heapLow"), kb(b, "heapPlainLow"), kb(b, "heap"),
            "%.1f" % (times[len(times) // 2] / 1000) if times else "-", "%.1f" % (times[-1] / 1000) if times else "-", len(r["times"]) - len(times),
            b.get("socketsMost", "-"), b.get("pagesMost", "-"), b.get("pagesRefused", "-"), "-" if r["gone"] is None else r["gone"],
            sum(u.get("lost", 0) for u in r["units"]), max([u.get("worst", 0) for u in r["units"]] or [0]) / 1000))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--label")
    parser.add_argument("--port")
    parser.add_argument("--board", default="192.168.4.1")
    parser.add_argument("--runs", type=int, default=3)
    parser.add_argument("--loads", type=int, default=6)
    parser.add_argument("--browsers", type=int, default=1)
    parser.add_argument("--brave")
    parser.add_argument("--out", type=Path, default=REPO / ".claude" / "scratch" / "page_heap" / "results.jsonl")
    parser.add_argument("--table", action="store_true")
    args = parser.parse_args()
    if not args.table:
        if not args.label:
            parser.error("name the firmware with --label, or show what there is with --table")
        exe = args.brave or next((b for b in R.BRAVES if os.path.exists(b)), None)
        if not exe:
            sys.exit("Brave was not found, name it with --brave")
        args.out.parent.mkdir(parents=True, exist_ok=True)
        for run in range(1, (args.runs if args.port else 1) + 1):
            result = measure(args, exe, run)
            with args.out.open("a", encoding="utf-8") as f:
                f.write(json.dumps(result) + "\n")
            print("run %d done" % run, flush=True)
    table(args.out)


if __name__ == "__main__":
    main()
