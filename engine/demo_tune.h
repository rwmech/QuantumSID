/*
 * File: demo_tune.h
 * Description: The demo tune that PLAY_DEMO plays, a complete PSID file.
 * Status: complete
 * Required libraries: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef QSID_DEMO_TUNE_H
#define QSID_DEMO_TUNE_H

#include <stddef.h>
#include <stdint.h>

namespace qsid {

extern const uint8_t kDemoTune[];
extern const size_t kDemoTuneSize;

}  // namespace qsid

#endif  // QSID_DEMO_TUNE_H
