/*
 * app.h
 * Description: the two signals the modules of this firmware send each other
 * Status: complete
 * Required: none
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

namespace app {

// Something the page shows has changed. Cheap, safe from any task.
void changed();
uint32_t change_count();

// The sound task has settings, instruments or parts to send to the module.
void wake_sound();

}  // namespace app
