#!/usr/bin/env python3
"""
File: mutate.py
Description: Proves the tests can fail. Plants one bug at a time in a copy of
  the source, builds it, and checks that the named test goes red. Nothing in
  the source tree is changed. Work files go to build/mutants.
Status: complete, add a line to BUGS with every new test
Required libraries: none (Python 3.7 or newer, and a C++17 g++)
Usage: python3 tests/mutate.py [--cxx g++] [name filter]

Copyright (C) 2026 Robert Mech
SPDX-License-Identifier: GPL-3.0-or-later
"""
import argparse
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
WORK = ROOT / "build" / "mutants"
INCLUDES = ["common", "engine", "third_party/resid16"]
FLAGS = ["-std=c++17", "-O1", "-w"]
SECONDS = 120
TOO_LONG = "too long"
# (test that must fail, file, original text, text with the bug)
BUGS = [
    ("crc_known", "common/qsid_crc.cpp", "0x1021, 0x2042", "0x1021, 0x2043"),
    ("crc_known", "common/qsid_crc.cpp", "uint32_t c = ~crc;", "uint32_t c = crc;"),
    ("frame_known", "common/qsid_crc.h", "kCrc16Init = 0xFFFF", "kCrc16Init = 0x0000"),
    ("cobs_known", "common/qsid_frame.cpp", "(code == 0xFF && i + 1 < len)", "code == 0xFF"),
    ("cobs_rejects", "common/qsid_frame.cpp", "if (run > len - r) return 0;", ""),
    ("cobs_rejects", "common/qsid_frame.cpp", "if (b == 0) return 0;", ""),
    ("round_trip", "common/qsid_frame.cpp", "if (code != 0xFF && r < len)", "if (code != 0xFF)"),
    ("encoder_refuses", "common/qsid_frame.cpp", "len > kMaxPayload ||", ""),
    ("encoder_refuses", "common/qsid_frame.cpp", "out_size < len + 6", "out_size < len + 5"),
    ("resyncs", "common/qsid_frame.cpp", "  overflow_ = false;\n  // Extra", "  // Extra"),
    ("resyncs", "common/qsid_frame.cpp", "if (encoded == 0) return false;", ""),
    ("single_bit", "common/qsid_frame.cpp",
     "crc16(buf_, n - 2) == get_u16(buf_ + n - 2)", "true"),
    ("decoder_fuzz", "common/qsid_frame.cpp", "if (fill_ < sizeof(buf_))", "if (true)"),
    ("payload_layouts", "common/qsid_protocol.cpp", "out.last_start = p[16];", "out.last_start = p[15];"),
    ("payload_layouts", "common/qsid_protocol.cpp", "if (len < kBoardSize) return false;", "if (len != kBoardSize) return false;"),
    ("payload_layouts", "common/qsid_protocol.cpp", "if (len < kBoardSize) return false;", ""),
    ("payload_layouts", "common/qsid_protocol.cpp", "put_u32(out + 13, in.flash_size)",
     "put_u32(out + 12, in.flash_size)"),
    ("tables_are_sane", "common/qsid_instrument.cpp", "OSC_AT(n, sync)", "OSC_AT(n, ring)"),
    ("right_member", "common/qsid_instrument.cpp", "((n) - 1) * sizeof(Oscillator)",
     "(3 - (n)) * sizeof(Oscillator)"),
    ("range_checked", "common/qsid_instrument.cpp", "v < f.min || v > f.max", "v > f.max"),
    ("random_blobs", "common/qsid_instrument.cpp",
     "if (value > field.max) value = field.max;", ""),
    ("names_are", "common/qsid_instrument.cpp", "if (n == kNameSize) return false;", ""),
    ("presets", "common/qsid_presets.cpp", '"Bright Piano"', '"Piano"'),
    ("presets", "common/qsid_presets.cpp", "{FILTER_BAND, 1400", "{FILTER_NONE, 1400"),
    ("key_range", "common/qsid_instrument.cpp", "part.key_low <= part.key_high", "true"),

    # The filter: the old step order with the new limit, the old limit, and steps
    # that are too long.
    ("stable_at_the_highest", "third_party/resid16/filter.h",
     "        Vbp -= (w0_delta_t*Vhp >> 14);\n        Vlp -= (w0_delta_t*Vbp >> 14);",
     "        sound_sample old = Vbp; Vbp -= (w0_delta_t*Vhp >> 14);\n"
     "        Vlp -= (w0_delta_t*old >> 14);"),
    ("moves_the_sound", "third_party/resid16/filter.cc",
     "2*pi*16000*1.048576); // QuantumSID: was 4000", "2*pi*4000*1.048576);"),
    ("fast_path_matches", "third_party/resid16/filter.h",
     "cycle_count delta_t_flt = 8;", "cycle_count delta_t_flt = 11;"),
    ("fast_path_matches", "third_party/resid16/filter.h",
     "(delta_t ? Vi_between : Vi)", "Vi"),
    ("fast_path_matches", "third_party/resid16/filter.h",
     "Vi_half + ((Vi_half - Vi_2) >> 3)", "Vi_half"),
    ("notes_do_not_thump", "engine/engine.cpp",
     "chip.set_voice_offset(mode != MODE_KEYBOARD);", "chip.set_voice_offset(true);"),
    ("notes_do_not_thump", "engine/engine.cpp",
     "for (SidChip &chip : chips) chip.set_voice_offset(true);", ""),
    ("notes_do_not_thump", "engine/engine.cpp",
     "chip.set_voice_offset(mode != MODE_KEYBOARD);", "chip.set_voice_offset(false);"),
    ("notes_do_not_thump", "engine/sid_chip.cpp", "sid_.setVoiceOffset(on, true);",
     "sid_.setVoiceOffset(on, false);"),
    ("notes_do_not_thump", "engine/sid_chip.cpp",
     "if (!voice_offset_) sid_.setVoiceOffset(false, false);", ""),
    ("prepared_attack", "third_party/resid16/sid.cc", "  e.rate_counter = 0;\n", ""),
    ("prepared_attack", "third_party/resid16/sid.cc", "    e.envelope_counter = 0xfe;", ""),
    ("reset_is_silent", "third_party/resid16/sid.cc",
     "extfilt.Vlp = extfilt.Vhp = filter.output();", ""),
    ("mute_keeps", "engine/sid_chip.cpp", "value = control_to_chip(reg / 7);", "{}"),

    ("decimal", "engine/cpu6502.h", "if (low > 9) low += 6;", "if (low > 10) low += 6;"),
    ("undocumented_pairs", "engine/cpu6502.h",
     "case 0xD7: compare(a, modify<&Cpu6502::dec>(zpx()))",
     "case 0xD7: compare(a, modify<&Cpu6502::dec>(zpy()))"),
    ("undocumented_stores", "engine/cpu6502.h", "reg & ((base >> 8) + 1)", "reg"),
    ("undocumented_stores", "engine/cpu6502.h",
     "(v << 8 | (address & 0xFF))", "(address)"),
    ("undocumented_loads", "engine/cpu6502.h", "a = x = s = nz(rd(aby_r()) & s)",
     "a = x = nz(rd(aby_r()) & s)"),
    ("undocumented_loads", "engine/cpu6502.h", "nz((a | 0xEE) & x & fetch())",
     "nz(a & x & fetch())"),
    ("undocumented_loads", "engine/cpu6502.h", "a = x = nz((a | 0xEE) & fetch())",
     "a = x = nz(a & fetch())"),
    ("decimal_arr", "engine/cpu6502.h", "if ((t & 0x0F) + (t & 0x01) > 5)", "if (false)"),
    ("decimal_arr", "engine/cpu6502.h", "(t & 0xF0) + (t & 0x10) > 0x50",
     "(t & 0xF0) > 0x50"),
    ("length_and_cycles", "engine/cpu6502.h",
     "if (((address ^ base) & 0xFF00) != 0) cycles++;", ""),
    ("indirect_jump", "engine/cpu6502.h",
     "((at & 0xFF00) | ((at + 1) & 0xFF))", "(at + 1)"),

    ("rejects_bad", "engine/psid.cpp", "offset < header || ", ""),
    ("header_fuzz", "engine/psid.cpp",
     "if (size - offset > 0x10000u - tune.load) return FILE_TOO_LONG;", ""),
    ("rsid_rules", "engine/psid.cpp", "if (tune.load < 0x07E8 || ", "if ("),
    ("call_rates", "engine/c64.cpp", "setup.ntsc ? 263u : 312u", "setup.ntsc ? 262u : 310u"),
    ("chip_detection", "engine/c64.cpp", "sid_sync(cycles - 1);", "sid_sync(cycles);"),
    ("chip_detection", "engine/c64.cpp", "LateWrite{take_credit() ? cycles : target_, reg, value}",
     "LateWrite{target_, reg, value}"),
    ("second_sid", "engine/c64.cpp", "if (!other_sid(address)) write_sid", "write_sid"),
    ("nmi_samples", "engine/c64.cpp", "if (nmi && !nmi_level_) nmi_pending_ = true;", ""),
    ("chained_timers", "engine/c64.cpp", "timer.chained = on && chained;",
     "timer.chained = false;"),
    ("read_at_zero", "engine/c64.cpp", "b.chained && a_times <= b.counter",
     "b.chained && a_times < b.counter"),
    ("follows_a_new_latch", "engine/c64.cpp",
     "write_cia(cia, address & 15, value);\n    schedule();",
     "write_cia(cia, address & 15, value);"),
    ("timer_is_on_time", "engine/c64.cpp", "int64_t{static_cast<int32_t>(ta.next - cycles)}",
     "int64_t{ta.next - cycles}"),
    ("one_shot_timer", "engine/c64.cpp",
     "timer.counting = false;\n    timer.counter = timer.latch;\n    return 1;",
     "timer.next += 65536;\n    return 1;"),
    ("call_rates", "engine/c64.cpp", "kNtscTimer = 0x4295", "kNtscTimer = 0x4025"),
    ("raster_line", "engine/player.cpp", "setup.raster_line = tune_.rsid ? 311 : 0;", ""),
    # What a sample may cost: a credit for reads, for writes and for late writes,
    # one start of a routine per sample, and events only for timers that count.
    ("cost_has_a_limit", "engine/c64.cpp", "if (!take_credit()) return sid_->read(reg);",
     "take_credit();"),
    ("cost_has_a_limit", "engine/c64.cpp", "if (take_credit()) sid_sync(cycles);",
     "take_credit();\n  sid_sync(cycles);"),
    ("cost_has_a_limit", "engine/c64.cpp", "take_credit() ? cycles : target_",
     "take_credit() ? cycles : cycles"),
    ("cost_has_a_limit", "engine/c64.h", "kSidBurst = 32", "kSidBurst = 64"),
    ("cost_has_a_limit", "engine/c64.h", "may_start = idle();", ""),
    ("cost_has_a_limit", "engine/c64.cpp",
     "heard && (cia.flags & cia.mask) == 0 ? cia.mask & 3u : 0u", "3u"),
    ("rates_stay_exact", "engine/c64.h", "kSidBurst = 32", "kSidBurst = 16"),
    ("rates_stay_exact", "engine/c64.h", "kExactPer64Samples = 32", "kExactPer64Samples = 16"),
    ("pulse_width_samples", "engine/c64.h", "kCreditCost = 64", "kCreditCost = 72"),
    ("pulse_width_samples", "engine/c64.cpp", "if (take_credit()) sid_sync(cycles);",
     "take_credit();\n  sid_sync(cycles);"),
    ("broken_tunes", "engine/player.cpp",
     "if (quiet_cycles_ > kStuckCycles) return false;", ""),
    ("takes_no_flash", "engine/player.h", "unsigned song_ = 0;", "unsigned song_ = 1;"),
    ("environment", "engine/player.cpp", "static_cast<uint8_t>(song_ - 1)",
     "static_cast<uint8_t>(song_)"),

    ("notes_are_in_tune", "engine/synth.cpp", "while (value > 65535.0f) value *= 0.5f;",
     "if (value > 65535.0f) value = 65535.0f;"),
    ("stack_uses", "engine/synth.cpp", "return wanted < allowed ? wanted : allowed;",
     "return wanted;"),
    ("ring_and_sync", "engine/synth.cpp",
     "voice.osc != 0 || voice.stack == kVoicesPerSid", "true"),
    ("silent_oscillator", "engine/synth.cpp", "if (voice.gate && !silent) control",
     "if (voice.gate) control"),
    ("steals_the_right", "engine/synth.cpp", "voice.stamp < voices_[best].stamp",
     "voice.stamp > voices_[best].stamp"),
    ("steals_the_right", "engine/synth.cpp", "} else if (!voice.gate) {\n      rank = 2;",
     "} else if (!voice.gate) {\n      rank = 0;"),
    ("returns_to_the_key", "engine/synth.cpp",
     "} else if (next != nullptr && voice.one_note) {", "} else if (false) {"),
    ("rule_of_their_sound", "engine/synth.cpp",
     "voice.one_note) {\n      move_voice(v, index, *next);\n    } else {\n      release_voice(v);\n"
     "    }\n  }\n}\n\nvoid Synth::set_pedal",
     "plays_one_note(parts_[index])) {\n      move_voice(v, index, *next);\n    } else {\n"
     "      release_voice(v);\n    }\n  }\n}\n\nvoid Synth::set_pedal"),
    ("rule_of_their_sound", "engine/synth.cpp", "    if (!heard) return &key;", "    return &key;"),
    ("raised_sustain", "engine/synth.cpp", "    voice.restart = true;\n  }", "  }"),

    ("steals_the_right", "engine/synth.cpp", "} else if (voice.sustained) {\n      rank = 1;",
     "} else if (voice.sustained) {\n      rank = 0;"),
    ("steals_the_right", "engine/synth.cpp", "} else if (voice.sustained) {\n      rank = 1;",
     "} else if (voice.sustained) {\n      rank = 2;"),
    ("synth_all_off", "engine/synth.cpp", "if (cut) voices_[v].cut = true;",
     "voices_[v].cut = cut;"),
    ("synth_all_off", "engine/synth.cpp", "part.enabled == 0 && !all_off", "part.enabled == 0"),
    ("envelope_times", "engine/synth.cpp", "chip.prepare_release(index);", ""),
    ("envelope_starts", "engine/synth.cpp", "chip.prepare_attack(index);", ""),
    ("sustain_levels", "engine/synth.cpp", "osc.sustain << 4 |", "osc.sustain << 3 |"),
    ("short_tap", "third_party/resid16/sid.cc", "e.hold_zero = 1;", ""),
    ("synth_glides", "engine/synth.cpp", "slide && voice.active && voice.gate &&", "slide &&"),
    ("synth_glides", "engine/synth.cpp", "instrument.glide != 0 && state.has_last",
     "false"),
    ("stolen_voice", "engine/synth.cpp",
     "osc < count; osc++) {\n      // Another part", "osc < 1; osc++) {\n      // Another part"),
    ("pedal_holds", "engine/synth.cpp", "voice.sustained = true;", "release_voice(v);"),
    ("synth_bends", "engine/synth.cpp", "(kBendRange / 8192.0f)", "(kBendRange / 4096.0f)"),
    ("arpeggio", "engine/synth.cpp", "voice.arp_step % notes", "voice.arp_step % 3"),
    ("attack_table", "engine/synth.cpp", "if (voice.osc == 0 && voice.step <",
     "if (voice.step <"),
    ("pulse_width", "engine/synth.cpp", "clamped(width, 64.0f, 4031.0f)",
     "clamped(width, 0.0f, 4095.0f)"),
    ("synth_vibrato", "engine/synth.cpp", "if (due) depth +=", "depth +="),
    ("synth_filter_envelope", "engine/synth.cpp",
     "    filter.cutoff_step =\n        (cutoff - filter.cutoff) / static_cast<float>(step_samples_);",
     "    filter.cutoff = cutoff;\n    put_cutoff(sid, cutoff);"),
    ("synth_filter_controls", "engine/synth.cpp", "filter.pitch - 60.0f", "filter.pitch - 48.0f"),
    ("velocity_loudness", "engine/synth.cpp", "soft * (1.0f + soft) * 0.5f", "soft"),
    ("velocity_loudness", "engine/synth.cpp",
     "chip.set_voice_gain(index, SidChip::kFullGain);", ""),
    ("small_steps", "engine/synth.cpp",
     "if (chip.envelope(index) == 0) chip.set_voice_gain", "chip.set_voice_gain"),
    ("small_steps", "engine/synth.cpp", "if (gains_move_) move_gains();", ""),
    ("moves_with_the_attack", "engine/synth.cpp",
     "return step < 1 ? 1 : step > kGainStep ? kGainStep : step;", "return kGainStep;"),
    ("moves_with_the_attack", "engine/synth.cpp",
     "return step < 1 ? 1 : step > kGainStep ? kGainStep : step;", "return 1;"),
    ("soft_after_loud", "engine/synth.cpp",
     "  if (quieter && model != CHIP_6581) return kGainStep;\n", ""),
    ("soft_after_loud", "engine/synth.cpp", "quieter && model != CHIP_6581", "quieter"),
    ("velocity_brightness", "engine/synth.cpp", "  filter.velocity = velocity;\n", ""),
    ("velocity_brightness", "engine/synth.cpp", "kSoftestCutoff = 3.0f", "kSoftestCutoff = 2.0f"),
    ("belongs_to_the_key", "engine/synth.cpp",
     "voice.velocity = key.velocity;\n  voice.sustained", "voice.sustained"),
    ("belongs_to_the_key", "engine/synth.cpp", "    filter.velocity = key.velocity;\n", ""),
    ("velocity_is_heard", "third_party/resid16/voice.h",
     "envelope.output() * gain >> VOICE_GAIN_BITS", "envelope.output()"),
    ("velocity_is_heard", "engine/synth.cpp", "if (left > step) left = step;", ""),
    ("small_steps", "engine/synth.cpp", "if (left < -step) left = -step;", ""),
    ("small_steps", "engine/synth.cpp", "kGainStep = 10", "kGainStep = 2048"),

    ("velocity_loudness", "engine/synth.cpp",
     "0.01f * static_cast<float>(percent) *\n                         soft",
     "1.0f *\n                         soft"),
    ("leaves_tunes_alone", "engine/sid_chip.cpp",
     "for (int v = 0; v < kVoicesPerSid; v++) set_voice_gain(v, kFullGain);", ""),
    ("leaves_tunes_alone", "engine/engine.cpp", "g.carried = 0;", ""),
    ("leaves_tunes_alone", "engine/synth.cpp",
     "chip.set_voice_gain(index, SidChip::kFullGain);", ""),
    ("shares_the_filter", "engine/synth.cpp", "  update_filter(part.sid, 0.0f);\n", ""),
    ("parts_share", "engine/synth.cpp", "part.channel != 0 && part.channel != channel",
     "part.channel != channel"),
    ("edits_while", "engine/synth.cpp",
     "if (memcmp(&parts_[index], &part, sizeof(part)) == 0) return;", ""),
    ("synth_all_off", "engine/synth.cpp", "(voice.cut ? 0 : osc.release)", "osc.release"),
    ("odd_midi", "engine/synth.cpp", " || data1 > 127 || data2 > 127", ""),
    ("note_hanging", "engine/synth.cpp", "part_states_[index].held_count = 0;", ""),

    ("pitch_of_the_audio", "engine/engine.cpp", "g.carried += g.part_cycles;", ""),
    ("envelope_is_heard", "engine/engine.cpp", "} else if (synth.sounding()) {", "} else {"),
    ("changes_the_spectrum", "engine/synth.cpp",
     "filter.level += (sustain - filter.level) * x / (1.0f + x);", ""),
    ("changes_the_spectrum", "engine/synth.cpp", "static_cast<float>(state.cutoff)", "0.0f"),
    ("presets_are_heard", "engine/engine.cpp", "kTopGain = 3 << 15", "kTopGain = 3 << 17"),
    ("engine_volume", "engine/engine.cpp", "g.volume * g.volume / (255 * 255)",
     "g.volume / 255"),
    ("engine_volume", "engine/engine.cpp", "if (g.mode == MODE_KEYBOARD) {\n    gain",
     "if (true) {\n    gain"),
    ("blocks_and_restarts", "third_party/resid16/sid.cc",
     "voice[i].wave.accumulator = 0x555555;", ""),
    ("blocks_and_restarts", "engine/synth.cpp", "    voices_[v] = VoiceState{};\n", ""),
    ("key_stops", "engine/engine.cpp", "add_event(EVT_TUNE_STOPPED_BY_KEY);", ""),
    ("key_stops", "engine/engine.cpp", "p[3] >= 1 && ", ""),
    ("key_stops", "engine/engine.cpp", "note_on && g.mode != MODE_KEYBOARD",
     "note_on && g.mode == MODE_TUNE"),
    ("pause_resume", "engine/engine.cpp", "if (g.mode != mode) g.jump = true;", ""),
    ("pause_resume", "engine/engine.cpp", "  g.raw_used = false;\n  g.jump = true;",
     "  g.raw_used = false;"),
    ("engine_upload", "engine/engine.cpp", " || count > g.file_size - offset", ""),
    ("engine_upload", "engine/engine.cpp", "memcmp(file + offset, bytes, count) == 0", "true"),
    ("engine_upload", "engine/engine.cpp",
     "stop_tune();\n  g.fault = FILE_OK;", "g.fault = FILE_OK;"),
    ("why_a_file", "engine/engine.cpp", "crc != g.file_crc ? FILE_DAMAGED\n",
     "crc != g.file_crc ? FILE_NOT_SID\n"),
    ("why_a_file", "engine/engine.cpp", "  g.fault = FILE_OK;\n  g.upload", "  g.upload"),
    ("why_a_file", "engine/engine.cpp", "if (g.upload != UPLOAD_REFUSED) g.fault", "g.fault"),
    ("why_a_file", "engine/psid.cpp", "return FILE_TOO_LONG;", "return FILE_BAD_HEADER;"),
    ("init_is_done", "engine/engine.cpp", "g.mode == MODE_KEYBOARD || player.init_done()",
     "player.init_done()"),
    ("init_is_done", "engine/player.h", "return phase_ == PLAYING;", "return phase_ != LOADING;"),
    ("init_is_done", "engine/player.h", "return phase_ == PLAYING;", "return phase_ != INIT;"),
    ("crashed_tune", "engine/engine.cpp", "add_event(EVT_TUNE_ERROR);", ""),
    ("picks_the_chip", "engine/engine.cpp",
     "g.tune.model == MODEL_8580 ? CHIP_8580 : CHIP_6581",
     "g.tune.model == MODEL_6581 ? CHIP_6581 : CHIP_8580"),
    ("status_of_a_tune", "engine/engine.cpp", "tune.start > 255 ? 1 : tune.start", "1"),
    ("mutes_tune", "engine/engine.cpp", "mode == MODE_KEYBOARD ? 0 : g.mute", "g.mute"),
    ("every_length", "engine/engine.cpp", "return len >= 5 && len", "return len"),
    ("every_length", "engine/engine.cpp", " && len % 2 == 1;", ";"),
    ("info_and_status", "engine/engine.cpp", "info.flash_size = identity.flash_size;", ""),
    ("instruments_and_parts", "engine/engine.cpp",
     "if (!validate_instrument(instrument)) return RES_BAD_VALUE;", ""),
    ("config_ranges", "engine/engine.cpp", "value >= kFilterCurves", "value > kFilterCurves"),
    ("curve_is_used", "engine/engine.cpp", "chip.set_curve(g.curve)", "chip.set_curve(0)"),
    ("raw_registers", "engine/engine.cpp", "if (g.raw_used) take_chips(MODE_KEYBOARD);", ""),
    ("raw_registers", "engine/engine.cpp", "if (g.raw_used) take_chips(MODE_KEYBOARD);",
     "take_chips(MODE_KEYBOARD);"),
    ("engine_upload", "engine/engine.cpp",
     "if (g.upload == UPLOAD_REFUSED && crc == g.refused_crc) return RES_FILE_REJECTED;", ""),
    ("clock_of_a_tune", "engine/engine.cpp", "set_clock(player.clock());", ""),
    ("clock_of_a_tune", "engine/engine.cpp",
     "take_chips(MODE_KEYBOARD);\n  set_clock(kPalClock);\n  g.song",
     "take_chips(MODE_KEYBOARD);\n  g.song"),
    ("raw_registers", "engine/engine.cpp", "note_on && g.raw_used", "false"),
    ("raw_registers", "engine/engine.cpp",
     "if (p[i] >= kSidRegisters) return RES_BAD_VALUE;", ""),
    ("engine_panic", "engine/engine.cpp", "synth.reset_controllers();", ""),
    ("monitor_and_lights", "engine/engine.cpp", "g.sample_rate / rate", "g.sample_rate / 40"),
    ("event_queue", "engine/engine.cpp", "if (g.event_count < kEventRoom) ", ""),
    ("random_commands", "engine/engine.cpp", "synth.reset_controllers();", ""),
    ("odd_sample_rates", "engine/engine.cpp", "sample_rate < 32000 ", "sample_rate == 1 "),
    ("demo_tune", "engine/c64.cpp", "if (!other_sid(address)) write_sid",
     "if ((address & 31) != 22) write_sid"),

    # The length of a tune.
    ("length_of_a_loop", "engine/tune_length.cpp",
     "kStateRepeatMs = 5000",
     "kStateRepeatMs = 50000"),
    ("length_of_a_loop", "engine/tune_length.cpp",
     "log_[count_ - 1].time - log_[count_ - 1 - part].time",
     "log_[from_ + part].time - log_[from_].time"),
    ("length_with_an_intro", "engine/tune_length.cpp",
     "log_[from_ + part].time,",
     "log_[part].time,"),
    ("length_with_a_counter", "engine/tune_length.cpp",
     "found(cursor_, period_);",
     "next_period();"),
    ("length_not_fooled_by_a_verse", "engine/tune_length.cpp",
     "kRepeatMs = 90000",
     "kRepeatMs = 10000"),
    ("length_hears_the_shorter_loop", "engine/tune_length.cpp",
     "parts_ = kMostParts;",
     "parts_ = 1;"),
    ("length_of_a_sweep", "engine/tune_length.cpp",
     "if (period_ < ticks(kLeastAlikeMs)) break;",
     ""),
    ("length_of_a_fading_note", "engine/tune_length.cpp",
     "brief ? log_[at].exact",
     "false ? log_[at].exact"),
    ("length_of_notes_alone", "engine/tune_length.cpp",
     "other_ > pairs / 4 &&", ""),
    ("length_of_notes_alone", "engine/tune_length.cpp",
     "result_.rough = true;", "finish(TUNE_NOT_FOUND, 0, 0);"),
    ("length_until_silence", "engine/tune_length.cpp",
     "sid_.envelope(v) <= kQuietLevel",
     "false"),
    ("length_until_silence", "engine/tune_length.cpp",
     "samples || (r[24] & 15) != 0",
     "true"),
    ("length_not_fooled_by_a_verse", "engine/tune_length.cpp",
     "cursor_ + part) && ++wrong_ > pairs / 100 * 3",
     "cursor_ + part) && ++wrong_ > pairs"),
    ("length_not_found", "engine/tune_length.cpp",
     "cursor_ + period_) && ++wrong_ > pairs / 100 * 3",
     "cursor_ + period_) && ++wrong_ > pairs"),
    ("length_not_found", "engine/tune_length.cpp",
     "now_ >= limit_ || ",
     "now_ / 2 >= limit_ || "),
    ("length_of_a_crash", "engine/tune_length.cpp",
     "if (!alive) {",
     "if (false) {"),
    ("length_with_own_interrupts", "engine/tune_length.cpp",
     "    if (now_ - moment_start_ < frame_) return false;",
     "    if (tune_.play == 0) return false;"),
    ("length_of_a_fast_play_routine", "engine/tune_length.cpp",
     "if (calls_each_ == 1 && last_calls_ - calls_before_ >= 32",
     "if (calls_each_ == 0"),
    ("length_of_samples", "engine/tune_length.cpp",
     "by_chunks_ = only_samples();",
     ""),
    ("length_of_samples", "engine/silent_sid.cpp",
     ">> 24 == 0;",
     ">> 24 == 256;"),
    ("length_slices_do_not_matter", "engine/tune_length.cpp",
     "    done += work;",
     "    done += work;\n    if (cycles < 99) now_++;"),
    ("length_refuses", "engine/tune_length.cpp",
     "area_bytes < area_size(seconds)",
     "false"),
    ("length_refuses", "engine/tune_length.cpp",
     "if (song < 1 || song > tune_.songs) return true;",
     ""),
    ("length_stays_in_its_area", "engine/tune_length.cpp",
     "now_ >= limit_ || count_ >= capacity_",
     "now_ >= 2 * limit_"),
    ("length_log_cannot_overflow", "engine/tune_length.cpp",
     "  if (count_ >= capacity_) return;\n",
     ""),
    ("length_looks_at_all_of_the_state", "engine/tune_length.cpp",
     "if (memcmp(&chips, &snapshot_chips_, sizeof(chips)) != 0) return 0;",
     ""),
    ("length_looks_at_all_of_the_state", "engine/tune_length.cpp",
     "memcmp(ram + i, snapshot_ + i, kBlock) == 0",
     "(i == 0 || memcmp(ram + i, snapshot_ + i, kBlock) == 0)"),
    ("length_looks_at_all_of_the_state", "engine/c64.cpp",
     "timer->counting ? 0 : timer->counter;",
     "0;"),
    ("length_of_a_play_routine_that_stays", "engine/tune_length.cpp",
     "      by_calls_ = false;\n      stuck_ = true;",
     ""),
    ("length_of_a_play_routine_that_stays", "engine/tune_length.cpp",
     "if (stuck_ && (so_far == last_calls_ || !player_->c64().idle()))",
     "if (stuck_)"),
    ("length_work_is_counted", "engine/tune_length.cpp",
     "work += check_state();",
     "check_state();"),
    ("length_work_is_counted", "engine/tune_length.cpp",
     "kPiece = 256;",
     "kPiece = 1u << 30;"),
    ("silent_sid_follows_the_envelope", "engine/silent_sid.cpp",
     "{26, 4}",
     "{26, 8}"),
    ("silent_sid_follows_the_envelope", "engine/silent_sid.cpp",
     "    e.attack = false;\n",
     "    e.attack = false;\n    passed = 0;\n"),

    # Patterns and the looper
    ("pattern_event_bytes", "common/band_pattern.cpp",
     "v >> 62 == 0 && is_good(out)",
     "is_good(out)"),
    ("pattern_event_bytes", "common/band_pattern.cpp",
     "e.length > 0 && e.b > 0",
     "e.b > 0"),
    ("pattern_random_edits", "common/band_pattern.cpp",
     "lower(static_cast<uint32_t>(e.at) + 1)",
     "lower(static_cast<uint32_t>(e.at))"),
    ("pattern_quantise", "common/band_pattern.cpp",
     "return to >= ticks ? 0 : to;",
     "return to;"),
    ("pattern_quantise", "common/band_pattern.cpp",
     "  sort();\n  return n;",
     "  return n;"),
    ("pattern_whole_bars", "common/band_pattern.cpp",
     "const int moved = source >= target ? source + take : source;",
     "const int moved = source;"),
    ("pattern_whole_bars", "common/band_pattern.cpp",
     "if (event_[i].length > ticks) event_[i].length = ticks & 0x1FFFFF;",
     ""),
    ("pattern_columns", "common/band_pattern.cpp",
     "overlaps(start + ticks, length, from, until)",
     "false"),
    ("pattern_columns", "common/band_pattern.cpp",
     "overlaps(start, length, from + ticks, until + ticks)",
     "false"),
    ("looper_an_hour", "common/band_looper.cpp",
     "if (e >= 0 && note_[e].end <= starts &&",
     "if (e >= 0 && note_[e].end < starts &&"),
    ("looper_an_hour", "common/band_looper.cpp",
     "round += (done_ - origin_) / length * length;\n      i =",
     "round += (done_ - origin_) / length * length + 1;\n      i ="),
    ("looper_an_hour", "common/band_looper.cpp",
     "while (sounding_ >= most) end(0, when, out);",
     "while (sounding_ >= most) end(sounding_ - 1, when, out);"),
    ("looper_tempo_changes", "common/band_looper.cpp",
     "  sent_until_ = std::max(sent_until_, when);",
     "  sent_until_ = when;"),
    ("looper_an_hour", "common/band_looper.cpp",
     "      if (note_[i].key == e.a) {",
     "      if (false) {"),
    ("looper_bar_lines", "common/band_looper.cpp",
     "return -floor_div(-tick, bar) * bar;",
     "return floor_div(tick, bar) * bar;"),
    ("looper_bar_lines", "common/band_looper.cpp",
     "    rest(time_of(clock, at), out);\n",
     ""),
    ("looper_pedal_and_wheel_rest", "common/band_looper.cpp",
     "  if (pedal_) hand_out(0xB0, kPedal, 0, when, out);\n",
     ""),
    ("looper_pedal_and_wheel_rest", "common/band_looper.cpp",
     "  if (bent_) hand_out(0xE0, 0, 64, when, out);\n",
     ""),
    ("looper_clock_jumps", "common/band_looper.cpp",
     "until - done_ > kJump || done_ - until > kJump",
     "false"),
    ("looper_clock_jumps", "common/band_looper.cpp",
     "  if (again) put_down();\n",
     ""),
    ("looper_first_key", "common/band_looper.cpp",
     "  if (tick >= 0 && tick < kTicks) tick = 0;\n",
     "  if (tick >= 0 && tick < kTicks) tick++;\n"),
    ("looper_next_is_not_late", "common/band_looper.cpp",
     "if (e >= 0) tick = std::min(tick, note_[e].end);",
     ""),
    ("looper_next_is_not_late", "common/band_looper.cpp",
     "- lead - early;",
     "- early;"),
    ("looper_records_exact_times", "common/band_looper.cpp",
     "first->start >= track_[track].part.tick()) return;",
     "false) return;"),
    ("looper_records_exact_times", "common/band_looper.cpp",
     "  if (tick < take.from) return;\n",
     ""),
    ("looper_two_players", "common/band_looper.h",
     "Take take[kTracks];",
     "Take take_[1]; struct One { Take *t; Take &operator[](int) const { return *t; } } take{take_};"),
    ("looper_undo_rounds", "common/band_looper.cpp",
     "take.kept_round = Take::kNever;",
     ""),
    ("looper_over_the_end", "common/band_looper.cpp",
     "      round += length;\n      i = 0;",
     "      round += length; sounding_ = 0;\n      i = 0;"),
    ("looper_first_key", "common/band_looper.cpp",
     "floor_div(clock_.ticks_at(at) + kTicks / 2, bar)",
     "floor_div(clock_.ticks_at(at), bar)"),
    ("looper_open_length", "common/band_looper.cpp",
     "played % bar * 4 < bar",
     "false"),
    ("looper_open_length", "common/band_looper.cpp",
     "    t.part.set_tick(std::min(t.part.tick(), tick));",
     ""),
    ("looper_records_knobs", "common/band_looper.cpp",
     "if (between && same_control(p.at(i), e)) p.remove(i);",
     ""),
    ("looper_records_knobs", "common/band_looper.cpp",
     "if (since < kFine) {",
     "if (false) {"),
    ("looper_full", "common/band_looper.cpp",
     "if (p.insert(e) < 0) take.lost = true;\n  } else",
     "p.insert(e);\n  } else"),
    ("looper_undo", "common/band_looper.cpp",
     "if (p.count(list[i].out) < like) return false;",
     "if (p.count(list[i].out) < 1) return false;"),
    ("looper_undo", "common/band_looper.cpp",
     "if (p.used && p.undone && p.track == track) p.used = false;",
     ""),
    ("looper_undo", "common/band_looper.cpp",
     "(p.order > past_[best].order) != undone",
     "p.order < past_[best].order"),
    ("looper_undo_rounds", "common/band_looper.cpp",
     "if (round > take.kept_round) {",
     "if (take.kept_round == Take::kNever) {"),
    ("looper_random_everything", "common/band_looper.cpp",
     "  if (on && !silent_) silence(now, out);",
     "  if (on) pedal_ = false;"),
]

# The factory sounds.
BUGS += [
    ("preset_list", "common/qsid_presets.cpp", "ARP_MINOR, 50}", "ARP_MAJOR, 50}"),
    ("preset_list", "common/qsid_protocol.h", "kInstrumentSlots = 128",
     "kInstrumentSlots = 113"),
    ("preset_list", "common/qsid_presets.cpp", '{"Pianos", touch(75, 45,',
     '{"Piano", touch(75, 45,'),
    ("preset_levels", "common/qsid_presets.cpp",
     'poly("Flute", osc(WAVE_TRIANGLE, {5, 8, 15, 5})',
     'poly("Flute", osc(WAVE_TRIANGLE, {5, 8, 7, 5})'),
    # Only the 6581 loses this one.
    ("preset_levels", "common/qsid_presets.cpp", "{FILTER_BAND | FILTER_HIGH, 225, 11",
     "{FILTER_LOW, 225, 11"),
    ("preset_velocity", "common/qsid_presets.cpp", 'touch(70, 0,\n     poly("Harp"',
     'touch(20, 0,\n     poly("Harp"'),
    ("preset_velocity", "common/qsid_presets.cpp", "i.attack_steps = t.count;",
     "i.attack_steps = t.count; i.velocity_loudness = 50;"),
    ("preset_velocity", "common/qsid_presets.cpp", 'touch(60, 0,\n     poly("Banjo"',
     'touch(60, 30,\n     poly("Banjo"'),
    ("preset_velocity", "common/qsid_presets.cpp", 'touch(45, 0,\n     poly("Trumpet"',
     'touch(0, 0,\n     poly("Trumpet"'),
    ("preset_velocity", "engine/synth.cpp", "kSoftestLevel = 5.0f", "kSoftestLevel = 15.0f"),
    # These waveforms together are loud on an 8580 and silent on a 6581.
    ("presets_are_heard", "common/qsid_presets.cpp",
     '"Combined Wave", osc(WAVE_PULSE_TRIANGLE,',
     '"Combined Wave", osc(WAVE_PULSE_TRIANGLE_SAW,'),
    ("preset_numbers", "common/qsid_presets.cpp",
     '    // ---- Pianos ----\n',
     '    {"Pianos", poly("New Piano", osc(WAVE_PULSE, {0, 10, 0, 6}))},\n'),
    ("preset_poly_synths", "common/qsid_presets.cpp", "return stack(name, MODE_POLY,", "return stack(name, MODE_STACK2,"),
    ("preset_chords", "engine/engine.cpp", "kTopGain = 3 << 15", "kTopGain = 3 << 16"),
    ("preset_pitch", "common/qsid_presets.cpp",
     'poly("Glockenspiel", osc(WAVE_TRIANGLE, {0, 11, 0, 10}, kDry, 12)',
     'poly("Glockenspiel", osc(WAVE_TRIANGLE, {0, 11, 0, 10}, kDry, 12, 30)'),
    ("preset_notes_end", "common/qsid_presets.cpp",
     'poly("Harp", osc(WAVE_TRIANGLE, {0, 10, 0, 9})',
     'poly("Harp", osc(WAVE_TRIANGLE, {0, 10, 0, 13})'),
    ("preset_notes_end", "engine/synth.cpp", "if (voice.gate && !silent) control",
     "if (!silent) control"),

    # The band: frames, messages, and what a bad radio does to held keys.
    ("band_frame_known", "common/band_protocol.cpp", "put_u16(out + 8, seq);", "out[8] = seq >> 8; out[9] = seq & 255;"),
    ("band_frame_sizes", "common/band_protocol.cpp", "if (len > kMaxContent) return 0;", ""),
    ("band_frame_sizes", "common/band_protocol.cpp", "memmove(out + kHeaderSize, content, len)",
     "(out[0] = 'Q', out[10] = 0, memmove(out + kHeaderSize, content, len))"),
    ("band_frame_refuses", "common/band_protocol.cpp",
     "if (qsid::crc16(data, len - 2) != get_u16(data + len - 2)) return Bad::Crc;", ""),
    ("band_frame_refuses", "common/band_protocol.cpp",
     "if (data[2] != kVersion) return Bad::Version;", ""),
    ("band_frame_refuses", "common/band_protocol.cpp", " || len > kMaxFrame) return Bad::Length",
     ") return Bad::Length"),
    ("band_messages", "common/band_protocol.cpp", "if (len < kHelloSize) return false;", ""),
    ("band_messages", "common/band_protocol.cpp", "if (len < kBeatSize || p[0] > 1)", "if (len != kBeatSize || p[0] > 1)"),
    ("band_messages", "common/band_protocol.cpp", "out[25] = in.played;", "out[24] = in.played;"),
    ("band_messages", "common/band_protocol.cpp", "len < 2u + 5u * p[1] + kMidiTail", "len < 2u + 5u * p[1]"),
    ("band_messages", "common/band_protocol.cpp", "|| len < 1 + 4u * p[0]", ""),
    ("band_messages", "common/band_protocol.cpp", "  memset(text + n, 0, N - n);", "  text[N - 1] = 0;"),
    ("band_settings_pages", "common/band_protocol.cpp", "if (at + 10 + n > kMaxContent) break;", ""),
    ("band_settings_pages", "common/band_protocol.cpp", "in.count = packed;", ""),
    ("band_settings_pages", "common/band_protocol.cpp", " || len - at < 10 + n) return false;", ") return false;"),
    ("band_fixed_numbers", "common/band_protocol.h", "SET_OWN = 16", "SET_OWN = 6"),
    ("band_fixed_numbers", "common/band_protocol.cpp", "strlen(ssid) != kHotspotNameLen || ", ""),
    ("band_values_refused", "common/band_protocol.cpp", "tempo >= kMinTempo && ", ""),
    ("band_values_refused", "common/band_protocol.cpp", "beats_in_bar >= 1 &&", ""),
    ("band_values_refused", "common/band_protocol.cpp", "p[0] > 0xEF || ", ""),
    ("band_values_refused", "common/band_protocol.cpp", "p[1] > kMaxMidi || ", ""),
    ("band_values_refused", "common/band_protocol.cpp", " || row.value > span", ""),
    ("band_fuzz", "common/band_protocol.cpp", "if (n >= kSettingNameSize || ", "if ("),
    ("band_fuzz", "common/band_protocol.cpp", "if (out.at[i].value > kFullValue) return false;", ""),
    ("band_sequence", "common/band_protocol.cpp", "ahead == 0 || ", ""),
    ("band_sequence", "common/band_protocol.cpp", " || ahead > 0xFFFF - kBack", ""),
    ("band_sequence", "common/band_protocol.cpp", "known_ && ahead <= kAhead", "known_"),
    ("band_ping", "common/band_protocol.cpp", "(round - answer.held_us) / 2", "round / 2"),
    ("band_ping", "common/band_protocol.cpp", "round > 10000000 || ", ""),
    ("band_keys_in_order", "common/band_protocol.cpp", "(old[2] < 64) == (now[2] < 64)", "true"),
    ("band_keys_in_order", "common/band_protocol.cpp", "age / 100);", "age / 1000);"),
    ("band_keys_more", "common/band_protocol.cpp", "used < count_ && flying_count_ < kMaxMidi", "used < count_"),
    ("band_keys_more", "common/band_protocol.cpp", "if (count_ == kRoom) {", "if (count_ == kRoom + 2) {"),
    ("band_keys_more", "common/band_protocol.cpp", "back = kRoom - count_;", ""),
    ("band_keys_repaired", "common/band_protocol.cpp", "          out.midi(end, 0);", ""),
    ("band_keys_repaired", "common/band_protocol.cpp",
     "midi.pedal == 0 ? pedal_channel_ : midi.pedal_channel", "midi.pedal_channel"),
    ("band_keys_silence", "common/band_protocol.cpp",
     "bool KeyReceiver::holding() const { return pedal_ != 0 || ", "bool KeyReceiver::holding() const { return "),
    ("band_keys_silence", "common/band_protocol.cpp", "    out.rest();\n    forget();", "    out.rest();"),
    ("band_keys_let_go", "common/band_protocol.cpp", "rest_ = rest_ || flying_rest_;", ""),
    ("band_keys_let_go", "common/band_protocol.cpp", "count_ = flying_count_ = 0;\n  memset", "count_ = 0;\n  memset"),
    ("band_keys_failed", "common/band_protocol.cpp", "if (!pressed) flying_", "flying_"),
    ("band_keys_failed", "common/band_protocol.cpp", "starts_note(w.msg) && age > kStaleUs", "false"),
    ("band_keys_unsure", "common/band_protocol.cpp", "k < flying_count_ && !pressed;", "false;"),
    ("band_keys_unsure", "common/band_protocol.cpp", "(a[0] & 15) == (b[0] & 15) &&", ""),
    ("band_keys_unsure", "common/band_protocol.cpp", "int k = i + 1;", "int k = 0;"),
    ("band_keys_over_a_bad_radio", "common/band_protocol.cpp",
     "(holding() && since >= int64_t{kKeysEveryMs} * 1000)", "false"),
    ("band_keys_over_a_bad_radio", "common/band_protocol.cpp",
     "down_[channel][i] & ~midi.keys[i]", "0"),
    ("band_keys_over_a_bad_radio", "common/band_protocol.cpp", "(known_ && (ahead == 0", "(false && (ahead == 0"),
    ("band_setting_positions", "common/band_protocol.cpp", "int64_t{value} * kFullValue + span / 2", "int64_t{value} * kFullValue"),
    ("band_bars", "common/band_protocol.cpp", "{ return a / b - (a % b < 0); }", "{ return a / b; }"),
    ("band_bars", "common/band_protocol.cpp", "{ return a / b + (a % b > 0); }", "{ return a / b; }"),
    ("band_bars", "common/band_protocol.cpp", "clock_of_bar(bar) >= clock ? bar : bar + 1", "bar + 1"),
    ("band_bars_at_the_limits", "common/band_protocol.cpp", "limit(static_cast<int64_t>(clock - beat_.clock), 100000000000000)",
     "static_cast<int64_t>(clock - beat_.clock)"),
]


def sources():
    found = []
    for pattern in ("common/*.cpp", "engine/*.cpp", "third_party/resid16/*.cc", "tests/*.cpp"):
        found += sorted(ROOT.glob(pattern))
    return found


def compile_one(cxx, source, output, includes):
    command = [cxx, *FLAGS, *(f"-I{i}" for i in includes), "-c", str(source), "-o", str(output)]
    return subprocess.run(command, capture_output=True, text=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxx", default="g++")
    parser.add_argument("filter", nargs="?", default="")
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    includes = [ROOT / i for i in INCLUDES]

    objects = {}
    for source in sources():
        key = source.relative_to(ROOT).as_posix()
        objects[key] = WORK / (key.replace("/", "_") + ".o")
        built = compile_one(args.cxx, source, objects[key], includes)
        if built.returncode != 0:
            sys.exit(f"{key} does not build:\n{built.stderr}")

    def link_and_run(object_list, test):
        program = WORK / "mutant.exe"
        linked = subprocess.run(
            [args.cxx, "-static", *map(str, object_list), "-o", str(program)],
            capture_output=True, text=True)
        if linked.returncode != 0:
            return None, linked.stderr
        try:
            ran = subprocess.run([str(program), test], capture_output=True, text=True,
                                 timeout=SECONDS)
        except subprocess.TimeoutExpired:
            return TOO_LONG, "ran too long"
        return ran.returncode, ran.stdout

    survived = 0
    unproven = 0
    tried = 0
    known_good = set()
    for number, (test, name, original, bug) in enumerate(BUGS):
        if args.filter not in test and args.filter not in name:
            continue
        tried += 1
        if test not in known_good:
            code, text = link_and_run(objects.values(), test)
            if code != 0:
                sys.exit(f"{test} must pass without a bug first:\n{text}")
            known_good.add(test)
        text = (ROOT / name).read_text(encoding="utf-8")
        if original not in text:
            sys.exit(f"bug {number} ({test}): text not found in {name}: {original}")
        # Files of an older run, when the list was another, would be included.
        folder = WORK / str(number)
        shutil.rmtree(folder, ignore_errors=True)
        folder.mkdir()
        # A quoted include looks next to the including file first, so a changed
        # header needs a copy of everything. A changed source is built alone.
        header = name.endswith(".h")
        if header:
            for part in INCLUDES + ["tests"]:
                if (ROOT / part).is_dir():
                    shutil.copytree(str(ROOT / part), str(folder / part))
        mutant = folder / name
        mutant.parent.mkdir(parents=True, exist_ok=True)
        mutant.write_text(text.replace(original, bug, 1), encoding="utf-8")
        own = [folder / i for i in INCLUDES] if header else [(ROOT / name).parent]
        swapped = dict(objects)
        problem = ""
        for key in list(objects) if header else [name]:
            swapped[key] = folder / (pathlib.Path(key).name + ".o")
            built = compile_one(args.cxx, folder / key, swapped[key],
                                own if header else own + includes)
            if built.returncode != 0:
                problem = built.stderr
                break
        code = None
        if not problem:
            code, problem = link_and_run(swapped.values(), test)
        if code is None:
            print(f"BROKEN   {test}: the planted bug does not build: {bug!r}\n{problem[:600]}")
            survived += 1
        elif code == 0:
            print(f"MISSED   {test}: {name}: {original!r} -> {bug!r}")
            survived += 1
        elif code == TOO_LONG:
            # It may hang because of the bug or be slow without a check that
            # would see it, so this proves nothing.
            print(f"TOO LONG {test}: {name}: no answer in {SECONDS} s: {bug!r}")
            unproven += 1
        else:
            print(f"caught   {test}: {original.strip()[:60]!r}")
    caught = tried - survived - unproven
    print(f"{tried} bugs planted, {caught} caught, {survived} missed, "
          f"{unproven} not proven (no answer in time)")
    return 1 if survived or unproven or not tried else 0


if __name__ == "__main__":
    sys.exit(main())
