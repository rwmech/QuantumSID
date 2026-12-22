/*
 * setups.cpp
 * Description: the setups of the mapper on the main board, see setups.h and docs/mapper.md
 * Status: complete for the keys of each device, tested on a PC by main_board/tests/setups_test.cpp
 * Required: setups.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "setups.h"

#include <stdio.h>
#include <string.h>

#include <string>

namespace setups {

using notation::Control;
using notation::Doc;
using notation::Does;

namespace {

const char *const kKinds[] = {"other", "sid", "sampler", "synth", "gear"};

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

// A name from outside as read() would have it in quotes: cleaned as names from the radio are,
// cut where a letter of UTF-8 ends, and ' for a quote, which a name in quotes cannot hold
template <size_t N>
void quoted_name(char (&to)[N], const char *from, size_t size)
{
    const std::string clean = clean_utf8(std::string(from, strnlen(from, size)).c_str(), N - 1);
    size_t n = 0;
    for (size_t i = 0; i < clean.size() && n < N - 1; i++) {
        to[n++] = clean[i] == '"' ? '\'' : clean[i];
    }
    to[n] = 0;
}

bool same_id(const uint8_t a[6], const uint8_t b[6]) { return memcmp(a, b, 6) == 0; }

bool key_taken(const Doc &doc, const char *key)
{
    for (int i = 0; i < doc.devices; i++) {
        if (strcmp(doc.device[i].key, key) == 0) {
            return true;
        }
    }
    for (int i = 0; i < doc.instruments; i++) {
        if (strcmp(doc.instrument[i].key, key) == 0) {
            return true;
        }
    }
    return false;
}

// A short name for something new in the text, from its name, or `fallback` and a number
void make_key(const Doc &doc, const char *name, const char *fallback, char (&key)[notation::kKeyLen + 1])
{
    char base[notation::kKeyLen + 1] = "";
    size_t n = 0;
    bool dash = false;
    for (size_t i = 0; name && name[i] && n < notation::kKeyLen; i++) {
        const char c = lower(name[i]);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            if (dash && n) {
                base[n++] = '-';
            }
            if (n < notation::kKeyLen) {
                base[n++] = c;
            }
            dash = false;
        } else {
            dash = true;
        }
    }
    base[n] = 0;
    if (!notation::key_ok(base)) {
        snprintf(base, sizeof base, "%s", fallback);
    }
    snprintf(key, sizeof key, "%s", base);
    for (int i = 2; i < 100 && (key_taken(doc, key) || !notation::key_ok(key)); i++) {
        char end[4];
        snprintf(end, sizeof end, "%d", i);
        const size_t room = notation::kKeyLen - 1 - strlen(end);
        snprintf(key, sizeof key, "%.*s-%s", static_cast<int>(room), base, end);
    }
}

void mark(State &s, Is is, Why why, uint8_t which)
{
    if (static_cast<int>(is) > static_cast<int>(s.is)) {
        s = State{is, why, which};
    }
}

bool keys_line(const notation::Line &l) { return l.source.control == Control::Keys && l.source.channel == 0; }

const Conductor::View::Unit *unit_at(const Conductor::View &v, int place)
{
    return place >= 1 && place <= Conductor::kPlaces && v.unit[place - 1].place == place ? &v.unit[place - 1] : nullptr;
}

int place_of_id(const Conductor::View &v, const uint8_t id[6])
{
    for (const auto &u : v.unit) {
        if (u.place && same_id(u.id, id)) {
            return u.place;
        }
    }
    return 0;
}

// What one device plays by the lines in `keep`, sorted by their lowest key, with the chosen one
// in between. False if that takes more parts than there are
bool build(const Doc &doc, const Conductor::View &v, Applied &a, const uint16_t *keep, int kept, devices::Setup &s)
{
    s = devices::Setup();
    int next = 0;
    const auto gap = [&](int low, int high) {
        if (s.parts < devices::kParts) {
            devices::Part &p = s.part[s.parts];
            p.low = static_cast<uint8_t>(low);
            p.high = static_cast<uint8_t>(high);
            p.count = 1;
            p.target[0] = devices::Target{1, {}, 0};
        }
        s.parts++;
    };
    for (int k = 0; k < kept; k++) {
        const notation::Line &line = doc.line[keep[k]];
        if (line.source.low > next) {
            gap(next, line.source.low - 1);
        }
        next = line.source.high + 1;
        if (s.parts >= devices::kParts) {
            s.parts++;
            continue;
        }
        devices::Part &p = s.part[s.parts++];
        p.low = line.source.low;
        p.high = line.source.high;
        State &state = a.line[keep[k]];
        for (int t = line.first; t < line.first + line.count; t++) {
            const notation::Target &x = doc.target[t];
            devices::Target to = {};
            to.transpose = x.transpose;
            if (x.does == Does::Chosen) {
                to.chosen = 1;
            } else if (x.does == Does::Play) {
                const Conductor::View::Unit *const u = unit_at(v, a.place_of[x.instrument]);
                if (!u) {
                    mark(state, Is::Waits, Why::InstrumentAway, x.instrument);
                    continue;
                }
                memcpy(to.id, u->id, sizeof to.id);
            } else {
                continue;  // none
            }
            if (p.count == devices::kTargets) {
                mark(state, Is::NotBuilt, Why::Targets, 0);
                break;
            }
            p.target[p.count++] = to;
        }
    }
    if (next <= 127) {
        gap(next, 127);
    }
    return s.parts <= devices::kParts;
}

}  // namespace

bool name_ok(const char *name)
{
    if (!name) {
        return false;
    }
    const size_t n = strnlen(name, kNameLen + 1);
    if (n < 1 || n > static_cast<size_t>(kNameLen)) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        const char c = name[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) {
            return false;
        }
    }
    return true;
}

bool same_name(const char *a, const char *b)
{
    size_t i = 0;
    for (; i <= static_cast<size_t>(kNameLen) && a[i] && b[i]; i++) {
        if (lower(a[i]) != lower(b[i])) {
            return false;
        }
    }
    return i <= static_cast<size_t>(kNameLen) && !a[i] && !b[i];
}

const char *kind_name(uint8_t kind) { return kind < sizeof kKinds / sizeof kKinds[0] ? kKinds[kind] : kKinds[0]; }

bool kind_of(const char *name, uint8_t &kind)
{
    for (size_t k = 0; k < sizeof kKinds / sizeof kKinds[0]; k++) {
        if (strcmp(name, kKinds[k]) == 0) {
            kind = static_cast<uint8_t>(k);
            return true;
        }
    }
    return false;
}

bool same(const devices::Setup &a, const devices::Setup &b)
{
    if (a.parts != b.parts || a.parts > devices::kParts) {
        return false;
    }
    for (int p = 0; p < a.parts; p++) {
        const devices::Part &x = a.part[p], &y = b.part[p];
        if (x.low != y.low || x.high != y.high || x.count != y.count || x.count > devices::kTargets) {
            return false;
        }
        for (int t = 0; t < x.count; t++) {
            if (!devices::same(x.target[t], y.target[t])) {
                return false;
            }
        }
    }
    return true;
}

void apply(const Doc &doc, const Conductor::View &v, Applied &a, Work &work)
{
    a = Applied();
    for (int8_t &d : a.device_of) {
        d = -1;
    }
    // Devices: by maker, product and name, then by maker and product
    bool taken[devices::kDevices] = {};
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < doc.devices; i++) {
            const notation::Device &want = doc.device[i];
            for (int d = 0; a.device_of[i] < 0 && d < devices::kDevices; d++) {
                const auto &dev = v.device[d];
                char name[notation::kNameLen + 1];
                quoted_name(name, dev.name, sizeof dev.name);
                if (dev.plugged && !taken[d] && dev.vendor == want.vendor && dev.product == want.product &&
                    (pass == 1 || strcmp(name, want.name) == 0)) {
                    a.device_of[i] = static_cast<int8_t>(d);
                    taken[d] = true;
                }
            }
        }
    }
    // Instruments in the band: by kind and name, then by kind if only one of it is left
    bool used[Conductor::kPlaces] = {};
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < doc.instruments; i++) {
            uint8_t kind;
            if (a.place_of[i] || !kind_of(doc.instrument[i].kind, kind)) {
                continue;
            }
            int found = 0, count = 0;
            for (const auto &u : v.unit) {
                if (!u.place || used[u.place - 1] || u.kind != kind) {
                    continue;
                }
                if (pass == 1) {
                    found = u.place;
                    count++;
                    continue;
                }
                char called[notation::kNameLen + 1], own[notation::kNameLen + 1];
                quoted_name(called, u.called, sizeof u.called);
                quoted_name(own, u.name, sizeof u.name);
                if (strcmp(called, doc.instrument[i].name) == 0 || strcmp(own, doc.instrument[i].name) == 0) {
                    found = u.place;
                    count = 1;
                    break;
                }
            }
            if (count == 1) {
                a.place_of[i] = static_cast<uint8_t>(found);
                used[found - 1] = true;
            }
        }
    }
    // What runs, what waits and what is not built yet
    for (int l = 0; l < doc.lines && l < notation::kMostLines; l++) {
        const notation::Source &s = doc.line[l].source;
        if (s.control != Control::Keys) {
            mark(a.line[l], Is::NotBuilt, Why::Knobs, 0);
        } else if (s.channel != 0) {
            mark(a.line[l], Is::NotBuilt, Why::Channel, 0);
        } else if (a.device_of[s.device] < 0) {
            mark(a.line[l], Is::Waits, Why::DeviceAway, s.device);
        }
    }
    for (int i = 0; i < doc.devices; i++) {
        const int d = a.device_of[i];
        if (d < 0) {
            continue;
        }
        uint16_t *const keep = work.keep;
        int kept = 0;
        for (int l = 0; l < doc.lines; l++) {
            const notation::Line &line = doc.line[l];
            if (keys_line(line) && line.source.device == i) {
                int at = kept++;
                while (at > 0 && doc.line[keep[at - 1]].source.low > line.source.low) {
                    keep[at] = keep[at - 1];
                    at--;
                }
                keep[at] = static_cast<uint16_t>(l);
            }
        }
        // The highest lines go until the parts fit. What build() says of the others is the same each time
        devices::Setup s;
        while (!build(doc, v, a, keep, kept, s)) {
            kept--;
            a.line[keep[kept]] = State{Is::NotBuilt, Why::Parts, 0};
        }
        if (devices::clean(s)) {
            a.named[d] = true;
            a.plays[d] = s;
        }
    }
}

void why_text(const Doc &doc, const State &s, char *out, size_t room)
{
    const char *const device = s.which < doc.devices ? doc.device[s.which].key : "";
    const char *const instrument = s.which < doc.instruments ? doc.instrument[s.which].key : "";
    switch (s.why) {
    case Why::DeviceAway: snprintf(out, room, "Waits for %s to be plugged in", device); break;
    case Why::InstrumentAway: snprintf(out, room, "Waits for %s to be in the band", instrument); break;
    case Why::Knobs: snprintf(out, room, "Not built yet: knobs, pads, bend and touch of a setup. The knob icons on the page work as before"); break;
    case Why::Channel: snprintf(out, room, "Not built yet: keys of one MIDI channel. Keys of all channels, with *, play"); break;
    case Why::Later:
        snprintf(out, room, "%s", s.which == static_cast<uint8_t>(notation::Later::Declaration) ? "Not built yet: this kind of declaration"
                                  : s.which == static_cast<uint8_t>(notation::Later::Source) ? "Not built yet: this control, or what it is declared with"
                                                                                               : "Not built yet: a target on this line");
        break;
    case Why::Parts: snprintf(out, room, "Not built yet: more than %d parts of the keys of one device", devices::kParts); break;
    case Why::Targets: snprintf(out, room, "Not built yet: more than %d instruments on one part. The first %d play", devices::kTargets, devices::kTargets); break;
    default: snprintf(out, room, "Plays");
    }
}

// Writing back ------------------------------------------------------------------------------

namespace {

struct Text {
    char *p;
    size_t room, n;
    bool full;
    void add(const char *s, size_t len)
    {
        if (full || len > room - n) {
            full = true;
            return;
        }
        memcpy(p + n, s, len);
        n += len;
    }
    void add(const char *s) { add(s, strlen(s)); }
};

// The first word of a line, after spaces
bool first_word(const char *line, size_t n, const char *word)
{
    size_t i = 0;
    while (i < n && (line[i] == ' ' || line[i] == '\t')) {
        i++;
    }
    const size_t w = strlen(word);
    return n - i >= w && memcmp(line + i, word, w) == 0 && (n - i == w || line[i + w] == ' ' || line[i + w] == '\t');
}

}  // namespace

const char *write_back(const char *text, size_t len, const Doc &doc, const Applied &a, const Conductor::View &v, int d,
                       const devices::Setup &plays, Work &room_for, char *out, size_t room, size_t &written)
{
    written = 0;
    Doc &work = room_for.doc;
    if (d < 0 || d >= devices::kDevices || !v.device[d].plugged || len > notation::kMostBytes || room < 2) {
        return "That device is not plugged in";
    }
    work = doc;
    int dev = -1;
    for (int i = 0; i < doc.devices; i++) {
        if (a.device_of[i] == d) {
            dev = i;
        }
    }
    const bool plain = same(plays, devices::start());
    int carried = 0;  // instruments that wait, in a part of their own
    Work::Waiting *const waiting = room_for.waiting;
    for (int l = 0; dev >= 0 && l < doc.lines; l++) {
        const notation::Line &line = doc.line[l];
        if (!keys_line(line) || line.source.device != dev) {
            continue;
        }
        for (int t = line.first; t < line.first + line.count; t++) {
            const notation::Target &x = doc.target[t];
            if (x.does == Does::Play && !a.place_of[x.instrument] && carried < notation::kMostTargets) {
                waiting[carried++] = {x.instrument, x.transpose, line.source.low, line.source.high, -1};
            }
        }
    }
    if (dev < 0 && plain) {
        if (len >= room) {
            return "The setup is too large";
        }
        memcpy(out, text, len);
        out[len] = 0;
        written = len;
        return nullptr;  // it plays as it would without a line
    }
    for (int w = 0; w < carried; w++) {
        int most = 0;
        for (int p = 0; p < plays.parts && p < devices::kParts; p++) {
            const int low = waiting[w].low > plays.part[p].low ? waiting[w].low : plays.part[p].low;
            const int high = waiting[w].high < plays.part[p].high ? waiting[w].high : plays.part[p].high;
            if (high - low + 1 >= most && high >= low) {
                most = high - low + 1;
                waiting[w].part = static_cast<int8_t>(p);
            }
        }
    }
    // New devices and instruments come at the end of their lists
    const int first_device = work.devices, first_instrument = work.instruments;
    if (dev < 0) {
        if (work.devices == notation::kMostDevices) {
            return "The setup has 16 devices already";
        }
        notation::Device &nd = work.device[work.devices];
        nd = notation::Device();
        make_key(work, v.device[d].name, "keys", nd.key);
        nd.vendor = v.device[d].vendor;
        nd.product = v.device[d].product;
        quoted_name(nd.name, v.device[d].name, sizeof v.device[d].name);
        dev = work.devices++;
    }
    // The instrument of the text for each target, declared if it is not
    uint8_t of[devices::kParts][devices::kTargets] = {};
    bool left[devices::kParts][devices::kTargets] = {};
    int declared[Conductor::kPlaces + 1];  // by place, for those declared here
    for (int &i : declared) {
        i = -1;
    }
    for (int p = 0; p < plays.parts && p < devices::kParts; p++) {
        for (int t = 0; t < plays.part[p].count && t < devices::kTargets; t++) {
            const devices::Target &x = plays.part[p].target[t];
            if (x.chosen) {
                continue;
            }
            const int place = place_of_id(v, x.id);
            if (!place) {
                left[p][t] = true;  // not in the band, so the text cannot name it
                continue;
            }
            int found = declared[place];
            for (int i = 0; found < 0 && i < doc.instruments; i++) {
                if (a.place_of[i] == place) {
                    found = i;
                }
            }
            if (found < 0) {
                if (work.instruments == notation::kMostInstruments) {
                    return "The setup has 8 instruments already";
                }
                const auto &u = v.unit[place - 1];
                notation::Instrument &ni = work.instrument[work.instruments];
                ni = notation::Instrument();
                const char *const name = u.called[0] ? u.called : u.name;
                make_key(work, name, kind_name(u.kind), ni.key);
                snprintf(ni.kind, sizeof ni.kind, "%s", kind_name(u.kind));
                quoted_name(ni.name, name, u.called[0] ? sizeof u.called : sizeof u.name);
                found = declared[place] = work.instruments++;
            }
            of[p][t] = static_cast<uint8_t>(found);
        }
    }
    // The keys lines of that device go, the new ones come at the end of the Doc
    int lines = 0, targets = 0;
    for (int l = 0; l < doc.lines; l++) {
        const notation::Line &line = doc.line[l];
        if (keys_line(line) && line.source.device == dev) {
            continue;
        }
        work.line[lines] = line;
        work.line[lines].first = static_cast<uint16_t>(targets);
        for (int t = 0; t < line.count; t++) {
            work.target[targets++] = doc.target[line.first + t];
        }
        lines++;
    }
    const int first_new = lines;
    for (int p = 0; !(plain && carried == 0) && p < plays.parts && p < devices::kParts; p++) {
        const devices::Part &part = plays.part[p];
        if (lines == notation::kMostLines) {
            return "The setup has 400 mappings already";
        }
        notation::Line &nl = work.line[lines];
        nl = notation::Line();
        nl.source = notation::Source{static_cast<uint8_t>(dev), 0, Control::Keys, part.low, part.high};
        nl.first = static_cast<uint16_t>(targets);
        const auto put = [&](Does does, uint8_t instrument, int8_t transpose) {
            if (nl.count == notation::kMostPerLine || targets == notation::kMostTargets) {
                return false;
            }
            notation::Target &x = work.target[targets];
            x = notation::Target();
            x.does = does;
            x.instrument = instrument;
            x.transpose = transpose;
            for (int t = nl.first; t < targets; t++) {
                if (work.target[t].does == does && work.target[t].instrument == instrument && work.target[t].transpose == transpose) {
                    return true;  // there already
                }
            }
            targets++;
            nl.count++;
            return true;
        };
        for (int t = 0; t < part.count && t < devices::kTargets; t++) {
            const devices::Target &x = part.target[t];
            if (!left[p][t] && !put(x.chosen ? Does::Chosen : Does::Play, x.chosen ? 0 : of[p][t], x.transpose)) {
                return "The setup has 256 targets already";
            }
        }
        for (int w = 0; w < carried; w++) {
            if (waiting[w].part == p) {
                if (!put(Does::Play, waiting[w].instrument, waiting[w].transpose)) {
                    return "The setup has 256 targets already";
                }
            }
        }
        if (nl.count == 0 && !put(Does::None, 0, 0)) {
            return "The setup has 256 targets already";
        }
        lines++;
    }
    work.lines = lines;
    work.targets = targets;
    if (!notation::fit(work)) {
        return "What the device plays does not fit in the setup";
    }

    // The text: every line as it was, but those keys lines, and the new ones where the first of
    // them was. New devices and instruments after the last one there is
    int last_declared = 0, header = 0, number = 0;
    for (size_t start = 0; start < len;) {
        size_t end = start;
        while (end < len && text[end] != '\n') {
            end++;
        }
        number++;
        size_t n = end - start;
        if (n && text[start + n - 1] == '\r') {
            n--;
        }
        if (!header && first_word(text + start, n, "quantumband")) {
            header = number;
        }
        if (first_word(text + start, n, "device") || first_word(text + start, n, "instrument")) {
            last_declared = number;
        }
        start = end + 1;
    }
    bool *const gone = room_for.gone;
    memset(gone, 0, sizeof room_for.gone);
    int first_gone = 0;
    for (int l = 0; l < doc.lines; l++) {
        const notation::Line &line = doc.line[l];
        if (keys_line(line) && line.source.device == dev && dev < first_device && line.at >= 1 && line.at <= notation::kMostLines) {
            gone[line.at] = true;
            first_gone = first_gone && first_gone < line.at ? first_gone : line.at;
        }
    }
    const int after = last_declared ? last_declared : header;
    Text o = {out, room - 1, 0, false};
    char buf[notation::kMostLine + 2];
    bool *const used_old = room_for.used;
    memset(used_old, 0, sizeof room_for.used);
    bool *const commented = room_for.commented;
    memset(commented, 0, sizeof room_for.commented);
    // Line `at` of the file, without its end
    const auto raw = [&](int at, size_t &from, size_t &n) {
        int no = 0;
        for (size_t start = 0; start < len;) {
            size_t end = start;
            while (end < len && text[end] != '\n') {
                end++;
            }
            if (++no == at) {
                from = start;
                n = end - start;
                if (n && text[start + n - 1] == '\r') {
                    n--;
                }
                return true;
            }
            start = end + 1;
        }
        return false;
    };
    const auto declare = [&]() {
        for (int i = first_device; i < work.devices; i++) {
            const notation::Device &nd = work.device[i];
            snprintf(buf, sizeof buf, "device %s = %04x:%04x \"%s\"\n", nd.key, nd.vendor, nd.product, nd.name);
            o.add(buf);
        }
        for (int i = first_instrument; i < work.instruments; i++) {
            const notation::Instrument &ni = work.instrument[i];
            snprintf(buf, sizeof buf, "instrument %s = %s \"%s\"\n", ni.key, ni.kind, ni.name);
            o.add(buf);
        }
    };
    // A new line that says what an old one said keeps the old one, with its comment
    const auto mappings = [&]() {
        for (int l = first_new; l < work.lines; l++) {
            char mine[notation::kMostLine + 2];
            const size_t k = notation::write_line(work, l, mine, sizeof mine);
            if (!k) {
                o.full = true;
                return;
            }
            bool kept = false;
            for (int old = 0; !kept && old < doc.lines; old++) {
                const notation::Line &line = doc.line[old];
                if (used_old[old] || !gone[line.at < notation::kMostLines + 2 ? line.at : 0] || !keys_line(line) || line.source.device != dev) {
                    continue;
                }
                const size_t j = notation::write_line(doc, old, buf, sizeof buf);
                if (j != k || memcmp(buf, mine, k) != 0) {
                    continue;
                }
                size_t from = 0, n = 0;
                if (raw(line.at, from, n)) {
                    o.add(text + from, n);  // the raw line of the file
                    o.add("\n");
                }
                used_old[old] = kept = true;
            }
            if (kept) {
                continue;
            }
            o.add(mine, k);
            // A new line takes the comment of an old one that began or ended on the same key
            const notation::Source &ns = work.line[l].source;
            for (int old = 0; old < doc.lines; old++) {
                const notation::Line &line = doc.line[old];
                size_t from = 0, n = 0;
                if (commented[old] || used_old[old] || !gone[line.at < notation::kMostLines + 2 ? line.at : 0] || !keys_line(line) ||
                    line.source.device != dev || (line.source.low != ns.low && line.source.high != ns.high) || !raw(line.at, from, n)) {
                    continue;
                }
                size_t c = 0;
                while (c < n && !(text[from + c] == '#' && c > 0 && (text[from + c - 1] == ' ' || text[from + c - 1] == '\t'))) {
                    c++;
                }
                if (c < n && k + 2 + (n - c) <= notation::kMostLine) {
                    commented[old] = true;
                    o.add("  ");
                    o.add(text + from + c, n - c);
                    break;
                }
            }
            o.add("\n");
        }
    };
    number = 0;
    bool ended = true;  // the text so far ends with a line
    for (size_t start = 0; start < len;) {
        size_t end = start;
        while (end < len && text[end] != '\n') {
            end++;
        }
        number++;
        if (number == first_gone) {
            mappings();
        }
        if (number > notation::kMostLines + 1 || !gone[number]) {
            o.add(text + start, end - start + (end < len ? 1 : 0));
            ended = end < len;
        }
        if (number == after) {
            if (!ended) {
                o.add("\n");
                ended = true;
            }
            declare();
        }
        start = end + 1;
    }
    if (!ended) {
        o.add("\n");
    }
    if (!after) {
        declare();  // there is no header, which read() would not have taken
    }
    if (!first_gone) {
        mappings();
    }
    if (o.full || o.n > notation::kMostBytes) {
        return "The setup would be larger than 32 KB";
    }
    out[o.n] = 0;
    written = o.n;
    return nullptr;
}

// The setups on the board ---------------------------------------------------------------------

int Setups::find(const char *name) const
{
    for (int i = 0; i < count_; i++) {
        if (strcmp(names_[i], name) == 0) {
            return i;
        }
    }
    for (int i = 0; i < count_; i++) {
        if (same_name(names_[i], name)) {
            return i;
        }
    }
    return -1;
}

void Setups::add(const char *name)
{
    if (count_ < kMost && find(name) < 0) {
        int at = count_++;
        while (at > 0 && strcmp(names_[at - 1], name) > 0) {
            memcpy(names_[at], names_[at - 1], sizeof names_[at]);
            at--;
        }
        snprintf(names_[at], sizeof names_[at], "%s", name);
    }
}

void Setups::start()
{
    ok_ = broken_ = pending_ = false;
    count_ = 0;
    Name found[kMost];
    const int n = files_.list(found, kMost);
    for (int i = 0; i < n && i < kMost; i++) {
        if (name_ok(found[i])) {
            add(found[i]);
        }
    }
    if (n < 0) {
        serial_++;
        return;  // the storage is broken: the band plays as without setups
    }
    if (count_ == 0) {
        if (!files_.write(kFirst, kEmpty, strlen(kEmpty))) {
            serial_++;
            return;
        }
        add(kFirst);
        files_.keep_in_use(kFirst);
    }
    Name kept = "";
    const int i = files_.in_use(kept) && name_ok(kept) ? find(kept) : -1;
    snprintf(active_, sizeof active_, "%s", names_[i >= 0 ? i : 0]);
    ok_ = true;
    load();
}

void Setups::load()
{
    broken_ = unstored_ = false;  // a change of the one before that could not be stored is lost
    len_ = 0;
    memset(&room_.mistakes, 0, sizeof room_.mistakes);
    memset(&room_.doc, 0, sizeof room_.doc);
    room_.text[0] = 0;
    const long got = files_.read(active_, room_.text, notation::kMostBytes);
    if (got < 0 || got > static_cast<long>(notation::kMostBytes)) {
        broken_ = true;
        room_.mistakes.count = 1;
        room_.mistakes.list[0].line = 0;
        snprintf(room_.mistakes.list[0].what, sizeof room_.mistakes.list[0].what, "%s",
                 got < 0 ? "the file could not be read" : "the file is larger than 32 KB");
        room_.text[0] = 0;
    } else {
        len_ = static_cast<size_t>(got);
        room_.text[len_] = 0;
        broken_ = !notation::read(room_.text, len_, room_.doc, room_.mistakes);
    }
    memset(&room_.applied, 0, sizeof room_.applied);
    again_ = true;
    serial_++;
}

int Setups::apply(const Conductor::View &v, devices::Setup (&plays)[devices::kDevices], bool (&set)[devices::kDevices])
{
    int n = 0;
    for (int d = 0; d < devices::kDevices; d++) {
        set[d] = false;
    }
    if (!ok_ || broken_) {
        return 0;
    }
    setups::apply(room_.doc, v, room_.applied, room_.work_room);
    uint32_t sum = 2166136261u;
    for (int l = 0; l < room_.doc.lines; l++) {
        const State &s = room_.applied.line[l];
        sum = (sum ^ (static_cast<uint32_t>(s.is) | static_cast<uint32_t>(s.why) << 4 | static_cast<uint32_t>(s.which) << 8)) * 16777619u;
    }
    if (sum != states_) {
        states_ = sum;
        serial_++;
    }
    for (int d = 0; d < devices::kDevices; d++) {
        if (room_.applied.named[d] && v.device[d].plugged && !same(room_.applied.plays[d], v.device[d].plays)) {
            plays[d] = room_.applied.plays[d];
            set[d] = true;
            n++;
        }
    }
    return n;
}

const char *Setups::change(const Conductor::View &v, int d, const devices::Setup &plays)
{
    pending_ = false;
    if (!ok_) {
        return nullptr;  // without setups, as before them
    }
    if (broken_) {
        return "The setup in use has mistakes, so it takes no change. Load it again without them, or use another one";
    }
    if (d < 0 || d >= devices::kDevices || !v.device[d].plugged) {
        return nullptr;  // nothing the text could name
    }
    setups::apply(room_.doc, v, room_.applied, room_.work_room);
    const char *const problem = write_back(room_.text, len_, room_.doc, room_.applied, v, d, plays, room_.work_room, room_.work,
                                           sizeof room_.work, pending_len_);
    if (problem) {
        return problem;
    }
    if (!notation::read(room_.work, pending_len_, room_.check, room_.refused)) {
        return "What the device plays does not fit in the setup";
    }
    pending_ = true;
    return nullptr;
}

bool Setups::commit()
{
    if (!pending_) {
        return !unstored_;
    }
    pending_ = false;
    if (pending_len_ == len_ && memcmp(room_.work, room_.text, len_) == 0) {
        return store_again();  // the text says so already: nothing to write, unless it waits
    }
    // The band plays it already, so the text in use is the new one, stored or not. Else the next
    // apply() would put back what the old one says without a word
    memcpy(room_.text, room_.work, pending_len_ + 1);
    len_ = pending_len_;
    room_.doc = room_.check;
    serial_++;
    unstored_ = true;
    return store_again();
}

bool Setups::store_again()
{
    if (!unstored_) {
        return true;
    }
    if (!files_.write(active_, room_.text, len_)) {
        return false;
    }
    unstored_ = false;
    serial_++;
    return true;
}

const char *Setups::use(const char *name)
{
    const int i = name_ok(name) ? find(name) : -1;
    if (!ok_ || i < 0) {
        return "There is no setup with that name";
    }
    if (!store_again()) {  // a change of the one in use that waits, before it is left, or it is lost
        return "The last change of the setup in use could not be stored yet, so it stays in use. Try again in a moment";
    }
    if (!files_.keep_in_use(names_[i])) {
        return "The setup could not be stored";
    }
    snprintf(active_, sizeof active_, "%s", names_[i]);
    load();
    return nullptr;
}

const char *Setups::put(const char *name, const char *text, size_t len)
{
    memset(&room_.refused, 0, sizeof room_.refused);
    if (!ok_) {
        return "The storage of this board does not work, so it keeps no setups";
    }
    if (!name_ok(name)) {
        return "A name has 1 to 24 letters A to Z, digits, - and _";
    }
    if (!text || len > notation::kMostBytes) {
        return "A setup is 32 KB at most";
    }
    if (!notation::read(text, len, room_.check, room_.refused)) {
        return "The setup has mistakes. Nothing was changed";
    }
    const int i = find(name);
    if (i < 0 && count_ == kMost) {
        return "There are 16 setups. Delete one first";
    }
    const char *const as = i >= 0 ? names_[i] : name;
    if (!files_.write(as, text, len)) {
        return "The setup could not be stored";
    }
    if (i < 0) {
        add(name);
    }
    serial_++;
    if (strcmp(as, active_) == 0) {
        memcpy(room_.text, text, len);
        room_.text[len] = 0;
        len_ = len;
        room_.doc = room_.check;
        broken_ = false;
        memset(&room_.mistakes, 0, sizeof room_.mistakes);
        again_ = true;
    }
    return nullptr;
}

const char *Setups::make(const char *name)
{
    if (!ok_) {
        return "The storage of this board does not work, so it keeps no setups";
    }
    if (broken_) {
        return "The setup in use has mistakes, so it is not copied";
    }
    if (!name_ok(name)) {
        return "A name has 1 to 24 letters A to Z, digits, - and _";
    }
    if (find(name) >= 0) {
        return "There is a setup with that name already";
    }
    memcpy(room_.work, room_.text, len_ + 1);
    const char *const problem = put(name, room_.work, len_);
    return problem ? problem : use(name);
}

const char *Setups::drop(const char *name)
{
    const int i = ok_ && name_ok(name) ? find(name) : -1;
    if (i < 0) {
        return "There is no setup with that name";
    }
    if (strcmp(names_[i], active_) == 0) {
        return "This setup is in use. Use another one first";
    }
    if (!files_.remove(names_[i])) {
        return "The setup could not be deleted";
    }
    memmove(names_[i], names_[i + 1], static_cast<size_t>(count_ - i - 1) * sizeof names_[0]);
    count_--;
    serial_++;
    return nullptr;
}

size_t Setups::get(const char *name, char *out, size_t room)
{
    const int i = ok_ && name_ok(name) ? find(name) : -1;
    if (i < 0 || !out || room < 2) {
        return 0;
    }
    const long got = files_.read(names_[i], out, room - 1);
    if (got <= 0 || got > static_cast<long>(room - 1)) {
        return 0;
    }
    out[got] = 0;
    return static_cast<size_t>(got);
}

void Setups::json(Json &j) const
{
    j.num("serial", serial_).flag("ok", ok_).str("active", in_use()).flag("broken", ok_ && broken_).flag("unstored", ok_ && unstored_);
    j.arr("names");
    for (int i = 0; ok_ && i < count_; i++) {
        j.str(names_[i]);
    }
    j.end_arr().arr("mistakes");
    for (int i = 0; broken_ && i < room_.mistakes.count && i < notation::kMostMistakes; i++) {
        j.obj().num("line", room_.mistakes.list[i].line).str("what", clean_utf8(room_.mistakes.list[i].what, 80)).end_obj();
    }
    j.end_arr().arr("lines");
    // The start of each line, to show it as it is in the file
    uint32_t *const at = room_.work_room.at;
    int lines = 0;
    for (size_t start = 0; start < len_ && lines < notation::kMostLines;) {
        at[++lines] = static_cast<uint32_t>(start);
        while (start < len_ && room_.text[start] != '\n') {
            start++;
        }
        start++;
    }
    int shown = 0, more = 0;
    // The lines that run and those kept for later, both in the order of the file
    const notation::Doc &doc = room_.doc;
    for (int l = 0, k = 0; ok_ && !broken_ && (l < doc.lines || k < doc.later);) {
        const bool kept = k < doc.later && (l >= doc.lines || doc.later_line[k].at < doc.line[l].at);
        const State s = kept ? State{Is::NotBuilt, Why::Later, static_cast<uint8_t>(doc.later_line[k].why)} : room_.applied.line[l];
        const int no = kept ? doc.later_line[k++].at : doc.line[l++].at;
        if (s.is == Is::Runs) {
            continue;
        }
        if (shown == kMostShown) {
            more++;
            continue;
        }
        char why[128], raw[notation::kMostLine + 1] = "";
        why_text(room_.doc, s, why, sizeof why);
        if (no >= 1 && no <= lines) {
            size_t n = 0;
            for (size_t i = at[no]; i < len_ && room_.text[i] != '\n' && room_.text[i] != '\r' && n < notation::kMostLine; i++) {
                raw[n++] = room_.text[i];
            }
            raw[n] = 0;
        }
        j.obj().num("at", no).str("is", s.is == Is::Waits ? "waits" : "notbuilt").str("why", why);
        j.str("text", clean_utf8(raw, notation::kMostLine)).end_obj();
        shown++;
    }
    j.end_arr().num("more", more);
}

}  // namespace setups
