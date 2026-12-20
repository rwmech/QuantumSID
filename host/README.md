# QuantumSID host side

Code that runs on the ESP32-S3 boards: the one beside the SID's sound module, and the main board of the band.

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../LICENSE`.

- `esp32-web/`: the web player of the SID, with sound editor and USB MIDI keyboard. It runs on a real board: the page is in use, tunes are uploaded from it and play on the module, and a MIDI keyboard plays it. The main board can play it by radio. Start with its [README](esp32-web/README.md).
- `esp32-web/main_board/`: a second firmware from the same project, for the board that plays a whole band by radio. It has played the SID on real boards (2026-12-20). See [its README](esp32-web/main_board/README.md).
- `midi-unit/`: the MIDI bridge, an ESP32-S3 that plays other MIDI gear over USB, such as a digital piano. Being built: it has not run on a board and does not join the band yet. See [its README](midi-unit/README.md).
- `synth-unit/`: ESP32-S3 synth with FM, analog and piano sounds from the AMY engine, played from a USB MIDI keyboard. A prototype: it builds and passes its PC tests, and has not run on a board or joined the band yet. See its [README](synth-unit/README.md).
- Small libraries for other hosts (Arduino, Raspberry Pi): not started.

Building an instrument of your own for the band? Read [docs/make-an-instrument.md](../docs/make-an-instrument.md).

Driving the SID's sound module from your own board? The messages are in [docs/protocol.md](../docs/protocol.md) and the C++ for both ends is in [common/](../common/README.md). `esp32-web/main/link.cpp` is a complete example of the host end: greeting, retries, events and a module that restarts.
