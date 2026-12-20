/*
 * before_main.cpp
 * Description: see before.h. Built with the code of the main board of 7fece48
 * Status: complete for before_test.cpp
 * Required: before.h, run.py
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <string.h>

#include "before.h"
#include "conductor.h"

namespace {

struct Silent : Conductor::Radio {
    bool send(const uint8_t *, const uint8_t *, size_t) override { return true; }
    void send_all(const uint8_t *, size_t) override {}
};

struct Board {
    Silent radio;
    std::unique_ptr<Conductor::Rows> rows{new Conductor::Rows()};
    std::unique_ptr<Conductor> c{new Conductor(radio, *rows)};
    Board() { c->begin(0x1234567, 5, "QuantumBand-1A2B", "QuantumBand-1A2B", 6); }
};

template <typename T>
before::Bytes bytes(const T &t, size_t size = sizeof(T))
{
    const uint8_t *const p = reinterpret_cast<const uint8_t *>(&t);
    return before::Bytes(p, p + size);
}

}  // namespace

before::Bytes before::kept(const uint8_t id[6])
{
    Board b;
    for (int i = 0; i < 2; i++) {
        band::Hello h = {};
        memcpy(h.id, id, sizeof h.id);
        h.id[5] = static_cast<uint8_t>(h.id[5] + i);
        h.kind = band::UNIT_SID;
        h.abilities = band::CAN_TUNES;
        strcpy(h.name, i ? "QuantumSID-0002" : "QuantumSID-0001");
        uint8_t content[band::kMaxContent], frame[band::kMaxFrame];
        const size_t n = band::encode(h, content);
        b.c->received(h.id, frame, band::encode_frame(band::MSG_HELLO, 0x1234567, 9, content, n, frame), 1000);
        b.c->add(h.id, 2000);
    }
    b.c->clock().set_tempo(9300, 3000);
    b.c->choose(2, 3000);
    Conductor::Kept k;
    b.c->keep(k);
    return bytes(k);
}

int before::reads(const Bytes &kept, int &chosen, std::string &first)
{
    Conductor::Kept k;
    if (kept.size() != sizeof k) {  // what its stage.cpp does
        return 0;
    }
    memcpy(&k, kept.data(), sizeof k);
    Board b;
    b.c->restore(k);
    auto v = std::make_unique<Conductor::View>();
    b.c->view(*v, 5000);
    chosen = v->chosen;
    first = v->unit[0].name;
    int n = 0;
    for (const auto &u : v->unit) {
        n += u.place != 0;
    }
    return n;
}

before::Bytes before::mapped()
{
    using namespace ::knobs;
    Knob k[4] = {};
    k[0].source = Source::Controller;
    k[0].number = 74;
    k[0].channel = 1;
    k[0].target = Target::Setting;
    k[0].place = 2;
    k[0].flags = kReversed;
    k[0].setting = 4105;
    strcpy(k[0].name, "Filter cutoff");
    k[1].source = Source::Controller;
    k[1].number = 75;
    k[1].target = Target::Tempo;
    k[2].source = Source::Key;
    k[2].number = 36;
    k[2].channel = 10;
    k[2].target = Target::Tune;
    k[2].place = 1;
    k[3] = k[2];
    k[3].number = 37;
    k[3].target = Target::Unit;
    k[3].place = 5;
    for (Knob &one : k) {
        set_defaults(one);
        clean(one);
    }
    k[0].low = 100;
    return bytes(k);
}
