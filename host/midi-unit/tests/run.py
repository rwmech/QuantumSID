# run.py
# Description: builds and runs the PC tests of the MIDI bridge, or proves that they can fail
# Status: complete, add a line to BUGS with every new check
# Required: Python 3.7 or later, a C++17 g++ with threads on the PATH
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
"""python host/midi-unit/tests/run.py OUTPUT [--bugs]

OUTPUT: folder for the programs.
--bugs: also plants one bug at a time in a copy and wants to see the check that is for it fail.
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
UNIT = os.path.dirname(HERE)
MAIN = os.path.join(UNIT, "main")
HOST = os.path.dirname(UNIT)
WEB = os.path.join(HOST, "esp32-web", "main")
BOARD = os.path.join(HOST, "esp32-web", "main_board")
COMMON = os.path.join(os.path.dirname(HOST), "common")

# The test, the files of main/ it is built from. usb_test.cpp and band_test.cpp include gear.cpp
LOGIC = ["port.cpp", "bridge.cpp", "packets.cpp", "descriptors.cpp", "played.cpp"]
TESTS = {
    "port": LOGIC,
    "usb": LOGIC + ["usb_gear.cpp"],
    "commands": ["commands.cpp"],
    "upload": [],
    "played": ["played.cpp"],
    "band": LOGIC + ["usb_gear.cpp", "member.cpp"],
}
# What a test takes from elsewhere: the real main board, for one
TEXT = [os.path.join(WEB, "text.cpp")]
OTHERS = {
    "usb": TEXT,
    "band": TEXT + [os.path.join(WEB, name) for name in ("band_unit.cpp", "mapping.cpp")] +
            [os.path.join(BOARD, name) for name in ("conductor.cpp", "knobs.cpp")] +
            [os.path.join(COMMON, name) for name in ("band_protocol.cpp", "qsid_crc.cpp", "qsid_instrument.cpp")],
}

# The test that has to fail, the file, what to replace in it, with what, and what has to be found
BUGS = [
    # A firmware update
    ("upload", "upload.h", "            if (!in_time(now())) {\n                return false;\n            }\n", "", "an update that drips holds the page for ever"),
    ("upload", "upload.h", "        if (installed_) {\n            return false;\n        }\n", "", "a second update is taken while the first waits for the restart"),
    ("upload", "upload.h", "installed_ && now >= restart_at_", "installed_", "it restarts before the page has its answer"),
    ("upload", "upload.h", "static_cast<int64_t>(bytes) * 1000000 / kBytesPerSecond", "0", "an update that comes quickly is not taken whole"),
    ("upload", "upload.h", "kBytesPerSecond = 20000;", "kBytesPerSecond = 70000;", "an update that comes quickly is not taken whole"),
    # Hanging notes
    ("port", "port.cpp", "    open_ = true;\n    sweep(false);\n", "    open_ = true;\n", "a note from before a restart hangs"),
    ("port", "port.cpp", "    while (!head && sweep_ >= kHead) {", "    while (head && sweep_ >= kHead) {", "a key waits for the whole sweep"),
    ("port", "port.cpp", "const bool held = held_[note] == sweep_where_ + 1;", "const bool held = false;", "the sweep ends a new note"),
    ("port", "port.cpp", "        append(kOff | (at & 15), n, kPlainRelease, at >> 4, now);\n", "", "something hangs after the band was lost"),
    ("port", "port.cpp", "    end_notes(now);\n    append(kController | channel_, kNotesOff, 0, now);\n", "    end_notes(now);\n", "not real ends, then all notes off"),
    ("port", "port.cpp", "    {kController, 11, 127}, ", "    {kController, 7, 127}, ", "the volume of the piano is moved"),
    ("port", "bridge.cpp", "if (s.transpose != before.transpose || ", "if (", "a note hangs after a change of channel"),
    ("port", "bridge.cpp", " || s.low != before.low || ", " || ", "a note hangs after a change of channel"),
    ("port", "port.cpp", "    release(now);\n    channel_ = channel;", "    channel_ = channel;", "a note hangs after a change of channel"),
    ("port", "port.cpp", "    // Some gear counts and would want two ends for two starts\n    note_off(note, kPlainRelease, now);\n", "", "a second start leaves the first one open"),
    ("port", "bridge.cpp", "    if (velocity == 0) {\n        note_off(key, 64, now);\n        return;\n    }\n", "", "velocity 0 is not a key up"),
    ("port", "port.cpp", "    if (free() < 2 + owed()) {", "    if (free() < 1) {", "a note or pedal hangs after a full queue"),
    ("port", "port.cpp", "    if (free() + (old >= 0) < 1 + owed()) {", "    if (free() < 1) {", "a note or pedal hangs after a full queue"),
    ("port", "port.cpp", "    release(now);  // what is known goes first, on whichever channel it is\n    sweep(true);", "    release(now);\n    sweep(false);", "panic does not start with the sound off"),
    ("port", "port.cpp", "    release(now);  // what is known goes first, on whichever channel it is\n    sweep(true);", "    release(now);", "something hangs after panic"),
    ("port", "port.cpp", "    open_ = ask_ = false;\n", "    ask_ = false;\n", "something goes to gear that is gone"),
    ("port", "port.cpp", "    todo_ = used_;\n", "", "a note hangs on the channel from before the gear dropped out"),
    ("port", "port.cpp", " && unswept(here, i.d1) && ", " && false && ", "not at rest after a key that still sounded"),
    ("port", "port.cpp", "    sweep_ = -1;\n    todo_.reset();\n", "    sweep_ = -1;\n    todo_.reset();\n    behind_ = 0;\n", "an adapter with little room has to throw something away"),
    ("port", "port.cpp", "        sweep_at(here);\n    }\n}\n\nvoid Port::sweep_at", "    }\n}\n\nvoid Port::sweep_at", "the sweep takes away what was played after it was due"),
    ("port", "port.cpp", " || number >= kLocal;", ";", "the piano's own keys can be switched off"),
    ("port", "port.cpp", "number == 6 || number == 38 || (number >= 96 && number <= 101) || ", "", "the tuning of the gear can be moved"),
    ("port", "port.cpp", "        end_notes(now);\n        put(", "        put(", "all notes off does not end the notes"),
    ("port", "port.cpp", "    case kReset:\n        put_to_rest(now);\n", "    case kReset:\n", "a reset of the controllers"),
    ("port", "port.cpp", "    case kSoundOff:\n        release(now);\n", "    case kSoundOff:\n", "sound off leaves something behind"),
    ("port", "port.cpp", "now - i.at > kLate) {", "false) {", "a note starts long after it was played"),
    # Order and time
    ("port", "port.cpp", "    append(status, d1, d2, now);\n    return true;", "    if (old >= 0) { append(status, d1, d2, now); Item x = items_[count_ - 1]; memmove(items_ + old + 1, items_ + old, (count_ - 1 - old) * sizeof x); items_[old] = x; }\n    else append(status, d1, d2, now);\n    return true;", "the newest one overtakes a note"),
    ("port", "port.cpp", "    if (kind(status) == kBend || kind(status) == kPressure) return true;\n", "", "old places of a wheel are sent"),
    ("port", "port.cpp", "    if (at < 0 || !pedal) return at;\n", "    return at;\n", "a release of the pedal got lost"),
    ("port", "port.cpp", "    if (!pedal && !only_newest(status, d1)) return -1;", "    if (!only_newest(status, d1)) return -1;", "a moving pedal is not thinned out"),
    ("port", "port.h", "kAhead = 10000;", "kAhead = 5000;", "ten keys at once do not go out at once"),
    ("port", "port.h", "kAhead = 10000;", "kAhead = 100000;", "an adapter with little room has to throw something away"),
    ("port", "port.h", "kAheadWheel = 2000;", "kAheadWheel = 10000;", "wheels keep a key waiting"),
    ("port", "port.cpp", "    return behind_ > gone ? behind_ - gone : 0;", "    return behind_at_ + behind_ > now ? behind_at_ + behind_ - now : 0;", "a note is lost when the time starts again"),
    ("port", "bridge.cpp", "    if (!settings_.clock || ", "    if (", "the clock goes out without being asked for"),
    ("port", "port.cpp", "    if (realtimes_) return 0;\n", "", "start waits behind the notes"),
    ("port", "port.cpp", "    if (realtimes_) {\n", "    if (realtimes_ && !count_) {\n", "start waits behind the notes"),
    ("port", "port.cpp", "    if (byte != 0xf8) realtimes_ = 0;", "    ", "a stop is lost among clocks that wait"),
    ("port", "bridge.cpp", "    if (before.clock && !s.clock && running_) realtime(kStop);\n", "", "the gear runs on after the clock was switched off"),
    # Settings
    ("port", "bridge.cpp", "key > settings_.high || ", "", "range or transpose is wrong"),
    ("port", "bridge.cpp", "    if (!seven_bits(note)) return;\n", "", "a key above the last one is sent"),
    ("port", "bridge.cpp", "    out.open(now);\n    choose(now);\n", "    out.open(now);\n", "gear that was plugged in again has another sound"),
    ("port", "bridge.cpp", "        if (bank_high_ > 127) bank_high_ = 0;\n        if (bank_low_ > 127) bank_low_ = 0;\n", "", "a sound without a bank comes from the bank before"),
    ("port", "bridge.cpp", "    if (bank_high_ > 127 || bank_low_ > 127) choose(now);\n    else out.program", "    out.program", "a program of the band comes from whichever bank is there"),
    ("port", "bridge.cpp", "    if (!s.good()) return false;\n", "", "bad settings are taken"),
    ("port", "bridge.cpp", "curve == Curve::Soft ? 0.6f : 1.6f", "curve == Curve::Soft ? 1.6f : 0.6f", "soft and hard are the wrong way round"),
    # Packets and descriptors
    ("port", "packets.cpp", "    memset(out, 0, 8);", "    memset(out, 1, 8);", "what a short message leaves free is not 0"),
    ("port", "packets.cpp", "        if (code >= 8 && code < 15 && p[1] >> 4 != code) continue;\n", "", "packets that contradict themselves"),
    ("port", "packets.cpp", "(n > 1 && p[2] > 0x7f) || ", "", "packets that contradict themselves"),
    ("port", "packets.cpp", "if (length_ < kMost) exclusive_[length_] = p[i];\n                if (length_ <= kMost) length_++;", "exclusive_[length_ < kMost ? length_ : kMost - 1] = p[i];\n                if (length_ < kMost) length_++;", "half an answer counts"),
    ("port", "descriptors.cpp", "worth(now) > worth(best) && worth(best) < 2", "worth(best) == 0", "not the one that can be sent to"),
    ("port", "descriptors.cpp", "            midi = (d[3] | d[4] << 8) < 0x0200;\n", "", "the MIDI 2.0 setting is taken"),
    ("port", "descriptors.cpp", "d[2] == 1 && last_is_out", "d[2] == 1", "the cables are counted wrong"),
    ("port", "descriptors.cpp", "packet < 8 || packet > 64 || ", "", "impossible endpoints are taken"),
    ("port", "bridge.h", "settings_.cable < cables_ ? settings_.cable : 0", "settings_.cable", "a cable that is not there"),
    ("port", "port.cpp", "append(kOff | (at & 15), n, kPlainRelease, at >> 4, now);", "append(kOff | (at & 15), n, kPlainRelease, 0, now);", "a note hangs on the cable from before"),
    # The USB port
    ("usb", "usb_gear.cpp", "esp_timer_get_time() - g_out_since > kOutTimeoutMs * 1000LL", "false", "gear that takes nothing is not noticed"),
    ("usb", "usb_gear.cpp", "    on_open(g_target.out ? g_target.cables : 0);\n", "    if (!g_fails) on_open(g_target.out ? g_target.cables : 0);\n", "a note hangs because its end got lost in a failure"),
    ("usb", "usb_gear.cpp", "        if (g_phase == Phase::Resting && now_ms() >= g_until) {", "        if (false) {", "gear that works again is not used again by itself"),
    ("usb", "usb_gear.cpp", "    if (++g_restarts <= kMaxRestarts) {", "    if (true) {", "gear that fails for good is tried without a rest"),
    ("usb", "usb_gear.cpp", "    return us == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(us / 1000 + 1);", "    return us == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(100);", "what sounded before the start hangs"),
    ("usb", "usb_gear.cpp", "    return us == UINT32_MAX ? portMAX_DELAY : pdMS_TO_TICKS(us / 1000 + 1);", "    return pdMS_TO_TICKS(1);", "the USB task comes round all the time"),
    ("usb", "usb_gear.cpp", "    if (client) {\n        usb_host_client_unblock(client);\n    }\n", "    (void)client;\n", "a note does not arrive"),
    ("usb", "usb_gear.cpp", "    while (!g_gone && now_ms() < end) {\n        usb_host_client_handle_events(g_client, pdMS_TO_TICKS(kLookMs / 2));\n    }\n", "", "the port is switched off after the plug was pulled"),
    ("usb", "usb_gear.cpp", "    if (g_gone) {\n        return;  // client_task() closes it\n    }\n", "", "the port is switched off after the plug was pulled"),
    ("usb", "usb_gear.cpp", "        return;  // client_task() closes it\n    }\n", "        return;\n    }\n    ESP_LOGW(TAG, \"now\");\n", "the port is switched off after the plug was pulled"),
    ("usb", "usb_gear.cpp", "std::min(t->actual_num_bytes, t->num_bytes)", "t->actual_num_bytes", "more is read than there is room for"),
    ("usb", "usb_gear.cpp", " || g_gone || g_lost || ", " || g_gone || ", "a pulled plug counts as a failure"),
    ("usb", "usb_gear.cpp", "    count_error(\"in\", t->status);  // error, stall or overflow: the endpoint has halted\n    if (g_phase == Phase::Streaming) {", "    if (false) {", "nothing comes in any more after one failure"),
    ("usb", "usb_gear.cpp", "    while (g_control_busy && now_ms() < end) {", "    while (g_control_busy) {", "gear that said nothing at all is not used again"),
    ("usb", "usb_gear.cpp", "        !control(USB_BM_REQUEST_TYPE_RECIP_INTERFACE, USB_B_REQUEST_SET_INTERFACE,\n                 g_target.alternate, g_target.interface)) {", "        false) {", "a transfer in a setting the device is not in"),
    ("usb", "usb_gear.cpp", "        } else {\n            g_phase = Phase::Draining;\n        }\n        return;\n    }\n\n    // Try", "        }\n        return;\n    }\n\n    // Try", "an interface that cannot be claimed at once is given up"),
    ("usb", "usb_gear.cpp", "                usb_host_lib_set_root_port_power(true) == ESP_OK) {", "                (usb_host_lib_set_root_port_power(true), true)) {", "a port that does not switch on at once stays off"),
    ("usb", "usb_gear.cpp", " || g_out_busy) {\n        return;", ") {\n        return;", "a transfer is sent while it is still on its way"),
    ("usb", "usb_gear.cpp", "            if (g_in_flight == 0 && !g_control_busy) {", "            if (true) {", "the device is closed while it is in use"),
    ("usb", "usb_gear.cpp", "        g_want_config = id | uint8_t(last + 1);\n        restart_port();\n        return;\n", "", "MIDI in the second configuration is not found"),
    ("usb", "usb_gear.cpp", "    on_open(g_target.out ? g_target.cables : 0);", "    on_open(g_target.cables);", "a keyboard that takes nothing keeps the USB task busy"),
    ("usb", "gear.cpp", "    if (d[0] >= 0xf8) {", "    if (d[0] >= 0xf0 && d[0] < 0xf8) {", "what comes in is counted wrong"),
    ("usb", "gear.cpp", "        if (g_heard && wanted) g_heard();  // nobody takes it otherwise\n", "", "what the piano plays is not handed on"),
    ("usb", "gear.cpp", "        g_asked_at = 0;\n        g_answer = {};\n        b.out", "        g_asked_at = 0;\n        b.out", "an answer from before counts again"),
    ("usb", "gear.cpp", "same >= (moved ? kKeepPlaceAfter : kKeepAfter)", "true", "every step of a setting is written to flash"),
    ("usb", "gear.cpp", "            keep(s);\n            kept = s;", "            keep(s);", "the settings are not kept, or more than once"),
    ("usb", "gear.cpp", "    s.low = b[2];\n", "", "the settings are not read as they were written"),
    ("usb", "gear.cpp", "    return s.good();\n", "    return true;\n", "a broken store gives broken settings"),
    ("usb", "gear.cpp", "\"set\", bytes, &size) == ESP_OK && size == sizeof bytes;", "\"set\", bytes, &size) == ESP_OK;", "a store of another size is taken"),
    ("usb", "port.h", "kAheadWheel = 2000;", "kAheadWheel = 10000;", "wheels keep a key waiting behind an adapter"),
    # The volume
    ("port", "bridge.cpp", "    if (settings_.volume <= 127) out.controller(7, settings_.volume, now);", "    out.controller(7, settings_.volume <= 127 ? settings_.volume : 100, now);", "a volume that nobody has moved is sent"),
    ("port", "bridge.cpp", "    if (s.volume != before.volume || s.channel != before.channel || s.cable != before.cable) {", "    if (false) {", "the volume is not sent"),
    ("port", "bridge.cpp", "    if (s.volume != before.volume || s.channel != before.channel || s.cable != before.cable) {", "    if (true) {", "the volume is sent again with every setting"),
    ("port", "bridge.cpp", "    if (s.volume != before.volume || s.channel != before.channel || ", "    if (s.volume != before.volume || ", "the volume does not come along to another channel"),
    ("port", "bridge.cpp", "    if (number == 7) settings_.volume = value;", "", "a volume that was played is not taken over"),
    ("port", "bridge.cpp", "    choose(now);\n    set_volume(now);\n}", "    choose(now);\n}", "gear that was plugged in again has another volume"),
    ("port", "bridge.cpp", " &&\n           or_none(volume);", ";", "a volume out of range is taken over"),
    ("usb", "gear.cpp", "    s.volume = b[11] - 1;\n", "", "the settings are not read as they were written"),
    # In the band
    ("band", "member.cpp", "void Member::release()\n{\n    gear::release();\n", "void Member::release()\n{\n", "a note hangs after the bridge was removed"),
    ("band", "member.cpp", "    gear::pass_on(false);\n", "", "what is played on the gear still goes to a band that removed the bridge"),
    ("band", "member.cpp", "{ gear::pass_on(use != band::PORT_KEEP); }", "{}", "what is played on the gear does not reach the main board"),
    ("band", "member.cpp", "        return Next::Message;\n", "        return Next::Nothing;\n", "what is played on the gear does not reach the main board"),
    ("band", "member.cpp", "    k = gives_;\n", "", "the main board is not told who is on the port"),
    ("band", "member.cpp", "    if (usb.state == usb_gear::State::Ready && usb.gives) {\n", "    if (false) {\n", "the main board is not told who is on the port"),
    ("band", "played.cpp", "    if (key ? back_key(d[0], d[1], d2) : back_other(d[0], d[1], d2)) {\n", "    if (false) {\n", "what the band plays comes back from the gear as played"),
    ("band", "member.cpp", "void Member::rest() { gear::release(); }", "void Member::rest() {}", "a note hangs when the radio is gone"),
    ("band", "member.cpp", "void Member::gone() { gear::release(); }", "void Member::gone() {}", "a note hangs after another unit was chosen"),
    ("band", "member.cpp", "case 0x80: gear::note_off(m[1], m[2]); break;", "case 0x80: break;", "a key that is let go goes on"),
    ("band", "member.cpp", "(m[1] | m[2] << 7) - 8192", "(m[2] | m[1] << 7) - 8192", "does not reach the piano as it is"),
    ("band", "member.cpp", "    {kPanic, band::SETTING_PRESS, 0, 1, \"Stop all sound\"},\n", "", "the main board does not know the settings"),
    ("band", "member.cpp", "    case kChannel: return s.channel + 1;", "    case kChannel: return s.channel;", "shows another value than it has set"),
    ("band", "member.cpp", "return or_else(s.bank_high, 0);", "return or_else(s.bank_high, 200);", "a value in the list is outside the span of its row"),
    ("band", "member.cpp", "    case kTranspose: return s.transpose;", "    case kTranspose: return s.transpose - 2;", "a value that is told is outside the span of its row"),
    ("band", "member.cpp", "    case kSound: s.program = value ? value - 1 : Settings::kNone; break;", "    case kSound: s.program = value; break;", "does something else here"),
    ("band", "member.cpp", "        s.high = std::max<int>(s.high, value);\n", "", "the lowest key does not push the highest"),
    ("band", "member.cpp", "        s.low = std::min<int>(s.low, value);\n", "", "the highest key does not push the lowest"),
    ("band", "member.cpp", " || steps > r->high - r->low) return;", ") return;", "a value out of range is taken"),
    ("band", "member.cpp", "        if (value) gear::panic();\n        return;\n", "        return;\n", "stop all sound does not stop it"),
    ("band", "member.cpp", "        if (seen_ && now - seen_ < kGoneFor) return false;  // it may only be set up anew\n", "", "loses its name"),
    ("band", "member.cpp", "    return other;\n", "    return false;\n", "gear that is gone is still shown"),
    ("band", "member.cpp", "    h.channels = who_.takes;\n", "    h.channels = 1;\n", "without gear it says that it takes notes"),
    ("band", "member.cpp", "        notes_ += m[2] != 0;\n", "", "the main board does not see who plays"),
    ("band", "member.cpp", " | (own != told_gear_ ? band::PLAYED_KEYBOARD : 0)", "", "playing on the piano itself is not seen"),
    ("band", "member.cpp", "    case Played::Next::LetGo: return Next::LetGo;", "    case Played::Next::LetGo: return Next::Nothing;", "a key held on the gear hangs in the band when its messages break off"),
    ("band", "member.cpp", "{ gear::pass_on(use != band::PORT_KEEP); }", "{ gear::pass_on(use == band::PORT_SEND); }", "when it asks for a copy"),
    ("band", "gear.cpp", "g_heard && wanted) g_heard();  // nobody", "g_heard) g_heard();  // nobody", "wakes the radio before the band asks"),
    # What is played on the gear
    ("played", "played.cpp", "        if (Sent *const s = find(kOn, key, velocity)) {", "        if (Sent *const s = nullptr) {", "comes back as if somebody had played it"),
    ("played", "played.cpp", "    if (!(owed_[key] && end) && (down_[key] & channel)) {", "    if (down_[key] & channel) {", "the band lets go and ends what somebody holds"),
    ("played", "played.cpp", "    if (!(owed_[key] && end) && (down_[key] & channel)) {", "    if (!end && (down_[key] & channel)) {", "a key or pedal hangs in the band"),
    ("played", "played.cpp", "        if (kind(s.status) == kOff && owed_[s.d1]) owed_[s.d1]--;\n", "", "a key or pedal hangs in the band"),
    ("played", "played.cpp", "    if (s && (gives_all_back() || !now || to || !*now)) {", "    if (s) {", "a key or pedal hangs in the band"),
    ("played", "played.cpp", "    if (s && (gives_all_back() || !now || to || !*now)) {", "    if (s && (!now || to || !*now)) {", "the band lets go and ends what somebody holds"),
    ("played", "played.cpp", "        in_row_ = 0;\n        // Its start", "        // Its start", "a key or pedal hangs in the band"),
    ("played", "played.cpp", " || now - out_[out_first_].at > kBack)", ")", "a key is lost long after the band played it"),
    ("played", "played.cpp", "    if (on == on_) return;\n", "", "asking again lets go"),
    ("played", "played.cpp", "    if (!on_) return;\n", "", "what the band does not want goes on"),
    ("played", "played.cpp", "(ends ? kRoom : kRoom * 3 / 4)", "kRoom", "a wheel takes the room of an end"),
    ("played", "played.cpp", "            figures_.broken++;\n            let_go();\n", "            figures_.broken++;\n", "a key hangs after a full queue"),
    ("played", "played.cpp", "    bend_ = pressure_ = 0;\n    let_go();\n", "    bend_ = pressure_ = 0;\n", "a key hangs in the band when the gear is unplugged"),
    ("played", "played.cpp", "    let_go_ = let_go_ || any_;\n", "    let_go_ = true;\n", "a key hangs in the band when the gear is unplugged"),
    ("played", "played.cpp", " || d[1] > 127 || (length > 2 && d[2] > 127)", " || (length > 2 && d[2] > 127)", "nonsense is handed on"),
    ("usb", "gear.cpp", "    g_played.sent(m.data, m.size, now());\n", "", "comes back as if somebody had played it"),
    ("usb", "gear.cpp", "            if (!g_played.came(d, length, at)) return;\n", "            g_played.came(d, length, at);\n", "what comes back counts as played"),
    ("usb", "gear.cpp", "        gear::g_played.gone();\n", "", "a key hangs in the band when a keyboard is unplugged"),
    ("usb", "usb_gear.cpp", "    g_open = true;\n    on_open(g_target.out ? g_target.cables : 0);\n", "    if (g_target.out) {\n        g_open = true;\n        on_open(g_target.cables);\n    }\n", "a key hangs in the band when a keyboard is unplugged"),
    ("usb", "gear.cpp", "(moved ? kKeepPlaceAfter : kKeepAfter)", "(kKeepAfter * 50)", "a new channel is not kept once it is still"),
    ("usb", "gear.cpp", "same >= (moved ? kKeepPlaceAfter : kKeepAfter)", "(moved || same >= kKeepAfter)", "every step of a channel slider is written to flash"),
    ("usb", "gear.cpp", "            marked |= sounded;\n            mark(marked);\n", "", "a note on a new channel is not marked in flash"),
    ("usb", "gear.cpp", "    g_bridge.out.may_hold(p);\n", "", "a note hangs on a channel that was new when the power went"),
    ("usb", "port.cpp", "        sounded_[where(i.status, i.cable)] = true;\n", "", "a note on a new channel is not marked in flash"),
    ("usb", "port.cpp", "is_pedal(i.d1) && i.d2 >= 64", "is_pedal(i.d1) && i.d2 > 64", "a pedal on a new channel is not marked in flash"),
    ("usb", "gear.cpp", "sounded | (marked & used)", "sounded", "a note hangs on a channel that was new when the power went"),
    ("usb", "gear.cpp", " || s.cable != kept.cable;", ";", "a new channel is not kept once it is still"),
    ("band", "gear.cpp", "            marked |= sounded;\n            mark(marked);\n", "", "a note hangs on a channel that was new when the power went"),
    # The console
    ("commands", "commands.cpp", "v < low || v > high", "v < low", "was taken"),
    ("commands", "commands.cpp", "w.at[i] < '0' || w.at[i] > '9'", "false", "was taken"),
    ("commands", "commands.cpp", "        if (c.verb == Verb::Range && c.number[0] > c.number[1]) return e.wrong;\n", "", "lets a number out of range through"),
    ("commands", "commands.cpp", "    if (length > kMaxLine) return \"line too long\";\n", "", "was taken"),
    ("commands", "commands.cpp", "c.count > e.most", "false", "was taken"),
]


def build(program, test, bug=None):
    """With a bug all of main/ is copied, so that a header with a bug counts for every file."""
    main = MAIN
    if bug:
        main = os.path.join(os.path.dirname(program), "planted")
        os.makedirs(main, exist_ok=True)
        for name in os.listdir(MAIN):
            if not name.endswith((".cpp", ".h")):
                continue
            with open(os.path.join(MAIN, name), encoding="utf-8") as f:
                text = f.read()
            if name == bug[1]:
                if text.count(bug[2]) != 1:
                    sys.exit("a planted bug no longer fits %s:\n%s" % (name, bug[2]))
                text = text.replace(bug[2], bug[3])
            with open(os.path.join(main, name), "w", encoding="utf-8") as f:
                f.write(text)
    command = ["g++", "-O1", "-std=gnu++17"] + (["-w"] if bug else ["-Wall", "-Wextra"])
    for folder in (os.path.join(HERE, "stub"), HERE, main, WEB, BOARD, COMMON):
        command += ["-I", folder]
    command += [os.path.join(main, name) for name in TESTS[test]]
    command += OTHERS.get(test, [])
    subprocess.run(command + [os.path.join(HERE, test + "_test.cpp"), "-o", program, "-static"], check=True)


def run(program, quick):
    """Whether it passed, and what it said. One that hangs or crashes has failed."""
    try:
        result = subprocess.run([program] + (["quick"] if quick else []), stdout=subprocess.PIPE, timeout=120,
                                universal_newlines=True)
    except subprocess.TimeoutExpired:
        return False, "FAIL it hangs"
    return result.returncode == 0, result.stdout


def main():
    options = [a for a in sys.argv[1:] if a.startswith("--")]
    places = [a for a in sys.argv[1:] if not a.startswith("--")]
    if len(places) != 1 or any(o != "--bugs" for o in options):
        sys.exit(__doc__)
    out = os.path.abspath(places[0])
    os.makedirs(out, exist_ok=True)
    failed = False
    for test in TESTS:
        program = os.path.join(out, test + ".exe")
        build(program, test)
        good, text = run(program, False)
        print(text.strip() or "%s: no output" % test)
        failed = failed or not good
    # Every bug has to fit before the first one is built, so that a misfit does not end a long run
    for bug in BUGS if options else []:
        with open(os.path.join(MAIN, bug[1]), encoding="utf-8") as f:
            if f.read().count(bug[2]) != 1:
                sys.exit("a planted bug no longer fits %s:\n%s" % (bug[1], bug[2]))
    missed = 0
    for bug in BUGS if options else []:
        program = os.path.join(out, "planted.exe")
        build(program, bug[0], bug)
        good, text = run(program, True)
        found = [line for line in text.splitlines() if line.startswith("FAIL")]
        if good or not any(bug[4] in line for line in found):
            missed += 1
            print("NOT FOUND in %s: %s\n  planted: %s\n  found: %s" % (bug[1], bug[4], bug[2].strip(), found[:3]))
    if options:
        print("planted bugs: %d of %d found" % (len(BUGS) - missed, len(BUGS)))
    sys.exit(failed or missed > 0)


if __name__ == "__main__":
    main()
