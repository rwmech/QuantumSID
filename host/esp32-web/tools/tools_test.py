# tools_test.py
# Description: PC tests of the Python tools of the pages: the build id, the skins check, the stamps
#              of the manuals, and that the numbers of the band's settings and skins agree between
#              code and docs
# Status: complete
# Required: Python 3.7 or later, standard library only. tests/run.py runs it first
#
#   python tools/tools_test.py            the repo this file is in
#   python tools/tools_test.py --root R   the files of another copy, such as an old commit
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import importlib.util
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
failed = []


def test(fn):
    try:
        fn()
        print("ok   " + fn.__name__)
    except Exception as e:  # a tool that crashes fails too
        failed.append(fn.__name__)
        print("FAIL %s: %s" % (fn.__name__, e))
    return fn


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def read(*parts):
    with open(os.path.join(ROOT, *parts), encoding="utf-8") as f:
        return f.read()


def setting_numbers():
    """SettingNumber of common/band_protocol.h as {name: number}"""
    body = re.search(r"enum SettingNumber[^{]*\{(.*?)\};", read("common", "band_protocol.h"), re.S).group(1)
    return {m.group(1): int(m.group(2)) for m in re.finditer(r"\b(SET_\w+)\s*=\s*(\d+)", body)}


def tests():
    @test
    def setting_numbers_are_unique():
        numbers = setting_numbers()
        seen = {}
        for name, n in numbers.items():
            assert n not in seen, "%s and %s are both %d" % (seen[n], name, n)
            seen[n] = name

    @test
    def the_skin_has_its_number_in_code_and_docs():
        numbers = setting_numbers()
        assert "SET_SKIN" in numbers, "common/band_protocol.h has no SET_SKIN"
        n = numbers["SET_SKIN"]
        doc = read("docs", "band-protocol.md")
        rows = dict(re.findall(r"^\| (\d+) \| ([^|]*)\|", doc, re.M))
        assert "skin" in rows.get(str(n), "").lower(), "the table of settings in docs/band-protocol.md does not give %d to the skin" % n
        assert not [k for k, v in rows.items() if "skin" in v.lower() and k != str(n)], "another number is the skin in the table"
        part = doc[doc.index("## Skin"):]
        assert "number %d" % n in part and "2 bytes number %d" % n in part, "the part Skin of docs/band-protocol.md names another number"

    @test
    def skins_have_the_numbers_of_the_docs():
        listed = re.findall(r"\[(\d+), '([\w-]+)', '([^']+)'", read("host", "esp32-web", "web", "skin.js"))
        doc = read("docs", "band-protocol.md")
        part = doc[doc.index("## Skin"):]
        table = {}
        for row in re.findall(r"^\|(.*)\|$", part, re.M):
            cells = [c.strip() for c in row.split("|")]
            for i in range(0, len(cells) - 1, 2):
                if cells[i].isdigit():
                    table[int(cells[i])] = cells[i + 1]
        for number, _, name in listed:
            assert table.get(int(number)) == name, "skin %s is %s in skin.js and %s in the docs" % (number, name, table.get(int(number)))

    @test
    def build_id_takes_no_lock_of_the_index():
        build_id = load("build_id", os.path.join(ROOT, "host", "esp32-web", "tools", "build_id.py"))
        calls = []

        class Done:
            returncode = 0
            stdout = "1234567\n"

        real = build_id.subprocess.run
        build_id.subprocess.run = lambda command, **kw: calls.append(command) or Done()
        try:
            build_id.describe(ROOT)
        finally:
            build_id.subprocess.run = real
        assert calls, "build_id asked git nothing"
        for command in calls:
            assert command[:2] == ["git", "--no-optional-locks"], "git is run without --no-optional-locks: %s" % command

    @test
    def the_manuals_take_brave_and_nothing_else():
        cdp = load("cdp", os.path.join(ROOT, "docs", "manuals", "tools", "cdp.py"))
        old = os.environ.get("QSID_BROWSER")
        try:
            os.environ["QSID_BROWSER"] = os.path.join(ROOT, "chrome.exe")
            assert cdp.find_browser() is None, "another browser than Brave is taken: %s" % cdp.find_browser()
        finally:
            if old is None:
                os.environ.pop("QSID_BROWSER", None)
            else:
                os.environ["QSID_BROWSER"] = old
        assert not re.search(r"chrome\.exe|chromium|google-chrome|msedge", read("docs", "manuals", "tools", "cdp.py"), re.I), "cdp.py still looks for another browser"

    @test
    def the_stamp_of_a_manual_holds_what_its_mock_runs_and_no_more():
        manual = load("manual", os.path.join(ROOT, "docs", "manuals", "tools", "manual.py"))
        changed = []
        real = open

        def changing(path, mode="r", *rest, **named):  # the one file in `changed` reads as edited
            f = real(path, mode, *rest, **named)
            if changed and os.path.normcase(os.path.abspath(path)) == os.path.normcase(os.path.join(ROOT, *changed[0].split("/"))):
                import io
                text = f.read()
                f.close()
                return io.BytesIO(text + b"\n// edited\n") if "b" in mode else io.StringIO(text + "\n// edited\n")
            return f

        manual.open = changing
        books = {n: manual.Manual(n) for n in ("sid", "band")}
        before = {n: manual.inputs_hash(b) for n, b in books.items()}

        def after(name, path):
            changed[:] = [path]
            try:
                return manual.inputs_hash(books[name])
            finally:
                changed.clear()

        runs = {"sid": ["host/esp32-web/tools/mock_server.py", "common/qsid_presets.cpp", "common/qsid_instrument.cpp",
                        "host/esp32-web/main/portal.cpp"],
                "band": ["host/esp32-web/main_board/loops/run.py", "host/esp32-web/main_board/loops/loop_json.cpp",
                         "common/band_looper.cpp", "host/esp32-web/main_board/tools/mock_main.py", "host/esp32-web/tools/web_parts.py"]}
        for name, paths in runs.items():
            for path in paths:
                assert after(name, path) != before[name], "the %s manual is not stale after a change to %s" % (name, path)
        for path in ("check_skins.py", "build_id.py", "build_web.py", "check_config.py", "tools_test.py"):
            for name in books:
                assert after(name, "host/esp32-web/tools/" + path) == before[name], "a change to %s makes the %s manual stale" % (path, name)
        # A file that git does not track, left lying beside the mock
        stray = os.path.join(ROOT, "host", "esp32-web", "tools", "zz_left_lying_here.py")
        with real(stray, "w") as f:
            f.write("# not in git\n")
        try:
            for name, book in books.items():
                assert manual.inputs_hash(book) == before[name], "a file git does not track makes the %s manual stale" % name
        finally:
            os.remove(stray)

    @test
    def check_skins_takes_the_worst_stop_and_the_skins_own_ground():
        check = load("check_skins", os.path.join(ROOT, "host", "esp32-web", "tools", "check_skins.py"))
        props = {"--ink": "#777777", "--drum": "linear-gradient(#000000, #ffffff 40%, #000000)", "--glass": "rgba(255, 255, 255, .5)"}
        # On black #777 has 4.69, on white 4.48: the white stop is the worst one
        low = check.worst(props, "--ink", "var(--drum)", (0, 0, 0, 1))
        assert abs(low[0] - 4.48) < 0.01, "the gradient was not taken at its worst stop: %.2f" % low[0]
        # Half white over a white ground is white, over black it is grey
        on_white = check.worst(props, "--ink", "var(--glass)", (255, 255, 255, 1))[0]
        on_black = check.worst(props, "--ink", "var(--glass)", (0, 0, 0, 1))[0]
        assert abs(on_white - 4.48) < 0.01 and on_black < 2, "transparency is not laid over the ground: %.2f, %.2f" % (on_white, on_black)
        # A thin line in a background is not a ground for text
        lines = "linear-gradient(#777777, #777777) 0 0 / 14px 1px no-repeat #000000"
        assert abs(check.worst(props, "--ink", lines, (0, 0, 0, 1))[0] - 4.69) < 0.01, "a line of 1 px was taken for a ground"

    @test
    def check_skins_reads_the_pairs_of_the_rules():
        check = load("check_skins", os.path.join(ROOT, "host", "esp32-web", "tools", "check_skins.py"))
        found = {(fg, bg) for fg, bg, _, _, _ in check.rule_pairs(check.rules(ROOT), "default")}
        for pair in [("var(--head)", "var(--drum)"), ("var(--text)", "var(--cap-top)"), ("var(--on-voice)", "var(--c)"),
                     ("var(--trace)", "var(--label-back)"), ("var(--ivory-text)", "var(--sheen) var(--ivory)")]:
            assert pair in found, "%s on %s is not read from the rules" % pair

    @test
    def every_skin_is_readable():
        check = load("check_skins", os.path.join(ROOT, "host", "esp32-web", "tools", "check_skins.py"))
        problems = check.check(os.path.join(ROOT, "host", "esp32-web", "web"), say=lambda line: None, root=ROOT)
        assert not problems, "\n  " + "\n  ".join(problems)


if __name__ == "__main__":
    if "--root" in sys.argv:
        ROOT = os.path.abspath(sys.argv[sys.argv.index("--root") + 1])
    tests()
    print("%d failed" % len(failed) if failed else "all passed")
    sys.exit(1 if failed else 0)
