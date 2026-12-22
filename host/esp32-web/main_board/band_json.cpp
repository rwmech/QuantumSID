/*
 * band_json.cpp
 * Description: the band, the clock and the knobs of the main board as the page gets them, and
 *              what the page asks for
 * Status: complete for live playing
 * Required: band_json.h
 *
 * The page knows the things a knob can do by the words of the SID unit's page, so that both use
 * the same window: "sound" is the number of a setting. "unit" is the id of the unit, because
 * another one may have its place by now.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "band_json.h"

#include <stdio.h>
#include <string.h>

#include <algorithm>

namespace band_json {
namespace {

using knobs::Added;
using knobs::Knob;

const char *kNonsense = "That request makes no sense";
const char *kStale = "The list has changed meanwhile. Try again";

template <size_t N>
const char *word(const char *const (&list)[N], unsigned i, const char *other)
{
    return i < N ? list[i] : other;
}

bool whole(const cJSON *body, const char *key, int min, int max, int &out)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body, key);
    if (!cJSON_IsNumber(v) || !(v->valuedouble >= min && v->valuedouble <= max) || v->valuedouble != v->valueint) {
        return false;
    }
    out = v->valueint;
    return true;
}

const char *text(const cJSON *body, const char *key)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(body, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}

void id_text(const uint8_t id[6], char (&to)[13])
{
    snprintf(to, sizeof to, "%02X%02X%02X%02X%02X%02X", id[0], id[1], id[2], id[3], id[4], id[5]);
}

// The four characters that tell two of a kind apart: those of its own network, or of its id
std::string mark_of(const uint8_t id[6], const char *name, size_t size)
{
    const size_t n = strnlen(name, size);
    const auto hex = [](char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'); };
    if (n > 5 && name[n - 5] == '-' && std::all_of(name + n - 4, name + n, hex)) {
        return std::string(name + n - 4, 4);
    }
    char all[13];
    id_text(id, all);
    return all + 8;
}

// What every unit tells about itself. called: what it is called here, empty if it was never here
void who(Json &j, const uint8_t id[6], const char *name, size_t size, const char *called, uint8_t kind, const uint8_t fw[3])
{
    static const char *const kKinds[] = {"other", "sid", "sampler", "synth", "gear"};
    char hex[13], version[12];
    id_text(id, hex);
    snprintf(version, sizeof version, "%u.%u.%u", fw[0], fw[1], fw[2]);
    j.str("id", hex).str("name", clean_utf8(called, band::kNameSize - 1)).str("mark", mark_of(id, name, size));
    j.str("kind", word(kKinds, kind, "other")).str("version", version);
}

void tune(Json &j, const band::TuneState &t)
{
    static const char *const kPhases[] = {"none", "loading", "playing", "paused", "waiting"};
    j.obj("tune").str("phase", word(kPhases, t.phase, "none")).str("name", clean_utf8(t.name, sizeof t.name - 1));
    j.num("id", t.id).num("song", t.song).num("songs", t.songs).num("ms", t.position_ms).num("length", t.length_ms).end_obj();
}

void unit(Json &j, const Conductor::View::Unit &u, uint32_t hotspot, uint32_t mask)
{
    static const struct {
        uint8_t bit;
        const char *name;
    } kPlayers[] = {{band::PLAYED_RADIO, "here"}, {band::PLAYED_KEYBOARD, "keyboard"}, {band::PLAYED_PAGE, "page"},
                    {band::PLAYED_TUNE, "tune"}, {band::PLAYED_DEMO, "demo"}};
    j.obj().num("place", u.place);
    who(j, u.id, u.name, sizeof u.name, u.called, u.kind, u.fw);
    char address[16] = "";
    if (on_hotspot(u.ip, hotspot, mask)) {
        const uint8_t *b = reinterpret_cast<const uint8_t *>(&u.ip);
        snprintf(address, sizeof address, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    }
    static const char *const kIs[] = {"away", "here", "joining", "late", "elsewhere"};
    j.str("is", word(kIs, static_cast<unsigned>(u.is), "away")).flag("always", u.always);
    j.flag("here", u.here).str("address", address).num("settings", u.list);
    const auto &volume = u.fixed[band::SET_VOLUME], &mute = u.fixed[band::SET_MUTE];
    if (volume.known) {
        j.obj("volume").num("value", volume.value).num("low", volume.low).num("high", volume.low + volume.steps).end_obj();
    } else {
        j.null("volume");
    }
    if (mute.known) {
        j.num("mute", mute.value);
    } else {
        j.null("mute");
    }
    const auto *voice = &u.fixed[band::SET_VOICE1];
    if (voice[0].known && voice[1].known && voice[2].known) {
        j.arr("voices").num(voice[0].value).num(voice[1].value).num(voice[2].value).end_arr();
    } else {
        j.null("voices");
    }
    // The switch of its port, only from one that offers it, see "The switch of the instrument"
    const auto &shares = u.fixed[band::SET_SHARES_PORT];
    if (shares.known) {
        j.num("shares", shares.value ? 1 : 0);
    } else {
        j.null("shares");
    }
    if (u.knows_tune) {
        tune(j, u.tune);
    } else {
        j.null("tune");
    }
    j.arr("players");
    for (const auto &p : kPlayers) {
        if (u.played & p.bit) {
            j.str(p.name);
        }
    }
    j.end_arr().arr("changed");
    for (int i = 0; i < u.changed; i++) {
        j.arr().num(u.change[i].number).num(u.change[i].value).end_arr();
    }
    j.end_arr().end_obj();
}

const char *words(Conductor::Result r)
{
    switch (r) {
    case Conductor::Result::Ok: return nullptr;
    case Conductor::Result::NoUnit: return "That instrument is not there any more";
    case Conductor::Result::Gone: return "That instrument is away";
    case Conductor::Result::Full: return "The band is full. Remove an instrument first";
    case Conductor::Result::Elsewhere: return "That instrument plays in another band. Remove it there, or switch it off and on";
    default: return "That instrument does not take this";
    }
}

const char *words(Added r)
{
    switch (r) {
    case Added::Ok: return nullptr;
    case Added::Full: return "There is room for 64 controls. Remove one first";
    case Added::TooMany: return "This knob already moves 8 things. Remove one of them first";
    default: return "That does not go together";
    }
}

// "target", "unit", "sound" and "name", for learning and for a knob of the list
bool what_from(const cJSON *body, Knob &k)
{
    if (!knobs::from_name(text(body, "target"), k.target)) {
        return false;
    }
    int setting = 0;
    const bool named = knobs::has_unit(k.target) || (knobs::takes_unit(k.target) && *text(body, "unit"));
    if (named && !id_from(text(body, "unit"), k.unit)) {
        return false;
    }
    if (k.target == knobs::Target::Setting && !whole(body, "sound", 1, UINT16_MAX, setting)) {
        return false;
    }
    k.setting = static_cast<uint16_t>(setting);
    const std::string name = clean_utf8(text(body, "name"), sizeof k.name - 1);
    memcpy(k.name, name.data(), name.size());
    knobs::set_defaults(k);
    return true;
}

void what_to(Json &j, const Knob &k)
{
    static constexpr uint8_t kNone[6] = {};
    char hex[13] = "";
    if (knobs::takes_unit(k.target) && memcmp(k.unit, kNone, sizeof kNone) != 0) {
        id_text(k.unit, hex);
    }
    j.str("target", knobs::name_of(k.target)).str("unit", hex).num("sound", k.setting).str("name", k.name);
}

bool knob_from(const cJSON *map, Knob &k)
{
    int number, channel, low, high;
    if (!cJSON_IsObject(map) || !what_from(map, k) || !mapping::from_name(text(map, "source"), k.source) ||
        !mapping::from_name(text(map, "mode"), k.mode) || !whole(map, "number", 0, 127, number) ||
        !whole(map, "channel", 0, 16, channel) || !whole(map, "low", 0, knobs::kFull, low) ||
        !whole(map, "high", 0, knobs::kFull, high)) {
        return false;
    }
    k.number = static_cast<uint8_t>(number);
    k.channel = static_cast<uint8_t>(channel);
    k.low = static_cast<int16_t>(low);
    k.high = static_cast<int16_t>(high);
    k.flags |= cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(map, "reversed")) ? knobs::kReversed : 0;
    k.flags |= cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(map, "jump")) ? knobs::kJump : 0;
    return knobs::clean(k);
}

}  // namespace

bool id_from(const char *s, uint8_t id[6])
{
    if (strlen(s) != 12) {
        return false;
    }
    memset(id, 0, 6);
    for (int i = 0; i < 12; i++) {
        const char c = s[i];
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0) {
            return false;
        }
        id[i / 2] = static_cast<uint8_t>(id[i / 2] << 4 | digit);
    }
    return true;
}

bool Book::follow(knobs::Knobs &k, int64_t now)
{
    bool news = false;
    if (k.learning() && now > learn_until) {
        k.stop_learning();
        news = true;
    }
    if (k.learned() != learned) {
        learned = k.learned();
        news = true;
        if (k.learned_result() == Added::Ok) {
            changed();
        }
    }
    return news;
}

bool Book::gone(knobs::Knobs &k, int page)
{
    if (!k.learning() || (page != kNobody && learner != kNobody && page != learner)) {
        return false;
    }
    k.stop_learning();
    return true;
}

// What the page is told --------------------------------------------------------------------

bool on_hotspot(uint32_t ip, uint32_t hotspot, uint32_t mask)
{
    const uint32_t host = ip & ~mask;
    return hotspot && mask && (ip & mask) == (hotspot & mask) && ip != hotspot && host != 0 && host != ~mask;
}

uint32_t address_of(const Conductor &c, int place, const char *id, uint32_t hotspot, uint32_t mask)
{
    uint8_t who[6];
    if (!id_from(id, who) || !c.is(place, who)) {
        return 0;
    }
    const uint32_t ip = c.address(place);
    return on_hotspot(ip, hotspot, mask) ? ip : 0;
}

void band(Json &j, const char *key, const Conductor::View &v, uint32_t hotspot, uint32_t mask)
{
    j.obj(key).num("chosen", v.chosen).flag("full", v.full).arr("units");
    for (const auto &u : v.unit) {
        if (u.place) {
            unit(j, u, hotspot, mask);
        }
    }
    j.end_arr().arr("found");
    for (int i = 0; i < v.found_count; i++) {
        const auto &f = v.found[i];
        j.obj().flag("free", f.free);
        who(j, f.id, f.name, sizeof f.name, f.called, f.kind, f.fw);
        j.end_obj();
    }
    j.end_arr().arr("known");
    for (int i = 0; i < v.known_count; i++) {
        char hex[13];
        id_text(v.known[i].id, hex);
        j.obj().str("id", hex).str("name", clean_utf8(v.known[i].called, band::kNameSize - 1)).end_obj();
    }
    j.end_arr().arr("devices");
    for (int d = 0; d < devices::kDevices; d++) {
        const auto &dev = v.device[d];
        if (!dev.plugged) {
            continue;  // what it plays stays, and shows again when it is back
        }
        j.obj().num("device", d).num("home", dev.home).str("name", clean_utf8(dev.name, band::kKeyboardNameSize - 1)).arr("parts");
        for (int p = 0; p < dev.plays.parts && p < devices::kParts; p++) {
            const devices::Part &part = dev.plays.part[p];
            j.obj().num("low", part.low).num("high", part.high).arr("to");
            for (int t = 0; t < part.count && t < devices::kTargets; t++) {
                char hex[13] = "chosen";
                if (!part.target[t].chosen) {
                    id_text(part.target[t].id, hex);
                }
                j.obj().str("id", hex).num("transpose", part.target[t].transpose).end_obj();
            }
            j.end_arr().end_obj();
        }
        j.end_arr().end_obj();
    }
    j.end_arr().end_obj();
}

// What the keys of a device play, as the page sends it. False for anything that does not fit
static bool setup_from(const cJSON *body, devices::Setup &s)
{
    s = {};
    const cJSON *const parts = cJSON_GetObjectItemCaseSensitive(body, "parts");
    const int n = cJSON_IsArray(parts) ? cJSON_GetArraySize(parts) : 0;
    if (n < 1 || n > devices::kParts) {
        return false;
    }
    s.parts = static_cast<uint8_t>(n);
    for (int p = 0; p < n; p++) {
        const cJSON *const part = cJSON_GetArrayItem(parts, p);
        const cJSON *const to = cJSON_IsObject(part) ? cJSON_GetObjectItemCaseSensitive(part, "to") : nullptr;
        const int count = cJSON_IsArray(to) ? cJSON_GetArraySize(to) : -1;
        int low, high;
        if (count < 0 || count > devices::kTargets || !whole(part, "low", 0, 127, low) || !whole(part, "high", 0, 127, high)) {
            return false;
        }
        devices::Part &out = s.part[p];
        out.low = static_cast<uint8_t>(low);
        out.high = static_cast<uint8_t>(high);
        out.count = static_cast<uint8_t>(count);
        for (int t = 0; t < count; t++) {
            const cJSON *const target = cJSON_GetArrayItem(to, t);
            int transpose;
            if (!cJSON_IsObject(target) ||
                !whole(target, "transpose", -devices::kMostTranspose, devices::kMostTranspose, transpose)) {
                return false;
            }
            const char *const id = text(target, "id");
            out.target[t].transpose = static_cast<int8_t>(transpose);
            if (strcmp(id, "chosen") == 0) {
                out.target[t].chosen = 1;
            } else if (!id_from(id, out.target[t].id)) {
                return false;
            }
        }
    }
    return devices::clean(s);
}

bool plays_of(const cJSON *body, int &device, devices::Setup &s)
{
    const char *const what = text(body, "do");
    return strcmp(what, "plays") == 0 && whole(body, "device", 0, devices::kDevices - 1, device) && setup_from(body, s);
}

void clock(Json &j, const char *key, const Conductor::View &v)
{
    j.obj(key).flag("running", v.running).num("tempo", v.tempo).num("beats", v.beats);
    j.num("beat", v.beat).num("ms", v.beat_us / 1000).end_obj();
}

void knobs_state(Json &j, const char *key, const knobs::Knobs &k, const Book &book)
{
    j.obj(key).num("serial", book.serial);
    if (k.learning()) {
        const Knob &w = k.learning_what();
        j.obj("learning");
        what_to(j, w);
        j.end_obj();
    } else {
        j.null("learning");
    }
    const char *const problem = words(k.learned_result());
    j.num("key", k.learning_key()).num("learned", k.learned()).num("index", k.learned_index());
    j.str("problem", problem ? problem : "").arr("waiting");
    for (int i = 0; i < k.count(); i++) {
        if (k.waiting(i)) {
            j.num(i);
        }
    }
    j.end_arr().end_obj();
}

void knob_list(Json &j, const knobs::Knobs &list, uint32_t serial)
{
    j.obj().num("serial", serial).arr("maps");
    for (int i = 0; i < list.count(); i++) {
        const Knob &k = list.at(i);
        j.obj().str("source", mapping::name_of(k.source)).num("number", k.number).num("channel", k.channel);
        what_to(j, k);
        j.str("mode", mapping::name_of(k.mode)).num("low", k.low).num("high", k.high);
        j.flag("reversed", k.flags & knobs::kReversed).flag("jump", k.flags & knobs::kJump).flag("adds", false).end_obj();
    }
    j.end_arr().end_obj();
}

void targets(Json &j)
{
    j.obj().arr("targets");
    for (int i = 0; i < static_cast<int>(knobs::Target::Count); i++) {
        const auto t = static_cast<knobs::Target>(i);
        const bool press = knobs::is_press(t), tempo = t == knobs::Target::Tempo;
        j.obj().str("name", knobs::name_of(t)).str("kind", press ? "press" : "value");
        j.flag("unit", knobs::has_unit(t)).flag("adds", false);
        j.num("low", tempo ? knobs::kSlowest : 0).num("high", press ? 0 : tempo ? knobs::kFastest : knobs::kFull).end_obj();
    }
    j.end_arr().end_obj();
}

void settings(Json &j, const uint8_t id[6], const Conductor::Row *rows, int count, uint32_t list)
{
    static const char *const kKinds[] = {"value", "choice", "switch", "press", "level"};
    char hex[13];
    id_text(id, hex);
    j.obj().num("serial", list).str("id", hex).arr("rows");
    for (int i = 0; i < count; i++) {
        const Conductor::Row &r = rows[i];
        const std::string name = clean_utf8(r.name, sizeof r.name - 1);
        j.obj().num("number", r.number).str("name", name.empty() ? "Setting " + std::to_string(r.number) : name);
        j.str("kind", word(kKinds, r.kind, "value")).num("low", r.low).num("high", r.low + r.steps);
        j.num("value", r.value).end_obj();
    }
    j.end_arr().end_obj();
}

void radio(Json &j, const char *key, const Conductor::Figures *f, int count)
{
    j.arr(key);
    for (int i = 0; i < count; i++) {
        j.obj().num("place", f[i].place).num("sent", f[i].sent).num("lost", f[i].lost).num("missed", f[i].missed);
        j.num("repeated", f[i].repeated).num("delay", f[i].delay_us).num("worst", f[i].worst_us);
        j.num("drops", f[i].drops).num("longest", f[i].longest_ms).end_obj();
    }
    j.end_arr();
}

// What the page asks for ----------------------------------------------------------------------

const char *change_band(Conductor &c, const cJSON *body, int64_t now)
{
    const char *const what = text(body, "do");
    const auto is = [&](const char *s) { return strcmp(what, s) == 0; };
    int place, n, value;
    if (is("panic")) {
        c.panic(now);
        return nullptr;
    }
    if (is("step") && whole(body, "by", -1, 1, n) && n) {
        c.step(n, now);
        return nullptr;
    }
    if (is("scan")) {
        c.scan(now);
        return nullptr;
    }
    if (is("plays")) {
        devices::Setup s;
        int d;
        return plays_of(body, d, s) ? words(c.plays(d, s, now)) : kNonsense;
    }
    if (is("add")) {
        uint8_t id[6];
        return id_from(text(body, "id"), id) ? words(c.add(id, now)) : kNonsense;
    }
    if (!whole(body, "place", 1, Conductor::kPlaces, place)) {
        return kNonsense;
    }
    if (is("choose")) {
        return words(c.choose(place, now));
    }
    // What the page shows may be old, so for the rest it says which unit it means
    uint8_t id[6];
    if (!id_from(text(body, "id"), id)) {
        return kNonsense;
    }
    if (!c.is(place, id)) {
        return "Another instrument is at that place by now, so nothing was changed";
    }
    if (is("remove")) {
        return words(c.remove(place, now));
    }
    if (is("rename")) {
        return cJSON_IsString(cJSON_GetObjectItemCaseSensitive(body, "name"))
                   ? words(c.rename(place, clean_utf8(text(body, "name"), band::kNameSize - 1).c_str()))
                   : kNonsense;
    }
    const cJSON *const on = cJSON_GetObjectItemCaseSensitive(body, "on");
    if (is("always") && cJSON_IsBool(on)) {
        return words(c.always(place, cJSON_IsTrue(on), now));
    }
    if (is("set") && whole(body, "number", 1, UINT16_MAX, n) && whole(body, "value", 0, band::kFullValue, value)) {
        return words(c.change(place, static_cast<uint16_t>(n), value, now));
    }
    if (is("tune") && strcmp(text(body, "what"), "toggle") == 0) {
        return words(c.tune(place, Conductor::TuneAction::Toggle, now));
    }
    if (is("tune") && strcmp(text(body, "what"), "stop") == 0) {
        return words(c.tune(place, Conductor::TuneAction::Stop, now));
    }
    if (is("tune") && strcmp(text(body, "what"), "play") == 0) {
        const cJSON *const id = cJSON_GetObjectItemCaseSensitive(body, "tune");  // has 32 bits, so it is no int
        const double d = cJSON_IsNumber(id) ? id->valuedouble : 0;
        return d >= 1 && d <= UINT32_MAX && d == static_cast<uint32_t>(d) && whole(body, "song", 0, UINT8_MAX, n)
                   ? words(c.play(place, static_cast<uint32_t>(d), n, now))
                   : kNonsense;
    }
    return kNonsense;
}

const char *change_clock(Conductor &c, const cJSON *body, int64_t now)
{
    const char *const what = text(body, "do");
    const auto is = [&](const char *s) { return strcmp(what, s) == 0; };
    Clock &clock = c.clock();
    int n;
    if (is("run")) {
        if (clock.running()) {
            clock.stop();
        } else {
            clock.run(now);
        }
        return nullptr;
    }
    if (is("stop")) {
        clock.stop();
        return nullptr;
    }
    if (is("tap")) {
        clock.tap(now);
    } else if (is("tempo") && whole(body, "tempo", Clock::kSlowest, Clock::kFastest, n)) {
        clock.set_tempo(n, now);
    } else if (is("beats") && whole(body, "beats", 1, Clock::kMostBeats, n)) {
        if (!clock.set_beats(n)) {
            return "Stop the clock first";
        }
    } else {
        return kNonsense;
    }
    c.clock_kept();
    return nullptr;
}

const char *change_knobs(Conductor &c, Book &book, const cJSON *body, int page, int64_t now)
{
    const char *const what = text(body, "do");
    const auto is = [&](const char *s) { return strcmp(what, s) == 0; };
    knobs::Knobs &list = c.knobs();
    if (is("learn")) {
        Knob k = {};
        if (!what_from(body, k) || !knobs::clean(k)) {
            return kNonsense;
        }
        static constexpr uint8_t kNone[6] = {};
        if (knobs::takes_unit(k.target) && memcmp(k.unit, kNone, sizeof kNone) != 0 && !c.knows(k.unit)) {
            return words(Conductor::Result::NoUnit);
        }
        list.learn(k);
        book.learner = page;
        book.learn_until = now + Book::kLearnTime;
        return nullptr;
    }
    if (is("cancel")) {
        if (page == kNobody || book.learner == kNobody || page == book.learner) {
            list.stop_learning();  // else another page has asked for a knob since
        }
        return nullptr;
    }
    const cJSON *const serial = cJSON_GetObjectItemCaseSensitive(body, "serial");
    int index;
    if (!cJSON_IsNumber(serial) || serial->valuedouble != book.serial) {
        return kStale;
    }
    if (!whole(body, "index", 0, list.count() - 1, index)) {
        return kNonsense;
    }
    knobs::Out &hands = c.hands(now);
    if (is("edit")) {
        Knob k = {};
        if (!knob_from(cJSON_GetObjectItemCaseSensitive(body, "map"), k)) {
            return kNonsense;
        }
        if (const char *problem = words(list.replace(index, k, hands))) {
            return problem;
        }
    } else if (is("remove")) {
        list.remove(index, hands);
    } else if (is("only")) {
        list.only(index, hands);
    } else {
        return kNonsense;
    }
    book.changed();
    return nullptr;
}

}  // namespace band_json
