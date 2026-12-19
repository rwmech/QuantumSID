/*
 * File: engine.h
 * Description: The whole QuantumSID sound engine behind a few functions: SID
 *   emulation, tune player, keyboard synth and every module-side command in
 *   docs/protocol.md. The firmware only moves audio blocks and frames.
 * Status: API stable for protocol version 1
 * Required libraries: common/ and third_party/resid16 of this repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_ENGINE_H
#define QSID_ENGINE_H

#include <stddef.h>
#include <stdint.h>

#include "file_fault.h"
#include "qsid_protocol.h"
// Threads: call everything from the one core that renders audio, between
// blocks, because there is no locking inside. Only busy(), light() and state()
// may be called from anywhere; each reads a single byte.
//
// Memory: all state is static. Nothing here uses the heap or a large stack.
//
// Time: after init() no call does a long job in one go. command() is designed
// to stay under 1 ms on a 150 MHz Cortex-M33. The slow jobs are cut up: the file
// CRC runs as TUNE_DATA arrives, and the C64 memory is built a slice per sample.
//
// What render() costs depends on the tune, but it has a limit. A tune's code
// runs at C64 speed, about 22 CPU cycles per sample, and most tunes rest for
// most of them. The SID is clocked once per sample, and again for a register
// access in the middle of one: 1.5 times per sample at most over time, and 96
// times in 64 samples in a burst. On a PC the worst tune that could be made
// costs twice as much as the demo. Leave room for that when you measure.
namespace qsid {
namespace engine {

// Call once at start, before anything else. `sample_rate` is the real I2S rate
// in Hz, 32000 to 96000; pass what the clock divider actually gives, since the
// pitch depends on it. Calling it again starts over from a clean state. It also
// queues EVT_MODULE_STARTED. This one may take longer than 4 ms, because it
// builds the filter tables: call it before the audio DMA runs.
void init(uint32_t sample_rate);

// What INFO reports about the firmware. Optional, all zero until it is called.
// init() does not change it.
struct Identity {
  uint8_t fw_major;
  uint8_t fw_minor;
  uint8_t fw_patch;
  uint32_t flash_size;  // bytes, read from the real chip
};
void set_identity(const Identity &identity);

// Numbers only the firmware knows, reported in STATUS. Call it as often as you
// like, for example once a second.
void set_health(uint8_t cpu_load_percent, uint32_t underruns,
                uint32_t dropped_frames);

// Fills `frames` mono samples. Always fills all of them and never blocks, no
// matter what a tune does. 16 to 128 frames per call is sensible: commands take
// effect between calls, so the block length adds to the key-press delay.
void render(int16_t *mono, size_t frames);

// Runs one command from a decoded frame. `payload` may be null if len is 0.
// `reply_payload` needs room for kMaxPayload bytes. On return *reply_type is the
// message to send back with the same seq, and *reply_len its payload length.
// *reply_type is 0 if the command gets no reply (MIDI and PANIC).
//
// PLAY and PLAY_DEMO answer at once, and busy() and STATUS show the tune from
// then on. What you hear starts later: first 256 samples (5 ms) of silence while
// the C64 memory is built, then the tune's own init routine at C64 speed. That is
// usually well under 100 ms, but a tune that unpacks itself can take several
// seconds. Nothing limits it, so leave it to the user to press stop.
// A note-on plays in the next block, also when it stops a tune.
void command(uint8_t type, const uint8_t *payload, size_t len,
             uint8_t *reply_type, uint8_t *reply_payload, size_t *reply_len);

// True if an event is waiting. Send it as MSG_EVENT with seq 0 and a payload of
// the one byte `code`. Call it after each block until it returns false.
bool poll_event(uint8_t *code);

// True when a MONITOR message is due at the rate the host asked for. Send the
// kMonitorSize bytes as MSG_MONITOR with seq 0. Call it once after each block.
bool poll_monitor(uint8_t *payload);

// The level for the BUSY pin: true while a tune is playing or paused.
bool busy();

// A value from State.
uint8_t state();

// False from PLAY until the init routine of the tune has returned, while the
// tune loads or unpacks itself at full CPU speed. True from then on, and true if
// no tune plays. A pause changes nothing. Reads a few bytes, so ask as often as
// you like, but only from the core that renders.
//
// A few tunes, mostly RSID, never return from init and play from inside it. It
// stays false for those, so a guard that waits for it needs a limit of its own.
bool tune_init_done();

// Why the last file was refused, for a console. Ask after TUNE_END has answered
// RES_FILE_REJECTED, or TUNE_BEGIN RES_BAD_VALUE. FILE_OK again from the next
// TUNE_BEGIN that is accepted. file_fault_text() puts it into words.
// A TUNE_BEGIN with a bad size right after a refused file leaves the reason for
// that file, because TUNE_END once more still answers for it.
FileFault file_fault();

// How loud a voice is right now, 0 to 255, for the status LED. `voice` is 0 to
// 2 for the first SID.
uint8_t light(uint8_t voice);

}  // namespace engine
}  // namespace qsid

#endif  // QSID_ENGINE_H
