// host_link.cpp
// UART link to the ESP32, see host_link.h.
// Status: complete, first run on hardware 2026-12-19
// Required libraries: pico-sdk 2.1.1 (hardware_uart, hardware_irq)
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The ESP32 may be off, missing, or reset in the middle of a frame. None of that
// is an error here: a cut-off frame is dropped and counted, and the link goes on.

#include "host_link.h"

#include <algorithm>

#include "board_config.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/sync.h"
#include "hardware/timer.h"
#include "hardware/uart.h"
#include "qsid_frame.h"
#include "spsc_queue.h"

namespace host_link {
namespace {

uart_inst_t* const kUart = uart0;

// 16 KB holds 160 ms at full rate. Core 0 empties it every few microseconds, so
// this is slack for a 64 KB upload sent without waiting for replies.
ByteRing<16384> received;
ByteRing<1024> to_send;

// A frame takes 2.5 ms at most. If the line goes quiet for this long inside one,
// the host was reset, and the next byte starts a new frame.
constexpr uint32_t kCutOffUs = 50'000;

qsid::FrameDecoder decoder;
bool inside_frame;
uint32_t last_byte_us;
uint32_t cut_off_frames;
uint32_t true_baud;
volatile uint32_t line_error_count;
volatile uint32_t lost_byte_count;

// Interrupt, or core 0 with interrupts off.
void fill_transmitter() {
    uint8_t value;
    while (uart_is_writable(kUart) && to_send.get(value)) uart_get_hw(kUart)->dr = value;
    // The transmit interrupt fires when a full FIFO runs down, so it is wanted
    // only while there is more to send.
    if (to_send.used() != 0) {
        hw_set_bits(&uart_get_hw(kUart)->imsc, UART_UARTIMSC_TXIM_BITS);
    } else {
        hw_clear_bits(&uart_get_hw(kUart)->imsc, UART_UARTIMSC_TXIM_BITS);
    }
}

void uart_interrupt() {
    while (uart_is_readable(kUart)) {
        const uint32_t data = uart_get_hw(kUart)->dr;
        if (data & UART_UARTDR_OE_BITS) lost_byte_count = lost_byte_count + 1;
        if (data & (UART_UARTDR_FE_BITS | UART_UARTDR_BE_BITS | UART_UARTDR_PE_BITS)) {
            line_error_count = line_error_count + 1;  // the frame's CRC will fail
        } else if (!received.put(static_cast<uint8_t>(data))) {
            lost_byte_count = lost_byte_count + 1;
        }
    }
    fill_transmitter();
}

}  // namespace

void init() {
    // With the wire unplugged the line must read as idle, which is high. Erratum
    // RP2350-E9 makes the pull-down useless anyway. This comes first, or the UART
    // would see a low line, which is a break.
    gpio_pull_up(board::kPinUartRx);
    true_baud = uart_init(kUart, qsid::kUartBaud);
    gpio_set_function(board::kPinUartTx, GPIO_FUNC_UART);
    gpio_set_function(board::kPinUartRx, GPIO_FUNC_UART);
    // Less current into the ESP32's pin when that board has no power.
    gpio_set_drive_strength(board::kPinUartTx, GPIO_DRIVE_STRENGTH_2MA);

    // BUSY is low until core 1 raises it, also when that core is never started.
    gpio_init(board::kPinBusy);
    gpio_set_dir(board::kPinBusy, GPIO_OUT);
    gpio_set_drive_strength(board::kPinBusy, GPIO_DRIVE_STRENGTH_2MA);

    irq_set_exclusive_handler(UART0_IRQ, uart_interrupt);
    irq_set_priority(UART0_IRQ, PICO_HIGHEST_IRQ_PRIORITY);  // ahead of USB
    irq_set_enabled(UART0_IRQ, true);
    // Receive: at half full (16 bytes, so 160 us to spare) or after a short pause.
    // Transmit: at half empty.
    uart_get_hw(kUart)->ifls = 2u << UART_UARTIFLS_RXIFLSEL_LSB | 2u << UART_UARTIFLS_TXIFLSEL_LSB;
    uart_get_hw(kUart)->imsc = UART_UARTIMSC_RXIM_BITS | UART_UARTIMSC_RTIM_BITS;
}

void poll() {
    const uint32_t now = time_us_32();
    // With no free slot the bytes wait in the ring.
    while (audio_core::Message* slot = audio_core::command_slot()) {
        uint8_t value;
        if (!received.get(value)) {
            if (inside_frame && now - last_byte_us > kCutOffUs) {
                decoder.reset();
                inside_frame = false;
                ++cut_off_frames;
            }
            return;
        }
        last_byte_us = now;
        inside_frame = value != 0;
        if (!decoder.feed(value)) continue;
        const qsid::Frame& frame = decoder.frame();
        slot->port = audio_core::Port::uart;
        slot->type = frame.type;
        slot->seq = frame.seq;
        slot->length = frame.len;
        std::copy(frame.payload, frame.payload + frame.len, slot->payload);
        audio_core::send_command();
    }
}

bool send(const audio_core::Message& message) {
    uint8_t frame[qsid::kMaxEncodedFrame];
    if (to_send.space() < sizeof frame) return false;
    const size_t size = qsid::encode_frame(message.type, message.seq, message.payload, message.length,
                                           frame, sizeof frame);
    for (size_t i = 0; i < size; ++i) to_send.put(frame[i]);
    const uint32_t interrupts = save_and_disable_interrupts();
    fill_transmitter();
    restore_interrupts(interrupts);
    return true;
}

Counters counters() {
    return {true_baud, decoder.good(), decoder.dropped() + cut_off_frames, line_error_count, lost_byte_count};
}

}  // namespace host_link
