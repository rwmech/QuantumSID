/*
 * synth_web.cpp
 * Description: the small web page of the synth: what it is, which sound it plays, where it
 *              belongs, and a new firmware from a file
 * Status: complete, not yet run on hardware
 * Required: web.h, wifi.h, unit.h and text.h of host/esp32-web, synth.h, ESP-IDF 5.4
 *
 * The same as bridge_web.cpp of the MIDI bridge, with the sound in place of the gear: the answer
 * of web::use() for wifi.cpp and unit.cpp, and updates that roll back by themselves when the new
 * firmware does not come up. On an original ESP32 without USB this is the only way to a new
 * firmware without a cable.
 *
 * As on the SID, anybody on the network may install firmware. See README.md.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "web.h"

#include <string.h>

#include <algorithm>
#include <atomic>
#include <memory>

#include "board.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#include "synth.h"
#include "text.h"
#include "unit.h"
#include "util.h"
#include "wifi.h"

namespace web {
namespace {

const char *TAG = "web";

httpd_handle_t g_server = nullptr;
std::atomic<bool> g_answering{false};
std::atomic<int64_t> g_last_request{0};
std::atomic<int64_t> g_restart_at{0};
Lock g_proof_lock;  // the mark goes to whatever starts next, so that must not change meanwhile
Proof g_proof;

// One page, no files to keep. It asks for the state every 2 s while it is open
const char kPage[] = R"(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Synth</title>
<style>
body{background:#1b1917;color:#e8e2d8;font:16px/1.5 system-ui,sans-serif;max-width:40em;margin:2em auto;padding:0 1em}
h1{color:#ff9a3c;font-size:1.4em}td{padding:.2em 1em .2em 0;vertical-align:top}td:first-child{color:#a89f92}
button,input{font:inherit}button{background:#ff9a3c;color:#1b1917;border:0;padding:.4em 1em;border-radius:4px}
#said{min-height:1.5em}
</style></head><body>
<h1>Synth</h1>
<table>
<tr><td>Sound</td><td id="sound">...</td></tr>
<tr><td>Voices</td><td id="voices">...</td></tr>
<tr><td>Volume</td><td id="volume">...</td></tr>
<tr><td>Band</td><td id="band">...</td></tr>
<tr><td>Firmware</td><td id="fw">...</td></tr>
</table>
<h2>New firmware</h2>
<p>A .bin file built for this synth and its chip. The synth restarts with it, and goes back to the one it has now if the new one does not come up.</p>
<p><input type="file" id="file" accept=".bin"> <button id="go">Install</button></p>
<p id="said"></p>
<script>
const $=id=>document.getElementById(id);
const say=t=>{$('said').textContent=t};
const kinds={looking:'looking for its main board',waiting:'waiting to be let in',in:'in the band',off:'on its own'};
async function look(){
 try{
  const s=await (await fetch('/api/state')).json();
  $('sound').textContent=s.sound||'none';
  $('voices').textContent=s.voices+' of at most '+s.most;
  $('volume').textContent=s.muted?'muted':s.volume+' %';
  const b=s.band||{};
  $('band').textContent=(kinds[b.state]||b.state||'')+(b.network&&b.state!=='off'?', '+(b.name||b.network):'');
  $('fw').textContent=s.version+', '+s.chip;
 }catch(e){}
}
$('go').onclick=async()=>{
 const f=$('file').files[0];
 if(!f){say('Choose a file first');return}
 say('Installing...');
 try{
  const r=await fetch('/api/update',{method:'POST',headers:{'X-QuantumSID':'1'},body:f});
  const j=await r.json().catch(()=>({}));
  say(r.ok?'Installed. The synth restarts now.':(j.error||'That did not work'));
 }catch(e){say('The synth did not answer')}
};
look();setInterval(look,2000);
</script></body></html>
)";

esp_err_t send_json(httpd_req_t *req, const std::string &body)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, body.data(), body.size());
}

esp_err_t bad_request(httpd_req_t *req, const char *problem)
{
    Json j;
    j.obj().str("error", problem).end_obj();
    httpd_resp_set_status(req, "400 Bad Request");
    return send_json(req, j.text());
}

// The whole length, or false if the other end went away or took too long
bool read_body(httpd_req_t *req, uint8_t *to, size_t len)
{
    size_t got = 0;
    int timeouts = 0;
    while (got < len) {
        const int n = httpd_req_recv(req, reinterpret_cast<char *>(to + got), len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 3) {
            continue;
        }
        if (n <= 0) {
            return false;
        }
        got += n;
    }
    return true;
}

esp_err_t get_page(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, kPage, sizeof kPage - 1);
}

esp_err_t get_state(httpd_req_t *req)
{
    const synth::State s = synth::state();
    const char *const sound = synth::name(s.sound);
    Json j;
    j.obj().str("version", esp_app_get_description()->version).str("chip", CONFIG_IDF_TARGET);
    j.str("sound", sound ? sound : "").num("voices", s.voices).num("most", s.max_voices);
    j.num("volume", s.volume).flag("muted", s.muted);
    unit::to_json(j, "band");
    j.end_obj();
    return send_json(req, j.text());
}

const char *check_image(const uint8_t *data, size_t len)
{
    constexpr size_t kDesc = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
    const char *const wrong = "This is not firmware for this synth";
    esp_image_header_t head;
    esp_app_desc_t desc;
    if (len < kDesc + sizeof desc) {
        return wrong;
    }
    memcpy(&head, data, sizeof head);
    memcpy(&desc, data + kDesc, sizeof desc);
    // The chip as well: an image for the S3 does not start on an original ESP32, nor the other way
    if (head.magic != ESP_IMAGE_HEADER_MAGIC || head.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID ||
        desc.magic_word != ESP_APP_DESC_MAGIC_WORD) {
        return wrong;
    }
    // The name of the project in CMakeLists.txt
    if (strncmp(desc.project_name, esp_app_get_description()->project_name, sizeof desc.project_name) != 0) {
        return wrong;
    }
    return nullptr;
}

esp_err_t post_update(httpd_req_t *req)
{
    constexpr size_t kBlock = 4096;
    // A form on another web site can send a POST here but cannot add a header to it
    if (httpd_req_get_hdr_value_len(req, "X-QuantumSID") == 0) {
        return bad_request(req, "This request did not come from the page");
    }
    const esp_partition_t *slot = esp_ota_get_next_update_partition(nullptr);
    if (!slot) {
        return bad_request(req, "This board has no room for an update");
    }
    if (req->content_len < kBlock || req->content_len > slot->size) {
        return bad_request(req, "This is not firmware for this synth");
    }
    const std::unique_ptr<uint8_t[]> block(new (std::nothrow) uint8_t[kBlock]);
    if (!block) {
        return bad_request(req, "The synth has no memory for that now");
    }
    if (!read_body(req, block.get(), kBlock)) {
        return ESP_FAIL;
    }
    if (const char *problem = check_image(block.get(), kBlock)) {
        return bad_request(req, problem);
    }
    esp_ota_handle_t ota = 0;
    esp_err_t err = esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &ota);
    if (err == ESP_ERR_OTA_ROLLBACK_INVALID_STATE) {
        return bad_request(req, "The last update is still being checked. Try again in a minute");
    }
    const bool begun = err == ESP_OK;
    size_t done = 0;
    size_t n = kBlock;
    while (err == ESP_OK && n > 0) {
        err = esp_ota_write(ota, block.get(), n);
        done += n;
        n = std::min(kBlock, req->content_len - done);
        if (err == ESP_OK && n > 0 && !read_body(req, block.get(), n)) {
            esp_ota_abort(ota);
            return ESP_FAIL;
        }
    }
    if (err == ESP_OK) {
        err = esp_ota_end(ota);  // checks the hash of the whole image
    } else if (begun) {
        esp_ota_abort(ota);
    }
    if (err == ESP_OK) {
        Guard g(g_proof_lock);
        err = esp_ota_set_boot_partition(slot);
        if (err == ESP_OK) {
            g_proof.replaced();
        }
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "update: %s", esp_err_to_name(err));
        return bad_request(req, err == ESP_ERR_OTA_VALIDATE_FAILED
                                    ? "The file is damaged. The synth keeps its present firmware"
                                    : "The update could not be written. The synth keeps its present firmware");
    }
    ESP_LOGI(TAG, "update of %u bytes installed", unsigned(done));
    send_json(req, "{}");
    g_restart_at = esp_timer_get_time() + 1000000;
    return ESP_OK;
}

struct Route {
    const char *path;
    httpd_method_t method;
    esp_err_t (*answer)(httpd_req_t *);
};

// The page for every other address too, so that a phone that tests the hotspot is shown it
const Route kRoutes[] = {
    {"/api/state", HTTP_GET, get_state},
    {"/api/update", HTTP_POST, post_update},
    {"/*", HTTP_GET, get_page},
};

esp_err_t on_request(httpd_req_t *req)
{
    const Route &route = *static_cast<const Route *>(req->user_ctx);
    g_answering = true;
    const esp_err_t err = route.answer(req);
    g_last_request = esp_timer_get_time();
    g_answering = false;
    return err;
}

}  // namespace

bool start()
{
    constexpr int kRouteCount = sizeof kRoutes / sizeof kRoutes[0];
    httpd_config_t conf = HTTPD_DEFAULT_CONFIG();
    conf.task_priority = kPrioWeb;
    conf.core_id = kCoreRest;
    conf.stack_size = 6144;
    conf.max_open_sockets = 6;
    conf.max_uri_handlers = kRouteCount;
    conf.lru_purge_enable = true;
    conf.recv_wait_timeout = 5;
    conf.send_wait_timeout = 3;
    conf.uri_match_fn = httpd_uri_match_wildcard;
    esp_err_t err = httpd_start(&g_server, &conf);
    for (const Route &r : kRoutes) {
        httpd_uri_t uri = {};
        uri.uri = r.path;
        uri.method = r.method;
        uri.handler = on_request;
        uri.user_ctx = const_cast<Route *>(&r);
        if (err == ESP_OK) {
            err = httpd_register_uri_handler(g_server, &uri);
        }
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the web server did not start: %s", esp_err_to_name(err));
    }
    return err == ESP_OK;
}

void keep_if_proven()
{
    Guard g(g_proof_lock);
    if (g_proof.given(esp_timer_get_time(), wifi::reachable())) {
        esp_ota_mark_app_valid_cancel_rollback();
    }
}

// No page keeps a connection open here
PageUse use() { return {0, g_answering, g_last_request}; }

bool restart_due()
{
    const int64_t at = g_restart_at;
    return at && esp_timer_get_time() >= at;
}

}  // namespace web
