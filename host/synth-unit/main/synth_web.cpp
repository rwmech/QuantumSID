/*
 * synth_web.cpp
 * Description: the small web page of the synth: what it is, which sound it plays, where it
 *              belongs, and a new firmware from a file
 * Status: complete, not yet run on hardware
 * Required: web.h, wifi.h, unit.h and text.h of host/esp32-web, synth.h, upload.h, guide_files.h (made by docs/manuals/tools/manual.py), ESP-IDF 5.4
 *
 * The same as bridge_web.cpp of the MIDI bridge, with the sound in place of the gear: the answer
 * of web::use() for wifi.cpp and unit.cpp, and updates that roll back by themselves when the new
 * firmware does not come up. On an original ESP32 without USB this is the only way to a new
 * firmware without a cable.
 *
 * As on the SID, anybody on the network may install firmware. See README.md.
 *
 * The server has one task, so nothing may hold it for long. An update has a time limit from its
 * length (upload.h). An answer that leaves some of the body unread closes the connection and
 * returns ESP_FAIL: with ESP_OK, httpd_req_delete() would read the rest without any time limit
 * (httpd_parse.c of ESP-IDF 5.4.0, line 806). A head that comes one byte at a time still holds the
 * task, see README.md.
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
#include "generated/build_id.h"
#include "esp_app_format.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "guide_files.h"
#include "health.h"
#include "sdkconfig.h"
#include "synth.h"
#include "text.h"
#include "unit.h"
#include "upload.h"
#include "util.h"
#include "wifi.h"

namespace web {
namespace {

const char *TAG = "web";

httpd_handle_t g_server = nullptr;
std::atomic<bool> g_answering{false};
std::atomic<int64_t> g_last_request{0};
Lock g_upload_lock;  // for a copy only. The server task reads, the housekeeping asks for the restart
Upload g_upload;     // under g_upload_lock, except read(), which only the server task calls
Lock g_proof_lock;  // the mark goes to whatever starts next, so that must not change meanwhile
Proof g_proof;

// One page, no files to keep but the guide in guide_files.h. It asks for the state every 2 s while it is open
const char kPage[] = R"(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Synth</title>
<meta name="description" content="The page of the synth: how it is, and new firmware for it.">
<link rel="icon" href="data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 -9 34 34'%3E%3Crect x='0' y='-9' width='34' height='34' fill='%231b1816'/%3E%3Cg fill='none' stroke='%23d23f8a' stroke-width='2'%3E%3Cpath d='M1 8q4-10 8 0t8 0 8 0 8 0'/%3E%3C/g%3E%3C/svg%3E">
<style>
:root{--top:#1b1917;--text:#e8e2d8;--quiet:#a89f92;--accent:#ff9a3c;--accent-ink:#ff9a3c;--on-accent:#1b1917}
[data-skin=light]{--top:#fbfaf8;--text:#221c17;--quiet:#5d5349;--accent:#e06200;--accent-ink:#a84600;--on-accent:#1d0c00}
[data-skin=dark]{--top:#121214;--text:#dcdce2;--quiet:#9a9aa6;--accent:#4f8fff;--accent-ink:#4f8fff;--on-accent:#000b1f}
[data-skin=amber]{--top:#130b01;--text:#ffb84a;--quiet:#d08f2a;--accent:#ffb000;--accent-ink:#ffb000;--on-accent:#1a0f00}
[data-skin=synthwave]{--top:#190a38;--text:#f3e8ff;--quiet:#b8a2e6;--accent:#ff2fa8;--accent-ink:#ff2fa8;--on-accent:#1a0010}
[data-skin=contrast]{--top:#000;--text:#ffffff;--quiet:#e6e6e6;--accent:#ffe24a;--accent-ink:#ffe24a;--on-accent:#000}
[data-skin=c64]{--top:#3a2d94;--text:#dcd6ff;--quiet:#bcb5f7;--accent:#eef172;--accent-ink:#eef172;--on-accent:#221860}
[data-skin=dune]{--top:#dcc59a;--text:#2c2012;--quiet:#634c2e;--accent:#9c4a0e;--accent-ink:#8a3510;--on-accent:#fff8ec}
[data-skin=engage]{--top:#000;--text:#f6d6a8;--quiet:#b4acd8;--accent:#f7a35c;--accent-ink:#f7a35c;--on-accent:#000}
[data-skin=tendo]{--top:#c9c9c4;--text:#1d1d20;--quiet:#54545a;--accent:#d6202e;--accent-ink:#a8102a;--on-accent:#ffffff}
[data-skin=bleton]{--top:#1d1d1d;--text:#e8e8e8;--quiet:#b0b0b0;--accent:#ffb32e;--accent-ink:#ffb32e;--on-accent:#1a1200}
[data-skin=fruitfun]{--top:#283035;--text:#e0e7eb;--quiet:#a2b2bc;--accent:#ff8f1f;--accent-ink:#ff8f1f;--on-accent:#1a0d00}
[data-skin=quantum]{--top:#030a14;--text:#cfefff;--quiet:#86b8d6;--accent:#29b6ff;--accent-ink:#29b6ff;--on-accent:#00121f}
[data-skin=protan]{--top:#15181d;--text:#dfe3ea;--quiet:#9aa3b2;--accent:#4da3ff;--accent-ink:#4da3ff;--on-accent:#00142b}
[data-skin=deutan]{--top:#1c1914;--text:#e2dccf;--quiet:#a8a08f;--accent:#ffb000;--accent-ink:#ffb000;--on-accent:#1c1200}
[data-skin=tritan]{--top:#141918;--text:#dbe5e3;--quiet:#96a8a5;--accent:#14d2c0;--accent-ink:#14d2c0;--on-accent:#001d1a}
[data-skin=nocolor]{--top:#1b1b1a;--text:#c4c4c0;--quiet:#a3a39f;--accent:#cfcfcb;--accent-ink:#cfcfcb;--on-accent:#0f0f0e}
body{background:var(--top);color:var(--text);font:16px/1.5 system-ui,sans-serif;max-width:40em;margin:2em auto;padding:0 1em}
h1{color:var(--accent-ink);font-size:1.4em}h1 .icon{display:block;width:47px;height:22px;margin-bottom:.3em;fill:none;stroke:currentColor;stroke-width:2}h1 small{display:block;font-size:.5em;font-weight:400;color:var(--quiet)}td,th{padding:.2em 1em .2em 0;vertical-align:top}th{font-weight:400;text-align:left;color:var(--quiet)}
button,input{font:inherit}button{background:var(--accent);color:var(--on-accent);border:0;padding:.4em 1em;border-radius:4px}
#said{min-height:1.5em}
#skins button{background:none;color:var(--text);border:1px solid var(--quiet);margin:0 .4em .4em 0;min-height:44px}
#skins button[aria-pressed=true]{background:var(--accent);color:var(--on-accent);border-color:var(--accent)}
summary{cursor:pointer;min-height:44px;color:var(--quiet)}
</style>
<link rel="stylesheet" href="/guide.css">
<script>try{document.documentElement.dataset.skin=localStorage.getItem('qsid-skin')||'default'}catch(e){}</script>
</head><body>
<h1 data-guide-key><svg class="icon" viewBox="0 0 34 16" aria-hidden="true"><path d="M1 8q4-10 8 0t8 0 8 0 8 0"/></svg>Synth<small id="tag"></small></h1>
<table data-guide="state" aria-label="State">
<tr><th scope="row">Sound</th><td id="sound">...</td></tr>
<tr><th scope="row">Voices</th><td id="voices">...</td></tr>
<tr><th scope="row">Volume</th><td id="volume">...</td></tr>
<tr><th scope="row">Band</th><td id="band">...</td></tr>
<tr><th scope="row">Firmware</th><td id="fw">...</td></tr>
</table>
<div data-guide="update">
<h2>New firmware</h2>
<p>A .bin file built for this synth and its chip. The synth restarts with it, and goes back to the one it has now if the new one does not come up.</p>
<p><input type="file" id="file" accept=".bin"> <button id="go">Install</button></p>
<p id="said" role="status"></p>
</div>
<details><summary>Skin</summary><p id="skins" role="group" aria-label="Skins"></p><p>This browser keeps its pick. A band can choose one for every instrument on its main board.</p></details>
<script>
const $=id=>document.getElementById(id);
const say=t=>{$('said').textContent=t};
const kinds={looking:'looking for its main board',waiting:'waiting to be let in',in:'in the band',off:'on its own'};
async function look(){
 try{
  const s=await (await fetch('/api/state')).json();
  $('sound').textContent=s.sound||'none';
  $('voices').textContent=s.voices+' of at most '+s.most+(s.short?', memory is short':'');
  $('volume').textContent=s.muted?'muted':s.volume+' %';
  if((s.skin||0)!==band){band=s.skin||0;skin()}
  const b=s.band||{};
  $('band').textContent=(kinds[b.state]||b.state||'')+(b.network&&b.state!=='off'?', '+(b.name||b.network):'');
  const fw=s.version+(s.build?' '+s.build:'');
  $('tag').textContent=fw;$('fw').textContent=fw+', '+s.chip;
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
const SKINS=[['default','Default'],['light','Light'],['dark','Dark'],['amber','Amber CRT'],['synthwave','Synthwave'],['contrast','High contrast'],['c64','C64 blue'],['dune','Dune'],['engage','Engage'],['tendo','Tendo'],['bleton','Bleton'],['fruitfun','Fruit Fun'],['quantum','Quantum'],['protan','Red-green, red weak'],['deutan','Red-green, green weak'],['tritan','Blue-yellow, blue weak'],['nocolor','No colour at all']];
let own='default',band=0;try{own=localStorage.getItem('qsid-skin')||'default'}catch(e){}
function skin(){const id=band&&SKINS[band-1]?SKINS[band-1][0]:own;document.documentElement.dataset.skin=id;
 for(const b of $('skins').children){b.setAttribute('aria-pressed',b.dataset.id===id);b.disabled=!!(band&&SKINS[band-1])}}
for(const [id,name] of SKINS){const b=document.createElement('button');b.dataset.id=id;b.textContent=name;
 b.onclick=()=>{own=id;try{localStorage.setItem('qsid-skin',id)}catch(e){}skin()};$('skins').append(b)}
skin();
look();setInterval(look,2000);
</script>
<script src="/tours.js"></script><script src="/guide.js"></script></body></html>
)";

esp_err_t send_json(httpd_req_t *req, const std::string &body)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, body.data(), body.size());
}

// The body may be unread, so the connection is closed after the answer, see the top
esp_err_t refuse(httpd_req_t *req, const char *problem)
{
    Json j;
    j.obj().str("error", problem).end_obj();
    httpd_resp_set_status(req, "400 Bad Request");
    httpd_resp_set_hdr(req, "Connection", "close");
    send_json(req, j.text());
    return ESP_FAIL;
}

// For an address or a method that is not there, which ESP-IDF answers before it reads the body
esp_err_t on_error(httpd_req_t *req, httpd_err_code_t error)
{
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_send_err(req, error, nullptr);
    return ESP_FAIL;
}

static_assert(Upload::kTimeout == HTTPD_SOCK_ERR_TIMEOUT, "upload.h has another number for a read that waited too long");

// The whole length, or false if the other end went away or took longer than g_upload allows
bool read_body(httpd_req_t *req, uint8_t *to, size_t len)
{
    return g_upload.read([req](uint8_t *p, size_t n) { return httpd_req_recv(req, reinterpret_cast<char *>(p), n); },
                         [] { return esp_timer_get_time(); }, to, len);
}

esp_err_t get_page(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, kPage, sizeof kPage - 1);
}

// The guided tours: guide.js, guide.css and tours.js, kept gzipped in guide_files.h
esp_err_t get_guide(httpd_req_t *req)
{
    for (const guide_files::File &f : guide_files::kFiles) {
        if (strcmp(req->uri, f.path) == 0) {
            httpd_resp_set_type(req, f.type);
            httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
            httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
            return httpd_resp_send(req, reinterpret_cast<const char *>(f.data), f.size);
        }
    }
    return get_page(req);
}

esp_err_t get_state(httpd_req_t *req)
{
    const synth::State s = synth::state();
    const char *const sound = synth::name(s.sound);
    Json j;
    j.obj().str("version", esp_app_get_description()->version).str("build", QSID_BUILD_ID).str("chip", CONFIG_IDF_TARGET);
    j.str("sound", sound ? sound : "").num("voices", s.voices).num("most", s.max_voices).num("short", s.held_back);
    j.num("volume", s.volume).flag("muted", s.muted).num("skin", unit::skin());  // the band's, 0 for none
    unit::to_json(j, "band");
    j.end_obj();
    return send_json(req, j.text());
}

// Nothing on the page asks for it. For tools/crash/crash.py and whoever looks for a fault
esp_err_t get_stats(httpd_req_t *req)
{
    Json j;
    j.obj().obj("board").num("uptime", esp_timer_get_time() / 1000000);
    health::json(j);
    j.end_obj().end_obj();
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
        return refuse(req, "This request did not come from the page");
    }
    const esp_partition_t *slot = esp_ota_get_next_update_partition(nullptr);
    if (!slot) {
        return refuse(req, "This board has no room for an update");
    }
    if (req->content_len < kBlock || req->content_len > slot->size) {
        return refuse(req, "This is not firmware for this synth");
    }
    bool may;
    {
        Guard g(g_upload_lock);
        may = g_upload.begin(esp_timer_get_time(), req->content_len);
    }
    if (!may) {
        return refuse(req, "An update is installed already, and the synth restarts into it now");
    }
    const std::unique_ptr<uint8_t[]> block(new (std::nothrow) uint8_t[kBlock]);
    if (!block) {
        return refuse(req, "The synth has no memory for that now");
    }
    if (!read_body(req, block.get(), kBlock)) {
        return ESP_FAIL;
    }
    if (const char *problem = check_image(block.get(), kBlock)) {
        return refuse(req, problem);
    }
    esp_ota_handle_t ota = 0;
    esp_err_t err = esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &ota);
    if (err == ESP_ERR_OTA_ROLLBACK_INVALID_STATE) {
        return refuse(req, "The last update is still being checked. Try again in a minute");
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
        return refuse(req, err == ESP_ERR_OTA_VALIDATE_FAILED
                                    ? "The file is damaged. The synth keeps its present firmware"
                                    : "The update could not be written. The synth keeps its present firmware");
    }
    ESP_LOGI(TAG, "update of %u bytes installed", unsigned(done));
    send_json(req, "{}");
    Guard g(g_upload_lock);
    g_upload.installed(esp_timer_get_time());
    return ESP_OK;  // all of the body is read
}

struct Route {
    const char *path;
    httpd_method_t method;
    esp_err_t (*answer)(httpd_req_t *);
};

// The page for every other address too, so that a phone that tests the hotspot is shown it
const Route kRoutes[] = {
    {"/api/state", HTTP_GET, get_state},
    {"/api/stats", HTTP_GET, get_stats},
    {"/api/update", HTTP_POST, post_update},
    {"/guide.js", HTTP_GET, get_guide},
    {"/guide.css", HTTP_GET, get_guide},
    {"/tours.js", HTTP_GET, get_guide},
    {"/*", HTTP_GET, get_page},
};

esp_err_t on_request(httpd_req_t *req)
{
    const Route &route = *static_cast<const Route *>(req->user_ctx);
    g_answering = true;
    // Only an update has a body. Any other would be read after the answer, without a time limit
    const esp_err_t err = route.method != HTTP_POST && req->content_len > 0 ? refuse(req, "This takes no body")
                                                                             : route.answer(req);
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
    for (const httpd_err_code_t e : {HTTPD_404_NOT_FOUND, HTTPD_405_METHOD_NOT_ALLOWED}) {
        if (err == ESP_OK) {
            err = httpd_register_err_handler(g_server, e, on_error);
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
    Guard g(g_upload_lock);
    return g_upload.restart_due(esp_timer_get_time());
}

}  // namespace web
