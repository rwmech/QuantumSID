#!/usr/bin/env python3
# collector.py
# Description: serves the bench test page on this PC, passes its requests on to the boards and
#              writes every answer and measured value to a file
# Status: complete
# Required: Python 3.7 or later, standard library only
#
#   python tools/bench/collector.py           then open http://127.0.0.1:8765
#   --port 8770             another port
#   --main 192.168.4.1      the main board, as the page starts with
#   --sid 192.168.4.2       the SID. The page takes the address the main board reports instead
#   --out PATH              the results file, .claude/scratch/benchtest/results.jsonl by default
#   --sheet PATH            another test sheet, sheet.json beside this file by default
#   --allow HOST:PORT       one more address the page may reach, such as a mock server. Repeat it
#
# Why the page is served from here and not pasted into a board's page: the boards send a
# Content-Security-Policy with connect-src 'self', so a script on their page cannot reach this
# PC, and their API sends no CORS headers, so a page from elsewhere cannot read it. Here both
# are one origin: the page asks /board/192.168.4.2/api/state and this server asks the board.
#
# What the page may do through here, and nothing else:
#   GET  /api/... on 192.168.4.1 to .254 (port 80) and on the --allow addresses, the path decoded
#        once, with no "%" left and no part "." or ".."
#   POST /api/player with {"do": "demo"} or {"do": "stop"}, the only change a check makes itself.
#        No key twice, and the board gets the checked object written anew
# Every request but the page's own files needs the header X-Bench: 1, which a page of another
# site cannot send without asking first, and that is refused. Only 127.0.0.1 is listened on.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import json
import os
import re
import socket
import threading
import time
import urllib.error
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, unquote, urlparse

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
FILES = {
    "/": ("runner.html", "text/html; charset=utf-8"),
    "/runner.js": ("runner.js", "text/javascript; charset=utf-8"),
    "/runner.css": ("runner.css", "text/css; charset=utf-8"),
}
CSP = "default-src 'self'; style-src 'self' 'unsafe-inline'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'"
# Each of these is used with fullmatch: a "$" with match would also take a name or path that ends in a
# newline, such as "/board/192.168.4.2%0A/api/state"
HOTSPOT = re.compile(r"192\.168\.4\.([0-9]{1,3})")
LOCAL_NAME = re.compile(r"[a-z0-9-]{1,40}\.local")
# What a path to a board may hold once decoded: no "%", "?", "#", backslash or anything else read twice
API_PATH = re.compile(r"/api/[A-Za-z0-9._~/-]*")
POSTS = {"/api/player": {"demo", "stop"}}
MOST_RESULT = 64 * 1024
MOST_ANSWER = 2 * 1024 * 1024
BOARD_TIMEOUT = 4

parser = argparse.ArgumentParser(description="Serves the bench test page and keeps its results")
parser.add_argument("--port", type=int, default=8765)
parser.add_argument("--main", default="192.168.4.1")
parser.add_argument("--sid", default="192.168.4.2")
parser.add_argument("--out", default=os.path.join(ROOT, ".claude", "scratch", "benchtest", "results.jsonl"))
parser.add_argument("--sheet", default=os.path.join(HERE, "sheet.json"))
parser.add_argument("--allow", action="append", default=[], metavar="HOST:PORT")
args = parser.parse_args()

write_lock = threading.Lock()
saved = 0
# Requests go straight to the board, never through a proxy that the PC may have set
opener = urllib.request.build_opener(urllib.request.ProxyHandler({}))


def allowed_board(where):
    """True for a board on the main board's network, or an address given with --allow."""
    if where in args.allow:
        return True
    m = HOTSPOT.fullmatch(where)
    return bool(m) and 1 <= int(m.group(1)) <= 254


def no_twice(pairs):
    """A key given twice is refused: Python keeps the last one, the board's cJSON the first."""
    keys = [k for k, _ in pairs]
    if len(set(keys)) != len(keys):
        raise ValueError("a key is given twice")
    return dict(pairs)


class TooDeep(Exception):
    """JSON nested so deep that Python gives up on it, which about 990 "[" do."""


def allowed_post(path, body):
    """The body to send on, written anew from what was checked, or None. TooDeep for one that Python
    cannot read, which would otherwise drop the connection."""
    try:
        data = json.loads(body.decode("utf-8"), object_pairs_hook=no_twice)
    except (UnicodeDecodeError, ValueError):
        return None
    except RecursionError as e:
        raise TooDeep() from e
    # A "do" that is a list or an object cannot be looked up in a set, so its type is checked first
    if isinstance(data, dict) and set(data) == {"do"} and isinstance(data["do"], str) and data["do"] in POSTS.get(path, ()):
        return json.dumps({"do": data["do"]}).encode()
    return None


def api_path(path):
    """True for a path to a board's API, already decoded once. A "%" left after that is refused, and
    so is a part that is "." or "..", which a server could read as a step up."""
    if "%" in path or not API_PATH.fullmatch(path):
        return False
    return not any(part in (".", "..") for part in path.split("/"))


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = "bench"
    sys_version = ""

    def log_message(self, *_):
        pass

    def reply(self, code, data, kind="application/json", extra=None):
        data = data if isinstance(data, bytes) else json.dumps(data).encode()
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Content-Security-Policy", CSP)
        for k, v in (extra or {}).items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def refuse(self, code, why):
        self.close_connection = True
        self.reply(code, {"error": why})

    def ours(self):
        """Only this PC's own name for us, so that a web site cannot rebind its name to us."""
        return self.headers.get("Host", "") in ("127.0.0.1:%d" % args.port, "localhost:%d" % args.port)

    def from_page(self):
        return self.headers.get("X-Bench") == "1"

    def body(self, most):
        try:
            size = int(self.headers.get("Content-Length", "0"))
        except ValueError:
            return None
        if size < 0 or size > most:
            return None
        return self.rfile.read(size) if size else b""

    def do_OPTIONS(self):
        self.refuse(403, "No requests from other sites")

    def do_GET(self):
        if not self.ours():
            return self.refuse(403, "Open this as http://127.0.0.1:%d" % args.port)
        url = urlparse(self.path)
        if url.path in FILES:
            name, kind = FILES[url.path]
            with open(os.path.join(HERE, name), "rb") as f:
                return self.reply(200, f.read(), kind)
        if url.path == "/sheet.json":
            with open(args.sheet, "rb") as f:
                return self.reply(200, f.read())
        if not self.from_page():
            return self.refuse(403, "This request did not come from the bench page")
        if url.path == "/config":
            return self.reply(200, {"main": args.main, "sid": args.sid, "allow": args.allow, "saved": saved,
                                    "out": os.path.relpath(args.out, ROOT).replace(os.sep, "/")})
        if url.path == "/resolve":
            return self.resolve(parse_qs(url.query).get("name", [""])[0])
        if url.path.startswith("/board/"):
            return self.board("GET", url, None)
        self.refuse(404, "No such page")

    def do_POST(self):
        if not self.ours() or not self.from_page():
            return self.refuse(403, "This request did not come from the bench page")
        url = urlparse(self.path)
        if url.path == "/result":
            return self.result()
        if url.path.startswith("/board/"):
            body = self.body(1024)
            if body is None:
                return self.refuse(413, "Too large")
            return self.board("POST", url, body)
        self.refuse(404, "No such page")

    def result(self):
        global saved
        body = self.body(MOST_RESULT)
        if body is None:
            return self.refuse(413, "A result is at most 64 KB")
        try:
            line = json.loads(body.decode("utf-8"))
        except (UnicodeDecodeError, ValueError, RecursionError):
            return self.refuse(400, "Not JSON")
        if not isinstance(line, dict):
            return self.refuse(400, "Not a JSON object")
        line["saved"] = time.strftime("%Y-%m-%dT%H:%M:%S%z")
        text = json.dumps(line, ensure_ascii=False, separators=(",", ":")) + "\n"
        with write_lock:
            os.makedirs(os.path.dirname(args.out), exist_ok=True)
            with open(args.out, "a", encoding="utf-8") as f:
                f.write(text)
            saved += 1
            count = saved
        self.reply(200, {"saved": count})

    def board(self, method, url, body):
        try:
            rest = unquote(url.path[len("/board/"):], errors="strict")
        except UnicodeDecodeError:
            return self.refuse(400, "Not a path")
        where, _, path = rest.partition("/")
        path = "/" + path
        if not allowed_board(where):
            return self.refuse(403, "Only boards on the main board's network")
        if not api_path(path):
            return self.refuse(403, "Only the boards' API")
        # What urllib refuses with InvalidURL, such as a raw \x01, which would drop the connection
        if any(not 0x21 <= ord(c) <= 0x7E for c in url.query):
            return self.refuse(400, "Not a query")
        if method == "POST":
            try:
                body = allowed_post(path, body)
            except TooDeep:
                return self.refuse(400, "Nested too deep")
            if body is None:
                return self.refuse(403, "The bench page changes nothing on a board but play and stop the demo")
        target = "http://%s%s%s" % (where, path, "?" + url.query if url.query else "")
        headers = {"X-QuantumSID": "1"} if method == "POST" else {}
        if body:
            headers["Content-Type"] = "application/json"
        request = urllib.request.Request(target, data=body if method == "POST" else None, headers=headers, method=method)
        started = time.monotonic()
        try:
            with opener.open(request, timeout=BOARD_TIMEOUT) as answer:
                code, kind, data = answer.status, answer.headers.get("Content-Type", ""), answer.read(MOST_ANSWER)
        except urllib.error.HTTPError as e:
            code, kind, data = e.code, e.headers.get("Content-Type", ""), e.read(MOST_ANSWER)
        except (urllib.error.URLError, socket.timeout, OSError) as e:
            reason = getattr(e, "reason", e)
            return self.reply(502, {"error": "The board does not answer", "why": str(reason)[:200], "unreachable": True})
        took = "%.1f" % ((time.monotonic() - started) * 1000)
        self.reply(code, data, kind or "application/octet-stream", {"X-Bench-Ms": took})

    def resolve(self, name):
        """What this PC finds for a .local name. Asked in a thread, since the lookup has no time limit."""
        if not LOCAL_NAME.fullmatch(name):
            return self.refuse(400, "Only names like quantumsid-12ab.local")
        found = {}

        def look():
            try:
                found["addresses"] = sorted({a[4][0] for a in socket.getaddrinfo(name, 80, socket.AF_INET)})
            except OSError as e:
                found["error"] = str(e)[:200]

        started = time.monotonic()
        t = threading.Thread(target=look, daemon=True)
        t.start()
        t.join(6)
        found.setdefault("error", "" if "addresses" in found else "no answer within 6 s")
        found["ms"] = round((time.monotonic() - started) * 1000)
        self.reply(200, found)


def main():
    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    server.daemon_threads = True
    print("Bench page: http://127.0.0.1:%d   results go to %s" % (args.port, args.out), flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
