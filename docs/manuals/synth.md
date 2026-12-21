# Synth

<!-- manual name="Synth" logo="h1 svg" logo-of=band subtitle="FM, analog, a piano, a plucked string and drums, from a USB MIDI keyboard or the band" date=2026-12-21 print="All of this and more is in the manual to print, docs/manuals/synth.pdf in the project." colophon="QuantumSID is free software and open hardware by Robert Mech. Firmware and pages: GPL-3.0-or-later. Hardware: CERN-OHL-S-2.0. The sound comes from AMY by shorepine, under the MIT license. The screenshots show the page against a stand-in for the board on a PC, with made-up names and addresses. This manual and the guide on the page are made from one text, docs/manuals/synth.md." -->

<!--
  The source of the manual of the synth and of the guided tour on its page. How to write it:
  docs/manuals/README.md. Every claim comes from host/synth-unit/README.md and the code, and what
  has not been tried on a board says so in a box.
-->

## Welcome

The synth is an instrument of QuantumSID with sounds of its own: DX7 style FM, analog style sounds, a piano, a plucked string and drums. It plays from a USB MIDI keyboard plugged into it, and from the main board of a band by radio. The sound comes from AMY, a synthesizer library for small boards.

> Not tried on a board: The synth builds for the ESP32-S3 and for a stock ESP32, and passes its tests on a PC. It has not run on a board yet, so how many notes it holds and how it sounds there are still to be heard.

### Two boards

- An ESP32-S3 N16R8 with two USB-C ports. A keyboard goes into its port marked USB.
- A stock ESP32 with an ESP32-WROOM-32, 4 MB of flash and no PSRAM, with 30 or 38 pins. It has no USB host, so it plays from the band and from the console only, and the piano gets fewer voices.

Both need a MAX98357A amplifier breakout and a speaker of 4 ohm.

### The guide on the page

The page of the synth has a guide of its own. A small signpost sits in a corner of each part, and Guide at the top lists them. The guide only points and explains, it never presses anything.

## Wiring

Wire with USB unplugged.

<!-- index term="Wiring" -->

| Amplifier | ESP32-S3 | ESP32 |
|---|---|---|
| VIN | 5V | 5V, also marked VIN |
| GND | GND | GND |
| BCLK | GPIO 4 | GPIO 26 |
| LRC | GPIO 5 | GPIO 25 |
| DIN | GPIO 6 | GPIO 27 |
| GAIN, SD | open | open |

- Before the amplifier goes on, power the board and measure the 5V pin against GND: about 5 V. Some boards feed that pin only after a jumper is closed.
- The speaker goes on the terminal of the breakout. Neither of its wires may touch GND.
- On the ESP32-S3 the computer goes on the port marked COM, the keyboard on the one marked USB, through a USB-C to USB-A OTG adapter.

> Careful: On the common two-port ESP32-S3 boards the port marked USB gives a keyboard no 5 V. Bridge the pads marked USB-OTG on the back, and never plug a computer or a charger into that port afterwards. Or use an OTG Y-cable with its own 5 V input. Measure about 5 V on the keyboard side before you plug it in.

<!-- index term="Light on the board" -->

The light of the ESP32-S3 board is dim blue when idle. It flashes with every note and glows as loud as it sounds: low keys amber, the middle green, high ones blue. Red is for errors. The stock ESP32 boards have no such light.

## Playing

- Notes with velocity, the pitch bend over two semitones, and the sustain pedal.
- The mod wheel gives vibrato. Controller 74 is brightness, for the analog sounds and the plucked string. Controllers 7 and 11 are the volume.
- A change of sound keeps all of these where they are.
- All MIDI channels play the same sound. A key ends a demo.
- Keys under 33 play an octave up with the plucked string, which AMY cannot tune lower.

Eight voices at full velocity stay below full scale with every sound. Beyond that a sound can get too loud and the peaks are rounded off, then cut flat: it distorts and does not wrap around. The five sounds with the highest peaks are 2 to 6 dB quieter than the rest for that reason.

### How many notes

A sound gets as many voices as fit in memory. On the stock ESP32 that is 10 at most: FM 6, pads 10, analog 10, the plucked string 10, the piano 2. The ESP32-S3 has more memory, and how many it holds is still to be measured. Before a sound is loaded, the synth looks at what is free. If the sound would leave too little, it gets fewer voices, and the page shows them as, for example, 3 of at most 6, memory is short.

> Not tried on a board: The memory left over is counted from the code and measured on a PC, not on a board.

## The page

On Solo the synth opens an open Wi-Fi network named `QuantumSynth-` and four characters, and the page is at `http://192.168.4.1` there. In a band it is on the network of the main board, and the Open its page link on the main board leads to it.

### The state

<!-- tour state area="[data-guide=state]" go=# -->

What the synth is doing now. The page asks every 2 seconds.

<!-- shot state size=1000x760 margin="44,10" dots=left -->

#### Sound
<!-- step sound-now target="tr:has(#sound)" -->
The sound that plays now, chosen by a program change from the keyboard, from the band, or at the console.

#### Voices
<!-- step voices-now target="tr:has(#voices)" -->
How many notes of this sound can sound at once, of how many it may have. Memory is short means the sound got fewer than it wanted.

#### Volume
<!-- step volume-now target="tr:has(#volume)" -->
The volume of the whole synth in percent, or muted. Only a main board mutes it, and the mute ends with the band.

#### Band
<!-- step band-state target="tr:has(#band)" -->
On its own, looking for its main board, waiting to be let in, or in the band, with the name of the network of that band.

#### Firmware
<!-- step fw-version target="tr:has(#fw)" -->
The version of the firmware that runs now, and the chip it was built for.

### New firmware

<!-- tour update area="[data-guide=update]" go=# -->

A new firmware from a file, over the air.

<!-- shot update size=1000x760 -->

#### Choose and install
<!-- step update-go target="#go" -->
Choose a .bin file built for this synth and its chip, then Install. The synth restarts with it, and goes back to the one it has now if the new one does not come up.

A new firmware is kept once it has run for 30 s with the Wi-Fi up. An image for the other chip or for another instrument is refused. While an update installs, the sound drops out on the stock ESP32.

> Careful: Anyone on the same network can install firmware, without a password, as on the SID.

## In a band

- Power up the synth, open the Live page of the main board and press Add to the band. Nothing has to be set on the synth. Remove from the band puts it back on Solo.
- It shows up as Synth. The keys, the pedal, the bend and the knobs of the band are its own: when the radio goes quiet or the keyboard of the main board goes to another instrument, the synth lets go of what came from there. A keyboard plugged in here plays on through all of that.

<!-- index term="Settings on the card" -->

| Setting on the card of the main board | Range |
|---|---|
| Volume | 0 to 100 |
| Mute | on or off. The volume stays where it is |
| Sound | 0 to the last one |
| Voices | 1 to 32, fewer if the sound does not fit that often |
| Brightness | 0 to 127, as controller 74. Not kept, like a wheel |
| Play the demo of the sound | a press |
| Stop all sound | a press |

A change made on the synth, at the console or by a key, is told to the main board.

## Troubleshooting

<!-- index term="Troubleshooting" -->

| What you see | What to do |
|---|---|
| No sound | Measure 5 V on the 5V pin, check the three wires to the amplifier and that no wire of the speaker touches GND |
| The keyboard does nothing | Only the ESP32-S3 takes a keyboard. Check the 5 V on its port marked USB. No hub in between |
| Memory is short | The sound got fewer voices than it wanted. Another sound may get more |
| It distorts with many keys | More than eight loud voices can go over full scale. Lower the volume |
| An update is refused | Only a .bin for the synth and the same chip |
| It does not show up on the main board | Switch it off and on. It waits 15 s for its own band, then any band can add it |

## Facts and figures

| | |
|---|---|
| Boards | ESP32-S3 N16R8, or a stock ESP32-WROOM-32 with 4 MB of flash |
| Sound | AMY, 44.1 kHz, the same on both channels, into a MAX98357A |
| Voices on the stock ESP32 | 10 at most for a sound, 2 for the piano |
| Flash of the stock ESP32 | Two slots of 1920 KB for updates, 64 KB for settings |

The firmware and the pages are free software under the GNU GPL version 3 or later. AMY is by shorepine, under the MIT license.
