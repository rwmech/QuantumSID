# cdp.py
# Description: drives a headless Brave over its DevTools protocol, for the screenshots and the
#              PDF of the manuals
# Status: complete
# Required: Python 3.7 or later, standard library only, an installed Brave. Page work on this project
#           is done in Brave only (CLAUDE.md, Gates), so no other browser is taken in its place
#
# The browser gets a profile and a temp folder of its own under the scratch folder that it is
# given, and is stopped by its own process when the work is done. Nothing is downloaded.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import base64
import json
import os
import shutil
import socket
import struct
import subprocess
import time
import urllib.request


NO_BRAVE = ("Brave was not found. The screenshots and PDFs are made with Brave only, as the rules of the "
            "project want: install it, or set QSID_BROWSER to its brave.exe")

# Put into every page before its own scripts, for the screenshots. The pages draw a counter, a beat
# and play heads from the time a message came plus the time since, so a picture taken a few ms
# later shows something else. Here performance.now(), Date and the time of an animation frame
# stand still. A timer that fires moves the clock on by its delay, but only while its callback
# runs: a page that waits between two requests (the loops are fetched 250 ms apart) gets on, and
# what it draws afterwards is at the still time again. setInterval keeps the real time, the same
# number of rounds does not come in every run. Math.random() gives the same numbers every time.
# The still time moves on once, by 200 ms, when the page has been open for half a second and has
# had 10 messages over its WebSocket. The SID's page writes the words of its live view (the waves
# of the voices, the filter) only when 120 ms have passed since it last wrote them, and its first
# frames come before the first registers: with a clock that never moved, the words stayed "Silent"
# and "Filter off". On the SID the 10th message is about the 7th of its registers, which come
# every 40 ms, on the band's page about the 7th of the lamps of the instruments that play. Both
# mocks tell their state every second, so the counter, the beat and the play heads are anchored
# at the new time again by the next state. after_step() waits for the step and 1.1 s more, so that
# such a state has come: a slow run with only 2 s after the load sometimes had none in between,
# and its picture was 200 ms on.
# The page files are not changed, and the mocks run with --frozen, so their clocks stand still too.
STILL = r"""
(() => {
  const base = 100000, wall = %(wall)d;
  let rest = base, now = base;
  const realNow = performance.now.bind(performance);
  performance.now = () => now;
  const RealDate = Date;
  window.Date = class extends RealDate {
    constructor(...a) { if (a.length) super(...a); else super(wall + now - base); }
    static now() { return wall + now - base; }
  };
  const later = window.setTimeout.bind(window);
  window.setTimeout = (fn, delay = 0, ...more) => {
    if (typeof fn !== 'function') return later(fn, delay, ...more);
    const due = now + Math.max(0, Number(delay) || 0);
    return later(() => {
      now = Math.max(rest, due);
      try { fn(...more); } finally { now = rest; }
    }, delay);
  };
  let messages = 0, early = true, sockets = 0, steppedAt = -1;
  const step = () => { if (!early && messages >= 10 && rest === base) { rest += 200; now = rest; steppedAt = realNow(); } };
  later(() => { early = false; step(); }, 500);
  // Real ms since the step, -1 before it, null on a page without a WebSocket, which never steps
  window.__stillSince = () => (steppedAt >= 0 ? realNow() - steppedAt : sockets ? -1 : null);
  const Socket = window.WebSocket;
  window.WebSocket = class extends Socket {
    constructor(...a) { super(...a); sockets++; this.addEventListener('message', () => { messages++; step(); }); }
  };
  const frame = window.requestAnimationFrame.bind(window);
  window.requestAnimationFrame = (fn) => frame(() => fn(now));
  let seed = 7;
  Math.random = () => { seed = (seed * 16807) %% 2147483647; return (seed - 1) / 2147483646; };
})();
"""


def find_browser():
    """Brave, or what QSID_BROWSER names, which has to be a Brave too. None without one."""
    wanted = os.environ.get("QSID_BROWSER")
    if wanted:
        return wanted if "brave" in os.path.basename(wanted).lower() and os.path.isfile(wanted) else None
    for folder in (os.environ.get("ProgramFiles", ""), os.environ.get("ProgramFiles(x86)", ""),
                   os.environ.get("LOCALAPPDATA", "")):
        path = os.path.join(folder, "BraveSoftware", "Brave-Browser", "Application", "brave.exe")
        if folder and os.path.isfile(path):
            return path
    for name in ("brave-browser", "brave"):
        if shutil.which(name):
            return shutil.which(name)
    return None


class Socket:
    """A WebSocket client with just what the DevTools protocol needs: text frames, both ways."""

    def __init__(self, url):
        assert url.startswith("ws://")
        host_port, path = url[5:].split("/", 1)
        host, port = host_port.split(":")
        self.sock = socket.create_connection((host, int(port)), timeout=60)
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall(("GET /%s HTTP/1.1\r\nHost: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                           "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (path, host_port, key)).encode())
        head = b""
        while b"\r\n\r\n" not in head:
            part = self.sock.recv(4096)
            if not part:
                raise RuntimeError("the browser closed the DevTools connection")
            head += part
        if b" 101 " not in head.split(b"\r\n", 1)[0]:
            raise RuntimeError("the browser refused the DevTools connection: %r" % head[:200])
        self.buffer = head.split(b"\r\n\r\n", 1)[1]

    def _take(self, n):
        while len(self.buffer) < n:
            part = self.sock.recv(1 << 20)
            if not part:
                raise RuntimeError("the browser closed the DevTools connection")
            self.buffer += part
        data, self.buffer = self.buffer[:n], self.buffer[n:]
        return data

    def send(self, text):
        data = text.encode("utf-8")
        mask = os.urandom(4)
        n = len(data)
        if n < 126:
            head = struct.pack("!BB", 0x81, 0x80 | n)
        elif n < 65536:
            head = struct.pack("!BBH", 0x81, 0x80 | 126, n)
        else:
            head = struct.pack("!BBQ", 0x81, 0x80 | 127, n)
        body = bytes(b ^ mask[i % 4] for i, b in enumerate(data))
        self.sock.sendall(head + mask + body)

    def receive(self):
        message = b""
        while True:
            first, second = self._take(2)
            n = second & 0x7F
            if n == 126:
                n = struct.unpack("!H", self._take(2))[0]
            elif n == 127:
                n = struct.unpack("!Q", self._take(8))[0]
            mask = self._take(4) if second & 0x80 else None
            data = self._take(n)
            if mask:
                data = bytes(b ^ mask[i % 4] for i, b in enumerate(data))
            opcode = first & 0x0F
            if opcode == 0x9:  # ping
                self.sock.sendall(struct.pack("!BB", 0x8A, 0x80 | len(data)) + b"\0\0\0\0" + data)
                continue
            if opcode == 0x8:
                raise RuntimeError("the browser closed the DevTools connection")
            message += data
            if first & 0x80:
                return message.decode("utf-8")

    def close(self):
        try:
            self.sock.close()
        except OSError:
            pass


class Browser:
    """One headless browser with one page. Use it with `with`."""

    def __init__(self, scratch, coarse=False):
        self.scratch = scratch
        self.coarse = coarse
        self.process = None
        self.ws = None
        self.next_id = 0
        self.events = []

    def __enter__(self):
        browser = find_browser()
        if not browser:
            raise SystemExit(NO_BRAVE)
        profile = os.path.join(self.scratch, "browser-coarse" if self.coarse else "browser")
        temp = os.path.join(self.scratch, "tmp")
        os.makedirs(profile, exist_ok=True)
        os.makedirs(temp, exist_ok=True)
        port_file = os.path.join(profile, "DevToolsActivePort")
        if os.path.exists(port_file):
            os.remove(port_file)
        command = [browser, "--headless=new", "--no-first-run", "--no-default-browser-check",
                   "--disable-background-networking", "--disable-component-update", "--disable-sync",
                   "--disable-extensions", "--hide-scrollbars", "--mute-audio", "--disable-gpu",
                   "--renderer-process-limit=1", "--remote-debugging-port=0",
                   "--user-data-dir=" + profile.replace("\\", "/"), "about:blank"]
        if self.coarse:
            command.insert(1, "--blink-settings=primaryPointerType=2,availablePointerTypes=2,primaryHoverType=1,availableHoverTypes=1")
        environment = dict(os.environ, TEMP=temp, TMP=temp, TMPDIR=temp)
        self.log = open(os.path.join(self.scratch, "browser.log"), "w")
        self.process = subprocess.Popen(command, env=environment, stdin=subprocess.DEVNULL,
                                        stdout=self.log, stderr=self.log)
        for _ in range(300):
            if os.path.exists(port_file):
                with open(port_file) as f:
                    lines = f.read().split()
                if len(lines) >= 2:
                    break
            time.sleep(0.05)
        else:
            self.__exit__(None, None, None)
            raise SystemExit("the browser did not open its DevTools port")
        port = int(lines[0])
        for _ in range(100):
            try:
                with urllib.request.urlopen("http://127.0.0.1:%d/json/list" % port, timeout=5) as r:
                    pages = [t for t in json.load(r) if t.get("type") == "page"]
                if pages:
                    break
            except OSError:
                pass
            time.sleep(0.05)
        self.ws = Socket(pages[0]["webSocketDebuggerUrl"])
        self.call("Page.enable")
        self.call("Runtime.enable")
        return self

    def __exit__(self, *exc):
        if self.ws:
            self.ws.close()
        if self.process and self.process.poll() is None:
            self.process.terminate()
            try:
                self.process.wait(10)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait(10)
        if getattr(self, "log", None):
            self.log.close()

    def call(self, method, **params):
        self.next_id += 1
        mine = self.next_id
        self.ws.send(json.dumps({"id": mine, "method": method, "params": params}))
        while True:
            message = json.loads(self.ws.receive())
            if message.get("id") == mine:
                if "error" in message:
                    raise RuntimeError("%s: %s" % (method, message["error"].get("message")))
                return message.get("result", {})
            if "method" in message:
                self.events.append(message)
                del self.events[:-200]

    def size(self, width, height, scale=1):
        self.call("Emulation.setDeviceMetricsOverride", width=width, height=height,
                  deviceScaleFactor=scale, mobile=False)
        if self.coarse:
            self.call("Emulation.setTouchEmulationEnabled", enabled=True, maxTouchPoints=5)

    def still(self, wall_ms):
        """From the next page on, its clock stands still, so that what it draws from the time (a
        counter, a beat, a play head) is the same in every shot: see STILL. Its dice are fixed too,
        and the time zone and language do not come from this PC."""
        self.call("Page.addScriptToEvaluateOnNewDocument", source=STILL % dict(wall=int(wall_ms)))
        self.call("Emulation.setTimezoneOverride", timezoneId="UTC")
        self.call("Emulation.setLocaleOverride", locale="en-US")

    def go(self, url, settle=1.5):
        self.events.clear()
        self.call("Page.navigate", url=url)
        end = time.time() + 30
        while time.time() < end:
            if any(e.get("method") in ("Page.loadEventFired", "Page.navigatedWithinDocument") for e in self.events):
                break
            self.js("1")
        time.sleep(settle)

    def after_step(self, seconds=1.1, most=8):
        """Waits until the still clock of the page has made its step, see STILL, and `seconds` more,
        so that a state of the mock has come after it. False if it did not within `most` s. A page
        without a WebSocket never steps, and is not waited for."""
        end = time.time() + most
        while time.time() < end:
            since = self.js("window.__stillSince ? window.__stillSince() : null")
            if since is None or since >= seconds * 1000:
                return True
            time.sleep(0.05)
        return False

    def js(self, expression, wait=True):
        """The value of an expression, which may be a promise."""
        result = self.call("Runtime.evaluate", expression=expression, awaitPromise=wait, returnByValue=True)
        if "exceptionDetails" in result:
            raise RuntimeError("in the page: %s" % json.dumps(result["exceptionDetails"])[:600])
        return result.get("result", {}).get("value")

    def shot(self, path, quality=90):
        data = self.call("Page.captureScreenshot", format="jpeg" if path.endswith(".jpg") else "png",
                         quality=quality, captureBeyondViewport=False)["data"]
        with open(path, "wb") as f:
            f.write(base64.b64decode(data))

    def pdf(self, path, outline=True):
        params = dict(printBackground=True, preferCSSPageSize=True, displayHeaderFooter=False,
                      generateTaggedPDF=True, generateDocumentOutline=outline)
        try:
            data = self.call("Page.printToPDF", **params)["data"]
        except RuntimeError:  # an older browser without the outline or the tags
            for key in ("generateTaggedPDF", "generateDocumentOutline"):
                params.pop(key)
            data = self.call("Page.printToPDF", **params)["data"]
        with open(path, "wb") as f:
            f.write(base64.b64decode(data))
