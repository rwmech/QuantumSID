# QuantumSID web player and MIDI host

Firmware for an ESP32-S3 N16R8 board (16 MB flash, 8 MB octal PSRAM) wired to the sound module. It serves a web page that plays .sid tunes and edits sounds, and it lets a USB MIDI keyboard play the module.

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../../LICENSE`.

Status: builds without warnings, page tested against a made-up board on a PC. On a real board (2026-12-19) the page is in use, 24 tunes were uploaded from it, they play on the module and were still there after two firmware updates over USB. Not tested there yet: a phone that opens the page by itself, joining your Wi-Fi, and a keyboard.

## Wiring

Three signal wires and ground, see [the test module](../../hardware/test_module/README.md).

| ESP32 pin | Module pin | What it does |
|---|---|---|
| 16 (RX) | GP0 | module to ESP32 |
| 17 (TX) | GP1 | ESP32 to module |
| 18 | GP2 | BUSY |
| GND | GND | ground |

- The port marked COM or UART powers the board, flashes it and shows its console at 115200 baud.
- The port marked USB is for the keyboard. It can flash the board too, see "Flashing over the port marked USB".
- GPIO19 and 20 are that USB port and GPIO33 to 37 belong to the PSRAM. Leave them alone.

### The light on the board

The RGB light of the dev board, on GPIO 48, shows what the module plays: voice 1 green, voice 2 blue, voice 3 amber, like the light on the module. Dim blue means nothing is playing. Red for 3 seconds means a tune that would not play, a module that stopped answering, or sound that is off. Its brightness is on the Settings page, from 0 (off) to 100. It starts at 25, which is 15 of the 255 steps the light has. The pin is `kPinLight` in `main/board.h`. Not tried on a board yet.

## Build and flash

Once, from the top folder of the repository:

```
git submodule update --init --recursive host/esp32-web/components/esp_littlefs
```

A new `git worktree` has no submodules of its own, and the build then stops at CMake with `Failed to resolve component 'esp_littlefs'`, the synth with `third_party/amy/src is not a directory`. A worktree or checkout on the same PC that has them can fill it without the internet: `git -c protocol.file.allow=always -c submodule.host/esp32-web/components/esp_littlefs.url=FOLDER submodule update --init host/esp32-web/components/esp_littlefs`, where FOLDER is that submodule's git folder (`.git/modules/...`, or `.git/worktrees/NAME/modules/...` for a worktree). littlefs inside it is named `main/littlefs`, and AMY `third_party/amy`.

Then in this folder:

```
pio run
pio device list
pio run -t upload --upload-port PORT
pio device monitor --port PORT
```

- With wires 7 to 9 fitted, power the Zero and this board at about the same time, so both are plugged in while you flash.
- `pio run` builds this firmware. The same project holds a second one for another board, the main board of a band: `pio run -e mainboard`, see [its README](main_board/README.md). Each refuses the update file of the other.
- Put the ESP32's port in place of PORT, such as COM5 or /dev/ttyUSB0. `pio device list` shows all ports: the one with `VID:PID=2E8A:0009` is the Zero, do not use that one. Without a port PlatformIO picks one itself and may get the Zero.
- Needs PlatformIO with platform espressif32 6.10.0 (ESP-IDF 5.4.0). The first build on a new PC lets PlatformIO fetch that platform. The build script itself downloads nothing: ESP-IDF's component manager and pip's index are switched off, so a missing part is an error and not a surprise.
- On Windows set `PYTHONUTF8=1` and `PYTHONIOENCODING=utf-8` first, or ESP-IDF's scripts can stop on a character the console does not know.
- `pio run -v` fails while it prints its last command. That is PlatformIO's SCons, the plain build is fine.
- `esp_lcd` of ESP-IDF is left out in `CMakeLists.txt` (`EXCLUDE_COMPONENTS`), here and in the synth and the MIDI bridge. Nothing needs it, and the compiler crashed on its `rgb/esp_lcd_panel_rgb.c` again and again ("esp_lcd_panel_rgb.c:686:1: internal compiler error: Segmentation fault", "during RTL pass: ira"), four times on 2026-12-24. If a build stops in `sections.ld` because a library is missing, such as the first one after this change, delete `.pio/build` and build again: PlatformIO keeps a list of the libraries. If the compiler crashes on another file that is fine, run the build again, it goes on where it stopped.
- Two `pio run` at the same time in one project folder get in each other's way ("[WinError 145] The directory is not empty" and a PermissionError on `packages.lock`). Build the images one after another, or each in a copy of its own.
- The first build writes `sdkconfig.esp32s3` (`sdkconfig.mainboard` for the main board), and later ones keep its values even where `sdkconfig.defaults` has changed. `tools/check_config.py` compares the two on every run of PlatformIO, an upload too, also when nothing is built again, and stops it with a list of what differs. Then delete the file and build again: it is made anew. `python tools/check_config.py sdkconfig.defaults sdkconfig.esp32s3` does the same check by hand. For the main board add `main_board/sdkconfig.defaults` before the last name, and in `custom_sdkconfig_defaults` in `platformio.ini` if another file joins `CMakeLists.txt`.
- Two builds of the same source can differ byte by byte, because the files are linked in another order. Compared on 2026-12-19: same size, the same 8434 symbols, 141 inputs in another order. So compare sizes and symbols, not files.

Later updates do not need the cable. In the page open Settings, Install an update, and choose `.pio/build/esp32s3/firmware.bin`. The board checks that the file is meant for it, installs it beside the running one and restarts. The new one is kept once it has run for 30 seconds and its page can be reached over Wi-Fi. Until then every restart brings the old one back.

Anyone on the same network can install firmware. There is no password. This goes for the board's own network too, see "What an open network means".

Flashing over the cable always starts the first of the two slots. After an update from the page the newest firmware may be in the second one, so flash again if the version under Settings is not what you expect.

### Version and build

The header of the page shows the firmware under the name, such as `0.1.0 1229761`, and so does Settings. The synth and the MIDI bridge show theirs the same way.

- The first part is `PROJECT_VER` in `CMakeLists.txt`. The band reads its three numbers too.
- The second is the commit that it was built from, 7 characters of its hash. A build from a tree with changes that are not committed, new files included, ends in `-dirty`. One without git, such as from a copy of the files, says `unknown`.
- `tools/build_id.py` writes it into `main/generated/build_id.h` at the start of every build, and only when it changed, so nothing is compiled again for nothing. It runs every time because PlatformIO runs CMake only when a `CMakeLists.txt` or the `sdkconfig` changes: a version from `git describe`, which ESP-IDF can make by itself, would stay at the commit of the first build. `python tools/build_id.py` prints the id of the checkout.
- No date or time goes into the id, so two builds of the same commit have the same one. ESP-IDF still puts the time of the build into the image (`CONFIG_APP_COMPILE_TIME_DATE`), and the images differ in their order too, see above. The page shows neither.

### Flashing over the port marked USB

The port marked COM or UART is the easy way: its console works, and an ordinary reset over it starts the board. The port marked USB can flash too, but not if you have bridged the USB-OTG pads for a keyboard. Then never plug a computer into it, see [the test module](../../hardware/test_module/README.md).

- If the software on the board uses that port as a USB device of its own (seen with `VID:PID=303A:4001`), esptool cannot reset it. Its normal reset, its `usb_reset` and opening the port at 1200 baud all did nothing.
- Then do it by hand: hold BOOT, tap RST, let go of BOOT. The board comes back as `VID:PID=303A:1001` under a new port number, so run `pio device list` again before you flash.
- After that, esptool's hard reset left the board in flash mode. Tap RST to start the new firmware, or give esptool 4.11 `--after watchdog_reset`.
- The port then disappears from the PC. That is normal, the firmware has taken it for the keyboard. The console with the Wi-Fi name is only on the port marked COM or UART.
- Other ESP32 boards on the same PC can show the same USB ID. Make sure you have the right one before you write to it: this one is an ESP32-S3 with 16 MB of flash and 8 MB of PSRAM.

## First connection

Not tried with real phones yet. If a step goes differently on yours, that is worth a bug report with the model and the Android or iOS version.

- Join the network `QuantumSID-` and four characters with a phone, tablet or PC. It has no password. The console prints the name too.
- The page should open by itself, or behind a message such as "Sign in to network". If it does not, type in `http://192.168.4.1`: the board only knows the names that common phones and systems test a network with, and yours may use another. The device says the network has no internet. That is right, stay connected.
- Choose your own Wi-Fi from the list, type its password and press Join. Go on without Wi-Fi skips this, and Settings has the same choice later.
- The page then shows the new address, as `http://quantumsid.local` and as a number. Connect your device to your own Wi-Fi again and open one of the two. If the page closes before you have read it, try `http://quantumsid.local`, or join the board's network again within the minute.
- The board's own network stays up for another minute, then goes off. It comes back whenever yours cannot be reached. The normal page opens then, with a line that leads to the Wi-Fi settings.
- The board then tries your Wi-Fi again every minute while no device is on its own network, and every 5 minutes while devices are on it but nobody has the page open. A page counts as open until a minute after its last sign of life. While one is open the board does not try, so close the page, or join from it.
- A try takes up to 20 seconds and can throw devices off the board's network for a moment.
- Anyone on your network can open the page, it has no login. Do not forward it to the internet.

### What an open network means

- While the board's own network is on, anyone in range can join it, use the page and install firmware. Such firmware could read the Wi-Fi password saved on the board.
- On Solo anyone in radio range can also take this board into a band with a made-up main board, and it then leaves your Wi-Fi until you set it back to Solo. Nothing is lost by that.
- It is on at the first start, and again each time your Wi-Fi cannot be reached, for example while the router restarts.
- The password of your Wi-Fi goes through the air unencrypted when you type it on that network. Somebody nearby who records it at that moment has it.

## In a band

A main board can play this one by radio, beside whoever plays it here. It runs between two boards since 2026-12-20. Tested on a PC only so far: being found and added by the main board, only for now, and looking on other channels.

- Settings has Solo and In a band. It starts on Solo, and there everything is as it was before.
- The easy way in: switch this instrument on and open the page of the main board. It looks for instruments nearby, lists this one within a few seconds, and one key adds it. The switch here moves by itself then.
- While this instrument is on your home Wi-Fi its radio has to stay on the channel of that network. A main board on the same Wi-Fi finds it. One that is somewhere else does not, unless it happens to be on the same channel. Then set it to In a band here and choose the main board, or use Forget this network.
- On its own network it looks around: with no CALL from a main board for 10 s, nobody on its network and nothing playing, it scans for main boards on the other channels, every 30 s for 5 minutes and then every 2 minutes. If there is one it moves its own network to that channel for 10 s to listen. A scan takes 2 to 3 s by calculation. A key ends it, and does not wait for it: keys go from USB to the module without the radio. Slowest key on the Stats tab shows that on the board.
- A main board can add it only for now or always. Always: it comes back by itself after each start. For now: it is free again as soon as either of the two starts again. Out of reach for a while is not the end in either case.
- As long as it is in a band, no other main board can take it, also while its own is away. After a start it looks for its own for 15 s, and from then on any main board can add it until its own is back. The same goes when its own main board is there and has not let it in for 15 s, for example because that one has forgotten it.
- Taken out of the band, it goes to Solo and its own network, or to your Wi-Fi, and is free at once.
- The other way in, from here: set it to In a band, press Look for main boards and choose yours. Its network is named `QuantumBand-` and four characters, and the list shows its address too. This board then goes by that address, so another network with the same name does not get it. If the address of your main board has changed, for example with a new board, choose it in the list again. Then let this board in on the page of the main board.
- This board then is on the network of the main board, and its own network goes off. Its page is the same, at the address that the page of the main board links to.
- On that network it answers only to a name of its own: `quantumsid-` and the four characters of its hotspot, for example `quantumsid-12ab.local`. Several units can be there, and with one name for all you would never know which one opens. Everywhere else it answers to `quantumsid.local` as well.
- A saved home Wi-Fi rests as long as a main board is chosen, and comes back with Solo or Leave this band. A board cannot be on two networks at once.
- The keyboard here, every open page and the main board each have their own held keys, so all of them can play at the same time. When the radio goes quiet for 0.3 s only its keys end.
- The keyboard here and the one at the main board have their own pedal, wheels and pressure as well. A pedal holds the notes of its own keyboard. Where the sound has one value for both, such as the bend of a part or the volume, the one who moved it last sets it. When a player leaves, what he moved goes back, unless the other one moved it since. A volume that gets louder that way does so with the next note.
- A SID still has 3 voices for everybody. With more notes than that the oldest one ends, and notes that only a pedal holds go before those of held keys, the same as on Solo.
- The main board sees 254 settings of this board and can put a knob or slider on each: volume, Silent, the voices of the tune, the chip, transpose, which sounds play, and everything in the editor for each of the three sounds. Its buttons can also start, stop and change tunes. What moves there moves on the page here, and the other way round.
- The keyboard at the main board gets its own profile here, as if it were plugged in. A keyboard in the USB port of this board goes first: with both, its profile counts for both. Anybody can send names by radio, so a keyboard at the main board never takes the place of a profile that is stored, and only one a minute gets a new one. Until then it plays and its knobs can be mapped, but that is forgotten with the next keyboard, and the MIDI page says so.
- The keyboard in the USB port of this board can play the band as well, once the main board asks for it with PORT (docs/band-protocol.md, "Keys from the port of a unit"). With 1 it plays here and a copy goes to the main board, with 2 it only goes there. Then only the ends of notes are played here, so that none hangs, and everything while the page waits for a knob to map. A change lets go of what the keyboard holds, here and there: here in the USB task, which alone plays that keyboard. When the keyboard is pulled out, its stream fails, or 128 messages wait for the radio task, the main board lets go of all it holds from it, and what waited is dropped, so that no note can hang there. The queue is in PSRAM. PORT counts only in the band, and without the band it is 0 again. This board says it can do that, the main board does not ask for it yet.
- The switch "The band uses the keyboard plugged in here" under Band, on from the factory and kept over restarts, is setting 6 for the main board too, and the last change on either side counts. Off, the port stays 0 whatever the main board asks, and nothing of that keyboard goes to the band. What the main board asked meanwhile counts again once it is on (docs/band-protocol.md, "The switch of the instrument").
- Silent, set from the main board, ends when this board leaves the band or the main board has been gone for a minute. It is not kept over a restart either.
- A tune that the main board starts for a certain moment waits here for it, by the clock both boards share, to about 10 ms. The time the sound module needs to load the tune comes on top. Without the network this board goes on counting by itself for 5 minutes, which is at most 12 ms off by then (two crystals of 20 ppm, worked out). Stop on this page cancels it too.

The radio looks after itself. All of this is tested on a PC only:

- Notes, knobs and settings need only the radio and not the network of the main board. If that network drops while the main board is still heard, everything plays on and the board tries to join again: at once, then after a pause of 1, 2, 4 and then 8 s each time. A try that does not find the network makes the radio deaf for about 2 s, so it does not try while anything sounds here or a key came within the last second, notes by radio included. Its own network stays off while the main board is heard, for 45 s at most: then it comes on all the same, so that the page can be opened. It comes up on the main board's channel, so the radio goes on and held notes too.
- If the main board moves to another channel the connection ends after 3 s without a sign of it, and the next try looks on all channels.
- Out of reach, what the radio held ends after 0.3 s. Back in reach after any time, the board has its place, the main board has its settings and nothing hangs.
- If nothing goes out or comes in for 5 s although it should, ESP-NOW starts again, at most once in 10 s.
- One message is in the air at a time. If ESP-NOW has not said how it went after 100 ms, it counts as lost and the next one goes. A word that comes later is still known as the word about that one, by counting, and does not count for the next. Should ESP-NOW ever skip a word, the count is put right by itself: after two messages that waited 100 ms each for one skip, three for a run of skips, also with several peers mixed. That holds for a run of 32 or more as well, though the board then no longer knows whom the first word after it was about: a word that late from the peer in the air counts as late, not as unknown. Before that every word after such a run was given up for ever, and the radio of a unit was never started again either, since the main board's HEREs kept it looking good. A wrong guess is put right at the next pause.
- The Stats tab counts the gaps of more than a second, with the longest one. Switching the main board off is none.

Nobody gets locked out. After power-up the board looks for the main board for 15 s, and then opens its own network. If it hears the main board but sounds all that time, so that it could not try, it waits on, for 45 s at most. It also opens its own network when it has not heard the main board for 10 s, for example because that was switched off, or when it hears the main board but has been off its network for 45 s. It goes back by itself, but not while anything sounds, a key came within the last second, a tune or a demo plays or a file comes in. If the main board is there and joining still fails, it tries again after 1, 2, 4 and then every 5 minutes, and its own network is on in between.

## Tunes

- Drop .sid files on the page or use Add tunes. Up to 2000 tunes, 11.9 MB.
- A file that is no SID tune, is damaged or does not fit in C64 memory is refused, and the page says why.
- PSID tunes are what the module is made for. RSID tunes are accepted and tried, but many need a whole C64 and stay silent.
- SID files do not say how long they last. The board works it out by running each tune silently, in the background, while you use it. The deck then shows the time and the length, such as 1:12 / 4:37, and the list has a column for the song that starts first. Tunes that were there before an update are worked out once.
- The length of a tune that loops is the intro and one pass. "About" means that the notes repeat after that time but the sound does not quite.
- About one tune in ten gets no length (measured on a PC). The page then says "length unknown", and while a tune still has its turn to come "working out the length".
- To type one in, tick the tune and press Length. Choose the song and enter minutes and seconds, from 0:01 to 60:00. What you typed always wins. Leave it empty to go back to what the board worked out. For a song that says "ran out of time" or "the board crashed at it" there, saving it empty lets the board try once more, for up to 5 minutes of work. Ask for as many songs as you like, each gets its turn, also after a restart.
- With Go on to the next tune, a tune ends at its length. The time under With no known length, go on after is only for tunes without one. If a length arrives when the tune is already past it, the pass that is playing is finished first. Without Go on nothing stops a tune.
- The work waits while you hold a key, for a second after the last key or knob, and while the demo of a sound plays. How long it takes for a whole library on the board has not been measured. The Stats tab says how many tunes are left.

- Each of the three voices of a tune can be switched off with the speaker beside its scope, so that somebody else can play that part. It is remembered for each song of a tune on its own, and goes away with the tune. The voices of the built-in demo always start switched on.
- The speaker beside the volume slider makes the board silent and leaves the volume where it is.

## Sounds

- The list has one line for each sound: its name and how many notes it plays at once. Point at it, or go there with the arrow keys, and a card beside the panel says what it is like, which keys suit it and how many voices a note takes. On a touch screen tap the sound, the same words are then under its name.
- Your own sounds come first. Search by name, kind or any word of the description, and narrow it down to chords, to one note or to a kind. The number beside the search says how many are left, and Clear shows all again. The keys beside the name, previous and next, go through what is left.
- The list is in a panel with tabs: Sounds, Filter, Stats, and Knobs for what your keyboard's knobs do. The small key left of the tabs closes the panel, and Open the panel in the same place brings it back, at every width. B on your computer keyboard does both. With it away the live scopes are larger, the filter joins them as a fourth, and the name with previous and next stays on top while you scroll. On a phone only the panel goes. Nothing you hold or hear stops, not with another tab either. Your browser remembers the tab, and whether the panel is open, for wide and for narrow windows apart.
- The small play key on a row plays a short phrase with that sound. Your own sound and its unsaved changes stay as they are. It ends by itself, with a second press, with a key on any keyboard, with a tune, or when the page that started it closes.
- A SID has 3 voices. A sound with 1 voice in each note plays up to 3 notes, one with 2 or 3 voices in each note sounds fuller and plays one. With three sounds at once each has one voice and so one note. The page says which it is and why.
- The scopes at the top are live. The pictures under each oscillator and the filter are drawn from the settings and stand still.
- The Filter tab shows two curves. As set is where Cutoff and Resonance stand, and the orange point on the picture moves it: sideways for the cutoff, up for the resonance, or with the arrow keys. Now is the filter of the chip at this moment, with the envelope, the sweep and your knobs in it. While nothing sounds there is only as set.
- The sliders there are the same ones as in the editor's Filter box. Moving one moves the other. The 6581 filter curve below them belongs to the whole board and not to the sound, and the picture does not change with it.
- The Stats tab says how both boards are doing, with what is wrong on top: load, gaps in the sound, the link, memory, chip temperatures, and what the chips are. A filled lamp is good, a hollow one is worth a look. A value that a board does not measure has no row, so an older sound module shows fewer.
- The temperatures are those of the chips, which are warmer than the room. Espressif gives 1 degree for the one in the web board ([ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v5.4/esp32s3/api-reference/peripherals/temp_sensor.html)). The one in the sound module can be several degrees off. From 80 degrees on the page calls it hot.
- Undo changes goes back to the sound as it was saved.
- An i in a circle, here and on the other pages, explains what is next to it. Point at it, or click or tap to keep the text open while you try it out.

## Keyboard

- Plug in one class compliant USB MIDI keyboard, straight into the port marked USB with an OTG adapter. Most boards give no 5 V on that port until a pad on the back is bridged, see the test module README before you solder.
- A key stops a playing tune and plays the sound chosen under Sounds.
- One sound can use 1, 2 or 3 voices. Or three sounds use one voice each, split by key or by MIDI channel. See Sounds for what that means for chords.
- Program change picks a sound by its place in the list, counted from 0: 0 to 111 are the built-in ones, and your own start at 112. Built-in sounds that a later version adds take the numbers after the old ones, so your own then move up. MIDI stops at 127, so a program change reaches your first 16 sounds only. It changes the part on that MIDI channel when every part has its own channel, and part 1 otherwise.
- The computer keys A to L play as well.
- How hard you hit a key changes the sound only where a sound asks for it. Both settings are under Playing hard or soft, one for loudness and one for brightness. At 0 every key sounds the same, like on a C64.

### Use your keyboard

Plug it in and play, the page does not have to be open. Out of the box the pitch bend wheel bends by up to 2 semitones, the modulation wheel and pressing a key harder (aftertouch) give vibrato, the pedal holds notes, and controllers 7, 74 and 71 set loudness, brightness and resonance.

To give a knob, slider, button or pad another job:

- Click the small knob beside any control, on every page. A window opens next to it.
- Turn the knob or press the button. For aftertouch, press a key and lean on it. That is all, the control follows it from then on.
- In the same window you can set the lowest and highest value, turn it backwards, choose whether the sound may jump when you first touch the knob, take another knob, or remove it.
- The control then shows the name of its knob, lit: C21 is controller 21, A2 a pad or key by its note, Touch is aftertouch, Bend the pitch bend wheel. Point at it for the full name, click it to change it. A dashed mark waits until you turn the knob past the value that is set now.
- One knob can do up to 8 things. If it already does something, the window says what. Keep both, or choose Only this one to take the others off it.
- Escape or Cancel ends the waiting, and so does closing the page. After a minute it ends by itself.

The Knobs tab of the panel under Sounds lists everything your keyboard does, with the value each one has now. A row lights up when you move its knob, so that is also the way to find out which knob is which. Click a row to see the control it moves. The wheel, the pedal and the pressure have no control on the page, so they are changed there.

Under MIDI is the same list, up to 64 of them, with everything that can be set by hand: the channel, and for a button whether it switches or works only while held. The list marks a knob that waits: after a change of sound a knob does nothing until it passes the value that is set now, so nothing jumps. You can turn the waiting off for each knob.

When every part has its own MIDI channel, a knob or pedal works on the part that plays on its channel. Pads often send on a channel of their own, such as 10. A control mapped on a channel that no part plays on works on all parts. A part that is switched on takes over where the wheel, the pedal and the pressure are at that moment.

Aftertouch and the modulation wheel add to a setting and take it back when you let go. They never change the sound you save.

Each keyboard has a profile. It holds what the knobs do, the sounds and their unsaved changes, the split, the MIDI channel and the transpose. It saves itself and comes back when that keyboard is plugged in. A keyboard the board has not seen starts with the standard one. You can rename, duplicate, reset and delete a profile, copy it to another keyboard, and export it as a file for somebody with the same model. In a file from another board, a button that picks one of their own sounds goes by the name of that sound. If you have none of that name the list says so, and the button works once you save one and the profile is used again. There is room for 32. After that a new keyboard in the USB port of this board takes the place of the profile that was not used for the longest time.

If a profile cannot be saved, because the storage is full or damaged, the MIDI page says so for as long as that is the case. Delete some tunes, and the board saves it by itself.

Many keyboards have no aftertouch. Watch Incoming while you lean on a key: if no pressure shows up there, yours sends none, or it has to be switched on in the keyboard.

## Skins

Skin, at the top right of the page, opens a sheet with a small picture of each look: Default, which is the look the page always had, Light, Dark, Amber CRT, Synthwave, High contrast, C64 blue, Dune, Engage, Tendo, Bleton, Fruit Fun and Quantum. Click one and the page takes it at once. Each browser keeps its own pick. A skin changes colours and a few shapes, never where things are, and every one keeps the three voices apart. High contrast has text at 7 to 1 or more and a thick yellow ring around what has the focus.

Under "For colour blind eyes" in the same sheet are four more, one for each kind. Each was picked as those eyes see it, by a simulation, and nobody with one of the kinds has tried them yet:

| Skin | For | How common |
|---|---|---|
| Red-green, red weak | protanopia, protanomaly: red looks dark | red-green in all: 1 in 12 men and 1 in 200 women of Northern European descent [1] |
| Red-green, green weak | deuteranopia, deuteranomaly | the most common of the red-green kinds is deuteranomaly [2] |
| Blue-yellow, blue weak | tritanopia, tritanomaly: blue looks like green, yellow like pink | fewer than 1 in 10,000 people [1] |
| No colour at all | achromatopsia, often with eyes that light dazzles | 1 in 30,000 people [3] |

- In these four a key that records has a ring, a muted one a line through it, the row of steps that plays a frame, and the column of the chosen instrument a line under its name, so none of that hangs on a colour.
- No colour at all is made of greys, on a dim ground. The three voices are all bright there, and in the steps voice 1 is underlined and voice 3 bold. Eight scenes cannot be told apart by their greys alone, the first five can: go by the number and the name on the block.

Sources, all read on 2026-12-23:
- [1] MedlinePlus Genetics (National Library of Medicine), [Color vision deficiency](https://medlineplus.gov/genetics/condition/color-vision-deficiency/)
- [2] National Eye Institute, [Types of color vision deficiency](https://www.nei.nih.gov/learn-about-eye-health/eye-conditions-and-diseases/color-blindness/types-color-vision-deficiency)
- [3] MedlinePlus Genetics, [Achromatopsia](https://medlineplus.gov/genetics/condition/achromatopsia/)
- The simulation: G. M. Machado, M. M. Oliveira and L. A. F. Fernandes, A Physiologically-based Model for Simulation of Color Vision Deficiency, IEEE Transactions on Visualization and Computer Graphics 15 (6), 2009, with the matrices from [the authors' page](https://www.inf.ufrgs.br/~oliveira/pubs_files/CVD_Simulation/CVD_Simulation.html). For tritanopia these matrices are said to be weak, and [libDaltonLens](https://github.com/DaltonLens/libDaltonLens) takes H. Brettel, F. Viénot and J. D. Mollon, 1997, there, as the most accurate one. By that one the closest two of Blue-yellow, blue weak are 44 apart for the voices, 24 for the eight scenes and 39 for the first five, still easy to tell apart. Computed once on 2026-12-23, the build does not check it
- Red on dark is hard to read for protan eyes: M. Okabe and K. Ito, [Color Universal Design](https://jfly.uni-koeln.de/color/), 2002, changed 2008

The main board can give the band one skin, see its README. While it does, the page of an instrument shows that one and the sheet says so. It is the setting `skin` of the board, in `settings.skin` of `/api/state`.

## When something does not work

- No network to join: look at the console. No text at all means the cable is in the wrong port, or it only charges.
- The page does not open by itself: type in `http://192.168.4.1`. That is also the way for a phone that tests networks with a name the board does not know, see "Names the hotspot answers". If that fails too, switch off mobile data for the moment, the phone may be using that instead.
- An Android phone only says "no internet access" and offers no page: its Private DNS setting with a fixed provider keeps it from asking the board. Open `http://192.168.4.1`, or set Private DNS to automatic.
- The page stops answering at `http://192.168.4.1`, or the address on your Wi-Fi leads nowhere: your router may use 192.168.4.x too. The board's own network has these addresses, so with both on, nobody can tell which side an address is on. Give the router another range, such as 192.168.1.x. The main board of a band always has its own network on, so there this matters at all times.
- `quantumsid.local` does not open: some Android phones and company PCs do not look up such names. Use the address shown on the page and on the console.
- The page answers "Open this board by its address or as quantumsid.local": it was opened under another name. Allowed are an IPv4 address and `quantumsid`, or its own name such as `quantumsid-12ab`, alone or with `.local`, `.lan`, `.home`, `.home.arpa`, `.internal`, `.fritz.box` or `.localdomain`. This keeps other web sites from reaching the board through your browser.
- Your Wi-Fi is not in the list: the board only sees 2.4 GHz. Networks with WEP or with a user name (company networks) are left out because it cannot join them.
- "No module": check that GP0 goes to 16 and GP1 to 17, the ground wire, and the module's own USB power. Settings counts damaged and unanswered messages. Both rising points to a loose wire.
- "Module does not match": the two boards have firmware from different versions. Flash both from the same one.
- "Module sound off": the module failed to start its sound three times in a row and stopped trying. Unplug it and plug it in again.
- The keyboard stays dark: the port gives no power, see above.
- The keyboard lights up but the page does not name it: it may sit behind a hub, or have one built in. Hubs are not supported.
- "The tune storage cannot be read": the board never erases tunes on its own. The page offers to do it.
- Tune storage is empty after flashing: the partition table changed. See the warning in `partitions.csv`.

## Working on the page

`web/` holds `index.html`, `app.css`, `app.js` and `help.js`, for the skins `skins.css` and `skin.js`, and for the guided tours `guide.js`, `guide.css` and `tours.js`. The build packs them into the firmware gzipped, 111,988 B in all on 2026-12-23, of which the skins take 15.8 KB and the tours 16.5 KB.

The page of the main board takes parts of them: `app.css`, what stands in `app.js` between `// shared: on` and `// shared: off`, and what stands in `index.html` between `<!-- shared: NAME -->` and `<!-- /shared -->`. `tools/web_parts.py` cuts them out. `skins.css` and `skin.js` go in whole. Keep what only this board has outside of these marks, and run the page tests of both after a change inside.

```
python tools/mock_server.py
```

- Then open `http://localhost:8080`. It behaves like a board with made-up tunes and the real sounds and settings from `common/`.
- `/?find=pad,chords` opens the page with the list filtered, `/?chord=48,55,60` with keys held, `/?help=cutoff` with a help text open, `/?fold` without the panel, `/?tab=knobs#sounds` with another tab. `/?map=field%20cutoff&turn=b0,22,60#sounds` clicks the knob beside Cutoff and turns one, which shows the window for it.
- `--no-module`, `--old-module`, `--sound-off`, `--no-keyboard`, `--empty`, `--setup split` and `--sounds 125` show the other states. `--first-start` shows the first Wi-Fi setup and `--wifi-away` the page while your Wi-Fi is gone. `--no-live` refuses live connections. `--common` takes the sounds and the field table of another checkout. `--frozen` stops its clock and fixes its made-up figures, for the screenshots of the manual (docs/manuals/README.md); the page test runs without it.
- The made-up keyboard has knobs, pads and aftertouch. `/__midi?b0,74,64` sends a message as if it had, `/__plug?2` swaps it for another one, `/__refuse?1` makes the module refuse sounds, `/__full?1` fills the storage. `/__stats?{"module":{"underruns":4}}` makes up trouble for the Stats tab. `/__lengths` works out the lengths that are still missing. `/__odd?1` gives a Wi-Fi network a name full of markup, which the page must show as text, and `/__odd?0` takes it back.
- `http://localhost:8080/?test` clicks through the page and lists what passed. Restart the server before every run: the test changes its data. Run it at 1280 and 820 wide, and once with a coarse pointer, which also checks that a finger can hit the icons, the point in the Filter tab and the buttons in the window for a knob. Chromium takes `--blink-settings=primaryPointerType=2,availablePointerTypes=2` for that. With `--first-start` or `--wifi-away` it runs the checks for those instead.
- The field table in `common/` builds the sound editor. A new setting there shows up by itself, with its map icon.
- `data-map="target"` on an element is all it takes to give it a map icon, see `addMark` in `app.js`. The page test fails if a target of the board has none. Six have none on purpose, because they have no control on the page: the wheel, the bend, the pedal, the keyboard volume, brightness and resonance.
- `help.js` holds all help texts and a line for each built-in sound, and nothing else. Its head says how to write them. A setting or a sound without one fails `tests/help_test.cpp`. To put help anywhere, add `<button class="info" data-help="name"></button>` and a text with that name.
- Colours are variables, in the block `:root, [data-skin]` at the top of `app.css`. No colour is written anywhere else in `app.css`, `web_main/main.css`, `web_main/loops.css`, `web_main/arrange.css` or `web_main/tracker.css`: take a variable, or add one there and give it a value in every skin. `tools/check_skins.py` stops the build on a colour written anywhere else.
- `skins.css` sets those variables for each skin, and a few shapes. A skin never moves or hides a control. `skin.js` has the list of skins with their numbers, which never change because boards store them, and the Skin sheet. The pick is kept in the browser under `qsid-skin`.
- `tools/check_skins.py` runs with every build and stops it when a text in any skin has less than 4.5 to 1 against its ground (7 to 1 in High contrast), a mark less than 3 to 1, two voices are less than 30 apart in CIELAB, or two of the eight colours of the scenes of a song (`--s1` to `--s8`) less than 20. Alone it lists the lowest text pair and mark of each skin, `--all` every pair.
  - It reads every rule of `app.css`, `main.css`, `loops.css`, `arrange.css`, `tracker.css`, `guide.css` and `skins.css` that sets both a colour and a background, and takes the pair of it in every skin. A rule under `[data-skin="x"]` counts for that skin only. Its lists add the pairs that no single rule shows, such as text on a panel. A new pair of that kind goes into them, one that only a skin has into a comment `pairs:` in its block.
  - A gradient counts at its worst stop, lines of 3 px or less aside. A colour with transparency is laid over what is under it, down to the skin's `--ground`.
  - A disabled control needs no contrast (WCAG 2.2, 1.4.3), and is left out.
  - The four skins for colour blind eyes are checked once more as those eyes see them, at full strength: every contrast, and in CIELAB the distance of the voices, the scenes, the first five scenes, and the pairs that say something (play, record and rest, lit and quiet, a word and an error, pressed and not, the row that plays). For No colour at all it is the distance in lightness, and every colour of it has to be a grey, because eyes without cones weigh red and blue differently from the formula. The bars are in `EYES`. The matrices are applied to linear light: the authors' page does not say it, but the model adds up the light of the screen's phosphors.
  - What it reaches on 2026-12-23, the closest two of each as those eyes see them, and the default beside it:

| Eyes | Skin | Voices | Eight scenes | First five | Pairs and rows |
|---|---|---|---|---|---|
| red weak | made for them | 61 | 28 | 46 | 31 |
| | Default | 44 | 6 | 6 | 18 |
| green weak | made for them | 72 | 29 | 46 | 34 |
| | Default | 34 | 4 | 4 | 11 |
| blue weak | made for them | 51 | 24 | 42 | 39 |
| | Default | 66 | 7 | 7 | 10 |
| no colour, lightness only | made for them | 15 | 5 | 10 | 10 |
| | Default | 5 | 0 | 0 | 3 |

  - Run alone it lists these figures for every skin and every kind. Those of the other 13 are only for information and stop nothing.
- The Skin sheet is one group of radio buttons: the Tab key stops at the picked one, the arrow keys pick the next. A screen reader says the name of a skin and then its small line, and nothing about its picture. The four for colour blind eyes are a group of their own in it, so that the heading, which the arrow keys pass by, is said on the way in. The Skin key has the name of the skin that shows as its description, which is said again when the sheet closes. Tab after the last key of the sheet goes to the browser itself once before it comes back: every dialog does that. The focus goes into the sheet when it opens and back to the Skin key when it closes. Keys pressed in it stay in it: both pages listen for keys on the window, and the Looper once took Escape and wrote notes into the loop behind the sheet. `main_board/tools/skin_keys_test.py` presses real keys on the SID, the Looper and the Arranger to check that. It needs Brave, so it does not run with the PC tests.
- Keys take their colours from `--key`, `--key-ink`, `--key-edge`, `--key-hover` and the `--key-strong` ones. A skin that wants keys of its own sets those variables, never a rule on `.key`: such a rule wins over the states of a key (armed, muted, taken) and paints them all alike, as Engage did.
- A skin must not change the size or place of anything, touch targets included. A shape of its own, such as the rounded blocks of Engage, is drawn by a `::before` with `position: absolute` behind the element, which moves nothing. The page tests of both pages go through every skin on every screen and fail on a control that moves, hides, or gets smaller than 44 px under a finger.
- The header is full on a tablet. From 721 to 1100 px the menu goes without its icons and the gaps get smaller, so that the Skin key fits. Up to 1400 px the mark of the header's tour and the stripes go, for the Guide key (`web/guide.css`), and the band's page tightens its header from 721 to 860 px (`web_main/main.css`). A new key in the header needs its own room: go through the widths from 721 to 1300 on both pages, fine and coarse pointer, and look that nothing ends past the right edge.
- Canvases (scopes, the filter curve, the loops) read their colours when they draw, and draw again on the event `skin` that `skin.js` sends on `window`.
- `--skin 4` makes the mock a SID whose main board has given the band a skin, Amber CRT here.
- The guided tours: `guide.js` and `guide.css` are the engine, the same on every page. `tours.js` is made from `docs/manuals/sid.md` by `python docs/manuals/tools/manual.py tours`, never by hand, and the printed manual comes from the same text. The page only carries hooks: `data-guide="name"` on a part that a tour is about, and the Guide key, which `guide.js` puts into the header itself. How to write a tour: [docs/manuals/README.md](../../docs/manuals/README.md). A tour never presses anything that sounds or changes a setting, and the page test checks that it sends nothing to the board.
- Everything must come from the board. The page has to work on the hotspot, without internet.
- The pixel icons are drawn on a grid of 12 by 9.
- The paint in the corner is one drawing of 800 by 800 with its centre at the top right. The header hides the top 60, and on the Player screen the panel covers everything below 190, so what matters sits between the two.

## Tests on the PC

```
python tests/run.py
python tests/run.py --bugs
```

- They cover the help texts, the demos, the DNS answers, the choice who gets the portal page, when a home network that was away is tried again, what each knob does, profiles and the files people import, the note handling, the timing of the serial link and of slow requests, when an update is kept, the colours of the light, the order of the tune list, when the module is asked for its figures, which errors of the link count, how long a tune plays and the files that keep it, and the load of a core.
- There are four programs. `settings_test.cpp` and `player_test.cpp` have the real `settings.cpp` and `player.cpp`, which the others replace. `board_test.cpp` runs the real MIDI, sound, profile, library and storage code together, with files in memory and a stand-in for the module. It also works out the lengths of small made-up tunes with the real 6502. One of its tests does 300,000 random things, from turning a knob to another profile, and works out by itself what the module should have after each. It also fails if the volume goes up by itself, above all while something still rings, or if the module is silent though no control was left at 0. `tests/stub/` holds what it needs of ESP-IDF.
- They do not cover `web.cpp`, `health.cpp`, `crash_trace.cpp`, `usb_midi.cpp`, `link.cpp`, `stats.cpp`, `wifi.cpp`, `name_service.cpp`, `unit.cpp` and `sid_unit.cpp`. Of `player.cpp` they cover which tune comes next and tunes that cannot be played, of `settings.cpp` what the module is told, several changes at once and saving again. So nothing checks that the web server passes on which page asked for a knob, or that it tells `Proof` when an update is installed. The parts behind both are tested. In the band that leaves untested how `unit.cpp` starts the radio again, takes its address on the main board's network for a sign of the connection and reads the shared clock every 50 ms, and how `wifi.cpp` carries out what `BandNet` and `BandSearch` decide: which mode, channel and network it sets.
- Needs a C++17 g++ on the path, or `--cxx`, and the cJSON that came with ESP-IDF.
- `--bugs` plants one bug after another in a copy and checks that the right test goes red. A new test gets a bug there. `--jobs N` sets how many compilers run at once (3 from the start), and `--part K/N` runs the K-th of N parts of the bugs, so that copies of the tree can share them.
- Without a filter or `--bugs`, `run.py` first runs `tools/tools_test.py`: the numbers of the settings and the skins in code and docs, that `build_id.py` takes no lock in git, that the manuals take Brave only, and that `check_skins.py` takes the worst stop of a gradient, the skin's own ground and the pairs of the rules. Every skin must pass it.

## Names the hotspot answers

A PC can be on the hotspot with one adapter and on the internet with another. Windows then asks the DNS servers of all its networks at once, and if several give an address, the order of the networks decides ([Microsoft](https://learn.microsoft.com/en-us/windows/client-management/mdm/policy-csp-admx-dnsclient), DNS_SmartMultiHomedNameResolution). So the board gives its address only for `quantumsid`, alone or with the endings listed above, and for the names below. They exist to test a network and serve nothing else. Every other name gets REFUSED at once, whatever the type of question.

| System | Names | Source |
|---|---|---|
| iPhone, iPad, Mac | `captive.apple.com` | [Apple](https://support.apple.com/en-us/101555) |
| Android | `connectivitycheck.gstatic.com` | [Android source](https://android.googlesource.com/platform/frameworks/base/+/refs/heads/pie-release/services/core/java/com/android/server/connectivity/NetworkMonitor.java) |
| Android | `connectivitycheck.android.com` | [SANS ISC](https://isc.sans.edu/diary/33172) |
| GrapheneOS | `connectivitycheck.grapheneos.network` | [GrapheneOS](https://grapheneos.org/faq) |
| Android phones sold in China | `connect.rom.miui.com` | a [forum post](https://forum.netgate.com/post/810540), nothing official found |
| Windows 10 and 11 | `www.msftconnecttest.com` | [Microsoft](https://learn.microsoft.com/en-us/windows-server/networking/ncsi/ncsi-frequently-asked-questions) |
| Windows before 10 version 1607 | `www.msftncsi.com` | the same page |
| Firefox | `firefox-portal-detection.com` | [Mozilla](https://source.firefox.dev/docs/networking/captive_portals.html) |
| Firefox, earlier | `detectportal.firefox.com` | [SANS ISC](https://isc.sans.edu/diary/33172) |
| GNOME, KDE | `nmcheck.gnome.org`, `networkcheck.kde.org` | [Wikipedia](https://en.wikipedia.org/wiki/Captive_portal) |
| Ubuntu | `connectivity-check.ubuntu.com` | [Ubuntu](https://ubuntu.com/core/docs/networkmanager/snap-configuration/connectivity-check) |
| Debian | `network-test.debian.org` | [Debian mailing list](https://alioth-lists.debian.net/pipermail/pkg-utopia-maintainers/2017-April/021686.html) |

- Samsung: no name of its own was found. Reports show Samsung phones asking for `connectivitycheck.gstatic.com`.
- Left out, because they are real sites that the PC needs: `www.google.com` and `play.googleapis.com`, which Android tries as well, `www.gstatic.com` and `clients3.google.com` (Chrome), and `www.apple.com`. In the source of Android 9 the portal found under the first name is enough, even if the test over HTTPS fails. Later versions were not checked.
- `dns.msftncsi.com` is left out too. Windows expects one fixed address for it. The board's own would be wrong, and the right one would claim internet.

What this means for a Windows PC with the internet on another adapter:

- Documented by Microsoft, in the page above and in [KB 4494446](https://learn.microsoft.com/en-us/troubleshoot/windows-client/networking/internet-explorer-edge-open-connect-corporate-public-network): the test runs and is judged for each network adapter on its own, and behind a portal only that adapter is marked as local. Tests start when a network changes, not by a clock. Opening the browser on joining such a network is intended. If a test fails by mistake, the warning goes away once Windows sees normal traffic get through.
- Concluded from that, not tried: the PC as a whole stays online, and the browser opens once for each time you join, not again and again. A refusal never wins against an address from the other network, because only addresses are compared. If Windows prefers the hotspot over the other network, it could use the board's answer for `www.msftconnecttest.com` there too and show "no internet" for a short while.

## Things learned the hard way

- Internal memory is the scarce one: stacks, the radio and DMA need it. So everything above 2 KB that a program part asks for without saying which goes to the PSRAM (`heap_caps_malloc_extmem_enable` in `main/main.cpp`; ESP-IDF starts at 16 KB, and an answer of 100 KB took 24 KB of the internal memory for a moment while it grew). The held keys, the knob maps and the state of the band are there too (`in_psram` in `main/util.h`), and the task of the band only exists once a main board was chosen. Memory on the Stats tab has the lowest point since the start.
- Flash writes normally stop all code that runs from flash, and that would hold up notes during an upload. `CONFIG_SPIRAM_XIP_FROM_PSRAM` copies the code into PSRAM at boot so it keeps running, and `CONFIG_UART_ISR_IN_IRAM` does the same for the serial interrupt. By the ESP-IDF documentation this is enough. It has not been measured: play during an upload and read "Slowest key" under Settings.
- The live view and the keys on the page pause during an upload, because one task serves all requests. The USB keyboard has its own tasks and does not wait for them.
- ESP-IDF 5.4 marks its USB hub support as experimental, so it is off.
- A CSS variable whose value uses `var()` is worked out on the element that declares it, and its children inherit the result. Declared only on `:root`, `--glass: var(--panel)` stays the default panel even under `html[data-skin="light"]`, which sets its own `--panel`. So the default block is declared on `:root, [data-skin]`, and every derived variable is worked out again where a skin is set.
- A stalled MIDI endpoint needs more than a clear: after CLEAR_FEATURE the interface is released and claimed again, or the two ends disagree on the next packet.
- The web server calls a WebSocket handler once right after the handshake, and that is where the Origin check sits that keeps other web sites out. ESP-IDF is pinned to 5.4.0: a newer one skips that call, so the check would have to move before an upgrade. The close callback has to close the socket itself.
- A handler that returns ESP_OK without reading the whole body makes the web server read the rest (`httpd_req_delete` in ESP-IDF 5.4.0), with only the 5 s wait of each read, so as slowly as the sender likes while everybody else waits. Returning ESP_FAIL skips that and closes the connection, and the answer then says `Connection: close`. A GET with a body, a request that is turned away and a body above 3 MB go that way. What a refused upload still sends is read, so that the browser shows why, and that reading has a deadline like the rest.
- Every request has two deadlines (`Patience` in `timing.h`, used by `timed_recv` in `web.cpp`, through which the server does all its reading). The headers get 15 s from their first byte. Once they are in, `expect()` starts the clock again: 15 s plus the time for the body at 20 KB/s, which also covers what is read and thrown away. So headers that drip hold the server task for 15 s at most. Without it they could take the 5 s wait for each of their up to 2048 bytes (`CONFIG_HTTPD_MAX_REQ_HDR_LEN`).
- `uart_get_tx_buffer_free_size` does not count what the driver adds to every write. A 10 byte note takes 40 bytes of the buffer. `Wire` in `timing.h` keeps its own count, so a key never waits behind a full buffer.
- The hotspot's name has to be set before `esp_wifi_start`, or a network with another name shows up for a moment.
- A phone that joins asks for a page it knows, such as `http://captive.apple.com/hotspot-detect.html`. On the hotspot this board answers DNS questions for these names with its own address, and refuses all others. A GET under a name that is not the board's gets a small page that leads to `http://192.168.4.1/`. All other requests under such a name are refused as before, and on your own Wi-Fi all of them are.
- That page goes out with status 200. A redirect (302) is the other usual way, but recent Samsung phones are reported to take it as "no internet".
- DHCP option 114 can name a portal too, and ESP-IDF's example puts `http://192.168.4.1` in it. It is left out here: RFC 8910 wants the address of an API there, and RFC 8908 wants that over HTTPS with a valid certificate, which this board cannot have.
- The DNS socket is open only while the hotspot is, and is tied to that interface with `SO_BINDTODEVICE`. A check of the sender's address would not do: a home network may use 192.168.4.x as well.
- The small browser a phone opens for a portal may have no live connection. The page then asks for `/api/state` every 4 seconds at most.
- A board with no place left for one more page opens its live connection and closes it at once. So a connection counts for the page with its first message and not when it opens: until then "Lost the connection" stays, and the page waits longer before each try, up to 4 s. `/__crowd?1` of both mock servers does the same, and `tools/reader/check_pages.py` tries it.
- A browser keeps a page that was left for the Back key, with its live connection open, and the places on the board filled up with pages that nobody saw. So `connect()` gives the connection up at `pagehide`, without the notice, and connects again at once at `pageshow`. That try has 5 s and not the 15 s of the first one, so a board that is gone is told as soon as at any other time. The first try of a page goes on for its 15 s too, but the notice does not wait for that: it comes after 5 s without a connection. A browser does that only with a page that is not sent with `no-store`, so the mock servers send the same `Cache-Control` as the board. `/__pages` of both counts the connections, and with `/__crowd?2` nothing answers one.
- Joining moves the hotspot to the channel of your router, so a phone can lose it for a moment and close the page. That is why the page names the new address already while the board is joining.
- Sockets: lwIP has 20. The web server takes 3 for itself and up to 14 for connections, `quantumsid.local` takes 1 and the hotspot's DNS 1. That leaves 1. When all 14 are in use the one idle the longest is closed.
- Places for live pages: 6. A page that takes nothing for 10 s loses its place, and from 2 s on a new page may have it if there is no other. It is asked once more before that, since nobody may have tried to send to it meanwhile (`place_for_page()` in `main/timing.h`). A page that comes back with the same number replaces its old connection, and the one opened first is the old one, whichever number comes in first (`old_connection()` there). How low the memory falls while a page loads is in main_board/README.md, "Memory while a page loads".
- Known and left as it is: 14 new connections within a second, from a phone that tests the network with many at once or from somebody who means harm, can push out a live connection that was idle for that second. The page connects again by itself.
- `esp_netif_get_netif_impl_name` reports success and gives an empty name while the interface is not there yet, and `SO_BINDTODEVICE` takes an empty name as "all interfaces". `wifi::hotspot_interface` counts that as a failure, and the DNS socket is tried again a second later. No test on the PC reaches this.
- A device can rejoin the open hotspot by itself and stay for days. Its own tests of the network do not count as use of the page, or they would keep the board away from your Wi-Fi.
- A key that is not mapped takes no lock on its way to the module, only two atomic reads. The page hears of it after the serial port does. A test counts the locks. The time on real hardware has not been measured.
- `httpd_send_all` in ESP-IDF 5.4.0 calls the send function again as long as each call sends something, so a reader that takes 1 byte every few seconds could hold the server task for hours with one piece of an answer. All sending goes through `timed_send` in `web.cpp` now, with a deadline from `AnswerTime` and `Pace` in `timing.h` that moves on with each byte that goes out: a reader has to keep up 4 KB/s on average and may fall behind that by 20 s for an answer, 2 s for a frame of the live view. A fixed 20 s for the whole answer cut off the list of 2000 tunes, about 400 KB, for a phone below 20 KB/s. `SO_SNDTIMEO` of 0 means forever, so the wait is rounded up to whole milliseconds. lwIP looks at that time only on an ACK or at its poll, every 1 s. Worst cases, which hold the only server task: an answer of S bytes to a reader that keeps to just 4 KB/s, S / 4 KB/s + 21 s, so about 2 minutes for that list; a reader that drips, 21 s; one that stops reading, 8 s after its last byte, since the send under way ends after its 3 s with what it got out and the next one fails after 3 s more.
- The clock of an answer belongs to the task that sends (`AnswerClocks` in `timing.h`). On the main board the errands of `main_board/errand.cpp` send the answers of instruments from tasks of their own, and with one clock for all they read the deadline of whatever the server task was answering, without a lock. Each errand has its own `AnswerLimit`, and its reading from the instrument keeps to the same pace, so a slow phone gets a long list through the main board as well.
- Stop all sound ends every sound at once, but each task lets go of its own keys, at its next turn: the USB task those of the own keyboard, the radio task those of the band, the web task those of the pages (`panic_round` in `midi.cpp`). A key that was on its way while Stop all sound came gets its note off at once. It compares with the count that the round of its own task saw (`g_seen`, or what `pages_round` gives), never with one read later: a Stop all sound between the round and that read would be missed, and the note ring until the next one.
- `httpd_queue_work` can lose a job while the server is busy, so the live view asks again after 2 seconds.
- The web server's own WebSocket send writes header and payload apart and does not report a partial write. `web.cpp` builds the frame itself.
- cJSON calls itself for every level of nesting. A request of nothing but brackets would overflow the stack, so `web.cpp` counts levels first.
- Counting the free space reads the whole LittleFS partition. It is done at start and 2 seconds after the last change, with an estimate in between.
- The module chooses its own start volume, 180. This board sends one only after somebody has set it. That one is saved and stays through an update, also when the start volume changes. `kStartVolume` in `settings.h` must equal the one in `firmware/src/board_config.h`, or the page shows the wrong number until then.
- Profiles store a built-in sound by its name and by a fingerprint of its settings, so the list may grow or change order, and a sound may be renamed. Only one that is renamed and changed in the same release is lost: its button then does nothing.
- Profiles are files in LittleFS, next to the tunes. Each save writes a new file and then renames it over the old one, so a power cut leaves the old or the new one. NVS would do that too, but it has 4 KB pages and a profile is 3 KB.
- Erasing the tune storage frees the file system, so everything that writes there goes through `storage::save`, `storage::drop` or `storage::move`, which hold the storage lock until it is done. Until the storage is ready these three fail at once: preparing it on the first start takes seconds, and the web server would hang on the lock that long.
- The main task has 8 KB of stack and a profile takes 3 KB. Sorting profiles by value had two of them on the stack at once, so the numbers are sorted instead. A test measures the stack that loading takes, on the PC.
- Everything a knob had moved goes back to rest when its map is removed, and the volume is the one thing that is loudest at rest. So it is held: after a change of the list, the profile, the MIDI channel or the parts, and after a short USB stall, it stays as it is, or goes back to where you left the volume slider of a part. `keep_volume` in `mapping.cpp` decides that for all of them. If it is low then and no control for it is left, press Stop all sound.
- A button in Hold mode counts as let go when its keyboard is unplugged or silent for a moment, and when its map is removed or becomes another one, or what it set would stay as pressed for good. That changes only what is still as the button has set it. What somebody has set since, on the page or with a song, stays, and while another button is held for the same thing, also by the other player in a band, it is what that one has set. Nor does it turn the output volume, the sustain level of a voice or a part up or on, as it would with Backwards: nobody did let go, so it stays as it is, and you can set it on the page. After a silent moment, and after Stop all sound, letting go of the button still works, also of one on the keyboard volume. A profile keeps what is set without the buttons that are held, or a copy made meanwhile would have it as pressed for good.
- Two things bring the keyboard volume back to normal, because the page shows nothing that could: unplugging the keyboard, and Stop all sound. After Stop all sound the newest volume control you have moved keeps its value, as long as it still has a map, so that the knob and the sound agree.
- A sound can ring for 30 seconds after its key is up, and must not get louder then. Measured on the PC with the first 104 built-in sounds: raising the volume under it gives peaks of 24000 out of 32767, and a sound off right before that still 15000, because the module takes up to 80 ms to fade. From 80 ms on it is 274. So if the volume was down when the keyboard is unplugged, this board sends the sound off at once and the volume only with the next note, from a page, a keyboard or a demo. That also ends notes a page is holding, and a demo. A demo plays on a channel of its own, so it gets the volume there, and first waits 100 ms after the sound off it begins with. If the keyboard goes in the middle of a demo, keys wait that long too. Stop all sound does not need this, the module's PANIC is silent at once.
- Such a change compares what each part had with what it should have now, and sends the difference once. One message for every map that goes was more than the serial link takes at once, and the rest was lost without a word.
- The module's PANIC silences it, but also sets its volume to full. This board sends the right volume straight after it, and lets it through wherever the PANIC got through, however busy the line is.
- The module ignores the wheel, the pedal and the pressure for a part that is off. They are sent again when a part comes on, or it would keep what it had before.
- The mark that a new firmware works goes to whatever the board would start next. Once an update is installed that is no longer the one that runs, so `Proof` in `timing.h` gives no mark after that.
- A save waits until nothing changed for 2 seconds and no note is held, but never longer than a minute. With the code in PSRAM a flash write should not hold up notes at all, and this is for the case that it does.
- The sounds being edited go into the module's last three instrument slots, and a demo into the one before. The module fills the first ones with the built-in sounds, so there must always be four more slots than built-in sounds. A PC test checks it, and the board refuses to start with a list that is too long.
- The module lets go of a part's notes when its part settings change, but not when the same settings come again. A demo needs all three parts, so it changes them, and the board sends the real ones back when it is over. Keys pressed in that moment wait for it, up to 8 of them, and one that is let go before that is not heard. The part also keeps what the wheels and controllers 71 and 74 did to it, so a demo puts them to rest first, and they come back with the parts. Only the volume works during a demo, because the module has one for everything.
- A demo runs in the sound task, never in a request. A press within 150 ms of the last one waits, and whatever stops a demo takes the waiting one back too. However fast somebody presses the demo keys, the serial link sees at most one change of all parts in that time.
- A fader that moved just before a sound is loaded was sent after it, 30 ms late, and changed the new sound. Everything that waits is now sent first. It goes over the live connection and the request over another one, so it arrives first in practice, but nothing guarantees it.
- Help for something inside a `label` cannot sit in the label, or a press on the i works the control as well. `named` in `app.js` puts the two next to each other.
- A setting may have several controls on the page, such as Cutoff in the editor and in the Filter tab. Its value is in `sound.parts` only. `addControl` in `app.js` adds one more way to show it, and `sendField` is the one way to change it, so it goes out once however many controls there are. A slider that somebody is moving shows what came in from elsewhere only after that, 0.7 seconds later.
- A page that closes the window for a knob tells the board to stop waiting. That can arrive after another page has asked for a knob of its own, so the board takes it only from the page it is waiting for.
- A change that waits for its turn has to carry what it is for. The window for a knob can show another knob by the time the change goes out, and a part can hold another sound.
- The page gives up on a lost answer sooner than the board does, so giving up tells the board too. Otherwise the next knob would be mapped with nobody watching.
- The temperature sensor belongs to the Wi-Fi as well, which reads it to calibrate itself. The driver of ESP-IDF 5.4 counts its users and lets one read at a time, so both can. Using the registers directly would not be safe.
- Both end in `temp_sensor_get_raw_value()` of ESP-IDF 5.4.0, which waits for the sensor without a limit and with the interrupts off. If the answer never comes, the interrupt watchdog restarts the board, reported in [18320](https://github.com/espressif/esp-idf/issues/18320) and [18392](https://github.com/espressif/esp-idf/issues/18392). So the linker puts `main/chip_sensor.cpp` in its place: 1 ms at most, then the last value, and the sensor is left alone for the next 60 calls. An old value is not shown on the page. `tools/check_wraps.py` runs with every build and stops it if the function of ESP-IDF is still in the image, since the linker only drops what nobody calls.
- A crash leaves where both cores were in RTC memory, which a restart does not touch (`main/crash_trace.cpp`). The next start takes it over once and `/api/stats` shows it under `trace`, with the reasons of the reset. How to read it, and an image that crashes on purpose: [tools/crash](../../tools/crash/README.md). Keep the `firmware.elf` of what you flash, or the addresses say nothing.
- The load of a core is what its idle task did not get, over about a second. FreeRTOS adds up a task's time when it makes way for another, so a core with nothing to do at all can be a few percent off. The counting (`CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS`) costs 4.9 KB of firmware and 0.5 KB of RAM, measured by building with and without it, and a look at the clock at every task switch, which is not measured.
- The Stats tab is asked for with `/api/stats`, once a second while somebody sees it. It is not in `/api/state`, which goes to every page. The question to the module is 6 bytes, sent only when the wire is almost free as STATUS is, so a key finds at most 60 us more in front of it. Worked out, not measured.
- For measuring, not shown on the page: `/api/stats` has under `board` the lowest free PSRAM since the start (`psramLow`, which is no leak when it reads low from the start: the heap's minimum keeps the moment before `in_psram()` gives back what was rounded up, so expect about 335 KB at most on the main board with about 420 KB free after the start, worked out and not measured) and `stacks`: each task of this firmware, and the busiest of ESP-IDF, with the bytes of its stack it never used since the start (`free`). They are looked up by name, so each task needs a name of its own (the two of `errand.cpp` are `errand` and `errand2`), and measured one by one, because `uxTaskGetSystemState()` measures all stacks inside the kernel's critical section and would hold up the keys on both cores. A stack made smaller keeps a margin of 1 KB at least over what it was seen to use. `heapPlain` and `heapPlainLow` are the internal memory without the 32 KB that ESP-IDF keeps back from `malloc()`, `pages` and `sockets` what is open now, `pagesMost` and `socketsMost` the most at once, `pagesRefused` how often a page found no place. The largest free piece is left out on purpose: `heap_caps_get_largest_free_block()` goes through every block with the interrupts off, and the Stats tab asks once a second. On the main board also `playing`, 1 while a loop or tune runs, for 5 s after the last new note of a player on any instrument, and while a key is held that plays the chosen one (a key held longer on another instrument is not seen), and `keyLockWait` and `radioLockHold`, see main_board/README.md.
- A button cannot hold another button, so a map icon next to a play key or the like shares a frame with it. Inside a `label` it would work the control as well, as with the i above.
- While the window waits, the first knob that moves is taken. The board maps it and then says what else it moves. Asking first would mean turning the knob twice.
- A list that gets shorter sends its scroll event only after the next click. So the menu of kinds closes when something scrolls that its key is in, and not for every scroll.
- HELLO is answered even when the module has its sound off. Only STATUS tells, with result 7.
- A module that restarts puts noise on the line: 312 damaged frames and 3 timeouts, seen once on the real boards. `LinkErrors` in `stats.h` leaves those out, but only if the module really has restarted: it says so itself, or after a gap its uptime is shorter than the time since its last answer. Errors of a bad wire, gaps included, still count.

How the lengths are worked out:

- `lengths.cpp` runs `engine/tune_length.h` in a task of its own, on core 0 with the lowest priority above idle. Core 1 stays free for keys. It works for 8 ms, in slices of 20,000 C64 cycles, then sleeps for 2 ms so that the idle task and its watchdog get their turn.
- Order: a new upload, the song that is selected or playing, the first song of every tune, all other songs.
- Limits: 60 s of work for a song, 15 minutes for a file with all its songs, 15 minutes of music. What runs into one counts as unknown and is not tried again by itself, because the time a file has used is stored with it. Somebody can ask for another try of a song, see Tunes. The request is stored with the results (`Found::Asked` in `length.h`), comes after the first song of every tune, and gets 5 minutes, outside the 15. If the file cannot be read any more it is dropped until the next start. Raising `kScanVersion` in `length.h` does everything again, except what was typed.
- A tune that crashed the board here would do so again at every start, and after the first 30 seconds no older firmware comes back. So what is in work is noted in RTC memory, which a crash leaves alone (`ScanMark` in `length.h`): the song while it runs, and the tune with song 0 from the first look at its files until its results are stored.
- After a restart by a panic or a watchdog, a song in that note is stored as crashed and only tried again if somebody asks. With song 0 the tune is left alone until the next normal start, or until a tune is deleted.
- After two such restarts nothing is worked out until the board starts normally, by power, the reset button or an update, and no file is read for it either, except to store the second crash. The list then says "length unknown" for all tunes. A length that is stored comes back once its tune is played or its Length window is opened.
- The note is empty while the work waits for a key or a demo, so a crash by playing is not held against a tune. A crash of another part of the board while a song runs does count, since nobody can tell them apart. None of this was tried with a real crash on the board.
- Lesson: the note was once cleared when a song was done and not when its result was stored, so a crash while storing it repeated itself without end. The tests did not see it, because their crash stored everything first. `crash()` in `tests/board_test.cpp` now loses what a real one loses.
- The length files leave the same 32 KB free as the tunes do, for sounds, knob maps and the order of the list. Counting the space reads the whole partition, so it is done after every 16 files and at the end, with an estimate that is too high in between. When that says the storage is full, it is counted once more before anything is refused (`storage::count_if_tight()`). Do that before taking a lock: the player waits for the locks of the list and of the lengths.
- It takes 1.2 MB of PSRAM and a buffer for the file, only while there is work. It holds no lock while it calculates. Installing an update and erasing the storage stop it first and free that memory.
- Results are in `/l` next to the tunes, up to two small files for each: one for what was worked out and one for what was typed. Both name the size and checksum of the .sid file, so a replaced file starts over and a renamed one does not. They are written when the board is done with a tune, or every 5 minutes, so a power cut costs at most that much work. A firmware from before this ignores the folder.
- `GET /api/lengths?since=0` gives all tunes, `?id=` all songs of one. `/api/stats` has the last 16 songs with the time each took (`workMs`) and how much of the tune was run (`ranMs`), and the console prints a line for each. `stackFree` is what the task's stack of 6144 bytes always had left since the start. The task stores the results itself, so this covers that once `waiting` is 0 and `done` is not. `off`, `crashes`, `crashedId` and `crashedSong` tell about crashes, with song 0 for the files of a tune. Use these to measure on the board: so far all times on the ESP32 are estimates.
- Core 0 would look busy on the Stats tab for as long as this runs, though it gives way to everything else. So the load shown leaves this task out.
- The emulator for the 6502 is built with -O2, which costs about 30 KB of firmware. The SID's sound is left out with `QSID_NO_RESID` in `engine/sid_chip.h`, or the linker would pull in reSID for another 38 KB.

## Files

| File | What it does |
|---|---|
| `main/main.cpp` | starts everything, then looks after saving |
| `main/link.cpp` | serial link to the module |
| `main/usb_midi.cpp` | USB host for the keyboard |
| `main/midi.cpp` | where notes and knobs go |
| `main/mapping.cpp` | what a knob, pad or aftertouch does, and waiting for one |
| `main/profile.cpp`, `main/profiles.cpp` | a profile for each keyboard: its checks, and where it is kept |
| `main/sound.cpp` | sounds, parts and what the module has of them |
| `main/demo.cpp` | the phrase that shows what a sound is like |
| `main/player.cpp` | play, next, shuffle, repeat |
| `main/mutes.cpp` | which voices of a tune are off, remembered for each song |
| `main/library.cpp`, `main/storage.cpp` | tune files in LittleFS |
| `main/lengths.cpp` | works out how long the tunes are, in the background |
| `main/length.cpp` | the length files and when a tune is over, without ESP-IDF |
| `main/web.cpp` | page, requests, live view, updates |
| `main/wifi.cpp`, `main/name_service.cpp` | networks, the `.local` names and DNS on the hotspot |
| `main/stats.h`, `main/stats.cpp` | figures for the Stats tab: what the PC can test, and the reading |
| `main/health.cpp` | the last restart and the temperature sensor for `/api/stats`, the same on every board |
| `main/net_memory.cpp` | main board only: what the network has to send waits in the external memory |
| `main/crash_trace.cpp`, `main/crash_record.h` | where the board was in a crash, kept over the restart |
| `main/chip_sensor.cpp`, `main/chip_sensor.h` | reads the temperature sensor of the chip with a time limit |
| `main/fault_test.cpp` | crashes on purpose, only in the image `mainboard_fault` |
| `main/portal.cpp` | what makes the page open by itself on the hotspot |
| `main/settings.cpp` | settings that survive a restart |
| `main/band_radio.cpp`, `main/band_outbox.h` | ESP-NOW for the band: the queue from the Wi-Fi task, and one message in the air at a time |
| `main/unit.cpp` | this board as a unit of a band: its task, the radio, and what it knows of the main board. The same for every kind of instrument |
| `main/instrument.h` | what an instrument has to bring along for `unit.cpp` |
| `main/sid_unit.cpp` | the same for the SID: its keys, sounds, settings and tunes |
| `main/port_copy.h` | what the keyboard in the USB port plays, for the main board, between the USB task and the radio |
| `main/offers.cpp` | the settings that a main board can see and move |
| `main/band_unit.cpp` | what a unit answers and tells by itself, for any kind of unit |
| `main/band_net.h` | which network a unit is on: the main board's, or its own |
| `main/band_heal.h` | keeps the shared clock going without the network, and says when the radio has to start again |
| `main/band_free.h` | to which band a unit belongs, and how a main board finds and takes one that is free |
| `main/band_ear.cpp` | the radio of a unit that plays alone: hears main boards that look for units |
| `main/band_search.h` | when to look for main boards on other channels |
| `main/status_light.cpp`, `main/light_mix.h` | the light on the board: its task, and which colour it has when |
| `main/text.cpp`, `main/timing.h`, `main/order.h`, `main/kept_room.h` | small parts without ESP-IDF, so a PC can test them |
| `web/help.js` | all help texts of the page. A text with a fourth part, a list, is read out one entry at a time |
| `web/skins.css`, `web/skin.js` | the skins and the Skin sheet, for both pages |
| `web/guide.js`, `web/guide.css`, `web/tours.js` | the guided tours, `tours.js` made from `docs/manuals/sid.md` |
| `main_board/`, `web_main/` | the firmware and the page of the main board, see [its README](main_board/README.md) |
| `tools/web_parts.py` | puts the files of either page together |
| `tests/` | PC tests |
| `tools/build_web.py` | packs `web/` during the build |
| `ASSIST` in `web/app.js` | the settings under Assistance, for screen readers and the keyboard alone, one entry each. Those of the steps are added in `web_main/steps.js`. A browser remembers them |
| `tools/check_wraps.py` | that the wait for the sensor and the panic handler are ours, run by the build |
| `tools/check_skins.py` | contrast of every skin, run by the build |
| `tools/tools_test.py` | tests of the tools, run by `tests/run.py` |
| `tools/build_id.py` | the commit of the build, for the header of the page. The synth and the MIDI bridge use it too |
| `tools/check_config.py` | stops a build or an upload with an `sdkconfig` that is too old |
| `tools/psram_pages.py` | after a build of the main board: stops it when its image takes more pages of PSRAM than `main_board/tests/rooms_test.cpp` counts. It runs only when something is linked, so not after a change of that number alone |
| `tools/mock_server.py`, `tools/mock_midi.py` | a made-up board and keyboard |
| `tools/page_test.js` | clicks through the page |
| `../../tools/reader/check_pages.py` | names, focus and messages for screen readers and for the keyboard alone, on every screen of every page. The rules are in [docs/screen-readers.md](../../docs/screen-readers.md) |
| `main_board/tools/skin_keys_test.py` | the Skin sheet with real key presses, on the pages of both boards |
