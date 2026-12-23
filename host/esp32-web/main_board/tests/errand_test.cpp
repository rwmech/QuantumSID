/*
 * errand_test.cpp
 * Description: PC tests for errand.cpp: what the page gets of an instrument's answer
 * Status: complete
 * Required: errand_stub/, the http_parser of ESP-IDF, tests/test.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "errand.h"

#include <algorithm>
#include <string>

#include "errand_idf.h"
#include "test.h"
#include "web.h"

int64_t errand_time = 1000000;

namespace {

struct Idle {};  // thrown where the task would wait

int g_count = 0;
void (*g_task)(void *) = nullptr;

// The instrument, and what the page got
struct {
    bool there;
    std::string says;
    size_t at, piece;
    std::string status, type, body;
    bool ended, closed, complete;
    int open;
} g;

void ask(const std::string &says, bool there = true, size_t piece = 7)
{
    g = {};
    g.there = there;
    g.says = says;
    g.piece = piece;
    g.status = "200 OK";
    httpd_req_t req = {};
    CHECK(errand::start(&req, 0x0100a8c0, "/api/tunes"));
    try {
        g_task(nullptr);
    } catch (const Idle &) {
    }
    CHECK(g.complete);
    CHECK_EQ(g.open, 0);
}

}  // namespace

SemaphoreHandle_t xSemaphoreCreateCounting(int, int first)
{
    g_count = first;
    return &g_count;
}
int xSemaphoreTake(SemaphoreHandle_t s, int)
{
    if (*s == 0) {
        throw Idle();
    }
    return (*s)--;
}
int xSemaphoreGive(SemaphoreHandle_t s) { return ++*s; }
int xTaskCreatePinnedToCoreWithCaps(void (*task)(void *), const char *, uint32_t, void *, int, TaskHandle_t *, int, int)
{
    g_task = task;
    return pdPASS;
}

esp_err_t httpd_resp_set_status(httpd_req_t *, const char *status) { return g.status = status, ESP_OK; }
esp_err_t httpd_resp_set_type(httpd_req_t *, const char *type) { return g.type = type, ESP_OK; }
esp_err_t httpd_resp_set_hdr(httpd_req_t *, const char *, const char *) { return ESP_OK; }
esp_err_t httpd_resp_sendstr(httpd_req_t *, const char *text) { return g.body += text, g.ended = true, ESP_OK; }
esp_err_t httpd_resp_send_chunk(httpd_req_t *, const char *data, ssize_t len)
{
    g.ended = g.ended || len == 0;
    g.body.append(data ? data : "", static_cast<size_t>(len));
    return ESP_OK;
}
esp_err_t httpd_req_async_handler_begin(httpd_req_t *req, httpd_req_t **copy) { return *copy = req, ESP_OK; }
esp_err_t httpd_req_async_handler_complete(httpd_req_t *) { return g.complete = true, ESP_OK; }
int httpd_req_to_sockfd(httpd_req_t *) { return 5; }
esp_err_t httpd_sess_trigger_close(httpd_handle_t, int) { return g.closed = true, ESP_OK; }

int fake_socket() { return ++g.open; }
int fake_connect(uint32_t) { return g.there ? 0 : -1; }
ssize_t fake_send(const void *, size_t len) { return static_cast<ssize_t>(len); }
ssize_t fake_recv(void *data, size_t room)
{
    const size_t n = std::min({room, g.piece, g.says.size() - g.at});
    g.says.copy(static_cast<char *>(data), n, g.at);
    g.at += n;
    return static_cast<ssize_t>(n);
}
int fake_close(int) { return --g.open; }

namespace web {
AnswerLimit::AnswerLimit(int64_t) : time_(nullptr) {}
AnswerLimit::~AnswerLimit() {}
}  // namespace web

TEST(an_errand_brings_the_list)
{
    for (const size_t piece : {1, 7, 1000}) {
        ask("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nContent-Length: 12\r\n\r\n{\"tunes\":[]}", true, piece);
        CHECK(g.status == "200 OK" && g.type == "application/json" && g.body == "{\"tunes\":[]}");
        CHECK(g.ended && !g.closed);
    }
}

TEST(an_instrument_without_a_list_is_told_apart_from_a_silent_one)
{
    ask("HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\n\r\nNot Found");
    CHECK(g.status == "404 Not Found" && g.type == "application/json");
    CHECK(g.body == "{\"error\":\"This instrument cannot list its tunes\"}");  // and nothing of its own answer
    CHECK(g.ended && !g.closed);
    const std::string silent = "{\"error\":\"The instrument does not answer\"}";
    ask("HTTP/1.1 500 Internal Server Error\r\nContent-Length: 0\r\n\r\n");
    CHECK(g.status == "502 Bad Gateway" && g.body == silent);
    ask("");
    CHECK(g.status == "502 Bad Gateway" && g.body == silent);
    ask("", false);
    CHECK(g.status == "502 Bad Gateway" && g.body == silent);
}

TEST(half_a_list_does_not_pass_for_all_of_it)
{
    ask("HTTP/1.1 200 OK\r\nContent-Length: 12\r\n\r\n{\"tun");
    CHECK(!g.ended && g.closed);
}
