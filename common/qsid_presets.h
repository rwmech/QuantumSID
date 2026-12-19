/*
 * File: qsid_presets.h
 * Description: The factory sounds, ready to copy into an instrument slot.
 * Status: complete, levels evened out by measurement, still to be tuned by ear
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_PRESETS_H
#define QSID_PRESETS_H

#include <stddef.h>

#include "qsid_instrument.h"

namespace qsid {

struct Preset {
  const char *category;  // user-facing, presets of one are next to each other
  Instrument instrument;
};

// The module starts with preset N in instrument slot N.
size_t preset_count();

// Out of range gives the first preset.
const Preset &preset(size_t index);

}  // namespace qsid

#endif  // QSID_PRESETS_H
