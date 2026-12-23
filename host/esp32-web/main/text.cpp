/*
 * text.cpp
 * Description: JSON writer and text clean-up
 * Status: complete
 * Required: none. No ESP-IDF, so that the PC can test what uses it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "text.h"

#include <stdio.h>
#include <string.h>

// Length of the valid UTF-8 sequence at p, or 0. Rejects overlong forms, surrogates
// and anything past U+10FFFF.
static size_t utf8_len(const uint8_t *p, const uint8_t *end)
{
    const uint8_t c = *p;
    size_t n;
    uint32_t v;
    if (c < 0x80) {
        return 1;
    } else if (c >= 0xc2 && c <= 0xdf) {
        n = 2;
        v = c & 0x1f;
    } else if ((c & 0xf0) == 0xe0) {
        n = 3;
        v = c & 0x0f;
    } else if (c >= 0xf0 && c <= 0xf4) {
        n = 4;
        v = c & 0x07;
    } else {
        return 0;
    }
    if (static_cast<size_t>(end - p) < n) {
        return 0;
    }
    for (size_t i = 1; i < n; i++) {
        if ((p[i] & 0xc0) != 0x80) {
            return 0;
        }
        v = (v << 6) | (p[i] & 0x3f);
    }
    if ((n == 3 && (v < 0x800 || (v >= 0xd800 && v <= 0xdfff))) ||
        (n == 4 && (v < 0x10000 || v > 0x10ffff))) {
        return 0;
    }
    return n;
}

void Json::lead(const char *key)
{
    if (comma_) {
        out_ += ',';
    }
    comma_ = false;
    if (key) {
        quote(key);
        out_ += ':';
    }
}

Json &Json::open(const char *key, char c)
{
    lead(key);
    out_ += c;
    return *this;
}

Json &Json::close(char c)
{
    out_ += c;
    comma_ = true;
    return *this;
}

Json &Json::num(const char *key, long long v)
{
    lead(key);
    char buf[24];
    snprintf(buf, sizeof buf, "%lld", v);
    out_ += buf;
    comma_ = true;
    return *this;
}

Json &Json::flag(const char *key, bool v)
{
    lead(key);
    out_ += v ? "true" : "false";
    comma_ = true;
    return *this;
}

Json &Json::null(const char *key)
{
    lead(key);
    out_ += "null";
    comma_ = true;
    return *this;
}

Json &Json::str(const char *key, const char *v)
{
    lead(key);
    quote(v ? v : "");
    comma_ = true;
    return *this;
}

void Json::quote(const char *s)
{
    out_ += '"';
    const uint8_t *const end = reinterpret_cast<const uint8_t *>(s) + strlen(s);
    for (; *s; s++) {
        const uint8_t c = static_cast<uint8_t>(*s);
        if (c >= 0x80) {
            const size_t n = utf8_len(reinterpret_cast<const uint8_t *>(s), end);
            if (n) {
                out_.append(s, n);
                s += n - 1;
            }
        } else if (c == '"' || c == '\\') {
            out_ += '\\';
            out_ += *s;
        } else if (c < 0x20 || c == 0x7f) {
            char buf[8];
            snprintf(buf, sizeof buf, "\\u%04x", c);
            out_ += buf;
        } else {
            out_ += *s;
        }
    }
    out_ += '"';
}

std::string latin1_to_utf8(const uint8_t *p, size_t len)
{
    std::string s;
    for (size_t i = 0; i < len && p[i]; i++) {
        const uint8_t c = p[i];
        if (c < 0x20 || (c >= 0x7f && c < 0xa0)) {
            s += ' ';
        } else if (c < 0x80) {
            s += static_cast<char>(c);
        } else {
            s += static_cast<char>(0xc0 | (c >> 6));
            s += static_cast<char>(0x80 | (c & 0x3f));
        }
    }
    while (!s.empty() && s.back() == ' ') {
        s.pop_back();
    }
    return s;
}

std::string clean_utf8(const char *s, size_t max_bytes)
{
    std::string out;
    const uint8_t *p = reinterpret_cast<const uint8_t *>(s);
    const uint8_t *end = p + strlen(s);
    while (p < end) {
        const size_t n = utf8_len(p, end);
        if (n == 0) {
            p++;
            continue;
        }
        const bool c1 = n == 2 && p[0] == 0xc2 && p[1] < 0xa0;
        if ((n == 1 && (*p < 0x20 || *p == 0x7f)) || c1) {
            p += n;
            continue;
        }
        if (n == 1 && *p == ' ' && out.empty()) {
            p++;
            continue;
        }
        if (out.size() + n > max_bytes) {
            break;
        }
        out.append(reinterpret_cast<const char *>(p), n);
        p += n;
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string url_decode(const char *s)
{
    std::string out;
    while (*s) {
        if (*s == '%') {
            const int hi = hex_digit(s[1]);
            const int lo = hi < 0 ? -1 : hex_digit(s[2]);
            if (lo >= 0) {
                const char c = static_cast<char>(hi * 16 + lo);
                if (c != 0) {
                    out += c;
                }
                s += 3;
                continue;
            }
        }
        out += *s == '+' ? ' ' : *s;
        s++;
    }
    return out;
}
