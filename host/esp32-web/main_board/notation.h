/*
 * notation.h
 * Description: the mapper setup as text, as docs/mapper.md "The notation" describes it: which
 *              devices, which instruments, and where each key, pad and knob goes. Reads all or
 *              nothing, with the first mistakes and their lines, and writes it back the same way
 * Status: complete for reading and writing, tested on a PC by main_board/tests/notation_test.cpp.
 *         Nothing on the board uses it yet
 * Required: nothing but the C library. No ESP-IDF, so that the PC can test it
 *
 * The text is hostile until it has been read: every length, number and name is checked, and a
 * file with any mistake changes nothing. Nothing in here allocates: a Doc is about 15 KB and
 * belongs in static memory, not on a stack.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace notation {

constexpr size_t kMostBytes = 32768;  // of a file
constexpr int kMostLines = 400;
constexpr size_t kMostLine = 160;  // bytes of one line, without its end
constexpr int kMostDevices = 16;
constexpr int kMostInstruments = 8;
constexpr int kMostTargets = 256;  // in all
constexpr int kMostPerLine = 8;    // targets of one source
constexpr int kMostMistakes = 10;  // shown, more are only counted
constexpr int kKeyLen = 12;        // of a short name
constexpr int kNameLen = 31;       // of a name in quotes, in bytes
constexpr int kVersion = 1;
constexpr int kSlowest = 30, kFastest = 300;  // tempo, as in knobs.h
constexpr int kMostTranspose = 48;            // as in devices.h

struct Device {
    char key[kKeyLen + 1];  // the short name
    uint16_t vendor, product;
    char name[kNameLen + 1];
};

struct Instrument {
    char key[kKeyLen + 1];
    char kind[kKeyLen + 1];  // sid, synth, drums, midi, as the instrument says
    char name[kNameLen + 1];
};

enum class Control : uint8_t {
    Keys,  // a part of the keyboard, from low to high: notes, wheels, pedal and pressure
    Note,  // one key or pad, number in low
    Cc,    // one controller, number in low
    Bend,
    Touch,  // pressure of the whole keyboard
};

struct Source {
    uint8_t device;   // index into Doc::device
    uint8_t channel;  // 1 to 16, 0 for any
    Control control;
    uint8_t low, high;  // Keys: the part. Note and Cc: the number, in both
};

enum class Does : uint8_t {
    Chosen,  // keys: the one you play
    None,    // nothing at all
    Play,    // keys: this instrument, with a transpose
    // On one instrument
    Volume,
    Mute,
    Voice,  // of the tune, number 1 to 3
    Choose,
    Tune,
    TuneStop,
    Setting,  // one the instrument lists, by its number
    Note,     // MIDI to the instrument, number and channel
    Cc,
    // On the band
    Next,
    Previous,
    Tempo,
    Tap,
    Run,
    Stop,
};

enum Word : uint8_t {
    kBackwards = 1,
    kJump = 2,  // does not wait until the knob has reached the value
    kToggle = 4,
    kHold = 8,
};

struct Target {
    Does does;
    uint8_t instrument;  // index into Doc::instrument, for all that are on one
    int8_t transpose;    // Play and Chosen
    uint8_t number;      // Voice 1 to 3, Note and Cc 0 to 127
    uint8_t channel;     // Note and Cc, 1 to 16
    uint8_t words;       // Word
    bool ranged;         // low and high are set
    int16_t low, high;   // percent for settings, beats a minute for Tempo, 0 to 127 for Cc
    uint16_t setting;
    char setting_name[kNameLen + 1];  // for people, the number counts
};

struct Line {
    Source source;
    uint16_t first;  // into Doc::target
    uint8_t count;
    uint16_t at;  // the line of the file that read() had it from, for people. write() and fit() skip it
};

struct Doc {
    int devices, instruments, lines, targets;
    Device device[kMostDevices];
    Instrument instrument[kMostInstruments];
    Line line[kMostLines];
    Target target[kMostTargets];
};

struct Mistakes {
    int count;  // all of them, also those not kept
    struct {
        int line;  // from 1, 0 for the whole file
        char what[72];
    } list[kMostMistakes];
};

// The whole file. False if there is any mistake, and then `out` is empty
bool read(const char *text, size_t len, Doc &out, Mistakes &mistakes);

// The same setup as text that read() takes, one line for each device, instrument and source, in
// the order of the Doc. Returns the length, 0 if it does not fit or the Doc is not fit to write.
// `out` gets a 0 at the end, so it needs one byte more
size_t write(const Doc &doc, char *out, size_t room);

// Fit to be a short name: 1 to 12 of a to z, digits and dashes, and not chosen, band or none
bool key_ok(const char *key);

// What can be written and read back as it is: every index in range, every number in its limits,
// every rule of read(). read() only makes such
bool fit(const Doc &doc);

}  // namespace notation
