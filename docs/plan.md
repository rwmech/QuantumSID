# Plan and queue

Applies to versions: before the first release. Updated 2026-12-20. Open work first, in the order it is meant to be done. What the band is: [band.md](band.md).

## The order of the band

Set by the owner 2026-12-20. Each step is usable before the next one starts.

- First: play this instrument. A keyboard at the main board plays the chosen instrument straight through, with its knob mappings. Works with the SID on real boards since 2026-12-20. Knob mappings work too. Settings from there are still to be tried.
- Second: a simple looper for each instrument. Record, play back, and edit. It is basically one track of the tracker.
- Third: the full tracker. Arrange music across all instruments, load and save .mid files.

Proposed and put to the owner, who has not objected: a song is a standard MIDI file. What MIDI cannot say, such as which instrument, sound and pattern, is inside it as events that other programs skip.

## Being built now

- A radio that looks after itself when the connection drops, on both sides.
- The looper, then the tracker, on the main board. One model for both: a loop and a tracker pattern are the same thing seen in two ways. Look at FOSS trackers, their formats and licenses first (GoatTracker, SID-Wizard, CheeseCutter).
- The recorder, an instrument that records loops from a guitar or a microphone and plays them in the band: designed in [recorder.md](recorder.md), wiring drawings and parts being made for the owner. Asked for by the owner 2026-12-21. Nothing built. The band as one file is a recording of the mixer, so a line out on each instrument comes first.
- The MIDI bridge, in `host/midi-unit`. The part that plays the gear is written and starts on a board, no gear has been tried yet. Joining the band comes next: an ESP32-S3 without a sound that passes the notes of the band on to other gear over USB, as host. USB only, decided by the owner 2026-12-20: gear with 5-pin sockets takes a bought USB MIDI adapter. The first gear to try is the owner's piano, which takes MIDI over USB. Its model is not known yet.

## Next on the looper, asked for by the owner 2026-12-21

After he tried it on the board. Details in CLAUDE.md, decisions log.

- Lead-in record of 1 to 4 bars, with the click during the lead-in. Built on lane/looper2, not tried on a board.
- A metronome that clicks whenever the clock runs, switched on the Looper page. Built on lane/looper2, not tried on a board.
- Retry: throw the take away and record again at the same bar. Built on lane/looper2, not tried on a board.
- Drag and drop of recorded bars to any bar on the screen, and a panel on click to quantize, shorten, lengthen and move it off the beat. Built on lane/drag, not tried on a board. Not built: the same for clips of audio, which the recorder needs (docs/recorder.md); the edits are written for spans of time, so that they can take clips.
- The click and the metronome sound in the browser, as a sound file played in time with the band's clock, not on an instrument (owner 2026-12-21). The looper is used from the page anyway. Built on lane/looper2: the page makes the sound itself, no file. Lead-in and Retry from a pad of a keyboard are not built, Record is.
- Songs keep the settings and sounds of each instrument and set them again on load and play. Built on lane/songset, not tried on a board: taken at Save, set at Open and at Play song from the first entry, the rule in `band::in_song()` (common/band_song.h), the picks in host/esp32-web/main_board/README.md. Not built: a change of a sound marks the song as not saved; a bit in the protocol by which an instrument of a maker says which of its own settings belong to a song (today all of 16 and above do, and of the MIDI bridge two are left out by number).
- File handling for songs: a Song button at the top that drops a sheet with the songs, New, Save, Save as new, Upload, Rename, Duplicate, Download and Delete, ask before unsaved changes are lost, and a recovery copy every 30 s (owner 2026-12-21).
- Undo and redo of everything in the song, 100 steps in PSRAM (owner 2026-12-21).
- Later: "Record the band", a key that writes every note, setting change and tune start into the song while it is on (owner 2026-12-21: yes, later).
- Later, not designed: controls for the looper without a page, such as keys and lights on the main board.

## Answers at a pace, left from the review of 46a7688 (2026-12-21)

- Each request on a kept-alive socket starts a fresh pace, so one client that keeps asking for the tune list at exactly 4 KB/s holds the only server task about 121 s each time. With 14 sockets a real page can wait about 26 minutes per turn (4.5 with the old 20 s cap). On the main board an errand can be held about 283 s. A limit per client, not per request, would close it. The 4 KB/s floor is an open question for the owner anyway.
- The page path of the panic fix (from_page using what pages_round() returns) has no test, and gets none without a hook inside pages_round(): the old code read g_panics on the line after that call, with nothing of ours in between. Noted in tests/midi_test.cpp. Take it up only if the firmware is to carry test hooks.

## Drag and drop of bars, left from the reviews of lane/drag (2026-12-22)

- loops.js holdStill: if a long-pressed finger never gets its pointerup or pointercancel, `grab` stays and touch scrolling of the whole page is blocked until a bar key is pressed. It does not check which finger touches.
- A pen on a mini picture drags at once, as a mouse does, but the browser treats it like a finger for pan-y, so a vertical pen drag may scroll and cancel the drag.
- The touchmove listener on the window is not passive, so all touch scrolling waits for the page's script.
- A failed /api/loop read after a drop into another loop is swallowed: the next edit there may be refused as changed meanwhile and the page reloads. A board that hangs holds the line for up to LIMIT_MS.
- The "loop gone" path of letGo() has no page test.
- From the lane: the guide's first-visit offer covers the bottom-right bars at 1024 until it is answered; Quantise with nothing to do gives no message; at 64 bars a bar key is about 15 px wide; focus staying in the panel after a press is not tested.

## Skins over the radio and undo, left from the reviews of lane/skinpush and lane/undofix (2026-12-22)

- For the owner: Clear, then record a new loop with a lead-in and an open length, then undo the Clear during the lead-in. The notes come back but the loop keeps the new take's 1 bar, so a note in bar 2 is past the end and is not heard. Retry keeps that. Suggested: undo puts back the old length too, and the take goes on as one recorded onto that loop. Not built, since it changes what the take does.
- Undo while a key waits in the lead-in of another track takes back an older step, and when the key goes in it drops that redo. A tempo or mute step as the newest step does the same, since step() settles only the track of the step. Settling every recording track at undo could sound a key twice, once live and once from the loop.
- band_unit.cpp:40: a re-invite by the same main board goes through stop(), which sets the skin to 0 until the next WELCOME. A short flicker of the page and one extra write.
- The SID's /api/settings takes `skin` from any client, and the main board is not told: a unit sends CHANGED for 7 only as an answer.
- The SID mock with `--skin 4` fails 2 page tests ("a pick changes the page and this browser keeps it", "without it the own pick is back"), as it did at 9f070cb. The page test is not written for that mode.

## Tune list and manual shots, left from their reviews (2026-12-21)

- main.js:485-495: a song key changes t.song, so all keys are built again and the keyboard focus is lost after each song change. Set aria-pressed in place unless the tune or the number of songs changed.
- A tune with 255 songs gets about 1,400 px of song keys under its row with a finger. No test has more than 3 songs.
- main.js:458: the search joins t.year without listText, so a year sent as an object reads "[object Object]" in the search only.
- The 404 path of errand.cpp has no PC test, only the mock. It needs a check on the boards with an instrument that cannot list.
- Manual shots: the clock of a frozen page steps once at the 10th WebSocket message, at least 0.5 s in. The band's pictures come out the same only if a state message lands between that step and the shot at 2 s, about 0.2 to 0.4 s to spare. A slow run gives a picture 200 ms on, other bytes but nothing false. manual.py could wait for the step plus 1.1 s.
- The band mock names its build "1a2b3c4-dirty" (mock_main.py:645), so the header in band.pdf shows "-dirty".

## The keyboard switch, left from the review of lane/switch (2026-12-21)

- If the switch on the instrument goes 1, 0, 1 within one 40 ms poll after a SETTING from the main board, the unit sends no CHANGED, and the main board keeps 0 while the unit shows 1. BandUnit only compares values at each poll. Older than the switch.
- conductor.cpp:1215-1218: the pump() after switched() in change() is held by no test. The next tick sends PORT anyway.
- docs/band-protocol.md: "a knob mapped to 6 counts when the unit has answered with CHANGED" is a little too strong. It counts at the next values() or settle() from that unit.
- main.js:301: while the list of a unit is read again after a restart, "shares" is null and the switch is gone from the card for that time, as volume and voices are.
- In band.pdf the label of the switch wraps to two lines and its info icon sits about 12 px right of the one for "Always connect".

## Bench tool, left from the review of lane/tidy (2026-12-21)

- runner.js:86: a bare 12-hex MAC right next to another hex character (0-9, a-f) is not redacted, for example "dev1AABBCCDDEEFF". The firmware sends none of those. README:58 says "next to _ or letters", which holds only for g-z.
- runner.js:110: redact() keeps object keys as they are, so a MAC used as a key would pass. No API keys by MAC today.
- collector.py: a POST body of about 990 "[" raises RecursionError, and a raw \x01 in the query raises InvalidURL. Both drop the connection. Only a local client can send them.

## Songs and undo, left from the reviews of lane/mb-fix (2026-12-21)

- Done on lane/looper2: the flaky check of a kept song (it compares with the file at the date of the Save now), loading a song sets the tempo of the band and its beats while the clock stands still, renaming an instrument makes the song unsaved, removing one and adding it again does not, and use() of setups refuses while a change of the one in use waits to be stored.
- The wiring of still() and keep_clock in stage.cpp has no PC test, since stage.cpp is not in the PC build. The error line of the song sheet has no page test.
- rooms_test.cpp:36: the free figure it prints underflows when the rooms are too big. The check itself holds.

## Pages and manuals, asked for by the owner 2026-12-21

Details in CLAUDE.md, decisions log.

- The version in the header of every page.
- A logo of the band's own, proofs first.
- Skins for every page, pushed from the main board to the band. Built on both sides, tested on a PC, not yet on the boards.
- A guided tour per area, and a printed manual per board from the same text.

## Next on the main board, in this order

Asked for by the owner 2026-12-20. Adding instruments with one key press came first and is on the boards. The list of the tunes on a SID is on main too (2026-12-20, song keys 2026-12-21), not tried on boards.

- Several MIDI devices through a USB hub, and a mapper for all that is not a key. Designed, see [mapper.md](mapper.md). The owner has pads to try it with. The notation and named setups on the board are built (lane/mapper-link, 2026-12-21).
- To find out for it: whether two devices on a hub work with the stock USB driver, as reading ESP-IDF 5.4.0 says, and whether the instruments should pass on what is plugged into them.

## On the board since 2026-12-20, to be tried out

- The SID tells the main board 253 settings: volume, voices of the tune, chip and the whole sound editor.
- The voices of a tune can be switched off, remembered for each song.
- The keyboard at the main board gets its own profile on the SID.
- On the main board's network each SID answers to a name of its own.
- About 30 KB less internal memory in fixed use on the ESP32-S3 of the SID.

## Next: the rest of the test with two boards

On 2026-12-20 the owner played the SID from a keyboard at the main board, over ESP-NOW. Firmware then: 7fece48 on the main board, e5c5b7e on the ESP32 of the SID. About 1,000 messages with the boards next to each other: none lost, 1.5 ms on average and 19.6 ms at worst until the radio confirms, 17 ms for the slowest key from USB to the radio. Still to do:

- Take the SID out of the band and add it again, and switch either board off and on while a key is held.
- Measure the time from a key on the main board to the sound, average and worst, with the page open and with a tune uploading.
- Count lost messages across a room, through a wall and at the distance of a stage.
- Find out how many devices the hotspot of the main board takes.
- Let the home Wi-Fi drop and come back while the band plays.

## Next: the rest of the bring-up of the SID

The steps and all numbers so far are in [firmware/README.md](../firmware/README.md), under "Flash and first sound". Still to do:

- Filter sweeps by ear, on the 8580 and the 6581.
- Crash handling, the load of Reed Organ with three notes, and the demo timed over a full minute.
- A real knob: mapping it, and the Filter and Knobs tabs while it moves.
- Joining a Wi-Fi network from the page.
- "Slowest key" under Settings while the lengths of tunes are worked out.

## Next: the synth on a board

It is in [host/synth-unit](../host/synth-unit/README.md) and passes its PC tests. The wiring is in [hardware/README.md](../hardware/README.md#synth).

- Hear its 15 sounds and the piano.
- Measure how many notes each of them holds.

## Next: the Wi-Fi setup that opens by itself, on real phones

Joining the board's own network, which has no password, is to open the Wi-Fi choice by itself (a captive portal). How it works is in [host/esp32-web/README.md](../host/esp32-web/README.md), under "First connection" and "Things learned the hard way".

To try: an iPhone, a Samsung, another Android phone, a tablet and a Windows PC. For each:

- Does the page open by itself, and does the list of networks fill?
- Does the page survive the moment the board joins, and can the new address be read?
- If it does not open: what does the phone say, and is Private DNS set to a fixed provider? The board only answers a list of known names, so an unlisted one is another reason.
- A Windows PC with the internet on another adapter: does it stay online, do web sites open as before, and does the browser open only once?
- With the router off and a phone left on the board's network, page closed: does the board return to the home Wi-Fi within about 6 minutes of the router coming back?

Then play a tune and a keyboard while a phone joins, and look at "Slowest key" under Settings.

## After the current round, in this order

- The framework for instruments. What every instrument needs (joining, radio, keys, settings, page, light, updates) comes out of the firmware of the SID and becomes a part of its own. The synth and the MIDI bridge are its first two users. [make-an-instrument.md](make-an-instrument.md) has the proposal and what is in the way.
- An example instrument as a template: the smallest one that makes a sound, to copy and change.
- Finish [make-an-instrument.md](make-an-instrument.md) against the real thing.
- A timing offset for each instrument, with a click to set it by. Gear behind the MIDI bridge answers later than our own boards.
- Loops on the instruments themselves, so that they also loop without a main board, and loops that go both ways.
- The WAV player with a drum kit, then with a piano, bass and so on.
- Speed tests: SIDs on the RP2350 at 150 and 300 MHz, SID on an ESP32-S3 alone.
- Line out with a PCM5102A, see "Hardware to settle" in [band.md](band.md).

## Queued, ask before starting

- Per-key touch: polyphonic aftertouch and MPE moving one voice and not the whole sound. Needs engine work. Today the hardest pressed key sets the value for the whole keyboard.
- Engine additions that would help the imitated instruments most: volume wobble (vibraphone, tremolo strings), oscillators that keep a fixed pitch (bagpipe drones), a level for each oscillator, attack steps on oscillators 2 and 3, vibrato that fades in. Noted 2026-12-19.
- Drum loops started from a keyboard button on the SID alone, playing along with live notes. Needs a sequencer in the engine and a rule for sharing three voices. The looper of the band may cover it.
- Sound effects over a playing tune. A stated goal, not in protocol 1. The plan is that an effect takes voice 3.
- Second emulated SID for 6 voices. Measure CPU load with one first.
- Chained modules for more voices. The protocol already carries a SID index.
- Tunes in the module's own flash over USB mass storage.
- I2C slave with the same messages.
- Keys borrowing voices from a running tune instead of stopping it. Offered 2026-12-19; the owner chose stopping.
- Ready-made firmware files. Before any are offered: add a list of the third-party code in them with the licence texts, and settle how ESP-IDF's Wi-Fi libraries, which come as binaries without source, fit with the GPL.

Ideas for the Sounds page, not asked for yet:

- Favourites, kept on the board.
- Next and previous sound on a MIDI button go through all sounds. They could follow the filter on the page.
- Compare: one key that switches between the changed sound and the saved one.
- A demo of the sound with its unsaved changes.
- Take away Duplicate. It does the same as Save as, only the suggested name differs.
- Show on the piano which keys suit the loaded sound. The numbers are in `help.js` already.

## For the final PCB

- Series resistors on the UART and BUSY lines. Without them a powered board feeds current into an unpowered one through the signal pins (2026-12-19, inferred). On the bench, power both boards at about the same time once wires 7 to 9 are on.
- Keep tune storage out of the last 4 KB of flash. The errata RP2350-E10 block in the UF2 may overwrite it on A2 chips (inferred).

## Done

On real boards:

- The SID, first sound 2026-12-19: engine, RP2350 firmware, serial link, web page, tune library.
- MIDI keyboard on the USB port: it plays, and a key of it can be mapped (2026-12-20).
- The length of every tune, worked out on the board in the background (2026-12-20).
- Sounds page: a list with search, filters and one line for each sound, a demo of each, live scopes, help texts, 112 factory sounds. The Stats tab reads both boards.
- The light on the ESP32 board, with a brightness from 0 to 100.
- First version of the main board and of band mode on the SID: a keyboard at the main board plays the SID by radio (2026-12-20).

Spec of the MIDI mapping (asked for by the owner 2026-12-19), for whoever changes it:

- Sources: controllers, keys and pads, aftertouch, pitch bend, mod wheel.
- Targets: every sound setting of each part, output volume, chip model, 6581 filter curve, transpose, octave up and down, preset next, previous or a fixed one, part on and off, and the player: play, pause, stop, next, previous, next song.
- Map from where the control is, with the knob icon beside it. The Knobs tab and the MIDI page list all mappings and can edit them.
- Each mapping has a lowest and highest value, and can run backwards. Buttons are press or toggle. A knob takes over only once it passes the current value, so a sound does not jump when a preset changes.
- Mappings belong to a keyboard profile, found again by USB vendor and product number. Name, duplicate, reset, export and import as a file. An unknown keyboard starts with the standard profile.
- The goal in the owner's words: any MIDI keyboard becomes a SID synth. Plug it in and play, with no page open. The profile also keeps the sounds and the key split last used with that keyboard.
- Standard profile: mod wheel and aftertouch give vibrato, pitch bend bends, pedal sustains, controllers 7, 71 and 74 as in the protocol.
