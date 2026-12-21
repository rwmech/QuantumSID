/*
 * notation.cpp
 * Description: reads and writes the mapper setup as text, see notation.h and docs/mapper.md
 * Status: complete, tested on a PC by main_board/tests/notation_test.cpp
 * Required: notation.h, text.h
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "notation.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <string>

#include "text.h"

namespace notation {

namespace {

// Pieces of text that are not 0-terminated ----------------------------------------------------

struct Piece {
    const char *p;
    size_t n;
    bool is(const char *s) const { return strlen(s) == n && memcmp(p, s, n) == 0; }
    bool starts(const char *s) const { return strlen(s) <= n && memcmp(p, s, strlen(s)) == 0; }
    Piece after(size_t k) const { return k <= n ? Piece{p + k, n - k} : Piece{p + n, 0}; }
    Piece first(size_t k) const { return Piece{p, k < n ? k : n}; }
    int find(char c) const
    {
        for (size_t i = 0; i < n; i++) {
            if (p[i] == c) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
};

Piece piece(const char *s) { return Piece{s, strlen(s)}; }

// A whole number from 0 to most, written without a sign and without leading zeros
bool number(Piece s, int most, int &out)
{
    if (s.n == 0 || s.n > 5 || (s.n > 1 && s.p[0] == '0')) {
        return false;
    }
    int v = 0;
    for (size_t i = 0; i < s.n; i++) {
        if (s.p[i] < '0' || s.p[i] > '9') {
            return false;
        }
        v = v * 10 + (s.p[i] - '0');
    }
    if (v > most) {
        return false;
    }
    out = v;
    return true;
}

bool hex4(Piece s, uint16_t &out)
{
    if (s.n != 4) {
        return false;
    }
    unsigned v = 0;
    for (size_t i = 0; i < 4; i++) {
        const char c = s.p[i];
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) {
            return false;
        }
        v = v * 16 + static_cast<unsigned>(d);
    }
    out = static_cast<uint16_t>(v);
    return true;
}

bool is_range(Piece s)
{
    for (size_t i = 0; i + 1 < s.n; i++) {
        if (s.p[i] == '.' && s.p[i + 1] == '.') {
            return true;
        }
    }
    return false;
}

// "low..high", with a % at the end if percent
bool range(Piece s, bool &percent, int &low, int &high)
{
    percent = s.n && s.p[s.n - 1] == '%';
    if (percent) {
        s.n--;
    }
    for (size_t i = 0; i + 1 < s.n; i++) {
        if (s.p[i] == '.' && s.p[i + 1] == '.') {
            return number(s.first(i), 9999, low) && number(s.after(i + 2), 9999, high);
        }
    }
    return false;
}

bool letter_or_digit(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }

bool key_chars(Piece s)
{
    if (s.n < 1 || s.n > static_cast<size_t>(kKeyLen) || s.p[0] < 'a' || s.p[0] > 'z') {
        return false;
    }
    for (size_t i = 0; i < s.n; i++) {
        if (!letter_or_digit(s.p[i])) {
            return false;
        }
    }
    return true;
}

// What a setting is called, for people: as the instrument gives it, which may be empty
bool setting_name_ok(Piece s)
{
    if (s.n > static_cast<size_t>(kNameLen)) {
        return false;
    }
    for (size_t i = 0; i < s.n; i++) {
        if (!letter_or_digit(s.p[i])) {
            return false;
        }
    }
    return true;
}

// Taken: what a target or a word can be
const char *const kTaken[] = {"chosen", "band", "none", "backwards", "jump", "toggle", "hold"};

bool key_fits(Piece s)
{
    if (!key_chars(s)) {
        return false;
    }
    for (const char *t : kTaken) {
        if (s.is(t)) {
            return false;
        }
    }
    return true;
}

template <size_t N>
void copy(char (&to)[N], Piece s)
{
    const size_t n = s.n < N - 1 ? s.n : N - 1;
    memcpy(to, s.p, n);
    to[n] = 0;
}

// A name in quotes, cleaned as names from the radio are: what is not UTF-8 and control characters
// go, spaces at both ends too, and it is cut at kNameLen bytes where a letter ends
template <size_t N>
void copy_name(char (&to)[N], Piece s)
{
    const std::string clean = clean_utf8(std::string(s.p, s.n).c_str(), N - 1);
    copy(to, Piece{clean.data(), clean.size()});
}

bool name_ok(const char *s, size_t size)
{
    const size_t n = strnlen(s, size);
    if (n >= size) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        const uint8_t c = static_cast<uint8_t>(s[i]);
        if (c < 0x20 || c == 0x7f || c == '"') {
            return false;
        }
    }
    return clean_utf8(s, size - 1) == s;  // as read() makes them, so that write() and read() agree
}

// Mistakes --------------------------------------------------------------------------------

void mistake(Mistakes &m, int line, const char *what, Piece more = Piece{nullptr, 0})
{
    if (m.count < kMostMistakes) {
        const int shown = static_cast<int>(more.n < 24 ? more.n : 24);
        if (more.n) {
            snprintf(m.list[m.count].what, sizeof m.list[m.count].what, "%s: %.*s", what, shown, more.p);
        } else {
            snprintf(m.list[m.count].what, sizeof m.list[m.count].what, "%s", what);
        }
        m.list[m.count].line = line;
    }
    m.count++;
}

// Names of things -------------------------------------------------------------------------

struct Named {
    const char *name;
    Does does;
};
const Named kOnInstrument[] = {{"volume", Does::Volume}, {"mute", Does::Mute},     {"choose", Does::Choose},
                               {"tune", Does::Tune},     {"tunestop", Does::TuneStop}};
const Named kOnBand[] = {{"next", Does::Next}, {"previous", Does::Previous}, {"tempo", Does::Tempo},
                         {"tap", Does::Tap},   {"run", Does::Run},           {"stop", Does::Stop}};

const char *name_of(Does d)
{
    for (const Named &n : kOnInstrument) {
        if (n.does == d) {
            return n.name;
        }
    }
    for (const Named &n : kOnBand) {
        if (n.does == d) {
            return n.name;
        }
    }
    return "";
}

bool on_instrument(Does d) { return d >= Does::Volume && d <= Does::Cc; }
bool keys_target(Does d) { return d == Does::Chosen || d == Does::None || d == Does::Play; }

// What may stand behind a target
bool may_range(Does d) { return d == Does::Volume || d == Does::Setting || d == Does::Tempo || d == Does::Cc; }
bool percent_range(Does d) { return d == Does::Volume || d == Does::Setting; }
bool may_words(Does d, uint8_t words)
{
    const bool press = d == Does::Volume || d == Does::Mute || d == Does::Voice || d == Does::Setting || d == Does::Cc;
    return (!(words & (kBackwards | kJump)) || may_range(d)) && (!(words & (kToggle | kHold)) || press) &&
           (words & (kToggle | kHold)) != (kToggle | kHold) && words < 16;
}

bool same_target(const Target &a, const Target &b)
{
    return a.does == b.does && a.instrument == b.instrument && a.transpose == b.transpose && a.number == b.number &&
           a.channel == b.channel && a.setting == b.setting;
}

bool same_source(const Source &a, const Source &b)
{
    return a.device == b.device && a.channel == b.channel && a.control == b.control && a.low == b.low && a.high == b.high;
}

const char *key_at(const Doc &doc, int i) { return i < doc.devices ? doc.device[i].key : doc.instrument[i - doc.devices].key; }

// One target, and the rules for it
bool target_fits(const Doc &doc, const Target &x, bool keys, Mistakes &m, int at)
{
    if (x.does > Does::Stop || (on_instrument(x.does) || x.does == Does::Play ? x.instrument >= doc.instruments : x.instrument != 0)) {
        mistake(m, at, "a target that does not fit");
        return false;
    }
    if (keys != keys_target(x.does) && x.does != Does::None) {
        mistake(m, at, keys ? "keys go to chosen, an instrument or none" : "this goes to something on an instrument or the band");
        return false;
    }
    const bool moved = x.does == Does::Chosen || x.does == Does::Play;
    if ((!moved && x.transpose) || x.transpose < -kMostTranspose || x.transpose > kMostTranspose) {
        mistake(m, at, "a transpose that does not fit");
        return false;
    }
    const bool numbered = x.does == Does::Voice ? x.number >= 1 && x.number <= 3
                          : x.does == Does::Note ? x.number <= 127
                          : x.does == Does::Cc   ? x.number <= 119
                                                 : x.number == 0;
    if (!numbered) {
        mistake(m, at, "a number that does not fit");
        return false;
    }
    if ((x.does == Does::Note || x.does == Does::Cc) ? x.channel < 1 || x.channel > 16 : x.channel != 0) {
        mistake(m, at, "a MIDI channel that does not fit");
        return false;
    }
    const bool named = name_ok(x.setting_name, sizeof x.setting_name) && setting_name_ok(piece(x.setting_name));
    if (x.does == Does::Setting ? !named : x.setting != 0 || x.setting_name[0]) {
        mistake(m, at, "a setting that does not fit");
        return false;
    }
    if (!may_words(x.does, x.words)) {
        mistake(m, at, "a word that does not belong there");
        return false;
    }
    if (x.ranged) {
        const int lo = x.does == Does::Tempo ? kSlowest : 0;
        const int hi = percent_range(x.does) ? 100 : x.does == Does::Tempo ? kFastest : 127;
        if (!may_range(x.does) || x.low < lo || x.high > hi || x.low >= x.high) {
            mistake(m, at, "a range that does not fit");
            return false;
        }
    } else if (x.low || x.high) {
        mistake(m, at, "a range that does not fit");
        return false;
    }
    return true;
}

// The rules that do not depend on how it was written, for read() and fit(). With lines, a mistake
// names the line of the file that Line::at has, else none: fit() is given what was not read
void check(const Doc &doc, bool lines, Mistakes &m)
{
    if (doc.devices < 0 || doc.devices > kMostDevices || doc.instruments < 0 || doc.instruments > kMostInstruments ||
        doc.lines < 0 || doc.lines > kMostLines || doc.targets < 0 || doc.targets > kMostTargets || doc.later < 0 ||
        doc.later > kMostLines) {
        mistake(m, 0, "too many lines or targets");
        return;
    }
    for (int i = 0; i < doc.devices + doc.instruments; i++) {
        const char *k = key_at(doc, i);
        if (strnlen(k, kKeyLen + 1) > static_cast<size_t>(kKeyLen) || !key_fits(piece(k))) {
            mistake(m, 0, "a short name that does not fit");
            return;
        }
        for (int j = 0; j < i; j++) {
            if (strcmp(key_at(doc, j), k) == 0) {
                mistake(m, 0, "a short name is used twice", piece(k));
            }
        }
    }
    for (int i = 0; i < doc.devices; i++) {
        if (!name_ok(doc.device[i].name, sizeof doc.device[i].name)) {
            mistake(m, 0, "a name that does not fit");
        }
    }
    for (int i = 0; i < doc.instruments; i++) {
        const Instrument &in = doc.instrument[i];
        if (!name_ok(in.name, sizeof in.name) || strnlen(in.kind, sizeof in.kind) >= sizeof in.kind || !key_chars(piece(in.kind))) {
            mistake(m, 0, "a name or kind that does not fit");
        }
    }
    int next = 0;
    for (int l = 0; l < doc.lines; l++) {
        const Line &line = doc.line[l];
        const Source &s = line.source;
        const int at = lines ? line.at : 0;
        if (line.first != next || line.count < 1 || line.count > kMostPerLine || line.first + line.count > doc.targets) {
            mistake(m, at, "too many targets, or none");
            return;  // the rest cannot be looked at
        }
        next += line.count;
        bool ok = s.device < doc.devices && s.channel <= 16;
        switch (s.control) {
        case Control::Keys: ok = ok && s.low <= s.high && s.high <= 127; break;
        case Control::Note: ok = ok && s.low <= 127 && s.low == s.high; break;
        case Control::Cc: ok = ok && s.low <= 119 && s.low == s.high; break;
        case Control::Bend:
        case Control::Touch: ok = ok && s.low == 0 && s.high == 0; break;
        default: ok = false;
        }
        if (!ok) {
            mistake(m, at, "this source does not fit");
            continue;
        }
        const bool keys = s.control == Control::Keys;
        bool none = false, fine = true;
        for (int t = line.first; fine && t < line.first + line.count; t++) {
            const Target &x = doc.target[t];
            none = none || x.does == Does::None;
            fine = target_fits(doc, x, keys, m, at);
            for (int u = line.first; fine && u < t; u++) {
                if (same_target(doc.target[u], x)) {
                    mistake(m, at, "the same target twice");
                    fine = false;
                }
            }
        }
        if (!fine) {
            continue;
        }
        if (none && line.count != 1) {
            mistake(m, at, "none stands alone");
            continue;
        }
        for (int o = 0; o < l; o++) {
            const Source &b = doc.line[o].source;
            const bool overlap = keys && b.control == Control::Keys && b.device == s.device && b.channel == s.channel &&
                                 b.low <= s.high && s.low <= b.high;
            if (same_source(b, s) || overlap) {
                mistake(m, at, same_source(b, s) ? "this source has a line already" : "parts of the keys overlap");
                break;
            }
        }
    }
    if (next != doc.targets) {
        mistake(m, 0, "targets that belong to no line");
    }
}

// Reading ---------------------------------------------------------------------------------

constexpr int kMostTokens = 48;
constexpr int kMostLaterKeys = 16;  // short names of declarations not built yet
const char *const kLoneCr = "a line ends in CR alone. Lines end in LF or CR LF";

struct Tokens {
    Piece t[kMostTokens];
    bool quoted[kMostTokens];
    int n;
};

// Words of one line, a name in quotes as one. A # starts a comment at the start of the line or
// after a space. Null if fine, else what is wrong
const char *tokenize(Piece line, Tokens &out)
{
    out.n = 0;
    size_t i = 0;
    for (;;) {
        while (i < line.n && (line.p[i] == ' ' || line.p[i] == '\t')) {
            i++;
        }
        if (i == line.n || line.p[i] == '#') {
            return nullptr;
        }
        if (out.n == kMostTokens) {
            return "too many words on one line";
        }
        size_t end = i;
        bool quoted = line.p[i] == '"';
        if (quoted) {
            end = i + 1;
            while (end < line.n && line.p[end] != '"') {
                const uint8_t c = static_cast<uint8_t>(line.p[end]);
                if (c == '\r') {
                    return kLoneCr;
                }
                if (c < 0x20 || c == 0x7f) {
                    return "a byte that is not text";
                }
                end++;
            }
            if (end == line.n) {
                return "a name in quotes has no end";
            }
            out.t[out.n] = Piece{line.p + i + 1, end - i - 1};
            end++;
            if (end < line.n && line.p[end] != ' ' && line.p[end] != '\t') {
                return "a space has to follow a name in quotes";
            }
        } else {
            while (end < line.n && line.p[end] != ' ' && line.p[end] != '\t') {
                const uint8_t c = static_cast<uint8_t>(line.p[end]);
                if (c == '"') {
                    return "a quote inside a word";
                }
                if (c == '\r') {
                    return kLoneCr;
                }
                if (c < 0x20 || c >= 0x7f) {
                    return c >= 0x80 ? "only names in quotes may have such letters" : "a byte that is not text";
                }
                end++;
            }
            out.t[out.n] = Piece{line.p + i, end - i};
        }
        out.quoted[out.n++] = quoted;
        i = end;
    }
}

int find_key(const Doc &doc, Piece key, bool devices)
{
    const int from = devices ? 0 : doc.devices, to = devices ? doc.devices : doc.devices + doc.instruments;
    for (int i = from; i < to; i++) {
        if (key.is(key_at(doc, i))) {
            return i - from;
        }
    }
    return -1;
}

bool parse_source(const Doc &doc, Piece s, Source &out)
{
    const int a = s.find(':');
    if (a < 0) {
        return false;
    }
    const Piece rest = s.after(static_cast<size_t>(a) + 1);
    const int b = rest.find(':');
    if (b < 0) {
        return false;
    }
    const Piece dev = s.first(static_cast<size_t>(a)), ch = rest.first(static_cast<size_t>(b)), what = rest.after(static_cast<size_t>(b) + 1);
    const int d = find_key(doc, dev, true);
    int channel = 0, n = 0;
    if (d < 0 || !(ch.is("*") || (number(ch, 16, channel) && channel >= 1))) {
        return false;
    }
    out = Source{static_cast<uint8_t>(d), static_cast<uint8_t>(channel), Control::Keys, 0, 127};
    if (what.is("keys")) {
        return true;
    }
    if (what.starts("keys")) {
        bool percent;
        int low, high;
        if (!range(what.after(4), percent, low, high) || percent || low > high || high > 127) {
            return false;
        }
        out.low = static_cast<uint8_t>(low);
        out.high = static_cast<uint8_t>(high);
        return true;
    }
    if (what.starts("note") && number(what.after(4), 127, n)) {
        out.control = Control::Note;
    } else if (what.starts("cc") && number(what.after(2), 119, n)) {
        out.control = Control::Cc;
    } else if (what.is("bend") || what.is("touch")) {
        out.control = what.is("bend") ? Control::Bend : Control::Touch;
    } else {
        return false;
    }
    out.low = out.high = static_cast<uint8_t>(n);
    return true;
}

// noteN or ccN, with the channel
bool parse_midi(Piece s, int channel, Target &t)
{
    int n = 0;
    if (s.starts("note") && number(s.after(4), 127, n)) {
        t.does = Does::Note;
    } else if (s.starts("cc") && number(s.after(2), 119, n)) {
        t.does = Does::Cc;
    } else {
        return false;
    }
    t.number = static_cast<uint8_t>(n);
    t.channel = static_cast<uint8_t>(channel);
    return true;
}

// A target, not the words behind it
bool parse_target(const Doc &doc, Piece s, Target &t)
{
    t = Target();
    if (s.is("chosen") || s.is("none")) {
        t.does = s.is("chosen") ? Does::Chosen : Does::None;
        return true;
    }
    const int a = s.find(':');
    if (a < 0) {
        const int i = find_key(doc, s, false);
        t.does = Does::Play;
        t.instrument = static_cast<uint8_t>(i < 0 ? 0 : i);
        return i >= 0;
    }
    const Piece head = s.first(static_cast<size_t>(a)), what = s.after(static_cast<size_t>(a) + 1);
    if (head.is("band")) {
        for (const Named &n : kOnBand) {
            if (what.is(n.name)) {
                t.does = n.does;
                return true;
            }
        }
        return false;
    }
    const int i = find_key(doc, head, false);
    if (i < 0) {
        return false;
    }
    t.instrument = static_cast<uint8_t>(i);
    for (const Named &n : kOnInstrument) {
        if (what.is(n.name)) {
            t.does = n.does;
            return true;
        }
    }
    if (what.starts("voice") && what.n == 6 && what.p[5] >= '1' && what.p[5] <= '3') {
        t.does = Does::Voice;
        t.number = static_cast<uint8_t>(what.p[5] - '0');
        return true;
    }
    const int b = what.find(':');
    if (b >= 0) {
        int channel = 0;
        return number(what.first(static_cast<size_t>(b)), 16, channel) && channel >= 1 &&
               parse_midi(what.after(static_cast<size_t>(b) + 1), channel, t);
    }
    if (parse_midi(what, 1, t)) {
        return true;
    }
    const int h = what.find('#');
    int setting = 0;
    if (h >= 0 && setting_name_ok(what.first(static_cast<size_t>(h))) && number(what.after(static_cast<size_t>(h) + 1), 65535, setting)) {
        t.does = Does::Setting;
        t.setting = static_cast<uint16_t>(setting);
        copy(t.setting_name, what.first(static_cast<size_t>(h)));
        return true;
    }
    return false;
}

bool is_word(Piece s)
{
    return s.is("backwards") || s.is("jump") || s.is("toggle") || s.is("hold") || is_range(s) ||
           (s.n >= 2 && (s.p[0] == '+' || s.p[0] == '-') && s.p[1] >= '0' && s.p[1] <= '9');
}

// A word behind a target
const char *apply_word(Piece s, Target &t, bool &moved)
{
    const struct {
        const char *name;
        uint8_t word;
    } kWords[] = {{"backwards", kBackwards}, {"jump", kJump}, {"toggle", kToggle}, {"hold", kHold}};
    for (const auto &w : kWords) {
        if (s.is(w.name)) {
            if (t.words & w.word) {
                return "the same word twice";
            }
            t.words |= w.word;
            return nullptr;
        }
    }
    if (s.p[0] == '+' || s.p[0] == '-') {
        int n = 0;
        if (moved || !number(s.after(1), kMostTranspose, n)) {
            return "a transpose that does not fit";
        }
        t.transpose = static_cast<int8_t>(s.p[0] == '-' ? -n : n);
        moved = true;
        return nullptr;
    }
    bool percent;
    int low, high;
    if (t.ranged || !range(s, percent, low, high)) {
        return "a range that does not fit";
    }
    if (percent != percent_range(t.does)) {
        return "a range is in percent for a setting and the volume, plain else";
    }
    t.ranged = true;
    t.low = static_cast<int16_t>(low);
    t.high = static_cast<int16_t>(high);
    return nullptr;
}

// Goes through the lines of the file: fn(number of the line, the line without its end)
template <class Fn>
void each_line(const char *text, size_t len, Fn fn)
{
    size_t start = 0;
    int no = 0;
    while (start < len) {
        size_t end = start;
        while (end < len && text[end] != '\n') {
            end++;
        }
        size_t n = end - start;
        if (n && text[start + n - 1] == '\r') {
            n--;
        }
        fn(++no, Piece{text + start, n});
        start = end + 1;
    }
}

// The short names of declarations that are not built yet. Lines with them are kept, not run
struct LaterKeys {
    char key[kMostLaterKeys][kKeyLen + 1];
    int n;
    bool has(Piece s) const
    {
        for (int i = 0; i < n; i++) {
            if (s.is(key[i])) {
                return true;
            }
        }
        return false;
    }
};

// The line between kept for later and a mistake. Kept: a control of a declared device that is a
// plain word and none of keys, note, cc, bend and touch, or anything on a declaration not built
// yet. A known control out of its limits, an unknown device or a bad channel is a mistake
bool later_source(const Doc &doc, const LaterKeys &later, Piece s)
{
    const int a = s.find(':');
    if (a < 0) {
        return false;
    }
    const Piece rest = s.after(static_cast<size_t>(a) + 1);
    const int b = rest.find(':');
    if (b < 0) {
        return false;
    }
    const Piece dev = s.first(static_cast<size_t>(a)), ch = rest.first(static_cast<size_t>(b)), what = rest.after(static_cast<size_t>(b) + 1);
    int channel = 0;
    if (!(ch.is("*") || (number(ch, 16, channel) && channel >= 1)) || !key_chars(what)) {
        return false;
    }
    if (later.has(dev)) {
        return true;
    }
    return find_key(doc, dev, true) >= 0 && !what.starts("keys") && !what.starts("note") && !what.starts("cc") &&
           !what.is("bend") && !what.is("touch");
}

// Kept: a plain word on the band or on a declared instrument that is not known yet, as band:loop1
// or sid:pan, or a declaration not built yet. A voice, note, cc, MIDI channel or setting out of its
// limits, and an unknown short name, are mistakes
bool later_target(const Doc &doc, const LaterKeys &later, Piece s)
{
    const int a = s.find(':');
    if (a < 0) {
        return later.has(s);
    }
    const Piece head = s.first(static_cast<size_t>(a)), what = s.after(static_cast<size_t>(a) + 1);
    if (!key_chars(what)) {
        return false;
    }
    if (later.has(head)) {
        return true;
    }
    return (head.is("band") || find_key(doc, head, false) >= 0) && !what.starts("voice") && !what.starts("note") &&
           !what.starts("cc");
}

// Keeps line `at` for later, in the order of the file
void keep(Doc &doc, int at, Later why)
{
    if (doc.later >= kMostLines) {
        return;  // cannot be: each line of the file is one
    }
    int i = doc.later++;
    while (i > 0 && doc.later_line[i - 1].at > at) {
        doc.later_line[i] = doc.later_line[i - 1];
        i--;
    }
    doc.later_line[i] = Kept{static_cast<uint16_t>(at), why};
}

}  // namespace

bool key_ok(const char *key) { return key && strnlen(key, kKeyLen + 1) <= static_cast<size_t>(kKeyLen) && key_fits(piece(key)); }

bool read(const char *text, size_t len, Doc &out, Mistakes &m)
{
    memset(&m, 0, sizeof m);
    memset(&out, 0, sizeof out);
    if (!text || len > kMostBytes) {
        mistake(m, 0, "the file is larger than 32 KB");
        return false;
    }
    Tokens tk;
    LaterKeys later = {};
    bool header = false;
    // First the header and who is in it, then the mappings, which may come before them. A line
    // with a mistake before the header counts as the header, so that it is not said twice
    each_line(text, len, [&](int no, Piece line) {
        if (no > kMostLines) {
            if (no == kMostLines + 1) {
                mistake(m, no, "more than 400 lines");
            }
            return;
        }
        if (line.n > kMostLine) {
            mistake(m, no, "a line longer than 160 bytes");
            header = true;
            return;
        }
        if (const char *bad = tokenize(line, tk)) {
            mistake(m, no, bad);
            header = true;
            return;
        }
        if (tk.n == 0) {
            return;
        }
        const bool declares = tk.n >= 3 && tk.t[2].is("=");
        for (int i = 0; i < tk.n; i++) {
            const bool name = tk.quoted[i] && i == tk.n - 1 && i >= 3 && declares;
            if (tk.quoted[i] != name) {
                mistake(m, no, "a name in quotes only at the end of a device or an instrument");
                header = true;
                return;
            }
        }
        if (!header) {
            header = true;
            int version = 0;
            if (tk.n != 2 || !tk.t[0].is("quantumband") || !number(tk.t[1], 99, version)) {
                mistake(m, no, "the first line has to be: quantumband 1");
            } else if (version != kVersion) {
                mistake(m, no, "a file of another version of the format");
            }
            return;
        }
        const bool device = tk.t[0].is("device");
        if (!device && !tk.t[0].is("instrument")) {
            if (declares && key_chars(tk.t[0]) && key_chars(tk.t[1])) {
                // a declaration of a kind not built yet, as `group live = akai`
                if (!key_fits(tk.t[1])) {
                    mistake(m, no, "a short name has 1 to 12 of a to z, 0 to 9 and -, from a letter", tk.t[1]);
                } else if (find_key(out, tk.t[1], true) >= 0 || find_key(out, tk.t[1], false) >= 0 || later.has(tk.t[1])) {
                    mistake(m, no, "a short name is used twice", tk.t[1]);
                } else if (later.n == kMostLaterKeys) {
                    mistake(m, no, "more than 16 declarations that are not built yet");
                } else {
                    copy(later.key[later.n++], tk.t[1]);
                    keep(out, no, Later::Declaration);
                }
                return;
            }
            if (tk.n < 2 || !tk.t[1].is("->")) {
                mistake(m, no, "not a device, an instrument or a mapping");
            }
            return;
        }
        if (tk.n != 5 || !tk.t[2].is("=") || !tk.quoted[4]) {
            mistake(m, no, device ? "a device is: device name = 1234:abcd \"Its name\"" : "an instrument is: instrument name = kind \"Its name\"");
            return;
        }
        const Piece key = tk.t[1];
        if (!key_fits(key)) {
            mistake(m, no, "a short name has 1 to 12 of a to z, 0 to 9 and -, from a letter", key);
            return;
        }
        if (find_key(out, key, true) >= 0 || find_key(out, key, false) >= 0 || later.has(key)) {
            mistake(m, no, "a short name is used twice", key);
            return;
        }
        if (device) {
            const int c = tk.t[3].find(':');
            uint16_t vendor = 0, product = 0;
            if (c != 4 || !hex4(tk.t[3].first(4), vendor) || !hex4(tk.t[3].after(5), product)) {
                mistake(m, no, "maker and product are 4 hex digits each, as 1234:abcd");
                return;
            }
            if (out.devices == kMostDevices) {
                mistake(m, no, "more than 16 devices");
                return;
            }
            Device &d = out.device[out.devices++];
            copy(d.key, key);
            d.vendor = vendor;
            d.product = product;
            copy_name(d.name, tk.t[4]);
        } else {
            if (!key_chars(tk.t[3])) {
                mistake(m, no, "a kind has 1 to 12 of a to z, 0 to 9 and -", tk.t[3]);
                return;
            }
            if (out.instruments == kMostInstruments) {
                mistake(m, no, "more than 8 instruments");
                return;
            }
            Instrument &in = out.instrument[out.instruments++];
            copy(in.key, key);
            copy(in.kind, tk.t[3]);
            copy_name(in.name, tk.t[4]);
        }
    });
    if (!header) {
        mistake(m, 0, "the first line has to be: quantumband 1");
    }
    if (m.count == 0) {
        each_line(text, len, [&](int no, Piece line) {
            if (no > kMostLines || tokenize(line, tk) || tk.n < 2 || !tk.t[1].is("->")) {
                return;  // looked at already
            }
            if (tk.n == 2) {
                mistake(m, no, "nothing after ->");
                return;
            }
            // The rest of a line kept for later: every target known or for later too
            const auto rest_fits = [&](int from) {
                for (int i = from; i < tk.n; i++) {
                    Target x;
                    if (!is_word(tk.t[i]) && !parse_target(out, tk.t[i], x) && !later_target(out, later, tk.t[i])) {
                        mistake(m, no, "not a target", tk.t[i]);
                        return false;
                    }
                }
                return true;
            };
            Source s;
            if (!parse_source(out, tk.t[0], s)) {
                if (later_source(out, later, tk.t[0])) {
                    if (rest_fits(2)) {
                        keep(out, no, Later::Source);
                    }
                    return;
                }
                mistake(m, no, "a source is device:channel:what, as akai:*:cc74", tk.t[0]);
                return;
            }
            if (out.lines == kMostLines) {
                mistake(m, no, "too many mappings");
                return;
            }
            Line &l = out.line[out.lines];
            l.source = s;
            l.first = static_cast<uint16_t>(out.targets);
            l.count = 0;
            l.at = static_cast<uint16_t>(no);
            Target *t = nullptr;
            bool moved = false;
            for (int i = 2; i < tk.n; i++) {
                const Piece w = tk.t[i];
                if (is_word(w)) {
                    if (!t) {
                        mistake(m, no, "a word before any target", w);
                        return;
                    }
                    if (const char *bad = apply_word(w, *t, moved)) {
                        mistake(m, no, bad, w);
                        return;
                    }
                    continue;
                }
                if (l.count == kMostPerLine) {
                    mistake(m, no, "more than 8 targets for one source");
                    return;
                }
                if (out.targets == kMostTargets) {
                    mistake(m, no, "more than 256 targets in all");
                    return;
                }
                t = &out.target[out.targets];
                moved = false;
                if (!parse_target(out, w, *t)) {
                    if (later_target(out, later, w)) {
                        out.targets = l.first;  // nothing of it runs
                        if (rest_fits(i + 1)) {
                            keep(out, no, Later::Target);
                        }
                        return;
                    }
                    mistake(m, no, "not a target", w);
                    return;
                }
                out.targets++;
                l.count++;
            }
            out.lines++;
        });
    }
    if (m.count == 0) {
        check(out, true, m);
    }
    if (m.count) {
        memset(&out, 0, sizeof out);
        return false;
    }
    return true;
}

bool fit(const Doc &doc)
{
    Mistakes m;
    memset(&m, 0, sizeof m);
    check(doc, false, m);
    return m.count == 0;
}

// Writing ---------------------------------------------------------------------------------

namespace {

struct Out {
    char *p;
    size_t room, n;
    bool full;
    void add(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
};

void Out::add(const char *fmt, ...)
{
    if (full) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    const int k = vsnprintf(p + n, room - n, fmt, args);
    va_end(args);
    if (k < 0 || static_cast<size_t>(k) >= room - n) {
        full = true;
        return;
    }
    n += static_cast<size_t>(k);
}

void write_target(const Doc &doc, const Target &t, bool names, Out &o)
{
    const char *in = on_instrument(t.does) || t.does == Does::Play ? doc.instrument[t.instrument].key : "";
    switch (t.does) {
    case Does::Chosen: o.add(" chosen"); break;
    case Does::None: o.add(" none"); break;
    case Does::Play: o.add(" %s", in); break;
    case Does::Voice: o.add(" %s:voice%d", in, t.number); break;
    case Does::Setting: o.add(" %s:%s#%u", in, names ? t.setting_name : "", t.setting); break;
    case Does::Note:
    case Does::Cc:
        if (t.channel != 1) {
            o.add(" %s:%d:%s%d", in, t.channel, t.does == Does::Note ? "note" : "cc", t.number);
        } else {
            o.add(" %s:%s%d", in, t.does == Does::Note ? "note" : "cc", t.number);
        }
        break;
    default:
        if (on_instrument(t.does)) {
            o.add(" %s:%s", in, name_of(t.does));
        } else {
            o.add(" band:%s", name_of(t.does));
        }
    }
    if (t.transpose) {
        o.add(" %+d", t.transpose);
    }
    if (t.ranged) {
        o.add(" %d..%d%s", t.low, t.high, percent_range(t.does) ? "%" : "");
    }
    const char *const words[] = {"backwards", "jump", "toggle", "hold"};
    for (int w = 0; w < 4; w++) {
        if (t.words & (1 << w)) {
            o.add(" %s", words[w]);
        }
    }
}

// One mapping line into o, without its end. False if it is longer than a line may be, even
// without the names of the settings, which are only for people
bool line_into(const Doc &doc, int l, Out &o)
{
    const Line &line = doc.line[l];
    const Source &s = line.source;
    const size_t start = o.n;
    for (int names = 1; names >= 0; names--) {
        o.n = start;
        o.add("%s:", doc.device[s.device].key);
        if (s.channel) {
            o.add("%d:", s.channel);
        } else {
            o.add("*:");
        }
        switch (s.control) {
        case Control::Keys:
            if (s.low == 0 && s.high == 127) {
                o.add("keys");
            } else {
                o.add("keys%d..%d", s.low, s.high);
            }
            break;
        case Control::Note: o.add("note%d", s.low); break;
        case Control::Cc: o.add("cc%d", s.low); break;
        case Control::Bend: o.add("bend"); break;
        case Control::Touch: o.add("touch"); break;
        }
        o.add(" ->");
        for (int t = line.first; t < line.first + line.count; t++) {
            write_target(doc, doc.target[t], names, o);
        }
        if (o.full || o.n - start <= kMostLine) {
            return !o.full;
        }
    }
    return false;
}

}  // namespace

size_t write(const Doc &doc, char *text, size_t room)
{
    if (!text || room == 0 || !fit(doc)) {
        return 0;
    }
    Out o = {text, room, 0, false};
    o.add("quantumband %d\n", kVersion);
    for (int i = 0; i < doc.devices; i++) {
        const Device &d = doc.device[i];
        o.add("device %s = %04x:%04x \"%s\"\n", d.key, d.vendor, d.product, d.name);
    }
    for (int i = 0; i < doc.instruments; i++) {
        const Instrument &in = doc.instrument[i];
        o.add("instrument %s = %s \"%s\"\n", in.key, in.kind, in.name);
    }
    for (int l = 0; l < doc.lines; l++) {
        if (!line_into(doc, l, o)) {
            text[0] = 0;
            return 0;  // too long even so
        }
        o.add("\n");
    }
    if (o.full || o.n > kMostBytes) {
        text[0] = 0;
        return 0;
    }
    return o.n;
}

size_t write_line(const Doc &doc, int line, char *text, size_t room)
{
    if (!text || room == 0 || line < 0 || line >= doc.lines || !fit(doc)) {
        return 0;
    }
    Out o = {text, room, 0, false};
    if (!line_into(doc, line, o)) {
        text[0] = 0;
        return 0;
    }
    return o.n;
}

}  // namespace notation
