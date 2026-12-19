/*
 * name_service.cpp
 * Description: answers mDNS questions for quantumsid.local, and DNS questions on the hotspot
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4 (lwip), wifi.h
 *
 * ESP-IDF 5 no longer ships an mDNS component and this build downloads nothing, so this
 * is the one answer that is needed: an A record for one name (RFC 6762). It does not
 * announce itself or look for name conflicts. Two boards on one network both answer.
 *
 * The DNS side makes the page open by itself, see portal.h. Its socket exists only while the
 * hotspot is up and is tied to it, so the home network never gets an answer from it.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "name_service.h"

#include <string.h>
#include <unistd.h>

#include <algorithm>

#include "board.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "portal.h"
#include "wifi.h"

namespace name_service {
namespace {

const char *TAG = "name";
constexpr uint16_t kPort = 5353;
constexpr uint16_t kDnsPort = 53;
constexpr uint16_t kTypeA = 1;
constexpr uint16_t kTypeAny = 255;

// "quantumsid.local" as DNS labels
uint8_t g_name[80];
size_t g_name_len = 0;

void add_label(const char *s)
{
    const size_t n = strlen(s);
    g_name[g_name_len++] = n;
    memcpy(g_name + g_name_len, s, n);
    g_name_len += n;
}

// True if the packet asks for our name. The packet can hold anything, so each step
// checks what is left of it.
bool is_for_us(const uint8_t *p, size_t len)
{
    if (len < 12 || (p[2] & 0x80)) {
        return false;  // too short, or an answer
    }
    const int questions = p[4] << 8 | p[5];
    size_t at = 12;
    for (int q = 0; q < questions && q < 32; q++) {
        bool same = true;
        size_t i = 0;
        for (;;) {
            if (at >= len) {
                return false;
            }
            const uint8_t n = p[at];
            if (n & 0xc0) {
                at += 2;  // compressed name, so a repeat of one we already looked at
                same = false;
                break;
            }
            if (at + 1 + n > len) {
                return false;
            }
            for (size_t k = 0; k <= n && same; k++, i++) {
                uint8_t c = p[at + k];
                if (k > 0 && c >= 'A' && c <= 'Z') {
                    c += 32;
                }
                same = i < g_name_len && c == g_name[i];
            }
            at += 1 + n;
            if (n == 0) {
                same = same && i == g_name_len;
                break;
            }
        }
        if (at + 4 > len) {
            return false;
        }
        const uint16_t type = p[at] << 8 | p[at + 1];
        const uint16_t cls = (p[at + 2] << 8 | p[at + 3]) & 0x7fff;
        at += 4;
        if (same && (type == kTypeA || type == kTypeAny) && (cls == 1 || cls == 255)) {
            return true;
        }
    }
    return false;
}

void answer(int sock, const uint8_t *query, const sockaddr_in &from, uint32_t ip)
{
    uint8_t out[128] = {};
    size_t n = 12;
    // A resolver that does not speak mDNS asks from another port and wants its own
    // question back
    const bool plain_dns = from.sin_port != htons(kPort);
    out[2] = 0x84;  // answer, authoritative
    out[7] = 1;     // one record
    if (plain_dns) {
        out[0] = query[0];
        out[1] = query[1];
        out[5] = 1;
        memcpy(out + n, g_name, g_name_len);
        n += g_name_len;
        const uint8_t q[4] = {0, kTypeA, 0, 1};
        memcpy(out + n, q, 4);
        n += 4;
    }
    memcpy(out + n, g_name, g_name_len);
    n += g_name_len;
    const uint8_t rr[10] = {0, kTypeA, uint8_t(plain_dns ? 0 : 0x80), 1,
                            0, 0,      0,                             uint8_t(plain_dns ? 10 : 120),
                            0, 4};
    memcpy(out + n, rr, 10);
    n += 10;
    memcpy(out + n, &ip, 4);
    n += 4;

    sockaddr_in to = from;
    if (!plain_dns) {
        to.sin_addr.s_addr = inet_addr("224.0.0.251");
        in_addr via = {};
        via.s_addr = ip;
        setsockopt(sock, IPPROTO_IP, IP_MULTICAST_IF, &via, sizeof via);
    }
    sendto(sock, out, n, 0, reinterpret_cast<sockaddr *>(&to), sizeof to);
}

void follow_address(int sock, uint32_t &joined, uint32_t now)
{
    if (joined == now) {
        return;
    }
    ip_mreq m = {};
    m.imr_multiaddr.s_addr = inet_addr("224.0.0.251");
    if (joined) {
        m.imr_interface.s_addr = joined;
        setsockopt(sock, IPPROTO_IP, IP_DROP_MEMBERSHIP, &m, sizeof m);
    }
    joined = now;
    if (now) {
        m.imr_interface.s_addr = now;
        if (setsockopt(sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof m) != 0) {
            joined = 0;  // interface not up yet, try again next round
        }
    }
}

int open_dns(uint32_t ip)
{
    const int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        return -1;
    }
    ifreq hotspot = {};
    sockaddr_in here = {};
    here.sin_family = AF_INET;
    here.sin_port = htons(kDnsPort);
    here.sin_addr.s_addr = ip;
    if (!wifi::hotspot_interface(hotspot.ifr_name) ||
        setsockopt(sock, SOL_SOCKET, SO_BINDTODEVICE, &hotspot, sizeof hotspot) != 0 ||
        bind(sock, reinterpret_cast<sockaddr *>(&here), sizeof here) != 0) {
        static bool told = false;
        if (!told) {
            told = true;
            ESP_LOGW(TAG, "the page may not open by itself on the hotspot");
        }
        close(sock);
        return -1;
    }
    return sock;
}

// The interface is a new one after each start of the hotspot, and needs a new socket
void follow_hotspot(int &sock, uint32_t &run, uint32_t ip)
{
    const uint32_t now = ip ? wifi::hotspot_run() : 0;
    if (run == now) {
        return;
    }
    if (sock >= 0) {
        close(sock);
    }
    sock = now ? open_dns(ip) : -1;
    run = sock >= 0 ? now : 0;  // after a failure it tries again next round
}

void answer_dns(int sock, uint8_t *buf, uint32_t ip)
{
    sockaddr_in from = {};
    socklen_t from_len = sizeof from;
    const int n = recvfrom(sock, buf, portal::kBufferSize, MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&from), &from_len);
    const size_t len = n > 0 ? portal::dns_reply(buf, n, ip, wifi::kHostName) : 0;
    if (len) {
        sendto(sock, buf, len, MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&from), from_len);
    }
}

void task(void *)
{
    const int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in any = {};
    any.sin_family = AF_INET;
    any.sin_port = htons(kPort);
    if (sock < 0 || bind(sock, reinterpret_cast<sockaddr *>(&any), sizeof any) != 0) {
        ESP_LOGW(TAG, "name service did not start, use the address instead");
        if (sock >= 0) {
            close(sock);
        }
        vTaskDelete(nullptr);
        return;
    }
    const uint8_t ttl = 255;
    setsockopt(sock, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);

    uint32_t in_home = 0, in_hotspot = 0, dns_run = 0;
    int dns = -1;
    static uint8_t buf[1472];
    static_assert(sizeof buf >= portal::kBufferSize);
    for (;;) {
        const wifi::Address home = wifi::home_address();
        const wifi::Address hotspot = wifi::hotspot_address();
        follow_address(sock, in_home, home.ip);
        follow_address(sock, in_hotspot, hotspot.ip);
        follow_hotspot(dns, dns_run, hotspot.ip);

        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(sock, &ready);
        if (dns >= 0) {
            FD_SET(dns, &ready);
        }
        timeval wait = {1, 0};
        const int any_ready = lwip_select(std::max(sock, dns) + 1, &ready, nullptr, nullptr, &wait);
        if (any_ready <= 0) {
            if (any_ready < 0) {
                vTaskDelay(pdMS_TO_TICKS(100));
            }
            continue;
        }
        if (dns >= 0 && FD_ISSET(dns, &ready)) {
            answer_dns(dns, buf, hotspot.ip);
        }
        if (!FD_ISSET(sock, &ready)) {
            continue;
        }

        sockaddr_in from = {};
        socklen_t from_len = sizeof from;
        const int n = recvfrom(sock, buf, sizeof buf, MSG_DONTWAIT, reinterpret_cast<sockaddr *>(&from), &from_len);
        if (n <= 0 || !is_for_us(buf, n)) {
            continue;
        }
        // Only answer someone on the same network, with this board's address on it
        for (const wifi::Address &a : {home, hotspot}) {
            if (a.ip && (from.sin_addr.s_addr & a.mask) == (a.ip & a.mask)) {
                answer(sock, buf, from, a.ip);
                break;
            }
        }
    }
}

}  // namespace

void start()
{
    add_label(wifi::kHostName);
    add_label("local");
    g_name[g_name_len++] = 0;
    xTaskCreatePinnedToCore(task, "name", 3584, nullptr, kPrioHouse, nullptr, kCoreWeb);
}

}  // namespace name_service
