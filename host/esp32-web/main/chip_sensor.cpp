/*
 * chip_sensor.cpp
 * Description: takes the place of temp_sensor_get_raw_value() of ESP-IDF, with a time limit
 * Status: complete, not yet run on the boards
 * Required: ESP-IDF 5.4.0 on an ESP32-S3, and in CMakeLists.txt
 *           -Wl,--wrap=temp_sensor_get_raw_value and -Wl,--wrap=temp_sensor_sync_tsens_idx
 *
 * ESP-IDF 5.4.0 waits in components/hal/esp32s3/include/hal/temperature_sensor_ll.h:100 for the bit
 * tsens_ready, without a limit, with the interrupts off and rtc_spinlock taken. If the bit stays
 * off, the interrupt watchdog restarts the board after 300 ms. Reported for the ESP32-S3 in
 * github.com/espressif/esp-idf/issues/18320 and /18392, neither with a cause or a fix. The register
 * dump in 18392 has the sensor powered and asked, the bit off, and the CPU going round in the loop,
 * so a limit gets out of there. In 18320 a limit did not help its author. His was 8 million cycles
 * for each wait, 33 ms at 240 MHz, and it went back to the sensor with every call. This one waits
 * for 1 ms at most and then leaves the sensor alone for a while, close to the stored value that did
 * help him. What neither would survive is a register that does not answer at all.
 *
 * The Wi-Fi library asks through phy_get_tsens_value() once a second, to correct its transmitter
 * for the temperature. An old value makes that a little less exact. The driver behind the Stats
 * page asks here too. tools/check_wraps.py stops the build if anything still gets to the function
 * of ESP-IDF. The rest is as in components/esp_hw_support/sar_periph_ctrl_common.c: the lock, the
 * sum, when the range changes and the 300 us after it.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Parts of this file follow components/esp_hw_support/sar_periph_ctrl_common.c of ESP-IDF 5.4.0,
 * whose own lines are:
 *
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "chip_sensor.h"

#include "esp_cpu.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "hal/temperature_sensor_ll.h"
#include "soc/temperature_sensor_periph.h"

extern portMUX_TYPE rtc_spinlock;

namespace {

constexpr uint32_t kLimitUs = 1000;  // the slowest answer that came is in figures(), so this can be checked

uint32_t g_longest = 0;  // CPU cycles
#ifdef QSID_FAULT_TEST
volatile bool g_withhold = false;
#endif

struct Chip {
    bool measure(int range, int &degrees)
    {
        SENS.sar_tctrl.tsens_dump_out = 1;
        uint32_t took = 0;
        const bool ready = wait_for(
            [] {
#ifdef QSID_FAULT_TEST
                if (g_withhold) {
                    return false;
                }
#endif
                return SENS.sar_tctrl.tsens_ready != 0;
            },
            [] { return static_cast<uint32_t>(esp_cpu_get_cycle_count()); }, kLimitUs * esp_rom_get_cpu_ticks_per_us(), took);
        SENS.sar_tctrl.tsens_dump_out = 0;
        if (!ready) {
            return false;
        }
        if (took > g_longest) {
            g_longest = took;
        }
        const uint32_t raw = HAL_FORCE_READ_U32_REG_FIELD(SENS.sar_tctrl, tsens_out);
        degrees = static_cast<int>(TEMPERATURE_SENSOR_LL_ADC_FACTOR * raw -
                                   TEMPERATURE_SENSOR_LL_DAC_FACTOR * temperature_sensor_attributes[range].offset -
                                   TEMPERATURE_SENSOR_LL_OFFSET_FACTOR);
        return true;
    }
    void use(int range)
    {
        temperature_sensor_ll_set_range(temperature_sensor_attributes[range].reg_val);
        esp_rom_delay_us(300);
    }
    int low(int range) { return temperature_sensor_attributes[range].range_min; }
    int high(int range) { return temperature_sensor_attributes[range].range_max; }
};

SensorReader<Chip> g_reader;  // with rtc_spinlock held

}  // namespace

extern "C" int16_t __wrap_temp_sensor_get_raw_value(bool *range_changed)
{
    Chip chip;
    portENTER_CRITICAL(&rtc_spinlock);
    const int degrees = g_reader.read(chip, range_changed);
    portEXIT_CRITICAL(&rtc_spinlock);
    return static_cast<int16_t>(degrees);
}

extern "C" void __wrap_temp_sensor_sync_tsens_idx(int range) { g_reader.range_is(range); }

namespace chip_sensor {

Figures figures()
{
    portENTER_CRITICAL(&rtc_spinlock);
    const Figures f = {g_reader.missed(), g_longest / esp_rom_get_cpu_ticks_per_us(), g_reader.stale()};
    portEXIT_CRITICAL(&rtc_spinlock);
    return f;
}

#ifdef QSID_FAULT_TEST
void withhold(bool on) { g_withhold = on; }
#endif

}  // namespace chip_sensor
