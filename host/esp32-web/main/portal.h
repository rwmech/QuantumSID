/*
 * portal.h
 * Description: what makes the page open by itself on the hotspot: DNS answers, and who gets the portal page
 * Status: complete, not yet tried with real phones
 * Required: none. No ESP-IDF, so that the PC can test it
 *
 * A phone that joins a network asks for a page it knows. On the hotspot the names of these
 * pages lead to this board, and the page that comes back is not the expected one, so the phone
 * offers to sign in and opens it. All other names are refused: a PC may have the internet on
 * another adapter, asks on both, and must not take this board for a web site.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

namespace portal {

constexpr size_t kMaxQuery = 512;  // a DNS message over UDP, RFC 1035 4.2.1
constexpr size_t kAnswerSize = 16;
constexpr size_t kBufferSize = kMaxQuery + kAnswerSize;

// Turns the question in msg into its answer, in the same place, and returns the length of
// that. 0 if it gets none. msg must have room for kBufferSize bytes. ip is in network byte
// order. The names devices test a network with and own_name, as in host_ok, get that address.
// Other types of question about them get an empty answer, so that the phone does not wait.
// Any other name gets REFUSED.
// other_name is a second one that counts like own_name.
size_t dns_reply(uint8_t *msg, size_t len, uint32_t ip, const char *own_name, const char *other_name = nullptr);

// For mDNS, RFC 6762: which of these names a packet asks the address of, with ".local" behind it.
// -1 for none.
int asked_for(const uint8_t *msg, size_t len, const char *const *names, int count);

// A web site elsewhere can point its own name at this board's address and so get past the
// browser's same-origin rule. True for the names no outside site can own: an IPv4 address,
// or own_name alone or with an ending that is only used at home.
bool host_ok(const std::string &host, const char *own_name);

enum class Visit { Page, Portal, Refuse };

// What a request gets. The portal page holds nothing but the way to the real one, so it can
// go out under any name, but only on the hotspot.
Visit visit(bool host_is_ok, bool is_get, bool on_hotspot);

// Sent with status 200. Phones are reported to take a redirect as "no internet", and an
// iPhone wants some text before it believes in a portal.
extern const char kPage[];

}  // namespace portal
