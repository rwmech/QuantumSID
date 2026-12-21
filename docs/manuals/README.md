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
- `<!-- manual name=... logo=SELECTOR subtitle="..." date=... print="..." colophon="..." -->` sets the cover. The logo is cut from the page itself, so a new logo comes with the next build. A page without a logo of its own, such as those of the bridge and the synth, takes the logo of another manual with `logo-of=band`. That one has to be built first.

Style as in the rest of the repo: no em dashes, no bold. Every claim is checked against the code or a measurement, and what has not been tried on a board says so in a box.

## Building

```
python docs/manuals/tools/manual.py tours            the tours.js of every page, quick
python docs/manuals/tools/manual.py build sid        screenshots, HTML and the PDF
python docs/manuals/tools/manual.py check            the PC check, see below
```

- `tours` has to run after every change of a source. The page loads the result.
- `build` starts the mock server of the page on a free port and a headless Brave, Chrome or Chromium with a profile under `docs/manuals/build/`, which git ignores. It takes every screenshot again, so a new skin or a new logo is one run. `--keep-shots` reuses them while only the text changes.
- The PDF is printed by the browser itself. The page numbers in the contents and the index come from a first print: the tool reads on which page each heading landed, from the named destinations of the PDF, and prints again until the numbers stay.
- It needs Python 3.7 or later and nothing else that is not on a PC with a browser. `QSID_BROWSER` points at another browser.

## Checks

- `manual.py check` fails when a `tours.js` was not made from its source, a source breaks a rule above, or a PDF lacks a step. Each step has an anchor in the PDF, so a step that is missing there is found by its name.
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

The PDFs: sid.pdf 4.7 MB with 39 pages, band.pdf 3.1 MB with 29, bridge.pdf 306 KB and synth.pdf 316 KB with 11 each. The screenshots make most of it. None goes onto a board for now: an image has about 0.8 MB of its 2 MB slot left, the stock ESP32 of the synth has 4 MB of flash in all, and on the SID and the main board a PDF would take space of the tunes and loops. Each page names the file of its manual in the project instead.

## Things learned the hard way

- An area with `display: contents`, such as the bar of the sound when the panel is folded, has no box. `checkVisibility()` says false for it and its rectangle is empty, so the guide measures its children.
- A key that opens and closes, such as the one of the panel, must not be pressed by a step when its control is only hidden by another tab: it would close the panel. Hence the rule about `aria-expanded`.
- The playback bar has no pixel to spare: a mark in it took the one pixel that the page test wants for the title. Its mark sits in its right margin.
- The clip of `Page.captureScreenshot` is in coordinates of the page, `getBoundingClientRect()` in those of the window. Once the page has scrolled, the two differ by the scroll position, and the picture shows the wrong part, or black where nothing was painted.
- Brave's PDF viewer paints pictures a few seconds after the text. A page looked at too early shows black frames with the numbers on them, which looks like a broken picture and is not one.
- The numbers on a picture are placed in millimetres on paper, not in pixels of the page: a narrow picture is printed larger than a wide one, and in pixels the numbers of two steps side by side overlapped.
- app.css fills every icon with the colour of its text. The small pages of the synth and the bridge have no app.css, so guide.css says it for its own icons, which were black on black before.
- The band's header is full. With the Guide key and the mark of the header it grew 140 px past the window at 1024 px wide, which the page test caught as "is not wider than the window" at 820 and 1024. Below 1240 px the mark of the header goes, its tour stays on the sheet, and below 1180 px the key shows only its icon.
- The first letter of a table row sits on the edge of its ring, so a number on the corner covered it. `dots=left` puts the numbers before the rows.
- Chromium writes no object streams into its PDFs, so the page of each named destination can be read with a few regular expressions. Only headings and controls that a link points at become destinations, which is why the contents and the index link to all of them.
