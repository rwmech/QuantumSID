/*
 * web_band.inc
 * Description: the part of main/web.cpp that only the main board has: what its page is told and asks
 * Status: complete for live playing, not yet run on hardware
 * Required: included by main/web.cpp, stage.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

std::string state_json()
{
    Json j;
    j.obj().str("type", "state");
    stage::state_json(j);
    j.obj("settings").num("light", settings::get(Set::Light)).end_obj();
    usb_json(j);
    wifi::to_json(j, "wifi", false);
    j.obj("system").str("version", esp_app_get_description()->version);
    j.num("uptime", esp_timer_get_time() / 1000000).end_obj();
    j.end_obj();
    return j.take();
}

esp_err_t get_midi(httpd_req_t *req)
{
    Json j;
    stage::knobs_json(j);
    return send_json(req, j.text());
}

esp_err_t get_fields(httpd_req_t *req)
{
    Json j;
    stage::targets_json(j);
    return send_json(req, j.text());
}

esp_err_t get_unit(httpd_req_t *req)
{
    Json j;
    return stage::unit_json(j, static_cast<int>(query_number(req, "place", 0) & 0xff))
               ? send_json(req, j.text())
               : refuse(req, "404 Not Found", "That instrument has not told its settings");
}

const char *change_band(const cJSON *body) { return stage::change_band(body); }
const char *change_clock(const cJSON *body) { return stage::change_clock(body); }
const char *change_midi(const cJSON *body) { return stage::change_knobs(body, page_of(body)); }

const char *change_settings(const cJSON *body)
{
    int light;
    return number(body, "light", 0, 100, light) && settings::set(Set::Light, light)
               ? nullptr
               : "That setting does not take this value";
}
