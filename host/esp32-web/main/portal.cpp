/*
 * portal.cpp
 * Description: what makes the page open by itself on the hotspot: DNS answers, and who gets the portal page
 * Status: complete, not yet tried with real phones
 * Required: none. No ESP-IDF, so that the PC can test it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "portal.h"

#include <string.h>

namespace portal {
namespace {

constexpr size_t kHeader = 12;
constexpr size_t kMaxLabel = 63;  // RFC 1035 2.3.4
constexpr size_t kMaxName = 255;

uint16_t get16(const uint8_t *p) { return static_cast<uint16_t>(p[0] << 8 | p[1]); }

void put16(uint8_t *p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v >> 8);
    p[1] = static_cast<uint8_t>(v);
}

// Where the one question ends, or 0 if it is damaged. Every step goes forward. A pointer to
// another place has no business in a question, so there is nothing to follow in circles.
size_t question_end(const uint8_t *msg, size_t len)
{
    size_t at = kHeader;
    while (at < len && msg[at] != 0) {
        if (msg[at] > kMaxLabel) {
            return 0;
        }
        at += 1 + msg[at];
        if (at - kHeader >= kMaxName) {
            return 0;
        }
    }
    at += 1 + 4;  // the end of the name, type and class
    return at <= len ? at : 0;
}

bool same(const char *a, const char *b, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        const char c = a[i] >= 'A' && a[i] <= 'Z' ? static_cast<char>(a[i] + 32) : a[i];
        if (c != b[i]) {
            return false;
        }
    }
    return true;
}

bool is_ipv4(const std::string &s)
{
    int parts = 1, digits = 0, value = 0;
    for (const char c : s) {
        if (c == '.' && digits > 0) {
            parts++;
            digits = value = 0;
        } else if (c >= '0' && c <= '9' && digits < 3) {
            digits++;
            value = value * 10 + (c - '0');
        } else {
            return false;
        }
        if (value > 255) {
            return false;
        }
    }
    return parts == 4 && digits > 0;
}

}  // namespace

size_t dns_reply(uint8_t *msg, size_t len, uint32_t ip)
{
    if (len < kHeader || len > kMaxQuery) {
        return 0;
    }
    const uint16_t flags = get16(msg + 2);
    if ((flags & 0xf800) != 0 || get16(msg + 4) != 1) {
        return 0;  // an answer, something else than a question, or not exactly one
    }
    const size_t end = question_end(msg, len);
    if (end == 0 || get16(msg + end - 2) != 1) {
        return 0;  // damaged, or not about the internet
    }
    const bool address = get16(msg + end - 4) == 1;
    put16(msg + 2, 0x8400 | (flags & 0x0100));  // an answer, from the one who knows
    put16(msg + 6, address ? 1 : 0);
    put16(msg + 8, 0);
    put16(msg + 10, 0);
    if (!address) {
        return end;
    }
    // The name is the one in the question. It may be kept for 0 seconds, or the phone would
    // look for web sites on this board after it has left.
    const uint8_t record[12] = {0xc0, kHeader, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4};
    memcpy(msg + end, record, sizeof record);
    memcpy(msg + end + sizeof record, &ip, 4);
    return end + kAnswerSize;
}

bool host_ok(const std::string &host, const char *own_name)
{
    const std::string name = host.substr(0, host.find(':'));
    const size_t own = strlen(own_name);
    static const char *const kEnds[] = {"",          ".local",     ".lan",       ".home",
                                        ".internal", ".home.arpa", ".fritz.box", ".localdomain"};
    for (const char *end : kEnds) {
        if (name.size() == own + strlen(end) && same(name.c_str(), own_name, own) &&
            same(name.c_str() + own, end, strlen(end))) {
            return true;
        }
    }
    return is_ipv4(name);
}

Visit visit(bool host_is_ok, bool is_get, bool on_hotspot)
{
    if (host_is_ok) {
        return Visit::Page;
    }
    return is_get && on_hotspot ? Visit::Portal : Visit::Refuse;
}

const char kPage[] =
    "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
    "<meta http-equiv=\"refresh\" content=\"0;url=http://192.168.4.1/\"><title>QuantumSID</title></head>"
    "<body style=\"margin:0;padding:40px 24px;background:#0d0b0a;color:#dad1c6;font:18px sans-serif\">"
    "<p>This is the network of a QuantumSID board.</p>"
    "<p><a href=\"http://192.168.4.1/\" style=\"color:#ff8526\">Open its page</a></p></body></html>";

}  // namespace portal
