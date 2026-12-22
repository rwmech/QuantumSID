#!/usr/bin/env python3
# make_proofs.py
# Description: draws the proofs of the Tracker page, A to D, at 1920x1080 and at 1024x768 with a
#              touch pointer, and a sheet with all of them side by side. Each proof is the real
#              header and skin of the main board's page (web/app.css, web_main/main.css and
#              loops.css) with proofs.css and proofs.js on top. Nothing of it is product code
# Status: complete for the proofs of 2026-12-22
# Required: Python 3.7 or later with Pillow, and Brave. Never Edge: the rules of the repo
#
#   python docs/tracker/make_proofs.py --scratch DIR
#   DIR takes the pages, the profile of the browser and its temp files. The PNGs go next to this file
#   --only a,c       some proofs only
#
# Brave runs headless with --mute-audio and a profile of its own in DIR, and is stopped by
# subprocess itself if it hangs, so only the process this script started.
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import os
import re
import subprocess
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
WEB = os.path.join(ROOT, "host", "esp32-web")
PROOFS = {
    "a": "Arranger",
    "b": "Pattern rows",
    "c": "Scene grid",
    "d": "Looper with a song",
}
SIZES = [("desktop", 1920, 1080, False), ("tablet", 1024, 768, True)]
COARSE = "--blink-settings=primaryPointerType=2,availablePointerTypes=2,primaryHoverType=1,availableHoverTypes=1"


def url(path):
    return "file:///" + path.replace("\\", "/")


def read(*parts):
    with open(os.path.join(*parts), encoding="utf-8") as f:
        return f.read()


def drawings():
    page = read(WEB, "web", "index.html")
    found = re.search(r"<!-- shared: drawings -->(.*?)<!-- /shared -->", page, re.S)
    if not found:
        raise SystemExit("web/index.html has no shared drawings any more: look at drawings() here")
    return found.group(1)


def header():
    page = read(WEB, "web_main", "index.html")
    found = re.search(r'<svg class="sprites".*?</svg>.*?(<header class="top">.*?</header>)', page, re.S)
    if not found:
        raise SystemExit("web_main/index.html has no header in the expected place: look at header() here")
    sprites = re.search(r'<svg class="sprites".*?</svg>', page, re.S).group(0)
    top = found.group(1)
    tracker = '<a href="#tracker" aria-current="page"><svg aria-hidden="true"><use href="#i-cassette"/></svg>Tracker</a>'
    top = re.sub(r'(<a href="#loops">.*?</a>)', r"\1\n    " + tracker, top, count=1, flags=re.S)
    top = top.replace('<li id="lamp-units">No instruments</li>', '<li id="lamp-units" class="on">4 instruments</li>')
    top = top.replace('<li id="lamp-midi">No keyboard</li>', '<li id="lamp-midi" class="on">Keyboard</li>')
    top = top.replace('<small class="fw" id="fw-tag"></small>', '<small class="fw" id="fw-tag">0.1.0 proof</small>')
    return sprites, top


def page(proof):
    sprites, top = header()
    css = [os.path.join(WEB, "web", "app.css"), os.path.join(WEB, "web_main", "main.css"),
           os.path.join(WEB, "web_main", "loops.css"), os.path.join(WEB, "web", "guide.css"),
           os.path.join(WEB, "web", "skins.css"), os.path.join(HERE, "proofs.css")]
    links = "\n".join('<link rel="stylesheet" href="%s">' % url(c) for c in css)
    return """<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Tracker, proof %s</title>
%s
</head>
<body class="proof-%s">
%s
%s
%s
<main id="main"><section id="loops-screen" class="screen tracker" data-proof="%s" aria-label="Tracker"></section></main>
<script src="%s"></script>
</body></html>
""" % (proof.upper(), links, proof, drawings(), sprites, top, proof, url(os.path.join(HERE, "proofs.js")))


def sheet_page(shots):
    cells = []
    for proof, name in PROOFS.items():
        if proof not in shots:
            continue
        cells.append("""<figure><figcaption><b>%s</b> %s</figcaption>
<img class="big" src="%s"><img class="small" src="%s"></figure>""" % (
            proof.upper(), name, url(shots[proof]["desktop"]), url(shots[proof]["tablet"])))
    return """<!doctype html><html><head><meta charset="utf-8"><style>
body { margin: 0; padding: 24px 28px; background: #0d0b0a; color: #dad1c6; font: 16px/1.3 Bahnschrift, Arial, sans-serif; }
h1 { margin: 0 0 4px; font-size: 26px; font-weight: 600; color: #e2d8cb; }
p { margin: 0 0 18px; color: #a3988b; }
.row { display: grid; grid-template-columns: repeat(%d, 1fr); gap: 22px; }
figure { margin: 0; display: grid; gap: 8px; align-content: start; }
figcaption { font-size: 18px; } figcaption b { color: #ff8526; margin-right: 6px; }
img { display: block; width: 100%%; border: 1px solid #38322d; }
img.small { width: 64%%; }
</style></head><body>
<h1>Tracker page: the proofs side by side</h1>
<p>Each at 1920 x 1080 above and at 1024 x 768 with touch below. The default skin, a made-up song of 52 bars for the SID, Synth, Piano and Drums.</p>
<div class="row">%s</div></body></html>""" % (len(cells), "\n".join(cells))


def shoot(browser, html, png, width, height, coarse, scratch):
    temp = os.path.join(scratch, "tmp")
    os.makedirs(temp, exist_ok=True)
    if os.path.exists(png):
        os.remove(png)
    command = [browser, "--headless=new", "--mute-audio", "--no-first-run", "--disable-background-networking",
               "--disable-component-update", "--disable-sync", "--hide-scrollbars", "--disable-gpu",
               "--allow-file-access-from-files",
               "--user-data-dir=" + os.path.join(scratch, "browser").replace("\\", "/"),
               "--window-size=%d,%d" % (width, height), "--force-device-scale-factor=1",
               "--virtual-time-budget=3000", "--screenshot=" + png.replace("\\", "/")]
    if coarse:
        command.append(COARSE)
    command.append(url(html))
    environment = dict(os.environ, TEMP=temp, TMP=temp, TMPDIR=temp)
    for _ in range(2):  # the first start with an empty profile can hang, the second one then works
        with open(os.path.join(scratch, "browser.log"), "a") as log:
            try:
                subprocess.run(command, env=environment, stdin=subprocess.DEVNULL, stdout=log, stderr=log, timeout=40)
            except subprocess.TimeoutExpired:
                pass  # run() has stopped the browser it started
        if os.path.exists(png):
            return
    raise SystemExit("Brave wrote no " + png)


def shrink(raw, out, width=None):
    """256 colours are plenty for flat panels, and keep the file small. The repo is public."""
    image = Image.open(raw).convert("RGB")
    if width and image.width != width:
        image = image.resize((width, round(image.height * width / image.width)), Image.LANCZOS)
    image.quantize(colors=256, method=Image.MEDIANCUT, dither=Image.NONE).save(out, optimize=True)
    return os.path.getsize(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scratch", required=True)
    parser.add_argument("--only", default="")
    parser.add_argument("--brave", default=os.environ.get("QSID_BROWSER", ""))
    args = parser.parse_args()
    browser = args.brave
    if not browser:
        for folder in (os.environ.get("ProgramFiles", ""), os.environ.get("ProgramFiles(x86)", ""), os.environ.get("LOCALAPPDATA", "")):
            candidate = os.path.join(folder, "BraveSoftware", "Brave-Browser", "Application", "brave.exe")
            if folder and os.path.isfile(candidate):
                browser = candidate
                break
    if not browser or "edge" in browser.lower():
        raise SystemExit("Brave was not found. Give it with --brave. Edge is never used here")
    scratch = os.path.abspath(args.scratch)
    os.makedirs(scratch, exist_ok=True)
    wanted = [p for p in PROOFS if not args.only or p in args.only.split(",")]
    shots, total = {}, 0
    for proof in wanted:
        html = os.path.join(scratch, "proof-%s.html" % proof)
        with open(html, "w", encoding="utf-8") as f:
            f.write(page(proof))
        shots[proof] = {}
        for size, width, height, coarse in SIZES:
            raw = os.path.join(scratch, "proof-%s-%s.png" % (proof, size))
            shoot(browser, html, raw, width, height, coarse, scratch)
            out = os.path.join(HERE, "proof-%s-%d.png" % (proof, width))
            n = shrink(raw, out)
            total += n
            shots[proof][size] = raw
            print("%s %6.0f KB" % (os.path.basename(out), n / 1024))
    if len(wanted) == len(PROOFS):
        html = os.path.join(scratch, "sheet.html")
        with open(html, "w", encoding="utf-8") as f:
            f.write(sheet_page(shots))
        raw = os.path.join(scratch, "sheet.png")
        shoot(browser, html, raw, 2400, 770, False, scratch)
        n = shrink(raw, os.path.join(HERE, "proofs-sheet.png"), 1800)
        total += n
        print("proofs-sheet.png %6.0f KB" % (n / 1024))
    print("all %.0f KB" % (total / 1024))


if __name__ == "__main__":
    sys.exit(main())
