/*
 * sid_unit.h
 * Description: the SID board as an instrument of the band, for unit::network()
 * Status: complete for live playing, without loops
 * Required: instrument.h
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "instrument.h"

namespace sid_unit {

unit::Instrument &instrument();
unit::Keeper &keeper();

}  // namespace sid_unit
