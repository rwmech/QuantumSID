# The main board of the band

Firmware for a second ESP32-S3 N16R8 board, without a sound module. One keyboard plugged in here plays every unit of the band by radio. It makes no sound itself.

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../../../LICENSE`.

Status, 2026-12-20: builds without warnings and passes its tests on a PC, where the radio is made up. On a main board it starts, and its hotspot and radio come on (2026-12-20). Its page and a real unit have not been tried with it yet. The looper and the tracker are not started, so the page does not show them.

What the band is: [docs/band.md](../../../docs/band.md). What the boards say to each other: [docs/band-protocol.md](../../../docs/band-protocol.md).

## Build and flash

In `host/esp32-web`, see [the README there](../README.md#build-and-flash) for PlatformIO and for telling the boards apart:

```
pio run -e mainboard
pio run -e mainboard -t upload --upload-port PORT
```

- `pio run` without `-e` builds the SID unit, as before.
- Later updates go in on the page, under Settings: `.pio/build/mainboard/firmware.bin`. A file for a unit is refused here, and one for the main board is refused by the SID unit. Both say which board the file is for.
- `sdkconfig.mainboard` is made by the first build. After a change in `sdkconfig.defaults` here or above, delete it.
- 1.02 MB of firmware and 47 KB of fixed RAM (measured 2026-12-20).

## First start

- Join the network `QuantumBand-` and four characters. It is open, like that of the SID unit: [what that means](../README.md#what-an-open-network-means). Here it never goes off, because the units are on it.
- The page opens by itself or at `http://192.168.4.1`. Choose your own Wi-Fi or go on without it. On your own network the page is at `http://quantumband.local`.
- Switch on a unit and open its page. Under Settings set This board plays to In a band, press Look for main boards and choose the network of this board. It then shows up here under Wants to join. Press Add to the band. It gets a number from 1 to 8 and keeps it, also after a restart.
- Plug the keyboard into the port marked USB and play.

The hotspot asks for room for 15 devices, 8 of them units. The Settings page shows how many the chip really gives.

### Networks and playing

The board has one radio. While it looks for other networks it is away from the channel of the units for a few seconds, and they hear nothing.

- So this board never looks by itself, not on the first start either. Press Look for networks.
- While a unit plays, or did in the last 5 seconds, looking and joining are refused. Stop it first.
- A home Wi-Fi that goes away is not looked for while a unit is in the band. The page then says so, with a key under Settings to try at once. While a unit plays that key is refused. The board tries again by itself once no unit is there.
- A search for networks that has to wait is called off if a unit starts playing first, and the page says that too.
- Your home network must not use 192.168.4.x, because the hotspot does. With both on, the board cannot tell which side an address is on. Change the range in the router, for example to 192.168.1.x.

## The page

- Live: run, stop, tempo, tap and the bar counter. Below it one card for each unit with who plays it, volume, mute, its tune with the 3 voices, and Settings with everything else the unit offers.
- The number on a card chooses that unit for the keyboard. Keys 1 to 8 on a computer do the same. Held keys, the pedal and the bend are let go on the old unit.
- Open its page shows the page of the unit itself. That only works for a device on the hotspot, because nothing passes it on to your own network.
- A unit that goes away keeps its card and comes back by itself. Previous and Next skip it.
- Not every unit tells settings. One without them has no volume, mute or Settings here, and its own page has them.
- Forget is on every card. What the page asks of a unit names that unit, so a page left open cannot change another one that has got the same place.
- Knobs: what stays put on this board. Click the small knob beside any control and turn yours. It then moves that one thing, whichever unit the keyboard plays. All other knobs go to the chosen unit and do what is set there for this keyboard.
- The knobs are kept for each keyboard, for the last 8 of them.
- A knob belongs to its unit, not to the place. Forget the unit, and another one at that place gets none of its knobs. They stay in the list as not in the band, and work again when it comes back at any place.
- Remove the knob of a pad while you hold the pad, and what it held goes back as if you had let go.
- Settings: Wi-Fi, light, update, and the radio in numbers: delay and lost messages for each unit.

## The light on the board

| Light | Meaning |
|---|---|
| dim blue | nothing happens |
| short flash, stronger on the first beat of a bar | the clock runs |
| amber, green or blue | a key went to a SID, a sampler or a synth. Green and blue together for any other kind |
| white | a key came in and nobody is there to play it |
| red | the radio did not start |

Brightness is on the Settings page, 0 is off.

## Working on it

```
python main_board/tests/run.py
python main_board/tests/run.py --bugs
python main_board/tools/mock_main.py
```

- The tests need g++ and the cJSON of ESP-IDF, as in [the README above](../README.md). They run the real code for units, knobs, clock and page requests over a radio that loses, repeats and delays messages, against made-up units and, in `both_test.cpp`, against the real code of a unit. There each way that ends a lost key is tested without the help of the others: sent again, list of keys, 300 ms of silence. `--bugs` plants one bug at a time, also in `common/band_protocol.cpp`, and checks that the right test goes red.
- They do not cover `stage.cpp`, `main.cpp` and `web_band.inc`, nor `main/unit.cpp`, which joins the code of a unit to its sounds.
- The mock serves the page at `http://localhost:8081` with a made-up band. The head of `mock_main.py` lists its options and how to press its keys. `/?test` clicks through the page and lists what passed. Run it at 1280 and 820 wide, both with a mouse and with a coarse pointer, which makes the icons wider, and with `--empty`, `--alone`, `--no-keyboard`, `--first-start` and `--old-units`. Start the mock again before each run.

| File | What it does |
|---|---|
| `conductor.h`, `conductor.cpp` | who is in the band, who has the keyboard, what is sent to whom and again |
| `knobs.h`, `knobs.cpp` | the knobs that belong to this board |
| `clock.h` | tempo, beats, tap |
| `outgoing.h` | what waits for the radio: keys first, and always room for them |
| `shelf.h` | which keyboards have stored knobs, and which goes when there are too many |
| `band_json.h`, `band_json.cpp` | what the page is told, and what it may ask |
| `stage.h`, `stage.cpp` | tasks, lock, radio, light and storage. All that needs ESP-IDF |
| `web_band.inc` | the part of `main/web.cpp` that only this board has |
| `main.cpp` | starts everything |
| `../web_main/` | the page. `tools/web_parts.py` adds the parts it shares with `web/` |

The rest is shared with the SID unit and lives in `../main/`: Wi-Fi, web server, USB keyboard, settings, updates, light and the radio. Where the two differ, the code asks for `QSID_MAIN_BOARD`.

## Good to know before changing something

- A key takes the short way: the task of the USB keyboard hands it to the conductor, and the task of the radio is next in line on the same core. The page runs on the other core and only ever holds the lock to copy. Slowest key on the Settings page is the time from the keyboard to the radio, not to the sound.
- The conductor neither waits nor allocates memory, and all time is handed to it. That is what makes it testable on a PC. Keep it so.
- One message is in the air at a time, and 48 can wait. 16 of these places are kept for keys, and a unit with keys waiting is served first. The order for each unit stays as it was, because a unit drops what comes after a later number.
- A key that gets lost on its way starts no note: it is not sent again, late is worse than never. A lost end is repaired within 50 ms.
- Values from a fader wait in the conductor, and only the newest goes out, every 10 ms at most for each unit.
- After a change on this board, what the unit reports for the same setting is ignored for 0.3 s. Otherwise an old report would pull the slider back.
- The band's time is the clock of the hotspot, which every unit can read. `stage.cpp` reads it between two looks at its own timer and throws the pair away if something got in between.
- ESP-NOW reserves hardware keys for encrypted peers, 7 by default, and the hotspot has to do with what is left. The band sends nothing encrypted, so `sdkconfig.defaults` sets that to 0. How many devices the driver then allows is read back from it and shown.
- A unit may announce up to 512 settings. More are cut off, and a test plants that case. The SID unit has about 255.
- What is larger than 2 KB goes to the external memory, see `main.cpp`. Whatever an interrupt, USB or DMA touches has to ask for internal memory with `heap_caps_malloc`, however small it is today.
- `Knob` is stored as it is. Change `kKnobsMagic` in `stage.cpp` with it, and what was stored before is left out.
- What is stored is written 2 seconds after the last change, or a fader would wear out the flash.
- Everything from the radio and from the page is checked in one place each: the decoders of `common/band_protocol.h` as the conductor calls them, and `band_json.cpp`. Do not read fields anywhere else.
- Between `// shared: on` and `// shared: off` in `web/app.js` is what both pages use. A change there needs the page tests of both.
- Two structs with the same fields can differ in their padding, so a stored or received one is compared field by field and not with `memcmp`.
