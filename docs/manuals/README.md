# Manuals and guided tours

One manual to print for each board, and a guided tour on its page, made from one source text. So the two say the same, and a test fails when they drift apart.

| Board | Source | Manual | Tours on the page |
|---|---|---|---|
| SID | [sid.md](sid.md) | [sid.pdf](sid.pdf) | `host/esp32-web/web/tours.js` |
| Band, the main board | [band.md](band.md) | [band.pdf](band.pdf) | `host/esp32-web/web_main/tours.js` |
| MIDI bridge | [bridge.md](bridge.md) | [bridge.pdf](bridge.pdf) | `host/midi-unit/main/guide_files.h` |
| Synth | [synth.md](synth.md) | [synth.pdf](synth.pdf) | `host/synth-unit/main/guide_files.h` |

Every new instrument gets one: a source here, an entry in `MANUALS` of `tools/manual.py`, and the hooks on its page.

## On the page

- Guide in the header lists every tour of the page, on a sheet that a finger can work.
- A signpost in a corner of each part of the page starts the tour of that part.
- On the first visit the page offers the tour once. No, thanks is remembered by the browser, and so is a yes.
- A step darkens the page around one control and says what it does. Next, Back and Close, or the arrow keys and Escape. The arrows only count where they move nothing else, so not in a field, a list or the filter picture.
- The dark lets every click through to the page, and the tour presses nothing that sounds. It never changes the screen while a key is held, because a change of screen lets go of the keys of the screen piano.
- A step whose control is not on the screen now, such as a part that only a split shows, is left out if the source marks it optional. A step can open the way to its control first: the panel, a tab, a folded part.

The code is `host/esp32-web/web/guide.js` and `guide.css`. The SID's page loads them from `web/`, the main board's through `tools/web_parts.py`. The colours come from the variables of `app.css`, so a skin changes the tour too. A page without `app.css` gets the default colours from `guide.css` itself.

The synth and the MIDI bridge keep their page as a string in the firmware. For them `manual.py tours` writes `guide_files.h`, with `guide.js`, `guide.css` and the tours gzipped, which the web server sends under `/guide.js`, `/guide.css` and `/tours.js`. Run it after every change of `guide.js` or `guide.css` too: the check compares what is in the header, unpacked, with the files.

Hooks on a page: `data-guide="name"` on a part that a tour is about, and `data-guide-key` on the element that gets the Guide key, where a page has no header with lamps.

## Writing a source

A source is Markdown that GitHub shows as it is. What the tools need is in HTML comments, which GitHub does not show.

- `##` is a chapter, usually one screen of the page. Its title groups the tours on the Guide sheet.
- `###` is a section. With `<!-- tour NAME area="SELECTOR" -->` on the line under it, it is a tour, and the first paragraph after that is its intro.
  - `area` is the part of the page that the tour is about. It gets the signpost.
  - `icon="SELECTOR"` puts the signpost after that element, `inside` puts it in it. Without, it sits in the top right corner of the area.
  - `go="#screen"` is the screen it is on, for the Guide sheet.
- `####` with `<!-- step NAME target="SELECTOR" -->` under it is a step. Its first paragraph is the text of the card on the page, word for word, 330 characters at most. Everything after that is only in print.
  - `show="SELECTOR|SELECTOR"` is clicked, one after the other, while the control is not in sight: a key that opens a panel, then a tab. A key with `aria-expanded="true"` and the summary of an open `details` are never clicked, so nothing is closed that was open.
  - `optional` leaves the step out where its control is not on the screen.
  - Never let `show` point at something that sounds, starts, stops or changes a setting. The page test checks that a tour sends nothing to the board.
- `<!-- shot NAME -->` is a screenshot, taken from the page against the mock server.
  - `go="#screen"` or `url="/?query#screen"`, `size=1440x900`, `do="click:SELECTOR; wait:300"`.
  - In a tour it is cut to the area and gets the number of each step on its control. `clip="SELECTOR"` cuts it to something else, `clip=none` keeps the whole window.
  - `areas` on a whole screen numbers the tours of the chapter instead, with a key under it.
  - `caption="..."`, `margin=14` or `margin="44,10"` across and down in CSS pixels, `mock="--empty"` for options of the mock, `touch` for a finger.
  - `dots=left` puts each number before its ring and not on its corner, for the rows of a table, where the corner covers the first letter. It needs a margin across of about 40.
  - `hide="SELECTOR, SELECTOR"` hides bars fixed to the window, such as the playback bar, where they would cover the part in the picture. The page itself is not changed.
  - `mm=120` sets the width on paper. Without it a picture is as wide as the text, but never higher than 190 mm, and a narrow part of the page is printed at about its size on a screen.
- `> Tip:`, `> Note:`, `> Careful:` and `> Not tried on a board:` are boxes beside the text.
- `<!-- index term="Term" -->` adds a line to the index of controls. Every step is in it by its title.
- `<!-- manual name=... logo=SELECTOR subtitle="..." date=... print="..." colophon="..." -->` sets the cover. The logo is cut from the page itself, with 2 px around the drawing, so a new logo comes with the next build. `logo-of=band` puts the band's logo, the patch matrix of 3 by 3, in front of the instrument's own icon. The band's manual has to be built first, or the build stops and says so.
- `date` is the date of the edition. It is also the date of the PDF's metadata, and noon of that day is the time the screenshots stand still at, so a rebuild of an unchanged source gives the same file.

Style as in the rest of the repo: no em dashes, no bold. Every claim is checked against the code or a measurement, and what has not been tried on a board says so in a box.

## Building

```
python docs/manuals/tools/manual.py tours            the tours.js of every page, quick
python docs/manuals/tools/manual.py build band       screenshots, HTML and the PDF; band before the others
python docs/manuals/tools/manual.py check            the PC check, see below
```

- `tours` has to run after every change of a source. The page loads the result.
- `build` starts the mock server of the page on a free port and a headless Brave with a profile under `docs/manuals/build/`, which git ignores. It takes every screenshot again, so a new skin or a new logo is one run. `--keep-shots` reuses them while only the text changes.
- Before it prints, `build` looks up the area and the target of every tour and step on the page, screen by screen, and stops with the names of those that are not there.
- After it prints, it writes `stamps.json`: a sha256 of the inputs, one of the screenshots and the logos, and one of the PDF. Commit it with the PDF. The inputs are the source, `manual.css`, the page files the tours point into, `manual.py`, `cdp.py`, and what the manual's mock runs and reads (`MOCK_INPUTS` in manual.py):
  - SID: `mock_server.py` and `mock_midi.py`, the tables of fields and factory sounds in `common/` that it reads, `main/portal.cpp` and `main/mapping.cpp`.
  - Band: `mock_loops.py`, `mock_main.py`, `web_parts.py`, `main_board/loops/run.py` and the looper code it compiles for the mock, with the headers of this repo that code includes. cJSON comes from ESP-IDF and is not in it.
  - Bridge and synth: `mock_small.py`.
  - A manual that borrows a logo (`logo-of=band`) takes in the page files of the band, which the logo is cut from, and not what the band's mock runs. A change to the looper makes only band.pdf stale.
  - Only files that git tracks, so a file left lying on one PC cannot make `check` fail. Without git or outside a checkout, `build` and `check` stop and say so. `tours` needs no git. The checks and build tools beside the mocks (`check_skins.py`, `build_id.py`, `build_web.py`, `check_config.py`, `psram_pages.py`, `tools_test.py`) are not in it: a change there changes no picture and makes no PDF stale.
- The PDF is printed by the browser itself. The page numbers in the contents and the index come from a first print: the tool reads on which page each heading landed, from the named destinations of the PDF, and prints again until the numbers stay.
- The screenshots stand still, so that a build without a change of content gives the same pictures and the same PDF, byte for byte:
  - `build` starts the mock with `--frozen`. Its clock stands still, an hour into the band's looper and 1:14 into the SID's tune, and its made-up figures (load, temperature, the velocities of the keyboard) come from a fixed seed. The SID's mock sends its riff of keys at once when the page connects, not one key every half second. The band's mock keeps the lamps of the instruments that play lit, as their notes do on the board.
  - In the browser `STILL` of `cdp.py` goes into every page before the page's own scripts: `performance.now()`, `Date` and the time of an animation frame stand still, and `Math.random()` gives the same numbers each time. While the callback of a `setTimeout` runs, the clock is moved on by its delay. Once, when the page has been open for half a second and has had 10 messages over its WebSocket, the still time moves on by 200 ms, see below. The time zone is UTC and the language en-US, whatever the PC has. The page files are not changed, and the page tests run the mocks as before.
  - Measured on 2026-12-21: band and sid built twice in a row gave the same sha256 for both PDFs and for every screenshot. A build of band takes 85 to 112 s, its mock compiles the looper first, sid 70 to 75 s, bridge and synth 16 to 18 s each. bridge.pdf and synth.pdf came out with the bytes they had before.
- It needs Python 3.7 or later and Brave. Without Brave it stops and says so: page work on this project is done in Brave only, so it takes no Chrome, Chromium or Edge in its place. `QSID_BROWSER` points at a Brave in another folder.

## Checks

- `manual.py check` fails when a `tours.js` was not made from its source, a source breaks a rule above, or a PDF lacks a step. Each step has an anchor in the PDF, so a step that is missing there is found by its name.
- It also fails when a PDF is stale: its stamp is missing, the PDF is not the one that was stamped, or one of its inputs changed since. Then build that manual again.
- A `main_board/loops/run.py` that does not load, such as one with a syntax error, is a FAIL line that says so, since the inputs of the band cannot be worked out without it.
- It does not open the page, so it does not look up the targets itself. That is enough: `build` looked them up against the very page files that the stamp holds, and the page test of the SID and the band checks every target on each change.
- The page test of each page (`?test` on the mock) fails when a step points at nothing on the page, a tour does not start from the sheet or its mark, a step that is not optional is not shown, the card leaves the screen, a tour sends anything to the board, or a held key or a running demo does not survive a tour.

## Sizes

Measured on 2026-12-21 with `pio run` from a clean worktree, flash of the image before the guide (edb2482) and with it (bd81161). RAM did not change in any image.

| Image | Before | With the guide | More |
|---|---|---|---|
| SID, esp32s3 | 1,284,624 B | 1,300,432 B | 15.4 KB |
| Main board | 1,182,312 B | 1,195,608 B | 13.0 KB |
| Synth, esp32 | 1,126,058 B | 1,135,682 B | 9.4 KB |
| Synth, esp32s3 | 1,188,066 B | 1,197,646 B | 9.4 KB |
| MIDI bridge | 1,008,764 B | 1,018,224 B | 9.2 KB |

The pages, gzipped as they go into the firmware: the SID's 77,982 B before and 93,639 B with the guide, the main board's 75,483 B and 88,624 B. Of that guide.js is 5,739 B, guide.css 2,364 B, the tours 7,489 B on the SID and 5,007 B on the main board. The small pages add 5,739 + 2,364 B and their tours, 841 B on the bridge and 972 B on the synth.

The PDFs: sid.pdf 4.8 MB with 39 pages, band.pdf 3.3 MB with 31, bridge.pdf 306 KB and synth.pdf 316 KB with 11 each. The screenshots make most of it. None goes onto a board for now: an image has about 0.8 MB of its 2 MB slot left, the stock ESP32 of the synth has 4 MB of flash in all, and on the SID and the main board a PDF would take space of the tunes and loops. Each page names the file of its manual in the project instead.

## Things learned the hard way

- An area with `display: contents`, such as the bar of the sound when the panel is folded, has no box. `checkVisibility()` says false for it and its rectangle is empty, so the guide measures its children.
- A key that opens and closes, such as the one of the panel, must not be pressed by a step when its control is only hidden by another tab: it would close the panel. Hence the rule about `aria-expanded`.
- The playback bar has no pixel to spare: a mark in it took the one pixel that the page test wants for the title. Its mark sits in its right margin.
- The clip of `Page.captureScreenshot` is in coordinates of the page, `getBoundingClientRect()` in those of the window. Once the page has scrolled, the two differ by the scroll position, and the picture shows the wrong part, or black where nothing was painted.
- Brave's PDF viewer paints pictures a few seconds after the text. A page looked at too early shows black frames with the numbers on them, which looks like a broken picture and is not one.
- The numbers on a picture are placed in millimetres on paper, not in pixels of the page: a narrow picture is printed larger than a wide one, and in pixels the numbers of two steps side by side overlapped.
- app.css fills every icon with the colour of its text. The small pages of the synth and the bridge have no app.css, so guide.css says it for its own icons, which were black on black before.
- The small pages set only `--top`, `--text`, `--quiet` and the accents for each skin. With fixed dark colours of its own for the card, the guide was dark text on a dark card in Light, Dune and Tendo. So the fallback block of `guide.css` makes its panel, edge and heading colours from those variables, and `check_skins.py` checks the card of the small pages in every skin.
- A loop of `requestAnimationFrame` that asks for the next frame from more than one place doubles with every tour. The guide keeps one, asks for a frame only when none is pending, and cancels it at the end. The page test counts the frames after ten tours.
- The band's header is full. With the Guide key and the mark of the header it grew 140 px past the window at 1024 px wide, which the page test caught as "is not wider than the window" at 820 and 1024. Below 1240 px the mark of the header goes, its tour stays on the sheet, and below 1180 px the key shows only its icon. With the Skin key beside them the header ended up to 101 px past the window on the SID between 1121 and 1380 px, and on the band between 721 and 850 and 1241 and 1300, between the breakpoints of the two lanes. The SID's page test did not look at the width of its page, now it does on every screen. Now the mark of the header and the stripes go below 1401 px when the Guide key is in the header, and the band tightens its header from 721 to 860 px. After a change of the header, go through the widths in steps of 20 px with a fresh load each, fine and coarse, on both pages.
- `build band` starts `mock_loops.py`, which compiles the looper with g++ first. Without g++ on the PATH it stops with "the mock server did not start", and only `docs/manuals/build/band/run/mock.log` says why: the compiler was not found.
- The first letter of a table row sits on the edge of its ring, so a number on the corner covered it. `dots=left` puts the numbers before the rows.
- Chromium writes the time of the print into /CreationDate and /ModDate, so every rebuild was a new file of 3 to 5 MB in git. The tool puts the date of the edition there, with the same number of characters, so the offsets of the PDF stay right.
- Even so band.pdf and sid.pdf came out new on every build, 12 of the 21 pictures of the SID and 7 of the 17 of the band differed between two builds: the counter and bar of the tune, the keys and the list of what came in, the beat, the play heads, the load and the temperature. A mock with a clock that stands still is not enough. The pages draw the time a message came plus the time since, measured in the browser, so a picture taken a few ms later shows something else.
- A page clock that stands still completely holds up the Looper page: it fetches the loops 250 ms apart and waits for that time to pass, so only the first loop came. Hence a timer moves the clock on by its delay while its callback runs, and afterwards it is back at the still time. `setInterval` is left alone, since it does not fire the same number of times in every run.
- A clock that never moved at all left the words of the SID's live view at "Silent" and "Filter off" on all three voices, while the scopes drew and the counter ran. The page writes those words only when 120 ms have passed since it last wrote them, and its first frames come before the first registers. Hence the one step of 200 ms once the registers come. Both mocks tell their state every second, so the counter, the beat and the play heads are anchored at the new time again before the shot, 2 s after the page loaded.
- In the pictures to compare with an old build, look at the words beside the scopes and at the lamps on the cards too, not only at what moves: the first frozen build had both wrong and was byte for byte stable.
- Chromium writes no object streams into its PDFs, so the page of each named destination can be read with a few regular expressions. Only headings and controls that a link points at become destinations, which is why the contents and the index link to all of them.
