# CLAUDE.md: QuantumSID

Instructions and state for Claude Code sessions working in this repo. Read this first, keep it current: every decision and change of state goes in here, in the same commit as the change, with an absolute date.

## What this is

A band of small instruments. Each has its own ESP32-S3, web page and speaker, and works alone. One main board without a sound of its own plays them all by ESP-NOW radio from one USB MIDI keyboard. The plan is docs/band.md. A main point of the project is that other people build their own instruments for it: docs/make-an-instrument.md.

The first instrument is the SID, which is what the project began as: an RP2350-Zero that plays .sid tunes and keyboard notes with C64 sound, and an ESP32-S3 beside it. The RP2350-Zero with its amp is still a module of its own. Any host (ESP32, Arduino, Pi, PC over USB-serial) can drive it over UART with simple commands or raw C64-style SID register writes.

Words: instrument on the pages, in README.md and where docs/band.md explains the idea. Unit in code, protocol and file names. Both mean the same. "Test module" in older texts is the SID.

Goals for the SID, in priority order:
- C64 SID sound, including filter sweeps (the owner's favorite part; they must sound right, 6581 character included)
- Least parts, low cost, easy to drop into any project
- Standalone player: play, pause, resume, stop, sound effects over music, volume
- FOSS: firmware and host code GPLv3, hardware CERN-OHL-S-2.0

Where things are:
- Plan of the band: docs/band.md. Messages between the boards: docs/band-protocol.md.
- Protocol 1 between an ESP32 and the sound module, for both sides: docs/protocol.md.
- Open and done work: docs/plan.md. How the parts fit: docs/architecture.md.
- How somebody builds an instrument of their own: docs/make-an-instrument.md. AGENTS.md points coding tools to the right document.
- Steps for the bench: firmware/README.md under "Flash and first sound". Wiring: hardware/test_module/README.md for the SID, hardware/README.md for the synth.

## Status (2026-12-26)

What runs on the boards:

| Board | Firmware |
|---|---|
| RP2350-Zero of the SID | 81975e3. The image of cbf4c6c is waiting: the faster envelope of 8d9afbf with every sample the same, the start message that noise could swallow, and figures that survive 72 days. Built from clean and reviewed, not flashed yet, it needs the watcher that the owner starts |
| ESP32-S3 of the SID | a2cf232, flashed 2026-12-25 in the evening: messages that come fast are all said to a screen reader. Tunes, lengths, sounds, mappings and settings stayed the same, lowest free heap 101 KB a minute and a half after the start, 146 KB free then. Since 7102aea: a crash leaves a trace over the restart, the wait for the temperature sensor has an end, and a page that is left gives its place up. Tunes, lengths, sounds, mappings and settings stayed the same. With 7102aea lowest free heap 112 KB a minute after the start, 146 KB free then. `sys_evt` has 1,600 bytes of stack left. To read after a button with 8 maps was used: `keyLockWait` |
| ESP32-S3 main board | b0550ec, flashed 2026-12-26 at about 00:26: after another page has opened a song nothing in it is changed until that was told, blocks, scenes, bars, undo and Record too, and nothing untrue is said of a take that ends that way. Songs, setups and settings stayed the same, 111 KB free two minutes after the start, 88 KB at the lowest. 12 bytes are left for its page before the image needs another 64 KB of PSRAM, which is the owner's decision. Before that a2cf232: a page is told when another one opens a song and when the board has restarted, and no note goes into a song that is only just being opened. Songs, setups and settings stayed the same, 111 KB free after the start. Since 7102aea: the same as the SID, and going by ear in the steps, with five settings more under Assistance, and what the network sends waits in PSRAM. Songs, setups and settings stayed the same. With 7102aea lowest free heap while pages load 81 to 85 KB with one browser and 69 to 74 with two, 27 to 36 and 21 to 28 before, 32 KB of each kept back by ESP-IDF. 109 KB free otherwise, 327 KB of PSRAM. Eight loads of the page in a row take one place, one each before. The task of the loops had 3,828 of 6,144 bytes of stack left, without a mapped Record key pressed. d339758 hung once and restarted by itself on 2026-12-24 at about 10:42, 12 hours after its flash. It is the only restart of that kind on file and the cause is not known, the suspect is the wait for the temperature sensor. 93c9ffa ran 13 hours without one. The console is recorded. Nothing tried by hand yet, no song has been saved on the board: tools/bench/morning.json is the list, it has no check for the Arranger, the Tracker and going by ear yet |
| ESP32-S3 of the MIDI bridge, a camera board | e710302: joins the band, passes on what the gear plays under every PORT setting, and has a page for updates. Boots on Solo with 196 KB free, read from its console. No gear plugged in yet. Added once from the main board in 0.3 s with a19e445, then removed again |

The SID works and the owner uses it:
- Test tone, demo tune and tunes sent by the host play. The web page is in use. A MIDI keyboard plays, and a key of it can be mapped with the map icons (owner, 2026-12-20).
- Measured on the module at 150 MHz, never an underrun: demo tune 31% load on average and 54% at worst, poly synths with 3-note chords 27 to 31% and 36%, 22 of the owner's tunes 76% at most. All numbers: firmware/README.md, "Measured on a board".
- With the band firmware, on Solo: 31% load with a tune. Lowest free heap 53.6 KB, 94.5 KB before the band, and 37.8 KB after an hour in the band with the page in use. 4789d1a in the band: 117 KB half a minute after the start and 112 KB after an hour and a half. 27c6a19: 120 KB a minute after the start, 101 KB after 55 minutes. 638e4fa: 116 KB a minute after the start, 114 KB after 19 minutes with 150 KB free at that moment, and one gap in the radio of 1 s within 55 minutes while nobody played. 9b1b2e7: 94 KB a minute after the start, 148 KB free. These are the lowest values since the start, which never rise again, so a fall is not a leak by itself. Tunes, lengths, sounds, settings and mappings came through the updates.
- Tune lengths: all 164 songs of 41 tunes gone through within 13 minutes of the start. 32 of the 41 first songs have a length, 4 ran out of time and 5 gave none. A tune played for 22 s during the work at 33 to 36% load without an underrun, and stop answered in 14 ms. The scan task had 3084 bytes of stack left.
- The hotspot answers the test addresses of Android, Apple and Windows as designed (asked with curl). A PC on it with one adapter keeps its internet on another.
- Chip temperatures come in from both boards: 36 degrees in the module, 45 in the ESP32.

The band works between two boards: on 2026-12-20 the owner played the SID from a keyboard plugged into the main board, over ESP-NOW. Measured over about 1,000 messages with the boards next to each other: none lost, 1.5 ms on average and 19.6 ms at worst until the radio confirms, 17 ms for the slowest key from USB to the radio. After 12,752 messages: still none lost, 0.9 ms on average, one took 56 ms. What holds those up is not known yet. The time from key to sound is not measured.

The synth (AMY): on main since 2026-12-20, in host/synth-unit. 15 sounds of our own and a piano, for the ESP32-S3 and for a stock ESP32 (WROOM-32, 4 MB, no PSRAM, no keyboard of its own). It joins the band by radio like the MIDI bridge and has a small page for firmware updates. Passes its PC tests, both images build without warnings, never ran on a board. The two memory fixes of its review are on main since 2026-12-20 (7c44600): the guard counts each sound's voices and AMY's chorus lines, with a margin, and the synth recovers after failed loads. Before the stock ESP32 image goes on a board, the owner names the board and a spare MAX98357A.

On the board since 2026-12-20 with 4789d1a: the SID tells the main board its 253 settings, voices of a tune can be switched off for each song, the keyboard at the main board gets a profile on the SID, each SID has a name of its own on that network, and fixed use of internal memory is 30 KB lower. The owner confirmed that a knob of the keyboard at the main board can be mapped on the SID's page. The rest is not tried out by hand yet.

Adding an instrument works on the boards since 2026-12-20 (27c6a19 on the SID, 974bec2 on the main board). Measured once through the main board's web interface: after Remove from the band the SID was found within 1.1 s, and 0.7 s after Add to the band it was back. Tunes, lengths, sounds and mappings stayed. Not tried yet: the same by hand on the page, the switch "Always connect this instrument" set to off, names, and playing a tune from the list on the main board.

On the main board and the SID's ESP32 since 2026-12-22 with 20b9b7b, then 5848235 and 1b0f39d later the same day, not tried by hand yet: skins, guided tours, the band's logo and the version in every header (lane/pages); undo and redo, the song sheet and setups (lane/mb-fix); the keyboard switch (lane/switch); the tune list with year, songs and lengths (lane/tunes); lead-in record, the metronome in the browser and Retry (lane/looper2, with the fixes of lane/undofix); the band's skin over the radio, HELLO bit 128 CAN_SKIN and SETTING 7 (lane/skinpush); recorded bars moved and copied by drag and drop, and the panel that quantises, shortens, lengthens and nudges them (lane/drag, 5848235); songs that keep the sounds and settings of each instrument (lane/songset) and the fixes of lane/tidy2 (1b0f39d). The checks are tools/bench/morning.json, which has no check for drag and drop yet.

Being built, not finished:
- a radio that looks after itself when the connection drops. The side of the SID is on main and on the board since 2026-12-20 (9b1b2e7), not tried out with real drops yet. The side of the main board is on the board since 2026-12-20 (3272175): after a restart of the main board the SID was back on its network after 11 s and the keyboard was recognised after 1.5 s, read from its log. Real drops not tried yet
- the tracker on the main board, on lane/tracker, with one model for loops and patterns: a loop and a tracker pattern are the same thing seen in two ways. The looper is on main and on the board since 2026-12-20 (7a62247). Reading and writing .mid files is on main and reviewed as safe for files from outside, a fuzzer ran 1.5 million of them; upload, download and play come next
- the MIDI bridge, in host/midi-unit: an ESP32-S3 that passes the notes of the band on to other MIDI gear over USB, as host. The part that plays the gear is on main and passes its PC tests. On a board since 2026-12-20: it starts and its console answers, no gear has been tried. Joining the band and the way back from the gear are on lane/midi, not done
- designed, comes after the adding and the tune picker: several MIDI devices in the band, and the mapper for them

Not started: a framework for other instruments, drums and samples, a looper on each instrument, line out with a PCM5102A.

Not tested on hardware:
- crash handling, the load of Reed Organ, the demo timed over a full minute
- mapping with a real knob, the Filter and Knobs tabs with one, the slowest key during the length work
- joining a Wi-Fi network from the page, and the Wi-Fi setup that opens by itself on real phones
- after the main board restarts, the bench PC does not join its hotspot again by itself (seen twice on 2026-12-20), so checks over Wi-Fi wait until somebody reconnects it

## The circuit board

The v0.1 board in `hardware/` is a draft of the sound module: generated and checked, not routed or fabricated. The full device gets carved out only after these four have been heard on the hardware:

- Bring-up, a clean I2S test tone from the Zero through the amp: heard 2026-12-19.
- SID engine making sound (single emulated SID, 6581 and 8580 modes, filter sweeps audible and right): heard and tested by the owner, filter sweeps included (2026-12-21).
- 6502 PSID player, a .sid tune sent by the host plays start to finish: tunes play, nobody noted a whole one yet.
- Host control, a command over UART starts and stops a tune: works.

## Decisions log

- 2026-12-09: Emulated SID on an RP2350 instead of a real 6581/8580 socket. Real chips need 9V/12V rails, a 1 MHz bus and a scarce part; emulation keeps the module 3.3V/5V only and cheap.
- 2026-12-09: Core is a Waveshare-style RP2350-Zero (RP2350A, 4 MB flash) in female header sockets. Chosen over Pico 2 for size, over RP2040-Zero for headroom (6581 filter models).
- 2026-12-09: Overclock to about 300 MHz in software is expected and acceptable; no heatsink.
- 2026-12-09: No SD card. Tunes and effects live in the onboard flash, loaded as a USB mass-storage drive.
- 2026-12-09: Audio out is a MAX98357A I2S class-D amp breakout (Adafruit-pattern clone) in a 1x7 socket. No bare amp chip on the PCB; the breakout carries its own bypass caps, SD 1M (mono L+R) and speaker terminal.
- 2026-12-09: Host interface is I2C (Qwiic connector plus header) and UART, with a BUSY/IRQ line.
- 2026-12-09: Schematics are drawn with real wires (see Working rules).
- 2026-12-19: License: repo is GPLv3 (root LICENSE). Everything under `hardware/` is CERN-OHL-S-2.0 (hardware/LICENSE). Publish as the owner, not as Claude.
- 2026-12-19: Repo shell created: README, this file, folder layout, licenses, hardware v0.1 files.
- 2026-12-19: Code is GPL-3.0-or-later (SPDX `GPL-3.0-or-later`), chosen over GPL-3.0-only.
- 2026-12-19: Work is split: first steps are the breadboard test module (Zero plus amp breakout); the full device design is not carved out yet and the v0.1 board is a draft.
- 2026-12-19: Test module gains an ESP32-S3 N16R8 dev board as host (web player, USB MIDI). Link is UART plus BUSY, because I2C needs pull-up resistors and this build has none: Zero GP0 to ESP32 16, GP1 to 17, GP2 to 18. Diagram in hardware/test_module/.
- 2026-12-19: On the test module each board has its own USB supply and there is no 5V wire between them, since D1 is not fitted.
- 2026-12-19: All work is published as Robert Mech. AI credit is banned everywhere.
- 2026-12-19: A key press on the MIDI keyboard stops a playing tune.
- 2026-12-19: One emulated SID for now, two or more (or chained modules) later. Carry a SID index in the protocol and code so that can grow.
- 2026-12-19: Keyboard sounds come first. The user picks a preset from a drop-down (DX style: piano, brass, bass and so on; a list since the same day, see below) or builds one in the web page. Supported setups: one instrument across 1, 2 or 3 voices, or three separate instruments with one voice each.
- 2026-12-19: Drum loops on a keyboard button, and tracker support (reuse a FOSS tracker format if one fits), are queued, not in the first build. See docs/plan.md.
- 2026-12-19: pico-sdk is used directly with CMake, as a submodule. The ESP32 side is ESP-IDF 5.4 through PlatformIO (platform espressif32 6.10.0). Both build with tools already installed.
- 2026-12-19: Web page goes black, like trackers do, not C64 purple. Tablet is the second screen size after desktop. Phones are an edge case: keep the layout, do not polish it.
- 2026-12-19: Web page colours: warm charcoal with lit orange controls and dark piano keys (the B2 proof), and black scope panels with a grid and cyan, magenta and yellow voices for every waveform (the C2 proof).
- 2026-12-19: Nearly everything on the page can be mapped to a MIDI knob, button or aftertouch with Learn (map icons since the same day, see below), and the mappings are saved per connected keyboard. Spec in docs/plan.md.
- 2026-12-19: Web page accents: tape deck keys and counter, drawn SID chip, pixel icons, stripes, READY. prompt, and a cluster of four darkened paint splats top right. No patterned background, the owner found it too busy.
- 2026-12-19: Key velocity changes loudness and brightness, set per sound. On for piano, bass, guitar and similar, off for classic C64 sounds.
- 2026-12-19: About 90 to 100 factory sounds, mostly imitating real instruments, in 128 instrument slots.
- 2026-12-19: Firmware updates from the web page stay open to anyone on the network, no password and no button press. The README says so.
- 2026-12-19: ESP32 builds with PlatformIO are approved as routine. Its lock file in the user's .platformio folder is the one accepted write outside the development folder.
- 2026-12-19: The look of the test module wiring diagram is the default style for diagrams.
- 2026-12-19: The Sounds page gets a list with search and filters in place of the two drop-downs, a demo of every sound, live scopes, and plain words on how many notes can sound together. Asked for by the owner after using it on the board.
- 2026-12-19: A demo runs on the ESP32, not in the page, so Wi-Fi does not touch its timing. It uses an instrument slot of its own and puts the parts back afterwards, so the sound being edited is never changed. It stops a tune, like a key press does.
- 2026-12-19: 112 factory sounds. The new group Poly synths is slots 104 to 111. New sounds only go to the end of the list: a slot number never moves, because boards and keyboards have them stored. A test holds the first 104. The host uses the last 4 slots, which leaves 12 free.
- 2026-12-19: As MIDI program numbers, counted from 0, new factory sounds take the numbers after the old ones and the user's own sounds come after them. Own sounds start at 112 now, up from 104. Accepted because nobody had saved any yet. Once people have, adding factory sounds moves theirs, so settle that first.
- 2026-12-19: Context help on the web page, asked for by the owner: an i in a circle next to what needs explaining, and one line about every built-in sound in the list. All texts are in host/esp32-web/web/help.js. They say what you hear and when you would use it, and every claim is checked against the engine. A setting or sound without a text fails the PC tests.
- 2026-12-19: The list on the Sounds page can always be folded away completely, at every width (owner). One key does it, B does it too, and the browser remembers it for wide and narrow windows apart. First visit: open where it fits beside the sound, closed below 1080 px. Folding never stops a held key or a demo.
- 2026-12-19: Startup volume is 180 of 255, up from 96. On the owner's speaker 96 was very quiet and 180 loud enough with the demo tune. Measured on a PC, no factory sound clips at 180. The number is in two places that must agree: firmware/src/board_config.h and host/esp32-web/main/settings.h.
- 2026-12-19: The main session may flash the test module's two boards without asking each time. Conditions under Gates.
- 2026-12-19: First Wi-Fi setup becomes a portal that opens by itself on joining the board's network, as in the owner's other projects.
- 2026-12-19: That network is open, no password. Its name stays QuantumSID- plus four characters.
- 2026-12-19: The hotspot's DNS answers only the board's own names and a sourced list of names that devices test a network with. The rest is refused, so that a PC with the internet on another adapter keeps its real addresses. List and sources in host/esp32-web/README.md.
- 2026-12-19: A home Wi-Fi that was away is tried every minute with nobody on the hotspot, and every 5 minutes with devices on it but no page open.
- 2026-12-19: Firmware can be installed from that network too, for now. The risk: it also comes back when the home Wi-Fi drops, so anyone in range can then install firmware, and that firmware could read the saved Wi-Fi password.
- 2026-12-19: A small knob icon beside every control that can be mapped replaces the Learn knobs mode. It opens a window next to the control: turn a knob and it is mapped, with From, To, Backwards, Do not jump, Remove and Use another knob. Mapped controls show the name of their knob.
- 2026-12-19: The panel beside the sound gets tabs: Sounds, Filter, Stats, Knobs. It folds as a whole, and the browser remembers the tab.
- 2026-12-19: The Filter tab is built after all, next to the Filter box in the editor, which stays. Both curves have a name, now and as set, and the point to drag keeps clear of the corner. The 6581 filter curve in it is marked as a setting of the whole board.
- 2026-12-19: The Stats tab shows both boards without the list of notes: load, gaps, link, chip temperature, memory, clock and chip. Only measured values, Celsius first. The module's own figures come from a new command, BOARD, and the protocol stays version 1. An older module says it does not know it, and the page then shows fewer rows.
- 2026-12-20: The project becomes a band: a main board without sound, with the MIDI keyboard, looper, clock and tracker, plays units by radio. Each unit is an instrument with its own ESP32-S3, page, looper, speaker and line out, and also works alone. Today's test module becomes the SID unit and loses nothing: direct playing, sounds, its own keyboard, SID tunes. Plan in docs/band.md, messages in docs/band-protocol.md.
- 2026-12-20: Notes, knobs and clock go over ESP-NOW. The main board's hotspot carries web pages and updates.
- 2026-12-20: A knob on the main board acts on the chosen unit, through the map that unit has for that keyboard. Knobs can also be fixed to one unit or to the main board. There is no mode to switch.
- 2026-12-20: A unit's own keyboard stays live while it is in the band, so that a second person can play.
- 2026-12-20: On a unit in a band the own keyboard and the one at the main board each have their own keys, pedal, wheels and pressure. Where the sound has one value for both, the last one moved wins, and a player who leaves puts back only what he moved last.
- 2026-12-20: A unit knows its main board by its address and not only by the name of its network, so that another network with that name cannot take it.
- 2026-12-20: Voices of a SID tune can be switched off and the choice is remembered with the tune, so that other units can play those parts.
- 2026-12-20: They are remembered for each song of a tune, in a file beside it. Silent is a setting of its own that leaves the volume where it is, and what a main board has made silent is heard again a minute after it is gone.
- 2026-12-20: Several units share one network, so on the network of a main board each answers only to a name of its own, such as quantumsid-12ab.local. Everywhere else quantumsid.local stays.
- 2026-12-20: The numbers of the settings that a unit offers to a main board never change (host/esp32-web/main/offers.cpp, held by a test).
- 2026-12-20: The owner adds a second ESP32-S3 as main board and gives full control of it for flashing. It counts as a board of this bench once it has been identified when plugged in.
- 2026-12-20: An ESP32-P4 with touch display was set aside, the web page covers it. Wanted later: WAV drums, samples, and a DX7 style synth unit with full sound design, AMY (MIT) to be tried first.
- 2026-12-20: The length of a tune is worked out on the board, by running the tune silently in the background, also for tunes that were there before. The fixed time under Playlist is only for tunes whose length is unknown. The page never shows a length that was not worked out or typed.
- 2026-12-20: A typed length always wins. The length of a tune that loops is the intro and one pass.
- 2026-12-20: Limits for that work: 60 s for a song, 15 minutes for a file. What runs into one counts as unknown and is not tried again by itself until `kScanVersion` goes up. It waits while a key is held.
- 2026-12-20: A song that was being worked out when the board crashed is left out. After two such crashes nothing is worked out until the next normal start, and the list shows no lengths until then. A song that ran out of time or crashed the board can have another try of up to 5 minutes, by saving an empty length for it.
- 2026-12-20: The Sounds list has one line per sound, with the description on hover, asked for by the owner: the panel took too much of a 1920x1080 screen. The card stands beside the panel, and comes with the arrow keys too. Search and filters take two rows, the kinds are a menu, and the key that closes the panel is in the row of tabs. 16 sounds are in sight at 1920x965 with the keys shown, 2 before.
- 2026-12-20: The light on the ESP32 boards shows receiving and playing. Its brightness goes from 0 to 100 and is dim (25) from the factory.
- 2026-12-20: Page tests run in Brave, never Edge. How: under Gates.
- 2026-12-20: How an instrument gets into the band: power it up, open the Live page of the main board, which scans by itself and has a "Scan now" key, press "Add to the band". No dialog, no password, nothing to set on the instrument. Reason (owner): these devices are only on when they are used as instruments, and a player knows who is in the band. This replaces choosing the band on the instrument's own page as the main way. That stays possible.
- 2026-12-20: Each instrument has a switch "Always connect this instrument" on its card on the main board, on from the start. On: it comes back by itself after every power-up, in any order. Off: it belongs to the band only until it or the main board is powered off or restarts, then it is free again.
- 2026-12-20: "Remove from the band" puts an instrument back on Solo with its own hotspot.
- 2026-12-20: An instrument has to be removed or restarted before another band can claim it. After a power-up it looks for its own main board for 15 s. If that is not there, any main board may add it, and until one does it still returns to its own.
- 2026-12-20: Little security is wanted for this. Anyone with a main board in range can add an instrument that is free.
- 2026-12-20: For people who use it a unit is called an instrument, on the pages, in README.md and where docs/band.md explains the idea. The owner did not like "band member". Code, protocol and file names keep unit. Instruments show up by what they are, "SID", "Synth", a second one "SID 2", and can be given a name on the main board's page.
- 2026-12-20: The order of the band work (owner). First "play this instrument": a keyboard at the main board plays the chosen instrument straight through, with its knob mappings. Second a simple looper for each instrument: record, play back, editing functions, basically one track of the tracker. Third the full tracker: arrangement over all instruments, loading and saving .mid files.
- 2026-12-20: Proposed, not decided. It was put to the owner, who has not objected: a song is a standard MIDI file, with what MIDI cannot say (which instrument, sound, patterns) inside it as events that other programs skip.
- 2026-12-20: Each finished step is flashed to the bench boards as soon as it is reviewed, so that the owner can test it while the next one is being built (owner). The conditions under Gates stay as they are.
- 2026-12-20: Other people building their own instruments is a main point of the project (owner): an ESP32-S3, framework code that a maker or a coding tool can pick up, and a document that is complete on its own. One use is the MIDI bridge, an instrument without a sound that passes the notes on to other MIDI gear, such as a piano in another room. The framework is split out after the current round, with the synth and the MIDI bridge as its first two users, see docs/plan.md.
- 2026-12-20: The MIDI bridge is USB only (owner): "Anyone that needs midi din adapter can get a midi to usb and hook it up there." No 5-pin socket on our boards.
- 2026-12-20: The main board takes several MIDI devices at once through a USB hub and works as a MIDI translation mapper (owner). Keys: a keyboard plays one instrument, note for note, the selected one from the start. Everything else (knobs, buttons, wheels, pads) is mapped n to n to targets on any instrument or on the band. Comes after one-click adding and the tune picker. Being designed.
- 2026-12-20: Mappings get a notation (owner's idea). Proposed in detail: `device:channel:control -> instrument:target`, for example `pads:10:note36 -> drums:note36`. Shown on the page, and a setup can be saved as text.
- 2026-12-20: The main board gets a list of the tunes on a SID, to choose one from there (owner).
- 2026-12-20: The MIDI bridge goes both ways (owner). It connects to the band and becomes a device: keyboards and pads on it are an input of the band, gear that receives is an instrument, a digital piano is both. It comes before the USB hub, which is only to be tried at the end.
- 2026-12-20: The boards get the time of day from the phone or PC that opens the page, and the main board sets all instruments (owner). No internet, no NTP, no RTC. The beat never depends on it.
- 2026-12-20: The MIDI bridge runs on an ESP32-S3 camera board of the owner. No ESP32-S3 is left for the synth. Whether it runs on a stock ESP32, which he has, is being checked.
- 2026-12-20: Loops can be recorded to a click (owner). It can be switched on and off, is off from the start, is played by an instrument chosen on the looper page and is never recorded. On a SID it takes one of the three voices.
- 2026-12-20: Mapper, answered by the owner: a pad that nobody has mapped plays the chosen instrument like a key. One keyboard can play two instruments, split at a key or layered, and this is part of the first version. Every device has a map of its own, and one source, keys too, can go to several instruments at once, such as a flute and a piano playing the same notes, or one knob for the volume of several. Several mappings on the board and a keyboard plugged into an instrument were answered on 2026-12-21, below.
- 2026-12-20: The looper page gets look B (owner): the loops of all instruments on the left, the chosen one on the right. After stop and play every loop starts at its own beginning, also one that was started bars later than another.
- 2026-12-21: After trying the looper on the board, the owner asked for (answers to a pop-up):
  - Lead-in record beside record: 1 to 4 bars of count-in, picked next to the key and remembered, so the player is in the beat when the take starts. The click always sounds during the lead-in.
  - A metronome: one switch on the Looper page, on means it clicks whenever the clock runs, recording or not. Played by the instrument picked there, never recorded. It replaces "click only while something records".
  - Retry: ends the take, throws it away so the loop is as before, and records again at the same bar, with the lead-in again if one was used.
  - Recorded bars can be dragged and dropped on any bar on the screen. Clicking one shows how to quantize it, make it shorter or longer, and move it earlier or later than the exact beat. Taken to include the bars of other instruments, not asked.
- 2026-12-21: A recording instrument is wanted (owner): it records a loop from a guitar, a microphone and so on, and plays it back as part of the band, vocals included. Also wanted: a rendered file of everything the band plays. Designed in docs/recorder.md (on main since 2026-12-21), with open questions for the owner. Nothing built.
- 2026-12-21: The rendered file of the band is a recording of the mixer's output (owner): every instrument's line out into a mixer, recorded. No render from notes for now. What has to be reproducible is the song: a .mid keeps the settings and sounds of each instrument, the SID's included, so that the looper can call them up and play the song again the same way.
- 2026-12-21: The looper's click and metronome sound in the browser, as a sound file played in time with the band's clock (owner): "You can't use the looper without a display", so no instrument gives up a voice for it. Controls without a page (keys, lights) are a possible later idea, not designed.
- 2026-12-21: "Record the band" is wanted, later (owner): while it is on, every note, setting change and tune start of every instrument goes into the song.
- 2026-12-21: A mapping file keeps lines the board cannot run yet and shows them as "not built yet" (owner), as docs/mapper.md says.
- 2026-12-21: Before choosing the recorder's hardware, the owner wants wiring drawings in the repo and links to the products.
- 2026-12-21: The main board keeps several setups of mappings, switched on the page (owner).
- 2026-12-21: A keyboard plugged into an instrument is used by the band by default, as a device of the mapper, and the instrument's page or its card on the main board can switch that off so it only plays its own instrument, its MIDI to the band then dropped (owner: "as long as it has both options"). Picked by the main session: on means PORT 1 (copy), so the instrument still sounds at once without the radio in between; off means 0 (keep).
- 2026-12-21: Play song starts the band's clock if it is stopped (owner).
- 2026-12-21: The synth goes on a stock ESP32 WROOM-32 devkit with a spare MAX98357A (owner). It is flashed once it has been identified when plugged in.
- 2026-12-21: Recorder picks confirmed by the owner: a clip made longer than its audio repeats, one track per recorder with up to 8 clips at once, mono takes at 44.1 kHz and 16 bits.
- 2026-12-21: Songs get full file handling on the Looper page, in place of the open and save row (owner: not a fan of how it is laid out, a drop-down does not work on tablets). A Song button at the top with the song's name drops a sheet over the page: the songs on the board as large rows, New, Save, Save as new, Upload, and per song Rename, Duplicate, Download and Delete. A * marks unsaved changes.
- 2026-12-21: Undo and redo on the Looper page for everything in the song (owner): each take (a retry is one step), clear, drag and drop, clip edits, tempo, bars, mute and the instrument of a loop. Not changes made on an instrument's own page. 100 steps, held in PSRAM, lost on restart or when another song is opened, not cleared by saving.
- 2026-12-21: Before another song is opened, a new one started or the page closed with unsaved changes, the page asks Save, Don't save or Cancel. The board also keeps a recovery copy of the open song every 30 s (owner).
- 2026-12-21: Every page shows the firmware version in its header (owner).
- 2026-12-21: The band gets a logo of its own (owner): the SID's waveform icon is the SID's, not the band's. The band's logo shows a family of instruments and their inputs and outputs, in the spirit of the Partridge Family, and keeps the coloured stripes and the 80s feel. Proofs go to the owner before one is used.
- 2026-12-21: Skins for every page, main board and instruments alike (owner). Today's look stays the default. Wanted: light, dark, Amber CRT, Synthwave neon, High contrast (WCAG AAA), C64 blue, Dune (sand), a starship console look, a handheld games console look, two looks after music production programs, and Quantum (thin blue lines, high tech, film style, the owner's maker brand). Names, settled with the owner the same day (close enough to tell what inspired them, not the products' names): Engage (starship console), Tendo (games console), Bleton and Fruit Fun (music programs), Quantum. The products themselves are not named in the repo. Each browser remembers its pick, and a key on the main board can push the pick to every instrument in the band. "Inspired" means own colours and shapes only: no logos, fonts, artwork or names of those products.
- 2026-12-21: The band's logo is the patch matrix (owner picked g2 of the grid proofs, after turning down a first round): a 3 by 3 grid of framed cells in thin lines, the main board in the middle and the family around it.
- 2026-12-21: The PDF manuals are rebuilt and committed with every change, not only at releases (owner, after being told each rebuild adds about 6.5 MB to the history).
- 2026-12-21: Picks of the lanes, taken by the main session and open for the owner: a tempo turned by a knob or tapped is no undo step, set on the page it is; undo of a step sets back only what that step is about; the title box of a song is gone, its name is the name it is saved under; a recovery copy from before a restart is kept until Open or Throw away; Upload asks Save or Don't save at Load, since browsers open the file picker only straight from a click; the band skin wins over the browser's pick on instrument pages, the main board's page keeps its own; the PDFs stay off the boards, a page names its manual; the lead-in is a pick of 1 to 4 bars next to Record and takes the place of the old count-in.
- 2026-12-21: A guided tour on every page (owner): a guide icon in the corner of each area starts that area's walk-through, and a Guide button in the header opens a sheet with all tours. On a first visit the page offers the tour once and never again after a No.
- 2026-12-21: A printed manual per board, book quality, with screenshots and call-out boxes (owner): one PDF each for the band, the SID, the synth, the MIDI bridge and every instrument after them. The tour and the PDF come from one source text so that they agree. Kept in the repo and attached to releases. On the boards too only if they fit once made; quality and completeness come first. A website for them may come later.
- 2026-12-22: Picks of lane/songset and lane/tidy2, taken by the main session and open for the owner: a song keeps of each instrument what `band::in_song()` names, of the SID 241 of its 254 settings (sound, chip model, filter curve, transpose, volume; not silent, Shares port, skin, tune voices); taken at Save and Save as new, set again at Open, at a recovery copy or upload of our own file and at Play song from the first entry, not from another entry; an instrument away at Open gets them when it is back while that song is open, one of another kind or joining later gets nothing; a tune with more than 24 songs gets a number field "of N" in place of a key for each song; the guide's first-visit offer stands under the header up to 1100 px.
- 2026-12-22: The song gets several views and not one look (owner, shown the four proofs in docs/tracker): "The requirement is to be able to use it as a tracker, looper and arranger, so layout should be based on how the person is using it". Looper, Arranger and Tracker show and edit the same song. Taken from that by the main session, open for the owner: a switch of three keys at one place, with the clock, the Song key, undo and the picked instrument and pattern the same in all of them, and the browser remembers the view. The Looper is today's page, the Arranger is proof A with the step sheet that exists in place of a piano roll of its own, the Tracker is proof B. The scene grid of proof C is not one of the three, its key that plays a scene live is an idea for the Looper.
- 2026-12-22: Scenes have names, such as Intro, Verse and Chorus, up to 23 bytes, kept in our part of the .mid file (owner).
- 2026-12-22: A change of a sound or setting on an instrument that the open song keeps marks the song as not saved, so that Save, Don't save or Cancel is asked before it is lost (owner).
- 2026-12-23: Picks of lane/arranger, taken by the main session and open for the owner: picking a block or a scene's cell only shows its pattern, "Use this one" opens it, since opening is an undo step and marks the song as not saved; picking a lane or cell of another instrument also turns the main board's keyboard to it; playing from the ruler starts the clock; undo and redo are in the top row in both views; eight scene colours, then they repeat; the menu says Looper for all views; a drag does nothing and says so when another page changed the song meanwhile.
- 2026-12-23: The build of the main board stops at a function of ours with more than 1,200 bytes on the stack. A mapped Record key had come close to the end of a stack of 5 KB, by adding up the frames, not seen on a board.
- 2026-12-23: The song sheet has file operations (owner: "this needs to be file operations in here"). Taken from that by the main session: the key says File with the name of the song beside it, New, Save, Save as, Import MIDI and Export MIDI for the open song, and under "Open a song" a row for each one with its own Open key. On lane/song-file.
- 2026-12-23: Skins for people who are color blind, one for each kind (owner: "If there are more, add more to accomodate"): red, green, blue and no color at all. The build checks them with a simulation. The Skin key gets a better icon, the owner picks from a sheet. On lane/skins-cvd.
- 2026-12-23: Every page can be used with a screen reader (owner). New parts of a page are built that way from now on: a name, a role and a state for each control, the keyboard alone is enough, nothing that is told by a picture or a colour alone, and what changes with the beat is not read out.
- 2026-12-23: No skin or page of its own for blind users, the normal page has to work: a page can not know that a screen reader runs, and a skin only changes how it looks. In its place, so that a screen reader does not talk too much (owner, "yeah do it", to six proposals): the page is quiet by default; a key jumps to the next note, past the empty steps; speech is Short, Normal or Full, Normal from the start; keys that say on request where one is and what is in the bar; moving onto a note can play it, off from the start; the song as a list in words that says who comes in and who stops.
- 2026-12-23: Settings get a section Assistance on every page that needs it, remembered by each browser: how much is spoken, hear the note, letters play notes from anywhere or only in the piano and the steps, tones at the end of a lead-in and of a take, fewer stops for Tab. All as today from the start. Approved by the owner with the six above. The part with the steps comes after the Tracker.
- 2026-12-23: Ten lanes looked for bugs for an hour, asked for by the owner for the next release. About 40 are fixed and on main with cbf4c6c, each lane reviewed by somebody else. What was found and not fixed is in docs/plan.md, "Left from the bug hunt". Tags and releases stay the owner's decision.
- 2026-12-23: Picks of the bug lanes, taken by the main session and open for the owner: stopping the clock ends an open take as the Record key does; notes up to a quarter of a bar past the end of a take are left out, and undo can not bring them back; undo takes back what was done last, and a round of a take is a step from the press of its first key; settings that come in one request are all taken or none; a main board without memory for messages gets 10 s before it starts its radio again; the Skin key shows a brush.
- 2026-12-23: Not in that set, waits for the owner: a board formats its storage only when the flash is empty (lane/ph2-store, reviewed). Without it a very unlikely fault could erase every tune, sound and song. With it a board that had other firmware before needs an erase by hand.
- 2026-12-23: Picks of lane/hold-button, taken by the main session and open for the owner: a button in Hold mode lets go by itself when its keyboard is unplugged or changes its channel, but only if the value is still the one it has set, and not while another button still holds the same thing. A Backwards button on volume, sustain or a part stays as pressed then, because letting go would make it louder. A profile keeps the value as after letting go.
- 2026-12-23: Picks of lane/reader, taken by the main session and open for the owner: in windows up to 600 px high the piano and the playback bar scroll with the page on Sounds, where parts of the page lay over each other before; the keys on Live are named "Play this, SID"; a lost connection is shown at once and said after 5 s; the form for a Wi-Fi password stays open while it joins and after a refusal. Under Assistance: spoken messages, letters from anywhere or only in the piano, digits from anywhere or only in the list, fewer stops for Tab. Two runs of the blind QA could do every task. Nobody has tried a real screen reader.
- 2026-12-23: Picks of lane/song-file, taken by the main session and open for the owner: a saved song is open again after a restart, with its name, scenes, order and tempo, if all its loops came back as they were; two recovery copies, one of the open song and one from before a restart, and if a third is needed the oldest goes after the page has named it; Save asks before it drops the loops of an instrument that is away (Save as, Save without them, Cancel); Throw away asks; loops that are in no saved song count as not saved. Asked and not answered: should a song also keep the mute of its loops, and set voices and timing at Open?
- 2026-12-24: Picks of lane/tracker-view, taken by the main session and open for the owner: a cell of the grids says its place first and only what is new of it, and the grids have no headers for a screen reader; Lead-in stands beside Record in the Tracker too; an edit made for one song is dropped with a message when another song was opened meanwhile, by the page and by the board; what was selected goes with the song; the File sheet lies over the page and scrolls in itself; Play song is lit only while the clock runs; some colours of 7 skins changed a little so that the rows can be read; the Looper has two columns at 1280 px. The blind QA could do every task in two runs. Nobody has tried it with a real screen reader.
- 2026-12-25: Picks of lane/reader-steps, taken by the main session and open for the owner: the keys to go by ear are ; and ' (note), [ and ] (beat), \ (start of the bar) and the key left of the 1 (where am I, with Shift what is in this bar), by their place on a US keyboard; a muted loop can be heard with Hear the note, and nothing is played while the band runs, something records or a tune is on there; picking a bar takes the cursor to its first step, for the mouse too; Shift with Page up and Page down selects whole bars from the first step of one; Escape closes what is open and only then goes back to the steps, in all three views; New and Open start at the first step; no key reaches the song behind an open window. Asked and not answered: should the line of the cursor say "beat 2.3" in place of "step 2.3", as speech does? Three blind runs could do every task. Nobody has tried it with a real screen reader.
- 2026-12-25: Picks of lane/hang-trace and lane/heap, taken by the main session and open for the owner: the wait for the temperature sensor ends after 1 ms and the sensor then rests for 60 calls; what a crash leaves is shown to anybody on the network, places in the code and names of tasks only; with all six places for pages taken, a new page replaces one that has taken no data for 2 s; esp_lcd of ESP-IDF is left out of every image, since the compiler crashes on it now and then.
- 2026-12-25: More picks of lane/reader-steps, taken by the main session and open for the owner: every page is told when another page opens a song and when the board has restarted; no note is changed from the moment another page has opened a song until a second after that was told, and in the Tracker while the song is still being read; after a restart the page names the copy under File that has unsaved changes; the copies there are called older and newer.
- 2026-12-26: Last picks of lane/reader-steps, taken by the main session and open for the owner: after another page has opened a song everything that changes it waits until a second after that was told and after the last key that was refused, except Tempo, Beats in a bar, Mute, Only, Play, Stop and Save; Record always ends a take; a page in a hidden tab tells it when it is seen again. A blind run could do every task. Left is what docs/plan.md says under the review of b0550ec.

## Hardware v0.1 draft board (see hardware/README.md)

Draft only, not the final device. The pin map below is what the SID on the bench uses too.

Pin map, RP2350-Zero GPIO:
- GP0 UART TX (module transmit), GP1 UART RX
- GP2 BUSY/IRQ to host
- GP4 I2C0 SDA, GP5 I2C0 SCL (4.7k pull-ups to 3V3 on the board). Not used by the firmware yet.
- GP9 I2S BCLK, GP10 I2S LRCLK, GP11 I2S DIN to the amp. LRCLK must be BCLK + 1 for the PIO I2S program.
- GP16 onboard WS2812 status LED
- Free: GP3, GP6 to GP8, GP12 to GP15, GP26 to GP29 (GP26 to GP29 are ADC capable; a volume pot was discussed, not decided)

Power:
- 5V from the Zero's USB-C, or from the host header through a B5819W Schottky (D1) so host 5V cannot back-feed USB.
- The amp breakout runs from 5V. A 4 ohm speaker at full output pulls roughly 0.7 A from 5V.
- Qwiic 3V3 goes through solder jumper SJ1, open by default, so the host's 3V3 is not tied to the Zero's regulator.

The wires of the SID on the bench are in hardware/test_module/README.md.

The board files are generated: edit `hardware/tools/gen_quantumsid.py`, run it, then run `preview.py` and `sch_preview.py` and look at both PNGs before committing. Never hand-edit the .sch/.brd/.lbr.

## Firmware plan

- Toolchain: pico-sdk 2.1.1 (BSD-3), built by firmware/build.py with the ARM GCC, CMake and Ninja that PlatformIO installs. TinyUSB (MIT) serves the USB serial console. USB mass storage is planned, not built.
- I2S out is our own PIO and DMA code, modelled on pico_audio_i2s in pico-extras (BSD-3). pico-extras itself is not used.
- Clock: 150 MHz, the stock speed. Raise it only if `status` on a real board shows the need, which the demo tune at 31% does not (`kSysClockHz` in firmware/src/board_config.h).
- SID engine: either fork the SIDKick-pico engine (GPLv3, extended reSID 0.16 plus parts of reSID 1.0, measured 6581 filter curves) or build on reSID / reSIDfp (GPL-2+). Decided 2026-12-19: SIDKick's reSID 0.16, because of the 6581 filter work. Imported files keep their headers and live in third_party/resid16.
- Player: 6502 emulation plus a PSID loader running each tune's init and play routines on the correct timer. RSID tunes are accepted and tried, but those that need full C64 timing are out of scope for v1. Tunes come over the serial link into RAM, one at a time.
- Audio: I2S at 44.1 kHz, 16 bits, the same sample on both channels. The MAX98357A does not support 11.025, 12, 22.05 or 24 kHz.
- Music plus effects, planned and not in protocol 1: single emulated SID by default, effects steal voice 3 the way C64 games did; a second emulated SID dedicated to effects is an option if CPU allows.
- Pause stops the emulated C64 and SID where they are, and resume goes on from there. Nothing has to be restored.
- Volume in the engine (sample scaling, 180 of 255 after power-up) plus the SID's own $D418 master volume.
- Host commands over UART, protocol 1 in docs/protocol.md. An I2C slave with the same commands is planned.

## Open questions of the owner

Not decided. Do not settle them in code.

- The main board's hotspot is open and never goes off, so anyone in range can always install firmware on it and could read a saved Wi-Fi password. The one of the SID is on only for setup and when the home Wi-Fi is gone, with the same risk while it is. Allowed for now, the owner may lock it down later (2026-12-19). Suggested: a password on the main board's hotspot before others use the project.
- The home Wi-Fi password crosses the open network unencrypted when it is typed during setup. This follows from the open network and plain HTTP (noted 2026-12-19).
- A looping tune plays its intro and one pass, then the next one starts. Some take only 8 s. Suggested: repeat short ones for about a minute.
- The setup screen for Wi-Fi comes back on every visit without a saved network. Suggested: remember that it was skipped.
- Does the case of an instrument still get a switch for Solo and Band, now that Add and Remove on the main board do it?
- What are the goals of the band, in order? The list at the top is for the SID only.

## Open items and unverified facts

- USB devices at the main board, from reading ESP-IDF 5.4.0, not tested: 8 host channels, a hub takes 2, a MIDI device with both directions 3, so two devices on a hub with the stock driver. Hub support is off in our build today. More devices could go into the ports of the instruments, if those pass on what is played there.
- The owner's piano takes MIDI over USB, model not known yet. He also has pads to connect.
- RP2350-Zero 5V pin is USB VBUS: confirmed from Waveshare's schematic 2026-12-19 (genuine board; clones not checked).
- Flash size: settled for the owner's board, `status` reads 4096 KB, ID 856016 (2026-12-19). Waveshare's schematic shows a W25Q16 (2 MB), so other boards may have less. The firmware stays linked for 2 MB for now. Decide that when sizing the tune storage.
- Check the clone amp breakout pin order (assumed LRC, BCLK, DIN, GAIN, SD, GND, VIN from the top) and its outline (drawn at Adafruit's 17.8 x 19.4 mm).
- Check the RP2350-Zero clone pinout against Waveshare's before ordering boards.
- Board is not routed yet: autoroute or hand-route in Fusion, then DRC against JLCPCB 2-layer rules.
- Source Location URL on the silkscreen: suggested, not decided.
- USBSID-Pico firmware is GPL-2.0; if that is 2.0-only it cannot be merged with GPLv3 code. Take ideas from it, not code, unless confirmed.

## Licensing rules for contributors (including Claude)

- New firmware, host and tool code: GPLv3 or later, header `SPDX-License-Identifier: GPL-3.0-or-later`.
- Anything under `hardware/` (design files and the generator that produces them): CERN-OHL-S-2.0, header `SPDX-License-Identifier: CERN-OHL-S-2.0`.
- Never copy SIDKick-pico or USBSID-Pico PCB designs: their hardware is CC BY-NC-ND 4.0 (USBSID v1.5) or similar non-commercial, no-derivatives terms.
- Keep upstream license lines and notices exactly as they are in any imported code.
- Copyright, license, author and credit lines in our files name Robert Mech alone. Claude, Anthropic and any other AI are banned from every one of them, and from commits, PRs, release notes and READMEs. No exceptions (owner, 2026-12-19).

## Working rules (owner's standing rules, apply in every session and every lane)

Talking to the owner:
- Conversational, like one engineer to another. Bottom line first: is action needed, and what does it cost.
- Shortest answer that works. No recaps, no mansplaining, no flattery.
- A question gets an answer, not code. "Do it", "go", "build it" get built.
- Options come with costs and a pick. A best-practice call just gets made.
- About 70 percent sure the owner would agree: do it and say so. Less than that: ask, in a pop-up. Anything that changes what the product does is always asked, before it is built.
- Report what was measured and what was inferred as separate things. Before naming a cause, run the one command that could prove it wrong.
- Check technical claims against a primary source. Mark anything unverified.

Who does the work:
- The main session takes requests, writes specs and briefs, routes findings and decides. It does not write code, run builds or flash boards as a matter of course.
- Code is written by lanes (subagents): `core`, `firmware`, `host`. A `reviewer` owns nothing and only reports.
- Every lane gets its own worktree, created at the intended commit, with the path and hash in the brief. No lane works in the shared checkout.
- A brief has: what is settled, measured facts apart from guesses, known traps, what not to do and why, the report's length and shape (always including what was found and not fixed), and these house rules.
- A lane owns its files and fixes what it finds in them in the same pass.
- Batch the work. One full brief beats a run of small follow-ups, and a fresh agent beats resuming an old one for a new job.
- Lanes send a line at each milestone and at once when blocked. Nobody polls.
- What a lane learns the hard way goes into a .md in the same change, not only into its report.

Gates:
- Nothing is committed to main without a review of the diff by someone other than its author. Reviews are timeboxed to 20 minutes or 150K tokens and then report what they have.
- The exact set is built from a clean worktree before it is committed. A half-landed set compiles fine in the tree that wrote it. Every image is built, not only the ones the change is for: host/esp32-web (esp32s3, mainboard), host/synth-unit (esp32, esp32s3) and host/midi-unit, since they share code. On 2026-12-20 a change to the shared usb_midi.cpp broke the synth's esp32s3 image on main, unseen, because only host/esp32-web was built.
- The main session may flash the test module's two boards, the RP2350-Zero and the ESP32-S3, without asking each time (owner, 2026-12-19). Only these two, and the second ESP32-S3 that the owner added as main board on 2026-12-20, once it has been identified when plugged in, and the ESP32-S3 camera board he added for the MIDI bridge the same day. Only committed and reviewed code. Any other hardware needs the owner's OK. Lanes never flash.
- Before any flash, identify the board by its USB ID, and the ESP32 also by its chip and flash size. The bench PC has other ESP32 boards on it. Never open a port that has not been identified, and do not list those other devices in the repo. Keep the `firmware.elf` of every image that is flashed: without it the trace of a crash can not be read (tools/crash/README.md).
- Each finished step goes onto the bench boards as soon as it is reviewed (owner, 2026-12-20). Before a flash, look whether a board is being played. Afterwards say what is new and what to try.
- Builds and PC-side tests run without asking.
- Small checks on the boards go into a test script that the owner runs in his browser (owner, 2026-12-21). It asks him what it cannot measure, records the answers and the measured values, and the main session reads the results afterwards. He answers questions there.
- The bench PC has 16 cores, 32 logical processors and 128 GB of RAM (owner, 2026-12-21). Run the image builds, the suites and the planted bugs in parallel, each in a folder of its own, since a plant changes the source it runs on. One full plant run took 9 hours one at a time.
- Never run the PC at 100% (owner, 2026-12-21: "youre fine to use what I have but you have to save some for me"). All sessions and lanes together use at most 75%, 24 logical processors. The main session splits that among the lanes that run, 4 each with six running: at most 4 test, plant or fuzzer processes at once, and one image build at a time with `pio run --jobs 4`. Where data is needed that a command here cannot get, write a script for the owner to run.
- Page tests run in Brave, never Edge (owner, 2026-12-20): headless, always with `--mute-audio` (a headless Brave plays the metronome on the owner's speakers, heard twice on 2026-12-22), with its own profile in `.claude/scratch/`, against a mock server on the same PC. Close only the browser you started, by its own process, and leave the owner's own windows alone.
- The owner runs a helper in his own window (owner, 2026-12-21: "you can use a semaphore file to write what you need to stop a process you start and reconnect the wifi"). A request is a JSON file in .claude/scratch/helper/inbox, written as .tmp and renamed, and the answer comes in outbox. It stops only Brave or Python processes whose command line points into the dev folder, by pid, and joins only the band's hotspot, on a free adapter. Its watch rejoins the hotspot after a restart of the main board. Ask it to stop only a process you started yourself or one the owner named, and only a headless Brave with its profile in the dev folder or a Python test or mock script: never a flash, pio, esptool or debugger, and never a pid you have not seen in its "list" answer first. The quick version checks no more than that the dev path is in the command line. A quick version is in .claude/scratch/helper/helper.ps1, the reviewed one comes as tools/helper.
- A change to a page also gets a run by the blind QA (owner, 2026-12-23): a reviewer who gets no picture, no style sheet and no source, only what a screen reader would say and the keys to press, and has to do the task the change is for. It is an agent with a tool and not a person: it finds what is missing or can not be reached, not how it sounds or whether it is pleasant. A person who uses a screen reader has the last word once there is one. A tester who meets a refusal of the guard stops there and reports it, and leaves its mock server running: the main session has it stopped by the owner's helper (2026-12-25).
- A new check must be seen to fail against the bug it is for.

Refusals:
- Quote a refusal word for word. "guard: refused" is the owner's guard.
- Never route around one. Report it and leave it to the owner. Software installs are the owner's.

Where files go:
- Write nothing outside the owner's development folder, temp folders included, even where the guard allows it (owner, 2026-12-19). Scratch work, test builds and screenshots go in `.claude/scratch/` in the main checkout, which git ignores.

Git and identity:
- Commit as `Robert Mech <QuantumGithub@pm.me>`, set in the repo's local git config. No co-author trailer, no "Generated with" line, in commits or PRs.
- Stage files by name, never `git add -A` or `git commit -a`. Check `git status` before every commit.
- Push to main once a set is reviewed and the clean build passes (owner, 2026-12-19). Do not let reviewed work pile up unpushed.
- Tags, releases, force pushes and history rewrites: the owner decides each time.
- Only the main session commits to main and pushes. Lanes commit on their own branch.
- Tags: x.0.0 breaking, x.y.0 features, x.y.z fixes. Every tag gets a changelog entry and the README points at it.
- This repo is public: no real IPs, MACs, host names, local paths, passwords or names of services the owner uses. Use placeholders (192.168.1.x, example.com).

Engineering:
- Queue new feature ideas in docs/plan.md and ask before starting them.
- Read existing code and prior art (SIDKick-pico, USBSID-Pico, pico-extras examples) before writing a module. When hardware or a library misbehaves, copy how the vendor's working examples drive it.
- Measure, don't assume: memory, stack, timing and sizes before and after a change.
- Treat every host command, uploaded file and web request as hostile: check every length and index, bound every buffer and loop.
- Update README files in the same change as the code.

Style:
- No em dashes anywhere (code, comments, docs, commits, reports). No bold in docs. Bullets over numbered lists. Metric units first.
- Code listings and files get a header: filename, description, complete/partial status, required libraries, copyright and SPDX line.
- Schematics must be human-readable: every connection a visible wire, junction dots at joins, standard GND/+5V/+3V3 supply symbols, symbol pins ordered so wires run straight, short notes for non-obvious choices, never label-only wiring. Render the preview and look at it before delivering.
- Diagrams follow the look of hardware/test_module/wiring.png by default: white background, large title with one plain line under it, boards drawn as seen from above in their own dark colour with the pin names as printed, pins in use lit yellow and unused ones grey, one colour per wire with right-angle runs, a white gap where wires cross and a number in a circle on each wire, and below it a numbered list with the colour names and a red "Do not connect" list. New ones reuse hardware/tools/gen_test_wiring.py as the starting point. Exception: the architecture pictures in docs/architecture stay dark until the owner decides otherwise (asked 2026-12-19).
