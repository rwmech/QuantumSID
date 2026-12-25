# tools_test.py
# Description: PC tests of the Python tools of the pages: the build id, the skins check, the stamps
#              of the manuals, the pages of the main board's image, the check of the replaced functions, the
#              tool for a trace of a crash, and that the numbers of the band's
#              settings and skins agree between code and docs
# Status: complete
# Required: Python 3.7 or later, standard library only. tests/run.py runs it first
#
#   python tools/tools_test.py            the repo this file is in
#   python tools/tools_test.py --root R   the files of another copy, such as an old commit
#
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import importlib.util
import json
import os
import re
import struct
import subprocess
import sys
import tempfile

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


def small_elf(symbols):
    """A 32 bit little endian ELF file with nothing but these symbols, {name: value}"""
    names, table = b"\0", b"\0" * 16
    for name, value in symbols.items():
        table += struct.pack("<IIIBBH", len(names), value, 0, 0x10, 0, 1)
        names += name.encode() + b"\0"
    head = 52
    sections = [(0,) * 10, (0, 2, 0, 0, head, len(table), 2, 1, 4, 16), (0, 3, 0, 0, head + len(table), len(names), 0, 0, 1, 0)]
    return (b"\x7fELF\1\1\1" + b"\0" * 9 + struct.pack("<HHIIIIIHHHHHH", 2, 94, 1, 0, 0, head + len(table) + len(names), 0, head, 0, 0, 40, 3, 0) +
            table + names + b"".join(struct.pack("<10I", *s) for s in sections))


def one_message(command, wrong, what):
    """Runs a Python tool, which has to say what is wrong in one line and end with 1, or end with 0"""
    done = subprocess.run([sys.executable] + command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    text = done.stdout.decode("utf-8", "replace").replace("\r\n", "\n")
    assert "Traceback" not in text, "%s ends in a traceback: %s" % (what, text.strip().splitlines()[-1])
    assert done.returncode == int(wrong), "%s ends with %d: %s" % (what, done.returncode, text)
    assert not wrong or len(text.strip().splitlines()) == 1, "%s gives more than one line: %s" % (what, text)
    return text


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
    def a_borrowed_logo_takes_only_the_page_of_its_manual():
        manual = load("manual", os.path.join(ROOT, "docs", "manuals", "tools", "manual.py"))
        changed = []
        real = open

        def changing(path, mode="r", *rest, **named):  # the one file in `changed` reads as edited
            f = real(path, mode, *rest, **named)
            if changed and "b" not in mode and os.path.normcase(os.path.abspath(path)) == os.path.normcase(os.path.join(ROOT, *changed[0].split("/"))):
                import io
                text = f.read()
                f.close()
                return io.StringIO(text + "\n<!-- edited -->\n")
            return f

        manual.open = changing
        sid = manual.Manual("sid")
        assert sid.meta.get("logo-of") == "band", "the SID manual no longer borrows the band's logo"
        before = manual.inputs_hash(sid)
        for path in ("host/esp32-web/main_board/loops/run.py", "common/band_looper.cpp", "host/esp32-web/main_board/tools/mock_main.py"):
            changed[:] = [path]
            assert manual.inputs_hash(sid) == before, "a change to %s, which only the band's mock runs, makes the SID manual stale" % path
        changed.clear()
        parts = sys.modules["web_parts"]  # it puts the pages together, and manual.py has loaded it by now
        real_page = parts.page

        def edited(web, main_board, *rest, **named):  # the page of the band, which the logo is cut from
            files = real_page(web, main_board, *rest, **named)
            if main_board:
                files = dict(files, **{"index.html": files["index.html"] + "\n<!-- edited -->\n"})
            return files

        parts.page = edited
        try:
            assert manual.inputs_hash(sid) != before, "a change to the band's page does not make the SID manual stale"
        finally:
            parts.page = real_page

    @test
    def check_reports_a_run_py_that_does_not_load():
        manual = load("manual", os.path.join(ROOT, "docs", "manuals", "tools", "manual.py"))
        scratch = os.path.join(ROOT, ".claude", "scratch", "tools_test")  # git ignores it
        os.makedirs(scratch, exist_ok=True)
        broken = os.path.join(scratch, "broken_run.py")
        with open(broken, "w") as f:
            f.write("def build_host(:\n")
        import contextlib
        import importlib.util
        import io
        real = importlib.util.spec_from_file_location

        def elsewhere(name, path, *rest, **named):  # run.py of the looper, with a syntax error
            return real(name, broken if name == "loops_run_of_manual" else path, *rest, **named)

        said = io.StringIO()
        importlib.util.spec_from_file_location = elsewhere
        try:
            with contextlib.redirect_stdout(said):
                passed = manual.check(["band"])
        finally:
            importlib.util.spec_from_file_location = real
            os.remove(broken)
        lines = said.getvalue().splitlines()
        assert not passed, "check passed with a run.py that does not load"
        assert any(line.startswith("FAIL") and "run.py does not load" in line for line in lines), "no FAIL line names run.py: %s" % lines

    @test
    def the_manuals_want_git():
        manual = load("manual", os.path.join(ROOT, "docs", "manuals", "tools", "manual.py"))

        def no_git(*a, **named):
            raise OSError("git is not there")

        manual.subprocess.run, real = no_git, manual.subprocess.run
        try:
            manual.tracked(os.path.join(ROOT, "docs", "manuals", "tools", "manual.py"))
            raise AssertionError("without git, the files of the stamps are taken from the folder")
        except SystemExit as e:
            assert "git" in str(e), "the refusal does not say why: %s" % e
        finally:
            manual.subprocess.run = real

    @test
    def frozen_mocks_tell_the_same_twice():
        """The screenshots of the manuals are taken against the mocks with --frozen: what they tell
        then has to be the same a second later, or a build with no change makes a new PDF."""
        import json
        import socket
        import time
        import urllib.request
        for script, path in (("tools/mock_server.py", "/api/state"), ("main_board/tools/mock_main.py", "/api/state")):
            with socket.socket() as s:
                s.bind(("127.0.0.1", 0))
                port = s.getsockname()[1]
            mock = subprocess.Popen([sys.executable, os.path.join(ROOT, "host", "esp32-web", *script.split("/")), "--port", str(port), "--frozen"],
                                    stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            try:
                base = "http://127.0.0.1:%d" % port
                for _ in range(100):
                    try:
                        urllib.request.urlopen(base + path, timeout=1).read()
                        break
                    except OSError:
                        assert mock.poll() is None, "%s --frozen did not start" % script
                        time.sleep(0.1)
                if "main_board" in script:  # the clock runs, as in the pictures of the looper
                    urllib.request.urlopen(urllib.request.Request(base + "/api/clock", data=b'{"do": "run"}', headers={"X-QuantumSID": "1"}), timeout=2).read()
                urllib.request.urlopen(base + "/api/stats", timeout=2).read()  # the first one only makes the SID ask its module
                told = []
                for _ in range(2):
                    told.append([json.loads(urllib.request.urlopen(base + p, timeout=2).read()) for p in (path, "/api/stats", "/api/stats", "/api/stats")])
                    time.sleep(1.1)
                assert told[0] == told[1], "%s --frozen tells something else a second later" % script
            finally:
                mock.terminate()
                mock.wait(10)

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

    @test
    def the_colours_of_the_scenes_are_looked_at():
        check = load("check_skins", os.path.join(ROOT, "host", "esp32-web", "tools", "check_skins.py"))
        web, real = os.path.join(ROOT, "host", "esp32-web", "web"), check.skins

        def told(change):
            table = real(web)
            table["light"][0].update(change)
            check.skins = lambda _: table
            return "\n".join(check.check(web, say=lambda line: None, root=ROOT))
        same = told({"--s5": real(web)["light"][0]["--s2"]})
        assert "light: two scenes are only 0 apart" in same, "two scenes of one colour are not seen: " + same
        pale = told({"--on-scene": real(web)["light"][0]["--s3"]})
        assert "--on-scene" in pale and "--s3" in pale, "a name nobody can read on its scene is not seen: " + pale

    @test
    def no_two_scripts_of_a_page_have_a_function_of_the_same_name():
        # All scripts of a page share one space, and the later function takes the place of the first
        # without a word. One named like that in loops.js would have silenced "Lost the connection"
        parts = load("web_parts", os.path.join(ROOT, "host", "esp32-web", "tools", "web_parts.py"))

        def twice(files):
            seen, found = {}, []
            for name in sorted(n for n in files if n.endswith(".js")):
                for what in set(re.findall(r"^(?:async )?(?:function\*?|const|let|var|class) (\w+)", files[name], re.M)):
                    if what in seen:
                        found.append("%s in %s and %s" % (what, seen[what], name))
                    seen[what] = name
            return found
        assert twice({"a.js": "function same() {\n}\n", "b.js": "  const same = 1;\nasync function same() {\n}\n"}) == ["same in a.js and b.js"], "it finds none"
        for main_board in (False, True):
            found = twice(parts.page(os.path.join(ROOT, "host", "esp32-web"), main_board))
            assert not found, ", ".join(found)

    @test
    def colour_blind_eyes_are_simulated():
        check = load("check_skins", os.path.join(ROOT, "host", "esp32-web", "tools", "check_skins.py"))
        for kind in check.EYES:
            for grey in (0, 40, 128, 255):  # greys look the same to all
                assert max(abs(v - grey) for v in check.seen((grey, grey, grey, 1.0), kind)[:3]) < 0.6, "%s sees the grey %d as another colour" % (kind, grey)
        red, light = (255, 0, 0, 1.0), check.luminance
        assert light(check.seen(red, "protan")) < 0.6 * light(red) < light(check.seen(red, "deutan")), "red is not dark for protan eyes only"

        def far(a, b, kind):
            return sum((p - q) ** 2 for p, q in zip(check.lab(check.seen(a, kind)), check.lab(check.seen(b, kind)))) ** 0.5
        olive, brick = (110, 130, 0, 1.0), (190, 95, 0, 1.0)  # near for red-green blind eyes, far for all others
        for kind in ("protan", "deutan"):
            assert far(olive, brick, kind) < 0.5 * far(olive, brick, None), "%s tells green from red" % kind
        assert far(olive, brick, "tritan") > 0.8 * far(olive, brick, None), "tritan does not tell green from red"

    @test
    def the_skins_for_colour_blind_eyes_are_looked_at():
        check = load("check_skins", os.path.join(ROOT, "host", "esp32-web", "tools", "check_skins.py"))
        web, real = os.path.join(ROOT, "host", "esp32-web", "web"), check.skins
        listed = re.findall(r"\[(\d+), '([\w-]+)',", read("host", "esp32-web", "web", "skin.js"))
        assert [i for _, i in listed][-4:] == ["protan", "deutan", "tritan", "nocolor"] and set(check.EYES) <= set(real(web)), "a skin for colour blind eyes is missing"

        def told(skin, change):
            table = {skin: real(web)[skin]}
            table[skin][0].update(change)
            check.skins = lambda _: table
            return "\n".join(check.check(web, say=lambda line: None, root=ROOT))
        for skin in check.EYES:
            assert not told(skin, {}), "%s: %s" % (skin, told(skin, {}))
        # Colours that full colour vision tells apart well, and these eyes do not
        for skin, change, said in [
                ("protan", {"--v2": "#ff9a4a", "--v3": "#a8c400"}, "protan: voices, "),
                ("deutan", {"--v2": "#ffa060", "--v3": "#b0d030"}, "deutan: voices, "),
                ("tritan", {"--v1": "#40c8ff", "--v3": "#30d890"}, "tritan: voices, "),
                ("nocolor", {"--v2": "#a6a6a2"}, "nocolor: voices, "),
                ("protan", {"--s7": "#d37e53"}, "protan: scenes, "),
                ("nocolor", {"--s8": "#acacac"}, "nocolor: scenes, "),
                ("deutan", {"--s2": "#c8ecc0", "--s3": "#fbd9a0"}, "deutan: the first five scenes, "),
                ("protan", {"--rec": "#6f9cff"}, "protan: play, record and a key at rest, "),
                ("tritan", {"--accent": "#a8b4b2"}, "tritan: lit and quiet, "),
                ("deutan", {"--bad": "#ffb3a0"}, "deutan: a word and an error, "),
                ("nocolor", {"--value": "#f0f0ec"}, "nocolor: a value and an error, "),
                ("deutan", {"--key": "#c89a20"}, "deutan: a key pressed and not, "),
                ("protan", {"--row-playing": "#1c2a3a"}, "protan: the row that plays, "),
                ("nocolor", {"--row-playing": "#242423"}, "nocolor: the row that plays, "),
                ("nocolor", {"--v1": "#7c7c78"}, "var(--v1) on var(--row-playing)"),
                ("nocolor", {"--stripe-1": "#a2306c"}, "--stripe-1 is #a2306c, which is no grey")]:
            found = told(skin, change)
            assert said in found, "%s with %s is not seen: %s" % (skin, change, found or "nothing found")
        # A red that full colour vision reads on dark, and protan eyes do not
        red = {"--rec-text": "#ff6a5a"}
        assert "--rec-text" not in told("deutan", red) and "protan: var(--rec-text)" in told("protan", red), "red on dark is not seen as protan eyes see it"

    @test
    def the_pages_of_an_image_are_counted_as_the_board_does():
        tool = load("psram_pages", os.path.join(ROOT, "host", "esp32-web", "tools", "psram_pages.py"))

        def pages(code_end, constants_end):
            return tool.pages(small_elf({"_instruction_reserved_start": 0x42000020, "_instruction_reserved_end": code_end,
                                         "_rodata_reserved_start": 0x3c0e0020, "_rodata_reserved_end": constants_end}))

        # Both start 0x20 into their first page, and those bytes are copied too
        found = pages(0x420e0000, 0x3c130000)
        assert found == ((14, 0), (5, 0)), "up to the end of a page: %s" % (found,)
        found = pages(0x420e0001, 0x3c130020)
        assert found == ((15, 0xffff), (6, 0xffe0)), "just past the end of a page: %s" % (found,)
        found = pages(0x420d8832, 0x3c126bb4)  # the main board on 2026-12-22
        assert found == ((14, 0x77ce), (5, 0x944c)), "a real image: %s" % (found,)

    @test
    def an_image_that_can_still_wait_for_the_sensor_without_a_limit_is_stopped():
        tool = load("check_wraps", os.path.join(ROOT, "host", "esp32-web", "tools", "check_wraps.py"))
        good = {"temperature_sensor_power_acquire": 0x42001000, "__wrap_temp_sensor_get_raw_value": 0x42002000,
                "__wrap_temp_sensor_sync_tsens_idx": 0x42003000, "__wrap_esp_panic_handler": 0x40376000,
                "_iram_text_start": 0x40374404, "_iram_text_end": 0x4038d600}

        def told(drop=(), test_image=False, **change):
            found = dict({k: v for k, v in good.items() if k not in drop}, **change)
            return " ".join(tool.wrong(tool.symbols(small_elf(found)), test_image))

        assert told() == "", told()
        for name in tool.REPLACED:
            assert "still calls " + name in told(**{name: 0x42004000}), name + " of ESP-IDF is not seen"
            assert told(test_image=True, **{name: 0x42004000}) == "", "the image for the fault test needs it"
        assert "is missing" in told(drop=["__wrap_temp_sensor_get_raw_value"]), "a lost read of the sensor is not seen"
        assert told(drop=["__wrap_temp_sensor_sync_tsens_idx"]) == "", "an image without the driver, as the MIDI bridge, is refused"
        assert "no trace" in told(drop=["__wrap_esp_panic_handler"])
        assert "outside" in told(__wrap_esp_panic_handler=0x42005000), "a panic handler in flash is not seen"
        assert "_iram_text_end" in told(drop=["_iram_text_end"]), "an image that does not say where its internal memory is passes"
        assert "takes the internal memory" in told(_ZN5stage5startEv=0x42006000), "a main board without net_memory.cpp passes"
        assert told(_ZN5stage5startEv=0x42006000, __wrap_mem_malloc=0x42007000) == ""
        # The ESP32 has no such sensor, and its flash is mapped where the ESP32-S3 has internal memory
        esp32 = {"_iram_text_start": 0x40080404, "_iram_text_end": 0x4009a8d4}
        assert tool.wrong(dict(esp32, __wrap_esp_panic_handler=0x4008153c)) == [], "the image of an ESP32 is refused"
        for flash in (0x400d0020, 0x400ff560):
            assert "outside" in " ".join(tool.wrong(dict(esp32, __wrap_esp_panic_handler=flash))), "0x%08x in the flash of an ESP32 passes" % flash

    @test
    def a_broken_elf_file_stops_the_check_with_one_message():
        path = os.path.join(ROOT, "host", "esp32-web", "tools", "check_wraps.py")
        whole = small_elf({"__wrap_esp_panic_handler": 0x40376000, "_iram_text_start": 0x40374404, "_iram_text_end": 0x4038d600})
        with tempfile.TemporaryDirectory() as folder:
            elf = os.path.join(folder, "firmware.elf")
            for size in (0, 3, 20, 52, 90, len(whole) - 60, len(whole)):
                with open(elf, "wb") as f:
                    f.write(whole[:size])
                one_message([path, elf], size < len(whole), "%d bytes of an ELF file" % size)
            one_message([path, elf + ".none"], True, "no file")

    @test
    def a_trace_is_told_in_words():
        tool = load("crash", os.path.join(ROOT, "tools", "crash", "crash.py"))
        header = read("host", "esp32-web", "main", "crash_record.h")
        flags = {n: int(v) for n, v in re.findall(r"\b(kPseudo|kAbort|kCut) = (\d+)", header)}
        assert (flags["kPseudo"], flags["kAbort"], flags["kCut"]) == (tool.PSEUDO, tool.ABORT, tool.CUT), "the flags of crash_record.h are others"
        trace = {"build": "0f1e2d3", "elf": "0123456ab", "uptime": 43860, "cause": 6, "flags": 1, "core": 1,
                 "cores": [{"task": "IDLE0", "pc": 0x42001000, "calls": []}, {"task": "esp_timer", "pc": 0x42002000, "calls": [0x42002010]}]}

        def told(raw, **change):
            return "\n".join(tool.report({"board": dict({"restart": "hang", "reset": {"reason": 5, "raw": [raw, raw]}}, **change)}))

        text = told(3, trace=trace)
        for part in ("ran to its end", "after 12 h 11 min 0 s", "Core 1: the interrupt watchdog: core 1", "0x42002010"):
            assert part in text, "no '%s' in: %s" % (part, text)
        assert text.index("task esp_timer") < text.index("task IDLE0"), "the core that crashed is not the first"
        assert "after it had stored this" in told(7, trace=trace) and "before it had stored anything" in told(7)
        assert "not reached" in told(8) and "bootloader" in told(9) and "There is no trace" in told(1)
        here = os.path.abspath(__file__)
        try:
            tool.report({"board": {"reset": {"reason": 5, "raw": [3, 3]}, "trace": trace}}, here)
        except ValueError as e:
            assert "not the build that crashed" in str(e)
        else:
            raise AssertionError("an ELF file of another build is taken")
        early = told(3, trace=dict(trace, build="unknown", uptime=0))
        assert "app_main()" in early and "after 0 h" not in early, "a crash before the clock ran is given a time: " + early

    @test
    def a_trace_of_the_wrong_shape_gives_one_message():
        path = os.path.join(ROOT, "tools", "crash", "crash.py")
        core = {"task": "a", "pc": 0x42001000, "calls": [0x42002010]}
        trace = {"build": "0f1e2d3", "elf": "0123456ab", "uptime": 1, "cause": 6, "flags": 1, "core": 0, "cores": [core, core]}
        reset = {"reason": 4, "raw": [3, 3]}

        def with_trace(**change):
            return {"board": {"reset": reset, "trace": dict(trace, **change)}}

        def with_core(**change):
            return with_trace(cores=[core, dict(core, **change)])

        bad = [[], None, 7, "text", {"board": None}, {"board": []}, {"board": {"reset": None}}, {"board": {"reset": {"raw": [3]}}}, {"board": {"reset": {"raw": 3}}},
               {"board": {"reset": {"raw": ["3", 3]}}}, {"board": {"reset": reset, "sensor": []}}, {"board": {"reset": reset, "sensor": {"missed": "x", "longest": 1}}},
               {"board": {"reset": reset, "trace": []}}, {"board": {"reset": reset, "trace": {}}}, with_trace(cores=None), with_trace(cores=[]), with_trace(cores=[core, 1]),
               with_trace(uptime="1"), with_trace(uptime=1.5), with_trace(flags=None), with_trace(cause=[1]), with_trace(core=2), with_trace(build=5), with_trace(elf=None),
               with_core(pc="0x42001000"), with_core(pc=-1), with_core(calls=None), with_core(calls=["x"]), with_core(calls=[1 << 32]), with_core(task=7)]
        with tempfile.TemporaryDirectory() as folder:
            stats = os.path.join(folder, "stats.json")

            def said(content, wrong, what):
                with open(stats, "wb") as f:
                    f.write(content)
                return one_message([path, stats], wrong, what)

            for some in bad:
                said(json.dumps(some).encode(), True, json.dumps(some))
            for content in (b"", b"{", b"\xff\xfe", b"[" * 100000):
                said(content, True, "%d bytes that are no JSON" % len(content))
            one_message([path, stats + ".none"], True, "no file")
            # Whoever sends the answer could steer the terminal, or add lines of his own
            out = said(json.dumps(with_trace(build="\x1b[2Ja\nb\u202e", elf="\x07", cores=[dict(core, task="\x9b1m"), core])).encode(), False, "control characters")
            assert all(c == "\n" or " " <= c <= "~" for c in out), "control characters are printed: %r" % out
            assert "\\x1b[2Ja\\nb\\u202e" in out and "\\x9b1m" in out, "they are not shown: %r" % out
            out = said(json.dumps({"board": {"restart": "\x1b[2J", "reset": reset}}).encode(), False, "control characters without a trace")
            assert "\x1b" not in out and "\\x1b[2J" in out, "control characters are printed without a trace: %r" % out


if __name__ == "__main__":
    if "--root" in sys.argv:
        ROOT = os.path.abspath(sys.argv[sys.argv.index("--root") + 1])
    tests()
    print("%d failed" % len(failed) if failed else "all passed")
    sys.exit(1 if failed else 0)
