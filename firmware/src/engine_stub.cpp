// engine_stub.cpp
// Silent stand-in behind engine/engine.h, so that the image can be built and the
// board, amp and link tried before the engine lands. It answers HELLO and STATUS
// and turns everything else down. CMakeLists.txt drops it once engine/ has sources;
// delete it then.
// Status: temporary
// Required libraries: common/
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <utility>

#include "engine.h"

namespace qsid {
namespace engine {
namespace {

Identity identity_now;
Status status_now;
bool started_event;

}  // namespace

void init(uint32_t) {
    status_now = {};
    status_now.chip_model = CHIP_6581;
    started_event = true;
}

void set_identity(const Identity& identity) { identity_now = identity; }

void set_health(uint8_t cpu_load_percent, uint32_t underruns, uint32_t dropped_frames) {
    status_now.cpu_load = cpu_load_percent;
    status_now.underruns = underruns;
    status_now.dropped_frames = dropped_frames;
}

void render(int16_t* mono, size_t frames) { std::fill(mono, mono + frames, int16_t{0}); }

void command(uint8_t type, const uint8_t*, size_t, uint8_t* reply_type, uint8_t* reply_payload,
             size_t* reply_len) {
    if (type == CMD_HELLO) {
        Info info = {};
        info.protocol = kProtocolVersion;
        info.fw_major = identity_now.fw_major;
        info.fw_minor = identity_now.fw_minor;
        info.fw_patch = identity_now.fw_patch;
        info.flash_size = identity_now.flash_size;
        *reply_type = MSG_INFO;
        *reply_len = encode_info(info, reply_payload);
    } else if (type == CMD_STATUS) {
        *reply_type = MSG_STATUS;
        *reply_len = encode_status(status_now, reply_payload);
    } else if (!command_has_reply(type)) {
        *reply_type = 0;
        *reply_len = 0;
    } else {
        *reply_type = MSG_ACK;
        reply_payload[0] = RES_WRONG_STATE;
        *reply_len = 1;
    }
}

bool poll_event(uint8_t* code) {
    *code = EVT_MODULE_STARTED;
    return std::exchange(started_event, false);
}
bool poll_monitor(uint8_t*) { return false; }
bool busy() { return false; }
uint8_t state() { return STATE_IDLE; }
uint8_t light(uint8_t) { return 0; }

}  // namespace engine
}  // namespace qsid
