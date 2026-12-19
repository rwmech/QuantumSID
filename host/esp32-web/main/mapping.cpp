/*
 * mapping.cpp
 * Description: what each knob, pad, wheel and the aftertouch of a keyboard does: matching,
 *              ranges, learning, soft takeover, and additions that go back to nothing
 * Status: complete, tested on a PC by tests/mapping_test.cpp
 * Required: common/ instrument tables. No ESP-IDF, so that the PC can test it
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "mapping.h"

#include <string.h>

#include <algorithm>

namespace mapping {
namespace {

constexpr uint8_t kWheel = 1;
constexpr int kTouchToLearn = 24;   // a key pressed to play is often a little heavy already
constexpr int kBendToLearn = 1500;  // a loose wheel sends a little on its own

struct TargetInfo {
    const char *name;  // in requests and files
    Kind kind;
    bool part;
    bool addable;
    uint8_t controller;  // Direct: what the module listens to, 0 for pitch bend
    int16_t low, high;
    int16_t rest;  // Direct: where the module starts
};

constexpr TargetInfo kTargets[] = {
    {"field", Kind::Value, true, true, 0, 0, 0, 0},  // the range comes from the field table
    {"part", Kind::Value, true, false, 0, 0, 1, 0},
    {"volume", Kind::Value, false, true, 0, 0, 255, 0},
    {"chip", Kind::Value, false, false, 0, 0, 2, 0},
    {"curve", Kind::Value, false, false, 0, 0, 19, 0},
    {"transpose", Kind::Value, false, false, 0, -36, 36, 0},
    {"vibrato", Kind::Direct, false, true, 1, 0, 127, 0},
    {"bend", Kind::Direct, false, true, 0, -8192, 8191, 0},
    {"sustain", Kind::Direct, false, false, 64, 0, 127, 0},
    {"keyvolume", Kind::Direct, false, true, 7, 0, 127, 127},
    {"brightness", Kind::Direct, false, true, 74, -64, 63, 0},
    {"resonance", Kind::Direct, false, true, 71, -64, 63, 0},
    {"octaveup", Kind::Press, false, false, 0, 0, 0, 0},
    {"octavedown", Kind::Press, false, false, 0, 0, 0, 0},
    {"nextsound", Kind::Press, true, false, 0, 0, 0, 0},
    {"previoussound", Kind::Press, true, false, 0, 0, 0, 0},
    {"sound", Kind::Press, true, false, 0, 0, 0, 0},
    {"panic", Kind::Press, false, false, 0, 0, 0, 0},
    {"play", Kind::Press, false, false, 0, 0, 0, 0},
    {"stop", Kind::Press, false, false, 0, 0, 0, 0},
    {"nexttune", Kind::Press, false, false, 0, 0, 0, 0},
    {"previoustune", Kind::Press, false, false, 0, 0, 0, 0},
    {"nextsong", Kind::Press, false, false, 0, 0, 0, 0},
};
static_assert(sizeof kTargets / sizeof kTargets[0] == static_cast<size_t>(Target::Count), "one row for each target");

const char *const kSources[] = {"controller", "key", "touch", "bend"};
const char *const kModes[] = {"knob", "toggle", "hold"};
static_assert(sizeof kSources / sizeof kSources[0] == static_cast<size_t>(Source::Count), "one name for each source");
static_assert(sizeof kModes / sizeof kModes[0] == static_cast<size_t>(Mode::Count), "one name for each mode");

const TargetInfo &info(Target t) { return kTargets[static_cast<int>(t)]; }

int direct_index(Target t) { return static_cast<int>(t) - static_cast<int>(Target::Vibrato); }
Target direct_target(int i) { return static_cast<Target>(i + static_cast<int>(Target::Vibrato)); }

bool is_setting(Target t)
{
    return t == Target::Volume || t == Target::Chip || t == Target::Curve || t == Target::Transpose;
}

const qsid::Field *field_of(const Map &m)
{
    const qsid::Field *f = qsid::find_field(qsid::instrument_fields(), m.name);
    return f && f->type != qsid::FIELD_TEXT ? f : nullptr;
}

template <typename T>
bool find_name(const char *name, const char *const *names, T &out)
{
    for (int i = 0; i < static_cast<int>(T::Count); i++) {
        if (strcmp(name, names[i]) == 0) {
            out = static_cast<T>(i);
            return true;
        }
    }
    return false;
}

// Whether this map sets the volume of a channel, and not only adds to it
bool is_slider(const Map &m, uint8_t channel)
{
    return m.target == Target::KeyVolume && !adds(m) && (m.channel == 0 || m.channel == channel + 1);
}

}  // namespace

// Maps ----------------------------------------------------------------------------

Kind kind(Target t) { return info(t).kind; }
bool has_part(Target t) { return info(t).part; }
bool addable(Target t) { return info(t).addable; }

bool range_of(const Map &m, Range &r)
{
    if (m.target == Target::Field) {
        const qsid::Field *f = field_of(m);
        if (!f) {
            return false;
        }
        r = {f->min, f->max};
        return true;
    }
    r = {info(m.target).low, info(m.target).high};
    return kind(m.target) != Kind::Press;
}

bool adds(const Map &m)
{
    const bool at_rest = m.source == Source::Pressure || m.source == Source::Bend ||
                         (m.source == Source::Controller && m.number == kWheel);
    return at_rest && m.mode == Mode::Knob && info(m.target).addable;
}

void set_defaults(Map &m)
{
    Range r;
    m.low = m.high = 0;
    if (!range_of(m, r)) {
        return;
    }
    if (!adds(m)) {
        m.low = r.low;
        m.high = r.high;
    } else if (kind(m.target) == Kind::Direct) {
        const int rest = info(m.target).rest;
        m.high = rest < r.high ? r.high - rest : r.high - r.low;
    } else {
        m.high = (r.high - r.low + 1) / 2;
    }
}

bool clean(Map &m)
{
    if (m.source >= Source::Count || m.target >= Target::Count || m.mode >= Mode::Count || m.number > 127 ||
        m.channel > 16 || m.part >= kParts) {
        return false;
    }
    m.flags &= kReversed | kJump | kStandard;
    m.reserved = 0;
    m.reserved2 = 0;
    m.name[kNameLen - 1] = 0;
    memset(m.name + strlen(m.name), 0, kNameLen - strlen(m.name));
    if (!has_part(m.target)) {
        m.part = 0;
    }
    if (m.target == Target::Sound) {
        for (char &c : m.name) {
            c = c == 0 || (c >= ' ' && c <= '~') ? c : '?';
        }
        if (m.sound < 0) {
            m.sound = -1;
        }
    } else {
        m.sound = 0;
        m.print = 0;
        if (m.target != Target::Field) {
            memset(m.name, 0, sizeof m.name);
        }
    }
    if (m.source == Source::Pressure || m.source == Source::Bend) {
        m.number = 0;
        m.mode = Mode::Knob;
        if (!info(m.target).addable) {
            return false;  // it has no press, and no position that stays
        }
    }
    if (kind(m.target) == Kind::Press) {
        m.mode = Mode::Knob;
        m.low = m.high = 0;
        m.flags &= ~(kReversed | kJump);
        return true;
    }
    if (m.source == Source::Key && m.mode == Mode::Knob) {
        m.mode = Mode::Toggle;
    }
    Range r;
    if (!range_of(m, r)) {
        return false;
    }
    if (adds(m)) {
        m.low = 0;
        m.flags &= ~kJump;
        const int most = m.target == Target::Bend ? r.high : r.high - r.low;
        if (m.high < 1 || m.high > most) {
            set_defaults(m);
        }
        return true;
    }
    if (m.low < r.low || m.high > r.high || m.low >= m.high) {
        set_defaults(m);
    }
    return true;
}

bool same_source(const Map &a, const Map &b)
{
    return a.source == b.source && a.number == b.number &&
           (a.channel == b.channel || a.channel == 0 || b.channel == 0);
}

bool same_target(const Map &a, const Map &b)
{
    if (a.target != b.target || a.part != b.part) {
        return false;
    }
    if (a.target == Target::Sound) {
        return a.sound == b.sound && strcmp(a.name, b.name) == 0;
    }
    return a.target != Target::Field || strcmp(a.name, b.name) == 0;
}

const char *name_of(Source s) { return s < Source::Count ? kSources[static_cast<int>(s)] : ""; }
const char *name_of(Target t) { return t < Target::Count ? info(t).name : ""; }
const char *name_of(Mode m) { return m < Mode::Count ? kModes[static_cast<int>(m)] : ""; }
bool from_name(const char *name, Source &s) { return find_name(name, kSources, s); }
bool from_name(const char *name, Mode &m) { return find_name(name, kModes, m); }

bool from_name(const char *name, Target &t)
{
    for (int i = 0; i < static_cast<int>(Target::Count); i++) {
        if (strcmp(name, kTargets[i].name) == 0) {
            t = static_cast<Target>(i);
            return true;
        }
    }
    return false;
}

int standard(Map out[kMaxMaps])
{
    static constexpr struct {
        Source source;
        uint8_t number;
        Target target;
    } kRows[] = {
        {Source::Controller, kWheel, Target::Vibrato}, {Source::Pressure, 0, Target::Vibrato},
        {Source::Bend, 0, Target::Bend},               {Source::Controller, 64, Target::Sustain},
        {Source::Controller, 7, Target::KeyVolume},    {Source::Controller, 74, Target::Brightness},
        {Source::Controller, 71, Target::Resonance},
    };
    int n = 0;
    for (const auto &row : kRows) {
        Map m = {};
        m.source = row.source;
        m.number = row.number;
        m.target = row.target;
        m.flags = kStandard;
        set_defaults(m);
        out[n++] = m;
    }
    return n;
}

int scale(const Map &m, int pos)
{
    if (m.flags & kReversed) {
        pos = kFull - pos;
    }
    return m.low + ((m.high - m.low) * pos + kFull / 2) / kFull;
}

int amount(const Map &m, int pos)
{
    const int a = m.source == Source::Bend ? (pos - kCentre) * m.high / (kCentre - 1)
                                           : (m.high * pos + kFull / 2) / kFull;
    return m.flags & kReversed ? -a : a;
}

// Takeover ------------------------------------------------------------------------

bool Pickup::turn(int value, int current, bool jump)
{
    if (taken_ && current != wrote_) {
        taken_ = false;  // somebody else set it: a new sound, the page, another knob
    }
    if (!taken_) {
        const bool passed = known_ && std::min<int>(at_, value) <= current && current <= std::max<int>(at_, value);
        taken_ = jump || value == current || passed;
    }
    known_ = true;
    at_ = static_cast<int16_t>(value);
    if (taken_) {
        wrote_ = at_;
    }
    return taken_;
}

bool decide(const Map &m, Pickup &p, int pos, uint8_t presses, int current, int &value)
{
    switch (m.mode) {
    case Mode::Toggle:
        if (presses % 2 == 0) {
            return false;
        }
        value = current - m.low > m.high - current ? m.low : m.high;
        return true;
    case Mode::Hold:
        value = scale(m, pos > kFull / 2 ? kFull : 0);
        return value != current;
    default:
        value = scale(m, pos);
        // A value outside the range of the knob is taken over at that end of it
        return p.turn(value, std::clamp<int>(current, m.low, m.high), m.flags & kJump) && value != current;
    }
}

// Aftertouch ----------------------------------------------------------------------

void Touch::clear()
{
    memset(key_, 0, sizeof key_);
    memset(top_, 0, sizeof top_);
    memset(whole_, 0, sizeof whole_);
}

bool Touch::key(uint8_t channel, uint8_t note, uint8_t v)
{
    const uint8_t before = value(channel);
    const uint8_t old = key_[channel][note];
    key_[channel][note] = v;
    if (v >= top_[channel]) {
        top_[channel] = v;
    } else if (old == top_[channel]) {
        top_[channel] = *std::max_element(key_[channel], key_[channel] + 128);
    }
    return value(channel) != before;
}

bool Touch::whole(uint8_t channel, uint8_t v)
{
    const uint8_t before = value(channel);
    whole_[channel] = v;
    return value(channel) != before;
}

bool Touch::key_up(uint8_t channel, uint8_t note, bool last)
{
    const uint8_t before = value(channel);
    if (last) {
        memset(key_[channel], 0, sizeof key_[channel]);
        top_[channel] = whole_[channel] = 0;
    } else if (key_[channel][note]) {
        key(channel, note, 0);
    }
    return value(channel) != before;
}

// Mapper: the list ------------------------------------------------------------------

Mapper::Mapper()
{
    reset_direct();
    index();
}

void Mapper::index()
{
    uint32_t keys[4] = {}, controllers[4] = {};
    bool others[2] = {};
    for (int i = 0; i < count_; i++) {
        const Map &m = slot_[i].map;
        switch (m.source) {
        case Source::Key:
            keys[m.number / 32] |= 1u << m.number % 32;
            break;
        case Source::Controller:
            controllers[m.number / 32] |= 1u << m.number % 32;
            break;
        default:
            others[m.source == Source::Bend] = true;
            break;
        }
    }
    for (int i = 0; i < 4; i++) {
        keys_[i] = keys[i];
        controllers_[i] = controllers[i];
    }
    others_[0] = others[0];
    others_[1] = others[1];
}

bool Mapper::listens(uint8_t status, uint8_t number) const
{
    if (learning_) {
        return true;
    }
    number &= 127;
    switch (status & 0xf0) {
    case 0x80:
    case 0x90:
        return keys_[number / 32] >> number % 32 & 1;
    case 0xb0:
        return controllers_[number / 32] >> number % 32 & 1;
    case 0xa0:
    case 0xd0:
        return others_[0];
    case 0xe0:
        return others_[1];
    default:
        return false;
    }
}

void Mapper::reset_direct()
{
    for (int d = 0; d < kDirects; d++) {
        for (int16_t &v : base_[d]) {
            v = info(direct_target(d)).rest;
        }
    }
}

int Mapper::put(const Map &m)
{
    Slot &s = slot_[count_];
    s = Slot();
    s.map = m;
    s.uid = next_uid_++;
    return count_++;
}

// Puts back to rest whatever this map has raised
void Mapper::quiet(int i, Out &out)
{
    Slot &s = slot_[i];
    const Target t = s.map.target;
    if (adds(s.map)) {
        if (!s.amount) {
            return;
        }
        s.amount = 0;
        if (kind(t) == Kind::Direct) {
            emit(t, s.channel - 1, out);
        } else {
            out.lifted(t, s.map.part, total(t));
        }
    } else if (kind(t) == Kind::Direct) {
        int16_t *base = base_[direct_index(t)];
        for (uint8_t c = 0; c < 16; c++) {
            if (base[c] != info(t).rest && (s.map.channel == 0 || s.map.channel == c + 1)) {
                base[c] = info(t).rest;
                emit(t, c, out);
            }
        }
    }
}

// A volume map is gone, and nothing may get louder by that. One for a channel no part plays on
// leaves the slider that a part moved last. Without one the module keeps what it has.
void Mapper::own_volume(const Map &gone, int before, Out &out)
{
    const uint8_t own = slider_ - 1;
    if (slider_ && plays(own) && gone.channel && !plays(gone.channel - 1) &&
        value(Target::KeyVolume, own) == base_[kVolume][own]) {
        last_[kVolume] = own;
    } else if (volume() > before) {
        base_[kVolume][last_[kVolume]] -= volume() - before;
        slider_ = last_[kVolume] + 1;
    }
    if (volume() != before) {
        to_parts(Target::KeyVolume, out);
    }
}

// A volume that stayed although its map is gone must not hold down what moves it next
void Mapper::free_volume()
{
    for (uint8_t c = 0; c < 16; c++) {
        if (std::none_of(slot_, slot_ + count_, [c](const Slot &s) { return is_slider(s.map, c); })) {
            base_[kVolume][c] = info(Target::KeyVolume).rest;
            slider_ = slider_ == c + 1 ? 0 : slider_;
        }
    }
}

void Mapper::drop(int i, Out &out)
{
    const Map gone = slot_[i].map;
    const int before = volume();
    if (gone.target != Target::KeyVolume) {
        quiet(i, out);
    }
    for (uint8_t c = 0; c < 16; c++) {
        if (!plays(c) && is_slider(gone, c)) {
            base_[kVolume][c] = info(Target::KeyVolume).rest;
        }
    }
    for (int k = i; k + 1 < count_; k++) {
        slot_[k] = slot_[k + 1];
    }
    count_--;
    if (gone.target == Target::KeyVolume) {
        own_volume(gone, before, out);
    }
    recount(gone, out);
}

void Mapper::rest(Out &out)
{
    touch_.clear();
    for (int i = 0; i < count_; i++) {
        quiet(i, out);
        slot_[i].down = false;
    }
    const int left = volume();
    free_volume();
    slider_ = 0;
    if (volume() != left) {
        to_parts(Target::KeyVolume, out);
    }
}

void Mapper::load(const Map *maps, int count, Out &out)
{
    touch_.clear();
    while (count_) {
        drop(count_ - 1, out);
    }
    for (int i = 0; i < count && count_ < kMaxMaps; i++) {
        Map m = maps[i];
        if (clean(m)) {
            put(m);
        }
    }
    learning_ = false;
    index();
}

uint64_t Mapper::waiting() const
{
    uint64_t mask = 0;
    for (int i = 0; i < count_; i++) {
        if (slot_[i].pickup.waiting()) {
            mask |= 1ull << i;
        }
    }
    return mask;
}

Added Mapper::add(const Map &wanted, bool learned, Out &out, int *where)
{
    Map m = wanted;
    if (!clean(m)) {
        return Added::Useless;
    }
    m.flags &= ~kStandard;
    const bool raises = adds(m);
    const auto goes = [&](const Map &old) {
        if (same_source(old, m) && same_target(old, m)) {
            return true;
        }
        return learned && ((same_source(old, m) && (old.flags & kStandard)) ||
                           (same_target(old, m) && adds(old) == raises && (!raises || old.source == m.source)));
    };
    // Counted before anything is removed, so that a refusal changes nothing
    int left = 0, per_source = 0;
    for (int i = 0; i < count_; i++) {
        if (!goes(slot_[i].map)) {
            left++;
            per_source += same_source(slot_[i].map, m);
        }
    }
    if (left >= kMaxMaps) {
        return Added::Full;
    }
    if (per_source >= kMaxPerSource) {
        return Added::TooMany;
    }
    for (int i = count_ - 1; i >= 0; i--) {
        if (goes(slot_[i].map)) {
            drop(i, out);
        }
    }
    const int at = put(m);
    recount(m, out);
    if (where) {
        *where = at;
    }
    index();
    return Added::Ok;
}

Added Mapper::replace(int i, const Map &wanted, Out &out)
{
    Map m = wanted;
    if (i < 0 || i >= count_ || !clean(m)) {
        return Added::Useless;
    }
    m.flags &= ~kStandard;
    int per_source = 0;
    for (int k = 0; k < count_; k++) {
        per_source += k != i && same_source(slot_[k].map, m);
    }
    if (per_source >= kMaxPerSource) {
        return Added::TooMany;
    }
    drop(i, out);
    put(m);
    std::rotate(slot_ + i, slot_ + count_ - 1, slot_ + count_);
    recount(m, out);
    index();
    return Added::Ok;
}

bool Mapper::remove(int i, Out &out)
{
    if (i < 0 || i >= count_) {
        return false;
    }
    drop(i, out);
    index();
    return true;
}

// Mapper: messages -------------------------------------------------------------------

int Mapper::total(Target t) const
{
    int sum = 0;
    for (int i = 0; i < count_; i++) {
        if (slot_[i].map.target == t) {
            sum += slot_[i].amount;
        }
    }
    return sum;
}

// Something was made for this channel, and no part plays on it
bool Mapper::strays(Target t, uint8_t channel) const
{
    if (!parts_ || parts_ >> channel & 1) {
        return false;
    }
    for (int i = 0; i < count_; i++) {
        if (slot_[i].map.target == t && slot_[i].map.channel == channel + 1) {
            return true;
        }
    }
    return false;
}

// What a part on this channel should have now
int Mapper::value(Target t, uint8_t channel) const
{
    const TargetInfo &d = info(t);
    const int16_t *base = base_[direct_index(t)];
    int v = base[channel];
    for (uint8_t c = 0; c < 16; c++) {
        if (c != channel && base[c] != d.rest && strays(t, c)) {
            v += base[c] - d.rest;
        }
    }
    for (int i = 0; i < count_; i++) {
        const Slot &s = slot_[i];
        if (s.map.target == t && s.amount && (s.channel == channel + 1 || strays(t, s.channel - 1))) {
            v += slot_[i].amount;
        }
    }
    return std::clamp<int>(v, d.low, d.high);
}

void Mapper::message(Target t, uint8_t channel, int v, Out &out)
{
    const TargetInfo &d = info(t);
    if (t == Target::Bend) {
        const int raw = v + kCentre;
        out.module(0xe0 | channel, raw & 127, raw >> 7);
    } else {
        out.module(0xb0 | channel, d.controller, v - d.low);
    }
}

void Mapper::emit(Target t, uint8_t channel, Out &out)
{
    const bool to_all = strays(t, channel);
    for (uint8_t c = 0; c < 16; c++) {
        if (to_all ? parts_ >> c & 1 : c == channel) {
            message(t, c, value(t, c), out);
            if (!parts_ || parts_ >> c & 1) {
                last_[direct_index(t)] = c;
            }
        }
    }
}

// Sends a part what it should have, without any change
void Mapper::again(Target t, uint8_t channel, Out &out) const
{
    // The SID has one volume, so there the newest one counts for every part
    message(t, channel, value(t, t == Target::KeyVolume ? last_[direct_index(t)] : channel), out);
}

void Mapper::to_parts(Target t, Out &out) const
{
    for (uint8_t c = 0; c < 16; c++) {
        if (parts_ ? plays(c) : c == last_[direct_index(t)]) {
            again(t, c, out);
        }
    }
}

// A map for a channel no part plays on makes whatever is held on that channel count for all
// parts, and they lose it with the last such map. So when one has come or gone, all get theirs
// again, or they would jump with the next message.
void Mapper::recount(const Map &m, Out &out) const
{
    if (kind(m.target) == Kind::Direct && m.channel && !plays(m.channel - 1)) {
        to_parts(m.target, out);
    }
}

void Mapper::resend(uint8_t channel, Out &out) const
{
    for (int d = 0; d < kDirects; d++) {
        again(direct_target(d), channel ? channel - 1 : last_[d], out);
    }
}

void Mapper::run(int i, uint8_t channel, int pos, Out &out)
{
    Slot &s = slot_[i];
    const Map &m = s.map;
    const bool down = pos > kFull / 2;
    const bool changed = down != s.down;
    const bool pressed = down && changed;
    s.down = down;

    if (adds(m)) {
        s.amount = static_cast<int16_t>(amount(m, pos));
        if (kind(m.target) != Kind::Direct) {
            out.lifted(m.target, m.part, total(m.target));
            return;
        }
        const uint8_t before = s.channel;
        s.channel = channel + 1;
        if (before && before != s.channel) {
            emit(m.target, before - 1, out);
        }
        emit(m.target, channel, out);
        return;
    }
    // Of a button only the press counts, or with Hold the press and the release
    const bool news = m.mode == Mode::Knob || (m.mode == Mode::Hold ? changed : pressed);
    switch (kind(m.target)) {
    case Kind::Press:
        if (pressed) {
            out.press(m);
        }
        break;
    case Kind::Direct:
        if (news) {
            // The module does not say what it has, so there is nothing to wait for
            Map now = m;
            now.flags |= kJump;
            Pickup none;
            if (m.target == Target::KeyVolume) {
                free_volume();
                slider_ = plays(channel) ? channel + 1 : slider_;
            }
            int16_t &base = base_[direct_index(m.target)][channel];
            int value = base;
            decide(now, none, pos, pressed, base, value);
            base = static_cast<int16_t>(value);
            emit(m.target, channel, out);
        }
        break;
    case Kind::Value:
        if (!news) {
            break;
        }
        if (is_setting(m.target)) {
            int value;
            if (decide(m, s.pickup, pos, pressed, out.get(m.target), value)) {
                out.set(m.target, value);
            }
        } else {
            s.pos = static_cast<int16_t>(pos);
            s.presses += pressed;
            s.fresh = true;
            out.later();
        }
        break;
    }
}

bool Mapper::spread(Source source, uint8_t number, uint8_t channel, int pos, bool heard, Out &out)
{
    bool used = false;
    for (int i = 0; i < count_; i++) {
        const Map &m = slot_[i].map;
        if (m.source == source && m.number == number && (m.channel ? m.channel == channel + 1 : heard)) {
            run(i, channel, pos, out);
            used = true;
        }
    }
    return used;
}

bool Mapper::feed(uint8_t status, uint8_t data1, uint8_t data2, bool heard, Out &out)
{
    const uint8_t channel = status & 15;
    Source source;
    uint8_t number = 0;
    int pos;
    switch (status & 0xf0) {
    case 0x80:
    case 0x90:
        source = Source::Key;
        number = data1 & 127;
        pos = (status & 0x10) && data2 ? kFull : 0;
        break;
    case 0xb0:
        source = Source::Controller;
        number = data1 & 127;
        pos = (data2 & 127) * (kFull / 127);
        break;
    case 0xa0:
    case 0xd0: {
        const bool changed = (status & 0xf0) == 0xa0 ? touch_.key(channel, data1 & 127, data2 & 127)
                                                     : touch_.whole(channel, data1 & 127);
        if (!changed) {
            return true;
        }
        source = Source::Pressure;
        pos = touch_.value(channel) * (kFull / 127);
        break;
    }
    case 0xe0:
        source = Source::Bend;
        pos = (data1 & 127) | (data2 & 127) << 7;
        break;
    default:
        return false;
    }
    if (learning_ && hear(source, number, channel, pos, out)) {
        return true;
    }
    return spread(source, number, channel, pos, heard, out);
}

void Mapper::key_up(uint8_t channel, uint8_t note, bool last, bool heard, Out &out)
{
    if (touch_.active(channel) && touch_.key_up(channel, note, last)) {
        spread(Source::Pressure, 0, channel, touch_.value(channel) * (kFull / 127), heard, out);
    }
}

// Mapper: learning ---------------------------------------------------------------------

void Mapper::learn(const Map &what)
{
    what_ = what;
    candidate_ = -1;
    learning_ = true;
}

// True if learning used the message up
bool Mapper::hear(Source s, uint8_t number, uint8_t channel, int pos, Out &out)
{
    const bool can_add = info(what_.target).addable;
    switch (s) {
    case Source::Key:
        if (pos) {
            candidate_ = number;
            candidate_channel_ = channel;
            return true;
        }
        if (candidate_ != number || candidate_channel_ != channel) {
            return false;  // it was down before learning started
        }
        break;
    case Source::Pressure:
        if (!can_add || pos < kTouchToLearn * (kFull / 127)) {
            return false;
        }
        break;
    case Source::Bend:
        if (!can_add || (pos > kCentre - kBendToLearn && pos < kCentre + kBendToLearn)) {
            return false;
        }
        break;
    default:
        // Letting go of a pedal or button that was down before is not a choice, and what
        // it did has to end
        if (pos == 0) {
            for (int i = 0; i < count_; i++) {
                if (slot_[i].down && slot_[i].map.source == s && slot_[i].map.number == number) {
                    return false;
                }
            }
        }
        break;
    }
    finish(s, number, channel, pos, out);
    return true;
}

void Mapper::finish(Source s, uint8_t number, uint8_t channel, int pos, Out &out)
{
    Map m = what_;
    m.source = s;
    m.number = s == Source::Key || s == Source::Controller ? number : 0;
    m.channel = channel + 1;
    m.flags = 0;
    // A button sends its full value at once, a knob passes other values first
    const bool button = s == Source::Key || (s == Source::Controller && number != kWheel && pos == kFull);
    m.mode = button ? Mode::Toggle : Mode::Knob;
    set_defaults(m);
    learned_index_ = -1;
    learned_result_ = add(m, true, out, &learned_index_);
    learned_++;
    learning_ = false;
    candidate_ = -1;
    if (learned_result_ == Added::Ok) {
        slot_[learned_index_].down = s == Source::Controller && pos > kFull / 2;
        if (m.mode == Mode::Knob && kind(m.target) != Kind::Press) {
            run(learned_index_, channel, pos, out);
        }
    }
}

// Mapper: for the sound task --------------------------------------------------------------

int Mapper::take(Job *out, int max)
{
    int n = 0;
    for (int i = 0; i < count_ && n < max; i++) {
        Slot &s = slot_[i];
        if (s.fresh) {
            out[n++] = {s.uid, s.map, s.pickup, s.pos, s.presses};
            s.fresh = false;
            s.presses = 0;
        }
    }
    return n;
}

void Mapper::settle(const Job &job)
{
    for (int i = 0; i < count_; i++) {
        if (slot_[i].uid == job.uid) {
            slot_[i].pickup = job.pickup;
            return;
        }
    }
}

void Mapper::lift(int part, bool single, qsid::Instrument &instrument) const
{
    for (int i = 0; i < count_; i++) {
        const Slot &s = slot_[i];
        if (s.amount && s.map.target == Target::Field && (single ? part == 0 : s.map.part == part)) {
            if (const qsid::Field *f = field_of(s.map)) {
                qsid::field_set(*f, &instrument, qsid::field_get(*f, &instrument) + s.amount);
            }
        }
    }
}

}  // namespace mapping
