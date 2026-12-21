# MIDI bridge

<!-- manual name="MIDI bridge" logo="h1 svg" logo-of=band subtitle="Plays your own MIDI gear in the band: a digital piano, a synth, a drum module" date=2026-12-21 print="All of this and more is in the manual to print, docs/manuals/bridge.pdf in the project." colophon="QuantumSID is free software and open hardware by Robert Mech. Firmware and pages: GPL-3.0-or-later. Hardware: CERN-OHL-S-2.0. The screenshots show the page against a stand-in for the board on a PC, with a made-up piano, names and addresses. This manual and the guide on the page are made from one text, docs/manuals/bridge.md." -->

<!--
  The source of the manual of the MIDI bridge and of the guided tour on its page. How to write
  it: docs/manuals/README.md. Every claim comes from host/midi-unit/README.md and the code, and
  what has not been tried on a board says so in a box.
-->

## Welcome

The MIDI bridge is an instrument of QuantumSID without a sound of its own. It passes the notes of the band on to other MIDI gear over USB: a digital piano in another room, a synth, a drum module. In a band the main board plays that gear like any other instrument, and what you play on the gear can go to the band too.

> Not tried on a board: The bridge has joined a band on a real board, and was added and removed by a main board. No gear has been tried with it yet.

### What you need

- An ESP32-S3 N16R8 board with two USB-C ports, marked USB and COM. Nothing is soldered to its pins.
- A USB-C to USB-A OTG adapter, and the USB cable of your gear: for most pianos one with a flat A plug and a square B plug, as for a printer.
- MIDI gear with a USB port that a computer sees without installing a driver. This is called class compliant.
- A second USB cable for the port marked COM: power, and the console.

Gear that only has the round 5-pin sockets needs a bought USB MIDI adapter in between, also a class compliant one. The bridge has no 5-pin socket of its own.

### The guide on the page

The page of the bridge has a guide of its own. A small signpost sits in a corner of each part, and Guide at the top lists them. The guide only points and explains, it never presses anything.

## Connecting

| Port of the board | What goes in |
|---|---|
| COM | the computer, for flashing and the console. Later any USB charger, for power |
| USB | the gear, through the OTG adapter. Never a computer or a charger once the pads below are bridged |

On the gear use the socket that is meant for a computer. On many pianos it is the square one, marked USB TO HOST. The flat one, marked USB TO DEVICE, is for memory sticks: there the piano puts out 5 V of its own. Never connect that one to the board.

<!-- index term="5 V for the gear" -->

### 5 V on the port marked USB

On the common two-port boards that port gives out no 5 V: a diode on the board blocks it. An adapter lives on those 5 V, and a piano with its own power may wait for them before it answers.

- If the back of the board has pads marked USB-OTG, bridge them with solder. After that, never plug a computer or a charger into the port marked USB.
- Or use an OTG Y-cable with its own 5 V input, and leave the pads open.
- One or the other, never both.
- If your board has no such pads, stop and check its schematic first.
- Measure before you plug in any gear: about 5 V between the two outer contacts of the flat socket of the adapter.
- Plug the gear in directly. Hubs, also built-in ones, are not supported.

> Careful: With bridged pads, the 5 V of the port marked USB and those of the port marked COM meet. A computer or a charger on the port marked USB then feeds into the other one.

> Not tried on a board: The Y-cable follows from the schematic of the board and has not been tested.

<!-- index term="Driver mode of the gear" -->

### A setting in the menu of some gear

Some gear can switch its USB port between a standard driver and the maker's own, such as a Driver Mode with Generic and Vendor. Choose Generic. The bridge has no driver of a maker, and its console says so when it sees one.

## The page

Each instrument has a page of its own. On Solo the bridge opens an open Wi-Fi network named `QuantumMIDI-` and four characters, and the page is at `http://192.168.4.1` there. In a band it is on the network of the main board, and the Open its page link on the main board leads to it.

### The state

<!-- tour state area="[data-guide=state]" go=# -->

What the bridge is doing now. The page asks every 2 seconds.

<!-- shot state size=1000x700 margin="44,10" dots=left -->

#### Gear
<!-- step gear-name target="tr:has(#gear)" -->
The name of the USB device that is plugged in, or nothing plugged in. Behind an adapter it is the name of the adapter, since the bridge cannot see what is connected to that.

Gear that drops out for less than 3 s keeps its name in the band.

#### Band
<!-- step band-state target="tr:has(#band)" -->
On its own, looking for its main board, waiting to be let in, or in the band, with the name of the network of that band.

#### Firmware
<!-- step fw-version target="tr:has(#fw)" -->
The version of the firmware that runs now.

### New firmware

<!-- tour update area="[data-guide=update]" go=# -->

A new firmware from a file, over the air.

<!-- shot update size=1000x700 -->

#### Choose and install
<!-- step update-go target="#go" -->
Choose a .bin file built for the MIDI bridge, then Install. The bridge restarts with it, and goes back to the one it has now if the new one does not come up.

An update has to come at 20 KB/s or faster, with 15 s on top. Once one is installed, a second one is refused until the bridge has restarted.

> Careful: Anyone on the same network can install firmware, without a password, as on the SID. The bridge stores no Wi-Fi password that such firmware could read.

## In a band

- Power up the bridge, open the Live page of the main board and press Add to the band. Nothing has to be set on the bridge.
- Its card on the main board has these settings. They are the same as at the console, and a change on one side shows on the other.

<!-- index term="Settings on the card" -->

| Setting | Range |
|---|---|
| Volume. Shows 100 until somebody moves it, whatever the gear is at | 0 to 127 |
| MIDI channel of the gear | 1 to 16 |
| Transpose | -48 to 48 |
| Lowest key it takes. Pushes the highest one along | 0 to 127 |
| Highest key it takes. Pushes the lowest one along | 0 to 127 |
| Port of the adapter | 1 to 16 |
| Sound (program), 0 for none | 0 to 128 |
| Bank of the sound, MSB and LSB | 0 to 127 |
| Stop all sound | a press |

The bridge has one channel and one range. Layers and splits have to be set in the gear.

### What you play on the gear

Keys, pedals, wheels and knobs of the gear go to the band while the main board asks for them, so a digital piano or a pad can play other instruments. Clock, active sensing and exclusive messages are left out.

Some gear gives back whatever it is sent. What goes out is remembered for 0.3 s, and the same message coming back is not handed on, once. If you press a key within 0.3 s after the band played the same one, exactly as hard, yours is taken for the echo.

> Not tried on a board: Passing what is played on the gear to the band is tested on a PC only, and the main board of today does not ask for it yet.

## No note hangs

Other gear has no timeout: a note that never gets its end sounds until somebody switches the piano off. So the bridge looks after every note it sent.

- For each key it remembers which note went out, on which channel and cable, and ends exactly that one.
- When the band is gone, or the channel, the transposing, the range or the cable change with keys down, it ends every note that sounds, then sends all notes off, pedals up and wheels to the middle. The volume stays where it is.
- After a start, and each time gear is plugged in or a transfer failed, it ends every key on every channel it has used. That takes 0.14 s for a channel, and a key you play meanwhile goes first.
- Controllers that change the tuning, the range of the pitch wheel or the channels of the gear are not passed on, since nothing would put them back. Set the range of the wheel in the menu of the gear.

## Troubleshooting

<!-- index term="Troubleshooting" -->

| What you see | What to do |
|---|---|
| Gear says nothing plugged in | Use the socket for a computer on the gear, not the one for memory sticks. Check the 5 V, see Connecting. No hub in between |
| The gear is seen and stays silent | Set its USB driver mode to Generic. Check the MIDI channel on the card of the main board |
| A note hangs | Stop all sound on the card of the bridge on the main board |
| Notes of the band come back from the gear as if played | Gear that sends back what it gets later than 0.3 s, or with another velocity, is not recognised as an echo. None such is known |
| An update is refused | Only a .bin for the MIDI bridge. After one update, restart before the next |
| It does not show up on the main board | Switch it off and on. It waits 15 s for its own band, then any band can add it |

## Facts and figures

| | |
|---|---|
| Board | ESP32-S3 N16R8, no sound of its own |
| Gear | One USB MIDI 1.0 device, class compliant, no hub |
| Queue | Up to 256 messages wait, with room for note ends always kept free |
| Behind a 5-pin adapter | 0.96 ms for a note at 31250 baud, never more than 10 ms ahead |
| A late note | Left out after 0.1 s, as it would come at the wrong time |

The firmware and the pages are free software under the GNU GPL version 3 or later.
