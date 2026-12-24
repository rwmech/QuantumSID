/*
 * errand_idf.h
 * Description: what errand.cpp needs of ESP-IDF, for the PC. The other headers here lead to it
 * Status: complete
 * Required: errand_test.cpp, which has what is only declared here
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

using esp_err_t = int;
constexpr esp_err_t ESP_OK = 0;
extern int64_t errand_time;
inline int64_t esp_timer_get_time() { return errand_time; }
#define ESP_LOGW(tag, ...) ((void)(tag))

struct Lock {};
struct Guard {
    explicit Guard(Lock &) {}
    ~Guard() {}
};
constexpr int kPrioHouse = 3, kCoreWeb = 0;

using SemaphoreHandle_t = int *;
using TaskHandle_t = void *;
constexpr int portMAX_DELAY = -1, pdPASS = 1, MALLOC_CAP_SPIRAM = 1, MALLOC_CAP_8BIT = 2;
SemaphoreHandle_t xSemaphoreCreateCounting(int most, int first);
int xSemaphoreTake(SemaphoreHandle_t s, int ticks);
int xSemaphoreGive(SemaphoreHandle_t s);
int xTaskCreatePinnedToCoreWithCaps(void (*task)(void *), const char *name, uint32_t stack, void *with, int priority,
                                    TaskHandle_t *handle, int core, int caps);

using httpd_handle_t = void *;
struct httpd_req_t {
    httpd_handle_t handle;
};
esp_err_t httpd_resp_set_status(httpd_req_t *req, const char *status);
esp_err_t httpd_resp_set_type(httpd_req_t *req, const char *type);
esp_err_t httpd_resp_set_hdr(httpd_req_t *req, const char *name, const char *value);
esp_err_t httpd_resp_sendstr(httpd_req_t *req, const char *text);
esp_err_t httpd_resp_send_chunk(httpd_req_t *req, const char *data, ssize_t len);
esp_err_t httpd_req_async_handler_begin(httpd_req_t *req, httpd_req_t **copy);
esp_err_t httpd_req_async_handler_complete(httpd_req_t *req);
int httpd_req_to_sockfd(httpd_req_t *req);
esp_err_t httpd_sess_trigger_close(httpd_handle_t server, int fd);
