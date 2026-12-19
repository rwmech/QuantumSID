// status_led.cpp
// WS2812 status LED on its own PIO block, so that it cannot disturb the audio.
// Status: complete, not yet run on hardware
// Required libraries: pico-sdk 2.1.1 (hardware_pio, hardware_timer)
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include "status_led.h"

#include "board_config.h"
#include "hardware/clocks.h"
#include "hardware/pio.h"
#include "hardware/timer.h"
#include "pio_programs.h"

namespace status_led {
namespace {

const PIO kPio = pio1;
constexpr uint kSm = 0;
constexpr uint32_t kUpdateUs = 20'000;
constexpr uint32_t kBitRate = 800'000;

// Full brightness of this LED hurts the eyes. 255 is full.
constexpr uint32_t kIdleBlue = 6;
constexpr uint32_t kPlayingMax = 48;
constexpr uint32_t kErrorRed = 64;

struct Colour {
    uint32_t red, green, blue;
};

uint32_t last_update_us;
uint32_t error_start_ms;
uint32_t error_length_ms;
uint32_t test_start_ms;
bool testing;

uint32_t now_ms() { return static_cast<uint32_t>(time_us_64() / 1000); }

void send(Colour c) {
    const uint32_t first = board::kLedOrderIsRgb ? c.red : c.green;
    const uint32_t second = board::kLedOrderIsRgb ? c.green : c.red;
    // The LED takes 24 bits, first byte first; the PIO sends from the top bit down.
    pio_sm_put(kPio, kSm, first << 24 | second << 16 | c.blue << 8);
}

// Squared, because the eye sees the lower levels as brighter than they are.
uint32_t brightness(uint8_t level) { return uint32_t{level} * level * kPlayingMax / (255 * 255); }

}  // namespace

void init() {
    const uint offset = pio_add_program(kPio, &kWs2812Program);
    pio_sm_claim(kPio, kSm);
    pio_gpio_init(kPio, board::kPinLed);
    pio_sm_set_consecutive_pindirs(kPio, kSm, board::kPinLed, 1, true);
    pio_sm_config config = pio_get_default_sm_config();
    sm_config_set_wrap(&config, offset, offset + kWs2812Program.length - 1u);
    sm_config_set_sideset(&config, kWs2812SideSetBits, false, false);
    sm_config_set_sideset_pins(&config, board::kPinLed);
    sm_config_set_out_shift(&config, false, true, 24);
    sm_config_set_fifo_join(&config, PIO_FIFO_JOIN_TX);
    const uint32_t divider = static_cast<uint32_t>(
        uint64_t{clock_get_hz(clk_sys)} * 256 / (kBitRate * kWs2812CyclesPerBit));
    sm_config_set_clkdiv_int_frac8(&config, divider >> 8, static_cast<uint8_t>(divider & 0xff));
    pio_sm_init(kPio, kSm, offset, &config);
    pio_sm_set_enabled(kPio, kSm, true);
}

void update(bool active, const uint8_t levels[3]) {
    const uint32_t now_us = time_us_32();
    if (now_us - last_update_us < kUpdateUs) return;  // also gives the LED its reset gap
    last_update_us = now_us;

    const uint32_t ms = now_ms();
    if (testing) {
        const uint32_t phase = (ms - test_start_ms) / 1000;
        if (phase < 3) {
            send({phase == 0 ? kErrorRed : 0, phase == 1 ? kErrorRed : 0, phase == 2 ? kErrorRed : 0});
            return;
        }
        testing = false;
    }
    if (error_length_ms != 0) {
        if (ms - error_start_ms < error_length_ms) {
            send({kErrorRed, 0, 0});
            return;
        }
        error_length_ms = 0;
    }
    if (!active) {
        send({0, 0, kIdleBlue});
        return;
    }
    // Voice 1 green, voice 2 blue, voice 3 amber. No voice gives red by itself:
    // red is for errors.
    const uint32_t amber = brightness(levels[2]);
    send({amber, brightness(levels[0]) + amber / 2, brightness(levels[1]) + kIdleBlue / 3});
}

void show_error(uint32_t milliseconds) {
    error_start_ms = now_ms();
    error_length_ms = milliseconds;
}

void start_colour_test() {
    test_start_ms = now_ms();
    testing = true;
}

void show_fault() {
    pio_sm_clear_fifos(kPio, kSm);
    send({kErrorRed, 0, 0});
}

}  // namespace status_led
