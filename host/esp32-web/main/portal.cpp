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

#include <algorithm>

namespace portal {
namespace {

constexpr size_t kHeader = 12;
constexpr size_t kMaxLabel = 63;  // RFC 1035 2.3.4
constexpr size_t kMaxName = 255;
constexpr uint8_t kPointer = 0xc0;
constexpr int kMostQuestions = 32;
constexpr uint16_t kTypeA = 1;
constexpr uint16_t kTypeAny = 255;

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

// The same for a name in mDNS, which may go on at an earlier place of the packet, RFC 1035 4.1.4.
// Every jump goes further back than the one before, so it can not run in circles.
size_t name_end(const uint8_t *msg, size_t len, size_t at)
{
    size_t end = 0, part = at, size = 0;
    while (at < len && msg[at] != 0) {
        if (msg[at] <= kMaxLabel) {
            size += 1 + msg[at];
            at += 1 + msg[at];
            if (size >= kMaxName) {
                return 0;
            }
            continue;
        }
        if (msg[at] < kPointer || at + 2 > len) {
            return 0;
        }
        end = end ? end : at + 2;
        at = get16(msg + at) & 0x3fff;
        if (at < kHeader || at >= part) {
            return 0;
        }
        part = at;
    }
    return at >= len ? 0 : end ? end : at + 1;
}

// The label at p, or the one that a pointer there leads to
const uint8_t *label(const uint8_t *msg, const uint8_t *p)
{
    while (*p >= kPointer) {
        p = msg + (get16(p) & 0x3fff);
    }
    return p;
}

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

bool same(const char *a, const char *b, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        if (lower(a[i]) != b[i]) {
            return false;
        }
    }
    return true;
}

// What can follow the board's own name. No outside site can own these.
const char *const kEnds[] = {"",          ".local",     ".lan",       ".home",
                             ".internal", ".home.arpa", ".fritz.box", ".localdomain"};

// The names devices ask for to find out about a network, and that serve nothing else. Where
// each comes from is in README.md, under "Names the hotspot answers".
// Left out on purpose, because a PC may want the real one through its other network at the
// same time: www.google.com, play.googleapis.com, www.gstatic.com, clients3.google.com and
// www.apple.com. And dns.msftncsi.com: Windows expects one fixed address for it, so ours would
// be wrong and the right one would claim internet.
const char *const kProbes[] = {
    "captive.apple.com",
    "connectivitycheck.gstatic.com",  // Android, Samsung included
    "connectivitycheck.android.com",
    "connectivitycheck.grapheneos.network",
    "connect.rom.miui.com",
    "www.msftconnecttest.com",
    "www.msftncsi.com",
    "detectportal.firefox.com",
    "firefox-portal-detection.com",
    "nmcheck.gnome.org",
    "networkcheck.kde.org",
    "connectivity-check.ubuntu.com",
    "network-test.debian.org",
};

// True if the name at p is a and b in one, whatever the case. question_end or name_end
// has checked it.
bool is_name(const uint8_t *msg, const uint8_t *p, const char *a, const char *b)
{
    const size_t first = strlen(a), all = first + strlen(b);
    const auto wanted = [&](size_t i) { return i < first ? a[i] : b[i - first]; };
    size_t at = 0;
    for (p = label(msg, p); *p != 0; p = label(msg, p + 1 + *p)) {
        if (at > 0 && (at >= all || wanted(at++) != '.')) {
            return false;
        }
        for (size_t i = 1; i <= *p; i++, at++) {
            // A dot inside a label is not the one between two
            if (at >= all || p[i] == '.' || lower(static_cast<char>(p[i])) != wanted(at)) {
                return false;
            }
        }
    }
    return at == all;
}

bool is_ours(const uint8_t *msg, const char *own_name)
{
    const uint8_t *name = msg + kHeader;
    for (const char *probe : kProbes) {
        if (is_name(msg, name, probe, "")) {
            return true;
        }
    }
    for (const char *end : kEnds) {
        if (is_name(msg, name, own_name, end)) {
            return true;
        }
    }
    return false;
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

size_t dns_reply(uint8_t *msg, size_t len, uint32_t ip, const char *own_name, const char *other_name)
{
    if (len < kHeader || len > kMaxQuery) {
        return 0;
    }
    const uint16_t flags = get16(msg + 2);
    if ((flags & 0xf800) != 0 || get16(msg + 4) != 1) {
        return 0;  // an answer, something else than a question, or not exactly one
    }
    const size_t end = question_end(msg, len);
    if (end == 0) {
        return 0;  // damaged
    }
    const bool known = is_ours(msg, own_name) || (other_name && is_ours(msg, other_name));
    const bool ours = get16(msg + end - 2) == 1 && known;
    const bool address = ours && get16(msg + end - 4) == 1;
    // An answer, from the one who knows, or REFUSED: "ask somebody else"
    put16(msg + 2, (ours ? 0x8400 : 0x8005) | (flags & 0x0100));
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

int asked_for(const uint8_t *msg, size_t len, const char *const *names, int count)
{
    if (len < kHeader || (msg[2] & 0x80)) {
        return -1;  // too short, or an answer
    }
    const int questions = std::min<int>(get16(msg + 4), kMostQuestions);
    size_t at = kHeader;
    for (int q = 0; q < questions; q++) {
        const size_t name = at;
        at = name_end(msg, len, at);
        if (at == 0 || at + 4 > len) {
            return -1;
        }
        const uint16_t type = get16(msg + at), net = get16(msg + at + 2) & 0x7fff;
        at += 4;
        if ((type != kTypeA && type != kTypeAny) || (net != 1 && net != 255)) {
            continue;
        }
        for (int i = 0; i < count; i++) {
            if (is_name(msg, msg + name, names[i], ".local")) {
                return i;
            }
        }
    }
    return -1;
}

bool host_ok(const std::string &host, const char *own_name)
{
    const std::string name = host.substr(0, host.find(':'));
    const size_t own = strlen(own_name);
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
