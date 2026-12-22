#!/usr/bin/env python3
# collector_test.py
# Description: PC tests of collector.py with requests a browser never sends: a body nested too deep
#              and a raw control character in the query. Each must get 400, not a dropped connection
# Status: complete
# Required: Python 3.7 or later, standard library only
#
#   python tools/bench/collector_test.py
#
# It starts collector.py on a free port of 127.0.0.1, sends what it sends over a plain socket, so
# that nothing is encoded on the way, and stops that collector again. No board is asked: the one
# address it allows has nothing listening.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import socket
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
failed = []


def free_port():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


PORT, NOBODY = free_port(), "127.0.0.1:%d" % free_port()


def ask(request_line, body=b""):
    """The status of the answer, 0 for a connection that was dropped without one."""
    head = "%s\r\nHost: 127.0.0.1:%d\r\nX-Bench: 1\r\nContent-Type: application/json\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" % (
        request_line, PORT, len(body))
    with socket.create_connection(("127.0.0.1", PORT), timeout=10) as s:
        s.sendall(head.encode("latin-1") + body)
        answer = b""
        try:
            while True:
                part = s.recv(4096)
                if not part:
                    break
                answer += part
        except (ConnectionResetError, socket.timeout):
            pass
    first = answer.split(b"\r\n", 1)[0].split()
    return int(first[1]) if len(first) > 1 and first[1].isdigit() else 0


def check(what, got, want):
    print("%s %s: %s" % ("ok  " if got == want else "FAIL", what, got))
    if got != want:
        failed.append(what)


def main():
    out = os.path.join(ROOT, ".claude", "scratch", "benchtest", "collector_test.jsonl")
    collector = subprocess.Popen([sys.executable, os.path.join(HERE, "collector.py"), "--port", str(PORT), "--allow", NOBODY, "--out", out],
                                 stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        for _ in range(100):
            try:
                socket.create_connection(("127.0.0.1", PORT), timeout=1).close()
                break
            except OSError:
                time.sleep(0.1)
        deep = b"[" * 990
        check("a result nested too deep", ask("POST /result HTTP/1.1", deep), 400)
        check("a POST to a board nested too deep", ask("POST /board/%s/api/player HTTP/1.1" % NOBODY, deep), 400)
        check("a raw \\x01 in the query", ask("GET /board/%s/api/state?a=\x01 HTTP/1.1" % NOBODY), 400)
        check("a raw \\x7f in the query", ask("GET /board/%s/api/state?a=\x7f HTTP/1.1" % NOBODY), 400)
        # What may pass goes on to the board, which is not there
        check("a plain query", ask("GET /board/%s/api/state?a=1&b=%%01 HTTP/1.1" % NOBODY), 502)
        check("a POST that is allowed", ask("POST /board/%s/api/player HTTP/1.1" % NOBODY, b'{"do": "stop"}'), 502)
    finally:
        collector.kill()  # the one this script started
        collector.wait()
    print("%d failed" % len(failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
