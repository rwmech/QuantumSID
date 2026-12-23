/*
 * text.h
 * Description: JSON writer and text clean-up
 * Status: complete
 * Required: none. No ESP-IDF, so that the PC can test what uses it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <utility>

// Appends JSON to a string. Quotes, backslashes and control characters are escaped here, and
// bytes that are not valid UTF-8 are left out: a browser ends the live connection at the first
// one. For text in another encoding see latin1_to_utf8.
class Json {
public:
    Json &obj(const char *key = nullptr) { return open(key, '{'); }
    Json &arr(const char *key = nullptr) { return open(key, '['); }
    Json &end_obj() { return close('}'); }
    Json &end_arr() { return close(']'); }
    Json &num(const char *key, long long v);
    Json &num(long long v) { return num(nullptr, v); }
    Json &flag(const char *key, bool v);
    Json &null(const char *key);
    Json &str(const char *key, const char *v);
    Json &str(const char *key, const std::string &v) { return str(key, v.c_str()); }
    Json &str(const std::string &v) { return str(nullptr, v.c_str()); }
    const std::string &text() const { return out_; }
    std::string take() { return std::move(out_); }
    size_t size() const { return out_.size(); }
    void clear() { out_.clear(); }

private:
    Json &open(const char *key, char c);
    Json &close(char c);
    void lead(const char *key);
    void quote(const char *s);
    std::string out_;
    bool comma_ = false;
};

// A .sid text field: up to len bytes of Latin-1, not always terminated.
std::string latin1_to_utf8(const uint8_t *p, size_t len);

// Drops bytes that are not valid UTF-8 and control characters, trims spaces at both
// ends and cuts at max_bytes on a character boundary.
std::string clean_utf8(const char *s, size_t max_bytes);

// Percent-decodes a URL query value.
std::string url_decode(const char *s);
