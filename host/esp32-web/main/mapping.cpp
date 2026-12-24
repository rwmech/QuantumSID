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
constexpr uint8_t kSoundOff = 120;  // ends all notes and cuts off what still fades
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

// More of it is louder, whatever else is set
bool is_loudness(const Map &m)
{
    if (m.target == Target::Field) {
        for (const char *name : {"osc1_sustain", "osc2_sustain", "osc3_sustain"}) {
            if (strcmp(m.name, name) == 0) {
                return true;
            }
        }
    }
    return m.target == Target::Volume || m.target == Target::Part;
}

}  // namespace

// Maps ----------------------------------------------------------------------------

Kind kind(Target t) { return info(t).kind; }
bool has_part(Target t) { return info(t).part; }
bool addable(Target t) { return info(t).addable; }

Target direct_of(uint8_t status, uint8_t number)
{
    if ((status & 0xf0) == 0xe0) {
        return Target::Bend;
    }
    for (int i = direct_index(Target::Vibrato); (status & 0xf0) == 0xb0 && i <= direct_index(Target::Resonance); i++) {
        const Target t = direct_target(i);
        if (t != Target::Bend && info(t).controller == number) {
            return t;
        }
    }
    return Target::Count;
}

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

bool decide(Job &job, int current, int &value)
{
    if (job.alone) {
        value = job.to;
        return (job.both || current == job.from) && value != current;
    }
    return decide(job.map, job.pickup, job.pos, job.presses, current, value);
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

// Takes a map out, and back to rest goes what it had raised. The volume is for keep_volume(). A
// button that was pressed or let go is still told to the sound task.
void Mapper::drop(int i)
{
    const Slot &s = slot_[i];
    if (s.fresh && s.map.mode == Mode::Hold && ended_count_ < kMaxMaps) {
        ended_[ended_count_++] = job_of(s);
    }
    const Map gone = s.map;
    if (kind(gone.target) == Kind::Direct && gone.target != Target::KeyVolume && !adds(gone)) {
        int16_t *base = base_[direct_index(gone.target)];
        for (uint8_t c = 0; c < 16; c++) {
            base[c] = gone.channel == 0 || gone.channel == c + 1 ? info(gone.target).rest : base[c];
        }
    }
    for (int k = i; k + 1 < count_; k++) {
        slot_[k] = slot_[k + 1];
    }
    count_--;
}

// Before and after a change ---------------------------------------------------------

Mapper::Was Mapper::now() const
{
    Was was;
    for (int d = 0; d < kDirects; d++) {
        for (uint8_t c = 0; c < 16; c++) {
            // The SID has one volume, so there the newest one counts for every part. And if the
            // parts hear every channel, so does the newest of everything.
            const bool own = parts_ && d != kVolume;
            const bool needed = parts_ ? plays(c) : c == 0;
            was.has[d][c] = needed ? value(direct_target(d), own ? c : last_[d]) : kUnknown;
        }
    }
    was.level = std::max(level(Target::KeyVolume, last_[kVolume]), 0);
    was.volume = volume();
    was.knob = knob();
    for (int part = 0; part <= kParts; part++) {
        was.added[part] = added(part);
    }
    return was;
}

// The one place that says where the volume is after a change that was not the player moving
// it: where it was, or where the player left the volume of a part if that is louder. With the
// last knob that moved it for all parts, it goes back to that part's.
void Mapper::keep_volume(const Was &was)
{
    bool slider = false;  // whether a part can still move its own
    for (uint8_t c = 0; c < 16; c++) {
        const bool moves = std::any_of(slot_, slot_ + count_, [c](const Slot &s) { return is_slider(s.map, c); });
        base_[kVolume][c] = moves ? base_[kVolume][c] : kLoudest;
        slider = slider || (moves && plays(c));
    }
    if (was.knob && !knob() && slider_ >= 0) {
        last_[kVolume] = heard(slider_channel_) ? slider_channel_ : last_[kVolume];
        hold_ = slider_;
    } else {
        hold_ = std::min(hold_, std::max(was.level, slider_));
    }
    top_ = std::min(top_, std::max(was.volume, slider_));
    most_added_ = std::min(most_added_, std::max(was.added[kParts], 0));
    slider_ = slider ? slider_ : -1;
}

// Sends what is another value now
void Mapper::tell(const Was &was, Out &out)
{
    const Was is = now();
    for (int d = 0; d < kDirects; d++) {
        for (uint8_t c = 0; c < 16; c++) {
            if (is.has[d][c] != kUnknown && is.has[d][c] != was.has[d][c]) {
                message(direct_target(d), parts_ ? c : last_[d], is.has[d][c], out);
            }
        }
    }
    for (int part = 0; part <= kParts; part++) {
        if (is.added[part] != was.added[part]) {
            const Target t = part < kParts ? Target::Field : Target::Volume;
            out.lifted(t, part % kParts, total(t));
        }
    }
}

// What is added to the sound of a part right now: for how many settings, that is enough to see
// one go. For kParts the amount added to the output volume.
int Mapper::added(int part) const
{
    return part == kParts ? total(Target::Volume)
                          : std::count_if(slot_, slot_ + count_, [part](const Slot &s) {
                                return s.amount && s.map.target == Target::Field && s.map.part == part;
                            });
}

// there: the keyboard is, so a button that is still held is let go later, if the player listens to
// its channel then. only: as for silenced()
void Mapper::end_additions(bool there, int only)
{
    touch_.clear();
    for (int i = 0; i < count_; i++) {
        slot_[i].amount = 0;
        slot_[i].down = there && holds(i) && (!only || slot_[i].map.channel || slot_[i].channel == only);
    }
}

// Whether a button is held that has set something for as long as that
bool Mapper::holds(int i) const
{
    const Slot &s = slot_[i];
    return s.down && s.map.mode == Mode::Hold && (kind(s.map.target) == Kind::Value || s.map.target == Target::KeyVolume);
}

// Of the buttons that are held for the same thing as this map the one pressed last, or null
Mapper::Slot *Mapper::latest(const Map &m, int except)
{
    Slot *last = nullptr;
    for (int i = 0; i < count_; i++) {
        if (i != except && holds(i) && same_target(slot_[i].map, m) && (!last || slot_[i].when > last->when)) {
            last = &slot_[i];
        }
    }
    return last;
}

void Mapper::nobody_counts(const Map &m)
{
    for (int i = 0; i < count_; i++) {
        slot_[i].counts = slot_[i].counts && !same_target(slot_[i].map, m);
    }
}

// This button does not count any more, though nobody has let go of it, or what it has set would
// stay as pressed. So only what is still as it has set it changes: to what another button has set
// that is held for the same thing, or as if this one was let go. And nothing gets louder: then it
// stays, and the page shows it. The other button that is held then counts for what is set, or that
// would be nobody's when it goes too. Where the keyboard volume goes is for keep_volume().
// all: the others of this keyboard go too
void Mapper::let_go(int i, Out &out, bool all)
{
    Slot &s = slot_[i];
    const Map &m = s.map;
    if (!holds(i) || kind(m.target) != Kind::Value) {
        return;
    }
    if (!s.counts) {
        s.down = false;
        return;
    }
    Slot *next = all ? nullptr : latest(m, i);
    Mapper *other = out.other();
    Slot *theirs = other ? other->latest(m) : nullptr;
    next = theirs && (!next || theirs->when > next->when) ? theirs : next;
    const int to = next ? next->pressed : scale(m, 0);
    const bool stays = is_loudness(m) && to > s.pressed;
    if (next) {
        next->counts = true;
        next->pressed = stays ? s.pressed : next->pressed;
    }
    if (stays) {
        s.down = s.counts = !next;
        return;
    }
    s.down = s.counts = false;
    if (!is_setting(m.target)) {
        s.pos = 0;
        s.to = static_cast<int16_t>(to);
        s.both = s.fresh;
        s.alone = s.fresh = true;
        s.when = ++clock_;
        out.later();
    } else if (out.get(m.target) == s.pressed && to != s.pressed) {
        out.set(m.target, to);
    }
}

void Mapper::let_go(Out &out)
{
    for (int i = 0; i < count_; i++) {
        let_go(i, out, true);
    }
}

// Only when nothing sounds, because it may be louder than before
void Mapper::normal_volume()
{
    std::fill_n(base_[kVolume], 16, info(Target::KeyVolume).rest);
    hold_ = top_ = kLoudest;
    slider_ = -1;
}

void Mapper::rest(Out &out, int only)
{
    let_go(out);
    const Was was = now();
    end_additions(true, only);
    reset_direct();
    hold_ = was.level;
    keep_volume(was);
    tell(was, out);
}

// The module takes up to 80 ms to fade what a sound off cuts, and only about 1 ms to become
// louder. So the cut goes out now and the volume waits for a note.
void Mapper::unplugged(Out &out)
{
    let_go(out);
    Was was = now();
    end_additions(false, 0);
    reset_direct();
    normal_volume();
    left_count_ = 0;
    memcpy(was.has[kVolume], now().has[kVolume], sizeof was.has[kVolume]);
    tell(was, out);
    if (was.volume < kLoudest) {
        for (uint8_t c = 0; c < 16; c++) {
            if (parts_ ? plays(c) : c == 0) {
                out.module(0xb0 | c, kSoundOff, 0);
            }
        }
        owed_ = true;
    }
}

void Mapper::silenced(int only, Out &out)
{
    Was was = now();
    end_additions(true, only);
    reset_direct();
    normal_volume();
    for (int i = left_count_ - 1; i >= 0; i--) {  // the newest last, so that one counts
        const Left &l = left_[i];
        const bool reaches = heard(l.channel) || strays(Target::KeyVolume, l.channel);
        const bool works = reaches && std::any_of(slot_, slot_ + count_, [&](const Slot &s) {
            return is_slider(s.map, l.channel) && s.map.source == l.source && s.map.number == l.number &&
                   (s.map.channel || !only || only == l.channel + 1);
        });
        if (works) {
            hold_ = l.value;
            slider_ = plays(l.channel) ? l.value : slider_;
            slider_channel_ = plays(l.channel) ? l.channel : slider_channel_;
        }
    }
    owed_ = false;
    for (int d = 0; d < kDirects; d++) {
        std::fill_n(was.has[d], 16, info(direct_target(d)).rest);
    }
    tell(was, out);
}

void Mapper::pay(Out &out)
{
    for (uint8_t c = 0; c < 16 && owed_; c++) {
        if (parts_ ? heard(c) : c == 0) {
            message(Target::KeyVolume, parts_ ? c : last_[kVolume], volume(), out);
        }
    }
}

void Mapper::pay_on(uint8_t channel, Out &out)
{
    if (owed_) {
        out.module(0xb0 | channel, info(Target::KeyVolume).controller, volume());
        owed_ = false;
    }
}

void Mapper::remember(const Map &m, uint8_t channel, int value)
{
    int at = 0;
    while (at < left_count_ && !(left_[at].source == m.source && left_[at].number == m.number && left_[at].channel == channel)) {
        at++;
    }
    left_count_ = std::min(std::max(left_count_, at + 1), kMaxLeft);
    at = std::min(at, kMaxLeft - 1);
    std::copy_backward(left_, left_ + at, left_ + at + 1);
    left_[0] = {m.source, m.number, channel, static_cast<uint8_t>(value)};
}

void Mapper::parts(uint16_t channels, uint16_t on, uint16_t came, Out &out)
{
    Was was = now();
    if (channels != parts_ || on != on_) {
        parts_ = channels;
        on_ = on;
        for (uint8_t c = 0; c < 16 && on_ && !heard(last_[kVolume]); c++) {
            last_[kVolume] = heard(c) ? c : last_[kVolume];
        }
        keep_volume(was);
    }
    for (auto &has : was.has) {
        for (uint8_t c = 0; c < 16; c++) {
            has[c] = (parts_ ? came >> c & 1 : came) ? kUnknown : has[c];
        }
    }
    if (owed_) {  // that waits for a note, whatever the parts do
        memcpy(was.has[kVolume], now().has[kVolume], sizeof was.has[kVolume]);
    }
    tell(was, out);
}

void Mapper::load(const Map *maps, int count, Out &out, bool send)
{
    Was was = now();
    // Whoever calls this has set the transpose, and with send false the sounds and parts come next
    ended_count_ = send ? ended_count_ : 0;
    for (int i = count_ - 1; i >= 0; i--) {
        const Target t = slot_[i].map.target;
        if (t != Target::Transpose && (send || is_setting(t))) {
            let_go(i, out, true);
            drop(i);
        }
    }
    touch_.clear();
    reset_direct();
    hold_ = was.level;
    count_ = 0;
    for (int i = 0; i < count && count_ < kMaxMaps; i++) {
        Map m = maps[i];
        if (clean(m)) {
            put(m);
        }
    }
    learning_ = false;
    index();
    keep_volume(was);
    if (!send) {
        memcpy(was.has, now().has, sizeof was.has);
    }
    tell(was, out);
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

Added Mapper::add(const Map &m, bool learned, Out &out, int *where)
{
    const Was was = now();
    int at = -1;
    const Added result = place(m, learned, was, at, out);
    tell(was, out);
    if (where && result == Added::Ok) {
        *where = at;
    }
    return result;
}

Added Mapper::place(const Map &wanted, bool learned, const Was &was, int &at, Out &out)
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
    Slot stays = {};
    for (int i = count_ - 1; i >= 0; i--) {
        if (goes(slot_[i].map)) {
            give_way(i, m, stays, out);
            drop(i);
        }
    }
    at = put(m);
    take_over(slot_[at], stays);
    index();
    keep_volume(was);
    return Added::Ok;
}

// Before map i goes for m. If it is the same button for the same thing and still held it is let go
// later, and `stays` is what take_over() needs then
void Mapper::give_way(int i, const Map &m, Slot &stays, Out &out)
{
    const Map &old = slot_[i].map;
    if (holds(i) && m.mode == Mode::Hold && same_source(old, m) && same_target(old, m)) {
        stays = slot_[i];
    } else {
        let_go(i, out);
    }
}

void Mapper::take_over(Slot &s, const Slot &stays)
{
    s.down = stays.down;
    s.channel = stays.channel;
    s.pressed = stays.pressed;
    s.when = stays.when;
    s.counts = stays.counts;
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
    const Was was = now();
    Slot stays = {};
    give_way(i, m, stays, out);
    drop(i);
    take_over(slot_[put(m)], stays);
    std::rotate(slot_ + i, slot_ + count_ - 1, slot_ + count_);
    index();
    keep_volume(was);
    tell(was, out);
    return Added::Ok;
}

bool Mapper::remove(int i, Out &out)
{
    if (i < 0 || i >= count_) {
        return false;
    }
    const Was was = now();
    let_go(i, out);
    drop(i);
    index();
    keep_volume(was);
    tell(was, out);
    return true;
}

void Mapper::only(int keep, Out &out)
{
    const Was was = now();
    const Map kept = slot_[keep].map;
    for (int i = count_ - 1; i >= 0; i--) {
        if (i != keep && same_source(slot_[i].map, kept)) {
            let_go(i, out);
            drop(i);
        }
    }
    index();
    keep_volume(was);
    tell(was, out);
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
    return t == Target::Volume ? std::min(sum, most_added_) : sum;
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

// Whether a knob moves the volume of all parts, because none plays on its channel
bool Mapper::knob() const
{
    return std::any_of(slot_, slot_ + count_, [this](const Slot &s) {
        return s.map.target == Target::KeyVolume && !adds(s.map) && s.map.channel && !plays(s.map.channel - 1);
    });
}

// What a part on this channel should have, without additions
int Mapper::level(Target t, uint8_t channel) const
{
    const TargetInfo &d = info(t);
    const int16_t *base = base_[direct_index(t)];
    int v = base[channel];
    for (uint8_t c = 0; c < 16; c++) {
        if (c != channel && base[c] != d.rest && strays(t, c)) {
            v += base[c] - d.rest;
        }
    }
    return t == Target::KeyVolume ? std::min(v, hold_) : v;
}

// And with them
int Mapper::value(Target t, uint8_t channel) const
{
    const TargetInfo &d = info(t);
    int v = level(t, channel);
    for (int i = 0; i < count_; i++) {
        const Slot &s = slot_[i];
        if (s.map.target == t && s.amount && (s.channel == channel + 1 || strays(t, s.channel - 1))) {
            v += slot_[i].amount;
        }
    }
    return std::clamp<int>(v, d.low, t == Target::KeyVolume ? top_ : d.high);
}

uint16_t Mapper::pedal() const
{
    uint16_t down = 0;
    for (uint8_t c = 0; c < 16; c++) {
        down |= plays(c) && wants(Target::Sustain, c) >= 64 ? 1 << c : 0;
    }
    return down;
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
    if (t == Target::KeyVolume && heard(channel)) {
        owed_ = false;
        out.volume(v - d.low);
    }
}

void Mapper::emit(Target t, uint8_t channel, Out &out)
{
    const bool to_all = strays(t, channel);
    for (uint8_t c = 0; c < 16; c++) {
        if (to_all ? parts_ >> c & 1 : c == channel) {
            if (!quiet_) {
                message(t, c, value(t, c), out);
            }
            if (heard(c)) {
                last_[direct_index(t)] = c;
            }
        }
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
    const bool moves_volume = m.target == Target::KeyVolume && (strays(m.target, channel) ? on_ != 0 : heard(channel));

    if (adds(m)) {
        top_ = moves_volume ? kLoudest : top_;
        s.amount = static_cast<int16_t>(amount(m, pos));
        if (kind(m.target) != Kind::Direct) {
            most_added_ = m.target == Target::Volume ? INT16_MAX : most_added_;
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
    s.channel = channel + 1;
    s.pressed = static_cast<int16_t>(pressed && m.mode == Mode::Hold ? scale(m, kFull) : s.pressed);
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
            int16_t &base = base_[direct_index(m.target)][channel];
            const int current = m.target == Target::KeyVolume ? std::min<int>(base, hold_) : base;
            int value = current;
            decide(now, none, pos, pressed, current, value);
            base = static_cast<int16_t>(value);
            if (moves_volume) {
                hold_ = top_ = kLoudest;
            }
            if (m.target == Target::KeyVolume) {
                remember(m, channel, value);
                slider_ = plays(channel) ? value : slider_;
                slider_channel_ = plays(channel) ? channel : slider_channel_;
            }
            emit(m.target, channel, out);
        }
        break;
    case Kind::Value:
        if (!news) {
            break;
        }
        s.when = ++clock_;
        if (m.mode != Mode::Knob) {  // which may not have reached what is set yet
            nobody_counts(m);
            if (Mapper *other = out.other()) {
                other->nobody_counts(m);
            }
            s.counts = pressed && m.mode == Mode::Hold;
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
            s.alone = false;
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
        if (number >= kSoundOff) {
            return false;  // not a knob: all notes off and its like
        }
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
    const Was was = now();
    learned_result_ = place(m, true, was, learned_index_, out);
    learned_++;
    learning_ = false;
    candidate_ = -1;
    if (learned_result_ == Added::Ok) {
        slot_[learned_index_].down = s == Source::Controller && pos > kFull / 2;
        if (m.mode == Mode::Knob && kind(m.target) != Kind::Press) {
            quiet_ = true;
            run(learned_index_, channel, pos, out);
            quiet_ = false;
        }
    }
    tell(was, out);
}

// Mapper: for the sound task --------------------------------------------------------------

uint32_t Mapper::pending(uint32_t after, bool buttons, Job *job) const
{
    const auto sooner = [=](uint32_t when, uint32_t first, const Map &m) {
        return when > after && (!first || when < first) && (!buttons || m.mode == Mode::Hold);
    };
    uint32_t first = 0;
    int at = 0;
    for (int i = 0; i < ended_count_ + count_; i++) {
        const int k = i - ended_count_;
        const bool ended = k < 0;
        if ((ended || slot_[k].fresh) && sooner(ended ? ended_[i].when : slot_[k].when, first, ended ? ended_[i].map : slot_[k].map)) {
            first = ended ? ended_[i].when : slot_[k].when;
            at = i;
        }
    }
    if (first && job) {
        *job = at < ended_count_ ? ended_[at] : job_of(slot_[at - ended_count_]);
    }
    return first;
}

int Mapper::take(Job *out, int max)
{
    int n = 0;
    for (; n < max; n++) {
        const uint32_t when = pending(0, false, &out[n]);
        if (!when) {
            break;
        }
        ended_count_ = static_cast<int>(std::remove_if(ended_, ended_ + ended_count_, [=](const Job &j) { return j.when == when; }) - ended_);
        for (int i = 0; i < count_; i++) {
            if (slot_[i].fresh && slot_[i].when == when) {
                slot_[i].fresh = false;
                slot_[i].presses = 0;
            }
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
