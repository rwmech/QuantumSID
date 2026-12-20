/*
 * errand.cpp
 * Description: see errand.h
 * Status: complete, not yet run on hardware
 * Required: board.h, ESP-IDF 5.4 (http_parser, lwip, esp_http_server, FreeRTOS)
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

#include "board.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "http_parser.h"
#include "lwip/sockets.h"

namespace errand {
namespace {

constexpr char TAG[] = "errand";
constexpr int kMost = 1024 * 1024;        // bytes. The list of 2000 tunes is about half of that
constexpr int64_t kLongest = 20000000;    // us, for all of it
constexpr int kSilent = 4;                // s without a word
constexpr int kWaiting = 3;

struct Errand {
    httpd_req_t *req;
    uint32_t ip;
    const char *path;
};

QueueHandle_t g_queue = nullptr;

void failed(httpd_req_t *req)
{
    httpd_resp_set_status(req, "502 Bad Gateway");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"error\":\"The instrument does not answer\"}");
}

// What has come of the answer so far
struct Answer {
    httpd_req_t *req;
    int all;
    bool begun;  // the page is getting it
    bool done;
};

int on_headers(http_parser *p)
{
    Answer &a = *static_cast<Answer *>(p->data);
    if (p->status_code != 200) {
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

int call(uint32_t ip)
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
    timeval wait = {kSilent, 0};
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
    wait = {kSilent, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
    return s;
}

void pass_on(const Errand &e, const char *host, Answer &a)
{
    static char data[1460];
    static http_parser parser;
    http_parser_settings on;
    http_parser_settings_init(&on);
    on.on_headers_complete = on_headers;
    on.on_body = on_body;
    on.on_message_complete = on_end;
    http_parser_init(&parser, HTTP_RESPONSE);
    parser.data = &a;

    const int64_t until = esp_timer_get_time() + kLongest;
    const int s = call(e.ip);
    if (s < 0) {
        return;
    }
    const int len = snprintf(data, sizeof data, "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n", e.path, host);
    int n = send(s, data, static_cast<size_t>(len), 0) == len ? 1 : 0;
    while (n > 0 && !a.done && esp_timer_get_time() < until) {
        n = recv(s, data, sizeof data, 0);
        // The end of the connection is not told to the parser: an answer says itself how long it is
        if (n > 0 && http_parser_execute(&parser, &on, data, static_cast<size_t>(n)) != static_cast<size_t>(n)) {
            break;
        }
    }
    close(s);
}

void run(const Errand &e)
{
    char host[16];
    const uint8_t *const b = reinterpret_cast<const uint8_t *>(&e.ip);
    snprintf(host, sizeof host, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    Answer a = {e.req, 0, false, false};
    pass_on(e, host, a);
    bool whole = true;
    if (!a.begun) {
        failed(e.req);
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

void task(void *)
{
    for (Errand e;;) {
        if (xQueueReceive(g_queue, &e, portMAX_DELAY) == pdTRUE) {
            run(e);
        }
    }
}

// The first time only. The stack can be in the external memory: nothing here writes to the flash
bool ready()
{
    static bool runs = false;
    if (!g_queue) {
        g_queue = xQueueCreate(kWaiting, sizeof(Errand));
    }
    if (!runs && g_queue) {
        runs = xTaskCreatePinnedToCoreWithCaps(task, "errand", 8192, nullptr, kPrioHouse, nullptr, kCoreWeb,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) == pdPASS;
    }
    return runs;
}

}  // namespace

bool start(httpd_req_t *req, uint32_t ip, const char *path)
{
    if (!ready() || uxQueueSpacesAvailable(g_queue) == 0) {
        return false;
    }
    Errand e = {nullptr, ip, path};
    if (httpd_req_async_handler_begin(req, &e.req) != ESP_OK) {
        return false;
    }
    if (xQueueSend(g_queue, &e, 0) != pdTRUE) {  // only the web server puts something in, so there was room
        httpd_req_async_handler_complete(e.req);
        return false;
    }
    return true;
}

}  // namespace errand
