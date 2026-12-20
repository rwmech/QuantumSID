/*
 * File: qsid_protocol.cpp
 * Description: Payload encoders and decoders for the QuantumSID protocol.
 * Status: complete for protocol version 1
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "qsid_protocol.h"

#include <string.h>

namespace qsid {

size_t encode_info(const Info &in, uint8_t *out) {
  out[0] = in.protocol;
  out[1] = in.fw_major;
  out[2] = in.fw_minor;
  out[3] = in.fw_patch;
  out[4] = in.sid_count;
  out[5] = in.instrument_slots;
  out[6] = in.part_count;
  out[7] = in.instrument_size;
  out[8] = in.part_size;
  put_u32(out + 9, in.max_tune_size);
  put_u32(out + 13, in.flash_size);
  return kInfoSize;
}

bool decode_info(const uint8_t *p, size_t len, Info &out) {
  if (len != kInfoSize) return false;
  out.protocol = p[0];
  out.fw_major = p[1];
  out.fw_minor = p[2];
  out.fw_patch = p[3];
  out.sid_count = p[4];
  out.instrument_slots = p[5];
  out.part_count = p[6];
  out.instrument_size = p[7];
  out.part_size = p[8];
  out.max_tune_size = get_u32(p + 9);
  out.flash_size = get_u32(p + 13);
  return true;
}

size_t encode_status(const Status &in, uint8_t *out) {
  out[0] = in.state;
  out[1] = in.subtune;
  out[2] = in.subtune_count;
  out[3] = in.chip_model;
  put_u32(out + 4, in.play_time_ms);
  out[8] = in.cpu_load;
  put_u32(out + 9, in.underruns);
  put_u32(out + 13, in.dropped_frames);
  return kStatusSize;
}

bool decode_status(const uint8_t *p, size_t len, Status &out) {
  if (len != kStatusSize) return false;
  out.state = p[0];
  out.subtune = p[1];
  out.subtune_count = p[2];
  out.chip_model = p[3];
  out.play_time_ms = get_u32(p + 4);
  out.cpu_load = p[8];
  out.underruns = get_u32(p + 9);
  out.dropped_frames = get_u32(p + 13);
  return true;
}

size_t encode_board(const Board &in, uint8_t *out) {
  put_u16(out, in.chip);
  out[2] = in.revision;
  out[3] = in.cores;
  put_u32(out + 4, in.clock_hz);
  put_u16(out + 8, static_cast<uint16_t>(in.temperature_x10));
  put_u16(out + 10, in.worst_load);
  put_u32(out + 12, in.uptime_s);
  out[16] = in.last_start;
  put_u32(out + 17, in.line_errors);
  put_u32(out + 21, in.lost_bytes);
  return kBoardSize;
}

bool decode_board(const uint8_t *p, size_t len, Board &out) {
  if (len < kBoardSize) return false;
  out.chip = get_u16(p);
  out.revision = p[2];
  out.cores = p[3];
  out.clock_hz = get_u32(p + 4);
  out.temperature_x10 = static_cast<int16_t>(get_u16(p + 8));
  out.worst_load = get_u16(p + 10);
  out.uptime_s = get_u32(p + 12);
  out.last_start = p[16];
  out.line_errors = get_u32(p + 17);
  out.lost_bytes = get_u32(p + 21);
  return true;
}

size_t encode_monitor(const Monitor &in, uint8_t *out) {
  out[0] = in.sid;
  memcpy(out + 1, in.regs, kSidRegisters);
  memcpy(out + 1 + kSidRegisters, in.env, kVoicesPerSid);
  return kMonitorSize;
}

bool decode_monitor(const uint8_t *p, size_t len, Monitor &out) {
  if (len != kMonitorSize) return false;
  out.sid = p[0];
  memcpy(out.regs, p + 1, kSidRegisters);
  memcpy(out.env, p + 1 + kSidRegisters, kVoicesPerSid);
  return true;
}

const char *result_text(uint8_t result) {
  switch (result) {
    case RES_OK: return "OK";
    case RES_UNKNOWN_COMMAND: return "Unknown command";
    case RES_BAD_LENGTH: return "Wrong length";
    case RES_BAD_VALUE: return "Value out of range";
    case RES_WRONG_STATE: return "Not possible right now";
    case RES_FILE_REJECTED: return "The module cannot play this file";
    case RES_BUSY: return "The module is busy";
    case RES_SOUND_OFF: return "The sound is off. Unplug the module to start it again";
    default: return "Unknown result";
  }
}

}  // namespace qsid
