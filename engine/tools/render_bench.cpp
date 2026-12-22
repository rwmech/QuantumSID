/*
 * File: render_bench.cpp
 * Description: Times engine::render() on the PC for the cases that matter on the
 *   board: silence, the demo tune on both chips, a slow factory sound with three
 *   notes, a resonant filter sweep, and .sid files given on the command line.
 *   Prints nanoseconds per sample, the median of several runs. The PC is not
 *   the board: use it to compare two versions, not to predict the load.
 * Status: complete
 * Required libraries: third_party/resid16, see tests/README.md for the include
 *   paths. Build it without the files of tests/
 * Usage: render_bench [-r runs] [-s seconds] [file.sid ...]
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "engine.h"
#include "qsid_crc.h"
#include "qsid_presets.h"
#include "qsid_protocol.h"

using namespace qsid;

namespace {

constexpr uint32_t kRate = 44101;
constexpr size_t kBlock = 64;
uint8_t reply[kMaxPayload];

void send(uint8_t type, const uint8_t *payload, size_t len) {
  uint8_t reply_type = 0;
  size_t reply_len = 0;
  engine::command(type, payload, len, &reply_type, reply, &reply_len);
}
void send(uint8_t type, std::initializer_list<int> bytes = {}) {
  uint8_t payload[kMaxPayload];
  size_t len = 0;
  for (int byte : bytes) payload[len++] = static_cast<uint8_t>(byte);
  send(type, payload, len);
}
void config(int id, int value) { send(CMD_CONFIG, {id, value & 255, value >> 8}); }

void boot(int chip, int curve) {
  engine::init(kRate);
  uint8_t code;
  while (engine::poll_event(&code)) {
  }
  config(CFG_VOLUME, 180);
  config(CFG_CHIP_MODEL, chip);
  config(CFG_6581_CURVE, curve);
}

bool play_file(const std::vector<uint8_t> &file) {
  uint8_t payload[kMaxPayload];
  put_u32(payload, static_cast<uint32_t>(file.size()));
  send(CMD_TUNE_BEGIN, payload, 4);
  for (size_t at = 0; at < file.size(); at += kMaxTuneChunk) {
    const size_t n = std::min(file.size() - at, kMaxTuneChunk);
    put_u32(payload, static_cast<uint32_t>(at));
    memcpy(payload + 4, file.data() + at, n);
    send(CMD_TUNE_DATA, payload, 4 + n);
  }
  put_u32(payload, crc32(file.data(), file.size()));
  send(CMD_TUNE_END, payload, 4);
  send(CMD_PLAY, {0});
  return reply[0] == RES_OK;
}

enum Case { IDLE, DEMO, TRIAD, SWEEP, FILE_CASE };

// Sets the case up, renders `warm` seconds untimed, then times `seconds`.
double run_once(Case c, int chip, double warm, double seconds,
                const std::vector<uint8_t> *file) {
  boot(chip, 3);
  int16_t block[kBlock];
  int cutoff = 0;
  switch (c) {
    case IDLE:
      break;
    case DEMO:
      send(CMD_PLAY_DEMO);
      break;
    case TRIAD: {
      size_t i = 0;
      while (i < preset_count() && strcmp(preset(i).instrument.name, "Reed Organ") != 0) i++;
      send(CMD_MIDI, {0, 0xC0, static_cast<int>(i), 0});
      for (int key : {72, 76, 79}) send(CMD_MIDI, {0, 0x90, key, 127});
      break;
    }
    case SWEEP:
      send(CMD_RAW, {0, 0x01, 0x08, 0x05, 0x09, 0x06, 0xF0, 0x04, 0x21, 0x08, 0x0C,
                     0x0C, 0x09, 0x0D, 0xF0, 0x0B, 0x41, 0x0A, 0x08, 0x17, 0xF3,
                     0x18, 0x1F});
      break;
    case FILE_CASE:
      if (!play_file(*file)) return -1;
      break;
  }
  auto step = [&] {
    if (c == SWEEP) {
      cutoff = (cutoff + 5) & 2047;
      send(CMD_RAW, {0, 0x15, cutoff & 7, 0x16, cutoff >> 3});
    }
    engine::render(block, kBlock);
  };
  for (size_t n = 0; n < static_cast<size_t>(warm * kRate / kBlock); n++) step();
  const size_t blocks = static_cast<size_t>(seconds * kRate / kBlock);
  const auto start = std::chrono::steady_clock::now();
  for (size_t n = 0; n < blocks; n++) step();
  const auto end = std::chrono::steady_clock::now();
  return std::chrono::duration<double, std::nano>(end - start).count() /
         static_cast<double>(blocks * kBlock);
}

double median(Case c, int chip, int runs, double seconds,
              const std::vector<uint8_t> *file = nullptr) {
  std::vector<double> times;
  for (int r = 0; r < runs; r++) times.push_back(run_once(c, chip, 1.0, seconds, file));
  std::sort(times.begin(), times.end());
  return times[times.size() / 2];
}

}  // namespace

int main(int argc, char **argv) {
#ifdef _WIN32
  SetThreadAffinityMask(GetCurrentThread(), 1u << 2);
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
#endif
  int runs = 7;
  double seconds = 4.0;
  std::vector<const char *> files;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "-r") == 0 && i + 1 < argc) {
      runs = atoi(argv[++i]);
    } else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
      seconds = atof(argv[++i]);
    } else {
      files.push_back(argv[i]);
    }
  }
  if (runs < 1) runs = 1;
  printf("ns per sample, median of %d runs of %.1f s\n", runs, seconds);
  printf("idle 8580       %8.1f\n", median(IDLE, CHIP_8580, runs, seconds));
  printf("idle 6581       %8.1f\n", median(IDLE, CHIP_6581, runs, seconds));
  printf("demo 8580       %8.1f\n", median(DEMO, CHIP_8580, runs, seconds));
  printf("demo 6581       %8.1f\n", median(DEMO, CHIP_6581, runs, seconds));
  printf("organ triad 8580%8.1f\n", median(TRIAD, CHIP_8580, runs, seconds));
  printf("organ triad 6581%8.1f\n", median(TRIAD, CHIP_6581, runs, seconds));
  printf("sweep 6581      %8.1f\n", median(SWEEP, CHIP_6581, runs, seconds));
  double total = 0;
  for (const char *path : files) {
    FILE *f = fopen(path, "rb");
    if (f == nullptr) continue;
    std::vector<uint8_t> file(kMaxTuneSize + 1);
    file.resize(fread(file.data(), 1, file.size(), f));
    fclose(f);
    if (file.empty() || file.size() > kMaxTuneSize) continue;
    const double t = median(FILE_CASE, CHIP_FROM_TUNE, runs, seconds, &file);
    total += t;
    const char *name = strrchr(path, '/');
    printf("%-16s%8.1f\n", name != nullptr ? name + 1 : path, t);
  }
  if (!files.empty()) printf("files, sum      %8.1f\n", total);
  return 0;
}
