# QuantumSID host side

Code that runs on the board talking to the sound module.

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `../LICENSE`.

- `esp32-web/`: ESP32-S3 web player, sound editor and USB MIDI keyboard host. It runs on a real board: the page is in use, tunes are uploaded from it and play on the module. A keyboard is not tested on hardware yet. Start with its [README](esp32-web/README.md).
- `synth-unit/`: ESP32-S3 synth with FM, analog and piano sounds from the AMY engine, played from a USB MIDI keyboard. A prototype that builds and passes its PC tests, not run on a board yet. See its [README](synth-unit/README.md).
- Small libraries for other hosts (Arduino, Raspberry Pi): not started.

Writing your own host? The messages are in [docs/protocol.md](../docs/protocol.md) and the C++ for both ends is in [common/](../common/README.md). `esp32-web/main/link.cpp` is a complete example of the host end: greeting, retries, events and a module that restarts.
