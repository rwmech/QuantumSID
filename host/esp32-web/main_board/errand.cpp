/*
 * errand.cpp
 * Description: see errand.h
 * Status: complete, not yet run on hardware
 * Required: board.h, timing.h, turns.h, util.h, web.h, ESP-IDF 5.4 (http_parser, lwip, esp_http_server,
 *           FreeRTOS)
 *
 * A unit is not trusted: its answer goes to the page as JSON whatever it calls itself, and how
 * much it may send and how long it may take have a limit. Not esp_http_client: that brings all
 * of TLS with it, 100 KB, also for plain HTTP.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "errand.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include <algorithm>

#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "http_parser.h"
#include "lwip/sockets.h"
#include "timing.h"
#include "turns.h"
#include "util.h"
#include "web.h"

namespace errand {
namespace {

constexpr char TAG[] = "errand";
constexpr int kMost = 1024 * 1024;        // bytes. The list of 2000 tunes is about half of that
// us. All of it keeps to a Pace (timing.h) with this ahead, so a slow phone gets a long list
constexpr int64_t kLongest = kAnswerUs;
constexpr int64_t kSilent = 4000000;      // us without a word
constexpr int kTasks = 2;                 // each has a socket open, and the web server leaves room for two
constexpr int kWaiting = 6;               // with those that are being worked on

struct Errand {
    httpd_req_t *req;
    const char *path;
};

Lock g_lock;
Turns<Errand, kWaiting> g_turns;  // by the address of the unit
SemaphoreHandle_t g_more = nullptr;

// What one task works with
struct Room {
    char data[1460];
    http_parser parser;
};

void failed(httpd_req_t *req)
{
    httpd_resp_set_status(req, "502 Bad Gateway");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"error\":\"The instrument does not answer\"}");
}

// It answers, but has no such list: firmware that does not know it, or an instrument of somebody
// else that says it plays tunes. Said once, so that the page does not ask again by itself
void missing(httpd_req_t *req)
{
    httpd_resp_set_status(req, "404 Not Found");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"error\":\"This instrument cannot list its tunes\"}");
}

// What has come of the answer so far
struct Answer {
    httpd_req_t *req;
    int all;
    bool begun;  // the page is getting it
    bool done;
    bool missing;  // the instrument has nothing at that address
};

int on_headers(http_parser *p)
{
    Answer &a = *static_cast<Answer *>(p->data);
    if (p->status_code != 200) {
        a.missing = p->status_code == 404;
        return -1;
    }
    httpd_resp_set_type(a.req, "application/json");
    httpd_resp_set_hdr(a.req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(a.req, "X-Content-Type-Options", "nosniff");
    a.begun = true;
    return 0;
}

int on_body(http_parser *p, const char *at, size_t len)
{
    Answer &a = *static_cast<Answer *>(p->data);
    a.all += static_cast<int>(len);
    // A chunk of nothing would be the end of the answer
    return a.all > kMost || (len && httpd_resp_send_chunk(a.req, at, static_cast<ssize_t>(len)) != ESP_OK) ? -1 : 0;
}

int on_end(http_parser *p)
{
    static_cast<Answer *>(p->data)->done = true;
    return 0;
}

// Until then, but not longer than it may be silent. Never 0, which would be for ever
timeval left(int64_t until)
{
    const int64_t us = std::clamp<int64_t>(until - esp_timer_get_time(), 1000, kSilent);
    return {static_cast<time_t>(us / 1000000), static_cast<suseconds_t>(us % 1000000)};
}

int call(uint32_t ip, int64_t until)
{
    const int s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s < 0) {
        return -1;
    }
    sockaddr_in to = {};
    to.sin_family = AF_INET;
    to.sin_port = htons(80);
    to.sin_addr.s_addr = ip;
    fcntl(s, F_SETFL, O_NONBLOCK);  // connect() has no other limit of time
    timeval wait = left(until);
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    int problem = 0;
    socklen_t size = sizeof problem;
    const bool ok = (connect(s, reinterpret_cast<sockaddr *>(&to), sizeof to) == 0 || errno == EINPROGRESS) &&
                    select(s + 1, nullptr, &set, nullptr, &wait) == 1 &&
                    getsockopt(s, SOL_SOCKET, SO_ERROR, &problem, &size) == 0 && problem == 0;
    if (!ok) {
        close(s);
        return -1;
    }
    fcntl(s, F_SETFL, 0);
    wait = left(until);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
    return s;
}

void pass_on(const Errand &e, uint32_t ip, const char *host, Answer &a, Room &room)
{
    auto &[data, parser] = room;
    http_parser_settings on;
    http_parser_settings_init(&on);
    on.on_headers_complete = on_headers;
    on.on_body = on_body;
    on.on_message_complete = on_end;
    http_parser_init(&parser, HTTP_RESPONSE);
    parser.data = &a;

    // What comes in goes out to the page at once, so the slower of the two sets the pace
    Pace pace;
    int64_t now = esp_timer_get_time();
    pace.begin(now, kLongest);
    const int s = call(ip, now + kLongest);
    if (s < 0) {
        return;
    }
    const int len = snprintf(data, sizeof data, "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", e.path, host);
    int n = send(s, data, static_cast<size_t>(len), 0) == len ? 1 : 0;
    while (n > 0 && !a.done && pace.left(now = esp_timer_get_time()) > 0) {
        const timeval wait = left(now + pace.left(now));
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
        n = recv(s, data, sizeof data, 0);
        // The end of the connection is not told to the parser: an answer says itself how long it is
        if (n > 0 && http_parser_execute(&parser, &on, data, static_cast<size_t>(n)) != static_cast<size_t>(n)) {
            break;
        }
        if (n > 0) {
            pace.went(esp_timer_get_time(), static_cast<size_t>(n));
        }
    }
    close(s);
}

void run(const Errand &e, uint32_t ip, Room &room)
{
    char host[16];
    const uint8_t *const b = reinterpret_cast<const uint8_t *>(&ip);
    snprintf(host, sizeof host, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    Answer a = {e.req, 0, false, false, false};
    // This task sends to the page, with a clock of its own, see AnswerClocks in timing.h
    const web::AnswerLimit limit(kAnswerUs);
    pass_on(e, ip, host, a, room);
    bool whole = true;
    if (!a.begun) {
        (a.missing ? missing : failed)(e.req);
    } else {
        whole = a.done && httpd_resp_send_chunk(e.req, nullptr, 0) == ESP_OK;
    }
    const httpd_handle_t server = e.req->handle;
    const int fd = httpd_req_to_sockfd(e.req);
    httpd_req_async_handler_complete(e.req);
    if (!whole) {  // the connection is closed, so that the page does not take it for all there is
        ESP_LOGW(TAG, "%s of %s came only in part", e.path, host);
        httpd_sess_trigger_close(server, fd);
    }
}

bool next(uint32_t &ip, Errand &e)
{
    Guard g(g_lock);
    return g_turns.next(ip, e);
}

// The room is on the stack once, at the start of a task that is made for it
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wframe-larger-than="
void task(void *)
{
    Room room;
    Errand e;
    for (uint32_t ip;;) {
        xSemaphoreTake(g_more, portMAX_DELAY);
        // Also those that came meanwhile for the same unit, which the other task has left alone
        while (next(ip, e)) {
            run(e, ip, room);
            Guard g(g_lock);
            g_turns.done(ip);
        }
    }
}
#pragma GCC diagnostic pop

// The first time only. The stack can be in the external memory: nothing here writes to the flash
bool ready()
{
    static int tasks = 0;
    if (!g_more) {
        g_more = xSemaphoreCreateCounting(kWaiting, 0);
    }
    // Each with a name of its own, as stats.cpp finds their stacks by it
    static const char *const kNames[kTasks] = {"errand", "errand2"};
    while (g_more && tasks < kTasks &&
           xTaskCreatePinnedToCoreWithCaps(task, kNames[tasks], 10240, nullptr, kPrioHouse, nullptr, kCoreWeb,
                                           MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS) {
        tasks++;
    }
    return tasks > 0;
}

}  // namespace

bool start(httpd_req_t *req, uint32_t ip, const char *path)
{
    Errand e = {nullptr, path};
    if (!ready() || httpd_req_async_handler_begin(req, &e.req) != ESP_OK) {
        return false;
    }
    bool added;
    {
        Guard g(g_lock);
        added = g_turns.add(ip, e);
    }
    if (!added) {
        httpd_req_async_handler_complete(e.req);
        return false;
    }
    xSemaphoreGive(g_more);
    return true;
}

}  // namespace errand
