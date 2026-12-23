/*
 * portal_test.cpp
 * Description: PC tests for portal.cpp: DNS packets from strangers, and who gets the portal page
 * Status: complete
 * Required: tests/test.h and tests/main.cpp from the top of the repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "portal.h"

#include <string.h>

#include <algorithm>
#include <random>
#include <string>
#include <vector>

#include "test.h"

namespace {

using Bytes = std::vector<uint8_t>;

constexpr uint8_t kBoard[4] = {192, 168, 4, 1};

uint32_t board()
{
    uint32_t ip;
    memcpy(&ip, kBoard, 4);
    return ip;
}

void add_question(Bytes &p, const std::string &name, int type, int cls)
{
    size_t from = 0;
    while (from < name.size()) {
        const size_t dot = std::min(name.find('.', from), name.size());
        p.push_back(static_cast<uint8_t>(dot - from));
        p.insert(p.end(), name.begin() + from, name.begin() + dot);
        from = dot + 1;
    }
    for (const int b : {0, type >> 8, type & 255, cls >> 8, cls & 255}) {
        p.push_back(static_cast<uint8_t>(b));
    }
}

Bytes question(const std::string &name, int type = 1, int cls = 1)
{
    Bytes p = {0x12, 0x34, 0x01, 0x00, 0, 1, 0, 0, 0, 0, 0, 0};
    add_question(p, name, type, cls);
    return p;
}

// What a name gets that the board does not answer for: the question back, with REFUSED
Bytes refused(Bytes q)
{
    q[2] = 0x80 | (q[2] & 1);
    q[3] = 5;
    return q;
}

// What comes back. Around the buffer lies a pattern that must stay as it is. Behind the packet
// is what an older one has left there, so that reading too far shows.
Bytes reply(const Bytes &packet, const Bytes &older = {})
{
    constexpr size_t kGuard = 600;
    Bytes room(kGuard + portal::kBufferSize + kGuard, 0xa5);
    uint8_t *msg = room.data() + kGuard;
    memcpy(msg, older.data(), older.size());
    memcpy(msg, packet.data(), std::min(packet.size(), portal::kBufferSize));
    const size_t n = portal::dns_reply(msg, packet.size(), board(), "quantumsid");
    CHECK(n <= portal::kBufferSize);
    CHECK(std::count(room.begin(), room.begin() + kGuard, 0xa5) == kGuard);
    CHECK(std::count(room.end() - kGuard, room.end(), 0xa5) == kGuard);
    return Bytes(msg, msg + std::min(n, portal::kBufferSize));
}

}  // namespace

TEST(dns_answers_a_question)
{
    for (const char *name : {"captive.apple.com", "connectivitycheck.gstatic.com", "connectivitycheck.android.com",
                             "www.msftconnecttest.com", "WWW.MSFTncsi.com", "detectportal.firefox.com",
                             "firefox-portal-detection.com", "nmcheck.gnome.org", "Captive.Apple.COM", "quantumsid",
                             "quantumsid.local", "QuantumSID.lan", "quantumsid.fritz.box"}) {
        const Bytes q = question(name);
        Bytes want = q;
        want[2] = 0x85;  // an answer, authoritative, and the wish for recursion as it came
        want[3] = 0;
        want[7] = 1;
        const uint8_t record[] = {0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4, 192, 168, 4, 1};
        want.insert(want.end(), record, record + sizeof record);
        CHECK(reply(q) == want);
    }
}

TEST(dns_refuses_every_other_name)
{
    // The real ones are wanted by a PC that has the internet on another adapter
    for (const char *name : {"example.com", "www.google.com", "play.googleapis.com", "www.gstatic.com",
                             "www.apple.com", "dns.msftncsi.com", "ipv6.msftconnecttest.com", "a", "",
                             // whole names only
                             "apple.com", "captive.apple.co", "captive.apple.comm", "xcaptive.apple.com",
                             "www.captive.apple.com", "captive.apple.com.example.com", "captive.apple", "captive",
                             "captivexapple.com", "c.ptive.apple.com", "quantumsid.com", "quantumsid.local.example.com", "quantumsi",
                             "quantumsidlocal", "quantumsidx"}) {
        for (const int type : {1, 28, 65, 255}) {
            const Bytes q = question(name, type);
            if (!CHECK(reply(q) == refused(q))) return;
        }
    }
    // A dot inside a label is another name, and so is a byte that only looks like a capital
    Bytes q = {0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 17};
    for (const char c : std::string("captive.apple.com")) {
        q.push_back(static_cast<uint8_t>(c));
    }
    for (const int b : {0, 0, 1, 0, 1}) {
        q.push_back(static_cast<uint8_t>(b));
    }
    CHECK(reply(q) == refused(q));
    q = question("captive.apple.com");
    q[13] = 'c' - 64;
    CHECK(reply(q) == refused(q));
    // Not about the internet
    q = question("captive.apple.com", 1, 3);
    CHECK(reply(q) == refused(q));
}

TEST(dns_drops_what_is_added_to_a_question)
{
    // Phones add a record with the size they can take
    Bytes q = question("captive.apple.com");
    const size_t plain = q.size();
    q[11] = 1;
    for (const int b : {0, 0, 41, 0x10, 0, 0, 0, 0, 0, 0, 0}) {
        q.push_back(static_cast<uint8_t>(b));
    }
    const Bytes a = reply(q);
    CHECK_EQ(a.size(), plain + portal::kAnswerSize);
    if (a.size() > 11) {
        CHECK_EQ(a[11], 0);
        CHECK_EQ(a[plain], 0xc0);
    }
}

TEST(dns_truncated)
{
    const Bytes q = question("captive.apple.com");
    for (size_t n = 0; n < q.size(); n++) {
        if (!CHECK(reply(Bytes(q.begin(), q.begin() + n), q).empty())) return;
    }
    CHECK(!reply(q).empty());
}

TEST(dns_pointers_are_not_followed)
{
    // One to itself, one to far behind, and the two kinds of length that mean nothing. Where
    // each would lead if it were a length, there is a proper end.
    for (const int first : {0xc0, 0xff, 0x40, 0x80}) {
        Bytes q = {0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, static_cast<uint8_t>(first), 12, 0, 1, 0, 1};
        CHECK(reply(q).empty());
        q.resize(400);
        CHECK(reply(q).empty());
        q[13 + first + 2] = q[13 + first + 4] = 1;
        CHECK(reply(q).empty());
    }
    const Bytes after_a_label = {0, 1, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1, 'a', 0xc0, 12, 0, 1, 0, 1};
    CHECK(reply(after_a_label).empty());
}

TEST(dns_oversized)
{
    Bytes q = question("captive.apple.com");
    q.resize(portal::kMaxQuery);
    CHECK(!reply(q).empty());
    q.resize(portal::kMaxQuery + 1);
    CHECK(reply(q).empty());
    q.resize(portal::kBufferSize);
    CHECK(reply(q).empty());
    // The longest name there may be has 255 bytes with its lengths
    const std::string label(63, 'x');
    const std::string three = label + "." + label + "." + label + ".";
    const Bytes longest = question(three + std::string(61, 'y'));
    CHECK_EQ(longest.size(), 12 + 255 + 4);
    CHECK(reply(longest) == refused(longest));
    CHECK(reply(question(three + std::string(62, 'y'))).empty());
}

TEST(dns_other_types_get_no_address)
{
    for (const int type : {28, 65, 16, 12, 255}) {
        const Bytes q = question("captive.apple.com", type);
        const Bytes a = reply(q);
        CHECK_EQ(a.size(), q.size());  // "there is none" comes at once, or the phone waits
        if (a.size() > 7) {
            CHECK_EQ(a[2] & 0x80, 0x80);
            CHECK_EQ(a[3] & 15, 0);
            CHECK_EQ(a[7], 0);
        }
    }
}

TEST(dns_one_question_only)
{
    Bytes q = question("captive.apple.com");
    add_question(q, "www.msftconnecttest.com", 1, 1);
    q[5] = 2;
    CHECK(reply(q).empty());
    q[4] = 0xff;
    CHECK(reply(q).empty());
    q[4] = q[5] = 0;
    CHECK(reply(q).empty());
}

TEST(dns_answers_are_not_answered)
{
    // Two boards would otherwise answer each other for ever
    const Bytes a = reply(question("captive.apple.com"));
    CHECK(!a.empty());
    CHECK(reply(a).empty());
    Bytes update = question("captive.apple.com");
    update[2] = 5 << 3;
    CHECK(reply(update).empty());
}

TEST(dns_survives_anything)
{
    uint32_t seed = 1;
    const auto random = [&] { return seed = seed * 1664525 + 1013904223, seed >> 16; };
    for (int i = 0; i < 100000; i++) {
        Bytes q = question("captive.apple.com", 1 + random() % 3);
        for (uint32_t n = random() % 4; n > 0; n--) {
            q[random() % q.size()] = static_cast<uint8_t>(random());
        }
        const Bytes older = q;
        q.resize(random() % 3 ? q.size() : random() % portal::kBufferSize);
        const Bytes a = reply(q, older);
        // It never says more than it was asked plus one record
        if (!CHECK(a.size() <= q.size() + portal::kAnswerSize)) return;
    }
}

TEST(own_names_and_no_others)
{
    for (const char *host : {"quantumsid", "quantumsid.local", "QuantumSID.Local", "quantumsid.local:80",
                             "quantumsid.fritz.box", "quantumsid.home.arpa", "192.168.4.1", "192.168.1.50:8080"}) {
        CHECK(portal::host_ok(host, "quantumsid"));
    }
    for (const char *host : {"", ":80", "captive.apple.com", "quantumsid.com", "quantumsid.local.example.com",
                             "xquantumsid.local", "quantumsid.", "192.168.4.1.example.com", "192.168.4", "192.168.4.",
                             "1.2.3.4.5", "256.1.1.1", "1..2.3", ".1.2.3", "1234.1.1.1", "[fe80::1]", "10.0.0.1x"}) {
        CHECK(!portal::host_ok(host, "quantumsid"));
    }
}

// Several boards on the network of a main board
TEST(each_board_has_a_name_of_its_own)
{
    const char *const names[] = {"quantumsid-12ab", "quantumsid"};
    const auto asks = [&](Bytes q) { return portal::asked_for(q.data(), q.size(), names, 2); };
    CHECK_EQ(asks(question("quantumsid-12ab.local")), 0);
    CHECK_EQ(asks(question("QuantumSID-12AB.Local")), 0);
    CHECK_EQ(asks(question("quantumsid.local")), 1);
    for (const char *other : {"quantumsid-12ac.local", "quantumsid-12ab", "quantumsid-12ab.lan", "local", "quantumsid-12a.local",
                              "quantumsid-12abc.local", "x.quantumsid.local"}) {
        CHECK_EQ(asks(question(other)), -1);
    }
    Bytes q = question("quantumsid.local");
    Bytes changed = q;
    changed[2] = 0x84;  // an answer
    CHECK_EQ(asks(changed), -1);
    changed = q;
    changed[q.size() - 3] = 28;  // an IPv6 address
    CHECK_EQ(asks(changed), -1);
    changed[q.size() - 3] = 255;  // anything there is, and the answer to the asker alone
    changed[q.size() - 2] = 0x80;
    CHECK_EQ(asks(changed), 1);
    for (size_t n = 0; n < q.size(); n++) {
        CHECK_EQ(portal::asked_for(q.data(), n, names, 2), -1);
    }
    // The second of two questions, behind one for something else and one that is compressed
    Bytes two = question("printer.local");
    two[5] = 3;
    two.insert(two.end(), {0xc0, 12, 0, 1, 0, 1});
    two.insert(two.end(), q.begin() + 12, q.end());
    CHECK_EQ(asks(two), 1);
    std::mt19937 noise(5);
    for (int i = 0; i < 200000; i++) {
        Bytes bad = two;
        for (int k = 0; k < 4; k++) {
            bad[noise() % bad.size()] = static_cast<uint8_t>(noise());
        }
        bad.resize(noise() % (bad.size() + 1));
        const Bytes exact(bad);  // nothing behind it
        const int got = asks(exact);
        CHECK(got >= -1 && got < 2);
    }
    // And on its own hotspot both lead to it
    uint8_t msg[portal::kBufferSize];
    q = question("quantumsid-12ab.local");
    memcpy(msg, q.data(), q.size());
    CHECK_EQ(portal::dns_reply(msg, q.size(), board(), "quantumsid-12ab", "quantumsid"), q.size() + portal::kAnswerSize);
    q = question("quantumsid.local");
    memcpy(msg, q.data(), q.size());
    CHECK_EQ(portal::dns_reply(msg, q.size(), board(), "quantumsid-12ab", "quantumsid"), q.size() + portal::kAnswerSize);
}

// A device that asks for the IPv6 address too, or for two names at once, writes the same letters
// only once. The second question then points into the first.
TEST(a_name_may_go_on_in_an_earlier_one)
{
    const char *const names[] = {"quantumsid-12ab", "quantumsid"};
    const auto asks = [&](const Bytes &q) { return portal::asked_for(q.data(), q.size(), names, 2); };
    const auto with = [](Bytes q, std::initializer_list<uint8_t> more) {
        q[5]++;
        q.insert(q.end(), more);
        return q;
    };
    const Bytes six = question("quantumsid.local", 28);
    CHECK_EQ(asks(six), -1);
    CHECK_EQ(asks(with(six, {0xc0, 12, 0, 1, 0, 1})), 1);
    const Bytes printer = question("printer.local");
    CHECK_EQ(asks(with(printer, {10, 'q', 'u', 'a', 'n', 't', 'u', 'm', 's', 'i', 'd', 0xc0, 20, 0, 1, 0, 1})), 1);
    CHECK_EQ(asks(with(printer, {10, 'q', 'u', 'a', 'n', 't', 'u', 'm', 's', 'i', 'd', 0xc0, 12, 0, 1, 0, 1})), -1);
    CHECK_EQ(asks(with(with(six, {0xc0, 12, 0, 28, 0, 1}), {0xc0, 34, 0, 1, 0, 1})), 1);  // by way of the second
    // To itself, forward, into the head, behind the end, and the two kinds of length that mean nothing
    const uint8_t here = static_cast<uint8_t>(six.size());
    for (const int to : {int(here), here + 2, 0, 11, 255}) {
        CHECK_EQ(asks(with(six, {0xc0, static_cast<uint8_t>(to), 0, 1, 0, 1})), -1);
    }
    CHECK_EQ(asks(with(six, {0x80, 12, 0, 1, 0, 1})), -1);
    CHECK_EQ(asks(with(six, {0x40, 12, 0, 1, 0, 1})), -1);
    // A label, and then back to that label: without an end
    CHECK_EQ(asks(with(six, {1, 'a', 0xc0, here, 0, 1, 0, 1})), -1);
}

TEST(a_probe_gets_the_portal)
{
    using portal::Visit;
    for (const char *host : {"captive.apple.com", "connectivitycheck.gstatic.com", "www.msftconnecttest.com",
                             "detectportal.firefox.com", ""}) {
        CHECK(portal::visit(portal::host_ok(host, "quantumsid"), true, true) == Visit::Portal);
    }
    CHECK(portal::visit(portal::host_ok("192.168.4.1", "quantumsid"), true, true) == Visit::Page);
    CHECK(portal::visit(portal::host_ok("quantumsid.local", "quantumsid"), false, true) == Visit::Page);
}

TEST(other_sites_stay_out)
{
    using portal::Visit;
    CHECK(portal::visit(false, true, false) == Visit::Refuse);  // on the home network
    CHECK(portal::visit(false, false, true) == Visit::Refuse);  // something that changes the board
    CHECK(portal::visit(false, false, false) == Visit::Refuse);
}

TEST(the_portal_page_convinces_a_phone)
{
    const std::string page = portal::kPage;
    CHECK(page.find("0;url=http://192.168.4.1/\"") != std::string::npos);  // not the name the phone asked for
    CHECK(page.find("href=\"http://192.168.4.1/\"") != std::string::npos);
    CHECK(page.find("Success") == std::string::npos);  // the word an iPhone takes for internet
    CHECK(page.find("Microsoft") == std::string::npos);
    CHECK(page.size() > 100);
}
