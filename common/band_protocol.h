/*
 * File: band_protocol.h
 * Description: What a main board and its units say to each other over ESP-NOW:
 *   frames, every message, what happens to lost and repeated ones, and the
 *   arithmetic of bars and beats. The written spec is docs/band-protocol.md.
 * Status: complete for band protocol version 1, without loops
 * Required libraries: none
 *
 * Nothing in here allocates, waits or knows about a radio. Times are passed in.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef BAND_PROTOCOL_H
#define BAND_PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

namespace band {

constexpr uint8_t kVersion = 1;
constexpr size_t kMaxFrame = 250;  // what every version of ESP-NOW takes
constexpr size_t kHeaderSize = 10;
constexpr size_t kMaxContent = kMaxFrame - kHeaderSize - 2;

constexpr int kMaxUnits = 8;
constexpr uint32_t kNoBand = 0;  // the number in a frame while looking for a band

// The hotspot of a main board is named with this and four hex digits, so that
// a unit finds it with an ordinary Wi-Fi scan.
constexpr const char *kHotspotPrefix = "QuantumBand-";
constexpr int kHotspotNameLen = 16;
bool is_main_hotspot(const char *ssid);

// Timing of the spec, for both sides.
constexpr uint32_t kHereEveryMs = 250;
constexpr uint32_t kHelloEveryMs = 1000;
constexpr uint32_t kCallEveryMs = 3000;   // main board: which units are free?
constexpr uint32_t kPingEveryMs = 250;   // main board, to each unit that is there
constexpr uint32_t kUnitGoneMs = 5000;   // main board: no frame from a unit for this long
constexpr uint32_t kMainGoneMs = 10000;  // unit: no HERE for this long
constexpr uint32_t kKeysEveryMs = 50;    // the keys that are down, while one is
constexpr uint32_t kKeysGoneMs = 300;    // a unit lets go of them after this silence
constexpr uint32_t kTuneStateEveryMs = 1000;

enum Type : uint8_t {
  MSG_HERE = 0x01,
  MSG_HELLO = 0x02,
  MSG_WELCOME = 0x03,
  MSG_BYE = 0x04,
  MSG_PING = 0x05,
  MSG_CALL = 0x06,
  MSG_INVITE = 0x07,
  MSG_MIDI = 0x10,
  MSG_KEYBOARD = 0x11,
  MSG_PORT = 0x12,
  MSG_SETTINGS = 0x21,
  MSG_SETTING = 0x22,
  MSG_CHANGED = 0x23,
  MSG_BEAT = 0x30,
  MSG_TUNE = 0x31,
  MSG_TUNE_STATE = 0x32,
  // Reserved, second step. Nothing reads or sends these yet.
  MSG_LOOP_OFFER = 0x40,
  MSG_LOOP_ASK = 0x41,
  MSG_LOOP_PART = 0x42,
  MSG_LOOP_DONE = 0x43,
  MSG_LOOP_RUN = 0x44,
};

// Frames ----------------------------------------------------------------------

struct Frame {
  uint8_t type;
  uint32_t band;
  uint16_t seq;
  const uint8_t *content;  // points into the received data
  size_t len;
};

enum class Bad : uint8_t {
  Nothing,  // the frame is good
  Length,
  Magic,  // some other ESP-NOW device
  Version,
  Crc,
};

// Writes a frame into `out`, which has room for kMaxFrame bytes. `content` may
// already be in its place there, at out + kHeaderSize. Returns the length, or 0
// if the content is too long.
size_t encode_frame(uint8_t type, uint32_t band, uint16_t seq,
                    const uint8_t *content, size_t len, uint8_t *out);
Bad decode_frame(const uint8_t *data, size_t len, Frame &out);

// The numbers one sender gives to what it sends to one receiver, or to all. Start
// it at a random number, or a board that restarts looks like one that repeats.
class Numbers {
 public:
  explicit Numbers(uint16_t first = 0) : next_(first) {}
  uint16_t next() { return next_++; }

 private:
  uint16_t next_;
};

// The other end. One for what a sender sends to us, one for what it sends to all.
class Arrivals {
 public:
  // False if this one was here before or is older than one that was: drop it.
  bool take(uint16_t seq);
  void restart() { known_ = false; }  // the sender said HELLO or HERE anew
  uint32_t good() const { return good_; }
  uint32_t lost() const { return lost_; }
  uint32_t repeated() const { return repeated_; }

 private:
  // Further back or ahead than this is a board that started again.
  static constexpr uint16_t kBack = 32, kAhead = 1000;

  bool known_ = false;
  uint16_t last_ = 0;
  uint32_t good_ = 0, lost_ = 0, repeated_ = 0;
};

// Messages --------------------------------------------------------------------
//
// encode() returns the length of the content and needs kMaxContent bytes of room.
// decode() returns false if the length or a value is wrong, and `out` may then be
// half filled. A message of fixed length may be longer than this version knows,
// because a later one may add fields at the end. Text is at most its array less
// one byte, always ends with a 0 after decode(), and can hold any other byte.

constexpr size_t kNameSize = 24;
constexpr size_t kSsidSize = 33;

enum HereFlag : uint8_t {
  HERE_HAS_ROOM = 1,  // a new unit can join
};

struct Here {
  uint32_t run;  // random, made when the main board starts. Another one: say HELLO again
  uint8_t channel;
  uint8_t flags;
  char name[kNameSize];
  char ssid[kSsidSize];
};
size_t encode(const Here &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Here &out);

enum UnitKind : uint8_t { UNIT_OTHER = 0, UNIT_SID = 1, UNIT_SAMPLER = 2, UNIT_SYNTH = 3, UNIT_GEAR = 4 };

enum Ability : uint16_t {
  CAN_TUNES = 1,
  CAN_LOOPS = 2,
  CAN_VOLUME = 4,
  CAN_MUTE = 8,
  CAN_SOUNDS = 16,    // a setting of kind Choice picks the sound
  CAN_SETTINGS = 32,  // answers SETTINGS
  CAN_PORT = 64,      // passes on what is played on its own USB port, see Port
  CAN_SKIN = 128,     // takes the band's skin, setting SET_SKIN, and answers it with CHANGED
};

enum HelloFlag : uint8_t {
  // Nobody has it. Answer to a CALL, in a frame with kNoBand. Its place is not 0 only if it
  // belongs to the band that calls and comes back there by itself: that one may take it without
  // asking anybody. 0 also for a unit that was set to work alone, or was in there only for now
  HELLO_FREE = 1,
};

struct Hello {
  uint8_t id[6];  // its own hardware address, never changes. A unit sends from it
  uint8_t kind;   // UnitKind
  uint8_t place;  // the one it had in this band, 0 for none. See HELLO_FREE
  uint8_t fw[3];
  uint8_t channels;  // how many MIDI channels mean something to it
  uint8_t voices;    // notes at once
  uint16_t sounds;
  uint16_t abilities;
  uint32_t ip;  // its page, in network byte order as it lies in memory. 0 for none yet
  char name[kNameSize];
  uint8_t flags = 0;  // HelloFlag. Came later, and 0 if it is not there
};
size_t encode(const Hello &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Hello &out);

enum JoinFlag : uint8_t {
  // The unit is in this band until either side is powered off or starts again, and free then.
  // Without it the unit comes back by itself every time.
  JOIN_FOR_NOW = 1,
};

struct Welcome {
  uint8_t place;   // 1 to kMaxUnits, 0: not now, there is no room or nobody has allowed it yet
  uint64_t clock;  // see Beat
  uint16_t tempo;
  uint8_t beats_in_bar;
  uint8_t flags = 0;  // JoinFlag. Came later, and 0 if it is not there
};
size_t encode(const Welcome &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Welcome &out);

enum ByeReason : uint8_t {
  BYE_LEAVING = 0,
  BYE_UNKNOWN = 1,  // main board to a unit it does not have: say HELLO
  BYE_REMOVED = 2,  // main board: somebody took this unit out of the band
  // Unit, to the main board it had before, with the number of that band: another one has it
  BYE_ELSEWHERE = 3,
};
struct Bye {
  uint8_t reason;
};
size_t encode(const Bye &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Bye &out);

// To all, every kCallEveryMs: which units are free? Those answer with HELLO and HELLO_FREE.
struct Call {
  char ssid[kSsidSize];  // of its hotspot
};
size_t encode(const Call &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Call &out);

// To a free unit: join this band. The number of the band is the one in the frame. The same
// one can come again and changes nothing then.
struct Invite {
  uint8_t main[6];  // the address of its hotspot, which it also sends this from
  uint8_t channel;
  uint8_t flags;  // JoinFlag
  char ssid[kSsidSize];
};
size_t encode(const Invite &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Invite &out);

// The asker measures with its own timer, and subtracts the time the other took.
// The answer also says who plays, for a light on the main board's page.
enum Player : uint8_t {
  PLAYED_KEYBOARD = 1,  // the unit's own
  PLAYED_PAGE = 2,
  PLAYED_RADIO = 4,
  PLAYED_TUNE = 8,
  PLAYED_DEMO = 16,
};

struct Ping {
  bool answer;
  uint16_t number;
  uint64_t sent_us;   // the asker's timer, comes back as it was
  uint32_t held_us;   // answer: from receiving to sending
  uint64_t clock_us;  // the shared clock of whoever sends this, 0 if it has none
  uint16_t notes;     // answer: notes started in the unit by anybody, starts over after 65535
  uint8_t played;     // answer: Player bits, who did since the answer before
};
size_t encode(const Ping &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Ping &out);
Ping answer(const Ping &ask, uint32_t held_us, uint64_t clock_us, uint16_t notes = 0,
            uint8_t played = 0);
// One way, half of there and back. False if the numbers make no sense.
bool delay_of(const Ping &answer, uint64_t now_us, uint32_t &one_way_us);

constexpr int kMaxMidi = 16;

struct MidiEvent {
  uint8_t msg[3];  // a channel message, 0x80 to 0xEF. What it has no use for is 0
  uint16_t age;    // in 0.1 ms, when the frame was made
};

enum MidiFlag : uint8_t {
  // Everything that came by radio to rest, before the events in here. Sent when the
  // keyboard goes to another unit or is unplugged.
  MIDI_REST = 1,
};

struct Midi {
  uint8_t flags;
  uint8_t count;
  MidiEvent event[kMaxMidi];
  // After those events:
  uint8_t keys[16];       // a bit for each key that is down, on whichever channel
  uint8_t pedal;          // the last value of controller 64
  uint8_t pedal_channel;  // 0 to 15

  bool key(uint8_t note) const { return keys[note >> 3 & 15] >> (note & 7) & 1; }
};
size_t encode(const Midi &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Midi &out);

constexpr size_t kKeyboardNameSize = 64;

struct Keyboard {
  bool plugged;
  uint16_t vendor, product;
  char name[kKeyboardNameSize];
};
size_t encode(const Keyboard &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Keyboard &out);

// PORT, main board to unit: what the unit does with what is played on its own USB port.
// With 1 and 2 MIDI and KEYBOARD go from the unit to the main board, as they do the other way.
enum PortUse : uint8_t {
  PORT_KEEP = 0,  // plays it and keeps it to itself, as without a band. From the start
  PORT_COPY = 1,  // plays it and sends a copy
  PORT_SEND = 2,  // sends it and does not play it
};

struct Port {
  uint8_t use;  // PortUse
};
size_t encode(const Port &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Port &out);  // false for a use it does not know

// Settings ----------------------------------------------------------------------

enum SettingKind : uint8_t {
  SETTING_VALUE = 0,
  SETTING_CHOICE = 1,
  SETTING_SWITCH = 2,  // two values
  SETTING_PRESS = 3,   // does something once when set to 1, and has no value
  SETTING_LEVEL = 4,   // like a wheel: not kept by the unit, and not told back
};

// Numbers that mean the same in every kind of unit. One announces only those it has.
// Its own settings start at SET_OWN, and what is between stays reserved.
enum SettingNumber : uint16_t {
  SET_VOLUME = 1,
  SET_MUTE = 2,    // 1 is silent
  SET_VOICE1 = 3,  // of a SID tune, 1 is heard
  SET_VOICE2 = 4,
  SET_VOICE3 = 5,
  // The keyboard on the unit's own USB port plays for the band too, 1 yes. From units with
  // CAN_PORT, which then never pass on what is played there with 0. See Port
  SET_SHARES_PORT = 6,
  // The skin of the web pages, from the main board to each unit, by its number in
  // host/esp32-web/web/skin.js. 0 is none. Never in a unit's SETTINGS list, and only to units
  // with CAN_SKIN. See Skin
  SET_SKIN = 7,
  SET_OWN = 16,
};

constexpr int kMostSkin = 63;  // numbers of SET_SKIN that a unit keeps. A higher one counts as 0

constexpr int kFullValue = 16383;
constexpr size_t kSettingNameSize = 32;
constexpr int kMaxSettingRows = 16;  // in one page
// Never on the radio: decode() gives a row this kind if its span or its kind is wrong. It counts
// as a place in the list and is no setting
constexpr uint8_t kNoSetting = 0xFF;

struct SettingRow {
  uint16_t number;  // stays the same in every later firmware
  uint8_t kind;     // SettingKind
  int16_t low, high;
  uint16_t value;  // now, as steps above low
  char name[kSettingNameSize];
};

// The list, a page at a time. Ask for `first` 0, then for first + count, until
// total. Ask again for what does not come.
struct SettingsAsk {
  uint16_t first;
};
struct SettingsPage {
  uint16_t total;
  uint16_t first;
  uint8_t count;
  SettingRow row[kMaxSettingRows];
};
bool is_settings_ask(const uint8_t *p, size_t len);
size_t encode(const SettingsAsk &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, SettingsAsk &out);
// Takes as many rows as fit, and puts that number into in.count.
size_t encode(SettingsPage &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, SettingsPage &out);

// SETTING and CHANGED. A value is in steps above the lowest, so nothing is lost on
// the way and it is never negative.
constexpr int kMaxValues = 56;
struct Values {
  uint8_t count;
  struct {
    uint16_t number, value;
  } at[kMaxValues];
};
size_t encode(const Values &in, uint8_t *out);
// One above kFullValue is a mistake of its sender. In CHANGED, so for the main board, it is taken as
// the highest, so that the others in there still count. In SETTING it refuses the message: a
// volume at its highest is worse than one that did not move.
bool decode(const uint8_t *p, size_t len, Values &out, bool changed = false);

// A knob position, 0 to kFullValue, as a value for a setting, and back.
uint16_t value_at(int position, int low, int high);
int position_of(uint16_t value, int low, int high);

// Time ----------------------------------------------------------------------------

constexpr uint16_t kMinTempo = 1000, kMaxTempo = 50000;  // 10 to 500 BPM
constexpr int kTicks = 960;                              // in a beat

struct Beat {
  bool running;
  uint64_t clock;  // microseconds on the clock of the hotspot, when beat `number` is or was
  uint32_t number;  // from 0, which is the first of a bar
  uint16_t tempo;   // in 1/100 BPM
  uint8_t beats_in_bar;
};
size_t encode(const Beat &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Beat &out);

// Bars and beats, worked out from the last BEAT. The length of a bar may only change
// while stopped, because bars are counted from beat 0. A unit passes in the clock plus
// its own offset to be that much early.
class BarClock {
 public:
  void take(const Beat &beat) { beat_ = beat; }
  void stop() { beat_.running = false; }
  bool running() const { return beat_.running; }
  const Beat &last() const { return beat_; }

  int64_t ticks_at(uint64_t clock) const;  // since beat 0, rounded down. Negative before it
  uint64_t clock_at(int64_t ticks) const;  // the first microsecond of that tick, 0 at least
  int64_t ticks_in_bar() const { return int64_t{beat_.beats_in_bar} * kTicks; }
  int64_t bar_at(uint64_t clock) const;       // from 0, negative before beat 0
  int64_t next_bar_at(uint64_t clock) const;  // the one that starts at or after it
  uint64_t clock_of_bar(int64_t bar) const { return clock_at(bar * ticks_in_bar()); }

 private:
  Beat beat_ = {false, 0, 0, 12000, 4};
};

// Tunes ---------------------------------------------------------------------------

enum TuneDo : uint8_t { TUNE_PLAY = 0, TUNE_STOP = 1, TUNE_PAUSE = 2, TUNE_RESUME = 3 };

struct Tune {
  uint8_t action;  // TuneDo
  uint8_t song;    // from 1, 0 for the first one of the file
  uint32_t id;     // as in TUNE STATE, 0 for the one chosen last
  uint64_t clock;  // play then, 0 for now
};
size_t encode(const Tune &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, Tune &out);

enum TunePhase : uint8_t {
  TUNE_NONE = 0,
  TUNE_LOADING = 1,
  TUNE_PLAYING = 2,
  TUNE_PAUSED = 3,
  TUNE_WAITING = 4,  // loaded, starts at the time it was given
};

struct TuneState {
  uint8_t phase;  // TunePhase
  uint8_t song, songs;
  uint8_t voices;  // a bit for each voice that is heard
  uint32_t id;
  uint32_t position_ms;
  uint32_t length_ms;  // 0 if it is not known
  char name[40];
};
size_t encode(const TuneState &in, uint8_t *out);
bool decode(const uint8_t *p, size_t len, TuneState &out);

// Keys ------------------------------------------------------------------------------

// Main board: turns what a keyboard sends into MIDI messages for one unit. One for
// each unit. Not safe for two tasks at once.
class KeySender {
 public:
  // False if there was no room. Then it is gone, and the list of keys still ends it.
  // What is not a channel message is left out. Steps of a wheel or knob that come faster
  // than the radio takes them become one.
  bool add(const uint8_t *msg, size_t len, int64_t now_us);
  // Another unit gets the keyboard, or it was unplugged: all keys, wheels and the pedal.
  // Said again until it is confirmed.
  void let_go();

  bool due(int64_t now_us) const;  // something is to be sent now
  void make(int64_t now_us, Midi &out);
  // How the last make() went. What did not arrive goes out again, except the start of a
  // note, because late is worse than never.
  void sent(bool arrived);

  bool holding() const;  // a key or the pedal is down, or a pitch wheel off its middle
  uint32_t dropped() const { return dropped_; }

 private:
  struct Waiting {
    uint8_t msg[3];
    int64_t at;
  };
  static constexpr int kRoom = 48;
  static constexpr int64_t kStaleUs = 100000;     // the start of a note is not sent later
  static constexpr int64_t kFirstRetryUs = 5000;  // twice as long with every failure
  static constexpr int kMostRetries = 7;

  void track(const uint8_t *msg);

  Waiting queue_[kRoom] = {};
  int count_ = 0;
  Waiting flying_[kMaxMidi] = {};
  int flying_count_ = 0;
  bool rest_ = false;  // let_go() has not been sent yet, or did not arrive
  bool flying_rest_ = false;
  int failures_ = 0;  // in a row
  uint8_t down_[16][16] = {};
  uint8_t pedal_ = 0, pedal_channel_ = 0;
  uint16_t bent_ = 0;  // a bit for each channel whose pitch wheel is off the middle
  int64_t last_ = 0;
  uint32_t dropped_ = 0;
};

// Unit: plays those messages, repairs what got lost, and ends everything when they stop.
class KeyReceiver {
 public:
  class Out {
   public:
    virtual ~Out() = default;
    virtual void midi(const uint8_t msg[3], uint16_t age) = 0;
    virtual void rest() = 0;  // the radio went quiet: keys, wheels and pedal, for now
    virtual void gone() = 0;  // the keyboard went to another unit
  };

  void message(const Midi &midi, int64_t now_us, Out &out);
  void tick(int64_t now_us, Out &out);  // every 50 ms or more often
  void leave(Out &out);                 // the unit leaves the band
  bool holding() const;  // a key or the pedal is down, or a pitch wheel off its middle
  uint32_t repaired() const { return repaired_; }
  uint32_t timeouts() const { return timeouts_; }

 private:
  void track(const uint8_t *msg);
  void forget();

  uint8_t down_[16][16] = {};
  uint8_t pedal_ = 0, pedal_channel_ = 0;
  uint16_t bent_ = 0;  // a bit for each channel whose pitch wheel is off the middle
  bool present_ = false;  // a keyboard over there plays this unit
  int64_t last_ = 0;
  uint32_t repaired_ = 0, timeouts_ = 0;
};

}  // namespace band

#endif  // BAND_PROTOCOL_H
