# Synth unit

An ESP32-S3 as a synth of its own: DX7 style FM, analog style sounds, a piano, a plucked string and drums, played from a USB MIDI keyboard. The sound comes from [AMY](https://github.com/shorepine/amy).

Status: prototype, to hear whether it is good enough and to measure how many notes it holds. It builds and its sounds pass the PC tests. It has not run on a board yet. No radio, no web page and no updates over the air, those come with the base that all units share ([docs/band.md](../../docs/band.md)).

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../../LICENSE`.

## Wiring

ESP32-S3 N16R8 board with two USB-C ports, and a MAX98357A amplifier breakout.

| Amplifier | ESP32-S3 |
|---|---|
| VIN | 5V |
| GND | GND |
| BCLK | GPIO 4 |
| LRC | GPIO 5 |
| DIN | GPIO 6 |
| GAIN, SD | open |

- Speaker, 4 ohm, on the terminal of the breakout.
- Keyboard on the port marked USB, the computer on the one marked COM.
- Both channels carry the same signal, 44.1 kHz.
- The light on GPIO 48 is dim blue when idle. It flashes with every note and glows as loud as it sounds: low keys amber, the middle green, high ones blue. Red is for errors.

## Build

Needs PlatformIO and the AMY submodule: `git submodule update --init third_party/amy`.

    cd host/synth-unit
    pio run                 the image with our own sounds
    pio run -e bench        with AMY's own sounds too, to compare. Never publish this one, see Licences

After a change to a `CMakeLists.txt` in `components/`, delete `.pio/build`: PlatformIO does not notice it.

Sizes, built 2026-12-20 with ESP-IDF 5.4.0:

| | `esp32s3` | `bench` |
|---|---|---|
| Image, of 2048 KB | 538 KB | 775 KB |
| Internal RAM for variables, besides 80 KB of code | 33 KB | 33 KB |
| PSRAM for code and tables | 435 KB | 671 KB |

On top of that come 44 KB of internal RAM for the stacks of the two audio tasks and the player, and what AMY allocates while it runs. That can only be read on the board: `status` shows what is left.

## Console

COM port, 115200 baud, one command a line.

| Command | What it does |
|---|---|
| `help` | the list |
| `list` | all sounds with their numbers |
| `sound N` | choose one. A program change from the keyboard does the same |
| `demo [N]` | play the piece of a sound |
| `stop` | silence at once. Also ends a demo or a load test |
| `volume N` | 0 to 100, 45 after the start. 0 is true silence |
| `voices N` | notes at once, 1 to 32 |
| `load [N or all] [most]` | load test of one sound or all of them, up to `most` notes |
| `status` | load of each core, missed blocks, free memory, keyboard |
| `patch N` | `bench` only: one of AMY's own, 0 to 127 Juno, 128 to 255 DX7, 256 piano |

A line may have 80 characters. Every number is checked, and a wrong one changes nothing.

The load test holds 1, 2, 3 and so on notes for half a second each, until a block comes too late. It works at `volume 0`. For each step it prints the load of both cores, the average and the worst time of a block against the 5804 us there are, the blocks missed while the notes were held, and those missed as they started. With all 16 sounds and 32 notes it takes about 4 minutes. Drums fade within the half second, so their figures are lower than a busy beat.

## Playing

- Notes with velocity, pitch bend over two semitones, sustain pedal (controller 64).
- Mod wheel: vibrato. Controller 74: brightness, for the analog sounds and the plucked string. Controllers 7 and 11: volume.
- All channels play the same sound. A key ends a demo.
- The lowest key of MIDI, number 0, does not exist in AMY. Keys under 33 play an octave up with the plucked string, which AMY cannot tune lower.

## How it is built

- `main/synth.h` is the interface: notes, bend, controllers, sustain, sounds, voices, volume, demo, load. Radio, page and looper need no other file. Calls are safe from any task and return at once.
- `main/synth.cpp` is the one task that talks to the engine. It also plays the demos, runs the load test and moves the light.
- `main/engine.cpp` is everything that knows AMY. It runs on a PC too.
- `main/audio.cpp` renders on both cores, like AMY's own loop, and measures. Three blocks wait in front of the amplifier, 17 ms.
- `tools/gen_sounds.py` has the sounds in readable units and writes `main/sound_table.cpp`.
- `main/midi_in.cpp` connects the USB MIDI host. That one, `text.cpp` and `status_light.cpp` are built from `../esp32-web/main` as they are. They need `app::changed()` and three functions of `midi.h` from us. If those change there, this build breaks.

Found on the way:

- AMY loads a sound in some 50 to 70 ms on this chip, says its source. The output is muted for that long.
- AMY's `RESET_ALL_NOTES` silences at once, but afterwards the piano and the plucked string stay silent on the voices it cut off. `stop` loads the sound again for that reason.
- AMY deals its voices to both cores only when its `multicore` setting is on when a sound is loaded. Otherwise all notes land on one core.
- PlatformIO drops an `-include` that is set for a single file, which is why `patches_empty.c` exists.

## Tests

    python host/synth-unit/tests/run.py OUTPUT [--upstream] [--bugs] [--levels]

Needs gcc and g++. It plays the demo of every sound into `OUTPUT/wav` with the engine of the firmware, and then checks every key from 24 to 96 for silence and clipping, the pitch from 36 to 84, the pedal, that all notes end, and that stop stops. The console parser gets right lines, wrong ones and 300000 random ones. `--bugs` plants a bug for the checks of pitch, pedal, ending and parser and wants to see each found. `--levels` evens out the loudness.

The tests say that nothing is broken, not that it sounds good. That takes ears.

## Licences

| Part | Licence | In our repository and image |
|---|---|---|
| AMY, the code | MIT, Copyright (c) 2022 Brian Whitman and Daniel PW Ellis | yes, as a submodule at release 1.2.226, unmodified |
| AMY's piano | made from the piano recordings of the University of Iowa Electronic Music Studios, which may be used "for any projects, without restrictions" | yes |
| Our 15 other sounds, the demos | GPL-3.0-or-later, made for this project | yes |
| AMY's Juno patches, 0 to 127 | none stated. Factory patches of the Roland Juno-106 | no, `bench` only |
| AMY's DX7 patches, 128 to 255 | none stated. Names of the Yamaha factory voices | no, `bench` only |
| AMY's 808 samples and wavetables | none stated | no, `bench` only |
| AMY's gamma9001 drum banks | none stated, some taken from commercial products | no, in neither image |

The submodule is a pointer to AMY's own repository, so none of the doubtful files are copied into ours. The default build leaves them out with AMY's `AMY_NO_BUILTIN_PCM` and with `components/amy/patches_empty.c`.
