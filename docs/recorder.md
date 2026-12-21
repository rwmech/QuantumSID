# The recorder: audio loops from a guitar or a voice, and the band as one file

Design of 2026-12-21, nothing in here is built. Asked for by the owner that day: an instrument that records a loop from a guitar or a microphone and plays it back as part of the band, and a way to get the whole band into one rendered file. Prices were looked up on 2026-12-21 in public shops and change often. What was not checked against a primary source says so.

## Bottom line

- The recorder is one more instrument: an ESP32-S3 N16R8 with an I2S ADC (PCM1808) and the line out that every instrument is to get (PCM5102A). Parts about 30 USD. The owner has no spare ESP32-S3, so that board has to be bought.
- To the main board it is a track like any other. Its "notes" are clips: a note on key n plays clip n from its start, for as long as the note lasts. So lead-in, metronome, retry, drag and drop, quantize, shorten, lengthen and nudge, all asked for on the Looper page on 2026-12-21, work on audio as they do on notes, with the same code.
- Audio never goes over ESP-NOW. The recorder keeps its own clips and its own copy of where they are placed, and starts each one itself on the shared clock, to the sample. Clips move over the hotspot only when somebody saves or loads a song.
- The rendered file of the whole band: render from the notes on a PC, with the same SID and AMY engines that already build there, plus the audio clips placed to the sample. One WAV of the mix and one for each track. No new hardware. Outside gear behind the MIDI bridge gets into it by recording it through the recorder like a guitar. A "Render" key in the page comes later, if the owner allows a WebAssembly compiler to be installed.
- A side effect worth having: with a cable from an instrument's line out, the recorder measures the time from the band's clock to the sound of that instrument, and how far its crystal drifts. Both are on the list of what has not been measured yet.

## Open questions for the owner

Each has a pick. Without an answer the pick gets built.

- The board for the recorder:
  - ESP32-S3 N16R8 with a PCM1808 ADC and a PCM5102A DAC, wired on the bench. About 12 + 9 + 8 USD. 8 MB PSRAM, about 80 s of mono audio in memory and about 2 minutes in flash, the same board and firmware base as every other instrument. Pick.
  - AI-Thinker ESP32-Audio-Kit (ESP32-A1S, ES8388 codec, microphones, SD slot), about 17 to 25 USD, no wiring. Classic ESP32: 4 MB of PSRAM usable (sources disagree on 4 or 8 MB on the module), about 45 s in memory, no USB host. Whether it has a line in jack was not confirmed. A choice if the owner wants to start before an S3 arrives.
  - A class-compliant USB audio interface on the S3's USB port. Solves guitar and microphone in one box, but the driver is untried here and works only with USB Audio 1.0 at full speed. See "Audio in". Later, not first.
- Where takes are kept: in the 16 MB flash only, about 2 minutes in all (pick), or a microSD card as well, a breakout of about 1 to 3 USD (not looked up) and 6 pins, for hours. The SID has no SD card by decision. The recorder may differ, and needs one only if a whole band mix is ever recorded on it.
- Mono or stereo takes: mono, 44.1 kHz, 16 bits (pick). Stereo halves every time given here, and a guitar or a voice is mono.
- A clip made longer than its audio: it repeats (pick), as a loop does, or silence follows.
- One recorder, how many tracks: one track that plays up to 8 clips at once (pick). Several tracks on one board, such as guitar and voice, need the main board to give one instrument several tracks. Possible later.
- The click while a microphone records: only on the recorder's headphone out (pick), so that the microphone does not hear it. Today the click is played by an instrument chosen on the Looper page, which a microphone in the same room would record.
- "Record the band": a key on the main board that writes every note, setting and tune start of every instrument into the song while it is on, so that live playing can be rendered too, and not only loops. Pick: yes. It changes what the product does, so it is asked.
- How a song with audio is kept: one .zip without compression that holds song.mid and the clips as WAV files (pick), a folder of loose files, or the audio inside the .mid as exclusive messages (no: other programs choke on 100 MB of SysEx, and the board's limit for a .mid is 512 KB).
- Where the render runs: on a PC now (pick), in the browser once a WebAssembly compiler may be installed, or on the main board itself (no install, but speed unknown and the main board plays nothing meanwhile).

## Audio in

What the recorder needs at its input is a line level signal, about 1 V. A guitar and a microphone are not that.

| Source | What it gives | What it needs |
|---|---|---|
| Line: phone, keyboard, a digital piano's out, a mixer, an instrument's line out | about 0.3 to 2 V | nothing, straight into the ADC |
| Electric guitar, passive pickups | about 0.1 to 1 V peak, from a source of high impedance | a load of about 1 MOhm, or the treble goes. A buffer with some gain in front |
| Dynamic microphone | a few mV, balanced | 40 to 60 dB of gain, an XLR input |
| Condenser microphone | more, balanced | the same and 48 V phantom power |

Figures for guitar and microphones are general knowledge and not checked against a datasheet here.

The options for the converter:

- A separate I2S ADC, PCM1808, plus the PCM5102A. TI: 24 bits, 99 dB SNR, 8 to 96 kHz, 3 Vpp full scale on single-ended inputs, needs a system clock of 256, 384 or 512 times the sample rate from the ESP32, 5 V analog and 3.3 V digital. The PCM5102A: 112 dB SNR, 2.1 Vrms ground-centred out, needs no system clock, drives line loads down to 1 kOhm. Modules: PCM1808 from about 9 USD, PCM5102A from about 8 USD (marketplace listings, 2026-12-21). The input impedance of the PCM1808 is not on TI's product page and was not checked. Pick, because the line out is needed anyway and the two share the I2S port.
- A codec with ADC, DAC and microphone amplifier in one chip:
  - WM8960 board from Waveshare, 11.99 USD: ADC 94 dB, DAC 98 dB, a MEMS microphone, a headset jack and 1 W speaker outputs. Its line inputs are not brought out to a jack on that board (Waveshare's page names none).
  - ES8388: 2 ADC and 2 DAC channels, microphone amplifier, headphone amplifier, line inputs. Its datasheet could not be read here (PDF without a text layer for the tools at hand), so its figures are unverified. Sits on the ESP32-A1S Audio Kit.
  - One chip is less wiring, but a register driver over I2C has to be written or taken from ESP-ADF, and the board choice decides which inputs reach a jack.
- The S3's own ADC: no. 12 bits, at most 83,333 conversions a second on all channels (soc_caps.h of ESP-IDF 5.4), no anti-alias filter, and its timing is not tied to the I2S clock. Espressif's documentation gives no figure for noise. Fine for a knob, not for music (judgement, not measured).
- A USB audio interface on the S3's USB host:
  - Espressif's `usb_host_uac`, version 1.5.1, Apache-2.0, for ESP-IDF 5.0 and later, on the ESP32-S3 among others, marked as actively developed, about 73,000 downloads. It handles USB Audio Class 1.0 only, and PCM only. It has a receive path (events RX_CONNECTED and RX_DONE) and keeps the stream in a ring buffer that may live in PSRAM. ESP-IDF 5.4 itself supports isochronous transfers on the host (hcd_dwc.c). Not tried by anybody here.
  - The S3 has a full-speed port, 12 Mbit/s (Espressif's design guidelines). Interfaces that only offer USB Audio 2.0 at high speed will not work. Many of today's interfaces are those.
  - Example of one that fits on paper: Behringer UM2, USB 1.1, 32, 44.1 and 48 kHz, instrument input 1 MOhm, XLR with switchable 48 V, a direct monitor switch, no driver needed on macOS, so class compliant (Behringer's page). Price not looked up. Counter-example: the Xenyx 802S mixer streams UAC2 (a retailer's page), so it would not work on this port.
  - Costs: the interface's own clock is a third one to follow, the port gives the interface its power (phantom power from USB draws more than a keyboard), and the S3's USB port is then taken. Licence: Apache-2.0 code may be combined with GPLv3 code according to the FSF's licence list. The FSF's site did not answer today, so that was not re-read.

The front end, so that guitar and voice reach line level:

- Guitar: any buffered pedal, a DI box, the line or headphone out of a guitar amp or modeller, or a small board of our own with a rail-to-rail op amp on 5 V, 1 MOhm in and a gain of about 2 to 10. Parts under 5 USD (estimate, not looked up). Active pickups usually drive a line input directly (general knowledge).
- Microphone: a small mixer or interface used for its preamp and phantom power, with its analog out into the recorder. A Xenyx 802S has two microphone preamps with phantom power, about 70 to 100 USD (retailers, 2026-12-21). A 48 V supply on a 5 V instrument board is not worth it.
- Pick: the recorder takes line level only, at first. Guitar and voice come through what the player already has, or a small mixer. The mixer is also the cheapest monitoring and the base of render option (a) below.

Monitoring, so that the player hears himself:

- In the preamp or mixer, analog: no delay. Best, and needs nothing from us.
- Through the recorder, line in to its out: by calculation 2 blocks of 64 frames in and 2 out are 5.8 ms at 44.1 kHz, plus the converters' own delay, which is under 1 ms by general knowledge and not checked in the datasheets. So about 6 to 7 ms. For comparison, standing 2 m from a guitar amp is 5.8 ms of air. The PCM5102A is a line out, so headphones need an amplifier behind it (TI: loads down to 1 kOhm).
- A microphone in the room also records the band's speakers. Singing to the band on headphones avoids that, which is a reason to give the recorder a headphone mix later.

## The instrument

- Board: ESP32-S3 N16R8, as every instrument, about 12 USD (marketplace, 2026-12-21). The PCM1808 and PCM5102A share one I2S port in full-duplex mode, with BCLK, WS, MCLK, data in and data out: 5 GPIOs. ESP-IDF 5.4 says that in full-duplex mode TX and RX share the clocks but are not started in step. So every DMA block gets a time stamp, and the delay through the board is measured, not assumed.
- The speaker amp (MAX98357A) can stay for playing alone, on the same data line as the PCM5102A, as band.md plans for line out.
- Sample rate 44.1 kHz, like every engine of the band and the MAX98357A, so nothing is resampled on the way to a render. Kept as 16 bits, recorded as 24 so that a quiet guitar keeps its bits until the level is set.
- Memory, by calculation: mono 16 bits at 44.1 kHz is 88.2 KB a second, 5.3 MB a minute. Of 8 MB of PSRAM about 7 MB are for audio, so about 80 s at once. An 8-bar loop at 120 BPM in 4/4 is 16 s and 1.41 MB, so about 5 of them, with room for the take in progress.
- Over a restart: a take is written to flash once it is done, while nobody records. Of 16 MB about 10 MB can be a partition for takes, about 2 minutes. How long writing 1.4 MB takes was not measured. Writing stops the caches, so the firmware runs from PSRAM as the SID's does (`CONFIG_SPIRAM_XIP_FROM_PSRAM`), and the DMA buffers and their interrupt stay in internal memory. A take that is not yet written is lost at power off, and the page says so.
- A stock ESP32 (WROOM-32, no PSRAM): about 100 KB of RAM left for audio (guess), so about 1 s. Not a looper. With an SD card it could record and play one or two clips from the card, and its APLL can follow the band's clock exactly, which the S3 cannot (ESP-IDF 5.4: S3 I2S clocks are PLL_F160M, XTAL or external, no APLL). Different memory model, SD delays that need buffers, a second code path. Pick: not worth it, buy the S3.

## In time with the band

- The recorder needs no notes, only the clock. A take starts and ends on bar lines that it works out itself from BEAT and the shared clock, so the radio's 1 to 56 ms do not move it. The main board only says which bar, ahead of time.
- Lead-in of 1 to 4 bars: the main board's, as decided for the looper. It sends the take for the bar after the lead-in, so there is always a bar or more for the message to arrive.
- Record pressed without a lead-in: the take starts on the next bar line if the press arrives in time. While armed, the recorder keeps the last 2 s in a ring (176 KB), so a take whose bar has just passed, and a note played a little early, still have their start.
- Delay on the way in and out: the clock time of each DMA block is stamped when it completes. A sample's real time is its block's stamp less the converter's delay. The converter delay is one number for the board, measured once with the loopback test below. A clip is stored with that already taken off its head, so a clip always starts at the moment the sound was made.
- Playing out: a clip sample is handed to DMA early by the delay of the way out, so it leaves the DAC on its tick. Like every instrument the recorder also has its timing offset of -500 to +500 ms (band-protocol.md).
- Drift: the shared clock follows the main board's crystal, the I2S clock follows the recorder's. Espressif asks for crystals within plus or minus 10 ppm, so two boards can be 20 ppm apart. By calculation that is 1.2 ms or 53 samples a minute, 0.3 ms in one 16 s pass, 12 ms after 10 minutes if nothing is done. Two things are done:
  - While recording, samples are counted against the clock. The take is stored with its length in clock time, and stretched by those few ppm to the nominal 44.1 kHz when it is saved. Inaudible at that ratio.
  - While playing, a clip's position comes from the clock each time, as the looper does for notes ("nothing is added up, so nothing drifts"). When the sample count and the clock differ by more than one sample, one sample is left out or doubled, about once every 1 to 2 s at 20 ppm. Each pass also starts again on its own bar line.
- Whether esp_wifi_get_tsf_time() may be called from an interrupt was not checked. If not, the interrupt stamps with esp_timer and a task relates esp_timer to the shared clock a few times a second.
- The loopback test the owner can do on the bench:
  - Recorder alone: a 3.5 mm cable from its line out to its line in. "Measure" on its page plays a click on 20 bar lines, records them and shows the delay from bar line to recorded click, smallest, average and largest, in samples and ms. If they differ from start to start, the full-duplex start is the cause and the stamps have to cover it.
  - With an instrument that has a line out: its line out into the recorder, its metronome on. The recorder shows how late the click comes after the bar line. That is the instrument's own delay, and becomes its timing offset with one key. Without a line out: a microphone 10 cm from its speaker, which adds 0.3 ms of air.
  - Drift: the same for 10 minutes. The slope of the delay is the difference of the two crystals in ppm, answering "How far the clock of a unit is off, over 10 minutes" in band-protocol.md.

## In the band

What the main board sees:

- HELLO with a new kind, 5 recorder, notes at once 8, and the bits for loops, volume, mute and settings. A main board that does not know 5 shows it like 0.
- Settings through SETTINGS, numbers from 16: input gain, input level as a meter (kind level, not stored), monitor on or off and its level, click on the headphones, the delay of the board, pre-roll, and the space left in seconds.
- Its page, through the address in HELLO, serves the level meter, the list of clips, and a picture of each clip as peaks, one pair every 10 ms, about 3 KB for a 16 s clip. The Looper page of the main board fetches those straight from the recorder, which allows that with a CORS header. Nothing of it goes over ESP-NOW.

How a clip is a note:

- The recorder's track on the main board is an ordinary pattern of the looper. A note on key n with velocity v plays clip n at level v, from the note's start to its end. Up to 128 clips, 8 at once.
- Where inside the clip it begins, for a clip cut at the front, goes in a controller just before the note, in ticks of 1/960 beat. Two undefined controllers give 14 bits, 17 beats. Which numbers is to be settled with the lane.
- The recorder plays its own copy of the pattern with `band::Part` from common/band_looper.h, which needs no ESP-IDF and is meant for an instrument that plays its own loops. Its copy comes with LOOP OFFER and LOOP PART, which are reserved in the protocol and not built. So the recorder needs those first, the one piece of the loop protocol it cannot do without: a clip that waits for a radio message would start up to 56 ms late.
- So on the Looper page, for audio as for notes: drag a clip to any bar, quantize its start to the beat or bar, nudge it earlier or later in ticks (1/960 beat is 0.5 ms at 120 BPM, 23 samples), shorten it, lengthen it (it repeats), undo. Quantize moves the clip as a whole. What is inside a take is not moved, that would need time stretching, which is left out.
- A short fade of 5 ms at every cut, so that cuts do not click. Fixed at first.

The messages that are new, numbers to be given in band-protocol.md, perhaps 0x50 on:

- TAKE, main board to recorder: clip number to fill, bar to start, bar to end or 0 for open, and whether it replaces a clip. Retry, as the owner chose, is a TAKE that replaces the clip just recorded: the old take is thrown away and the same bars are recorded again after the lead-in.
- TAKE STOP: end at this bar.
- TAKE STATE, recorder to main board, on each change: waits, records, done, failed, with clip number, length in ticks, peak level and seconds left. When done, the main board writes the note for it into the pattern, so the clip shows at once on the page.
- Everything else is what exists: SETTING, CHANGED, BEAT, MIDI for live triggering of a clip from a pad, which is then as late as the radio.

## The rendered file

The owner's "bigger issue". Five ways:

| | How | Exact to the sample | Misses | Hardware | Work |
|---|---|---|---|---|---|
| a | Every line out into a mixer, the mix into a PC or the recorder | no, it is what was heard | stems, unless the interface records many channels | a line out on each instrument (PCM5102A, about 8 USD each), a mixer (about 70 to 100 USD). On the recorder also an SD card: 3 minutes of stereo are 32 MB | none, into a PC |
| b | Render from the notes on a PC: the song's .mid, each instrument's sounds and settings, through the same SID and AMY engines, plus the clips | yes | the room, outside gear unless it was recorded as a clip, what nobody recorded as notes | none | a renderer of about the size of the synth's render.cpp, plus the snapshot of sounds |
| b2 | The same in the browser, compiled to WebAssembly, a "Render" key on the page | yes | the same as b | none | b, plus a build with a WebAssembly compiler, which is an install that the owner decides |
| c | Each instrument records its own output on the shared clock and sends it afterwards | yes, if the drift is corrected as above | outside gear, the room. Instruments without PSRAM | PSRAM on each instrument. The SID: three wires | in every instrument |
| d | Each instrument streams its sound live over the hotspot | no, Wi-Fi delays vary | everything when a packet is lost | none | high, and it takes the radio from the keys |

Notes on each:

- a: needs no code, and catches all: the piano behind the MIDI bridge, a guitar amp's sound, effects pedals, the room with a microphone. One stereo file. Several supplies and one mixer may hum, band.md names isolation transformers as the cure.
- b: the engines already build and run on a PC for the tests, and the synth's tests already write WAV files with the firmware's own engine (host/synth-unit/tests/render.cpp). The SID's 6502 player builds there too, so SID tunes can be rendered as well. What a render needs that the song does not hold yet:
  - The sounds and settings of each instrument at the start: the main board asks SETTINGS of each when "Record the band" starts, and keeps the values in the QBnd chunk. Own sounds of the SID live on the SID and come along as a file from its page.
  - Every change during the song: CHANGED already reports every change of a setting, whoever made it, so the main board can log those, and knob moves as well.
  - Tune starts: TUNE carries a clock time, the .sid file comes from the SID.
  - Live keys: the main board sees those it sends. Keys played on an instrument's own keyboard come only with PORT 1, which is planned.
  - The result is the band as it was meant, every note on its tick, without the radio's jitter.
- b2: the same C++ with no operating system in it, so one source for both. Size and speed of the WebAssembly build were not measured. AMY's own project is said to have a web build, not checked here.
- c: for the SID, the UART link of 1,000,000 baud carries 100,000 bytes a second, and mono audio needs 88,200. That leaves too little for the notes, and the RP2350's 520 KB hold 6 s. But the SID's ESP32-S3 can listen on the same three I2S wires that go to the amp, as an I2S slave (ESP-IDF 5.4 has that role), and record into its PSRAM. No change on the RP2350. 8 MB of PSRAM still limit it to about 80 s, so a whole song needs an SD card or lossy packing. The synth on a stock ESP32 has no PSRAM at all.
- d: one mono stream is 0.7 Mbit/s, eight are 5.6 Mbit/s through the main board's radio, which also carries ESP-NOW. What that does to the keys is not measured, and the plan already lists "with a tune uploading" as a test still to do. Left out.
- Also possible: rendering on the main board itself, streamed into a download. Nothing to install anywhere, but nobody knows yet whether the SID engine runs in real time on an ESP32-S3, and offline it may take several times the song's length while the board plays nothing.

Pick: b now, on the PC, since it costs nothing and is exact. Clips from the recorder are placed in it to the sample. The piano behind the MIDI bridge gets in by recording its audio out through the recorder while the band plays its part. b2 once the owner allows the compiler. a for those who want the room.

How audio is kept with a song:

- MIDI cannot hold audio, and the board takes .mid files up to 512 KB. So song.mid keeps a table of clips in the QBnd chunk: number, file name, frames, sample rate, CRC-32, the delay that was taken off, the bar it was recorded at, the date.
- The song with audio is one .zip without compression: song.mid, clips/001.wav and so on, and the sound files of instruments. A .zip opens anywhere. Audio hardly gets smaller with the usual compression (general knowledge), and a zip without compression is easy to write in the page and on a board.
- The page builds it: song.mid from the main board, the clips from the recorder, the zip in the browser, then the download. Loading goes the other way. The main board never holds audio.
- The rendered file: song.wav, the mix, 44.1 kHz stereo, 24 bits, mixed in floating point so that nothing clips inside, with the peak reported. And stems/01-sid.wav and so on, one for each track, all of the same length from bar 1, so that any recording program lines them up. Instruments are mono today, so the mix needs a pan for each track, a new setting in QBnd, centred from the start.

## In this order

Each step is something to try on the bench.

- Render from the notes on the PC (b). Parts: none. Try: download song.mid from the Looper page, run the renderer, listen to the mix and the stems. First with factory sounds and the programs in the file, then with the snapshot of settings.
- The recorder alone, on Solo. Parts: ESP32-S3 N16R8, PCM1808 and PCM5102A modules, about 30 USD. Try: a phone into line in, record 4 bars against the recorder's own clock, play them back, the loopback test with a cable.
- The recorder in the band: TAKE on bars, lead-in, metronome, retry, clips as notes on the Looper page with drag, nudge, shorten, lengthen and quantize, and the drift correction. Needs LOOP OFFER and LOOP PART. Parts: none more. Try: record 4 bars of guitar over a SID loop, let it run for 10 minutes, listen whether it stays on the beat.
- Measuring the band: each instrument's delay and drift, and setting the timing offsets from it. Parts: a PCM5102A for the instrument to be measured, about 8 USD each, or a microphone.
- A song with audio: the .zip, saved and loaded, and the renderer taking the clips.
- Guitar and voice: a guitar buffer of our own for under 5 USD of parts, or the player's pedal, amp or a small mixer for the microphone.
- "Render" on the page (b2), after the owner's yes for the compiler.
- Later, if asked: the USB interface on the recorder, an SD card, the SID recording itself through the I2S wires (c), several tracks on one recorder.

## Not known yet

- How long writing a take to flash takes, and whether the I2S stays clean while it does.
- How exact the shared clock is between boards: band-protocol.md says it has to be measured.
- The input impedance of the PCM1808 and the converters' own delays: not on TI's product pages, the datasheets were not read.
- Whether `usb_host_uac` records from a real interface on the S3 without gaps, and how much power such an interface draws from the port.
- What hotspot traffic does to the keys, which decides how freely clips and peaks may be fetched while the band plays.
- Whether the ESP32-A1S Audio Kit has a line input on a jack, and how much PSRAM its module really has.
