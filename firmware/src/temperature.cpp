// temperature.cpp
// Reads the sensor in the RP2350, see temperature.h.
// Status: complete, not yet run on hardware
// Required libraries: pico-sdk 2.1.1 (hardware_adc, hardware_timer), common/
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The sensor is input 4 of the converter on the RP2350A, which the board file names, and
// ADC_TEMPERATURE_CHANNEL_NUM in the SDK. The voltage falls by 1.721 mV for each degree:
// T = 27 - (V - 0.706) / 0.001721, from hardware/adc.h. The converter measures against the
// 3.3 V supply, so a supply that is 1% off moves the reading by 4 degrees.

#include "temperature.h"

#include "hardware/adc.h"
#include "hardware/timer.h"
#include "qsid_protocol.h"

namespace temperature {
namespace {

constexpr uint32_t kEveryUs = 1'000'000;
constexpr uint32_t kSamples = 16;  // one step of the converter is half a degree
constexpr int16_t kLowest = -400;  // beyond these it is not a temperature
constexpr int16_t kHighest = 1250;

uint32_t started_us;
uint32_t sum;
uint32_t count;
bool settling = true;  // the first sample after the sensor is switched on is not used
bool converting;
int16_t latest = qsid::kNoTemperature;

int16_t from_sum(uint32_t of_samples) {
    const int64_t microvolts = int64_t{of_samples} * 3'300'000 / (4096 * kSamples);
    const int64_t tenths = 270 - (microvolts - 706'000) * 10 / 1721;
    return tenths < kLowest || tenths > kHighest ? qsid::kNoTemperature : static_cast<int16_t>(tenths);
}

void convert() {
    hw_set_bits(&adc_hw->cs, ADC_CS_START_ONCE_BITS);
    converting = true;
}

}  // namespace

void init() {
    adc_init();
    adc_set_temp_sensor_enabled(true);
    adc_select_input(ADC_TEMPERATURE_CHANNEL_NUM);
    started_us = time_us_32() - kEveryUs;
}

void poll() {
    if (!converting) {
        if (time_us_32() - started_us < kEveryUs) return;
        started_us = time_us_32();
        sum = count = 0;
        convert();
        return;
    }
    if (!(adc_hw->cs & ADC_CS_READY_BITS)) return;  // takes 2 us
    converting = false;
    if (settling) {
        settling = false;
    } else {
        sum += adc_hw->result;
        ++count;
    }
    if (count < kSamples) {
        convert();
    } else {
        latest = from_sum(sum);
    }
}

int16_t celsius_x10() { return latest; }

}  // namespace temperature
