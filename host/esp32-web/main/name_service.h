/*
 * name_service.h
 * Description: answers mDNS questions for quantumsid.local and nothing else
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4 (lwip), wifi.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

namespace name_service {
void start();
}
