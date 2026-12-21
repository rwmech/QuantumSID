/*
 * setups.h
 * Description: the setups of the mapper on the main board: several named texts in the notation
 *              of notation.h, one of them in use. Runs the lines it can, keeps the others and
 *              says why they do not run, and writes what the page changes back into the text
 * Status: complete for the keys of each device, the lines that are run today. Lines for knobs,
 *         pads, bend, touch and keys of one channel are kept and shown as not built yet.
 *         Tested on a PC by main_board/tests/setups_test.cpp
 * Required: notation.h, devices.h, conductor.h, main/text.h. No ESP-IDF, so that the PC can test it
 *
 * The design is docs/mapper.md, "Setups on the board". A text and the name of a setup are
 * hostile until they have been checked: names are 1 to 24 of A to Z, a to z, 0 to 9, - and _,
 * so that no name is a path, and a text is read all or nothing by notation::read().
 *
 * Nothing in here waits or allocates. The one Setups lives in stage.cpp, which holds its own lock
 * around every call and takes the lock of the band only inside it, never the other way round.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "conductor.h"
#include "devices.h"
#include "notation.h"
#include "text.h"

namespace setups {

constexpr int kMost = 16;     // setups on the board
constexpr int kNameLen = 24;  // bytes of a name
constexpr int kMostShown = 64;  // lines that do not run, listed for the page. More are counted
constexpr const char *kFirst = "Main";  // made on the first start
constexpr const char *kEmpty = "quantumband 1\n";

using Name = char[kNameLen + 1];

// 1 to 24 of A to Z, a to z, 0 to 9, - and _. Nothing else, so no dot, slash or space
bool name_ok(const char *name);
bool same_name(const char *a, const char *b);  // case does not count
// The kinds as the text has them, by band::UnitKind: other, sid, sampler, synth, gear
const char *kind_name(uint8_t kind);
bool kind_of(const char *name, uint8_t &kind);

// What became of a mapping line
enum class Is : uint8_t { Runs, Waits, NotBuilt };
enum class Why : uint8_t {
    None,
    DeviceAway,      // which: the device of the text that is not plugged in
    InstrumentAway,  // which: the instrument of the text that is not in the band
    Knobs,           // a source other than keys
    Channel,         // keys of one MIDI channel
    Parts,           // more parts of the keys than devices::kParts
    Targets,         // more instruments on one part than devices::kTargets
    Later,           // a line read() kept but cannot run, which: its notation::Later
};
struct State {
    Is is;
    Why why;
    uint8_t which;
};

// What a text asks of the band as it is now
struct Applied {
    bool named[devices::kDevices];  // the text says what this device plays
    devices::Setup plays[devices::kDevices];
    int8_t device_of[notation::kMostDevices];      // the device at the board, -1 for none
    uint8_t place_of[notation::kMostInstruments];  // the place in the band, 0 for none
    State line[notation::kMostLines];              // in the order of the Doc
};

// Room for the work of apply(), write_back() and the page, so that none of it is on a stack. It
// belongs in the external memory
struct Work {
    notation::Doc doc;
    uint16_t keep[notation::kMostLines];
    struct Waiting {
        uint8_t instrument;
        int8_t transpose;
        uint8_t low, high;
        int8_t part;  // in the new setup, the one that has most of its keys
    } waiting[notation::kMostTargets];
    bool gone[notation::kMostLines + 2];  // by the number of the line in the file
    bool used[notation::kMostLines];
    bool commented[notation::kMostLines];   // an old line whose comment went to a new one
    uint32_t at[notation::kMostLines + 2];  // where each line of the file starts
};

// Devices are matched by maker, product and name, then by maker and product. Instruments in
// the band by kind and name, then by kind alone if only one of that kind is left. Each one at
// the board is taken by one of the text at most. Keys without a line play the chosen one.
void apply(const notation::Doc &doc, const Conductor::View &v, Applied &out, Work &work);
void why_text(const notation::Doc &doc, const State &s, char *out, size_t room);
bool same(const devices::Setup &a, const devices::Setup &b);  // field by field

// The text with what device d plays now in place of its keys lines of all channels (*), and the
// device and the instruments declared if they were not. Every other line stays as it was, byte
// for byte, and so does a keys line that says the same as before. An instrument that waits for
// its turn in a part stays in the part that has most of its keys. Null and `written`, or what is wrong
const char *write_back(const char *text, size_t len, const notation::Doc &doc, const Applied &a, const Conductor::View &v,
                       int d, const devices::Setup &plays, Work &work, char *out, size_t room, size_t &written);

// Where the setups are kept. On the board files in /fs/b/setups and the name in use in NVS
class Files {
public:
    virtual ~Files() = default;
    // The names of those there that name_ok() takes, up to `most`. -1 if the storage is broken
    virtual int list(Name *names, int most) = 0;
    // The whole file. -1 if it is not there or cannot be read, more than room if it is larger
    virtual long read(const char *name, char *to, size_t room) = 0;
    virtual bool write(const char *name, const char *text, size_t len) = 0;  // whole or not at all
    virtual bool remove(const char *name) = 0;
    virtual bool in_use(Name &name) = 0;  // as kept, false for none
    virtual bool keep_in_use(const char *name) = 0;
};

class Setups {
public:
    struct Room {
        char text[notation::kMostBytes + 1];  // of the one in use
        char work[notation::kMostBytes + 1];
        notation::Doc doc, check;
        Work work_room;
        notation::Mistakes mistakes;  // of the one in use, while it does not read
        notation::Mistakes refused;   // of the last file the page sent
        Applied applied;
    };

    Setups(Room &room, Files &files) : room_(room), files_(files) {}

    // Reads the list and the one in use. On the first start it makes kFirst, empty. A file that
    // is broken or too large is listed and in use as it is, and nothing of it runs
    void start();
    bool ok() const { return ok_; }  // the storage works and there is one in use

    // What the devices are to play by the one in use, for those the text names that do not play
    // it already. Returns how many
    int apply(const Conductor::View &v, devices::Setup (&plays)[devices::kDevices], bool (&set)[devices::kDevices]);

    // The page changes what device d plays. Null if the band may take it: then commit() once it
    // has, or cancel()
    const char *change(const Conductor::View &v, int d, const devices::Setup &plays);
    // False if the text could not be stored. The band keeps what it took, and so does the text in
    // use: unstored() says so until store_again() or a later commit() could store it
    bool commit();
    void cancel() { pending_ = false; }
    bool unstored() const { return unstored_; }
    bool store_again();  // true once the text in use is stored

    // From the page. Null, or what is wrong in words
    const char *use(const char *name);
    const char *make(const char *name);  // a copy of the one in use, which is used from then on
    const char *drop(const char *name);
    // A whole text under that name, new or in place of one. refused() has the mistakes
    const char *put(const char *name, const char *text, size_t len);
    const notation::Mistakes &refused() const { return room_.refused; }
    size_t get(const char *name, char *out, size_t room);  // the text, 0 for none
    bool changed_use() { const bool c = again_; again_ = false; return c; }  // apply() is due

    uint32_t serial() const { return serial_; }  // another one when the page has to ask again
    const char *in_use() const { return ok_ ? active_ : ""; }
    void json(Json &j) const;  // for the page, see web_band.inc

private:
    int find(const char *name) const;
    void load();  // the one in use, into room_.text and room_.doc
    void add(const char *name);

    Room &room_;
    Files &files_;
    bool ok_ = false, broken_ = false, pending_ = false, again_ = false, unstored_ = false;
    size_t len_ = 0, pending_len_ = 0;
    Name names_[kMost] = {};
    int count_ = 0;
    Name active_ = "";
    uint32_t serial_ = 1, states_ = 0;
};

}  // namespace setups
