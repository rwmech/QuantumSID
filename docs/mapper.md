# The mapper: several keyboards, pads and knobs

Design of 2026-12-20, nothing in here is built. It comes after the looper is joined to the main board. The wire format is in [band-protocol.md](band-protocol.md), under "Keys from the port of a unit" and "Time".

## Open questions for the owner

Each has a pick. Without an answer the pick gets built.

- What does a pad do before anybody has mapped it? Pick: it plays the chosen instrument like a key, so that a new device makes a sound at once. Or it stays silent until mapped, then nothing plays by accident.
- May one keyboard play two instruments, split at a key or both at once? Pick: no, as decided so far: one keyboard, one instrument. A second one is a small addition later, since the file format has room for it. It costs radio time twice for each key.
- Two devices play the same instrument. What do the knobs of the second one do? Pick: only what is mapped on the main board, because an instrument has one knob map at a time, that of the first device. Its keys, wheels, pedal and pressure always work. The other way is a map for each device inside the instrument. That needs a new message format and new firmware in every instrument.
- One mapping, or several to switch between on the board, such as one for each gig? Pick: one on the board. Others are files on the phone or PC, and loading one takes a few presses. Several on the board need a page to manage them and a name for each.
- A keyboard that is plugged into an instrument: does the band get it without asking? Pick: no, it plays that instrument until somebody sends it elsewhere on the main board's page.

## What is decided

From the decisions log in [CLAUDE.md](../CLAUDE.md), all 2026-12-20:

- The main board takes several MIDI devices at once and translates MIDI.
- Keys are not mapped one by one. A keyboard plays one instrument note for note, the chosen one from the start.
- Everything else is mapped n to n, to targets on any instrument or on the band.
- The notation is `device:channel:control -> instrument:target`, and a setup can be saved as text.
- The MIDI bridge goes both ways and comes before the USB hub, which is only tried at the end.
- A knob that is not mapped on the main board goes through the map of the chosen instrument. This stays.

## Where a message goes

- A source is a device, a MIDI channel and a control. A device is known by maker, product and name, wherever it is plugged in. Two of the same are told apart by serial number, or by the port if they have none.
- First the mapping. If the source is in it, the message does what is mapped, all of it, and nothing else.
- Then, for keys and what belongs to them (wheels, pedal, pressure), the instrument of that device: the chosen one, a fixed one, or none.
- Then the knobs, to the same instrument, if the device is the first one there. Otherwise they end here.
- A source can have up to 8 targets. Several sources can have the same target, and the last one moved counts.
- The end of a note goes where its start went, whatever has been chosen, mapped or unplugged in between.
- A note on an instrument has owners: each device and each loop. It ends when the last one lets go. The pedal is down while anybody's is, and of wheels the last one moved counts. The looper brings the owners, see the branch lane/tracker.
- A pad and a key that send the same note on the same channel of one device cannot be told apart. The page says so when somebody maps such a key.

## The notation

Shown under each line on the Knobs page. The whole setup as a file:

```
quantumband 1
device akai = 1234:5678 "Example 49"
device pads = 1234:9abc "Example Pads"
instrument sid = sid "SID"
instrument drums = drums "Drums"
instrument piano = midi "Example Piano"

akai:*:keys    -> chosen
akai:1:cc74    -> sid:1-filter-cutoff#4105 20..100%
akai:*:touch   -> sid:volume 50..100%
pads:10:note36 -> drums:note36
pads:10:note37 -> drums:note38 sid:mute toggle   # two at once
pads:10:note38 -> none
pads:*:cc20    -> band:tempo 60..180
pads:*:cc21    -> piano:2:cc7 backwards
```

- Left: device, channel 1 to 16 or `*` for any, control. Controls: `keys`, `note0` to `note127`, `cc0` to `cc119`, `bend`, `touch`.
- `keys` is everything that is played: notes, wheels, pedal, pressure. It goes to `chosen`, to one instrument or to `none`. It has no target and no words behind it. Without such a line it is `chosen`.
- A line with a channel goes before the same one with `*`. Otherwise the order of the lines does not matter.
- Right: an instrument or `band`, then what it does there. Several targets stand one after the other.
  - The same in every instrument: `volume`, `mute`, `voice1` to `voice3`, `choose`, `tune`, `tunestop`
  - A setting of its own: the name the instrument gives it and its number, as in `1-filter-cutoff#4105`. The number counts, the name is for people.
  - MIDI: `note36`, as loud as the pad was hit, or `cc7`. A channel in front if the gear needs one, as in `piano:2:note36`, else 1
  - `band`: `next`, `previous`, `tempo`, `tap`, `run`, `stop`. Those of the looper get their names with it.
- Words behind a target: a range `20..100%`, or `60..180` for the tempo, `backwards`, `jump` (does not wait until the knob has reached the value), `toggle`, `hold`.
- A `#` starts a comment only at the start of a line or after a space.
- Short names have 1 to 12 letters a to z, digits or dashes. `chosen`, `band` and `none` are taken.

## Saving and loading

- The file names no address of a board, so it can be passed on. The instrument is looked up by name and kind, then by kind alone if only one fits. One that is not there keeps its lines, and they wait for it.
- The same for a device that is not plugged in.
- Reading is all or nothing. A file with a mistake changes nothing, and the first 10 mistakes are shown with their line.
- Limits: 32 KB, 400 lines of 160 bytes, 16 devices, 8 instruments, 256 targets in all. Names in quotes are cleaned like names from the radio. The file is hostile until it has been read.
- Today each of 8 keyboards has a list of its own with 64 knobs. With the mapper there is one list for all devices. The stored ones are taken over once, and the old ones stay for going back.
- 256 targets are about 14 KB by calculation. How long writing that stops the cores has to be measured. It waits until nobody plays, as `save_when.h` does it for the band.

## A device on the port of an instrument

- The main board sends PORT for it, worked out from the setup. Nobody sets it by hand:
  - 0, the instrument keeps it: nobody has sent the device elsewhere. The start.
  - 1, it plays and sends a copy: its keys play the instrument it is plugged into, and the main board needs them too, for a loop or a mapped knob.
  - 2, it only sends: its keys play another instrument, the chosen one, or none.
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
- `conductor`: `key()` gets the device. What is held is kept for each device, not once as in `hands.h` today.
- `stage`: one list of devices from USB, from instruments and later from the hub.
- New and without ESP-IDF, so that a PC can test it: the mapping, and reading and writing the text.
- Page: a list of devices with "plays", then the mappings of each. Learning shows the device that moved.

## In this order

- Several devices inside the main board, with made-up ones in the PC tests, and the new list
- PORT in the SID and the MIDI bridge, so that real second devices come in
- The text
- Time of day, small and at any point
- The USB hub, as an experiment

## Not known yet

- The hub: ESP-IDF 5.4.0 has 8 USB channels on this chip. A hub takes 2 and a MIDI device with both directions 3, so two devices fit. Read in the source, not tried. Not opening the direction to the device would save one each.
- The camera board of the MIDI bridge, with real pads and the piano, has not been tried as an input.
- What a long list costs for each key. Today 64 knobs are looked through one by one, not measured apart.
