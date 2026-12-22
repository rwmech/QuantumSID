# The mapper: several keyboards, pads and knobs

Design of 2026-12-20. The first part, several devices inside the main board, is built and tested on the PC, see "Built". The setups on the board run the keys lines of the notation, see "Setups on the board". The rest is not built. The wire format is in [band-protocol.md](band-protocol.md), under "Keys from the port of a unit" and "Time".

## Open questions for the owner

None open. Answered by the owner 2026-12-21:

- Several setups on the board, switched on the page, one in use. The board keeps the whole text of each, runs what it can and keeps the lines it cannot run yet, which the page shows as "not built yet" with their line. A change on the page writes the keys lines back into the text.
- A keyboard plugged into an instrument is used by the band by default, and the instrument's page or its card on the main board can switch that off. Built on both sides, see "The switch of the instrument" in band-protocol.md. Not tried on a board.

Answered by the owner 2026-12-20:

- A pad that nobody has mapped plays the chosen instrument like a key.
- One keyboard can play several instruments, split at a key and layered both.
- Every device has a map of its own. One source can go to several instruments at once, keys too, for example a flute and a piano playing the same notes, and one knob, such as a volume, can drive several instruments.

## What is decided

From the decisions log in [CLAUDE.md](../CLAUDE.md), all 2026-12-20:

- The main board takes several MIDI devices at once and translates MIDI.
- Keys are not mapped one by one. A keyboard plays note for note, the chosen instrument from the start. Its keys can be split into parts, and each part can play one or several instruments (owner, same day).
- Everything else is mapped n to n, to targets on any instrument or on the band.
- The notation is `device:channel:control -> instrument:target`, and a setup can be saved as text.
- The MIDI bridge goes both ways and comes before the USB hub, which is only tried at the end.
- Each part of a split can have a transpose, `+12` or `-24` behind the instrument, because the lower part usually wants to be an octave or two away. Decided by the coordinator under the 70 % rule, open for the owner to change.
- A knob that is not mapped on the main board goes through the map of the chosen instrument. This stays.

## Built

On lane/main-board, 2026-12-20: `devices.h`, `hands.h` and `key(device, ...)` in `conductor`, "Keyboards and pads" on the Live page, and `do: "plays"` in `/api/band`. Tested on the PC with made-up devices (`devices_test.cpp`) and in Brave against the mock. Only device 0, the keyboard on the USB of the main board, comes in on a board today. The others come with PORT and later the hub, so the page shows them only when they are plugged in.

- A device has up to 4 parts of its keys, side by side and not overlapping, and each part up to 4 instruments: the one you play, or a fixed one by its id, each with a transpose of up to 48 semitones either way. Anything else is refused as a whole by `devices::clean()`, on the board and in the mock.
- What a device plays is kept on the board for up to 8 devices by maker, product and name, and comes back when one of them is plugged in again.
- A note that goes out of MIDI by its transpose plays nothing there.
- The same instrument may be in one part twice with different transposes, as a layer with itself an octave apart. The same one with the same transpose twice is refused.
- "The one you play" and the same instrument by its id in one part play a key there once. Choosing another instrument does not end it, as the fixed one still plays it.
- Pressure on one key (polyphonic aftertouch) goes where that key went, moved by the same transpose. Pressure on a key that is not down goes nowhere.
- A device other than the keyboard plays only while it is plugged in. When it is pulled out, what it held ends where it went, wheels and pedal included, also when nobody tells the Conductor to let go of it.

Picks of the mapper lane, open for the owner to change. Each is the smallest that works, so none of them makes later work harder:

- The split and the transpose are set for a part, not for each key, and the page splits at C4, or in the middle of a part that does not hold C4. The split point can then be moved to any key.
- Knobs, pads that send controllers and buttons go from device 0 only, to the instrument you play, through its own map. Of the other devices only keys, wheels, pressure, the pedal and all notes off go anywhere. The page says so on their row. This holds for this first part only: the owner has decided that every device gets a map of its own (2026-12-20), so the knobs of the other devices come with the notation, in the next part.
- With more than 32 notes held, which is more than fingers and a pedal, the oldest is ended so that none hangs.
- A key that is pressed again while it sounds keeps the instruments of its first press, so that its end goes to the same place.
- Choosing another instrument ends the notes that the old one played as the chosen one. Notes that a device plays on it as a fixed one go on. Wheels and pedal are not put back for the others.

## Where a message goes

- A source is a device, a MIDI channel and a control. A device is known by maker, product and name, wherever it is plugged in. Two of the same are told apart by serial number, or by the port if they have none.
- First the mapping. If the source is in it, the message does what is mapped, all of it, and nothing else.
- Then, for keys and what belongs to them (wheels, pedal, pressure), the instruments of that device and of that part of the keyboard: the chosen one, fixed ones, or none. Wheels, pedal and pressure go to every instrument that a part of the keyboard plays.
- Then the knobs, to the first instrument of that device, through that instrument's own map, if the device is the first one there. Otherwise they end here, and the page offers to map them. See "Where the maps live".
- A source can have up to 8 targets. Several sources can have the same target, and the last one moved counts.
- The end of a note goes where its start went, whatever has been chosen, mapped or unplugged in between.
- A note on an instrument has owners: each device and each loop. It ends when the last one lets go. A layered key is a note on each instrument, with the same owner. The pedal is down while anybody's is, and of wheels the last one moved counts. The looper brings the owners, see the branch lane/tracker.
- A pad and a key that send the same note on the same channel of one device cannot be told apart. The page says so when somebody maps such a key.

## Where the maps live

- Every map is on the main board, one for each device. The instruments stay as they are: no new message, no new firmware.
- That works because a map on the main board reaches every setting that an instrument lists. On the SID those are 253: volume, voices of the tune, chip, which sound, octave, the tune keys and the whole sound editor, see `host/esp32-web/main/offers.cpp`.
- The map inside an instrument stays for the first device, as today: KEYBOARD names that one, and the SID loads the profile it keeps for that keyboard. A second device has no profile there.
- What a profile holds beyond knobs (the split inside the SID, its MIDI channel and transpose) applies to the keys of all devices that play it. The instrument cannot tell them apart.
- The other way was a profile for each device inside the instrument. MIDI would need a device number for each event, 1 byte, so 16 more per message, HELLO a bit for it, KEYBOARD one for each device, and every instrument new firmware. That gains nothing that the main board cannot do already, so it is left out. The protocol leaves room for it at the end of MIDI.

## What a key to several instruments costs

- Each instrument gets a message of its own. The radio sends one frame at a time and waits for its confirmation, so the second one goes out after the first one is confirmed.
- Measured 2026-12-20, SID next to the main board, about 1,000 messages: 1.5 ms on average and 19.6 ms at worst until a confirmation. So by calculation the third of three instruments hears a key about 3 ms after the first on average, and up to about 40 ms if both before it are slow. Not measured with three.
- A held key repeats every 50 ms, to each instrument. With the 1.5 ms measured for each, three instruments keep the radio busy for 4.5 ms of every 50 ms, 9 %, while a key is held. By calculation a frame of this size is about 0.3 ms in the air at 6 Mbit/s, so most of that time is waiting for the confirmation. Not measured.
- An instrument out of reach gets one message every 250 ms, and does not slow down the others, as since a9b61af.
- One message to all would save the time, but each instrument would then have to know which keys are meant for it. That is a new format and new firmware, and it is left out.
- A knob that drives several instruments is the same: one SETTING to each, with the same rules.

## The notation

The whole setup as a file, as the board keeps it and the page downloads it:

```
quantumband 1
device kb49 = 1234:5678 "Example 49"
device pads = 1234:9abc "Example Pads"
instrument sid = sid "SID"
instrument bass = synth "Synth"
instrument flute = synth "Synth 2"
instrument drums = sampler "Drums"
instrument piano = gear "Example Piano"

kb49:*:keys0..59   -> bass -12      # a split, the lower part an octave down
kb49:*:keys60..127 -> flute piano   # and two layered above
kb49:1:cc74    -> sid:1-filter-cutoff#4105 20..100%
kb49:*:touch   -> sid:volume 50..100%
pads:10:note36 -> drums:note36
pads:10:note37 -> drums:note38 sid:mute toggle   # two at once
pads:10:note38 -> none
pads:*:cc20    -> band:tempo 60..180
pads:*:cc21    -> piano:2:cc7 backwards
```

- Left: device, channel 1 to 16 or `*` for any, control. Controls: `keys`, `note0` to `note127`, `cc0` to `cc119`, `bend`, `touch`.
- `keys` is everything that is played: notes, wheels, pedal, pressure. `keys0..59` is a part of the keyboard, by MIDI note number. It goes to `chosen`, to one or several instruments, or to `none`. Behind an instrument only a transpose such as `+12`. Without such a line it is `chosen`. Parts may not overlap, the page says where they do.
- A line with a channel goes before the same one with `*`. Otherwise the order of the lines does not matter.
- A pad that has no line plays like a key, so with `keys`.
- Right: an instrument or `band`, then what it does there. Several targets stand one after the other.
  - The same in every instrument: `volume`, `mute`, `voice1` to `voice3`, `choose`, `tune`, `tunestop`
  - A setting of its own: the name the instrument gives it and its number, as in `1-filter-cutoff#4105`. The number counts, the name is for people.
  - MIDI: `note36`, as loud as the pad was hit, or `cc7`. A channel in front if the gear needs one, as in `piano:2:note36`, else 1
  - `band`: `next`, `previous`, `tempo`, `tap`, `run`, `stop`. Those of the looper get their names with it.
- Words behind a target: a range `20..100%`, or `60..180` for the tempo, `backwards`, `jump` (does not wait until the knob has reached the value), `toggle`, `hold`.
- A `#` starts a comment only at the start of a line or after a space.
- The kinds are those the board knows: `other`, `sid`, `sampler`, `synth` and `gear`. Another word is read, and that instrument is then never found.
- Short names have 1 to 12 letters a to z, digits or dashes. `chosen`, `band` and `none` are taken.
- Picks of the main-board lane, open for the owner (2026-12-20):
  - A short name starts with a letter. The words behind a target, `backwards`, `jump`, `toggle` and `hold`, are taken too, so that a line reads only one way.
  - The board writes no channel 1 in front of a MIDI target: `piano:note36`, not `piano:1:note36`. Both are read.
  - A line that would be longer than 160 bytes is written without the names of the settings, `sid:#4105` for `sid:1-filter-cutoff#4105`, since only the number counts. If it is too long even so, the file is not written and the page says so.
  - Lines may end in CR LF, as files from Windows do. Outside quotes, bytes below 32, delete and bytes from 128 up are refused. Inside quotes UTF-8 is kept and cut where a letter ends.

## Saving and loading

- The file names no address of a board, so it can be passed on. The instrument is looked up by name and kind, then by kind alone if only one fits. One that is not there keeps its lines, and they wait for it.
- The same for a device that is not plugged in.
- Reading is all or nothing. A file with a mistake changes nothing, and the first 10 mistakes are shown with their line.
- What the board cannot run yet is no mistake (owner, 2026-12-21). The line between the two, as notation.cpp draws it:
  - Kept for later, shown as not built yet with its line, and nothing of it runs: a declaration of another kind, a word, a short name and `=`, as `group live = kb49`, whose short name is then taken. A control of a declared device that is a plain word and none of `keys`, `note`, `cc`, `bend` and `touch`, as `kb49:*:program`. A target that is a plain word on `band` or on a declared instrument, as `band:loop1` or `sid:pan`. Any source or target with the short name of such a declaration. The words behind such a target are not checked.
  - A mistake: a line that is not a declaration and has no `->`, an unknown short name, a channel other than `*` or 1 to 16, a known control or target out of its limits (`cc120`, `note128`, `voice4`, `sid:17:note1`, `sid:cutoff#`), a capital letter or another character in a word, and every limit of size.
  - A line with one target for later and others known is kept as a whole, so that it never half runs.
- A line with a channel goes before the one with `*` on that channel, so `kb49:*:keys0..59` and `kb49:1:keys30..90` do not overlap: keys of channel 1 go by the second line, the others by the first. Two lines of the same channel, or both with `*`, may not overlap. Decided by the mapper lane, open for the owner.
- Lines end in LF or CR LF. A CR alone is one mistake on the line where it is, and the header is not said to be missing as well.
- Limits: 32 KB, 400 lines of 160 bytes, 16 devices, 8 instruments, 256 targets in all, 16 declarations not built yet. Names in quotes are cleaned like names from the radio: what is not UTF-8 and control characters go, spaces at both ends too, and they are cut at 31 bytes where a letter ends. The file is hostile until it has been read.
- Today each of 8 keyboards has a list of its own with 64 knobs. With the mapper there is one list for all devices. The stored ones are taken over once, and the old ones stay for going back.
- 256 targets are about 14 KB by calculation. How long writing that stops the cores has to be measured. It waits until nobody plays, as `save_when.h` does it for the band.

## Setups on the board

Built on lane/mapper-link, 2026-12-21, tested on the PC (`setups_test.cpp`) and in Brave against the mock. Not tried on a board. Of the lines only the keys of all channels run, as `kb49:*:keys0..59 -> bass -12`. All others are kept in the text and shown as not built yet.

- Each setup is a file `/fs/b/setups/NAME.txt`, written to a new name and renamed, as all files of the board. The one in use is kept in NVS. The first start makes an empty one, Main.
- A name has 1 to 24 letters A to Z, digits, `-` and `_`, so no path, no space and no dot. Two names that differ only in capitals are the same. At most 16 setups, each 32 KB at most, the limit of the notation.
- A file that cannot be read, is too large or has a mistake is listed, can be in use and plays nothing. The board starts as usual, and the page says what is wrong with it and offers another one. Without storage the band plays as before the setups.
- Devices are matched by maker, product and name, then by maker and product. Instruments by kind and name, either the name given on the main board or the instrument's own, then by kind if only one of that kind is left. Each is taken once.
- The setup in use is applied again when a device is plugged in, an instrument joins, leaves or is named, and when another setup is used. A device the setup does not name keeps what it played.
- What a device plays is built from its keys lines, sorted by their lowest key. Keys between the lines play the chosen one, as without a line. More than 4 parts: the highest lines are left out and shown as not built yet. More than 4 targets in a line: the first 4 play, the line is shown. A line whose instrument is not in the band waits for it, and so does a device that is not plugged in.
- A change of "plays" on the page goes into the text before it plays. A text that says so already is not written again. If the storage refuses to write it, the band plays it anyway and the text in use is the new one, so that the next apply does not put the old plays back. The page shows that it is not stored (`unstored` in `GET /api/setups`), and the board tries again every 5 s and before another setup is used. A restart before it is stored loses that change.
- A change from the page, and an apply that runs by itself, are worked out from a view of the band taken outside its lock. They go only to a device that is still the one of that view, by maker, product, name and the instrument it is plugged into. Another device in that slot meanwhile gets nothing, and a change from the page says to try again.
- When a change makes a device play elsewhere while its pedal, wheels or pressure are held, those are put back where it no longer plays, as choosing another instrument does: all of them where no other device plays, else only the pedal and the wheel, and the pedal not while another device there holds its own. Its held keys go on where they went and end there. The keys lines of that device are replaced where the first of them was, a line that says what an old one said keeps the old one with its comment, and new devices and instruments are declared after the last declaration. An instrument that waits stays in the part where most of its keys are. An instrument that is not in the band cannot be named and is left out. If the text would not read again, or would be larger than 32 KB, nothing changes and the page says why. A setup in use with mistakes takes no change.
- A change keeps every line it does not replace as it is, comments and lines of their own included, and the lines kept for later. A new keys line takes the comment of an old one of that device that began or ended on the same key, once, if the line stays within 160 bytes. notation::write() makes a text from nothing and keeps no comment, so the board does not save with it.
- On the Live page: the setup in use, Save as new (a copy, used from then on), Download, Load a file (stored under its file name, used from then on, asked first if that name is there) and Delete one (never the one in use). Load sends the file byte for byte, without a byte order mark at its start if it has one. The board checks the bytes as above, so what is downloaded comes back the same.
- API: `GET /api/setups`, `GET /api/setup.txt?name=`, `POST /api/setup?name=` with the text as the body, `POST /api/setups` with `do` `use`, `new` or `delete` and a `name`. `state.setups.serial` says when to ask again.
- Memory: 140,724 bytes of PSRAM by sizeof on the chip (132,132 for two texts of 32 KB, two read setups, the work of a change and the mistakes, 8,132 for a copy of the band's view, 460 for the list), allocated once at the start. A Doc is 19,460 bytes on the PC and on the chip. Stack: read() and what it calls about 1.3 KB, write_back() about 0.9 KB, added up from -fstack-usage with the board's -Og, on the httpd task of 10 KB and the main task of 8 KB. Fixed internal RAM 144 bytes more (54,072 B) and flash 30 KB more (1,225,336 B against 1,194,868 B before), from the build of the mainboard image. Not measured on a board.
- Time: reading 32 KB with 280 lines and 256 targets takes 150 us on the PC. On the board the log says how long reading and applying took, and `POST /api/setup` answers `putUs`, the time of reading and storing it, and `applyUs` when it is in use. Not measured on a board yet.

## A device on the port of an instrument

- The main board sends PORT for it, worked out from the setup, after every WELCOME and to units with CAN_PORT in HELLO only. Nobody sets it by hand:
  - 0, the instrument keeps it and sends nothing. For a unit that the main board has no room for: 3 devices besides its own keyboard (`kDevices` 4). It is told 1 once there is room. An instrument without a main board, or after it has left, keeps it too. So does one whose switch, setting 6, is off.
  - 1, it plays and sends a copy: its keys play the instrument it is plugged into, and the main board needs them too, for a loop or a mapped knob. The start, while the main board knows nothing of the device yet, so that the instrument says what is plugged in and plays it as before. A loop on that instrument records those keys too.
  - 2, it only sends: its keys play another instrument, the chosen one, or none.
- What 1 costs the radio, measured in a PC test (`what_a_copy_costs_the_radio`): 32.3 MIDI messages a second from the instrument while somebody plays 16 keys a second on its own keyboard, none on 0. The same with the pedal held down, and 38.1 when the radio loses a fifth, because what is held is sent again until it is confirmed. The test allows up to 52 a second: each key and its end, and what is held again every 50 ms. Nothing while nobody plays: an instrument in the band sends no HELLO then. When it starts again, one PORT to it and one KEYBOARD back come with its HELLO and WELCOME, against none on 0.
- One that comes back without CAN_PORT, as with older firmware, has no port any more: its device goes and frees its place.
- With 1 a mapped knob does both, what is mapped here and what it does in the instrument itself. To avoid that, the knob has to be taken off the map there. The page says so.
- With 2 and `chosen`, the keys go back over the radio to the instrument they came from when that one is chosen. The protocol forbids that for gear that would play each key twice. So the board changes to 1 for as long as that instrument is chosen.
- Keys then take two trips over the radio. How long that takes is not measured.
- When the instrument or the band is gone, the port goes back to 0 by itself.

## Time of day

- Only for dates on songs, loops and files. The beat never depends on it, and not to know it is normal.
- The page sends date, time and offset from UTC when it is opened on the main board. The newest one counts. Taken only from 2025 to 2099 and up to 14 hours of offset.
- HERE carries it to the instruments, with 10 bytes more at its end. The main board and the instruments share that code, so both lanes change it together.
- Shown nowhere until something is saved with a date.

## What it changes in the code

- `knobs.h`: a source gets its device, and a target can be a note or a controller on an instrument.
- `conductor`: `key()` gets the device. What is held is kept for each device and each instrument it plays, not once as in `hands.h` today. A split or layered key is sent to each instrument, one after the other.
- `stage`: one list of devices from USB, from instruments and later from the hub.
- New and without ESP-IDF, so that a PC can test it: the mapping, and reading and writing the text.
- Page: a list of devices with "plays", then the mappings of each. Learning shows the device that moved.

## In this order

- Several devices inside the main board, with made-up ones in the PC tests, and the new list. Built
- PORT in the SID and the MIDI bridge, so that real second devices come in
- The text. Read and written on the PC, and on the board with the setups, keys lines only
- Time of day, small and at any point
- The USB hub, as an experiment

## Not known yet

- The hub: ESP-IDF 5.4.0 has 8 USB channels on this chip. A hub takes 2 and a MIDI device with both directions 3, so two devices fit. Read in the source, not tried. Not opening the direction to the device would save one each.
- The camera board of the MIDI bridge, with real pads and the piano, has not been tried as an input.
- What a long list costs for each key. Today 64 knobs are looked through one by one, not measured apart.
