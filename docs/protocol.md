# QuantumSID host protocol (draft)

Status: draft for discussion, nothing implemented. The same commands work over I2C and UART.

## Commands

- PLAY file [subtune]: load a .sid file from flash and start it
- PAUSE / RESUME: freeze and continue the current tune
- STOP: stop music and silence the SID
- SFX file|id: play a sound effect over the music (steals voice 3) or alone
- VOLUME n: master volume
- STATUS: report what is playing, busy flag, errors
- RAW reg value: write one SID register, offsets as on the C64 ($D400 + reg)

## Signals

- BUSY/IRQ (GP2): tells the host when a tune or effect ends, or the command queue is full.

## Open questions

- I2C address and register-style framing versus a byte-stream command format
- UART baud rate and framing
- How file names map to ids for hosts without strings
