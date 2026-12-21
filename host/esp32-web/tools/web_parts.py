# web_parts.py
# Description: puts together the files of a web page: web/ for the SID unit, web_main/ for the main board
# Status: complete
# Required: Python 3 standard library
#
# The page of the main board has its own index.html, main.js, main.css and help.js. The rest it
# takes from web/, so that nothing is kept twice:
#   app.css, skins.css and skin.js   as they are
#   guide.js, guide.css  the engine of the guided tours, as they are. The tours themselves are the
#                     board's own: web_main/tours.js, made from docs/manuals/band.md
#   base.js           the lines of app.js between "// shared: on" and "// shared: off"
#   in index.html     "<!-- use: NAME -->" stands for what web/index.html has between
#                     "<!-- shared: NAME -->" and "<!-- /shared -->"
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import re

BASE_HEAD = """/*
 * base.js
 * Description: the parts of web/app.js that both pages use, cut out by tools/web_parts.py
 * Status: generated, do not edit
 * Required: index.html and main.js of the main board
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
'use strict';

"""


def read(folder, name):
    with open(os.path.join(folder, name), "rb") as f:
        return f.read().replace(b"\r\n", b"\n").decode("utf-8")


def shared_script(text):
    parts, inside, part = [], False, []
    for number, line in enumerate(text.split("\n"), 1):
        if line in ("// shared: on", "// shared: off"):
            on = line.endswith("on")
            if on == inside:
                raise ValueError("app.js line %d: %s does not match the one before it" % (number, line))
            if not on:
                parts.append("\n".join(part))
                part = []
            inside = on
        elif inside:
            part.append(line)
    if inside or not parts:
        raise ValueError("app.js: no shared part, or one without an end")
    return BASE_HEAD + "\n\n".join(parts) + "\n"


def shared_html(own, other):
    def take(match):
        found = re.findall(r"<!-- shared: %s -->\n(.*?)<!-- /shared -->\n" % match.group(1), other, re.S)
        if len(found) != 1:
            raise ValueError("web/index.html has %d parts with the name %s" % (len(found), match.group(1)))
        return found[0]

    return re.sub(r"<!-- use: (\w+) -->\n", take, own)


def page(project, main_board):
    """Name and text of every file of the page."""
    web = os.path.join(project, "web")
    if not main_board:
        return {name: read(web, name) for name in sorted(os.listdir(web))}
    own = os.path.join(project, "web_main")
    files = {name: read(own, name) for name in sorted(os.listdir(own))}
    files["index.html"] = shared_html(files["index.html"], read(web, "index.html"))
    for name in ("app.css", "skins.css", "skin.js", "guide.js", "guide.css"):
        files[name] = read(web, name)
    files["base.js"] = shared_script(read(web, "app.js"))
    return files
