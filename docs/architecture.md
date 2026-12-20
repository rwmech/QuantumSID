# How QuantumSID fits together

Applies to versions: before the first release. Updated 2026-12-20.

This page is about the inside of the boards: first the SID, then the main board. What the band is and how its boards work together is in [band.md](band.md).

The SID has two chips. The RP2350-Zero is the sound module: it makes every sound. The ESP32-S3 is its host: it runs the web page, keeps the tunes and reads the keyboard. They talk over one serial link, and that link is the only thing between them. All of this runs on real boards, with the web page and a MIDI keyboard in use.

A few words that come up:

- SID: the sound chip of the Commodore 64. It has three voices and one filter. Two versions, 6581 and 8580, sound a little different.
- .sid file: a small C64 program that plays a tune. It is not a recording, so something has to run it.
- Host: whatever sends commands to the module. Here an ESP32-S3, but any board with a serial port will do.
- UART: a plain serial link, one wire each way.
- I2S: three wires that carry finished sound, as numbers, to the amplifier.
- Core: one of the two processors inside each chip. Both cores run at the same time.

Click a picture for the sharp version. In the pictures a solid box is code that is in the repository. A dashed box with a pencil would be a part that is still being written; right now there are none.

The pictures are from before the band. What they do not show yet:

- The radio. The ESP32-S3 of the SID can be played by a main board over ESP-NOW, beside its own keyboard.
- The light on the ESP32 board.
- The main board, and the synth.
- The line at the bottom, "On real boards only sound and link are tested", is out of date. The page, the tunes and a keyboard are in use on them.

## What runs where

[![The host side on the left, the sound module on the right, and the serial link that joins them](architecture/overview.png)](architecture/overview.svg)

- The orange frame is the sound module. Swap everything to its left for your own project and the module stays the same.
- The module holds one tune at a time in its memory, plus the built-in demo. The tune library is on the ESP32.
- There is one SID. A tune or the keyboard uses it, never both, and a key press stops the tune.

## Inside the RP2350-Zero

[![Core 0 reads messages, core 1 makes the sound, and two queues join them](architecture/rp2350.png)](architecture/rp2350.svg)

- Core 0 talks to the outside. Core 1 only makes sound. They hand each other messages through two queues, so neither has to wait.
- `engine/` holds the music code and `firmware/src/` the code that knows about the board. The engine also builds on a PC, where `tests/` checks it.
- The SID itself is reSID, imported into `third_party/resid16/`.

## Inside the ESP32-S3

[![Core 0 runs the web page, the library and the settings. Core 1 carries keys from USB to the serial link](architecture/esp32.png)](architecture/esp32.svg)

- Core 0 does the jobs that may take a moment: Wi-Fi, the web page, reading flash.
- Core 1 carries keys from the USB port to the serial link, so a busy web page does not hold up a note.
- A .sid file does not say how long it plays. Core 0 runs each tune silently, with the same small C64 the module has, and notes when it repeats or stops. It does that when there is nothing else to do, and waits while a key is held.
- In a band, the radio is one more player beside the USB keyboard and the web pages. Its task runs on core 1 too, so a key from the main board does not wait for the web page either. It is in `band_radio.cpp`, `band_unit.cpp` and `unit.cpp` in `host/esp32-web/main/`.
- What you teach a knob is kept in a profile for that keyboard, with its sounds and key split. It comes back when you plug the keyboard in.

## Follow the signal

### You press play on a tune

[![From the play button through the ESP32 and the module to the speaker, in eight steps](architecture/follow-play.png)](architecture/follow-play.svg)

The whole file goes to the module first. From then on the module plays by itself.

### You press a key on the MIDI keyboard

[![From a key through the ESP32 and the module to the speaker, in seven steps](architecture/follow-key.png)](architecture/follow-key.svg)

If a tune is playing or paused, the first key stops it and the page says so.

### You move a slider in the sound editor

[![From a slider through the ESP32 and the module to the speaker, in seven steps](architecture/follow-slider.png)](architecture/follow-slider.svg)

The ESP32 sends the whole sound each time, not only the part you changed. If messages pile up, only the newest is sent.

## What both chips share

[![The common folder in the middle, with what each chip uses it for](architecture/shared.png)](architecture/shared.svg)

Change a message in `common/` and both chips need a new build. [protocol.md](protocol.md) describes every message.

## Every part and where it lives

<!-- parts: written by docs/tools/gen_architecture.py -->

On the ESP32-S3, the example host:

| Part | What it does | Where to change it | State |
|---|---|---|---|
| Web page | player, sound editor, MIDI setup, settings | `host/esp32-web/web/` | in the repo |
| Wi-Fi | its own hotspot, or joins your network | `host/esp32-web/main/` | in the repo |
| Web server | serves the page and passes on what you click | `host/esp32-web/main/` | in the repo |
| Tune library | keeps your .sid files in the ESP32's flash | `host/esp32-web/main/` | in the repo |
| Tune lengths | runs each tune silently to find out how long it is | `host/esp32-web/main/` | in the repo |
| Playlist | sends a tune to the module, next, shuffle, repeat | `host/esp32-web/main/` | in the repo |
| Sound bank | ready-made sounds and your own, sent to the module | `host/esp32-web/main/` | in the repo |
| USB keyboard driver | finds the MIDI keyboard and reads it | `host/esp32-web/main/` | in the repo |
| Keyboard rules | channel, transpose, what each knob does, learning | `host/esp32-web/main/` | in the repo |
| Keyboard profiles | keeps the knobs, sounds and split of each keyboard | `host/esp32-web/main/` | in the repo |
| Settings | volume, chip type and the rest, kept after power-off | `host/esp32-web/main/` | in the repo |
| Serial link | packs messages, waits for answers, tries again | `host/esp32-web/main/` | in the repo |
| Start-up | starts all of the above in order | `host/esp32-web/main/` | in the repo |

On the RP2350, the sound module:

| Part | What it does | Where to change it | State |
|---|---|---|---|
| Message reader | collects bytes from the serial wire, drops damaged messages | `firmware/src/` | in the repo |
| USB text console | type test commands from a PC | `firmware/src/` | in the repo |
| Status light | shows idle, playing or a fault | `firmware/src/` | in the repo |
| Crash guard | goes silent, notes the cause, restarts | `firmware/src/` | in the repo |
| Command desk | carries out each message, decides who has the SID | `engine/` | in the repo |
| Tune player | a small C64 in software that runs the .sid file | `engine/` | in the repo |
| Demo tune | built in, plays without any host | `engine/` | in the repo |
| Keyboard synth | turns notes and a sound into SID settings | `engine/` | in the repo |
| SID chip | the C64 sound chip in software: 3 voices and a filter | `third_party/resid16/` | in the repo |
| Block maker | cuts the sound into short blocks, adds the test tone | `firmware/src/` | in the repo |
| Sound output | feeds the blocks to the amplifier without a gap | `firmware/src/` | in the repo |

Shared by both:

| Part | What it does | Where to change it | State |
|---|---|---|---|
| Message list | the number and shape of every message | `common/` | in the repo |
| Packing and checksum | marks where a message ends and if it is damaged | `common/` | in the repo |
| Sound tables | every setting of a sound, its name and its limits | `common/` | in the repo |
| Factory sounds | piano, brass, bass and the others | `common/` | in the repo |

<!-- end of parts -->

## The main board of a band

A second ESP32-S3 with a firmware of its own, built from the same project with `pio run -e mainboard`. No picture yet. It plays the instruments by radio and has no sound module. It starts on a real board and its page answers. It has played an instrument on a PC only (2026-12-20).

- From `host/esp32-web/main/` it takes Wi-Fi, web server, USB keyboard, settings, updates, light and the radio. Its own part is in `host/esp32-web/main_board/` and its page in `host/esp32-web/web_main/`.
- Core 1 reads the keyboard, decides which unit gets a key and gives it to the radio. Core 0 runs the Wi-Fi and the page, as on the SID unit.
- The instruments are on its hotspot. Keys, knobs and beats go by ESP-NOW, the pages of the instruments over the same hotspot.
- More: [band.md](band.md), [band-protocol.md](band-protocol.md) and [its README](../host/esp32-web/main_board/README.md).

## Not in the pictures

Ideas for the SID that are in the queue. None has been started, and [plan.md](plan.md) has the details:

- sound effects over a playing tune
- drum loops
- a second SID for six voices
- tunes in the module's own flash, copied over USB
- commands over I2C

## Keeping the pictures right

The pictures are drawn by a script. Do not edit the SVG or PNG files by hand.

- Run `python docs/tools/gen_architecture.py`. It needs Python 3.7, git and an installed Brave, Chrome, Edge or Chromium. Nothing else to install, and no submodules.
- The first run can take half a minute longer, because a browser can hang on its first start with an empty profile. The script then starts it again.
- Add `--check` to compare without writing anything.
- Solid or dashed comes from git: a part is solid once all its files are committed on any local branch.
- Pins, speeds, sizes, tasks and file names are compared with the code. If one no longer agrees, the script says which and draws nothing.
- The parts and their files are listed in `docs/tools/repo_facts.py`. The layout is in `docs/tools/gen_architecture.py`.
- They stay dark until the owner decides otherwise (asked 2026-12-19). When they are drawn again, change the `TESTED` line near the top of the script, and take the list of what they do not show off this page.
