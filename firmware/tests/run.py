# run.py
# Builds and runs the PC tests of the firmware, then plants the bug that each one
# is for and checks that it goes red.
# Usage, from any folder: python firmware/tests/run.py [--cxx path/to/g++]
# Status: complete
# Required libraries: Python 3.7; any C++17 compiler that takes GCC's options and has threads
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import glob
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
FIRMWARE = os.path.dirname(HERE)
ROOT = os.path.dirname(FIRMWARE)
WORK = os.path.join(FIRMWARE, "build", "tests")
TESTS = ["core1_crash", "core0_crash", "overload", "stopwatch", "names", "start", "console", "sound_off",
         "unpacking", "endless", "too_slow", "board", "cold", "no_sensor", "after_a_crash"]
# The firmware as it is, except for what drives the hardware: audio_out.cpp,
# board_info.cpp, fault_handlers.cpp and status_led.cpp.
SOURCES = ["audio_core.cpp", "console.cpp", "fault.cpp", "host_link.cpp", "main.cpp", "sound_names.cpp",
           "temperature.cpp", "test_tone.cpp"]
# The SDK headers they include. Each becomes a file that includes stand_ins/board.h.
SDK_HEADERS = ["hardware/adc.h", "hardware/clocks.h", "hardware/gpio.h", "hardware/irq.h", "hardware/sync.h", "hardware/timer.h",
               "hardware/uart.h", "hardware/vreg.h", "hardware/watchdog.h", "pico/bootrom.h",
               "pico/multicore.h", "pico/platform.h", "pico/stdio/driver.h", "pico/stdio_usb.h", "pico/time.h",
               "tusb.h"]
CLAIM = "if (claimed.exchange(true, std::memory_order_acq_rel)) wait_for_reset();"
PULL_UP = "    gpio_pull_up(board::kPinUartRx);\n"
RUN_COMMAND = "const uint32_t start = time_us_32();\n    engine::command(command->type,"


def not_during_init(command):
    """The bug that this command is lost while a tune's init routine runs."""
    return RUN_COMMAND.replace("engine::command(", "if (command->type != qsid::%s || engine::tune_init_done()) "
                               "engine::command(" % command)


# Test, file, the text that is there, and the bug to put in its place.
BUGS = [
    ("core1_crash", "fault.cpp", CLAIM, "claimed.store(true);"),
    ("core0_crash", "fault.cpp", CLAIM, "claimed.store(true);"),
    ("core1_crash", "fault.cpp", "get_core_num() << 4", "0u << 4"),
    ("core1_crash", "fault.cpp", "return claimed.load(std::memory_order_acquire);", "return false;"),
    ("overload", "overload_guard.h", "late_for_us_ = 0;\n            return false;", "return false;"),
    ("overload", "overload_guard.h", "std::min(work_us - block_us_, slack_us_), slack_us_)", "0u, slack_us_)"),
    ("stopwatch", "stopwatch.h", "if (count != most_) {", "if (true) {"),
    ("names", "sound_names.cpp", "number > 127", "number > 255"),
    ("names", "sound_names.cpp", "lower(text[length]) == lower(name[length])", "text[length] == name[length]"),
    ("start", "host_link.cpp", PULL_UP, ""),
    ("start", "host_link.cpp", PULL_UP + "    true_baud = uart_init(kUart, qsid::kUartBaud);\n"
     "    gpio_set_function(board::kPinUartTx, GPIO_FUNC_UART);\n"
     "    gpio_set_function(board::kPinUartRx, GPIO_FUNC_UART);\n",
     "    gpio_set_function(board::kPinUartRx, GPIO_FUNC_UART);\n" + PULL_UP),
    ("start", "host_link.cpp", "    if (!noise_ended) to_send.put(0);\n", ""),
    ("console", "console.cpp", "if (!sent) print(kQueueFull);", 'if (!sent) print("The sound engine is not running.\\n");'),
    ("console", "main.cpp", "if (file_rejected) console::show_refused_file(message->file_fault);", ""),
    ("console", "audio_core.cpp", "return refused ? engine::file_fault() : qsid::FILE_OK;",
     "return refused ? qsid::FILE_DAMAGED : qsid::FILE_OK;"),
    ("console", "audio_core.cpp", "return refused ? engine::file_fault() : qsid::FILE_OK;",
     "return engine::file_fault();"),
    ("console", "audio_core.cpp", "result == qsid::RES_BAD_VALUE) return qsid::FILE_BAD_SIZE;",
     "result == qsid::RES_BAD_VALUE) return engine::file_fault();"),
    ("console", "console.cpp", "ByteRing<4096> text;", "ByteRing<512> text;"),
    ("console", "console.cpp", "\"preset 0-%-4u choose the keyboard sound\\n\", qsid::kInstrumentSlots - 1u);",
     "\"preset 0-31   choose the keyboard sound\\n\");"),
    ("console", "console.cpp", "number(argument, 0, qsid::kInstrumentSlots - 1, value)", "number(argument, 0, 31, value)"),
    ("console", "console.cpp", "for one second each\\n\");\n    print(\"break NAME", "for one second each\\n\"\n          \"break NAME"),
    ("sound_off", "audio_core.cpp", "if (!launched) return {0, sizeof stack};", ""),
    ("sound_off", "host_link.cpp", "gpio_set_dir(board::kPinBusy, GPIO_OUT);", ""),
    ("sound_off", "host_link.cpp", "gpio_set_dir(board::kPinBusy, GPIO_OUT);",
     "gpio_set_dir(board::kPinBusy, GPIO_OUT);\n    gpio_put(board::kPinBusy, true);"),
    ("sound_off", "host_link.cpp", "gpio_init(board::kPinBusy);", ""),
    ("sound_off", "main.cpp", "if (fault::safe_mode()) audio_core::answer_without_engine();", ""),
    ("sound_off", "audio_core.cpp", "if (command->type == qsid::CMD_HELLO) {", "if (false) {"),
    ("sound_off", "audio_core.cpp", "        if (qsid::command_has_reply(command->type)) {", "        if (true) {"),
    ("names", "sound_names.cpp", "if (whole_name) break;", "break;"),
    ("board", "host_link.cpp", "if (frame.type == qsid::CMD_BOARD) {", "if (false) {"),
    ("board", "host_link.cpp", "if (question.len != 0) {", "if (false) {"),
    ("board", "host_link.cpp", "own_reply.seq = question.seq;", "own_reply.seq = 0;"),
    ("board", "host_link.cpp", "audio_core::render_timing().worst * 1000 / audio_core::kBlockUs",
     "audio_core::render_timing().worst * 100 / audio_core::kBlockUs"),
    ("board", "temperature.cpp", "time_us_32() - started_us < kEveryUs", "false"),
    ("board", "temperature.cpp", "* 10 / 1721", "/ 1721"),
    ("board", "temperature.cpp", "    adc_select_input(ADC_TEMPERATURE_CHANNEL_NUM);\n", ""),
    ("board", "temperature.cpp", "    if (settling) {", "    if (false) {"),
    ("board", "main.cpp", "        temperature::poll();\n", ""),
    ("cold", "temperature.cpp", "270 - (microvolts - 706'000)", "270 + (microvolts - 706'000)"),
    ("cold", "console.cpp", 'celsius_x10 < 0 ? "-" : ""', '""'),
    ("no_sensor", "temperature.cpp", "if (!(adc_hw->cs & ADC_CS_READY_BITS)) return;", "while (!(adc_hw->cs & ADC_CS_READY_BITS)) tight_loop_contents();"),
    ("no_sensor", "console.cpp", "if (celsius_x10 != qsid::kNoTemperature) {", "if (true) {"),
    ("after_a_crash", "host_link.cpp", "static_cast<uint8_t>(fault::last_reset().cause);", "0;"),
    ("sound_off", "host_link.cpp", "if (frame.type == qsid::CMD_BOARD) {", "if (frame.type == qsid::CMD_BOARD && !fault::safe_mode()) {"),
    ("unpacking", "tune_watch.h", "qsid::engine::tune_init_done()", "qsid::engine::light(0) != 0"),
    ("unpacking", "tune_watch.h", "guard_.reset();  // what", "// what"),
    ("unpacking", "audio_core.cpp", "qsid::RES_OK) tune_watch.tune_started();", "qsid::RES_OK) {}"),
    ("endless", "tune_watch.h", "kInitLimitUs = 20'000'000", "kInitLimitUs = 1'000'000"),
    ("endless", "tune_watch.h", "return guard_.add(work_us, init_done_ ? kPlayLimitUs : kInitLimitUs);",
     "return init_done_ && guard_.add(work_us, kPlayLimitUs);"),
    ("endless", "tune_watch.h", "init_done_ = false;\n        guard_.reset();", "init_done_ = false;"),
    ("endless", "audio_core.cpp", "gpio_put(board::kPinBusy, engine::busy());", ""),
    ("endless", "audio_core.cpp", RUN_COMMAND, not_during_init("CMD_STOP")),
    ("endless", "audio_core.cpp", RUN_COMMAND, not_during_init("CMD_PANIC")),
    ("endless", "audio_core.cpp", RUN_COMMAND, not_during_init("CMD_MIDI")),
    ("endless", "console.cpp", "audio_core::set_tone(false);\n        sweeping = key_down = false;\n        send(qsid::CMD_PANIC, {});",
     "audio_core::set_tone(false);\n        sweeping = key_down = false;"),
    ("too_slow", "tune_watch.h", "init_done_ ? kPlayLimitUs : kInitLimitUs", "kInitLimitUs"),
    ("too_slow", "tune_watch.h", "qsid::engine::tune_init_done()", "qsid::engine::light(0) != 0"),
    ("too_slow", "tune_watch.h", "if (!qsid::engine::busy()) return false;", ""),
]


class Builder:
    def __init__(self, cxx):
        self.cxx = cxx
        shutil.rmtree(WORK, ignore_errors=True)
        self.sdk = os.path.join(WORK, "sdk")
        for name in SDK_HEADERS:
            path = os.path.join(self.sdk, name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "w", encoding="utf-8") as header:
                header.write('#pragma once\n#include "board.h"\n')
        self.good = os.path.join(WORK, "good")
        self.copy(self.good)
        engine = []
        for pattern in ("common/*.cpp", "engine/*.cpp", "third_party/resid16/*.cc"):
            engine += sorted(glob.glob(os.path.join(ROOT, pattern)))
        self.engine = self.compile(os.path.join(WORK, "engine"), engine, ["-O2", "-w"])
        self.objects = self.firmware(self.good, SOURCES + ["test_firmware.cpp"])

    def copy(self, folder, change=None):
        """Puts the sources in a folder, with one bug in them if asked."""
        os.makedirs(folder)
        for path in glob.glob(os.path.join(FIRMWARE, "src", "*.h")) + [
                os.path.join(FIRMWARE, "src", name) for name in SOURCES] + [
                os.path.join(HERE, "test_firmware.cpp")]:
            name = os.path.basename(path)
            with open(path, encoding="utf-8") as source:
                text = source.read()
            if change and change[0] == name:
                if text.count(change[1]) != 1:
                    sys.exit("run: %s no longer has '%s' once: update BUGS" % (name, change[1]))
                text = text.replace(change[1], change[2])
            with open(os.path.join(folder, name), "w", encoding="utf-8") as copy:
                copy.write(text)

    def run(self, command, folder):
        # Compilers put their own temporary files there too.
        return subprocess.Popen(command, env=dict(os.environ, TMP=folder, TEMP=folder, TMPDIR=folder))

    def compile(self, folder, paths, options):
        os.makedirs(folder, exist_ok=True)
        includes = ["-I" + path for path in (folder, self.sdk, os.path.join(HERE, "stand_ins"),
                                             os.path.join(ROOT, "common"), os.path.join(ROOT, "engine"))]
        includes += ["-isystem", os.path.join(ROOT, "third_party", "resid16")]
        objects = {os.path.basename(path): os.path.join(folder, os.path.basename(path) + ".o") for path in paths}
        jobs = []
        for path in paths:
            name = os.path.basename(path)
            extra = ["-Dmain=firmware_main"] if name == "main.cpp" else []
            jobs.append(self.run([self.cxx, "-std=c++17", "-c", path, "-o", objects[name]] + options + extra
                                 + includes, folder))
        if any([job.wait() for job in jobs]):
            sys.exit("run: the tests do not build")
        return objects

    def firmware(self, folder, names, warnings=("-Wall", "-Wextra", "-Wno-format", "-Wno-narrowing")):
        # The two exceptions: uint32_t is unsigned long on the board and not on a PC.
        return self.compile(folder, [os.path.join(folder, name) for name in names],
                            ["-O1", "-g"] + list(warnings))

    def link(self, folder, objects):
        program = os.path.join(folder, "test.exe")
        command = [self.cxx, "-static", "-pthread", "-o", program]
        if self.run(command + sorted(objects.values()) + sorted(self.engine.values()), folder).wait():
            sys.exit("run: the tests do not link")
        return program

    def with_bug(self, number, change):
        folder = os.path.join(WORK, "bug%d" % number)
        self.copy(folder, change)
        # A bug in a header can be in every object.
        names = [change[0]] if change[0].endswith(".cpp") else list(self.objects)
        return self.link(folder, dict(self.objects, **self.firmware(folder, names, ["-w"])))


def main():
    cxx = "g++"
    if "--cxx" in sys.argv:
        cxx = sys.argv[sys.argv.index("--cxx") + 1]
    builder = Builder(cxx)
    program = builder.link(builder.good, builder.objects)
    for test in TESTS:
        if subprocess.run([program, test]).returncode:
            sys.exit("run: %s failed" % test)
    for number, (test, *change) in enumerate(BUGS):
        try:
            result = subprocess.run([builder.with_bug(number, change), test], stdout=subprocess.PIPE,
                                    universal_newlines=True, timeout=120)
        except subprocess.TimeoutExpired:
            sys.exit("run: %s hangs with '%s' in place of '%s'" % (test, change[2], change[1]))
        if result.returncode != 1:
            sys.exit("run: %s does not notice '%s' in place of '%s'" % (test, change[2], change[1]))
        print("run: bug %2d in %-16s %s" % (number, change[0], result.stdout.split("\n")[0]))
    print("run: %d tests pass, %d planted bugs noticed" % (len(TESTS), len(BUGS)))


if __name__ == "__main__":
    main()
