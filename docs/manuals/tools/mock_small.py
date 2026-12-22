# mock_small.py
# Description: serves the small page of the synth or the MIDI bridge on a PC, with made-up state,
#              for the screenshots of their manuals
# Status: complete
# Required: Python 3.7 or later, standard library only. manual.py and host/esp32-web/web/guide.*
#
# The page is the one in the firmware: the text between `kPage[] = R"(` and `)";` of its .cpp.
# The guide comes from the same files that go into the firmware, the tours from the manual.
#
#   python mock_small.py --manual bridge --port 8090
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import http.server
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import manual  # noqa: E402

# Made up, with the placeholders of the repo: no real names or addresses
STATES = {
    "bridge": {"gear": {"name": "Digital piano"}, "band": {"state": "in", "network": "QuantumBand-12ab", "name": "QuantumBand-12ab"},
               "version": "0.4.0"},
    "synth": {"sound": "Warm pad", "voices": 3, "most": 10, "short": False, "volume": 80, "muted": False,
              "band": {"state": "in", "network": "QuantumBand-12ab", "name": "QuantumBand-12ab"}, "version": "0.4.0", "chip": "ESP32"},
}


def page_of(cpp):
    with open(cpp, encoding="utf-8") as f:
        found = re.search(r'kPage\[\] = R"\((.*?)\)";', f.read(), re.S)
    if not found:
        raise SystemExit("no kPage in " + cpp)
    return found.group(1)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--manual", required=True, choices=sorted(STATES))
    parser.add_argument("--port", type=int, default=8090)
    args, _ = parser.parse_known_args()
    book = manual.Manual(args.manual)
    web = os.path.join(manual.WEB, "web")
    files = {
        "/tours.js": ("text/javascript", manual.tours_js(book)),
        "/guide.js": ("text/javascript", open(os.path.join(web, "guide.js"), encoding="utf-8").read()),
        "/guide.css": ("text/css", open(os.path.join(web, "guide.css"), encoding="utf-8").read()),
        "/api/state": ("application/json", json.dumps(STATES[args.manual])),
    }
    page = page_of(book.config["page"])

    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            kind, text = files.get(self.path.split("?")[0], ("text/html", page))
            body = text.encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", kind + "; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *a):
            pass

    http.server.ThreadingHTTPServer(("127.0.0.1", args.port), Handler).serve_forever()


if __name__ == "__main__":
    main()
