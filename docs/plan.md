# Build plan and queue

Applies to versions: before the first release. Updated 2026-12-20.

## Done: first build

Written, builds and passes its PC tests. First run on real boards on 2026-12-19, see bring-up below.

- `common/` protocol framing, instrument and part tables, shared by both ends.
- `engine/` portable engine: 6502, PSID player, SID register handling, instrument player, built-in demo tune. 112 factory sounds in `common/`.
- `third_party/resid16` SID emulation imported from SIDKick-pico.
- `firmware/` RP2350 image: I2S out, UART link, USB serial console, status LED.
- `host/esp32-web/` ESP32-S3 image: Wi-Fi, web page, tune library, USB MIDI host, UART link.
- `tests/` PC tests for `common/` and `engine/`. They need g++ on the PATH.

## Done: MIDI mapping (asked for by the owner 2026-12-19)

Part of `host/esp32-web/`. Passes its PC tests, not yet tried with a real keyboard. What it does, as it was asked for:

- Sources: controllers, keys and pads, aftertouch, pitch bend, mod wheel.
- Targets: every sound setting of each part, output volume, chip model, 6581 filter curve, transpose, octave up and down, preset next, previous or a fixed one, part on and off, and the player: play, pause, stop, next, previous, next song.
- Map from where the control is: click the knob icon beside any slider or button on the page, then move the knob. The Knobs tab and the MIDI page list all mappings and can edit them. Until 2026-12-19 there was a Learn mode for the whole page instead.
- Each mapping has a lowest and highest value, and can run backwards. Buttons are press or toggle. A knob takes over only once it passes the current value, so a sound does not jump when a preset changes.
- Mappings belong to a keyboard profile. A profile is found again by USB vendor and product number, and loads when that keyboard is plugged in. Name, duplicate, reset, export and import as a file. An unknown keyboard starts with the standard profile.
- The goal in the owner's words: any MIDI keyboard becomes a SID synth. Plug it in and play, with no page open. The profile also keeps the sounds and the key split last used with that keyboard.
- Standard profile: mod wheel and aftertouch give vibrato, pitch bend bends, pedal sustains, controllers 7, 71 and 74 as in the protocol.
- Per-key aftertouch counts as whole-keyboard aftertouch for now: the hardest pressed key sets the value.

## Done: Sounds page that is pleasant to use (asked for by the owner 2026-12-19)

Passes its PC tests, not yet tried on the boards.

- A list of all sounds with a search, filters for the kind and for chords, and the number of notes on every row. It replaces two drop-downs.
- A demo on every row, played by the ESP32.
- How many notes can sound together and why, in words, with the two settings that change it next to it.
- The three live scopes of the Player, on this page too.
- Eight poly synths, 112 factory sounds in all.
- Help behind an i in a circle, and a line about what every built-in sound is like.
- The list folds away as a whole, with a key on the page or B on the computer keyboard. The live view with the filter takes its room, and the page remembers it (2026-12-19).
- A Filter tab beside the list: the filter as set and as it is now, with a point to drag (2026-12-19).
- A Stats tab: load, temperature, memory and more of both boards, with what is wrong on top (2026-12-19). Needs new firmware on both. The temperatures and the loads of the ESP32's cores have not been read on a board yet.
- The list is one tab of a panel now, and Knobs another: everything the keyboard does, with its value, lit while it moves (2026-12-19).

Ideas from this job, not asked for yet:

- Favourites, kept on the board.
- Next and previous sound on a MIDI button go through all sounds. They could follow the filter on the page.
- Compare: one key that switches between the changed sound and the saved one.
- A demo of the sound with its unsaved changes.
- Take away Duplicate. It does the same as Save as, only the suggested name differs.
- Show on the piano which keys suit the loaded sound. The numbers are in `help.js` already.

## Started: the band (approved by the owner 2026-12-20)

What it is: [band.md](band.md). First version of the main board, passes its PC tests, also against the real code of the SID unit. Not measured between two boards.

- Works on the PC: units join, are remembered, go away and come back. The keyboard plays the chosen one, and knobs can stay put on any. Clock, tempo, tap and bar counter. Tunes, volume and mute where a unit tells them.
- To measure: delay and lost messages at the distance of a stage, the slowest key with the page open, and how many devices the hotspot takes.
- The SID unit tells 253 settings, so that the main board reaches its volume, tune voices, chip and the whole sound editor. The voices of a tune that are off are remembered for each song. The keyboard at the main board gets a profile on the unit. Passes its PC tests, not tried between two boards.
- Not started: looper, tracker, other kinds of units.

## Done: the length of every tune (asked for by the owner 2026-12-20)

Passes its PC tests, not yet on the boards. Needs new firmware on the ESP32 only.

- The board runs each tune silently in the background and finds out when it loops or stops. The deck and the list show the length.
- The fixed time under Playlist is only for tunes without one. A length can be typed in for each song.
- To measure on the board: how long a song and the whole library take (`/api/stats`, `lengths`), and "Slowest key" under Settings while it works.

## Next: bring-up on hardware

The steps and the numbers measured so far are in [firmware/README.md](../firmware/README.md), under "Flash and first sound".

Done 2026-12-19:

- Both boards flashed and started. Test tone and demo tune heard from the speaker.
- Load with the demo on the 8580, about 20 seconds: 31% on average, 54% at worst, no underruns. 150 MHz is enough for that.
- The serial link works in both directions. ESP32 to Zero: 150 frames without an error.
- The ESP32 starts its own network and has its tune storage ready.
- Startup volume raised from 96 to 180, because 96 was very quiet.
- The web page is in use. 24 tunes uploaded from it, kept through two firmware updates over USB, and they play.
- The 8 poly synths with chords of 3 notes: 27 to 31% load on average, 36% at worst, on the 8580 and the 6581, no underruns.
- Demos of sounds, started through the web requests, play, stop and leave the owner's setup as it was.
- The hotspot is open and answers the test addresses of Android, Apple and Windows as designed, asked with curl. A PC on it with one adapter keeps its internet on another.

Still to do, in this order:

- Joining a Wi-Fi network from the page.
- A MIDI keyboard.
- Filter sweeps by ear, on the 8580 and the 6581.
- Crash handling, the load of Reed Organ with three notes, and the demo timed over a full minute.

## Next: try the Wi-Fi setup that opens by itself

Asked for by the owner and built 2026-12-19, not tried with real phones. Joining the board's own network, which has no password, opens the Wi-Fi choice by itself (a captive portal). How it works is in [host/esp32-web/README.md](../host/esp32-web/README.md), under "First connection" and "Things learned the hard way".

To try on real devices: an iPhone, a Samsung, another Android phone, a tablet and a Windows PC. For each:

- Does the page open by itself, and does the list of networks fill?
- Does the page survive the moment the board joins, and can the new address be read?
- If it does not open: what does the phone say, and is Private DNS set to a fixed provider? The board only answers a list of known names, so an unlisted one is another reason.
- A Windows PC with the internet on another adapter: does it stay online, do web sites open as before, and does the browser open only once?
- With the router off and a phone left on the board's network, page closed: does the board return to the home Wi-Fi within about 6 minutes of the router coming back?

Then play a tune and a keyboard while a phone joins, and look at "Slowest key" under Settings.

## Queued, ask before starting

- Drum loops started from a keyboard button, playing along with live notes. Needs a sequencer in the engine and a rule for sharing three voices.
- Tracker support. Check FOSS trackers and their formats and licenses first (GoatTracker, SID-Wizard, CheeseCutter).
- Per-key touch: polyphonic aftertouch and MPE moving one voice and not the whole sound. Needs engine work. Whole-keyboard aftertouch is in the MIDI mapping job above.
- Engine additions that would help the imitated instruments most: volume wobble (vibraphone, tremolo strings), oscillators that keep a fixed pitch (bagpipe drones), a level for each oscillator, attack steps on oscillators 2 and 3, vibrato that fades in. Noted 2026-12-19.
- Sound effects over a playing tune. A stated goal, not in protocol 1. The plan is that an effect takes voice 3.
- Second emulated SID for 6 voices. Measure CPU load with one first.
- Chained modules for more voices. The protocol already carries a SID index.
- Tunes in the module's own flash over USB mass storage.
- I2C slave with the same messages.
- Keys borrowing voices from a running tune instead of stopping it. Offered 2026-12-19; the owner chose stopping.
- Ready-made firmware files. Before any are offered: add a list of the third-party code in them with the licence texts, and settle how ESP-IDF's Wi-Fi libraries, which come as binaries without source, fit with the GPL.

## For the final PCB

- Series resistors on the UART and BUSY lines. Without them a powered board feeds current into an unpowered one through the signal pins (2026-12-19, inferred). On the test module, power both boards at about the same time once wires 7 to 9 are on.
- Keep tune storage out of the last 4 KB of flash. The errata RP2350-E10 block in the UF2 may overwrite it on A2 chips (inferred).
