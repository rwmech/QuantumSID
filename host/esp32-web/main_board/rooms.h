/*
 * rooms.h
 * Description: what stage.cpp keeps in the external memory and no other file has a type for. Here,
 *              so that tests/rooms_test.cpp counts the very same types
 * Status: complete
 * Required: conductor.h, knobs.h. No ESP-IDF, so that the PC can count them
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "conductor.h"
#include "knobs.h"

namespace stage {

// For the web server's task. Text is made from copies, so that no key waits for it
struct Copies {
    Conductor::View view;
    knobs::Knobs knobs;
    Conductor::Row row[Conductor::kMostRows];
};

struct Stored {  // the knobs of one keyboard, also as they are kept in the flash
    uint32_t magic;
    uint32_t id;
    char name[band::kKeyboardNameSize];
    uint32_t count;
    knobs::Knob knob[knobs::kMaxKnobs];
};

}  // namespace stage
