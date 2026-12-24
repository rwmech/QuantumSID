# MIDI bridge

An ESP32-S3 that makes no sound itself. It passes notes on to other MIDI gear over USB: a digital piano in another room, a synth, a drum module. In the band ([docs/band.md](../../docs/band.md)) the main board then plays that gear like any other instrument.

Status, 2026-12-20: built, and passes its PC tests. No gear has been tried with it yet. The way to the gear works from the console and from the band: the firmware joins a band by radio with the shared code of an instrument (`host/esp32-web/main/unit.cpp`), is added and removed on the main board's Live page, and comes back after a restart. That is tested on a PC against the code of the main board, and on 2026-12-20 a main board found, added and removed the bridge on a real board. What is played on the gear goes to the main board when it asks for it (PORT in [docs/band-protocol.md](../../docs/band-protocol.md)), tested on a PC only, and the main board of today does not ask yet.

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../../LICENSE`.

## What you need

- An ESP32-S3 N16R8 dev board with two USB-C ports, marked USB and COM. Nothing is soldered to its pins.
- A USB-C to USB-A OTG adapter, and the USB cable of your gear: for most pianos one with a flat A plug and a square B plug, as for a printer.
- MIDI gear with a USB port that a computer sees without installing a driver. This is called class compliant.
- A second USB cable for the COM port: power, and the console.

Gear that only has the round 5-pin sockets: put a bought USB MIDI adapter in between, also a class compliant one. The bridge has no 5-pin socket of its own.

## Connecting

| Port of the board | What goes in |
|---|---|
| COM | the computer, for flashing and the console. Later any USB charger, for power |
| USB | the gear, through the OTG adapter. Never a computer or a charger once the pads below are bridged |

On the gear's side use the socket that is meant for a computer. On many pianos it is the square one, marked USB TO HOST. The flat one, marked USB TO DEVICE, is for memory sticks: there the piano is a host itself and puts out 5 V of its own. Never connect that one to the board.

The pins behind it, in case you build something onto the board:

| GPIO | Use |
|---|---|
| 19, 20 | the port marked USB |
| 43, 44 | the port marked COM |
| 48 | the light on the board |
| 33 to 37 | the PSRAM inside the module. Never use them on an N16R8 |
| the rest | free |

A camera board with the same module (16 MB flash, 8 MB PSRAM) should do too, with the camera left unused. [One of them](https://docs.keyestudio.com/projects/MB0200/en/latest/) has the camera on GPIO 4 to 18 and the card on 38 to 40, so nothing of ours is in the way. Its ports are called USB to serial, for COM, and USB OTG, for USB. Not checked: whether its light is on GPIO 48, without which only the light is missing, and whether its OTG port gives out 5 V. Measure that as below.

### 5 V on the port marked USB

On the common two-port boards that port does not give out 5 V: a diode on the board blocks it. Source: the YD-ESP32-S3 V1.4 schematic. Other makes may differ.

An adapter lives on those 5 V and stays dead without them. A piano with its own power supply may need them too: gear with its own power has to watch the 5 V of the port, [Espressif writes about the USB specification](https://docs.espressif.com/projects/esp-idf/en/v5.4/esp32s3/api-reference/peripherals/usb_device.html), and then it does not answer before it sees them. We have not read that in the specification itself, and not tried it with a piano.

- If the back of the board has pads marked USB-OTG, bridge them with solder. After that, never plug a computer or charger into the port marked USB: its 5 V and those of the COM port would then meet.
- Or use an OTG Y-cable with its own 5 V input, and leave the pads open. This follows from the schematic and has not been tested.
- One or the other, never both. With bridged pads the supply of the Y-cable and the one on the port marked COM would meet.
- If your board has no such pads, stop and check its schematic first.
- Either way, measure before you plug in any gear. Power the board through COM, plug only the OTG adapter (or the Y-cable) into USB, and nothing into that. In its flat USB-A socket the two outer ones of the four contacts are 5 V and ground. There should be about 5 V between them. Do not let the probes touch two contacts at once.
- Plug the gear in directly. Hubs, also built-in ones, are not supported.

On YD-ESP32-23 boards the light only works once the pads marked RGB are bridged as well ([their notes](https://github.com/deepcoder/YD-ESP32-23)).

### A setting in the menu of some gear

Some gear can switch its USB port between a standard driver and the maker's own. Roland's V51 drum module, for one, has a [Driver Mode](https://static.roland.com/manuals/v51_reference/en-US/396860939398870667.html) with Generic and Vendor, and it counts after switching off and on. Generic is the one to choose. That the other one does not work with the bridge is our conclusion: it has no such driver. `status` says so when it sees an interface of the maker's own kind.

## Build and flash

Needs [PlatformIO](https://platformio.org). The first build downloads ESP-IDF 5.4.0 and its compiler.

    cd host/midi-unit
    pio run
    pio device list                             which port is which
    pio run -t upload --upload-port PORT        over the port marked COM
    pio device monitor --port PORT

Skin, at the foot of the page, opens to the same skins as on the SID, by their names. Each browser keeps its own pick. A skin of the band from `skin` in `/api/state` goes first: the main board sends it, unit.cpp keeps it over a restart, and it is 0 again once the instrument is out of the band. The colours of the page are the same as in `host/esp32-web/web/skins.css`, and `check_skins.py` stops the build of the SID when they are not.

Every build starts with `host/esp32-web/tools/build_id.py`, which writes the commit into `main/generated/build_id.h`. The page shows it beside the version in its header, such as `0.1.0 1229761`, with `-dirty` for a build with changes that are not committed. Its head says more.

Every build ends with `tools/check_image.py`, which fails it if a path of your computer is in the image. Such a path has your user name in it. The `.elf` file beside the image still has some, so do not publish that one. Keep it for yourself though: after a crash `/api/stats` says where the bridge was, and [tools/crash](../../tools/crash/README.md) needs that very file to turn it into functions and lines.

`tools/check_config.py` compares `sdkconfig.esp32s3`, which the build writes, with `sdkconfig.defaults`, at the start of every `pio run`, after the image and before an upload. ESP-IDF takes a value from `sdkconfig.defaults` only if `sdkconfig.esp32s3` does not have it yet. So after a change of `sdkconfig.defaults`, or in a folder that has been built before, the old values stay and the image has, for example, a smaller main stack or no rollback of updates. The check names every such value and fails the build. Then delete `sdkconfig.esp32s3` and build again.

If a build fails in `sections.ld` because a library is missing: delete `.pio/build` and build again. PlatformIO keeps a list of the libraries and does not renew it when the components in a `CMakeLists.txt` change. `esp_lcd` is left out in the project file, because the compiler crashed on it again and again ("internal compiler error") and nothing here needs it.

Built 2026-12-20 with ESP-IDF 5.4.0: an image of 985 KB of 2048, and 49 KB of fixed internal RAM, of which the Wi-Fi and the radio take about 25. Stacks and what the USB driver allocates come on top, `status` shows what is left.

## First steps on the bench

- Flash with nothing in the port marked USB. `status` says "nothing there".
- Measure the 5 V as above.
- Turn the gear's volume down, plug it in, and type `status`. It shows the name of the device, whether it takes and gives notes, and how many cables it has.
- `scale`: eight notes. If nothing sounds, look at the channel: most gear listens to channel 1, some to others.
- `chord`: ten keys at once with the pitch wheel moving, and then the longest wait of a note.
- `hold 60`, then pull the plug of the gear and put it back. The note has to end within about a second.
- `hold 60`, `channel 2`. The note has to end. Back with `channel 1`.
- `pedal on`, `hold 60`, then press the reset key of the board. The note has to end once the board is up again.
- `ping`: asks the gear who it is and times the answer. Much gear does not answer, which is no fault.
- Play something on the gear and look at the counters behind "in" in `status`.

Only when that works, turn up the volume.

## Console

COM port, 115200 baud, one command a line.

| Command | What it does |
|---|---|
| `help` | the list |
| `status` | the device, counters, the longest times since the last `status`, settings, Solo or Band with the address on the network of the main board, free memory |
| `scale` | eight notes up from the middle C |
| `chord` | ten keys at once, and the pitch wheel on top |
| `hold KEY [VELOCITY]` | a key down, 60 is the middle C |
| `pedal on` or `off` | the sustain pedal |
| `release` | let go of everything, as when the band is gone |
| `panic` | silence at once, and an end for every key there is |
| `channel N` | 1 to 16, the channel of the gear |
| `transpose N` | -48 to 48 half steps |
| `range LOW HIGH` | the keys it takes, before `transpose`. The rest is left out |
| `curve NAME` | velocity: `played`, `soft` (light playing gets louder), `hard`, or `fixed` at 100 |
| `sound P [MSB] [LSB]` | program 1 to 128 and the bank, which is 0 0 if you leave it out. `sound 0` for none. Chosen again after every plugging in |
| `volume N` | 0 to 127, the volume of the gear. As long as nobody has moved it, the bridge leaves it alone |
| `cable N` | 1 to 16, for an adapter with several ports |
| `clock on` or `off` | pass on MIDI clock, start and stop. Off from the start |
| `tempo N` | a clock to try that with, 20 to 300 beats a minute, 0 stops |
| `ping` | ask the gear who it is, and time the answer |

Settings are kept over a restart, two seconds after the last change, channel and cable after one second. So a channel slider that is dragged on the main board is written to flash once, when it is still. The light is green for what goes out and amber for what comes in, flashes white with each note, and is red for trouble.

## In a band

- Power up the bridge, open the Live page of the main board and press "Add to the band". Nothing has to be set on the bridge. The rest is in [docs/band.md](../../docs/band.md).
- On its own, on Solo, the bridge opens an open Wi-Fi network named QuantumMIDI- and four characters. Its page is at http://192.168.4.1 there. In a band it is on the network of the main board, as quantummidi- and four characters .local.
- The page shows the gear, the band and the firmware with its build, and takes a new firmware as a `.bin` file. A new one that does not come up is rolled back by itself.
- A guided tour explains the page: Guide at the top, or the signpost beside each part. Its text and the manual to print, [docs/manuals/bridge.pdf](../../docs/manuals/bridge.pdf), come from one source, [docs/manuals/bridge.md](../../docs/manuals/bridge.md). `docs/manuals/tools/manual.py tours` writes `main/guide_files.h` from it, with the engine of the SID's page (`host/esp32-web/web/guide.js` and `guide.css`), gzipped. Change the source and run it, never the header.
- Anyone on that network can install firmware, without a password, as on the SID. The bridge stores no Wi-Fi password that such firmware could read.
- An update has to come at 20 KB/s or faster, 15 s allowed on top, or it is broken off: while one comes in the bridge takes no invitation into a band. Somebody on the network can still keep it out of one by sending slow updates one after the other. A request whose body is not read to its end, after an error or to another address, ends the connection, so that no such body is read at any speed. The head of a request has no limit of time in ESP-IDF's web server: sent a byte at a time, it holds the page for hours, but not the band. Once an update is installed, a second one is refused until the bridge has restarted. A refused update ends the connection with data still unread, so the browser may show a network error in place of the reason that the bridge sent.

## Settings on the main board's card

Once the bridge is in a band, the main board shows these. They are the same settings as at the console, and a change on one side shows on the other.

| Number | Setting | Range |
|---|---|---|
| 1 | Volume. Shows 100 until somebody moves it, whatever the gear is at | 0 to 127 |
| 16 | MIDI channel of the gear | 1 to 16 |
| 17 | Transpose | -48 to 48 |
| 18 | Lowest key it takes. Pushes the highest one along | 0 to 127 |
| 19 | Highest key it takes. Pushes the lowest one along | 0 to 127 |
| 20 | Port of the adapter | 1 to 16 |
| 21 | Sound (program), 0 for none | 0 to 128 |
| 22, 23 | Bank of the sound, MSB and LSB | 0 to 127 |
| 24 | Stop all sound | a press |

- Main boards store the numbers, so a number never gets another meaning.
- Velocity and clock are only at the console.
- The name in the band is the one of the USB device, or "MIDI bridge" with nothing there. Gear that drops out for less than 3 s keeps its name.

## What it does so that no note hangs

Other gear has no timeout. A note that never gets its end sounds until somebody switches the piano off. So:

- For each key the bridge remembers which note went out, on which channel and cable, and ends exactly that one.
- When the band is gone, or the channel, the transposing, the range or the cable change with keys down: an end for every note that sounds, then "all notes off", then pedals up, wheels to the middle. The volume stays where it is.
- Up to 256 messages can wait. Room for the ends is always kept free, so a full queue costs new notes and never an end.
- After a start of the bridge, and each time gear is plugged in or a transfer failed, nobody knows what still sounds. So it first puts pedals and wheels to rest, sends "all notes off", and then an end for each of the 128 keys, on every channel it has used since the start. A key you play meanwhile goes first. That takes 0.14 s for a channel.
- After a restart the kept channel is swept, and every channel on which a note or a pedal went out since the last sweep. Such a channel is written to flash with the first note, before its setting is kept, so that a power cut leaves nothing hanging there. A cut in the 50 ms between that note and the write can still leave one. So can a note that could not be ended on an older channel, because the gear took nothing when the channel changed, and then the power went: `channel` back and `panic`.
- If the bridge loses its power, the gear holds what sounds until the bridge is back or the plug is pulled.

Not passed on:

- Controllers 6, 38 and 96 to 101. They set parameters of the gear, such as its tuning and how far the pitch wheel bends, and nothing would put those back. So set the range of the wheel in the menu of the gear.
- Controller 122, which would switch off the piano's own keys.
- Controllers 124 to 127, which change the channels it listens to.

A program without a bank is one of bank 0 0, and the bridge says so to the gear. Else it would come from whichever bank the gear is in, and after its next start from another one.

## What is played on the gear

Keys, pedals, wheels and knobs of the gear go to the band, so a digital piano or a pad can play other instruments. The bridge passes them on as they come, with the channels of the gear, while the main board asks for that, and tells it the name of the gear. Clock, active sensing and exclusive messages are left out.

Some gear gives back whatever it is sent. The notes of the band would then come in as if somebody had played them, and end up in a loop that is being recorded. So:

- What goes out is remembered for 0.3 s, and the same message coming in is not handed on, once. `status` counts them.
- The end of a note belongs to its start. If you hold a key and the band ends the same one, yours goes on.
- The price: if you press a key within 0.3 s after the band played the same one, exactly as hard, yours is taken for the echo and is missing. With `curve fixed` the band plays everything at 100, so a pad that always sends 100 is the case to watch.
- Gear that gives notes back with another velocity, or later than 0.3 s, is not recognised. We do not know of any. Such an echo goes to the main board as played. The main board of today does not play it again on the bridge, so it does not go round and round, and `band_test` checks that. A main board that maps the gear's keys back to the bridge itself would have to keep that out.
- When the gear is unplugged, a transfer fails or the queue of 128 messages is full, the band lets go of everything that was played here. Wheels cannot take the last quarter of that queue, so it takes a lot for that.

## How fast

- A note goes out as soon as the USB port is free, there is no waiting for a full packet. On the PC, with made-up gear that takes a transfer in 0.1 ms, it is there after 0.1 ms. What real gear does, `status` shows.
- Behind an adapter a wire runs at 31250 baud, and one note takes 0.96 ms ([MIDI 1.0 electrical specification, CA-033](https://midi.org/wp-content/uploads/wpforo/default_attachments/1709416667-ca33-MIDI-10-Electrical-Specification-Update.pdf)). Ten keys at once take 9.6 ms, and nothing can change that.
- An adapter may drop what is too much for its buffer, and nobody would know. So the bridge never sends more than 10 ms ahead of such a wire, and wheels no more than 2 ms. Gear on USB itself gets the same: ten keys at once still go out at once.
- What does not fit waits in the bridge, and of a wheel or knob only the newest position. With four wheels moving at four times of what the wire carries, a key has passed a made-up adapter after 5.5 ms at most. Presses of a pedal, banks and programs are never left out.
- A note that could not go out for 0.1 s is left out, as it would come at the wrong time.

## When something goes wrong

- A transfer fails: everything is set up anew, and the keys are swept.
- The gear takes nothing for half a second: the same. ESP-IDF itself would wait for ever.
- It goes on failing: the port is switched off and on, up to three times, then there is a rest of 30 s, and again. It never gives up for good. Unplugging ends the rest.
- The plug is pulled in the very moment in which the port is switched off: ESP-IDF 5.4 restarts the board then. The bridge looks for 10 ms before it switches, which leaves a small fraction of a millisecond. It only concerns gear that fails again and again.

## Known limits

- One device at a time, no hub.
- Behind an adapter the bridge cannot see whether anything is connected or switched on. It shows the name of the adapter.
- An adapter may say it has two cables and have one socket. The Linux driver [says so about the CH345 chip](https://gem5.googlesource.com/arm/linux/+/1ca8b201309d842642f221db7f02f71c0af5be2d), where both come out of the same one.
- The bridge has one channel and one range. Layers and splits have to be set in the gear.
- A pedal that was down when the gear dropped out is up afterwards, until it is pressed again.
- USB MIDI 1.0 only. Gear that also speaks 2.0 is used with 1.0.
- Exclusive messages are not passed on, apart from the question behind `ping`.

## Looked into, not built

- The bridge as a USB MIDI device on a computer, so that a music program plays the band. ESP-IDF supports that with TinyUSB (MIT), also MIDI. It uses the same pins and port as the gear, GPIO 19 and 20, so it would be one or the other ([Espressif](https://docs.espressif.com/projects/esp-idf/en/v5.4/esp32s3/api-reference/peripherals/usb_device.html)).

## For programmers

Everything inwards goes through [main/gear.h](main/gear.h): notes, controllers, pedal, bend, pressure, program, release, panic, clock, settings, state, and `pass_on()`, `listen()` and `next()` for what is played on the gear. Every call returns at once and is safe from any task. Whoever notices that the band is gone has to call `release()`.

| File | What it does |
|---|---|
| `port.cpp` | what waits, what is thinned out, and that everything ends |
| `bridge.cpp` | channel, range, transposing, velocity, sound |
| `packets.cpp` | the 4-byte packets of USB MIDI, [USB MIDI 1.0, chapter 4](https://www.usb.org/sites/default/files/midi10.pdf) |
| `played.cpp` | what is played on the gear, without what the gear only gives back |
| `descriptors.cpp` | finds the MIDI part of a device |
| `usb_gear.cpp` | the USB port, made from `host/esp32-web/main/usb_midi.cpp` |
| `gear.cpp` | puts these together, keeps the settings, moves the light |
| `member.cpp` | the bridge in a band: its name, its settings on the main board, and from there to the gear |
| `keeper.cpp` | Solo or Band, kept in flash, and whether the band holds a key on the gear |
| `bridge_web.cpp` | the small page and the firmware update |
| `guide_files.h` | the guided tour of the page, generated from docs/manuals/bridge.md |
| `upload.h` | the time limit of an update, and no second one before the restart |
| `commands.cpp`, `console.cpp` | the console |

The code of an instrument in the band (`unit.cpp`, with `instrument.h` as its interface), the radio, the Wi-Fi, the light and the text helpers are used from `host/esp32-web/main`. Their own files there include the `board.h` beside them, the one of the SID, for the places of their tasks: the band at priority 18 on core 1, below the USB of the gear.

Tests on a PC, with Python 3.7 and a g++ with threads:

    python host/midi-unit/tests/run.py OUTPUT
    python host/midi-unit/tests/run.py OUTPUT --bugs

OUTPUT is a folder for the programs. `port_test` plays at random into a strict piano behind a small adapter, `usb_test` runs the real USB code against a made-up port whose device stalls, takes nothing, fails for good, gives everything back or is unplugged. `played_test` has somebody play while the band plays the same gear. `upload_test` sends an update that drips, waits, comes quickly or comes twice. `band_test` has the real code of the main board play the bridge over a radio that loses, repeats and delays, with restarts of both. `--bugs` plants one bug after the other and wants to see the check that is for it fail.
