/*
 * sid_unit.cpp
 * Description: the SID board as an instrument of the band: its keys, sounds, settings and tunes
 * Status: complete for live playing, without loops.
 * Required: instrument.h, port_copy.h, offers.h, midi.h, player.h, sound.h, lengths.h, profiles.h,
 *           settings.h, usb_midi.h, ESP-IDF 5.4
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "sid_unit.h"

#include <string.h>

#include "esp_timer.h"
#include "band_radio.h"
#include "lengths.h"
#include "midi.h"
#include "offers.h"
#include "player.h"
#include "port_copy.h"
#include "profiles.h"
#include "settings.h"
#include "sound.h"
#include "status_light.h"
#include "usb_midi.h"
#include "util.h"
#include "wifi.h"

namespace sid_unit {
namespace {

constexpr int64_t kPlaysUs = 1500000;  // the page shows a player this long after its last note

// The player takes its time to answer, so the housekeeping asks it. Held for a copy only.
Lock g_lock;
band::TuneState g_tune = {};
band::Keyboard g_gear = {};  // on the USB port, as the housekeeping saw it last

// 2 KB, so in PSRAM. Made at the first use, from either task
PortCopy &the_port()
{
    static PortCopy &p = in_psram<PortCopy>();
    return p;
}

band::TuneState tune_now()
{
    Guard g(g_lock);
    return g_tune;
}

struct : unit::Instrument {
    int64_t told = 0;  // who has played was last said then

    void about(band::Hello &h) override
    {
        h.kind = band::UNIT_SID;
        h.channels = h.voices = 3;
        h.abilities = band::CAN_TUNES | band::CAN_VOLUME | band::CAN_MUTE | band::CAN_SOUNDS | band::CAN_SETTINGS |
                      band::CAN_PORT;
        strlcpy(h.name, wifi::hotspot_name().c_str(), sizeof h.name);
    }
    void begins(bool on) override
    {
        midi::shared(on);
        usb_midi::wake();  // for what the keyboard here holds, see midi::keyboard_round()
        if (on) {
            offers::start();
        }
    }
    void midi(const uint8_t m[3], uint16_t) override
    {
        midi::input(midi::kBand, m, 3, esp_timer_get_time());
        if ((m[0] & 0xf0) == 0x90 && m[2]) {
            status_light::note();
        }
    }
    void rest() override { midi::band_quiet(); }
    void gone() override { midi::band_quiet(); }
    void release() override { midi::release(midi::kBand); }
    bool shares_port() override { return settings::get(Set::BandKeys) != 0; }
    // In its setting skin, which the page shows as settings.skin of /api/state
    bool set_skin(uint8_t number) override { return settings::set(Set::Skin, number <= band::kMostSkin ? number : 0); }
    uint8_t skin() override { return static_cast<uint8_t>(settings::get(Set::Skin)); }
    void port(uint8_t use) override
    {
        const uint8_t before = the_port().use();
        the_port().use(use);
        if (before != use) {
            usb_midi::wake();  // the USB task lets go of what the keyboard holds here, see port_round()
        }
    }
    Next next(uint8_t msg[3], int64_t &at) override
    {
        switch (the_port().next(msg, at)) {
        case PortCopy::Next::Message: return Next::Message;
        case PortCopy::Next::LetGo: return Next::LetGo;
        default: return Next::Nothing;
        }
    }
    void plugged(band::Keyboard &k) override
    {
        Guard g(g_lock);
        k = g_gear;
    }
    int sounds() override { return offers::sounds(); }
    int rows() override { return offers::rows(); }
    void row(int i, band::SettingRow &out) override { offers::row(i, out); }
    void values(uint16_t *out) override { offers::values(out); }
    void set(uint16_t number, uint16_t value) override { offers::set(number, value); }
    void tune(const band::Tune &t) override
    {
        using player::Cmd;
        lengths::stand_back();
        switch (t.action) {
        case band::TUNE_STOP: player::send(Cmd::Stop); break;
        case band::TUNE_PAUSE: player::send(Cmd::Pause); break;
        case band::TUNE_RESUME: player::send(Cmd::Resume); break;
        default:
            // Without a number it is the one chosen last
            if (t.id) {
                player::send(Cmd::Play, t.id, t.song);
            } else {
                player::send(t.song ? Cmd::Song : Cmd::Resume, 0, t.song);
            }
            break;
        }
    }
    void tune_state(band::TuneState &out) override { out = tune_now(); }
    uint32_t stops() override { return player::stops(); }
    void tune_waits() override { lengths::stand_back(); }
    void played(uint16_t &notes, uint8_t &who) override
    {
        const midi::Played p = midi::played();
        notes = p.notes;
        who = (p.keyboard > told ? band::PLAYED_KEYBOARD : 0) | (p.page > told ? band::PLAYED_PAGE : 0) |
              (p.band > told ? band::PLAYED_RADIO : 0) | (sound::playing_demo() >= 0 ? band::PLAYED_DEMO : 0) |
              (tune_now().phase == band::TUNE_PLAYING ? band::PLAYED_TUNE : 0);
        told = esp_timer_get_time();
    }
} g_instrument;

struct : unit::Keeper {
    bool band() override { return settings::get(Set::Band); }
    void set_band(bool on) override { settings::set(Set::Band, on); }
    void store_now() override { settings::save_if_quiet(true); }
    bool holding() override { return !midi::resting(); }
    bool busy() override
    {
        band::TuneState tune = {};
        player::describe(tune);
        return holding() || tune.phase != band::TUNE_NONE || sound::playing_demo() >= 0;
    }
    void tick(bool in, bool wanted) override
    {
        band::TuneState tune = {};
        player::describe(tune);
        const usb_midi::Info usb = usb_midi::info();
        band::Keyboard gear = {};
        if (usb.state == usb_midi::State::Ready) {
            gear.plugged = true;
            gear.vendor = usb.vid;
            gear.product = usb.pid;
            strlcpy(gear.name, usb.name, sizeof gear.name);
        }
        {
            Guard g(g_lock);
            g_tune = tune;
            g_gear = gear;
        }
        offers::tick(in, wanted);
    }
    void keyboard(const band::Keyboard &k) override
    {
        profiles::far_keyboard(k.plugged, k.vendor, k.product, k.name);
    }
    void json(Json &j, bool held) override
    {
        const midi::Played p = midi::played();
        const int64_t now = esp_timer_get_time();
        const auto lately = [&](int64_t at) { return at && now - at < kPlaysUs; };
        j.obj("plays").flag("keyboard", lately(p.keyboard)).flag("page", lately(p.page));
        j.flag("band", lately(p.band) || held).end_obj();
    }
} g_keeper;

}  // namespace

unit::Instrument &instrument() { return g_instrument; }

bool from_port(const uint8_t *msg, int len, int64_t at)
{
    port_round();
    const bool here = the_port().heard(msg, len, at, [] { return midi::learning(); });
    if (the_port().use() != band::PORT_KEEP) {
        band_radio::wake();  // so that it does not wait for the next round of the radio task
    }
    return here;
}

void port_round()
{
    // Only this task plays the keyboard here, so only this one may end what it holds
    if (the_port().changed()) {
        midi::stalled();
    }
    midi::keyboard_round();
}

void port_lost()
{
    the_port().let_go();
    band_radio::wake();
}
unit::Keeper &keeper() { return g_keeper; }

}  // namespace sid_unit
