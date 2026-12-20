/*
 * render.cpp
 * Description: plays every sound on a PC with the engine of the firmware, writes WAV files and
 *              looks for silence, clipping, wrong pitch, keys that get lost in a chord, notes
 *              that do not end and controllers that a sound change forgets
 * Status: complete
 * Required: built and started by run.py
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "demo.h"
#include "engine.h"
#include "sounds.h"

extern "C" {
int16_t *amy_simple_fill_buffer();
}

namespace {

constexpr int kRate = 44100, kBlock = 256;
constexpr float kBends = -0.9f;  // dB, AMY's output starts to flatten peaks here
using Audio = std::vector<int16_t>;  // left and right in turn

int g_failed = 0;
std::string g_break;  // the planted bug

void fail(const char *sound, const std::string &what)
{
    printf("FAIL %s: %s\n", sound, what.c_str());
    g_failed++;
}

void render(Audio &out, float seconds)
{
    const int blocks = static_cast<int>(seconds * kRate / kBlock + 0.5f);
    for (int i = 0; i < blocks; i++) {
        const int16_t *b = amy_simple_fill_buffer();
        out.insert(out.end(), b, b + 2 * kBlock);
    }
}

void off(int note)
{
    if (g_break != "stuck") engine::note_off(note);
}

struct Level {
    float peak = 0, rms = 0;  // dB below full scale
    int clipped = 0;
};

float db(double x) { return x > 1e-6 ? static_cast<float>(20 * log10(x)) : -120; }

// rms: of the parts that are not quiet, without the lowest bass, which a small speaker loses
Level level(const Audio &a, float from = 0)
{
    Level l;
    int peak = 0;
    std::vector<double> parts;
    double low = 0, sum = 0;
    int n = 0;
    for (size_t i = static_cast<size_t>(from * kRate) * 2; i + 1 < a.size(); i += 2) {
        for (int c = 0; c < 2; c++) {
            const int v = abs(a[i + c]);
            if (v > peak) peak = v;
            if (v >= 32700) l.clipped++;
        }
        const double x = (a[i] + a[i + 1]) / 65536.0;
        low += (x - low) * 0.017;  // 120 Hz
        sum += (x - low) * (x - low);
        if (++n == kRate / 5) {
            parts.push_back(sum / n);
            sum = n = 0;
        }
    }
    double top = 0, total = 0;
    int used = 0;
    for (double p : parts) top = p > top ? p : top;
    for (double p : parts)
        if (p > top / 30) total += p, used++;
    l.peak = db(peak / 32768.0);
    l.rms = used ? db(sqrt(total / used)) : -120;
    return l;
}

void write_wav(const std::string &path, const Audio &a)
{
    FILE *f = fopen(path.c_str(), "wb");
    if (!f) {
        fail(path.c_str(), "cannot write");
        return;
    }
    const uint32_t bytes = static_cast<uint32_t>(a.size() * 2);
    auto u32 = [f](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [f](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f), u32(36 + bytes), fwrite("WAVEfmt ", 1, 8, f), u32(16);
    u16(1), u16(2), u32(kRate), u32(kRate * 4), u16(4), u16(16);
    fwrite("data", 1, 4, f), u32(bytes), fwrite(a.data(), 2, a.size(), f);
    fclose(f);
}

// How far the sound is from the key, in cents. The strength of the match in match, 0 to 1.
float cents_off(const Audio &a, float from, int note, float *match)
{
    const double want = kRate / (440 * pow(2, (note - 69) / 12.0));
    const size_t at = static_cast<size_t>(from * kRate), len = kRate / 4;
    std::vector<double> x;
    for (size_t i = at; i < at + 2 * len && 2 * i + 1 < a.size(); i++) x.push_back(a[2 * i] + a[2 * i + 1]);
    auto same = [&](int lag) {
        double ab = 0, aa = 0, bb = 0;
        for (size_t i = 0; i < len && i + lag < x.size(); i++)
            ab += x[i] * x[i + lag], aa += x[i] * x[i], bb += x[i + lag] * x[i + lag];
        return aa * bb > 0 ? ab / sqrt(aa * bb) : 0;
    };
    // Two periods, so that a sound an octave down still matches, and the step is finer
    const int low = static_cast<int>(2 * want * 0.94), high = static_cast<int>(2 * want * 1.06) + 1;
    int best = low;
    double top = -1;
    for (int lag = low; lag <= high; lag++) {
        const double s = same(lag);
        if (s > top) top = s, best = lag;
    }
    const double l = same(best - 1), r = same(best + 1), bow = l - 2 * top + r;
    const double lag = best + (bow != 0 ? 0.5 * (l - r) / bow : 0);
    *match = static_cast<float>(top);
    return static_cast<float>(1200 * log2(2 * want / lag));
}

// How strong the lowest partial of a key gets in 1.5 s, in dB. Detuned oscillators cancel each other
// now and then, so one look is not enough
float strength(const Audio &a, int note)
{
    const double step = 2 * M_PI * 440 * pow(2, (note - 69) / 12.0) / kRate;
    const size_t len = kRate / 4;
    double top = 0;
    for (size_t at = 0; 2 * (at + len) <= a.size(); at += len / 2) {
        double re = 0, im = 0;
        for (size_t i = 0; i < len; i++) {
            const double x = (a[2 * (at + i)] + a[2 * (at + i) + 1]) / 65536.0;
            const double window = 0.5 - 0.5 * cos(2 * M_PI * i / len);
            re += x * window * cos(step * i), im += x * window * sin(step * i);
        }
        top = fmax(top, sqrt(re * re + im * im) / len);
    }
    return db(top);
}

// Every key of a chord has to be in it. If voices share oscillators, the later keys take them from
// the ones before. None of the keys is a harmonic of another
float lost_in_chord(int index)
{
    static const int kKeys[] = {48, 53, 57, 62};
    auto play = [&](int only) {
        engine::choose(index, 8);
        engine::controller(11, 64);
        for (int note : kKeys)
            if (!only || note == only) engine::note_on(note, 100);
        Audio a;
        render(a, 1.5f);
        return a;
    };
    const Audio chord = play(0);
    float worst = 0;
    for (int note : kKeys) {
        const float less = strength(play(note), note) - strength(chord, note);
        if (less > worst) worst = less;
    }
    engine::controller(11, 127);
    return worst;
}

Audio play_demo(const sounds::Sound &s)
{
    Audio a;
    demo::Player player;
    uint32_t blocks = 0;
    player.start(s.demo, 0);
    while (player.tick(static_cast<uint32_t>(blocks * 1000ull * kBlock / kRate),
                       [](uint8_t n, uint8_t v) { v ? engine::note_on(n, v) : off(n); }) &&
           blocks < 60 * kRate / kBlock) {
        render(a, static_cast<float>(kBlock) / kRate);
        blocks++;
    }
    render(a, 2.5f);
    return a;
}

// Eight voices at full velocity, in several chords: the highest peak in dB as it would be without
// AMY's limiter, so measured with everything turned down. The samples at full scale in clipped.
float eight_voices(int index, bool drums, int *clipped)
{
    static const int kChords[][8] = {{45, 49, 53, 57, 61, 65, 69, 73}, {36, 43, 48, 52, 55, 60, 64, 67},
                                     {28, 31, 35, 38, 40, 43, 47, 50}, {60, 64, 67, 71, 72, 76, 79, 84},
                                     {33, 40, 45, 52, 57, 69, 81, 93}, {24, 36, 48, 60, 72, 84, 96, 43}};
    static const int kHits[][8] = {{35, 36, 37, 38, 39, 40, 41, 42}, {36, 38, 42, 49, 45, 47, 50, 57}};
    constexpr int kDown = 64;
    float top = -120;
    *clipped = 0;
    for (int c = 0; c < (drums ? 2 : 6); c++) {
        for (int expression : {kDown, 127}) {
            engine::choose(index, 8);
            if (!drums && engine::voices() != 8) fail(sounds::kTable[index].name, "has no eight voices");
            engine::controller(11, expression);
            Audio a;
            for (int i = 0; i < 8; i++) engine::note_on(drums ? kHits[c][i] : kChords[c][i], 127);
            render(a, 1.5f);
            const Level l = level(a);
            *clipped += l.clipped;
            const float peak = l.peak - 40 * log10f(expression / 127.0f);
            if (expression == kDown && peak > top) top = peak;
        }
    }
    return top;
}

void check(int index, const std::string &folder)
{
    const sounds::Sound &s = sounds::kTable[index];
    const bool drums = s.demo == demo::Style::Drums;
    if (!engine::choose(index)) return fail(s.name, "does not load");

    const Audio piece = play_demo(s);
    char file[160];
    snprintf(file, sizeof file, "%02d %s.wav", index, s.name);
    write_wav(folder + "/" + file, piece);
    const Level whole = level(piece);
    if (whole.rms < -45) fail(s.name, "the demo is silent");
    if (whole.clipped) fail(s.name, "the demo clips in " + std::to_string(whole.clipped) + " samples");

    // Every key by itself
    engine::choose(index);
    Audio quiet;
    render(quiet, 0.3f);
    const int first = drums ? 35 : 24, last = drums ? 57 : 96;
    float worst_cents = 0, lowest = 0, highest = -120, worst_match = 1;
    int worst_key = 0;
    for (int note = first; note <= last; note++) {
        if (drums && (note == 52 || note == 53 || note == 54 || note == 55 || note == 56)) continue;
        Audio a;
        engine::note_on(note, 100);
        render(a, 1.0f);
        off(note);
        render(a, 0.1f);
        engine::silence();
        render(a, 0.05f);
        const Level l = level(a);
        if (l.peak < -50) fail(s.name, "key " + std::to_string(note) + " is silent");
        if (l.clipped) fail(s.name, "key " + std::to_string(note) + " clips");
        if (l.peak < lowest) lowest = l.peak;
        if (l.peak > highest) highest = l.peak;
        if (drums || note < 36 || note > 84) continue;
        float match;
        const float cents = cents_off(a, 0.15f, note + (g_break == "pitch"), &match);
        if (match < worst_match) worst_match = match;
        if (match > 0.6f && fabsf(cents) > fabsf(worst_cents)) worst_cents = cents, worst_key = note;
    }
    if (fabsf(worst_cents) > 25) {
        char text[80];
        snprintf(text, sizeof text, "key %d is %.0f cents off", worst_key, worst_cents);
        fail(s.name, text);
    }

    // Louder with more velocity, held by the pedal, and everything ends
    float soft = 0, hard = 0, held = 0;
    if (!drums) {
        for (int pass = 0; pass < 2; pass++) {
            engine::choose(index);
            Audio a;
            engine::note_on(57, pass ? 120 : 40);
            render(a, 0.6f);
            (pass ? hard : soft) = level(a).peak;
        }
        float by_key = 0;
        for (int pass = 0; pass < 2; pass++) {
            engine::choose(index);
            Audio a;
            engine::note_on(57, 100);
            render(a, 0.2f);
            if (pass) {
                if (g_break != "pedal") engine::controller(64, 127);
                engine::note_off(57);
            }
            render(a, 0.5f);
            (pass ? held : by_key) = level(a, 0.5f).peak;
            engine::controller(64, 0);
        }
        if (fabsf(held - by_key) > 5) fail(s.name, "the pedal does not hold");
    }

    const float lost = drums ? 0 : lost_in_chord(index);
    if (lost > 6) fail(s.name, "a key is lost in a chord, it has " + std::to_string(lost) + " dB less");

    int clipped;
    const float eight = eight_voices(index, drums, &clipped);
    if (clipped || eight > kBends)
        fail(s.name, "8 voices at full velocity clip, the peak is at " + std::to_string(eight) + " dB");
    // Beyond what there is headroom for: only to know how bad it gets
    int beyond = 0;
    if (!drums) {
        engine::choose(index, 16);
        Audio a;
        for (int i = 0; i < 16; i++) engine::note_on(36 + i * 3, 127);
        render(a, 1.5f);
        beyond = level(a).clipped;
    }

    // All voices at full velocity, let go: does it end
    engine::choose(index);
    Audio full;
    const int keys = drums ? 8 : engine::voices();
    for (int i = 0; i < keys; i++) engine::note_on(drums ? 35 + i : 45 + i * 4, 127);
    render(full, 1.5f);
    for (int i = 0; i < keys; i++) off(drums ? 35 + i : 45 + i * 4);
    Audio tail;
    float gone = -1, left = 0;
    for (int i = 0; i < 40 && gone < 0; i++) {
        Audio part;
        render(part, 0.25f);
        left = level(part).peak;
        if (left < -70) gone = i * 0.25f;
    }
    if (gone < 0) fail(s.name, "still sounds 10 s after the keys, at " + std::to_string(int(left)) + " dB");

    // Cut off at once
    engine::note_on(60, 127);
    render(tail, 0.2f);
    engine::silence();
    tail.clear();
    render(tail, 0.1f);
    tail.clear();
    render(tail, 0.2f);
    if (level(tail).peak > -70) fail(s.name, "stop does not stop it");

    printf("%2d  %-20s %6.1f %6.1f %7.1f %7d %6.1f %6.1f %6.0f %5.2f %6.1f %6.1f %6.1f %6.2f\n", index, s.name,
           whole.rms, whole.peak, eight, beyond, lowest, highest, worst_cents, worst_match,
           hard - soft, held, lost, gone);
}

// Volume, wheel and pedal stay where they are when the sound changes and after a stop
void check_controllers(int from, int to)
{
    const char *name = "controllers";
    auto peak = [](int note, float seconds) {
        Audio a;
        if (note) engine::note_on(note, 100);
        render(a, seconds);
        return level(a, seconds / 2).peak;
    };
    engine::choose(to);
    const float plain = peak(57, 0.4f);
    engine::choose(from);
    engine::controller(7, 64);
    engine::controller(64, 127);
    for (int pass = 0; pass < 2; pass++) {
        if (pass)
            engine::silence();
        else
            engine::choose(to);
        const char *after = pass ? " after a stop" : " after a sound change";
        const float now = peak(57, 0.4f);
        if (plain - now < 8 || plain - now > 16) fail(name, "the volume is not kept" + std::string(after) + ": " + std::to_string(plain - now) + " dB");
        engine::note_off(57);
        if (peak(0, 1) < now - 3) fail(name, std::string("the pedal is not kept") + after);
    }
    engine::controller(64, 0);
    if (peak(0, 2) > -60) fail(name, "the pedal up does not let go after a sound change");
    engine::controller(7, 127);

    // The wheel brings vibrato: the pitch of two moments differs
    for (int pass = 0; pass < 2; pass++) {
        engine::controller(1, pass ? 127 : 0);
        engine::choose(from), engine::choose(to);
        Audio a;
        engine::note_on(69, 100);
        render(a, 1.5f);
        float low = 1000, high = -1000, match;
        for (float at = 0.3f; at < 0.9f; at += 0.04f) {
            const float cents = cents_off(a, at, 69, &match);
            low = cents < low ? cents : low, high = cents > high ? cents : high;
        }
        if (pass != (high - low > 5)) fail(name, pass ? "the wheel is not kept" : "vibrato without the wheel");
    }
    engine::controller(1, 0);

    // Brightness closes the filter
    engine::choose(to);
    const float open = peak(81, 0.4f);
    engine::controller(74, 0);
    engine::choose(from), engine::choose(to);
    const float now = peak(81, 0.4f);
    if (now > open - 3) fail(name, "the brightness is not kept: " + std::to_string(open) + " to " + std::to_string(now));
    engine::controller(74, 64);
}

}  // namespace

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    if (argc > 2) g_break = argv[2];
    if (!engine::start(true)) return fail("engine", "does not start"), 1;
    printf("levels in dB of full scale. eight: 8 voices at full velocity, more than -0.9 is too much.\n"
           "clip16: samples at full scale with 16 of them. key-/key+: quietest and loudest key.\n"
           " cents: worst pitch, match: how clear the pitch is. vel: 120 over 40.\n"
           "held: with the pedal. lost: what a key loses in a chord. end: seconds until silent\n");
    printf(" n  sound                   rms   peak   eight  clip16   key-   key+  cents match    vel   held   lost    end\n");
    for (int i = 0; i < sounds::kCount; i++) check(i, argv[1]);

    int strings = 0, organ = 0;
    for (int i = 0; i < sounds::kCount; i++) {
        if (!strcmp(sounds::kTable[i].name, "String Ensemble")) strings = i;
        if (!strcmp(sounds::kTable[i].name, "Drawbar Organ")) organ = i;
    }
    check_controllers(organ, strings);

    // What must be ignored
    if (engine::choose(-1) || engine::choose(sounds::kCount) || engine::choose(1 << 30))
        fail("engine", "takes a sound that is not there");
    engine::choose(0, 1 << 20);
    if (engine::voices() > engine::kMaxVoices) fail("engine", "takes too many voices");
    for (int n : {-1, 0, 128, 1 << 20}) engine::note_on(n, 100), engine::note_off(n);
    for (int v : {-5, 0, 128}) engine::note_on(60, v);
    engine::bend(99999), engine::controller(999, 5), engine::controller(1, 400);
    Audio a;
    render(a, 0.05f);  // the chorus of the sound before
    a.clear();
    render(a, 0.2f);
    if (level(a).peak > -70) fail("engine", "a key out of range sounds at " + std::to_string(level(a).peak));
    printf("%s\n", g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
