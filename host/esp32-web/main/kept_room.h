/*
 * kept_room.h
 * Description: a buffer in the external memory that is kept once there is room for it
 * Status: complete, tested on a PC by tests/board_test.cpp
 * Required: heap_caps_malloc() of ESP-IDF
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_heap_caps.h"

// A buffer in the external memory that is asked for once and then kept. Where that fails the next
// call tries again, so that a moment without memory does no lasting harm.
class KeptRoom {
public:
    uint8_t *get(size_t size)  // the same size each time, null if there is no memory
    {
        if (!room_) {
            room_ = static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM));
        }
        return room_;
    }

private:
    uint8_t *room_ = nullptr;
};
