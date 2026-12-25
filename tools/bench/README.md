# Bench test page

Checks on the real boards that need a person: the page walks the owner through one check at a time, measures what the boards' API can tell, asks what only a person can tell (did you hear it, did the light change) and writes every answer and value to a file. The main session reads that file afterwards. This is bench tooling, never part of a firmware image.

Files:
- collector.py: serves the page on this PC at http://127.0.0.1:8765, passes its requests on to the boards and appends each result to a file, one JSON object per line. Standard library only, Python 3.7 or later.
- runner.html, runner.js, runner.css: the page.
- sheet.json: the checks of 2026-12-21. A new round of checks is a new sheet, `--sheet` picks it.
- morning.json: the checks of the morning of 2026-12-22, after the main board and the SID's ESP32 get the looper of lane/looper2 and the tune list of lane/tunes, and since 2026-12-23 for the Arranger, the bars of a loop and a pad mapped to Record: about an hour, then 15 minutes of optional ones. `python tools/bench/collector.py --sheet tools/bench/morning.json`. A sheet with another name starts a new run in the page; what the old one recorded stays in the results file.
- page_heap.py: how low the internal memory of the main board falls while its page loads, with a headless Brave and a restart before each run, and how soon killed pages are gone. It restarts the main board only: it compares the address of the board on the port with the one that answers, and refuses while the band is played (`--anyway` does it all the same). Its head has the commands. Results go to `.claude/scratch/page_heap/results.jsonl`, `--table` shows them side by side. `python tools/bench/page_heap_test.py` tests what it refuses, without a board.

## Running it

- On the bench PC, joined to the main board's network: `python tools/bench/collector.py`
- Open http://127.0.0.1:8765 in the browser, press Small window to keep it beside the boards' pages, and follow it.
- Results go to `.claude/scratch/benchtest/results.jsonl` in the checkout, or `--out`. The page also keeps them until the collector has them, and Download gives the whole run as a file.
- `--main` and `--sid` set the boards' addresses, 192.168.4.1 and 192.168.4.2 by default. The page follows the SID to the address the main board reports for it.

## Why the page is not pasted into a board's page

The boards send `Content-Security-Policy: connect-src 'self' ws:`, so a script on their page cannot send results to this PC, and their API sends no CORS headers, so a page from elsewhere cannot read it. The collector serves the page and asks the boards for it, so both are one origin.

What the page can do through the collector, and nothing else:
- GET any `/api/...` of a board at 192.168.4.1 to .254, port 80, or of an address given with `--allow` (for the mock servers). The path is decoded once and then refused if a "%" is left, if a part of it is "." or "..", or if it holds anything but letters, digits and `._~/-`. Without that, `/api/%2e%2e/index.html` reached a page outside the API.
- POST `/api/player` with `{"do":"demo"}` or `{"do":"stop"}`: the only change a check makes by itself. A key given twice is refused, since Python keeps the last one and the board's cJSON the first, and what goes to the board is the checked object written anew, never the body as sent. Everything else that changes a board is pressed by the owner on the board's own page, and the check says so before it starts.
- Every request but the page's files needs the header `X-Bench: 1`, which another web site cannot send without asking first, and that is refused. Requests under another Host than 127.0.0.1 or localhost are refused, against DNS rebinding. Only 127.0.0.1 is listened on.

## The sheet

```
{ "name": "bench-2026-12-21", "checks": [ check, ... ] }
```

A check: `id`, `title`, `tests` (the commits it tests, in words), `why`, and optionally `changes` (what it changes, shown before it starts), `restarts` (which board it restarts), `optional`, `minutes` (about how long it takes, shown under the title), then `steps`. Checks that restart a board go last, only optional ones after them.

A step has any of:
- `say`: what to do, in plain words.
- `do`: a measurement, started by the owner with Start (or `label`).
- `ask`: a question. `answer` is `yesno` (the default), `choice` with `options`, `text` or `number`.

Every step also has Skip step, Back, a note, and Skip the rest of this check. Text in `say`, `ask` and `equals` can hold `{name}`, filled from what was remembered.

Paths name a board, a source and a place in its JSON: `sid.state:player.ms`, `main.stats:board.slowestKey`, `main.state:band.units[kind=sid].is`, `sid.midi:maps.length`. Sources: `state`, `stats`, `midi`, `sound` (the `/api/...` of the same name). A path of only `main` or `sid` is whether that board answers.

Measurements (`do.run`):
- `snapshot`: `take` a list of sources and record them. `remember` names values for later: `{"tunes": "sid.state:library.count"}`.
- `watch`: asks every `every` ms and records each change of the `fields`, with the time since Start, and samples of the `series`. It ends after `seconds`, when `until` is met, at `max` seconds or when the owner presses Done. `until` is `{"path": p, "is" | "not" | "in": v}`, `{"path": p, "rises": true}`, `{"path": p, "gone": true}`, `{"board": "main", "answers": false}` or `{"all": [...]}`. `summary` gives `avg`, `max`, `min`, `first`, `last`, `delta`, `count` or `rate` for each series. `rate` is how fast a position in ms runs against this PC's clock, 1.0 being right. `ratio` divides one of its results by one of an earlier check, such as `{"cpu.avg": "demo.cpu.avg"}`. `start` and `end` can hold one `post`, `snap` takes sources before and after.
- `expect`: `items` of `{label, path, equals}`, to see that something is as it was before the check.
- `resolve`: asks this PC for a `.local` `name`.
- `wait`: `seconds` with a countdown.
- `post`: one of the allowed POSTs.
- `song`: reads `/api/song.mid` of the main board and checks the file's chunks.

## A result

One JSON object per line: `run`, `sheet`, `check`, `tests`, `step`, `kind` (`check-begun`, `measure`, `answer`, `note`, `step-skipped`, `check-skipped`, `check-done`), `t` (UTC) and `at` (ms), `boards` (whether each answered, its version and uptime at that moment), and then `question` and `answer`, or `tool` and `values`. `saved` is when the collector wrote it.

Network names, addresses outside 192.168.4.x, MAC addresses (as board-A, board-B) and the four characters in the boards' names are taken out before anything is recorded, so that results can be quoted in this public repo. A typed note is kept as typed.

How: MAC addresses and name suffixes (`quantumsid-12ab.local`, `QuantumSID-12AB`) are taken out of every string and every key, also where they stand next to `_`, letters or digits (`mac_AA:BB:CC:DD:EE:FF`, `SID2-12ab`). A MAC written without colons is a run of 12 hex digits. One that stands next to more hex digits (`dev1AABBCCDDEEFF`) cannot be told apart from them, so every run of 12 to 31 hex digits goes as a whole, and a run of 32 or more, such as a commit hash, stays. The keys of objects are redacted as strings are, so a list by MAC keeps none either. A value under `network`, `networks`, `ssid`, `password` or `psk` goes as a whole, lists and objects too, so a scan of `/api/wifi` keeps no neighbour's network. What a snapshot remembers is redacted by the path it came from, not by the name it is remembered as. A name such as "Dec-2026" in a tune or device would lose its last four characters too.

## Trying it without boards

Start the two mock servers and point the collector at them:

```
python host/esp32-web/tools/mock_server.py --port 18080
python host/esp32-web/main_board/tools/mock_main.py --port 18081
python tools/bench/collector.py --port 18765 --main 127.0.0.1:18081 --sid 127.0.0.1:18080 --allow 127.0.0.1:18080 --allow 127.0.0.1:18081 --out selftest.jsonl
```

http://127.0.0.1:18765/?selftest&speed=40 then answers every question by itself, runs every timing 40 times faster, and ends with a line of kind `selftest-done` that counts the results and lists errors of the page. It starts a fresh run of its own and leaves the owner's run in the browser alone.

http://127.0.0.1:18765/?unittest, with the SID's mock as `--sid`, checks the redaction (also of a snapshot of the mock's `/api/state` and `/api/wifi`) that every check that plays the demo says that a playing tune stops, and that the collector refuses a `do` that is no string and a board, path or `.local` name that ends in a newline. It also checks the sheet the collector serves: every `do` is one the page knows, answers and their options can be asked, every path names main or sid (and a source where one is needed), summaries are of series, posts are ones the collector lets through, every `{name}` was remembered by an earlier step, ids are given once, and no check that is not optional comes after one that restarts a board. It also refuses a `remember` under sidName or sidHost, which the page writes anew on every poll, and a check or step that is no object. A made-up sheet with one fault of each kind must be caught first. It ends with a line of kind `unittest-done` whose `failed` lists what did not hold, empty when all did, and the name of the sheet. Run it once with each sheet, `--sheet` on the collector.

`python tools/bench/collector_test.py` starts a collector of its own and sends it, over a plain socket, what a browser never sends: a body nested about 990 deep, as a result and to a board, and a raw control character in the query. Each gets 400. Before 2026-12-22 Python raised RecursionError or InvalidURL there and the connection was dropped.
