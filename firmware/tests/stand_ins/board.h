// board.h
// The calls that the firmware makes to the pico-sdk and TinyUSB, played by
// test_firmware.cpp. run.py puts this file in the place of every SDK header.
// Status: complete for firmware/tests
// Required libraries: none
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>

using uint = unsigned int;

#define PICO_COPY_TO_RAM 1
#define count_of(array) (sizeof(array) / sizeof((array)[0]))
#define __printflike(format, arguments)

// Processor and timer
uint32_t save_and_disable_interrupts();
inline void restore_interrupts(uint32_t) {}
uint get_core_num();
void tight_loop_contents();
void __wfe();
inline void __sev() {}
uint32_t time_us_32();
uint64_t time_us_64();
void busy_wait_ms(uint32_t milliseconds);
inline uint64_t make_timeout_time_us(uint64_t microseconds) { return time_us_64() + microseconds; }
bool best_effort_wfe_or_timeout(uint64_t until);
void multicore_launch_core1_with_stack(void (*entry)(), uint32_t* stack, size_t size);

// Clocks and voltage
constexpr int clk_sys = 0;
constexpr int VREG_VOLTAGE_1_30 = 0;
inline uint32_t clock_get_hz(int) { return 150'000'000; }
inline bool set_sys_clock_hz(uint32_t, bool) { return true; }
inline void vreg_set_voltage(int) {}

// The converter. Every look at its registers goes through fake_adc(), which lets time do its
// work on them.
struct AdcRegisters {
    uint32_t cs, result;
};
AdcRegisters* fake_adc();
#define adc_hw fake_adc()
enum : uint32_t { ADC_CS_EN_BITS = 1, ADC_CS_TS_EN_BITS = 2, ADC_CS_START_ONCE_BITS = 4, ADC_CS_READY_BITS = 0x100 };
enum { ADC_TEMPERATURE_CHANNEL_NUM = 4 };
void adc_init();
void adc_set_temp_sensor_enabled(bool enable);
void adc_select_input(uint input);
inline uint8_t rp2350_chip_version() { return 2; }

// Watchdog and boot ROM
struct WatchdogRegisters {
    uint32_t scratch[8];
};
extern WatchdogRegisters fake_watchdog;
#define watchdog_hw (&fake_watchdog)
bool watchdog_caused_reboot();
bool watchdog_enable_caused_reboot();
void watchdog_reboot(uint32_t pc, uint32_t sp, uint32_t delay_ms);
inline void watchdog_enable(uint32_t, bool) {}
inline void watchdog_update() {}
inline void watchdog_disable() {}
inline void rom_reset_usb_boot(uint32_t, uint32_t) {}

// Pins
enum { GPIO_FUNC_UART = 2 };
enum { GPIO_DRIVE_STRENGTH_2MA = 0 };
constexpr bool GPIO_OUT = true;
void gpio_set_function(uint pin, int function);
void gpio_pull_up(uint pin);
void gpio_init(uint pin);
void gpio_set_dir(uint pin, bool out);
void gpio_put(uint pin, bool high);
inline void gpio_set_drive_strength(uint, int) {}

// UART and its interrupt
struct FakeDataRegister {
    operator uint32_t() const;        // takes a byte that the host has sent
    void operator=(uint32_t value) const;  // sends one to the host
};
struct UartRegisters {
    FakeDataRegister dr;
    uint32_t imsc, ifls;
};
struct uart_inst_t {
    UartRegisters registers;
};
extern uart_inst_t fake_uart;
#define uart0 (&fake_uart)
enum { UART0_IRQ = 33, PICO_HIGHEST_IRQ_PRIORITY = 0 };
enum : uint32_t {
    UART_UARTIMSC_RXIM_BITS = 0x10, UART_UARTIMSC_TXIM_BITS = 0x20, UART_UARTIMSC_RTIM_BITS = 0x40,
    UART_UARTDR_FE_BITS = 0x100, UART_UARTDR_PE_BITS = 0x200, UART_UARTDR_BE_BITS = 0x400,
    UART_UARTDR_OE_BITS = 0x800,
    UART_UARTIFLS_TXIFLSEL_LSB = 0, UART_UARTIFLS_RXIFLSEL_LSB = 3
};
inline UartRegisters* uart_get_hw(uart_inst_t* uart) { return &uart->registers; }
inline uint uart_init(uart_inst_t*, uint baud) { return baud; }
bool uart_is_readable(uart_inst_t* uart);
inline bool uart_is_writable(uart_inst_t*) { return true; }
inline void hw_set_bits(uint32_t* word, uint32_t bits) { *word |= bits; }
inline void hw_clear_bits(uint32_t* word, uint32_t bits) { *word &= ~bits; }
void irq_set_exclusive_handler(uint number, void (*handler)());
inline void irq_set_priority(uint, uint8_t) {}
inline void irq_set_enabled(uint, bool) {}

// The console's own text: fails the test if it does not fit the buffer.
int checked_vsnprintf(char* buffer, size_t size, const char* format, va_list arguments);
#define vsnprintf checked_vsnprintf

// USB serial
struct stdio_driver_t {
    void (*out_chars)(const char* text, int length);
    int (*in_chars)(char* text, int length);
};
extern stdio_driver_t stdio_usb;
inline bool stdio_usb_init() { return true; }
bool stdio_usb_connected();
inline uint32_t tud_cdc_write_available() { return 64; }
