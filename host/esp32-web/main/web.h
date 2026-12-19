/*
 * web.h
 * Description: web server: the page, its requests, the live connection and firmware updates
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4 (esp_http_server, app_update, json)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include "timing.h"

namespace web {

bool start();
void keep_if_proven();  // housekeeping task: marks this firmware as good once it has shown that
PageUse use();  // takes no lock, so that wifi.cpp can ask while it holds its own
bool restart_due();  // an update is installed and the page has had its answer

}  // namespace web
