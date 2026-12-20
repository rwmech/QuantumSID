/*
 * File: tune_length_tool.cpp
 * Description: Prints the length of every song in .sid files, found with
 *   tune_length.h. One line for each song with tabs between: file, song, how it
 *   ends, length, loop and emulated time in ms, PC time in ms.
 * Status: complete
 * Required libraries: third_party/resid16, see tests/README.md for the include
 *   paths
 * Usage: tune_length_tool [-s seconds] [-n song] [-d] file.sid ...
 *   -d prints what was heard, moment by moment
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <chrono>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

#include "tune_length.h"

int main(int argc, char **argv) {
  unsigned seconds = 900;
  unsigned only = 0;
  bool dump = false;
  static qsid::TuneLengthScan scan;
  std::vector<uint8_t> area;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
      seconds = static_cast<unsigned>(atoi(argv[++i]));
      continue;
    }
    if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
      only = static_cast<unsigned>(atoi(argv[++i]));
      continue;
    }
    if (strcmp(argv[i], "-d") == 0) {
      dump = true;
      continue;
    }
    std::vector<uint8_t> file(0x10000 + 0x100);
    FILE *in = fopen(argv[i], "rb");
    if (in == nullptr) {
      fprintf(stderr, "cannot open %s\n", argv[i]);
      return 1;
    }
    file.resize(fread(file.data(), 1, file.size(), in));
    fclose(in);
    qsid::Tune tune = {};
    const unsigned songs =
        qsid::parse_tune(file.data(), file.size(), tune) ? tune.songs : 1;
    area.resize(qsid::TuneLengthScan::area_size(seconds));
    for (unsigned song = only ? only : 1; song <= (only ? only : songs); song++) {
      const auto from = std::chrono::steady_clock::now();
      if (!scan.begin(area.data(), area.size(), seconds, file.data(), file.size(),
                      song)) {
        return 1;
      }
      while (!scan.advance(20000)) {
      }
      const std::chrono::duration<double, std::milli> took =
          std::chrono::steady_clock::now() - from;
      const qsid::TuneLength &r = scan.result();
      printf("%s\t%u\t%s\t%u\t%u\t%u\t%.1f\n", argv[i], song,
             r.rough ? "loops about" : qsid::tune_end_text(r.end), r.length_ms,
             r.loop_ms, r.emulated_ms, took.count());
      if (!dump) continue;
      for (uint32_t n = 0; n < scan.moments(); n++) {
        const auto &m = scan.moment(n);
        printf("%6u %9.3f %08x  %3d %02x  %3d %02x  %3d %02x  %02x %3d\n", n,
               m.time / 985248.0, m.exact, m.note[0], m.wave[0], m.note[1],
               m.wave[1], m.note[2], m.wave[2], m.volume, m.samples);
      }
    }
  }
  return 0;
}
