/*
 * patches_empty.c
 * Description: AMY's patches.c with an empty table in place of its Juno-106 and DX7 factory
 *              patches. Why: README.md, "Licences"
 * Status: complete
 * Required: third_party/amy/src on the include path
 *
 * Done this way because AMY stays unmodified, and because PlatformIO drops an -include that a
 * CMakeLists.txt gives to a single file.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <stddef.h>
#include <stdint.h>

#define __PATCHESH              // the include guard of AMY's patches.h
#define _PATCHES_NUM_BUILTIN 1  // number 0, which is not there
static const char *const patch_commands[1] = {NULL};
static const uint16_t patch_oscs[1] = {0};

#include "patches.c"
