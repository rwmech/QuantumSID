/*
 * File: qsid_protocol.h
 * Description: QuantumSID host protocol constants and payload helpers, shared
 *   by the module and every host. The written spec is docs/protocol.md.
 * Status: complete for protocol version 1
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_PROTOCOL_H
#define QSID_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

namespace qsid {

constexpr uint8_t kProtocolVersion = 1;

// Host to module.
enum Command : uint8_t {
  CMD_HELLO = 0x01,
  CMD_STATUS = 0x02,
  CMD_BOARD = 0x03,
  CMD_TUNE_BEGIN = 0x10,
  CMD_TUNE_DATA = 0x11,
  CMD_TUNE_END = 0x12,
  CMD_PLAY = 0x13,
  CMD_PAUSE = 0x14,
  CMD_RESUME = 0x15,
  CMD_STOP = 0x16,
  CMD_PLAY_DEMO = 0x17,
  CMD_MIDI = 0x20,
  CMD_PANIC = 0x21,
  CMD_INSTR_WRITE = 0x30,
  CMD_INSTR_READ = 0x31,
  CMD_PART_WRITE = 0x32,
  CMD_CONFIG = 0x40,
  CMD_RAW = 0x41,
  CMD_MONITOR = 0x42,
};

// Module to host.
enum Reply : uint8_t {
  MSG_ACK = 0x80,
  MSG_INFO = 0x81,
  MSG_STATUS = 0x82,
  MSG_INSTR = 0x83,
  MSG_BOARD = 0x84,
  MSG_MONITOR = 0x90,
  MSG_EVENT = 0x91,
};

enum Result : uint8_t {
  RES_OK = 0,
  RES_UNKNOWN_COMMAND = 1,
  RES_BAD_LENGTH = 2,
  RES_BAD_VALUE = 3,
  RES_WRONG_STATE = 4,
  RES_FILE_REJECTED = 5,
  RES_BUSY = 6,
  RES_SOUND_OFF = 7,  // the module started badly three times and left its engine off
};

enum State : uint8_t {
  STATE_IDLE = 0,
  STATE_TUNE = 1,
  STATE_PAUSED = 2,
  STATE_KEYBOARD = 3,
};

enum Event : uint8_t {
  EVT_TUNE_STOPPED_BY_KEY = 1,
  EVT_TUNE_ERROR = 2,
  EVT_MODULE_STARTED = 3,
};

enum ConfigId : uint8_t {
  CFG_VOLUME = 1,        // 0 to 255
  CFG_CHIP_MODEL = 2,    // ChipModel, CHIP_FROM_TUNE allowed
  CFG_6581_CURVE = 3,    // 0 to 19
  CFG_8580_DIGI_BOOST = 4,  // 0 or 1
  CFG_MUTE_VOICES = 5,   // bit mask 0 to 7
};

enum ChipModel : uint8_t {
  CHIP_FROM_TUNE = 0,
  CHIP_6581 = 1,
  CHIP_8580 = 2,
};

// Sizes both ends agree on.
constexpr uint8_t kSidCount = 1;
constexpr uint8_t kVoicesPerSid = 3;
constexpr uint8_t kPartCount = 3;
constexpr uint8_t kInstrumentSlots = 128;
constexpr uint8_t kSidRegisters = 25;     // 0x00 to 0x18
constexpr uint8_t kFilterCurves = 20;
constexpr size_t kMaxPayload = 240;
constexpr size_t kMaxTuneChunk = 236;     // TUNE_DATA bytes after the offset
constexpr size_t kMaxRawPairs = 100;
constexpr uint8_t kMaxMonitorRate = 50;
// The largest legal PSID: 124 byte header, 2 byte load address, 64 KB of data.
constexpr uint32_t kMaxTuneSize = 124 + 2 + 65536;

// Link timing from the spec, for the host side.
constexpr uint32_t kUartBaud = 1000000;
constexpr uint32_t kHostTimeoutMs = 200;
constexpr uint8_t kHostTries = 3;

// Little-endian access that is safe at any alignment.
inline uint16_t get_u16(const uint8_t *p) {
  return static_cast<uint16_t>(p[0] | (p[1] << 8));
}
inline uint32_t get_u32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}
inline void put_u16(uint8_t *p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
}
inline void put_u32(uint8_t *p, uint32_t v) {
  p[0] = static_cast<uint8_t>(v);
  p[1] = static_cast<uint8_t>(v >> 8);
  p[2] = static_cast<uint8_t>(v >> 16);
  p[3] = static_cast<uint8_t>(v >> 24);
}

struct Info {
  uint8_t protocol;
  uint8_t fw_major;
  uint8_t fw_minor;
  uint8_t fw_patch;
  uint8_t sid_count;
  uint8_t instrument_slots;
  uint8_t part_count;
  uint8_t instrument_size;
  uint8_t part_size;
  uint32_t max_tune_size;
  uint32_t flash_size;
};
constexpr size_t kInfoSize = 17;

struct Status {
  uint8_t state;          // State
  uint8_t subtune;        // 1-based, 0 when no tune is loaded
  uint8_t subtune_count;
  uint8_t chip_model;     // CHIP_6581 or CHIP_8580, the one in use
  uint32_t play_time_ms;
  uint8_t cpu_load;       // percent
  uint32_t underruns;
  uint32_t dropped_frames;
};
constexpr size_t kStatusSize = 17;

// What the module's own chip says about itself. STATUS has the rest.
struct Board {
  uint16_t chip;           // 2350
  uint8_t revision;        // of the chip
  uint8_t cores;
  uint32_t clock_hz;
  int16_t temperature_x10; // of the chip in 0.1 degrees Celsius, or kNoTemperature
  uint16_t worst_load;     // the slowest block of sound so far, permille of the time it had
  uint32_t uptime_s;
  uint8_t last_start;      // LastStart
  uint32_t line_errors;    // bytes from the host with a bad start or stop bit
  uint32_t lost_bytes;     // bytes from the host that came too fast
};
constexpr size_t kBoardSize = 25;
constexpr int16_t kNoTemperature = INT16_MIN;

// Why the module started the last time.
enum LastStart : uint8_t {
  START_NORMAL = 0,      // power-up, reset button or new firmware
  START_CRASH = 1,
  START_PANIC = 2,       // the firmware gave up
  START_AUDIO_HUNG = 3,
  START_HUNG = 4,
  START_STACK = 5,       // out of stack
};

struct Monitor {
  uint8_t sid;
  uint8_t regs[kSidRegisters];
  uint8_t env[kVoicesPerSid];
};
constexpr size_t kMonitorSize = 1 + kSidRegisters + kVoicesPerSid;

// Encoders return the payload length and need that many bytes of room.
// Decoders return false if the length is wrong, and then leave `out` alone.
size_t encode_info(const Info &in, uint8_t *out);
bool decode_info(const uint8_t *p, size_t len, Info &out);
size_t encode_status(const Status &in, uint8_t *out);
bool decode_status(const uint8_t *p, size_t len, Status &out);
size_t encode_board(const Board &in, uint8_t *out);
// Takes a longer one too: a later version may add fields at the end.
bool decode_board(const uint8_t *p, size_t len, Board &out);
size_t encode_monitor(const Monitor &in, uint8_t *out);
bool decode_monitor(const uint8_t *p, size_t len, Monitor &out);

// Short English text for a result code, for logs and the web page.
const char *result_text(uint8_t result);

// False for MIDI and PANIC, which get no reply.
inline bool command_has_reply(uint8_t type) {
  return type != CMD_MIDI && type != CMD_PANIC;
}

}  // namespace qsid

#endif  // QSID_PROTOCOL_H
