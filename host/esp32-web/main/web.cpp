/*
 * web.cpp
 * Description: web server: the page, its requests, the live connection and firmware updates
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4 (esp_http_server, app_update, esp_app_format, json)
 *
 * Everything in here runs in the one server task, so the list of open pages needs no
 * lock. A long request such as an upload holds up the live view, never the keyboard:
 * MIDI goes from the USB task to the UART without passing through this file.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "web.h"

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "app.h"
#include "board.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "kept_room.h"
#include "midi.h"
#include "portal.h"
#include "settings.h"
#include "stats.h"
#include "timing.h"
#include "usb_midi.h"
#include "util.h"
#include "web_files.h"
#include "generated/build_id.h"
#include "wifi.h"

// The main board of the band has the same server with other things to ask for, see main_board/
#ifdef QSID_MAIN_BOARD
#include "errand.h"
#include "loop_task.h"
#include "notation.h"
#include "setups.h"
#include "stage.h"
#else
#include "lengths.h"
#include "library.h"
#include "link.h"
#include "player.h"
#include "profiles.h"
#include "sound.h"
#include "storage.h"
#include "unit.h"
#endif

namespace web {
namespace {

const char *TAG = "web";
using midi::kMaxPages;
constexpr size_t kMaxBody = 40 * 1024;  // the playlist order of 2000 tunes fits
constexpr size_t kMaxMessage = 4096;
constexpr int kMaxDepth = 8;
constexpr int kPushMs = 40;
constexpr int64_t kStateGapUs = 125000;
constexpr int64_t kStateEveryUs = 1000000;
constexpr int64_t kFrameUs = 2000000;  // to send one frame to a live page, see AnswerTime
constexpr int kMaxSockets = 64;  // lwIP numbers its sockets below this
constexpr size_t kMaxLeftover = 3 * 1024 * 1024;

const char *kCsp =
    "default-src 'self'; connect-src 'self' ws:; img-src 'self' data:; "
    "style-src 'self' 'unsafe-inline'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'";
const char *kNonsense = "That request makes no sense";
#ifndef QSID_MAIN_BOARD
const char *kBusy = "The player is still busy with the last ones. Try again in a moment";
#endif

struct FreeDeleter {
    void operator()(void *p) const { heap_caps_free(p); }
};
using Buffer = std::unique_ptr<uint8_t, FreeDeleter>;

Buffer big_buffer(size_t size) { return Buffer(static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_SPIRAM))); }

httpd_handle_t g_server = nullptr;
std::atomic<int> g_pages{0};
std::atomic<bool> g_answering{false};
std::atomic<int64_t> g_last_request{0};
std::atomic<bool> g_push_waiting{false};
std::atomic<int64_t> g_push_asked{0};
std::atomic<int64_t> g_restart_at{0};
Lock g_proof_lock;  // the mark goes to whatever starts next, so that must not change meanwhile
Proof g_proof;

// An open page. Only the server task touches these.
struct Page {
    int fd = -1;
    int id = 0;  // the number the page made up for itself, sent with requests too
    bool needs_state = false;
    bool needs_sound = false;
    Stall stall;
};
Page g_page[kMaxPages];

// Connections open now, and the most of them and of the live pages at once since the start
int g_sockets = 0;
struct {
    int sockets, pages, refused;  // refused: how often a page found no place
} g_seen;

// One task answers every request, so a sender that takes too long would hold up the page
// for everybody. Each connection has its time, from the first byte of a request on.
Patience g_patience[kMaxSockets];

Patience &patience(int fd)
{
    static Patience other;
    return fd >= 0 && fd < kMaxSockets ? g_patience[fd] : other;
}

int timed_recv(httpd_handle_t, int fd, char *buf, size_t len, int flags)
{
    if (!buf) {
        return HTTPD_SOCK_ERR_INVALID;
    }
    if (!patience(fd).wait(esp_timer_get_time())) {
        ESP_LOGW(TAG, "a request took too long");
        return HTTPD_SOCK_ERR_FAIL;
    }
    const int n = recv(fd, buf, len, flags);
    patience(fd).arrived(esp_timer_get_time());
    if (n >= 0) {
        return n;
    }
    return errno == EAGAIN || errno == EINTR ? HTTPD_SOCK_ERR_TIMEOUT : HTTPD_SOCK_ERR_FAIL;
}

// Every send of the server, answers and live frames, goes through here, with the clock of the
// task that sends: the server task, or on the main board an errand. See AnswerTime in timing.h
AnswerClocks<4> g_answer_clocks;  // the server task, the two errands of the main board, one spare

// A task that finds every clock taken sends without a pace, kSendWait for each send. None does
// today, so the first one is logged, once a boot, for a new task not to lose the limit unseen
AnswerTime *answer_time()
{
    AnswerTime *const time = g_answer_clocks.of(xTaskGetCurrentTaskHandle());
    static std::atomic<bool> told{false};
    if (!time && !told.exchange(true)) {
        ESP_LOGW(TAG, "task %s sends without a clock of its own, so without a pace: AnswerClocks needs one more",
                 pcTaskGetName(nullptr));
    }
    return time;
}

int timed_send(httpd_handle_t, int fd, const char *buf, size_t len, int flags)
{
    if (!buf) {
        return HTTPD_SOCK_ERR_INVALID;
    }
    AnswerTime *const time = answer_time();
    const int64_t wait = time ? time->wait(esp_timer_get_time()) : AnswerTime::kSendWait;
    if (wait <= 0) {
        ESP_LOGW(TAG, "an answer was read too slowly");
        return HTTPD_SOCK_ERR_TIMEOUT;
    }
    timeval tv = {};
    tv.tv_sec = static_cast<time_t>(wait / 1000000);
    tv.tv_usec = static_cast<suseconds_t>(wait % 1000000);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    const int n = send(fd, buf, len, flags);
    if (n >= 0) {
        if (time) {
            time->sent(esp_timer_get_time(), n);
        }
        return n;
    }
    return errno == EAGAIN || errno == EINTR ? HTTPD_SOCK_ERR_TIMEOUT : HTTPD_SOCK_ERR_FAIL;
}

// Answers ------------------------------------------------------------------

esp_err_t send_json(httpd_req_t *req, const std::string &body)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    return httpd_resp_send(req, body.data(), body.size());
}

esp_err_t refuse(httpd_req_t *req, const char *status, const char *why)
{
    Json j;
    j.obj().str("error", why).end_obj();
    httpd_resp_set_status(req, status);
    return send_json(req, j.text());
}

esp_err_t bad_request(httpd_req_t *req, const char *why) { return refuse(req, "400 Bad Request", why); }

// Checks that apply to every request ----------------------------------------

std::string header(httpd_req_t *req, const char *name)
{
    const size_t len = httpd_req_get_hdr_value_len(req, name);
    if (len == 0 || len > 300) {
        return "";
    }
    std::string v(len + 1, 0);
    if (httpd_req_get_hdr_value_str(req, name, &v[0], v.size()) != ESP_OK) {
        return "";
    }
    v.resize(len);
    return v;
}

bool known_host(const std::string &host)
{
    return portal::host_ok(host, wifi::kHostName) || portal::host_ok(host, wifi::own_name());
}

// True if the request came in on this board's address on the hotspot
bool on_hotspot(httpd_req_t *req)
{
    sockaddr_storage here = {};
    socklen_t len = sizeof here;
    if (getsockname(httpd_req_to_sockfd(req), reinterpret_cast<sockaddr *>(&here), &len) != 0) {
        return false;
    }
    uint32_t ip = 0;
    if (here.ss_family == AF_INET) {
        ip = reinterpret_cast<const sockaddr_in &>(here).sin_addr.s_addr;
    } else if (here.ss_family == AF_INET6) {  // an IPv4 address sits in the last four bytes
        const in6_addr &a = reinterpret_cast<const sockaddr_in6 &>(here).sin6_addr;
        if (IN6_IS_ADDR_V4MAPPED(&a)) {
            memcpy(&ip, a.s6_addr + 12, sizeof ip);
        }
    }
    return ip != 0 && ip == wifi::hotspot_address().ip;
}

// Reads the whole body. False if the sender stopped or took too long, the connection is then
// of no use.
bool read_body(httpd_req_t *req, uint8_t *to, size_t len)
{
    size_t got = 0;
    while (got < len) {
        const int n = httpd_req_recv(req, reinterpret_cast<char *>(to + got), len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;  // timed_recv() ends it
        }
        if (n <= 0) {
            return false;
        }
        got += n;
    }
    return true;
}

// Takes in what a refused request still sends, because a browser that is cut off while it
// sends never shows the answer. False if it is too much or takes too long: timed_recv() gives
// it as long as the whole request, at the slowest Wi-Fi.
//
// A handler that returns ESP_OK with a body still unread makes the server read and throw away
// the rest (httpd_req_delete), with no time limit of its own. Here that reading would go through
// timed_recv() as well, but nothing relies on it: a body that is not read here gets
// "Connection: close" and ESP_FAIL, which skips that reading.
bool read_leftover(httpd_req_t *req)
{
    if (req->content_len > kMaxLeftover) {
        return false;
    }
    char dummy[256];
    for (;;) {
        const int n = httpd_req_recv(req, dummy, sizeof dummy);
        if (n == 0) {
            return true;
        }
        if (n < 0 && n != HTTPD_SOCK_ERR_TIMEOUT) {
            return false;
        }
    }
}

// The parser calls itself for every level, so a body of opening brackets would use up
// the stack of this task.
bool shallow(const char *s, size_t len)
{
    int depth = 0;
    bool text = false;
    for (size_t i = 0; i < len; i++) {
        if (text) {
            if (s[i] == '\\') {
                i++;
            } else if (s[i] == '"') {
                text = false;
            }
        } else if (s[i] == '"') {
            text = true;
        } else if (s[i] == '[' || s[i] == '{') {
            if (++depth > kMaxDepth) {
                return false;
            }
        } else if (s[i] == ']' || s[i] == '}') {
            depth--;
        }
    }
    return true;
}

struct JsonDeleter {
    void operator()(cJSON *p) const { cJSON_Delete(p); }
};
using Parsed = std::unique_ptr<cJSON, JsonDeleter>;

Parsed parse(const uint8_t *data, size_t len)
{
    const char *text = reinterpret_cast<const char *>(data);
    Parsed p(shallow(text, len) ? cJSON_ParseWithLength(text, len) : nullptr);
    return cJSON_IsObject(p.get()) ? std::move(p) : nullptr;
}

bool number(const cJSON *body, const char *key, int min, int max, int &out)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body, key);
    if (!cJSON_IsNumber(v) || v->valuedouble < min || v->valuedouble > max) {
        return false;
    }
    out = v->valueint;
    return true;
}

const char *text(const cJSON *body, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}

#ifndef QSID_MAIN_BOARD
bool ids(const cJSON *body, std::vector<uint32_t> &out)
{
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(body, "ids");
    if (!cJSON_IsArray(list)) {
        return false;
    }
    const cJSON *v;
    cJSON_ArrayForEach(v, list)
    {
        if (!cJSON_IsNumber(v) || v->valuedouble < 1 || v->valuedouble > UINT32_MAX ||
            out.size() >= static_cast<size_t>(library::kMaxTunes)) {
            return false;
        }
        out.push_back(static_cast<uint32_t>(v->valuedouble));
    }
    return true;
}
#endif

// What the page is told -------------------------------------------------------

void usb_json(Json &j)
{
    static const char *const kNames[] = {"empty", "other", "ready", "retrying", "stuck", "failed"};
    const usb_midi::Info u = usb_midi::info();
    j.obj("usb").str("state", kNames[static_cast<int>(u.state)]);
    j.str("name", clean_utf8(u.name, sizeof u.name));
    j.flag("ever", u.ever).num("errors", u.errors).num("recoveries", u.recoveries).end_obj();
}

#ifdef QSID_MAIN_BOARD
std::string state_json();
#else
void module_json(Json &j)
{
    const modlink::Module m = modlink::module();
    const modlink::Status s = modlink::status();
    const modlink::Stats t = modlink::stats();
    char version[16] = "";
    if (m.connected) {
        snprintf(version, sizeof version, "%u.%u.%u", m.major, m.minor, m.patch);
    }
    j.obj("module").flag("connected", m.connected).flag("matches", m.matches);
    j.flag("soundOff", m.connected && m.sound_off);
    j.str("version", version).num("protocol", m.protocol).num("sids", m.sids);
    j.num("flash", m.flash).num("maxTune", m.max_tune);
    j.num("state", s.state).num("cpu", s.cpu).num("underruns", s.underruns).num("dropped", s.dropped);
    j.num("badFrames", t.bad_frames).num("timeouts", t.timeouts).num("restarts", t.restarts);
    j.num("worstUs", t.worst_us).end_obj();
}

std::string state_json()
{
    size_t total = 0, used = 0;
    storage::usage(&total, &used);
    Json j;
    j.obj().str("type", "state");
    player::to_json(j, "player");
    settings::to_json(j, "settings");
    module_json(j);
    usb_json(j);
    midi::to_json(j, "midi");
    wifi::to_json(j, "wifi", false);
    unit::to_json(j, "band");
    j.obj("library").flag("ok", !storage::failed()).flag("ready", library::ready());
    j.num("count", library::count()).num("serial", library::serial());
    j.num("lengths", library::length_serial());
    j.num("total", total).num("used", used).end_obj();
    j.obj("sound").num("presets", sound::presets_serial()).num("demo", sound::playing_demo()).end_obj();
    j.obj("system").str("version", esp_app_get_description()->version).str("build", QSID_BUILD_ID);
    j.num("uptime", esp_timer_get_time() / 1000000);
    j.num("heap", heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    j.num("heapLow", heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)).end_obj();
    j.end_obj();
    return j.take();
}

std::string sound_json()
{
    Json j;
    sound::to_json(j);
    return j.take();
}
#endif

// Live connection --------------------------------------------------------------

// Who the page is to midi.cpp, which keeps the held keys of each apart
int sender(const Page &p) { return 1 + static_cast<int>(&p - g_page); }

void forget_page(Page &p)
{
    midi::release(sender(p));  // keys it still held would sound for ever
#ifndef QSID_MAIN_BOARD
    sound::page_closed(sender(p));
#endif
    p = Page();
    g_last_request = esp_timer_get_time();  // in use until now
    g_pages--;
#ifndef QSID_MAIN_BOARD
    if (g_pages == 0) {
        modlink::want_monitor(false);
    }
#endif
}

bool writable(int fd)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    timeval none = {};
    return select(fd + 1, nullptr, &set, nullptr, &none) > 0;
}

// Header and payload leave in one piece. The library's own call sends them apart and
// does not notice when only a part went out, and after that nothing the page receives
// makes sense.
std::string frame(uint8_t opcode, const void *data, size_t len)
{
    std::string f;
    f.reserve(len + 4);
    f += static_cast<char>(0x80 | opcode);
    if (len < 126) {
        f += static_cast<char>(len);
    } else {
        f += static_cast<char>(126);
        f += static_cast<char>(len >> 8);
        f += static_cast<char>(len & 0xff);
    }
    f.append(static_cast<const char *>(data), len);
    return f;
}

std::string text_frame(const std::string &s)
{
    if (s.size() > 0xffff) {
        ESP_LOGE(TAG, "message of %u bytes left out", unsigned(s.size()));
        return "";
    }
    return frame(1, s.data(), s.size());
}

void drop_page(Page &p)
{
    const int fd = p.fd;
    forget_page(p);
    httpd_sess_trigger_close(g_server, fd);
}

// False if the page did not take it. The page may be gone afterwards.
bool send_frame(Page &p, const std::string &f)
{
    if (f.empty()) {
        return true;
    }
    if (p.fd < 0) {
        return false;
    }
    if (!writable(p.fd)) {
        if (p.stall.refused(esp_timer_get_time())) {
            drop_page(p);
        }
        return false;
    }
    p.stall.took();
    const AnswerLimit limit(kFrameUs);
    size_t sent = 0;
    while (sent < f.size()) {
        const int n = httpd_socket_send(g_server, p.fd, f.data() + sent, f.size() - sent, 0);
        if (n <= 0) {
            drop_page(p);
            return false;
        }
        sent += n;
    }
    return true;
}

// Runs in the server task, 25 times a second while a page is open
void push(void *)
{
    g_push_waiting = false;
    static int64_t state_at = 0;
    static int64_t alive_at = 0;
    static uint32_t state_count = 0;

#ifdef QSID_MAIN_BOARD
    const uint8_t notes[2] = {4, stage::take_notes()};  // a bit for each unit that has started one
    const std::string live_frame = notes[1] ? frame(2, notes, sizeof notes) : "";
#else
    static uint32_t sound_serial = 0;
    uint8_t live[30];
    live[0] = 2;
    const std::string live_frame = modlink::take_monitor(live + 1) ? frame(2, live, sizeof live) : "";
#endif

    midi::Event events[32];
    const size_t n = midi::drain(events, 32);
    std::string monitor_frame;
    if (n) {
        std::string data(1, static_cast<char>(3));
        for (size_t i = 0; i < n; i++) {
            data += static_cast<char>(events[i].source);
            data += static_cast<char>(events[i].status);
            data += static_cast<char>(events[i].data1);
            data += static_cast<char>(events[i].data2);
        }
        monitor_frame = frame(2, data.data(), data.size());
    }

#ifndef QSID_MAIN_BOARD
    // The number is read before the fields are taken. A sound loaded in between then goes
    // out twice instead of not at all.
    const uint32_t serial = sound::serial();
    Json fields;
    const std::string field_frame = sound::take_changes(fields) ? text_frame(fields.text()) : "";
#endif

    const int64_t now = esp_timer_get_time();
    const uint32_t count = app::change_count();
    const bool state_due =
        now - state_at >= kStateEveryUs || (count != state_count && now - state_at >= kStateGapUs);
    if (state_due) {
        state_at = now;
        state_count = count;
    }
    for (Page &p : g_page) {
        if (p.fd >= 0) {
            p.needs_state |= state_due;
#ifndef QSID_MAIN_BOARD
            p.needs_sound |= serial != sound_serial;
#endif
        }
    }
#ifndef QSID_MAIN_BOARD
    sound_serial = serial;
#endif

    // State and sound are kept until the page has taken them. The live view is worth
    // nothing later, so what does not fit is left out.
    std::string state_frame, sound_frame;
    for (Page &p : g_page) {
        if (p.fd >= 0 && p.needs_state) {
            if (state_frame.empty()) {
                state_frame = text_frame(state_json());
            }
            p.needs_state = !send_frame(p, state_frame);
        }
#ifndef QSID_MAIN_BOARD
        if (p.fd >= 0 && !p.needs_sound) {
            p.needs_sound = !send_frame(p, field_frame);
        } else if (p.fd >= 0 && !p.needs_state) {
            if (sound_frame.empty()) {
                sound_frame = text_frame(sound_json());
            }
            p.needs_sound = !send_frame(p, sound_frame);
        }
#endif
        send_frame(p, live_frame);
        send_frame(p, monitor_frame);
    }

    // When sockets run out the server closes the one that asked for nothing the longest.
    // Without this that would be a page that only watches.
    if (now - alive_at >= kStateEveryUs) {
        alive_at = now;
        for (const Page &p : g_page) {
            if (p.fd >= 0) {
                httpd_sess_update_lru_counter(g_server, p.fd);
            }
        }
    }
}

void ask_for_push(void *)
{
    if (g_pages == 0) {
        return;
    }
    const int64_t now = esp_timer_get_time();
    // The request can get lost when the server is busy for long, so ask again after a while
    if (g_push_waiting.exchange(true) && now - g_push_asked < 2000000) {
        return;
    }
    g_push_asked = now;
    if (httpd_queue_work(g_server, push, nullptr) != ESP_OK) {
        g_push_waiting = false;
    }
}

esp_err_t open_page(httpd_req_t *req)
{
    if (req->content_len) {
        return ESP_FAIL;  // a handshake has no body, so it is not read
    }
    const std::string host = header(req, "Host");
    if (strcasecmp(header(req, "Upgrade").c_str(), "websocket") != 0) {
        return ESP_FAIL;  // a plain request, there was no handshake
    }
    if (!known_host(host) || header(req, "Origin") != "http://" + host) {
        ESP_LOGW(TAG, "refused a live connection from another site");
        return ESP_FAIL;
    }
    const int fd = httpd_req_to_sockfd(req);
    Page *const p = place_for_page(g_page, esp_timer_get_time());
    if (!p) {
        g_seen.refused++;
        ESP_LOGW(TAG, "more than %d pages open", kMaxPages);
        return ESP_FAIL;
    }
    if (p->fd >= 0) {
        drop_page(*p);
    }
    const timeval limit = {1, 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    if (g_pages == 0) {  // keys pressed while nobody watched are not news
        midi::Event old[32];
        while (midi::drain(old, 32) == 32) {
        }
    }
    p->fd = fd;
    p->needs_state = p->needs_sound = true;
    g_seen.pages = std::max(g_seen.pages, ++g_pages);
#ifndef QSID_MAIN_BOARD
    modlink::want_monitor(true);
#endif
    return ESP_OK;
}

esp_err_t on_live(httpd_req_t *req)
{
    const AnswerLimit limit(kFrameUs);  // what the server sends by itself, such as a pong
    if (req->method == HTTP_GET) {
        return open_page(req);  // called once, right after the handshake
    }
    const int64_t t0 = esp_timer_get_time();
    Patience &time = patience(httpd_req_to_sockfd(req));
    time.expect(t0, 0);
    httpd_ws_frame_t f = {};
    if (httpd_ws_recv_frame(req, &f, 0) != ESP_OK || f.len > kMaxMessage) {
        return ESP_FAIL;
    }
    if (f.len == 0) {
        return ESP_OK;
    }
    static KeptRoom room;  // one task, and one message at a time
    uint8_t *const data = room.get(kMaxMessage);
    if (!data) {
        return ESP_ERR_NO_MEM;  // ends this connection. The page opens the next one, and that asks again
    }
    f.payload = data;
    if (httpd_ws_recv_frame(req, &f, f.len) != ESP_OK) {
        return ESP_FAIL;
    }
    time.done();
    if (f.type == HTTPD_WS_TYPE_BINARY && data[0] == 1) {
        const int fd = httpd_req_to_sockfd(req);
        for (const Page &p : g_page) {
            for (size_t i = 1; p.fd == fd && i + 2 < f.len; i += 3) {
                midi::input(sender(p), data + i, 3, t0);
            }
        }
    } else if (f.type == HTTPD_WS_TYPE_TEXT) {
        const Parsed body = parse(data, f.len);
        int id;
        if (body && number(body.get(), "page", 1, INT32_MAX, id)) {
            const int fd = httpd_req_to_sockfd(req);
            for (Page &p : g_page) {
                if (p.fd == fd) {
                    p.id = id;
                } else if (p.fd >= 0 && p.id == id) {
                    drop_page(p);  // the same page lost its connection and is back, this is the old one
                }
            }
        }
#ifndef QSID_MAIN_BOARD
        int part, value;
        if (body && number(body.get(), "part", 0, 2, part) && number(body.get(), "value", -32768, 32767, value)) {
            sound::set_field(part, text(body.get(), "field"), value);
        }
#endif
    }
    return ESP_OK;
}

esp_err_t on_open(httpd_handle_t server, int fd)
{
    g_seen.sockets = std::max(g_seen.sockets, ++g_sockets);
    const int yes = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
    patience(fd).done();
    const esp_err_t err = httpd_sess_set_send_override(server, fd, timed_send);
    return err == ESP_OK ? httpd_sess_set_recv_override(server, fd, timed_recv) : err;
}

void on_close(httpd_handle_t, int fd)
{
    for (Page &p : g_page) {
        if (p.fd == fd) {
            forget_page(p);
        }
    }
    g_sockets--;
    close(fd);
}

// Requests ------------------------------------------------------------------------

esp_err_t get_file(httpd_req_t *req)
{
    const std::string path(req->uri, strcspn(req->uri, "?#"));
    for (size_t i = 0; i < kWebFileCount; i++) {
        const WebFile &f = kWebFiles[i];
        if (path != f.path) {
            continue;
        }
        httpd_resp_set_hdr(req, "ETag", f.etag);
        httpd_resp_set_hdr(req, "Cache-Control", "no-cache");  // ask each time, an update may have changed it
        httpd_resp_set_hdr(req, "Content-Security-Policy", kCsp);
        httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
        httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
        if (header(req, "If-None-Match") == f.etag) {
            httpd_resp_set_status(req, "304 Not Modified");
            return httpd_resp_send(req, nullptr, 0);
        }
        httpd_resp_set_type(req, f.type);
        httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
        // In pieces with a time limit for the whole, see send_in_pieces() and AnswerTime in timing.h
        const bool sent = send_in_pieces(
            reinterpret_cast<const char *>(f.data), f.size,
            [req](const char *piece, size_t n) {
                return httpd_resp_send_chunk(req, piece, static_cast<ssize_t>(n)) == ESP_OK;
            },
            [] { return esp_timer_get_time(); });
        if (!sent) {
            ESP_LOGW(TAG, "%s was read too slowly, or not at all", f.path);
            return ESP_FAIL;  // the connection is closed
        }
        return httpd_resp_send_chunk(req, nullptr, 0);
    }
    return refuse(req, "404 Not Found", "No such page");
}

esp_err_t get_state(httpd_req_t *req) { return send_json(req, state_json()); }
#ifndef QSID_MAIN_BOARD
esp_err_t get_sound(httpd_req_t *req) { return send_json(req, sound_json()); }
#endif

// Asked for once a second by a page that shows the Stats tab, and by nobody else
esp_err_t get_stats(httpd_req_t *req)
{
    Json j;
    stats::to_json(j);
    return send_json(req, j.text());
}

#ifndef QSID_MAIN_BOARD
esp_err_t get_fields(httpd_req_t *req)
{
    Json j;
    sound::fields_json(j);
    return send_json(req, j.text());
}

esp_err_t get_midi(httpd_req_t *req)
{
    Json j;
    profiles::to_json(j);
    return send_json(req, j.text());
}

esp_err_t get_presets(httpd_req_t *req)
{
    Json j;
    sound::presets_json(j);
    return send_json(req, j.text());
}
#endif

esp_err_t get_wifi(httpd_req_t *req)
{
    Json j;
    wifi::to_json(j, nullptr, true);
    return send_json(req, j.text());
}

#ifndef QSID_MAIN_BOARD
// 2000 tunes are about 400 KB, so the list goes out in pieces
esp_err_t get_tunes(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    std::string out = "[";
    library::Tune t;
    for (int i = 0; library::at(i, t); i++) {
        Json j;
        library::to_json(j, t);
        if (i) {
            out += ',';
        }
        out += j.text();
        if (out.size() > 4000) {
            if (httpd_resp_send_chunk(req, out.data(), out.size()) != ESP_OK) {
                return ESP_FAIL;
            }
            out.clear();
        }
    }
    out += ']';
    if (httpd_resp_send_chunk(req, out.data(), out.size()) != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req, nullptr, 0);
}

#endif

// A number in the query of a request, or fallback
uint32_t query_number(httpd_req_t *req, const char *key, uint32_t fallback)
{
    char query[64], value[16];
    if (httpd_req_get_url_query_str(req, query, sizeof query) != ESP_OK ||
        httpd_query_key_value(query, key, value, sizeof value) != ESP_OK) {
        return fallback;
    }
    char *end = nullptr;
    const unsigned long long n = strtoull(value, &end, 10);
    return end != value && *end == 0 && n <= UINT32_MAX ? static_cast<uint32_t>(n) : fallback;
}

#ifndef QSID_MAIN_BOARD
// ?id= gives every song of one tune. Otherwise the song that starts first, of each tune where
// something is newer than ?since=, so that a page does not ask for 2000 of them each time.
esp_err_t get_lengths(httpd_req_t *req)
{
    if (const uint32_t id = query_number(req, "id", 0)) {
        Json j;
        return lengths::songs_json(j, id) ? send_json(req, j.text())
                                          : refuse(req, "404 Not Found", "That tune is no longer in the library");
    }
    const uint32_t since = query_number(req, "since", 0);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    // The number is read first. What changes meanwhile then comes once more with the next request
    std::string out = "{\"serial\":" + std::to_string(library::length_serial()) + ",\"tunes\":[";
    library::Tune t;
    bool first = true;
    for (int i = 0; library::at(i, t); i++) {
        if (t.length_serial <= since) {
            continue;
        }
        Json j;
        j.arr().num(t.id).num(t.length.ms).str(how_name(t.length.how)).end_arr();
        out += first ? "" : ",";
        out += j.text();
        first = false;
        if (out.size() > 4000) {
            if (httpd_resp_send_chunk(req, out.data(), out.size()) != ESP_OK) {
                return ESP_FAIL;
            }
            out.clear();
        }
    }
    out += "]}";
    if (httpd_resp_send_chunk(req, out.data(), out.size()) != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req, nullptr, 0);
}

esp_err_t post_tune(httpd_req_t *req)
{
    if (!library::ready()) {
        return refuse(req, "503 Service Unavailable",
                      storage::failed() ? "The tune storage does not open"
                                        : "The board is still starting. Try again in a moment");
    }
    if (req->content_len == 0 || req->content_len > library::kMaxFile) {
        return refuse(req, "413 Content Too Large", "This is not a SID tune, or it is too large");
    }
    std::string name;
    const size_t len = httpd_req_get_url_query_len(req);
    if (len) {
        std::string query(len + 1, 0), value(len + 1, 0);
        if (httpd_req_get_url_query_str(req, &query[0], query.size()) == ESP_OK &&
            httpd_query_key_value(query.c_str(), "name", &value[0], value.size()) == ESP_OK) {
            name = url_decode(value.c_str());
        }
    }
    const Buffer data = big_buffer(req->content_len);
    if (!data) {
        return refuse(req, "503 Service Unavailable", "The board is out of memory. Try again");
    }
    if (!read_body(req, data.get(), req->content_len)) {
        return ESP_FAIL;  // nothing was written yet
    }
    uint32_t id = 0;
    if (const char *problem = library::add(name, data.get(), req->content_len, &id)) {
        return bad_request(req, problem);
    }
    Json j;
    j.obj().num("id", id).end_obj();
    return send_json(req, j.text());
}

const char *edit_tunes(const cJSON *body)
{
    const std::string what = text(body, "do");
    if (what == "erase") {
        if (strcmp(text(body, "confirm"), "erase") != 0) {
            return kNonsense;
        }
        if (!library::ready() && !storage::failed()) {
            return "The board is still starting. Try again in a moment";
        }
        player::send(player::Cmd::Stop);
        const lengths::Hold hold;
        library::stop();
        const bool done = storage::erase();
        library::start();
        sound::load_saved();
        profiles::save_all();  // they are still in memory
        return done ? nullptr : "The storage could not be erased";
    }
    if (!library::ready()) {
        return "The tune storage is not ready";
    }
    if (what == "length") {
        int id, song, seconds;
        if (!number(body, "id", 1, INT32_MAX, id) || !number(body, "song", 1, kMaxSongs, song) ||
            !number(body, "seconds", 0, kLongestTyped, seconds)) {
            return kNonsense;
        }
        return lengths::type(id, song, seconds);
    }
    if (what == "rename") {
        int id;
        const std::string name = clean_utf8(text(body, "name"), library::kMaxName);
        if (!number(body, "id", 1, INT32_MAX, id)) {
            return kNonsense;
        }
        if (name.empty()) {
            return "Give the file a name";
        }
        return library::rename(id, name) ? nullptr : "The file could not be renamed";
    }
    std::vector<uint32_t> list;
    if (!ids(body, list)) {
        return kNonsense;
    }
    if (what == "order") {
        return library::reorder(list) ? nullptr : "The new order could not be saved";
    }
    if (what == "delete") {
        bool all = true;
        for (const uint32_t id : list) {
            player::forget(id);
            all = library::remove(id) && all;
        }
        return all ? nullptr : "Not every file could be deleted";
    }
    return kNonsense;
}

const char *control_player(const cJSON *body)
{
    using player::Cmd;
    static const struct {
        const char *name;
        Cmd cmd;
    } kPlain[] = {{"pause", Cmd::Pause}, {"resume", Cmd::Resume},     {"stop", Cmd::Stop},
                  {"next", Cmd::Next},   {"previous", Cmd::Previous}, {"demo", Cmd::Demo}};
    const char *what = text(body, "do");
    for (const auto &p : kPlain) {
        if (strcmp(what, p.name) == 0) {
            return player::send(p.cmd) ? nullptr : kBusy;
        }
    }
    int n;
    if (strcmp(what, "play") == 0 && number(body, "id", 1, INT32_MAX, n)) {
        return player::send(Cmd::Play, n) ? nullptr : kBusy;
    }
    if (strcmp(what, "song") == 0 && number(body, "song", 1, 256, n)) {
        return player::send(Cmd::Song, 0, n) ? nullptr : kBusy;
    }
    return kNonsense;
}

const char *change_settings(const cJSON *body)
{
    Set all[kSettingCount];
    for (int i = 0; i < kSettingCount; i++) {
        all[i] = static_cast<Set>(i);
    }
    return settings::change(body, all, kSettingCount);  // one that does not fit changes none of them
}

#endif

// The open page a request says it comes from, or kNobody
int page_of(const cJSON *body)
{
    int id, page = midi::kNobody;
    if (number(body, "page", 1, INT32_MAX, id)) {
        for (const Page &p : g_page) {
            page = p.fd >= 0 && p.id == id ? sender(p) : page;
        }
    }
    return page;
}

#ifdef QSID_MAIN_BOARD
#include "web_band.inc"
#else
const char *change_midi(const cJSON *body)
{
    return midi::takes(text(body, "do")) ? midi::action(body, page_of(body)) : profiles::action(body);
}

const char *change_sound(const cJSON *body) { return sound::action(body, page_of(body)); }
const char *change_band(const cJSON *body) { return unit::action(body); }
#endif

const char *change_wifi(const cJSON *body)
{
    const std::string what = text(body, "do");
#ifdef QSID_MAIN_BOARD
    if ((what == "scan" || what == "join" || what == "again") && stage::playing()) {
        return "An instrument is playing, and this would take the radio away from it for a few seconds. Stop it first";
    }
#endif
    if (what == "scan") {
        wifi::scan();
        return nullptr;
    }
    if (what == "again") {
        return wifi::again() ? nullptr : kNonsense;
    }
    if (what == "forget") {
        wifi::forget();
        return nullptr;
    }
    if (what == "join") {
#ifndef QSID_MAIN_BOARD
        if (unit::in_band()) {
            return "This board is in a band. Set it to Solo first";
        }
#endif
        return wifi::join(text(body, "name"), text(body, "password"))
                   ? nullptr
                   : "A network has a name, and a password of 8 to 63 characters or none";
    }
    return kNonsense;
}

// Firmware -------------------------------------------------------------------------

const char *check_image(const uint8_t *data, size_t len)
{
    constexpr size_t kDesc = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t);
    const char *const wrong = "This is not firmware for this board";
    esp_image_header_t head;
    esp_app_desc_t desc;
    if (len < kDesc + sizeof desc) {
        return wrong;
    }
    memcpy(&head, data, sizeof head);
    memcpy(&desc, data + kDesc, sizeof desc);
    if (head.magic != ESP_IMAGE_HEADER_MAGIC || head.chip_id != ESP_CHIP_ID_ESP32S3 ||
        desc.magic_word != ESP_APP_DESC_MAGIC_WORD) {
        return wrong;
    }
    // The name of the project in CMakeLists.txt
#ifdef QSID_MAIN_BOARD
    if (strncmp(desc.project_name, "quantumsid-web", sizeof desc.project_name) == 0) {
        return "This is firmware for the SID. This board is the main board";
    }
#else
    if (strncmp(desc.project_name, "quantumsid-main", sizeof desc.project_name) == 0) {
        return "This is firmware for the main board. This board is the SID unit";
    }
#endif
    if (strncmp(desc.project_name, esp_app_get_description()->project_name, sizeof desc.project_name) != 0) {
        return wrong;
    }
    return nullptr;
}

esp_err_t post_update(httpd_req_t *req)
{
    constexpr size_t kBlock = 4096;
    if (g_restart_at) {  // or it would write over the one that starts in a moment
        return refuse(req, "503 Service Unavailable", "An update was just installed and the board restarts. Try again in a minute");
    }
    const esp_partition_t *slot = esp_ota_get_next_update_partition(nullptr);
    if (!slot) {
        return bad_request(req, "This board has no room for an update");
    }
    const std::unique_ptr<uint8_t[]> block(new uint8_t[kBlock]);
    if (req->content_len < kBlock || req->content_len > slot->size) {
        return bad_request(req, "This is not firmware for this board");
    }
    if (!read_body(req, block.get(), kBlock)) {
        return ESP_FAIL;
    }
    if (const char *problem = check_image(block.get(), kBlock)) {
        return bad_request(req, problem);
    }
#ifndef QSID_MAIN_BOARD
    lengths::Hold hold;  // it writes to the same flash, and would be cut off by the restart
#endif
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
                                    ? "The file is damaged. The board keeps its present firmware"
                                    : "The update could not be written. The board keeps its present firmware");
    }
    ESP_LOGI(TAG, "update of %u bytes installed", unsigned(done));
    send_json(req, "{}");
#ifndef QSID_MAIN_BOARD
    hold.keep();
#endif
    g_restart_at = esp_timer_get_time() + 1000000;
    return ESP_OK;
}

// Routes ----------------------------------------------------------------------------

// Either answers the request itself or takes the parsed body and returns what is wrong
struct Route {
    const char *path;
    httpd_method_t method;
    esp_err_t (*answer)(httpd_req_t *);
    const char *(*change)(const cJSON *body);
};

const Route kRoutes[] = {
    {"/api/state", HTTP_GET, get_state, nullptr},
    {"/api/stats", HTTP_GET, get_stats, nullptr},
    {"/api/fields", HTTP_GET, get_fields, nullptr},
    {"/api/midi", HTTP_GET, get_midi, nullptr},
    {"/api/wifi", HTTP_GET, get_wifi, nullptr},
    {"/api/update", HTTP_POST, post_update, nullptr},
    {"/api/settings", HTTP_POST, nullptr, change_settings},
    {"/api/midi", HTTP_POST, nullptr, change_midi},
    {"/api/wifi", HTTP_POST, nullptr, change_wifi},
#ifdef QSID_MAIN_BOARD
    {"/api/unit", HTTP_GET, get_unit, nullptr},
    {"/api/unit/tunes", HTTP_GET, get_tunes, nullptr},
    {"/api/unit/lengths", HTTP_GET, get_lengths, nullptr},
    {"/api/loop", HTTP_GET, get_loop, nullptr},
    {"/api/loop", HTTP_POST, post_loop, nullptr},
    {"/api/loops", HTTP_POST, post_loops, nullptr},
    {"/api/patterns", HTTP_GET, get_patterns, nullptr},
    {"/api/song", HTTP_GET, get_scenes, nullptr},
    {"/api/song", HTTP_POST, post_song, nullptr},
    {"/api/song/load", HTTP_POST, post_song_load, nullptr},
    {"/api/song.mid", HTTP_GET, get_song, nullptr},
    {"/api/songs", HTTP_GET, get_songs, nullptr},
    {"/api/songs", HTTP_POST, post_songs, nullptr},
    {"/api/songs/file", HTTP_GET, get_songs_file, nullptr},
    {"/api/band", HTTP_POST, nullptr, change_band},
    {"/api/clock", HTTP_POST, nullptr, change_clock},
    {"/api/setups", HTTP_GET, get_setups, nullptr},
    {"/api/setups", HTTP_POST, nullptr, change_setups},
    {"/api/setup.txt", HTTP_GET, get_setup_text, nullptr},
    {"/api/setup", HTTP_POST, post_setup, nullptr},
#else
    {"/api/sound", HTTP_GET, get_sound, nullptr},
    {"/api/presets", HTTP_GET, get_presets, nullptr},
    {"/api/tunes", HTTP_GET, get_tunes, nullptr},
    {"/api/lengths", HTTP_GET, get_lengths, nullptr},
    {"/api/tunes", HTTP_POST, post_tune, nullptr},
    {"/api/tunes/edit", HTTP_POST, nullptr, edit_tunes},
    {"/api/player", HTTP_POST, nullptr, control_player},
    {"/api/sound", HTTP_POST, nullptr, change_sound},
    {"/api/band", HTTP_POST, nullptr, change_band},
#endif
    {"/*", HTTP_GET, get_file, nullptr},  // last, it matches everything
};

// An answer to somebody who has no business here. What they still send is not read: the
// connection is closed.
esp_err_t turn_away(httpd_req_t *req, const char *why)
{
    if (req->content_len) {
        httpd_resp_set_hdr(req, "Connection", "close");
    }
    const esp_err_t err = refuse(req, "403 Forbidden", why);
    return req->content_len ? ESP_FAIL : err;
}

// Phones open several connections to find out about a network, so they are asked to close them
esp_err_t send_portal(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Connection", "close");
    const esp_err_t err = httpd_resp_send(req, portal::kPage, HTTPD_RESP_USE_STRLEN);
    return req->content_len ? ESP_FAIL : err;
}

esp_err_t answer(httpd_req_t *req, const Route &route)
{
    if (route.answer) {
        return route.answer(req);
    }
    if (req->content_len == 0 || req->content_len > kMaxBody) {
        return bad_request(req, kNonsense);
    }
    const Buffer data = big_buffer(req->content_len);
    if (!data) {
        return refuse(req, "503 Service Unavailable", "The board is out of memory. Try again");
    }
    if (!read_body(req, data.get(), req->content_len)) {
        return ESP_FAIL;
    }
    const Parsed body = parse(data.get(), req->content_len);
    const char *problem = body ? route.change(body.get()) : kNonsense;
    return problem ? bad_request(req, problem) : send_json(req, "{}");
}

esp_err_t on_request(httpd_req_t *req)
{
    const AnswerLimit limit(kAnswerUs);  // from the first byte of the answer on
    const Route &route = *static_cast<const Route *>(req->user_ctx);
    switch (portal::visit(known_host(header(req, "Host")), route.method == HTTP_GET, on_hotspot(req))) {
    case portal::Visit::Page:
        break;
    case portal::Visit::Portal:
        return send_portal(req);
    case portal::Visit::Refuse:
        return turn_away(req, (std::string("Open this board by its address or as ") + wifi::kHostName + ".local").c_str());
    }
    // A form on another web site can send a POST here but cannot add a header to it
    if (route.method == HTTP_POST && httpd_req_get_hdr_value_len(req, "X-QuantumSID") == 0) {
        return turn_away(req, "This request did not come from the page");
    }
    // Nothing that the page asks for carries a body, and nobody needs to see this answer
    if (route.method == HTTP_GET && req->content_len) {
        httpd_resp_set_hdr(req, "Connection", "close");
        bad_request(req, kNonsense);
        return ESP_FAIL;
    }
    if (req->content_len > kMaxLeftover) {
        httpd_resp_set_hdr(req, "Connection", "close");  // too large for anything here, see read_leftover()
    }
    Patience &time = patience(httpd_req_to_sockfd(req));
    time.expect(esp_timer_get_time(), req->content_len);
    // What a phone asks by itself to test the network never gets here, so it is no use of the page
    g_answering = true;
    const bool done = answer(req, route) == ESP_OK && read_leftover(req);
    g_last_request = esp_timer_get_time();
    g_answering = false;
    if (!done) {
        return ESP_FAIL;
    }
    time.done();
    return ESP_OK;
}

void *json_alloc(size_t size) { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM); }

}  // namespace

AnswerLimit::AnswerLimit(int64_t ahead) : time_(answer_time())
{
    if (time_) {
        before_ = *time_;
        time_->begin(ahead);
    }
}

AnswerLimit::~AnswerLimit()
{
    if (time_) {
        *time_ = before_;
    }
}

bool start()
{
    cJSON_Hooks hooks = {json_alloc, heap_caps_free};
    cJSON_InitHooks(&hooks);  // the order of 2000 tunes takes 100 KB once it is parsed

    constexpr int kRouteCount = sizeof kRoutes / sizeof kRoutes[0];
    httpd_config_t conf = HTTPD_DEFAULT_CONFIG();
    conf.task_priority = kPrioWeb;
    conf.core_id = kCoreWeb;
    conf.stack_size = 10240;
    conf.max_open_sockets = 14;
    conf.max_uri_handlers = kRouteCount + 1;
    conf.max_resp_headers = 8;
    conf.lru_purge_enable = true;
    conf.recv_wait_timeout = 5;
    conf.send_wait_timeout = AnswerTime::kSendWait / 1000000;
    conf.keep_alive_enable = true;
    conf.keep_alive_idle = 10;
    conf.keep_alive_interval = 5;
    conf.keep_alive_count = 3;
    conf.open_fn = on_open;
    conf.close_fn = on_close;
    conf.uri_match_fn = httpd_uri_match_wildcard;
    esp_err_t err = httpd_start(&g_server, &conf);

    httpd_uri_t live = {};
    live.uri = "/ws";
    live.method = HTTP_GET;
    live.handler = on_live;
    live.is_websocket = true;
    if (err == ESP_OK) {
        err = httpd_register_uri_handler(g_server, &live);
    }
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
    esp_timer_handle_t timer = nullptr;
    esp_timer_create_args_t args = {};
    args.callback = ask_for_push;
    args.name = "push";
    args.skip_unhandled_events = true;
    if (err == ESP_OK) {
        err = esp_timer_create(&args, &timer);
    }
    if (err == ESP_OK) {
        err = esp_timer_start_periodic(timer, kPushMs * 1000);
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

void stats_json(Json &j)
{
    j.num("pages", g_pages).num("pagesMost", g_seen.pages).num("pagesRefused", g_seen.refused);
    j.num("sockets", g_sockets).num("socketsMost", g_seen.sockets);
}

PageUse use() { return {g_pages, g_answering, g_last_request}; }

bool restart_due()
{
    const int64_t at = g_restart_at;
    return at && esp_timer_get_time() >= at;
}

}  // namespace web
