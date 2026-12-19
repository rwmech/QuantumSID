/*
 * File: engine.cpp
 * Description: The commands, the audio loop and the switch between tune and
 *   keyboard, see engine.h.
 * Status: complete for protocol version 1
 * Required libraries: common/ and third_party/resid16 of this repo
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "engine.h"

#include <string.h>

#include <atomic>

#include "demo_tune.h"
#include "player.h"
#include "psid.h"
#include "qsid_crc.h"
#include "qsid_instrument.h"
#include "sid_chip.h"
#include "synth.h"

namespace qsid {
namespace engine {

namespace {

// What owns the SID. The keyboard also has it while nothing sounds.
enum Mode : uint8_t { MODE_KEYBOARD, MODE_TUNE, MODE_PAUSED };

enum Upload : uint8_t {
  UPLOAD_NONE,
  UPLOAD_RUNNING,
  UPLOAD_DONE,  // the file is checked and can be played
  UPLOAD_REFUSED,
};

constexpr uint8_t kDefaultVolume = 192;

// Loudest gain, with 16 fraction bits. Three voices at full level then come to
// three quarters of the range, which leaves room for resonance.
constexpr int64_t kTopGain = 3 << 15;

constexpr size_t kEventRoom = 8;

struct State {
  Mode mode = MODE_KEYBOARD;
  uint32_t sample_rate = 48000;

  // Cycles per sample are not a whole number. The remainder is carried.
  uint32_t clock = kPalClock;
  uint32_t whole_cycles = 1;
  uint32_t part_cycles = 0;
  uint32_t carried = 0;

  int32_t gain = 0;
  int32_t gain_target = 0;
  int32_t last_out = 0;
  int32_t bridge = 0;  // offset that fades out, with 8 fraction bits
  bool jump = false;   // the next sample starts a new sound

  uint8_t volume = kDefaultVolume;
  uint8_t chip_choice = CHIP_FROM_TUNE;
  uint8_t curve = 0;
  bool digi_boost = false;
  uint8_t mute = 0;

  Upload upload = UPLOAD_NONE;
  uint32_t file_size = 0;
  uint32_t file_received = 0;
  uint32_t file_crc = 0;
  uint32_t refused_crc = 0;  // what TUNE_END said about the refused file
  FileFault fault = FILE_OK;
  Tune uploaded = {};

  Tune tune = {};  // the one playing: the upload or the demo
  uint8_t song = 0;
  uint64_t tune_samples = 0;

  // RAW has changed registers, so the next note starts from a clean SID.
  bool raw_used = false;

  uint8_t events[kEventRoom] = {};
  uint8_t event_count = 0;
  uint32_t monitor_period = 0;  // in samples, 0 is off
  uint32_t monitor_wait = 0;
  uint8_t monitor_sid = 0;

  uint8_t cpu_load = 0;
  uint32_t underruns = 0;
  uint32_t dropped_frames = 0;
};

State g;
Identity identity = {};
SidChip chips[kSidCount];
Synth synth;
Player player;
uint8_t file[kMaxTuneSize];

// Read by other cores.
std::atomic<uint8_t> shown_state{STATE_IDLE};
std::atomic<uint8_t> shown_light[kSidCount * kVoicesPerSid];

void show_state() {
  uint8_t state = STATE_IDLE;
  if (g.mode == MODE_TUNE) {
    state = STATE_TUNE;
  } else if (g.mode == MODE_PAUSED) {
    state = STATE_PAUSED;
  } else if (synth.sounding()) {
    state = STATE_KEYBOARD;
  }
  shown_state.store(state, std::memory_order_relaxed);
}

void add_event(uint8_t code) {
  if (g.event_count < kEventRoom) g.events[g.event_count++] = code;
}

void set_clock(uint32_t clock) {
  g.clock = clock;
  g.whole_cycles = clock / g.sample_rate;
  g.part_cycles = clock % g.sample_rate;
}

void set_gain() {
  // Squared, so that the steps sound about equal.
  int64_t gain = kTopGain * g.volume * g.volume / (255 * 255);
  if (g.mode == MODE_KEYBOARD) {
    gain = gain * synth.volume() * synth.volume() / (127 * 127);
  }
  g.gain_target = static_cast<int32_t>(gain);
}

uint8_t wanted_model() {
  if (g.chip_choice != CHIP_FROM_TUNE) return g.chip_choice;
  if (g.mode == MODE_KEYBOARD) return CHIP_8580;
  // Tunes that do not say, or run on both, are mostly from the 6581's time.
  return g.tune.model == MODEL_8580 ? CHIP_8580 : CHIP_6581;
}

// Gives the SID to the keyboard or to a tune, silent and with nothing left over
// from the owner before.
void take_chips(Mode mode) {
  g.mode = mode;
  for (SidChip &chip : chips) {
    chip.set_mute(mode == MODE_KEYBOARD ? 0 : g.mute);
    // Tunes get the 6581 as it is, thumps included. The keyboard does not, since
    // there every other note can go into the filter or out of it.
    chip.set_voice_offset(mode != MODE_KEYBOARD);
    chip.set_model(wanted_model());
    chip.reset(15);
  }
  synth.forget_notes();
  g.raw_used = false;
  g.jump = true;
  set_gain();
}

void stop_tune() {
  if (g.mode == MODE_KEYBOARD) return;
  take_chips(MODE_KEYBOARD);
  set_clock(kPalClock);
  g.song = 0;
  g.tune_samples = 0;
}

void start_tune(const Tune &tune, uint8_t song) {
  g.tune = tune;
  g.song = static_cast<uint8_t>(song != 0 ? song : tune.start > 255 ? 1 : tune.start);
  g.tune_samples = 0;
  g.carried = 0;  // or the samples depend on when the tune starts
  take_chips(MODE_TUNE);
  player.start(g.tune, g.song, &chips[0]);
  set_clock(player.clock());
}

// ---------------------------------------------------------------------------
// Commands. Each handler gets a payload of a checked length.
// ---------------------------------------------------------------------------

Result tune_begin(const uint8_t *p) {
  const uint32_t size = get_u32(p);
  if (size == 0 || size > kMaxTuneSize) {
    // A refused file still has its answer to give, see tune_end().
    if (g.upload != UPLOAD_REFUSED) g.fault = FILE_BAD_SIZE;
    return RES_BAD_VALUE;
  }
  stop_tune();
  g.fault = FILE_OK;
  g.upload = UPLOAD_RUNNING;
  g.file_size = size;
  g.file_received = 0;
  g.file_crc = crc32(nullptr, 0);
  return RES_OK;
}

Result tune_data(const uint8_t *p, size_t len) {
  if (g.upload != UPLOAD_RUNNING) return RES_WRONG_STATE;
  const uint32_t offset = get_u32(p);
  const uint8_t *bytes = p + 4;
  const uint32_t count = static_cast<uint32_t>(len - 4);
  // A host that missed the ACK sends the same piece again.
  if (offset < g.file_received && count <= g.file_received - offset &&
      memcmp(file + offset, bytes, count) == 0) {
    return RES_OK;
  }
  if (offset != g.file_received || count > g.file_size - offset) {
    return RES_BAD_VALUE;
  }
  memcpy(file + offset, bytes, count);
  g.file_crc = crc32(bytes, count, g.file_crc);
  g.file_received += count;
  return RES_OK;
}

Result tune_end(const uint8_t *p) {
  const uint32_t crc = get_u32(p);
  // The same once more, from a host that missed the answer.
  if (g.upload == UPLOAD_DONE && crc == g.file_crc) return RES_OK;
  if (g.upload == UPLOAD_REFUSED && crc == g.refused_crc) return RES_FILE_REJECTED;
  if (g.upload != UPLOAD_RUNNING || g.file_received != g.file_size) {
    return RES_WRONG_STATE;
  }
  g.fault = crc != g.file_crc ? FILE_DAMAGED
                              : check_tune(file, g.file_size, g.uploaded);
  if (g.fault != FILE_OK) {
    g.upload = UPLOAD_REFUSED;
    g.refused_crc = crc;
    return RES_FILE_REJECTED;
  }
  g.upload = UPLOAD_DONE;
  return RES_OK;
}

Result play(uint8_t song) {
  if (g.upload != UPLOAD_DONE) return RES_WRONG_STATE;
  if (song > g.uploaded.songs) return RES_BAD_VALUE;
  start_tune(g.uploaded, song);
  return RES_OK;
}

Result play_demo() {
  Tune tune;
  if (!parse_tune(kDemoTune, kDemoTuneSize, tune)) return RES_FILE_REJECTED;
  start_tune(tune, 0);
  return RES_OK;
}

// Both accept being in the new state already, since a host repeats a command
// when it missed the ACK.
Result set_paused(bool paused) {
  if (g.mode == MODE_KEYBOARD) return RES_WRONG_STATE;
  const Mode mode = paused ? MODE_PAUSED : MODE_TUNE;
  if (g.mode != mode) g.jump = true;
  g.mode = mode;
  return RES_OK;
}

void midi(const uint8_t *p) {
  if (p[0] >= kSidCount) return;
  const bool note_on =
      p[1] >= 0x90 && p[1] < 0xA0 && p[2] <= 127 && p[3] >= 1 && p[3] <= 127;
  if (note_on && g.mode != MODE_KEYBOARD) {
    stop_tune();
    add_event(EVT_TUNE_STOPPED_BY_KEY);
  } else if (note_on && g.raw_used) {
    take_chips(MODE_KEYBOARD);
  }
  synth.midi(p[0], p[1], p[2], p[3]);
  set_gain();
}

void panic() {
  stop_tune();
  synth.reset_controllers();
  take_chips(MODE_KEYBOARD);
}

Result instrument_write(const uint8_t *p) {
  if (p[0] >= kInstrumentSlots) return RES_BAD_VALUE;
  Instrument instrument;
  memcpy(&instrument, p + 1, sizeof(instrument));
  if (!validate_instrument(instrument)) return RES_BAD_VALUE;
  synth.write_instrument(p[0], instrument);
  return RES_OK;
}

Result part_write(const uint8_t *p) {
  if (p[0] >= kPartCount) return RES_BAD_VALUE;
  Part part;
  memcpy(&part, p + 1, sizeof(part));
  if (!validate_part(part)) return RES_BAD_VALUE;
  synth.write_part(p[0], part);
  return RES_OK;
}

Result config(const uint8_t *p) {
  const uint16_t value = get_u16(p + 1);
  switch (p[0]) {
    case CFG_VOLUME:
      if (value > 255) return RES_BAD_VALUE;
      g.volume = static_cast<uint8_t>(value);
      set_gain();
      return RES_OK;
    case CFG_CHIP_MODEL:
      if (value > CHIP_8580) return RES_BAD_VALUE;
      g.chip_choice = static_cast<uint8_t>(value);
      for (SidChip &chip : chips) {
        if (chip.model() != wanted_model()) g.jump = true;
        chip.set_model(wanted_model());
      }
      return RES_OK;
    case CFG_6581_CURVE:
      if (value >= kFilterCurves) return RES_BAD_VALUE;
      g.curve = static_cast<uint8_t>(value);
      for (SidChip &chip : chips) chip.set_curve(g.curve);
      return RES_OK;
    case CFG_8580_DIGI_BOOST:
      if (value > 1) return RES_BAD_VALUE;
      g.digi_boost = value != 0;
      for (SidChip &chip : chips) chip.set_digi_boost(g.digi_boost);
      g.jump = true;
      return RES_OK;
    case CFG_MUTE_VOICES:
      if (value > 7) return RES_BAD_VALUE;
      g.mute = static_cast<uint8_t>(value);
      if (g.mode != MODE_KEYBOARD) {
        for (SidChip &chip : chips) chip.set_mute(g.mute);
      }
      return RES_OK;
    default:
      return RES_BAD_VALUE;
  }
}

Result raw(const uint8_t *p, size_t len) {
  if (g.mode != MODE_KEYBOARD) return RES_WRONG_STATE;
  if (p[0] >= kSidCount) return RES_BAD_VALUE;
  for (size_t i = 1; i < len; i += 2) {
    if (p[i] >= kSidRegisters) return RES_BAD_VALUE;
  }
  // Whoever writes registers wants the chip as it is, like a tune.
  if (!g.raw_used) {
    for (SidChip &chip : chips) chip.set_voice_offset(true);
  }
  for (size_t i = 1; i < len; i += 2) chips[p[0]].write(p[i], p[i + 1]);
  g.raw_used = true;
  return RES_OK;
}

Result set_monitor(uint8_t rate) {
  if (rate > kMaxMonitorRate) return RES_BAD_VALUE;
  g.monitor_period = rate == 0 ? 0 : g.sample_rate / rate;
  g.monitor_wait = g.monitor_period;
  return RES_OK;
}

size_t info_reply(uint8_t *out) {
  Info info = {};
  info.protocol = kProtocolVersion;
  info.fw_major = identity.fw_major;
  info.fw_minor = identity.fw_minor;
  info.fw_patch = identity.fw_patch;
  info.sid_count = kSidCount;
  info.instrument_slots = kInstrumentSlots;
  info.part_count = kPartCount;
  info.instrument_size = kInstrumentSize;
  info.part_size = kPartSize;
  info.max_tune_size = kMaxTuneSize;
  info.flash_size = identity.flash_size;
  return encode_info(info, out);
}

size_t status_reply(uint8_t *out) {
  Status status = {};
  show_state();
  status.state = state();
  if (g.mode != MODE_KEYBOARD) {
    status.subtune = g.song;
    status.subtune_count =
        static_cast<uint8_t>(g.tune.songs > 255 ? 255 : g.tune.songs);
  }
  status.chip_model = chips[0].model();
  status.play_time_ms =
      static_cast<uint32_t>(g.tune_samples * 1000 / g.sample_rate);
  status.cpu_load = g.cpu_load;
  status.underruns = g.underruns;
  status.dropped_frames = g.dropped_frames;
  return encode_status(status, out);
}

// The payload length a command needs, or a range for those that vary.
bool length_ok(uint8_t type, size_t len) {
  switch (type) {
    case CMD_HELLO:
    case CMD_STATUS:
    case CMD_PAUSE:
    case CMD_RESUME:
    case CMD_STOP:
    case CMD_PLAY_DEMO:
    case CMD_PANIC:
      return len == 0;
    case CMD_PLAY:
    case CMD_INSTR_READ:
    case CMD_MONITOR:
      return len == 1;
    case CMD_CONFIG:
      return len == 3;
    case CMD_TUNE_BEGIN:
    case CMD_TUNE_END:
    case CMD_MIDI:
      return len == 4;
    case CMD_TUNE_DATA:
      return len >= 5 && len <= 4 + kMaxTuneChunk;
    case CMD_INSTR_WRITE:
      return len == 1 + kInstrumentSize;
    case CMD_PART_WRITE:
      return len == 1 + kPartSize;
    case CMD_RAW:
      return len >= 3 && len <= 1 + 2 * kMaxRawPairs && len % 2 == 1;
    default:
      return false;
  }
}

Result run_command(uint8_t type, const uint8_t *p, size_t len) {
  switch (type) {
    case CMD_TUNE_BEGIN:
      return tune_begin(p);
    case CMD_TUNE_DATA:
      return tune_data(p, len);
    case CMD_TUNE_END:
      return tune_end(p);
    case CMD_PLAY:
      return play(p[0]);
    case CMD_PAUSE:
      return set_paused(true);
    case CMD_RESUME:
      return set_paused(false);
    case CMD_STOP:
      stop_tune();
      // Nothing else would end a sound that RAW has started.
      if (g.raw_used) take_chips(MODE_KEYBOARD);
      return RES_OK;
    case CMD_PLAY_DEMO:
      return play_demo();
    case CMD_INSTR_WRITE:
      return instrument_write(p);
    case CMD_PART_WRITE:
      return part_write(p);
    case CMD_CONFIG:
      return config(p);
    case CMD_RAW:
      return raw(p, len);
    case CMD_MONITOR:
      return set_monitor(p[0]);
    default:
      return RES_UNKNOWN_COMMAND;
  }
}

bool known(uint8_t type) {
  switch (type) {
    case CMD_HELLO:
    case CMD_STATUS:
    case CMD_TUNE_BEGIN:
    case CMD_TUNE_DATA:
    case CMD_TUNE_END:
    case CMD_PLAY:
    case CMD_PAUSE:
    case CMD_RESUME:
    case CMD_STOP:
    case CMD_PLAY_DEMO:
    case CMD_MIDI:
    case CMD_PANIC:
    case CMD_INSTR_WRITE:
    case CMD_INSTR_READ:
    case CMD_PART_WRITE:
    case CMD_CONFIG:
    case CMD_RAW:
    case CMD_MONITOR:
      return true;
    default:
      return false;
  }
}

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------

// One sample from the SID, before the volume.
int32_t next_sample() {
  int cycles = static_cast<int>(g.whole_cycles);
  g.carried += g.part_cycles;
  if (g.carried >= g.sample_rate) {
    g.carried -= g.sample_rate;
    cycles++;
  }
  if (g.mode == MODE_PAUSED) return 0;
  if (g.mode == MODE_TUNE) {
    if (player.run(cycles)) {
      g.tune_samples++;
      return chips[0].output();
    }
    stop_tune();
    add_event(EVT_TUNE_ERROR);
    return 0;
  }
  synth.sample();
  int32_t sum = 0;
  for (SidChip &chip : chips) {
    chip.clock(cycles);
    sum += chip.output();
  }
  return sum;
}

int16_t finish_sample(int32_t value) {
  // The volume glides, or every step would click.
  const int32_t off = g.gain_target - g.gain;
  g.gain += off > 63 || off < -63 ? off / 64 : off;
  int32_t out = static_cast<int32_t>(static_cast<int64_t>(value) * g.gain >> 16);

  // When one sound replaces another, the step between the two is taken out and
  // fades over a few milliseconds.
  if (g.jump) {
    g.jump = false;
    g.bridge = (g.last_out - out) * 256;
  }
  g.bridge -= g.bridge / 128;
  if (g.bridge > -256 && g.bridge < 256) g.bridge = 0;
  out += g.bridge / 256;

  if (out > 32767) out = 32767;
  if (out < -32768) out = -32768;
  g.last_out = out;
  return static_cast<int16_t>(out);
}

}  // namespace

void init(uint32_t sample_rate) {
  g = State{};
  g.sample_rate = sample_rate < 32000   ? 32000
                  : sample_rate > 96000 ? 96000
                                        : sample_rate;
  for (SidChip &chip : chips) chip.init();
  synth.init(g.sample_rate, kPalClock, chips);
  take_chips(MODE_KEYBOARD);
  set_clock(kPalClock);
  g.gain = g.gain_target;
  g.jump = false;
  for (std::atomic<uint8_t> &light : shown_light) {
    light.store(0, std::memory_order_relaxed);
  }
  show_state();
  add_event(EVT_MODULE_STARTED);
}

void set_identity(const Identity &new_identity) { identity = new_identity; }

void set_health(uint8_t cpu_load_percent, uint32_t underruns,
                uint32_t dropped_frames) {
  g.cpu_load = cpu_load_percent;
  g.underruns = underruns;
  g.dropped_frames = dropped_frames;
}

bool tune_init_done() { return g.mode == MODE_KEYBOARD || player.init_done(); }

FileFault file_fault() { return g.fault; }

void render(int16_t *mono, size_t frames) {
  for (size_t i = 0; i < frames; i++) mono[i] = finish_sample(next_sample());

  if (g.monitor_period != 0) {
    g.monitor_wait -= g.monitor_wait < frames ? g.monitor_wait
                                              : static_cast<uint32_t>(frames);
  }
  for (uint8_t v = 0; v < kSidCount * kVoicesPerSid; v++) {
    const SidChip &chip = chips[v / kVoicesPerSid];
    const int voice = v % kVoicesPerSid;
    const bool heard = g.mode != MODE_PAUSED && chip.waveform_on(voice);
    shown_light[v].store(heard ? chip.envelope(voice) : uint8_t{0},
                         std::memory_order_relaxed);
  }
  show_state();
}

void command(uint8_t type, const uint8_t *payload, size_t len,
             uint8_t *reply_type, uint8_t *reply_payload, size_t *reply_len) {
  *reply_type = 0;
  *reply_len = 0;
  if (payload == nullptr) len = 0;
  const bool good = known(type) && length_ok(type, len);

  if (!command_has_reply(type)) {
    if (good && type == CMD_MIDI) midi(payload);
    if (good && type == CMD_PANIC) panic();
    show_state();
    return;
  }

  Result result = known(type) ? RES_BAD_LENGTH : RES_UNKNOWN_COMMAND;
  if (good) {
    switch (type) {
      case CMD_HELLO:
        *reply_type = MSG_INFO;
        *reply_len = info_reply(reply_payload);
        return;
      case CMD_STATUS:
        *reply_type = MSG_STATUS;
        *reply_len = status_reply(reply_payload);
        return;
      case CMD_INSTR_READ:
        result = RES_BAD_VALUE;
        if (payload[0] < kInstrumentSlots) {
          *reply_type = MSG_INSTR;
          reply_payload[0] = payload[0];
          memcpy(reply_payload + 1, &synth.instrument(payload[0]), kInstrumentSize);
          *reply_len = 1 + kInstrumentSize;
          return;
        }
        break;
      default:
        result = run_command(type, payload, len);
        break;
    }
  }
  show_state();
  *reply_type = MSG_ACK;
  reply_payload[0] = result;
  *reply_len = 1;
}

bool poll_event(uint8_t *code) {
  if (g.event_count == 0) return false;
  *code = g.events[0];
  g.event_count--;
  memmove(g.events, g.events + 1, g.event_count);
  return true;
}

bool poll_monitor(uint8_t *payload) {
  if (g.monitor_period == 0 || g.monitor_wait != 0) return false;
  g.monitor_wait = g.monitor_period;
  Monitor monitor = {};
  monitor.sid = g.monitor_sid;
  const SidChip &chip = chips[g.monitor_sid];
  memcpy(monitor.regs, chip.regs(), sizeof(monitor.regs));
  for (int v = 0; v < kVoicesPerSid; v++) monitor.env[v] = chip.envelope(v);
  encode_monitor(monitor, payload);
  g.monitor_sid = static_cast<uint8_t>((g.monitor_sid + 1) % kSidCount);
  return true;
}

bool busy() {
  const uint8_t now = state();
  return now == STATE_TUNE || now == STATE_PAUSED;
}

uint8_t state() { return shown_state.load(std::memory_order_relaxed); }

uint8_t light(uint8_t voice) {
  if (voice >= kSidCount * kVoicesPerSid) return 0;
  return shown_light[voice].load(std::memory_order_relaxed);
}

}  // namespace engine
}  // namespace qsid
