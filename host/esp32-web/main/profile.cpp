/*
 * profile.cpp
 * Description: what is kept for one MIDI keyboard, and the checks for a file that says it is one
 * Status: complete, tested on a PC by tests/profile_test.cpp
 * Required: mapping.h, text.h, common/ instrument tables and presets, cJSON. No ESP-IDF
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "profile.h"

#include <string.h>

#include <algorithm>
#include <memory>

#include "cJSON.h"
#include "qsid_crc.h"
#include "qsid_presets.h"
#include "text.h"

namespace profile {
namespace {

const char *kNoProfile = "That file holds no keyboard profile";
const char *kBadMap = "One of the controls in there does not exist";
const char *kBadSetup = "That setup does not work";
const char *const kModeNames[] = {"single", "split", "channels"};
constexpr int kMaxTranspose = 36;

const cJSON *item(const cJSON *object, const char *key) { return cJSON_GetObjectItemCaseSensitive(object, key); }

const char *text_of(const cJSON *object, const char *key)
{
    const cJSON *v = item(object, key);
    return cJSON_IsString(v) ? v->valuestring : "";
}

// A whole number in range. Leaves out alone if the key is missing, false if it is wrong.
template <typename T>
bool whole(const cJSON *v, int min, int max, T &out)
{
    if (!v) {
        return true;
    }
    if (!cJSON_IsNumber(v) || !(v->valuedouble >= min && v->valuedouble <= max)) {
        return false;
    }
    out = static_cast<T>(v->valueint);
    return true;
}

template <typename T>
bool whole_list(const cJSON *object, const char *key, int min, int max, T *out, int n)
{
    const cJSON *a = item(object, key);
    if (!a) {
        return true;
    }
    if (!cJSON_IsArray(a) || cJSON_GetArraySize(a) != n) {
        return false;
    }
    for (int i = 0; i < n; i++) {
        if (!whole(cJSON_GetArrayItem(a, i), min, max, out[i])) {
            return false;
        }
    }
    return true;
}

void copy_text(char *out, size_t size, const char *text)
{
    const std::string s = clean_utf8(text, size - 1);
    memset(out, 0, size);
    memcpy(out, s.data(), s.size());
}

void end_text(char *s, size_t size)
{
    s[size - 1] = 0;
    memset(s + strlen(s), 0, size - strlen(s));
}

}  // namespace

bool setup_ok(const Setup &s)
{
    bool ok = s.mode <= kChannels && s.voices >= 1 && s.voices <= 3 && s.split[0] <= s.split[1] &&
              s.split[1] <= 127 && s.on < 1 << kParts;
    for (int i = 0; i < kParts; i++) {
        ok = ok && s.channel[i] >= 1 && s.channel[i] <= 16 && s.transpose[i] >= -kMaxTranspose &&
             s.transpose[i] <= kMaxTranspose;
    }
    return ok;
}

void default_controls(Profile &p)
{
    memset(p.maps, 0, sizeof p.maps);
    p.count = mapping::standard(p.maps);
    p.channel = 0;
    p.transpose = 0;
}

void set_defaults(Profile &p)
{
    memset(&p, 0, sizeof p);
    p.version = kVersion;
    default_controls(p);
    Setup &s = p.play.setup;
    s.mode = kSingle;
    s.voices = 3;
    s.split[0] = 48;
    s.split[1] = 72;
    s.on = (1 << kParts) - 1;
    for (int i = 0; i < kParts; i++) {
        const int id = i * qsid::preset_count() / kParts;  // three different ones
        s.channel[i] = i + 1;
        refer_to_built_in(id, p.play.from[i]);
        p.play.instrument[i] = qsid::preset(id).instrument;
    }
}

bool clean(Profile &p)
{
    if (p.version != kVersion || p.count > mapping::kMaxMaps || p.channel > 16 || p.transpose < -kMaxTranspose ||
        p.transpose > kMaxTranspose || !setup_ok(p.play.setup)) {
        return false;
    }
    end_text(p.device, sizeof p.device);
    end_text(p.name, sizeof p.name);
    for (int i = 0; i < kParts; i++) {
        qsid::Instrument &sound = p.play.instrument[i];
        if (sound.format != qsid::kInstrumentFormat) {
            return false;
        }
        end_text(sound.name, sizeof sound.name);
        end_text(p.play.from[i].name, sizeof p.play.from[i].name);
        qsid::clamp_instrument(sound);
        p.play.edited[i] = p.play.edited[i] != 0;
    }
    int n = 0;
    for (int i = 0; i < p.count; i++) {
        mapping::Map m = p.maps[i];
        if (mapping::clean(m)) {  // a setting this firmware no longer has goes
            p.maps[n++] = m;
        }
    }
    p.count = n;
    memset(p.maps + n, 0, sizeof(mapping::Map) * (mapping::kMaxMaps - n));
    return true;
}

bool same_device(const Profile &p, uint16_t vendor, uint16_t product, const char *device)
{
    if (!p.device[0] || p.vendor != vendor || p.product != product) {
        return false;
    }
    const char *unread = "USB device ";  // usb_midi.cpp calls a keyboard without a name this
    return strncmp(p.device, device, sizeof p.device - 1) == 0 || strncmp(p.device, unread, strlen(unread)) == 0 ||
           strncmp(device, unread, strlen(unread)) == 0;
}

uint32_t fingerprint(const qsid::Instrument &i)
{
    qsid::Instrument copy = i;
    memset(copy.name, 0, sizeof copy.name);
    const uint32_t crc = qsid::crc32(reinterpret_cast<const uint8_t *>(&copy), sizeof copy);
    return crc ? crc : 1;
}

void refer_to_built_in(int id, SoundRef &ref)
{
    const qsid::Instrument &i = qsid::preset(id).instrument;
    ref = {static_cast<int16_t>(id), 0, fingerprint(i), {}};
    memcpy(ref.name, i.name, sizeof ref.name);
}

int find_built_in(const char *name, uint32_t print)
{
    const int n = qsid::preset_count();
    for (int i = 0; i < n; i++) {
        if (strcmp(qsid::preset(i).instrument.name, name) == 0) {
            return i;
        }
    }
    for (int i = 0; i < n && print; i++) {
        if (fingerprint(qsid::preset(i).instrument) == print) {
            return i;
        }
    }
    return -1;
}

// From JSON -----------------------------------------------------------------------

const char *map_from_json(const cJSON *json, mapping::Map &out)
{
    mapping::Map m = {};
    if (!cJSON_IsObject(json) || !mapping::from_name(text_of(json, "source"), m.source) ||
        !mapping::from_name(text_of(json, "target"), m.target)) {
        return kBadMap;
    }
    const char *mode = text_of(json, "mode");
    if (*mode && !mapping::from_name(mode, m.mode)) {
        return kBadMap;
    }
    double print = 0;
    const cJSON *p = item(json, "print");
    if (cJSON_IsNumber(p) && p->valuedouble >= 0 && p->valuedouble <= UINT32_MAX) {
        print = p->valuedouble;
    }
    m.sound = -1;
    if (!whole(item(json, "number"), 0, 127, m.number) || !whole(item(json, "channel"), 0, 16, m.channel) ||
        !whole(item(json, "part"), 0, kParts - 1, m.part) || !whole(item(json, "sound"), -1, INT16_MAX, m.sound)) {
        return kBadMap;
    }
    m.print = static_cast<uint32_t>(print);
    if (cJSON_IsTrue(item(json, "reversed"))) m.flags |= mapping::kReversed;
    if (cJSON_IsTrue(item(json, "jump"))) m.flags |= mapping::kJump;
    if (cJSON_IsTrue(item(json, "standard"))) m.flags |= mapping::kStandard;
    const char *name = text_of(json, "name");
    memcpy(m.name, name, strnlen(name, sizeof m.name - 1));
    mapping::set_defaults(m);
    if (!whole(item(json, "low"), INT16_MIN, INT16_MAX, m.low) ||
        !whole(item(json, "high"), INT16_MIN, INT16_MAX, m.high) || !mapping::clean(m)) {
        return kBadMap;
    }
    out = m;
    return nullptr;
}

const char *setup_from_json(const cJSON *json, Setup &out)
{
    Setup s = out;
    if (const cJSON *mode = item(json, "mode")) {
        s.mode = 0xff;
        for (uint8_t i = 0; i <= kChannels; i++) {
            if (cJSON_IsString(mode) && strcmp(mode->valuestring, kModeNames[i]) == 0) {
                s.mode = i;
            }
        }
    }
    uint8_t on[kParts];
    for (int i = 0; i < kParts; i++) {
        on[i] = s.on >> i & 1;
    }
    if (!whole(item(json, "voices"), 1, 3, s.voices) || !whole_list(json, "split", 0, 127, s.split, 2) ||
        !whole_list(json, "channels", 1, 16, s.channel, kParts) ||
        !whole_list(json, "transpose", -kMaxTranspose, kMaxTranspose, s.transpose, kParts) ||
        !whole_list(json, "on", 0, 1, on, kParts)) {
        return kBadSetup;
    }
    s.on = 0;
    for (int i = 0; i < kParts; i++) {
        s.on |= on[i] << i;
    }
    if (!setup_ok(s)) {
        return kBadSetup;
    }
    out = s;
    return nullptr;
}

const char *profile_from_json(const cJSON *json, Profile &out)
{
    if (!cJSON_IsObject(json) || strcmp(text_of(json, "type"), "quantumsid-keyboard") != 0) {
        return kNoProfile;
    }
    int version = 0;
    if (!whole(item(json, "version"), 0, INT16_MAX, version) || version != 1) {
        return "That file comes from a newer version";
    }
    const std::unique_ptr<Profile> work(new Profile(out));  // large for the stack
    Profile &p = *work;
    copy_text(p.name, sizeof p.name, text_of(json, "name"));
    copy_text(p.device, sizeof p.device, text_of(json, "device"));
    if (!whole(item(json, "vendor"), 0, 0xffff, p.vendor) || !whole(item(json, "product"), 0, 0xffff, p.product) ||
        !whole(item(json, "channel"), 0, 16, p.channel) ||
        !whole(item(json, "transpose"), -kMaxTranspose, kMaxTranspose, p.transpose)) {
        return kNoProfile;
    }
    const cJSON *maps = item(json, "maps");
    if (!cJSON_IsArray(maps)) {
        return kNoProfile;
    }
    memset(p.maps, 0, sizeof p.maps);
    p.count = 0;
    const cJSON *v;
    cJSON_ArrayForEach(v, maps)
    {
        if (p.count >= mapping::kMaxMaps) {
            return "That file has more than 64 controls";
        }
        if (const char *problem = map_from_json(v, p.maps[p.count++])) {
            return problem;
        }
    }
    if (const cJSON *setup = item(json, "setup")) {
        if (const char *problem = setup_from_json(setup, p.play.setup)) {
            return problem;
        }
    }
    const cJSON *sounds = item(json, "sounds");
    if (sounds) {
        if (!cJSON_IsArray(sounds) || cJSON_GetArraySize(sounds) != kParts) {
            return kNoProfile;
        }
        for (int i = 0; i < kParts; i++) {
            const cJSON *s = cJSON_GetArrayItem(sounds, i);
            const cJSON *values = item(s, "values");
            if (!cJSON_IsObject(values)) {
                return kNoProfile;
            }
            qsid::Instrument sound;
            qsid::default_instrument(sound);
            for (const qsid::Field &f : qsid::instrument_fields()) {
                int value = 0;
                const cJSON *number = item(values, f.key);
                if (f.type != qsid::FIELD_TEXT && number && whole(number, INT16_MIN, INT16_MAX, value)) {
                    qsid::field_set(f, &sound, value);
                }
            }
            qsid::set_instrument_name(sound, text_of(s, "name"));
            qsid::clamp_instrument(sound);
            p.play.instrument[i] = sound;
            // It sounds as in the file whatever this board has under that name
            const int id = find_built_in(sound.name, fingerprint(sound));
            refer_to_built_in(std::max(id, 0), p.play.from[i]);
            p.play.edited[i] = id < 0 || fingerprint(sound) != p.play.from[i].print;
        }
    }
    out = p;
    return nullptr;
}

// To JSON -------------------------------------------------------------------------

void targets_to_json(Json &j, const char *key)
{
    static const char *const kKinds[] = {"value", "direct", "press"};
    j.arr(key);
    for (int i = 0; i < static_cast<int>(mapping::Target::Count); i++) {
        mapping::Map m = {};
        m.target = static_cast<mapping::Target>(i);
        mapping::Range r = {0, 0};
        if (!mapping::range_of(m, r)) {
            r = {0, 0};  // a press, or a field, whose range the page has from the field table
        }
        j.obj().str("name", mapping::name_of(m.target)).str("kind", kKinds[static_cast<int>(mapping::kind(m.target))]);
        j.flag("part", mapping::has_part(m.target)).flag("adds", mapping::addable(m.target));
        j.num("low", r.low).num("high", r.high).end_obj();
    }
    j.end_arr();
}

void map_to_json(Json &j, const mapping::Map &m)
{
    j.obj().str("source", mapping::name_of(m.source)).num("number", m.number).num("channel", m.channel);
    j.str("target", mapping::name_of(m.target)).num("part", m.part).str("mode", mapping::name_of(m.mode));
    j.num("low", m.low).num("high", m.high).str("name", m.name);
    if (m.target == mapping::Target::Sound) {
        j.num("sound", m.sound).num("print", m.print);
    }
    j.flag("reversed", m.flags & mapping::kReversed).flag("jump", m.flags & mapping::kJump);
    j.flag("standard", m.flags & mapping::kStandard).flag("adds", mapping::adds(m)).end_obj();
}

void setup_to_json(Json &j, const char *key, const Setup &s)
{
    j.obj(key).str("mode", kModeNames[s.mode]).num("voices", s.voices);
    j.arr("split").num(s.split[0]).num(s.split[1]).end_arr();
    j.arr("channels");
    for (uint8_t c : s.channel) {
        j.num(c);
    }
    j.end_arr().arr("transpose");
    for (int8_t t : s.transpose) {
        j.num(t);
    }
    j.end_arr().arr("on");
    for (int i = 0; i < kParts; i++) {
        j.num(s.on >> i & 1);
    }
    j.end_arr().end_obj();
}

}  // namespace profile
