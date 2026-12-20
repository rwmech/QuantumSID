# Synth unit

An ESP32-S3 as a synth of its own: DX7 style FM, analog style sounds, a piano, a plucked string and drums, played from a USB MIDI keyboard. The sound comes from [AMY](https://github.com/shorepine/amy). It also builds for an original ESP32 without PSRAM, with fewer piano voices and no keyboard of its own, see [On an original ESP32](#on-an-original-esp32).

Status: prototype, to hear whether it is good enough and to measure how many notes it holds. It builds and its sounds pass the PC tests. It has not run on a board yet. No radio, no web page and no updates over the air, those come with the base that all units share ([docs/band.md](../../docs/band.md)).

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../../LICENSE`.

## Wiring

ESP32-S3 N16R8 board with two USB-C ports, and a MAX98357A amplifier breakout. Wire with USB unplugged.

| Amplifier | ESP32-S3 |
|---|---|
| VIN | 5V |
| GND | GND |
| BCLK | GPIO 4 |
| LRC | GPIO 5 |
| DIN | GPIO 6 |
| GAIN, SD | open |

- Before the amplifier goes on it, plug in the COM port and measure the 5V pin against GND: about 5 V. Some boards feed that pin only after a jumper is closed.
- Speaker, 4 ohm, on the terminal of the breakout. Neither of its wires may touch GND.
- The computer goes on the port marked COM, the keyboard on the one marked USB, through a USB-C to USB-A OTG adapter.
- Both channels carry the same signal, 44.1 kHz.
- The light on GPIO 48 is dim blue when idle. It flashes with every note and glows as loud as it sounds: low keys amber, the middle green, high ones blue. Red is for errors.

The keyboard needs 5 V, and on the common two-port boards the port marked USB does not give it any: a diode on the board blocks it. Source: the YD-ESP32-S3 V1.4 schematic. Other makes may differ.

- If the back of the board has pads marked USB-OTG, bridge them with solder. After that, never plug a computer or charger into the port marked USB.
- Or use an OTG Y-cable with its own 5V input. This follows from the schematic and has not been tested.
- If your board has no such pads, stop and check its schematic first.
- Either way, measure about 5 V on the keyboard side before plugging it in.
- Plug the keyboard in directly. Keyboards with a built-in hub, or a hub in between, are not supported.

## Build

Needs PlatformIO and the AMY submodule: `git submodule update --init third_party/amy`.

    cd host/synth-unit
    pio run                 the image with our own sounds, for the ESP32-S3
    pio run -e esp32        the same for an original ESP32 with 4 MB flash
    pio run -e bench        ESP32-S3 with AMY's own sounds too, to compare. Never publish this one, see Licences

What both chips share is in `sdkconfig.defaults`, what only one of them needs in `sdkconfig.defaults.esp32s3` and `sdkconfig.defaults.esp32`. ESP-IDF reads the one of the chip by itself.

After a change to a `CMakeLists.txt` in `components/`, delete `.pio/build`: PlatformIO does not notice it.

Every build ends with `tools/check_image.py`, which fails it if a path of your computer is in the image. Such a path has your user name in it. The `.elf` file beside the image still has some, so do not publish that one.

Sizes, built 2026-12-20 with ESP-IDF 5.4.0:

| | `esp32s3` | `bench` | `esp32` |
|---|---|---|---|
| Image | 538 KB of 2048 | 775 KB of 2048 | 426 KB of 1920 |
| Internal RAM for variables, besides 80 KB of code | 33 KB | 33 KB | 30 KB, besides 65 KB of code |
| PSRAM for code and tables | 434 KB | 671 KB | none, they run from flash |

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
| `volume N` | 0 to 100, 64 after the start. 0 is true silence |
| `voices N` | notes at once, 1 to 32 |
| `load [N or all] [most]` | load test of one sound or all of them, up to `most` notes |
| `status` | load of each core, missed blocks, free memory, keyboard. Also how often AMY got no memory, if it did |
| `patch N` | `bench` only: one of AMY's own, 0 to 127 Juno, 128 to 255 DX7, 256 piano |

A line may have 80 characters. Every number is checked, and a wrong one changes nothing.

The load test holds 1, 2, 3 and so on notes for half a second each, until a block comes too late. Every step starts from silence and strikes all its keys anew, each a different one, so the notes of a step are all that sounds. It works at `volume 0`. For each step it prints the load of both cores, the average and the worst time of a block against the 5804 us there are, the blocks missed while the notes were held, and those missed as they started. With all 16 sounds and 32 notes it takes up to 6 minutes. Drums fade within the half second, so their figures are lower than a busy beat.

## On an original ESP32

The `esp32` image is for the usual boards with an ESP32-WROOM-32, 4 MB flash and no PSRAM, with 30 or 38 pins. It has not run on a board yet.

| Amplifier | ESP32 |
|---|---|
| VIN | 5V, also marked VIN |
| GND | GND |
| LRC | GPIO 25 |
| BCLK | GPIO 26 |
| DIN | GPIO 27 |
| GAIN, SD | open |

- The three pins lie side by side on both kinds of board. They were chosen away from the flash (6 to 11), the pins that decide how the chip starts (0, 2, 5, 12, 15), the console (1, 3), the inputs only (34 to 39) and 16 and 17, which a WROVER needs for its PSRAM.
- There is no RGB light on these boards, so the image drives none.
- The flash is read in QIO mode at 80 MHz, as the modules of Espressif can. A board that does not start with it may need DIO: `board_build.flash_mode = dio` in `platformio.ini` and `CONFIG_ESPTOOLPY_FLASHMODE_DIO=y` in `sdkconfig.defaults.esp32`.
- The chip has no USB host, so a keyboard cannot be plugged in. It plays from the console now, and from the band once the synth has its radio.
- The flash has two slots of 1920 KB, for updates over Wi-Fi later, 64 KB for settings, and 128 KB at the end that nothing uses yet.
- The bootloader takes 27,632 of the 28,672 bytes it has before the partition table at 0x8000. An option that makes it larger, such as more logging or secure boot, needs `CONFIG_PARTITION_TABLE_OFFSET` moved up, and the partitions with it. A build of this unit with Wi-Fi, ESP-NOW and the band code of `docs/make-an-instrument.md` took 975 KB and 107 KB of the 128 KB for code in internal RAM.

Memory is what limits it. Code and tables stay in flash, and everything else shares 295 KB of internal RAM at the start, 270 KB with the Wi-Fi code in the image. The Wi-Fi itself takes about 50 to 60 KB more once it runs (inferred from Espressif's table of free memory per example, not measured). What AMY takes, measured on a PC with the sizes of a 32-bit build:

| Sound, 8 voices | AMY in all |
|---|---|
| At the start, before a sound | 64 KB, 40 KB of it in one piece |
| FM sounds, 8 oscillators a voice | 112 KB |
| Pads and strings, 5 | 97 KB |
| Analog sounds, 4 | 91 KB |
| Nylon String, 1 and a buffer of 3 KB | 95 KB |
| Analog Drums, one voice | 75 KB |
| Grand Piano, 25 | 219 KB, 19.6 KB a voice |

So without PSRAM a sound gets as many voices as fit into 64 KB above that start, and 16 at most: FM 9, pads 15, analog 16, the piano 3. An oscillator takes at most 840 bytes on the chip, worked out from AMY's code in `engine.cpp`, not measured: the table above leaves out the alignment. That leaves some 140 KB for stacks, Wi-Fi and the rest. If AMY still gets no memory while it loads a sound, the sound from before comes back, or none if that does not fit either, never half of one. If it gets none for a key, that key is left out. Nothing crashes, and `status` says how often. `tests/memory_test.cpp` checks both on the PC.

Speed is not known yet, the load test tells. From the datasheets: one core of the ESP32 makes 504.85 CoreMark at 240 MHz, one of the S3 613.86. The oscillators lie in the faster internal RAM here, but the code comes from flash through a smaller cache.

A write to the flash stops both cores for as long as it takes, because code runs from the flash. Erasing takes tens of ms, more than the 17 ms that wait in front of the amplifier, so the sound drops out then: when settings are saved, which nothing does yet, and for the whole time an update installs. `CONFIG_I2S_ISR_IRAM_SAFE` makes that gap silence. Without it the I2S DMA, a ring of three blocks, would play its last 17 ms over and over. On the S3 code and tables run from PSRAM, so writes are not heard there.

An ESP32-WROVER has 4 MB of PSRAM, which would give the piano its 8 voices. Not built: it needs its own options, and with PSRAM the code in internal RAM grew to 120 of 128 KB.

## Playing

- Notes with velocity, pitch bend over two semitones, sustain pedal (controller 64).
- Mod wheel: vibrato. Controller 74: brightness, for the analog sounds and the plucked string. Controllers 7 and 11: volume.
- A sound change keeps all of them where they are, and the pedal and the bend too. Unplugging the keyboard puts them back.
- If keys come faster than the unit can take them, for instance while a sound loads, it lets go of everything so that no note hangs.
- All channels play the same sound. A key ends a demo.
- The lowest key of MIDI, number 0, does not exist in AMY. Keys under 33 play an octave up with the plucked string, which AMY cannot tune lower.

Loudness: 8 voices at full velocity stay below full scale with every sound, tried with 6 different chords. Beyond that, a sound can get too loud for AMY's 16-bit output, which first rounds off the peaks (from -0.9 dB) and then cuts them flat. It distorts, it does not wrap around. With 16 voices at full velocity on a PC only Wooden Mallets did, in 16 samples. The price of the headroom: the five sounds with the highest peaks (FM Bass, Round Bass, Rubber Bass, Nylon String, Wooden Mallets) are 2 to 6 dB quieter than the rest.

## How it is built

- `main/synth.h` is the interface: notes, bend, controllers, sustain, sounds, voices, volume, demo, load. Radio, page and looper need no other file. Calls are safe from any task and return at once.
- `main/synth.cpp` is the one task that talks to the engine. It also plays the demos, runs the load test and moves the light.
- `main/engine.cpp` is everything that knows AMY. It runs on a PC too.
- `main/audio.cpp` renders on both cores, like AMY's own loop, and measures. Three blocks wait in front of the amplifier, 17 ms.
- `tools/gen_sounds.py` has the sounds in readable units and writes `main/sound_table.cpp`.
- `main/midi_in.cpp` connects the USB MIDI host. That one, `text.cpp` and `status_light.cpp` are built from `../esp32-web/main` as they are. They need `app::changed()` and three functions of `midi.h` from us. If those change there, this build breaks.

Found on the way:

- AMY loads a sound in some 50 to 70 ms on this chip, says its source. The output is muted for that long.
- AMY gives each voice as many oscillators as the highest one its patch names. The piano named only oscillator 0 and used 25, so every key of a chord took the oscillators of the others. Its patch names oscillator 24 now. The test for it plays a chord and each of its keys alone.
- AMY's `RESET_ALL_NOTES` silences at once, but afterwards the piano and the plucked string stay silent on the voices it cut off. `stop` loads the sound again for that reason.
- AMY deals its voices to both cores only when its `multicore` setting is on when a sound is loaded. Otherwise all notes land on one core.
- PlatformIO drops an `-include` that is set for a single file, which is why `patches_empty.c` exists.
- AMY's chorus plays 12 ms of the old sound after a new one is loaded, so the output stays muted for 20 ms more.
- `__FILE__` in AMY's asserts put the full path of the source into the image. ESP-IDF shortens only paths inside the project and its own, so `components/amy/CMakeLists.txt` does it for AMY.
- After a crash the I2S DMA goes on by itself and would repeat the last 17 ms until the restart. Shutdown handlers do not run on a crash, so `audio.cpp` stops I2S from a function that the linker puts in front of ESP-IDF's panic handler. Checked in the finished program, not tried on a board.

## Tests

    python host/synth-unit/tests/run.py OUTPUT [--upstream] [--bugs] [--levels]

Needs gcc and g++. It plays the demo of every sound into `OUTPUT/wav` with the engine of the firmware, and then checks every key from 24 to 96 for silence and clipping, the pitch from 36 to 84, that no key of a chord gets lost, the pedal, 8 voices at full velocity, that all notes end, that stop stops, and that a sound change keeps the controllers. A second build of the engine, as it is without PSRAM, checks the voices of each sound and loads that run out of memory, with allocations made to fail. The player task in `synth.cpp` runs with a stand-in for the engine and for ESP-IDF (`tests/stub/`): lost messages, load test, demos, stop, overload. The console parser gets right lines, wrong ones and 300000 random ones. The check for paths gets made-up images with and without one. `--bugs` plants a bug for the checks and wants to see each found. `--levels` evens out the loudness.

`--upstream` adds the sounds of the `bench` image and fails with them: three of AMY's Juno patches and its 808 samples clip with 8 voices, and two of the Juno ones never fall quite silent. They are there to compare, so they stay as they are.

The tests say that nothing is broken, not that it sounds good. That takes ears.

## Licences

| Part | Licence | In our repository and image |
|---|---|---|
| AMY, the code | MIT, Copyright (c) 2022 Brian Whitman and Daniel PW Ellis. A published image needs this notice and the licence text with it: `third_party/amy/LICENSE` | yes, as a submodule at release 1.2.226, unmodified |
| AMY's piano | made from the piano recordings of the University of Iowa Electronic Music Studios, which may be used "for any projects, without restrictions" | yes |
| Our 15 other sounds, the demos | GPL-3.0-or-later, made for this project | yes |
| AMY's Juno patches, 0 to 127 | none stated. Factory patches of the Roland Juno-106 | no, `bench` only |
| AMY's DX7 patches, 128 to 255 | none stated. Names of the Yamaha factory voices | no, `bench` only |
| AMY's 808 samples and wavetables | none stated | no, `bench` only |
| AMY's gamma9001 drum banks | none stated, some taken from commercial products | no, in neither image |

The submodule is a pointer to AMY's own repository, so none of the doubtful files are copied into ours. The default build leaves them out with AMY's `AMY_NO_BUILTIN_PCM` and with `components/amy/patches_empty.c`.
