# The main board of the band

Firmware for a second ESP32-S3 N16R8 board, without a sound module. One keyboard plugged in here plays every instrument of the band by radio. It makes no sound itself.

The page says instrument. Code, file names and the radio say unit, and both mean the same board.

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../../../LICENSE`.

Status, 2026-12-20: builds without warnings and passes its tests on a PC, where the radio is made up. On two boards a keyboard at the main board plays the SID unit by radio (2026-12-20, with the firmware before this one): about 1,000 messages in 110 minutes, none lost, 1.5 ms delay on average and 19.6 ms at worst. Adding a unit from the page has not been tried on boards yet. The looper is joined to the firmware and passes its PC tests with the real conductor, the real looper and the real code of a unit, over the lossy radio. It has not run on a board yet. The tracker is not started.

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
- 1.14 MB of firmware and 52.7 KB of fixed RAM, with the looper (measured 2026-12-20, 1.05 MB and 46 KB before it).

## First start

- Join the network `QuantumBand-` and four characters. It is open, like that of the SID unit: [what that means](../README.md#what-an-open-network-means). Here it never goes off, because the units are on it.
- The page opens by itself or at `http://192.168.4.1`. Choose your own Wi-Fi or go on without it. On your own network the page is at `http://quantumband.local`.
- Switch on an instrument. It appears on the Live page under Instruments nearby, with nothing to do on the instrument.
- Press Add to the band. A few seconds later it is in. It gets a number from 1 to 8 and keeps it, also after a restart.
- Plug the keyboard into the port marked USB and play. With one instrument in the band it plays that one. With more, press Play this.

### Instruments nearby

- What is switched on, near and in no band is shown, and goes off the list 10 seconds after it was last heard. This board asks every 3 seconds. Scan now asks at once and says after 2 seconds if nobody answered. You can press it while you play.
- With this board on your home Wi-Fi it can take up to a minute until an instrument shows up, because it first has to find the channel. Scan now cannot speed that up.
- One that does not come within 30 seconds says so on its card, with a key to try again.
- Always connect this instrument, on each card: on, and it comes back by itself whenever both boards are on, in any order. Off, and it stays until one of the two is switched off, and then waits under Instruments nearby. Place, name and knobs are kept.
- Remove from the band: the instrument plays on its own again and shows up as nearby. One that is off is told when it is back. The last 8 such are kept.
- An instrument that is in another band does not show up here. Remove it there, or switch it off and on: it waits 15 seconds for its own band, and then any band can take it. The band it had shows it as in another band.
- An instrument can also choose this band on its own page. Then it stands under Wants to join until you add it.
- Anybody near can press these keys, and anybody near can take an instrument that is free. Nothing here is a lock.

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
- Play this on a card gives that instrument the keyboard: keys, velocity, pedal, wheels, pressure, and the knobs as they are set there for this keyboard. Keys 1 to 8 on a computer do the same, and so does a pad or key with the small knob beside Play this, Previous or Next. Held keys, the pedal and the bend are let go on the old one.
- The name is by its kind, the second one with a 2. Click it to type another, up to 23 letters. It is stored on this board. The four characters below it are those of its own network.
- Set up its knobs, on each card, opens the knobs of that instrument on its own page. What you set there goes with your keyboard and works the same from here.
- Click the name of the tune on the card of a SID and the tunes stored on it are listed, with their lengths and a search. Click one and it plays from its start. With more than one song in the file, two keys beside the voices go through them. Next tune, Previous tune and Next song are under Settings of the instrument, where a pad or button can be mapped to them.
- The list comes over Wi-Fi from the instrument, through this board, so it also works on your home network. An instrument that is in the band but not on the hotspot yet shows no list and says why. Play then starts the tune that was chosen last.
- Open its page shows the page of the unit itself. That only works for a device on the hotspot, because nothing passes it on to your own network.
- A unit that goes away keeps its card and comes back by itself, see below. Previous and Next skip it.
- Not every unit tells settings. One without them has no volume, mute or Settings here, and its own page has them.
- What the page asks of a unit names that unit, so a page left open cannot change another one that has got the same place.
- Knobs: what stays put on this board. Click the small knob beside any control and turn yours. It then moves that one thing, whichever unit the keyboard plays. All other knobs go to the chosen unit and do what is set there for this keyboard.
- The knobs are kept for each keyboard, for the last 8 of them.
- A knob belongs to its unit, not to the place. Remove the unit, and another one at that place gets none of its knobs. They stay in the list as not in the band, and work again when it comes back at any place.
- Remove the knob of a pad while you hold the pad, and what it held goes back as if you had let go.
- Settings: Wi-Fi, light, update, and the radio in numbers: delay, lost messages and drops for each unit.

### The looper

Under Looper in the menu. One loop at a time for each instrument, played by this board.

- The loop you see and edit is that of the instrument the keyboard plays. Record and Take over on another row choose that instrument first.
- Record, play four bars, and it loops. Record again plays over it, Undo takes back the last round. Stop, mute, solo, take over: the loop goes silent and you play, Give back and it plays again.
- Notes can be typed and changed on the page, with the keys of the computer, a mouse or a finger with Select.
- Pads and knobs can record, stop, mute, take over and undo, for one instrument or for the one you play. Click the small knob beside the key.
- The loops are stored on this board, a few seconds after the last change, and come back after a restart, stopped. If they cannot be stored the page says so.
- A loop belongs to its instrument. Remove it from the band and its loops are stored and go off the page. Add it again, at any place, and they are back. One that is only out of reach keeps playing its loop and gets its notes back.
- Without the board, nothing can be changed on the page, rather than notes that vanish later.
- Click, beside the other options: off from the start. Pick an instrument and it plays a short high note on every beat while something is recorded, and during the count-in, higher and louder on the first beat of a bar. It is never recorded and stops with the clock. On a SID it takes one of the three voices. C7, and C8 louder on the first beat, 30 ms, and one list with Off and the instruments: chosen by the developer, open for the owner.

### When the radio drops out

Nobody has to press anything. Within a second or two of being in reach again:

- An instrument that was out of reach, or was switched off and on, has its place, its settings on the card, your keyboard if it was the one you play, and the keys and pedal you hold at that moment. Keys you let go in the meantime stay silent. Its card says Lost, looking for it, until then.
- One instrument that hardly hears anything does not slow down your keys on the others. It gets one message at a time, 4 a second, until it answers.
- If the radio part for the keys takes no more messages for 3 seconds it is started again, at most every 10 seconds. The hotspot stays on. Settings then shows how often.
- A page whose Wi-Fi was gone notices after 5 seconds and connects again by itself.
- Settings counts the drops of each instrument, a second or longer, with the longest one. This board cannot tell a drop from an instrument that was switched off, so that counts too.

This is tested on a PC, not on boards yet.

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

- The tests need g++ and the cJSON of ESP-IDF, as in [the README above](../README.md). They run the real code for units, knobs, clock and page requests over a radio that loses, repeats and delays messages, against made-up units and, in `both_test.cpp`, against the real code of a unit. Both let units drop out for 1, 5, 20 and 60 seconds, the made-up ones in `heal_test.cpp`. There each way that ends a lost key is tested without the help of the others: sent again, list of keys, 300 ms of silence. `--bugs` plants one bug at a time, also in `common/band_protocol.cpp`, and checks that the right test goes red.
- They do not cover `stage.cpp`, `main.cpp` and `web_band.inc`, nor `main/unit.cpp`, which joins the code of a unit to its sounds.
- The mock serves the page at `http://localhost:8081` with a made-up band. The head of `mock_main.py` lists its options and how to press its keys. `/?test` clicks through the page and lists what passed. Run it at 1280 and 820 wide, both with a mouse and with a coarse pointer, which makes the icons wider, and with `--empty`, `--alone`, `--no-keyboard`, `--first-start` and `--old-units`. Start the mock again before each run.

| File | What it does |
|---|---|
| `conductor.h`, `conductor.cpp` | who is in the band, who has the keyboard, what is sent to whom and again |
| `knobs.h`, `knobs.cpp` | the knobs that belong to this board |
| `clock.h` | tempo, beats, tap |
| `hands.h` | what is held at the keyboard, to give it back to a unit that was away |
| `radio_watch.h` | when ESP-NOW has to be started again |
| `outgoing.h` | what waits for the radio: keys first, and always room for them |
| `shelf.h` | which keyboards have stored knobs, and which goes when there are too many |
| `band_json.h`, `band_json.cpp` | what the page is told, and what it may ask |
| `errand.h`, `errand.cpp` | fetches the list of tunes from a unit for the page |
| `looping.h`, `looping.cpp` | the looper in the band: what it hears, what it sends, what the page asks, and its files |
| `inbox.h` | the keys on their way to the looper, without waiting for its lock |
| `loop_task.h`, `loop_task.cpp` | the task of the looper, its memory and its files. Needs ESP-IDF |
| `loops/` | what the page is told about loops and may ask, see [loops/README.md](loops/README.md) |
| `stage.h`, `stage.cpp` | tasks, lock, radio, light and storage. All that needs ESP-IDF |
| `web_band.inc` | the part of `main/web.cpp` that only this board has |
| `main.cpp` | starts everything |
| `../web_main/` | the page. `tools/web_parts.py` adds the parts it shares with `web/` |

The rest is shared with the SID unit and lives in `../main/`: Wi-Fi, web server, USB keyboard, settings, updates, light and the radio. Where the two differ, the code asks for `QSID_MAIN_BOARD`.

## Good to know before changing something

- A key takes the short way: the task of the USB keyboard hands it to the conductor, and the task of the radio is next in line on the same core. The page runs on the other core and only ever holds the lock to copy. Slowest key on the Settings page is the time from the keyboard to the radio, not to the sound.
- The conductor neither waits nor allocates memory, and all time is handed to it. That is what makes it testable on a PC. Keep it so.
- One message is in the air at a time, and 48 can wait. 16 of these places are kept for keys, and a unit with keys waiting is served first. The order for each unit stays as it was, because a unit drops what comes after a later number.
- A key that gets lost on its way starts no note: it is not sent again, late is worse than never. A lost end is repaired within 50 ms. The exception is a unit that was away for 300 ms or longer: it gets what is held then.
- The worst wait of a key is the one message in the air: until the radio says how that went nothing else goes out, also for another unit. `heal_test.cpp` shows it: behind a confirmation that takes 56 ms, which a board has measured once, a key waits 56 ms. Two messages in the air would not help, because the radio sends them in order. Fewer other messages while keys are held would make it rarer, not shorter.
- A unit that comes back after a short loss of power says HELLO with a number that does not follow its last one. That is how the conductor knows that its keys are gone, also when it was away for less than the 5 seconds after which it counts as lost.
- `heal_test.cpp` takes 12 ms of air for a message that fails. That is assumed, not measured.
- Values from a fader wait in the conductor, and only the newest goes out, every 10 ms at most for each unit.
- After a change on this board, what the unit reports for the same setting is ignored for 0.3 s. Otherwise an old report would pull the slider back.
- A unit can have a place without being in the band: it is there only for now and one of us has started again, or somebody set it to Solo. `ghost()` in `conductor.h` says so. The page gets it as free, or not at all while it is off, and when the band is full its place goes to the next one that is added.
- `Conductor::Kept` is stored as it is, under `kept`, and never changes: firmware of before 2026-12-20 takes exactly that length and would otherwise forget its band when somebody goes back to it. What came later is in `Conductor::More`, under `more`. A unit in there counts only with the same address at the same place in `kept`.
- A HELLO without the last byte is from a unit with that older firmware. It cannot be invited and goes on asking after a BYE, so it is shown under Wants to join.
- The band's time is the clock of the hotspot, which every unit can read. `stage.cpp` reads it between two looks at its own timer and throws the pair away if something got in between.
- ESP-NOW reserves hardware keys for encrypted peers, 7 by default, and the hotspot has to do with what is left. The band sends nothing encrypted, so `sdkconfig.defaults` sets that to 0. How many devices the driver then allows is read back from it and shown.
- A unit may announce up to 512 settings. More are cut off, and a test plants that case. The SID unit has about 255.
- What is larger than 2 KB goes to the external memory, see `main.cpp`. Whatever an interrupt, USB or DMA touches has to ask for internal memory with `heap_caps_malloc`, however small it is today.
- `Knob` is stored as it is, under `map0` to `map7`. Change `kKnobsMagic` in `stage.cpp` with it, and what was stored before is left out, unless somebody writes what `knobs::from_before()` is for the one before. Those of older firmware, under `knobs0` to `knobs7`, are taken over once and stay there for going back.
- What is stored is written 2 seconds after the last change, or a fader would wear out the flash.
- Everything from the radio and from the page is checked in one place each: the decoders of `common/band_protocol.h` as the conductor calls them, and `band_json.cpp`. Do not read fields anywhere else.
- The list of tunes is the one thing this board fetches for the page from a unit, because a page on your own network cannot reach the hotspot. Only `/api/tunes` and `/api/lengths`, only from the unit with that id at that place, and only if its address is on the hotspot. It goes on as it comes, up to 1 MB and 20 seconds, and as JSON whatever the unit calls it. If it breaks off, the connection to the page is closed, so that half a list is not taken for a whole one.
- That runs in a task of its own below the keys, one list at a time with 3 waiting. Nothing of it is kept here: 2000 tunes are about half a megabyte.
- It uses a socket and the HTTP parser that the web server has anyway. `esp_http_client` brings all of TLS with it, also with HTTPS switched off, and made the firmware 103 KB larger (measured 2026-12-20).
- Between `// shared: on` and `// shared: off` in `web/app.js` is what both pages use. A change there needs the page tests of both.
- Two structs with the same fields can differ in their padding, so a stored or received one is compared field by field and not with `memcmp`.
- The looper has a task and a lock of its own. A key never waits for that lock: the conductor puts it in `inbox.h`, 128 places, and an end of a note always finds room. The looper takes the band's lock only to send, never the other way round, and no lock is held while a file is read or written.
- The loops take 1.94 MB of the external memory, and about 140 KB more for a file being read or written. About 15 KB of internal memory: the looper, the inbox and a stack of 5 KB. The figures of the board carry the stack that was never used as `loopStack`, and the longest round of the looper as `latestLoop`. The page does not show them yet.
- Loop files are in `/fs/b/`, one for each instrument, named by its address in hex, and `000000000000` for the options of the page. Each has a sum. A file that makes no sense is taken for empty from the place it stops making sense.
- A note of a loop goes out at once, not with the next tick of the conductor.

## Planned: several keyboards and pads

Not built. Written down so that the parts made until then fit. The messages are in [docs/band-protocol.md](../../../docs/band-protocol.md), marked as planned.

The main board passes MIDI on from any device to any instrument. Keys go through note for note. Everything else can be mapped.

- Devices come from the USB port here, from a unit that passes on what is plugged into it, or through a USB hub. In this order: the hub comes last, as something to try out, because the chip has 8 USB channels and two keyboards with a hub may use all of them (read in ESP-IDF 5.4.0, not tried).
- A device is known by maker, product and name, wherever it is plugged in. With two of the same plugged in at once, the serial number or the port decides which is which.
- Each device plays the instrument that is chosen, or always the same one, or none. Any number of devices can play one instrument.
- A knob, pad or key can have up to 8 targets, on any instruments: a setting, something on this board, or a note on an instrument, as loud as the pad was hit. A pad that is mapped plays only what it is mapped to.
- A pad and a key that send the same note on the same channel of one device cannot be told apart.
- What is not mapped here goes to the instrument and through the map it has for that keyboard.
- Instruments are not told which device a note came from. This board joins them: a note ends when the last one who holds it lets go, the pedal is down while anybody's is, and of the wheels the last one moved counts.

### The mapping as text

Shown under each line of the Knobs page, and the whole list can be saved and loaded as a file. One line for each source:

```
quantumband 1
device akai = 1234:5678 "Example 49"
device pads = 1234:9abc "Example Pads"
instrument sid = sid "SID"
instrument drums = drums "Drums"

akai:1:cc74   -> sid:1-filter-cutoff#4105 20..100%
akai:*:touch  -> sid:volume 50..100%
pads:10:note36 -> drums:note36
pads:10:note37 -> drums:note38 sid:mute toggle   # two at once
pads:10:note38 -> none
```

- Left: device, channel, control. The channel is 1 to 16, or `*` for any, with every kind of control. Controls: `keys`, `note36`, `cc74`, `bend`, `touch`.
- Right: instrument and what it does there, then words for how: `20..100%`, `backwards`, `jump`, `toggle`, `hold`. Several targets stand one after the other. `none` switches a control off.
- Fixed names: `volume`, `mute`, `voice1` to `voice3`. Other settings have the name the instrument gives them and their number, as in `1-filter-cutoff#4105`. The number counts.
- `akai:*:keys -> sid` fixes a device to an instrument, and `-> chosen` goes to the one that is chosen, as without a line.
- Short names have up to 12 letters a to z, digits or dashes. No address of a board is in the file, so it can be passed on.
- Limits: 32 KB, 400 lines of 160 bytes, 256 mappings. A file with a mistake changes nothing, and the first 10 mistakes are shown with their line.
