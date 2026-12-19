# common

Code both ends of the link share: the RP2350 module and any host. Plain C++17, no libraries, no heap, no exceptions, no RTTI. Compile every `.cpp` here into your firmware and add this folder to the include path.

- `qsid_protocol.h`: command, reply, result, state, event and CONFIG numbers, the limits, and encode/decode helpers for INFO, STATUS and MONITOR.
- `qsid_crc.h`: CRC-16/CCITT-FALSE for frames, CRC-32 for tune files. Both can be continued over several buffers.
- `qsid_frame.h`: `encode_frame()` and `FrameDecoder`. Feed the decoder every received byte; it drops and counts anything that is not a whole valid frame.
- `qsid_instrument.h`: the 100 byte instrument blob, the 8 byte part blob, their field tables, checks and defaults.
- `qsid_presets.h`: the factory sounds. The module boots with preset N in instrument slot N.

The spec is [docs/protocol.md](../docs/protocol.md).

## Building an editor from the field table

- Loop with `for (const Field &f : instrument_fields())`. Fields of one `group` are next to each other.
- `control` says which input suits the field. If `names` is set, show `names[value - min]` instead of the number.
- Otherwise show `value / 10^decimals` and then `unit`.
- `field_get` and `field_set` read and write a blob at any alignment. `field_set` clamps.
- `name` is the only text field. Use `set_instrument_name`.

## Things to know

- A blob inside a received payload sits at an odd address. Copy it into an `Instrument` with `memcpy`, never cast the pointer. Cortex-M33 and Xtensa can both fault on it.
- The module refuses a blob with any field out of range (result 3). Call `clamp_instrument` before you send one from an old file.
- `format` is the first byte of an instrument and is 1. It goes up if the layout ever changes.
- Waveform values are the SID's own bits, so 3, 5, 6 and 7 are the combined waveforms. Noise plus another waveform is not offered, because it locks up a real SID's noise generator.
- Ring and sync listen to the previous oscillator: 2 listens to 1, 3 to 2, and 1 to 3. They do nothing in poly mode.
- The preset cutoffs are set for the 8580 filter. On a 6581 the same numbers sound darker.
