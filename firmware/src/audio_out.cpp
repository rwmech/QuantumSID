// audio_out.cpp
// I2S output to the MAX98357A through PIO and DMA. Modelled on pico_audio_i2s in
// pico-extras (BSD-3-Clause, Raspberry Pi (Trading) Ltd.).
// Status: complete, first run on hardware 2026-12-19
// Required libraries: pico-sdk 2.1.1 (hardware_pio, hardware_dma, hardware_irq)
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
//
// One DMA channel sends one block once, and its interrupt on the audio core starts
// the next. Nothing loops or chains, so an old block is never heard again:
// - The render loop is late or hangs, interrupts still run: the waiting blocks play
//   out, then the interrupt sends blocks of zeros. The clocks go on, the amp gets
//   digital silence, and every such block counts as an underrun.
// - The audio core hangs with interrupts off: the block in progress plays out, the
//   FIFO runs dry and the state machine stalls. The clocks stop with it, and no
//   more data reaches the amp.
// - A crash, or a hang that core 0 notices after a second, ends in kill().
// The joined FIFO holds 8 frames, so the interrupt has 181 us to do its work.

#include "audio_out.h"

#include <initializer_list>

#include "board_config.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/pio.h"
#include "hardware/sync.h"
#include "pio_programs.h"

namespace audio_out {
namespace {

using board::kBlockCount;
using board::kBlockFrames;

const PIO kPio = pio0;
constexpr uint kSm = 0;

uint32_t blocks[kBlockCount][kBlockFrames];
uint32_t silence[kBlockFrames];  // stays zero

// Counts of blocks committed and blocks fully played. Both run on the audio core:
// the first is written by the render loop, the second by the interrupt.
volatile uint32_t committed;
volatile uint32_t played;
volatile uint32_t underrun_count;
bool playing_block;
int dma_channel;

// PIO divider in 1/256 steps, as pico-extras works it out.
uint32_t divider_x256() {
    static_assert(kI2sCyclesPerFrame == 64);
    return clock_get_hz(clk_sys) * (256 / kI2sCyclesPerFrame) / board::kSampleRate;
}

void start_next() {
    const uint32_t* source = silence;
    playing_block = played != committed;
    if (playing_block) {
        source = blocks[played % kBlockCount];
    } else if (committed != 0) {  // before the first block, silence is normal
        underrun_count = underrun_count + 1;
    }
    dma_channel_transfer_from_buffer_now(static_cast<uint>(dma_channel), source, kBlockFrames);
}

void dma_done() {
    dma_hw->ints0 = 1u << dma_channel;
    if (playing_block) played = played + 1;
    start_next();
}

}  // namespace

uint32_t true_rate_x100() {
    return static_cast<uint32_t>(uint64_t{clock_get_hz(clk_sys)} * 256 * 100 /
                                 (uint64_t{divider_x256()} * kI2sCyclesPerFrame));
}

void init() {
    const uint offset = pio_add_program(kPio, &kI2sProgram);
    pio_sm_claim(kPio, kSm);

    pio_sm_config config = pio_get_default_sm_config();
    sm_config_set_wrap(&config, offset, offset + kI2sProgram.length - 1u);
    sm_config_set_sideset(&config, kI2sSideSetBits, false, false);
    sm_config_set_sideset_pins(&config, board::kPinI2sBclk);
    sm_config_set_out_pins(&config, board::kPinI2sDin, 1);
    sm_config_set_out_shift(&config, false, true, 32);  // left, autopull at 32 bits
    sm_config_set_fifo_join(&config, PIO_FIFO_JOIN_TX);
    const uint32_t divider = divider_x256();
    sm_config_set_clkdiv_int_frac8(&config, divider >> 8, static_cast<uint8_t>(divider & 0xff));
    pio_sm_init(kPio, kSm, offset + kI2sEntryPoint, &config);

    constexpr uint32_t kPins =
        1u << board::kPinI2sBclk | 1u << board::kPinI2sLrclk | 1u << board::kPinI2sDin;
    pio_sm_set_pins_with_mask(kPio, kSm, 0, kPins);
    pio_sm_set_pindirs_with_mask(kPio, kSm, kPins, kPins);
    pio_gpio_init(kPio, board::kPinI2sBclk);
    pio_gpio_init(kPio, board::kPinI2sLrclk);
    pio_gpio_init(kPio, board::kPinI2sDin);

    dma_channel = dma_claim_unused_channel(true);
    const uint channel = static_cast<uint>(dma_channel);
    dma_channel_config dma_config = dma_channel_get_default_config(channel);  // 32 bit, source counts up
    channel_config_set_dreq(&dma_config, pio_get_dreq(kPio, kSm, true));
    channel_config_set_high_priority(&dma_config, true);
    dma_channel_configure(channel, &dma_config, &kPio->txf[kSm], silence, 0, false);

    dma_channel_set_irq0_enabled(channel, true);
    irq_set_exclusive_handler(DMA_IRQ_0, dma_done);
    irq_set_priority(DMA_IRQ_0, PICO_HIGHEST_IRQ_PRIORITY);
    irq_set_enabled(DMA_IRQ_0, true);

    start_next();
    pio_sm_set_enabled(kPio, kSm, true);
}

uint32_t* acquire() {
    return committed - played == kBlockCount ? nullptr : blocks[committed % kBlockCount];
}

void commit() {
    __dmb();  // the samples must be in RAM before the interrupt can hand them to the DMA
    committed = committed + 1;
}

uint32_t underruns() { return underrun_count; }

void kill() {
    pio_sm_set_enabled(kPio, kSm, false);
    for (const uint pin : {board::kPinI2sBclk, board::kPinI2sLrclk, board::kPinI2sDin}) {
        gpio_init(pin);  // off the PIO, and low
        gpio_set_dir(pin, GPIO_OUT);
    }
}

}  // namespace audio_out
