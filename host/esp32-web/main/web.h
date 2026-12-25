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

class Json;

namespace web {

bool start();
void keep_if_proven();  // housekeeping task: marks this firmware as good once it has shown that
void stats_json(Json &j);  // for the Stats tab, from the server task only
PageUse use();  // takes no lock, so that wifi.cpp can ask while it holds its own
bool restart_due();  // an update is installed and the page has had its answer

// For the length of one answer or frame from the task that makes it: every send of the server
// from that task keeps to a Pace with this `ahead`, see AnswerTime in timing.h. What was before
// comes back afterwards. Any task may have one, such as an errand of the main board
class AnswerLimit {
public:
    explicit AnswerLimit(int64_t ahead);
    ~AnswerLimit();
    AnswerLimit(const AnswerLimit &) = delete;
    AnswerLimit &operator=(const AnswerLimit &) = delete;

private:
    AnswerTime *time_;
    AnswerTime before_;
};

}  // namespace web
