/*
 * File: tune_length.h
 * Description: Finds out how long a tune is by running it fast without sound
 *   and watching what it writes to the SID.
 * Status: prototype
 * Required libraries: third_party/resid16 through sid_chip.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_TUNE_LENGTH_H
#define QSID_TUNE_LENGTH_H

#include <stddef.h>
#include <stdint.h>

#include "player.h"
#include "silent_sid.h"

namespace qsid {

enum TuneEnd : uint8_t {
  TUNE_LOOPS,      // the length is up to where it starts to repeat
  TUNE_STOPS,      // the length is up to the last sound
  TUNE_NOT_FOUND,  // neither happened in the time allowed, or it made no sound
  TUNE_FAILED,     // the file was refused, or the tune crashed
};
const char *tune_end_text(TuneEnd end);

struct TuneLength {
  TuneEnd end;
  bool rough;            // loops, but only the notes repeat, not every register
  uint32_t length_ms;    // 0 if it was not found
  uint32_t loop_ms;      // length of the part that repeats, 0 if none does
  uint32_t emulated_ms;  // how much of the tune was run
};

// Use: begin(), then advance() until it returns true, then result(). The caller
// keeps the file and the work area in place until then. No heap.
class TuneLengthScan {
 public:
  // The work area for tunes of which `seconds` are run.
  static size_t area_size(unsigned seconds);

  // False if the area is too small. A file that is refused is a result, not an
  // error: advance() is then done at once. Song 1 to the number of songs.
  bool begin(void *area, size_t area_bytes, unsigned seconds, const uint8_t *file,
             size_t file_size, unsigned song);

  // Does a slice of about `cycles` C64 cycles of work. True once it is done.
  bool advance(uint32_t cycles);

  const TuneLength &result() const { return result_; }

  // What was heard in one call of the play routine, or in one frame.
  struct Moment {
    uint32_t time;    // in C64 cycles
    uint32_t exact;   // a hash of all registers that can be heard
    uint8_t note[3];  // pitch in 24 steps an octave, 0 if the voice is silent
    uint8_t wave[3];  // waveform, with bit 0 if a note started
    uint8_t volume;
    uint8_t samples;  // how loud volume samples are, 0 if there are none
  };
  // For tools.
  uint32_t moments() const { return count_; }
  const Moment &moment(uint32_t i) const { return log_[i]; }

 private:
  enum Phase : uint8_t { RUNNING, SEARCHING, DIVIDING, DONE };

  uint32_t ticks(uint32_t ms) const;
  uint32_t to_ms(uint32_t cycles) const;
  bool heard(const Moment &m) const;
  void start();
  void run_slice();
  void note_chunks();
  bool only_samples() const;
  bool moment_over();
  void note_moment();
  void check_state();
  void stop(uint32_t last);
  void finish(TuneEnd end, uint32_t length, uint32_t loop);
  void found(uint32_t from, uint32_t period);
  bool alike(const Moment &a, const Moment &b) const;
  bool alike_about(uint32_t i, uint32_t j) const;
  uint32_t search(uint32_t period);
  uint32_t search_notes(uint32_t period);
  uint32_t divide(uint32_t parts);
  uint32_t first_alike(uint32_t from, uint32_t period) const;

  Player *player_ = nullptr;
  uint8_t *snapshot_ = nullptr;  // the C64's memory at moment snapshot_at_
  Moment *log_ = nullptr;
  uint32_t capacity_ = 0;
  uint32_t count_ = 0;

  Tune tune_ = {};
  SilentSid sid_;
  TuneLength result_ = {};
  Phase phase_ = DONE;
  bool by_calls_ = false;
  bool by_chunks_ = false;
  unsigned song_ = 0;
  uint32_t slice_ = 0;
  uint32_t frame_ = 0;
  uint32_t now_ = 0;
  uint32_t limit_ = 0;
  uint32_t moment_start_ = 0;
  uint32_t last_calls_ = 0;
  uint32_t calls_each_ = 1;
  uint32_t first_call_ = 0;
  uint32_t last_heard_ = 0;  // a moment, plus 1
  uint32_t next_search_ = 0;  // in cycles
  uint32_t period_ = 0;
  uint32_t from_ = 0;
  uint32_t period_found_ = 0;  // by search_notes()
  uint32_t least_uneven_ = 0;
  uint32_t parts_ = 0;
  uint32_t search_left_ = 0;
  uint32_t snapshot_at_ = 0;
  uint32_t snapshot_next_ = 0;
  uint32_t state_period_ = 0;
  uint32_t differs_at_ = 0;
  bool snapshot_taken_ = false;
  bool samples_tested_ = false;
};

}  // namespace qsid

#endif  // QSID_TUNE_LENGTH_H
