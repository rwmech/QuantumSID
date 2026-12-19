# Build plan and queue

Applies to versions: before the first release. Updated 2026-12-19.

## First build

- `common/` protocol framing, instrument and part tables, shared by both ends. Lane: core.
- `engine/` portable engine: 6502, PSID player, SID register handling, instrument player, built-in demo tune and presets. Lane: core.
- `third_party/resid16` SID emulation imported from SIDKick-pico. Lane: core.
- `firmware/` RP2350 image: I2S out, UART link, USB serial console, status LED. Lane: firmware.
- `host/esp32-web/` ESP32-S3 image: Wi-Fi, web page, tune library, USB MIDI host, UART link. Lane: host.
- `tests/` PC tests for `common/` and `engine/`. They need g++ on the PATH.

Bring-up order on hardware: test tone, then demo tune, then a tune from the web page, then the keyboard.

## Queued, ask before starting

- Drum loops started from a keyboard button, playing along with live notes. Needs a sequencer in the engine and a rule for sharing three voices.
- Tracker support. Check FOSS trackers and their formats and licenses first (GoatTracker, SID-Wizard, CheeseCutter).
- Second emulated SID for 6 voices. Measure CPU load with one first.
- Chained modules for more voices. The protocol already carries a SID index.
- Tunes in the module's own flash over USB mass storage.
- I2C slave with the same messages.
- Keys borrowing voices from a running tune instead of stopping it. Offered 2026-12-19; the owner chose stopping.
