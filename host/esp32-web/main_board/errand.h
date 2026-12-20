/*
 * errand.h
 * Description: fetches something from the web server of a unit and passes it on to the page
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4 (http_parser, lwip, esp_http_server)
 *
 * The web server is one task and would stand still meanwhile, with everything the page shows. So
 * two tasks of its own do it, never both for the same unit, with less right to run than the rest.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "esp_http_server.h"

namespace errand {

// From a request handler, which returns ESP_OK then: the answer comes later. ip: in network byte
// order, the caller has made sure that it is one of ours. path: has to stay, so a literal.
// False if there is no room for one more
bool start(httpd_req_t *req, uint32_t ip, const char *path);

}  // namespace errand
