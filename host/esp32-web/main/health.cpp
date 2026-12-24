/*
 * health.cpp
 * Description: writes the reasons of the last restart and the trace of a crash, see health.h
 * Status: complete, not yet run on the boards
 * Required: ESP-IDF 5.4.0, crash_trace.cpp, text.cpp, and chip_sensor.cpp on an ESP32-S3
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include "health.h"

#include "crash_trace.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "sdkconfig.h"
#include "text.h"

#if CONFIG_IDF_TARGET_ESP32S3
#include "chip_sensor.h"
#endif

#ifdef QSID_FAULT_TEST
extern "C" int fault_test_next();  // of fault_test.cpp, the step that comes next or 0
#endif

namespace health {
namespace {

// Nothing if it is not worth a word
const char *restart_reason()
{
    switch (esp_reset_reason()) {
    case ESP_RST_PANIC:
        return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
        return "hang";
    case ESP_RST_BROWNOUT:
    case ESP_RST_PWR_GLITCH:
        return "power";
    default:
        return "";
    }
}

}  // namespace

void json(Json &j)
{
    j.str("restart", restart_reason());
    j.obj("reset").num("reason", esp_reset_reason()).arr("raw");
    j.num(esp_rom_get_reset_reason(0)).num(esp_rom_get_reset_reason(1)).end_arr().end_obj();
#if CONFIG_IDF_TARGET_ESP32S3
    const chip_sensor::Figures f = chip_sensor::figures();
    j.obj("sensor").num("missed", f.missed).num("longest", f.longest).end_obj();
#endif
#ifdef QSID_FAULT_TEST
    j.num("faultStep", fault_test_next());
#endif
    const CrashRecord *r = crash_trace::found();
    if (!r) {
        return;
    }
    // Addresses in code and names only, no contents of the memory: anybody can read this
    j.obj("trace").str("build", r->build[0] ? r->build : "unknown").str("elf", r->elf).num("uptime", r->uptime_us / 1000000);
    j.num("cause", r->cause).num("flags", r->flags).num("core", r->core).arr("cores");
    for (const CrashRecord::Core &core : r->cores) {
        j.obj().str("task", core.task).num("pc", core.pc).arr("calls");
        for (int i = 0; i < CrashRecord::kCalls && core.calls[i]; i++) {
            j.num(core.calls[i]);
        }
        j.end_arr().end_obj();
    }
    j.end_arr().end_obj();
}

}  // namespace health
