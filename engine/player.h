/*
 * File: player.h
 * Description: Plays a tune on the emulated C64, one audio sample at a time.
 * Status: complete
 * Required libraries: third_party/resid16 through sid_chip.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_PLAYER_H
#define QSID_PLAYER_H

#include <stdint.h>

#include "c64.h"
#include "psid.h"
#include "sid_chip.h"

namespace qsid {

class Player {
 public:
  // Prepares song 1 to tune.songs and returns at once. The C64 memory is then
  // filled a slice per sample. The caller has reset the SID and set its model,
  // and keeps the file in place while run() is called.
  // Without a chip the tune runs into `silent` instead, and makes no sound.
  void start(const Tune &tune, unsigned song, SidChip *sid,
             SilentSid *silent = nullptr);

  // SID clock of the tune in Hz.
  uint32_t clock() const { return ntsc_ ? kNtscClock : kPalClock; }

  // Advances everything by `cycles`, about 22. False if the tune has crashed.
  bool run(int cycles);

  // True once the tune's init routine has returned. Some never do, because
  // their whole player runs inside it.
  bool init_done() const { return phase_ == PLAYING; }
  const C64 &c64() const { return c64_; }
  uint32_t play_calls() const { return play_calls_; }  // since start()

 private:
  enum Phase : uint8_t { LOADING, INIT, PLAYING };

  void load_slice();
  void begin_init();
  void on_idle();

  // All zero until start(). One other value here, or in C64, would put the whole
  // object with its 64 KB into flash as well.
  Tune tune_ = {};
  unsigned song_ = 0;
  bool ntsc_ = false;
  Phase phase_ = LOADING;
  uint32_t load_at_ = 0;
  uint32_t quiet_cycles_ = 0;
  uint32_t last_writes_ = 0;
  uint32_t play_calls_ = 0;
  SidChip *sid_ = nullptr;
  SilentSid *silent_ = nullptr;
  C64 c64_;
};

}  // namespace qsid

#endif  // QSID_PLAYER_H
