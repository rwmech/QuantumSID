// test_firmware.cpp
// PC tests of the firmware without a board. The crash, overload and name tests call
// one part of it. The others run main() and the audio core's loop with the real
// engine, and talk to them over the UART and the USB console.
// Status: complete
// Required libraries: firmware/src, common/, engine/
// Copyright (C) 2026 Robert Mech
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <initializer_list>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "audio_core.h"
#include "audio_out.h"
#include "board.h"
#include "board_config.h"
#include "board_info.h"
#include "engine.h"
#include "fault.h"
#include "host_link.h"
#include "overload_guard.h"
#include "qsid_crc.h"
#include "qsid_frame.h"
#include "qsid_presets.h"
#include "qsid_protocol.h"
#include "sound_names.h"
#include "status_led.h"
#include "stopwatch.h"
#include "temperature.h"

int firmware_main();

// ---- The board ----

WatchdogRegisters fake_watchdog;
uart_inst_t fake_uart;

namespace {

int failures;
uint core;
int reds, kills, reboots;
std::function<void()> meanwhile;  // what the other core does while this one waits

struct Stopped {};  // thrown where the real code would never return

void expect(bool good, const char* what) {
    if (good) return;
    printf("FAILED: %s\n", what);
    ++failures;
}

void on_core(uint number, const std::function<void()>& work) {
    const uint before = core;
    core = number;
    try {
        work();
    } catch (const Stopped&) {
    }
    core = before;
}

// Runs a loop that never ends a piece at a time. Only one thread ever runs: go()
// lets the loop run until it calls pause().
class Loop {
public:
    void start(uint number, void (*entry)()) {
        std::thread([this, number, entry] {
            wait_for(true);
            on_core(number, entry);
            ended_ = true;
            hand_over(false);
        }).detach();
        started_ = true;
    }
    void go() {
        if (!started_ || ended_) return;
        hand_over(true);
        wait_for(false);
    }
    void pause() {
        hand_over(false);
        wait_for(true);
    }

private:
    void hand_over(bool to_loop) {
        std::lock_guard<std::mutex> lock(mutex_);
        loop_runs_ = to_loop;
        changed_.notify_all();
    }
    void wait_for(bool loop_runs) {
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait(lock, [this, loop_runs] { return loop_runs_ == loop_runs; });
    }
    std::mutex mutex_;
    std::condition_variable changed_;
    bool loop_runs_ = false;
    bool started_ = false;
    bool ended_ = false;  // the core waits for something that never comes
};
Loop loops[2];

uint64_t now_us;
uint32_t look_us;  // what a look at the clock takes, to give a piece of code a length
uint32_t block_cost_us = 500;  // what rendering one block is made to take
uint32_t audio_block[board::kBlockFrames];

// Input 4 at the voltage of 31.3 degrees, with a first sample that is wrong
struct {
    AdcRegisters registers;
    uint32_t code = 867;
    uint input;
    bool works = true;
    uint64_t ready_at;
    int conversions;
} converter;

std::deque<uint8_t> from_host;
std::vector<uint8_t> to_host;
void (*uart_handler)();
bool rx_pulled_up, rx_was_floating;

enum class Level { unknown, low, high };
struct {
    bool driven;
    Level level;
} busy_pin;
bool busy_is(Level level) { return busy_pin.driven && busy_pin.level == level; }

std::deque<char> typed;
std::string screen;

void show(const char* text, int length) { screen.append(text, static_cast<size_t>(length)); }
int read_typed(char* text, int length) {
    int count = 0;
    for (; count < length && !typed.empty(); ++count) {
        text[count] = typed.front();
        typed.pop_front();
    }
    return count;
}

}  // namespace

stdio_driver_t stdio_usb = {show, read_typed};
bool stdio_usb_connected() { return true; }

uint32_t save_and_disable_interrupts() { return 0; }
uint get_core_num() { return core; }
bool watchdog_caused_reboot() { return false; }
bool watchdog_enable_caused_reboot() { return false; }
void watchdog_reboot(uint32_t, uint32_t, uint32_t) { ++reboots; }
void tight_loop_contents() { throw Stopped{}; }
uint32_t time_us_32() { return static_cast<uint32_t>(now_us += look_us); }
uint64_t time_us_64() { return now_us; }
void __wfe() { loops[1].pause(); }
bool best_effort_wfe_or_timeout(uint64_t) {
    loops[0].pause();
    return false;
}
void busy_wait_ms(uint32_t) {
    if (!meanwhile) return;
    const std::function<void()> other = meanwhile;
    meanwhile = nullptr;
    other();
}
void multicore_launch_core1_with_stack(void (*entry)(), uint32_t* stack, size_t size) {
    for (size_t word = 1; word <= 3; ++word) stack[size / sizeof(uint32_t) - word] = 0;  // as the SDK does
    loops[1].start(1, entry);
}

void gpio_pull_up(uint pin) { rx_pulled_up = rx_pulled_up || pin == board::kPinUartRx; }
void gpio_init(uint pin) {
    if (pin == board::kPinBusy) busy_pin = {false, Level::low};  // as the SDK does
}
void gpio_set_dir(uint pin, bool out) {
    if (pin == board::kPinBusy) busy_pin.driven = out;
}
void gpio_put(uint pin, bool high) {
    if (pin == board::kPinBusy) busy_pin.level = high ? Level::high : Level::low;
}
void gpio_set_function(uint pin, int) {
    if (pin == board::kPinUartRx && !rx_pulled_up) rx_was_floating = true;
}
AdcRegisters* fake_adc() {
    AdcRegisters& r = converter.registers;
    if (r.cs & ADC_CS_START_ONCE_BITS) {
        r.cs &= ~(ADC_CS_START_ONCE_BITS | ADC_CS_READY_BITS);
        converter.ready_at = now_us + 2;
        ++converter.conversions;
        const bool sensor = converter.input == ADC_TEMPERATURE_CHANNEL_NUM && (r.cs & ADC_CS_TS_EN_BITS);
        r.result = !sensor ? 0 : converter.conversions == 1 ? 4000 : converter.code;
    }
    if (converter.works && now_us >= converter.ready_at) r.cs |= ADC_CS_READY_BITS;
    return &r;
}
void adc_init() { converter.registers.cs = ADC_CS_EN_BITS | ADC_CS_READY_BITS; }
void adc_set_temp_sensor_enabled(bool enable) {
    if (enable) converter.registers.cs |= ADC_CS_TS_EN_BITS;
}
void adc_select_input(uint input) { converter.input = input; }

void irq_set_exclusive_handler(uint, void (*handler)()) { uart_handler = handler; }
bool uart_is_readable(uart_inst_t*) { return !from_host.empty(); }
FakeDataRegister::operator uint32_t() const {
    const uint32_t value = from_host.front();
    from_host.pop_front();
    return value;
}
void FakeDataRegister::operator=(uint32_t value) const { to_host.push_back(static_cast<uint8_t>(value)); }

namespace audio_out {
uint32_t true_rate_x100() { return 4410143; }
void init() {}
uint32_t* acquire() {
    loops[1].pause();  // so each go() is one block, and a command if one waits
    return audio_block;
}
void commit() { now_us += block_cost_us; }
uint32_t underruns() { return 0; }
void kill() { ++kills; }
}  // namespace audio_out
namespace status_led {
void init() {}
void update(bool, const uint8_t*) {}
void show_error(uint32_t) {}
void start_colour_test() {}
void show_fault() { ++reds; }
}  // namespace status_led
namespace board_info {
void init() {}
uint32_t flash_id() { return 0xef4015; }
uint32_t flash_bytes() { return 2 * 1024 * 1024; }
StackUse stack_use() { return {100, 4096}; }
}  // namespace board_info
void fault::break_here(Breakage) {}

#undef vsnprintf
int checked_vsnprintf(char* buffer, size_t size, const char* format, va_list arguments) {
    const int length = vsnprintf(buffer, size, format, arguments);
    if (length < 0 || static_cast<size_t>(length) >= size) {
        printf("FAILED: %d characters do not fit print(): %.30s...\n", length, buffer);
        ++failures;
    }
    return length;
}

namespace {

// ---- Fault path ----

// One of these per run of the program: the note is taken once, until a reset.
void crash_then_hang(uint first, uint second) {
    expect(!fault::stopping(), "nothing has stopped at first");
    meanwhile = [second] {
        expect(fault::stopping(), "the other core can see that this one has stopped");
        // What core 0 did before the fix: it took the silence for a hang.
        on_core(second, [] { fault::stop(fault::Cause::audio_hang, 0); });
    };
    on_core(first, [] { fault::stop(fault::Cause::crash, 0x20001234); });
    expect(meanwhile == nullptr, "the second core had its turn");
    expect(kills == 1, "the output is silenced once");
    expect(reboots == 1, "only the first core restarts the module");
    expect(reds > 1, "red is sent again, in case core 0 was sending a colour");

    fault::init();  // the next start
    const fault::Report& report = fault::last_reset();
    expect(report.cause == fault::Cause::crash, "the note still says crash");
    expect(report.core == first, "the note names the core that crashed");
    expect(report.address == 0x20001234, "the note has the address");
    expect(report.count == 1, "one bad start is counted");
}

// ---- Overload guard ----

constexpr uint32_t kBlock = 1451;

// Runs blocks that take `work` each, for `seconds` of work. Returns the time until
// the guard fires, in milliseconds, or 0.
uint32_t fires_after(OverloadGuard& guard, uint32_t work, double seconds, uint32_t limit_us = 1'000'000) {
    double time = 0;
    while (time < seconds * 1e6) {
        time += work;
        if (guard.add(work, limit_us)) return static_cast<uint32_t>(time / 1000);
    }
    return 0;
}

void overload() {
    OverloadGuard steady(kBlock, 4 * kBlock);
    expect(fires_after(steady, kBlock, 20) == 0, "exactly on time is not an overload");
    for (const uint32_t work : {kBlock + 15, 2 * kBlock, 5 * kBlock}) {
        OverloadGuard guard(kBlock, 4 * kBlock);
        const uint32_t ms = fires_after(guard, work, 20);
        expect(ms >= 1000 && ms < 1020, "slower than real time fires after a second");
        expect(fires_after(guard, work, 0.9) == 0, "and starts again from zero");
    }
    OverloadGuard spikes(kBlock, 4 * kBlock);
    bool fired = false;
    for (int i = 0; i < 20000; ++i) fired = fired || spikes.add(i % 20 == 0 ? 5 * kBlock : kBlock / 2, 1'000'000);
    expect(!fired, "single slow blocks with time to catch up are not an overload");
    OverloadGuard pause(kBlock, 4 * kBlock);
    expect(fires_after(pause, 2 * kBlock, 0.9) == 0, "0.9 s is not enough");
    expect(fires_after(pause, kBlock / 10, 0.1) == 0, "a quick stretch");
    expect(fires_after(pause, 2 * kBlock, 0.9) == 0, "ends the count");
    OverloadGuard extreme(kBlock, 4 * kBlock);
    expect(extreme.add(0xffffffff, 1'000'000), "one endless block fires and does not overflow");
    OverloadGuard patient(kBlock, 4 * kBlock);
    const uint32_t ms = fires_after(patient, 2 * kBlock, 30, 20'000'000);
    expect(ms >= 20000 && ms < 20020, "a longer limit is kept");
}

// ---- Stopwatch ----

void stopwatch() {
    Stopwatch watch(3);  // so that the test need not run for 72 days
    expect(watch.add(10) && !watch.add(10) && watch.add(40), "the longest so far is told");
    expect(watch.read().average_x10 == 200 && watch.read().count == 3, "the average of three");
    expect(!watch.add(30) && watch.read().count == 3, "a full count stays");
    expect(watch.read().average_x10 == 200 && watch.read().worst == 40, "and the average with it");
    expect(watch.add(50) && watch.read().worst == 50, "a longer one still counts as the longest");
    watch.clear();
    expect(watch.read().count == 0 && watch.add(5) && watch.read().average_x10 == 50, "clear starts again");
}

// ---- Names ----

void names() {
    const struct { const char* text; int key; } kKeys[] = {
        {"c4", 60}, {"C4", 60}, {"a4", 69}, {"f#3", 54}, {"bb2", 46}, {"b2", 47}, {"c-1", 0}, {"g9", 127},
        {"60", 60}, {"0", 0}, {"127", 127}, {"", -1}, {"128", -1}, {"-1", -1}, {"g#9", -1}, {"cb-1", -1},
        {"h4", -1}, {"c", -1}, {"c10", -1}, {"c4x", -1}, {"c#", -1}, {"c--1", -1}, {"99999999999", -1}};
    for (const auto& test : kKeys) {
        uint8_t key = 200;
        const bool good = sound_names::parse_key(test.text, key);
        expect(good == (test.key >= 0) && (!good || key == test.key), test.text);
    }
    // By name, since the numbers change when sounds are added.
    const struct { const char* text; const char* name; } kPresets[] = {
        {"piano", "Piano"}, {"Brass", "Brass"}, {"brass s", "Brass Section"}, {"BRASS SECTION", "Brass Section"},
        {"arp", "Arp Major"}, {"harp", "Harp"}, {"harps", "Harpsichord"}, {"", nullptr}, {"200", nullptr},
        {"-1", nullptr}, {"nothing", nullptr}, {"piano and more than any name can hold", nullptr}};
    for (const auto& test : kPresets) {
        uint8_t index = 200;
        const bool good = sound_names::find_preset(test.text, index);
        expect(good == (test.name != nullptr) && (!good || strcmp(qsid::preset(index).instrument.name, test.name) == 0),
               test.text);
    }
    const size_t count = qsid::preset_count();
    expect(count <= qsid::kInstrumentSlots, "every sound has a slot");
    for (size_t i = 0; i < count; ++i) {
        uint8_t index = 200;
        expect(sound_names::find_preset(qsid::preset(i).instrument.name, index) && index == i, "a whole name is found");
        index = 200;
        expect(sound_names::find_preset(std::to_string(i).c_str(), index) && index == i, "a number is found");
    }
    uint8_t index;
    expect(!sound_names::find_preset(std::to_string(count).c_str(), index), "one past the last is not");
}

// ---- The whole firmware ----

using Bytes = std::vector<uint8_t>;

struct Answer {
    uint8_t type, seq;
    Bytes payload;
};
std::vector<Answer> answers;
uint8_t next_seq;

// One turn of both cores' loops, which is one block of sound.
void step(int count = 1) {
    static qsid::FrameDecoder decoder;
    for (; count > 0; --count) {
        const uint64_t start = now_us;
        loops[0].go();
        loops[1].go();
        now_us = std::max(now_us, start + audio_core::kBlockUs);
        for (const uint8_t byte : to_host) {
            if (!decoder.feed(byte)) continue;
            const qsid::Frame& frame = decoder.frame();
            answers.push_back({frame.type, frame.seq, Bytes(frame.payload, frame.payload + frame.len)});
        }
        to_host.clear();
    }
}

void start_module() {
    loops[0].start(0, [] { firmware_main(); });
    step(5);
}

uint8_t host_sends(uint8_t type, const Bytes& payload = {}) {
    uint8_t frame[qsid::kMaxEncodedFrame];
    const size_t size = qsid::encode_frame(type, ++next_seq, payload.data(), payload.size(), frame, sizeof frame);
    from_host.insert(from_host.end(), frame, frame + size);
    uart_handler();
    return next_seq;
}

// Sends a command and returns the reply. Its type is 0 if none comes within ten blocks.
Answer ask(uint8_t type, const Bytes& payload = {}) {
    const uint8_t seq = host_sends(type, payload);
    for (int i = 0; i < 10; ++i) {
        step();
        for (const Answer& answer : answers) {
            if (answer.type < qsid::MSG_MONITOR && answer.seq == seq) return answer;
        }
    }
    return {0, 0, {}};
}

bool acknowledged(const Answer& answer, uint8_t result) {
    return answer.type == qsid::MSG_ACK && answer.payload == Bytes{result};
}

bool got_event(uint8_t code) {
    return std::any_of(answers.begin(), answers.end(), [code](const Answer& answer) {
        return answer.type == qsid::MSG_EVENT && answer.payload == Bytes{code};
    });
}

// Types a line and returns all that the console shows because of it.
std::string type_line(const char* line) {
    screen.clear();
    typed.insert(typed.end(), line, line + strlen(line));
    typed.push_back('\r');
    step(60);
    return screen;
}

bool has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

Bytes word(uint32_t value) {
    Bytes bytes(4);
    qsid::put_u32(bytes.data(), value);
    return bytes;
}

// A tune whose init routine runs this code.
Bytes make_tune(const Bytes& init) {
    Bytes file(0x7c + 0x100);
    memcpy(file.data(), "PSID", 4);
    file[5] = 2;       // version
    file[7] = 0x7c;    // where the data starts
    file[8] = 0x10;    // load address $1000
    file[10] = 0x10;   // init at $1000
    file[12] = 0x10;   // play at $1080
    file[13] = 0x80;
    file[15] = 1;      // songs
    file[17] = 1;      // first song
    std::copy(init.begin(), init.end(), file.begin() + 0x7c);
    file[0x7c + 0x80] = 0x60;  // rts
    return file;
}

Answer upload(const Bytes& file, uint32_t crc) {
    ask(qsid::CMD_TUNE_BEGIN, word(static_cast<uint32_t>(file.size())));
    for (size_t at = 0; at < file.size(); at += qsid::kMaxTuneChunk) {
        Bytes piece = word(static_cast<uint32_t>(at));
        const size_t end = std::min(file.size(), at + qsid::kMaxTuneChunk);
        piece.insert(piece.end(), file.begin() + static_cast<long>(at), file.begin() + static_cast<long>(end));
        ask(qsid::CMD_TUNE_DATA, piece);
    }
    return ask(qsid::CMD_TUNE_END, word(crc));
}

void play(const Bytes& init) {
    const Bytes file = make_tune(init);
    expect(acknowledged(upload(file, qsid::crc32(file.data(), file.size())), qsid::RES_OK), "the tune is taken");
    expect(acknowledged(ask(qsid::CMD_PLAY, {0}), qsid::RES_OK), "the tune starts");
}

// Plays a note and then copies 192 KB in 2.8 s, as a slow unpacker would.
const Bytes kUnpacks = {0xa9, 0xf0, 0x8d, 0x06, 0xd4,   // sustain at full level
                        0xa9, 0x10, 0x8d, 0x01, 0xd4,   // some pitch
                        0xa9, 0x21, 0x8d, 0x04, 0xd4,   // saw, gate on
                        0xa9, 0x0f, 0x8d, 0x18, 0xd4,   // volume
                        0xa9, 0x03, 0x85, 0xfb, 0xa2, 0x00, 0xa0, 0x00, 0xb9, 0x00, 0x20, 0x99, 0x00, 0x30,
                        0xc8, 0xd0, 0xf7, 0xca, 0xd0, 0xf4, 0xc6, 0xfb, 0xd0, 0xf0, 0x60};
const Bytes kNeverEnds = {0x4c, 0x00, 0x10};  // jmp $1000
const Bytes kSilent = {0x60};                 // rts, and its play routine does no more

constexpr uint32_t kTooLong = audio_core::kBlockUs * 14 / 10;
constexpr int kBlocksPerSecond = 689;

void start() {
    expect(!rx_pulled_up && !rx_was_floating, "nothing has touched the pins at first");
    to_host = {0x41, 0x00, 0xfe, 0x03};  // what the host makes of a pin that floats
    start_module();
    expect(rx_pulled_up, "the receive pin is pulled up");
    expect(!rx_was_floating, "and that comes before the UART listens to it");
    expect(got_event(qsid::EVT_MODULE_STARTED), "the host hears of the start, also after noise");
    const Answer answer = ask(qsid::CMD_HELLO);
    qsid::Info info = {};
    expect(answer.type == qsid::MSG_INFO && qsid::decode_info(answer.payload.data(), answer.payload.size(), info),
           "HELLO gets INFO");
    expect(info.fw_minor == board::kVersionMinor && info.flash_size == 2 * 1024 * 1024, "with the board's facts");
}

void console() {
    start_module();
    expect(has(type_line("status"), "core 1 12 of 8192 bytes"), "status measures the stack of core 1");

    screen.clear();
    for (int i = 0; i < 17; ++i) {
        for (const char c : std::string("on 60\r")) typed.push_back(c);
    }
    for (int i = 0; i < 40; ++i) loops[0].go();  // core 1 takes nothing meanwhile
    expect(has(screen, "commands are waiting"), "a full queue is called that");
    expect(!has(screen, "not running"), "and not an engine that is off");

    step(60);
    screen.clear();
    Bytes file = make_tune(kNeverEnds);
    expect(acknowledged(upload(file, 1), qsid::RES_FILE_REJECTED), "a damaged file is refused");
    step(60);
    expect(has(screen, "from the host refused: damaged on the way"), "the console says so, and why");
    screen.clear();
    file[0] = 'X';
    expect(acknowledged(upload(file, qsid::crc32(file.data(), file.size())), qsid::RES_FILE_REJECTED),
           "so is one that is no tune");
    step(60);
    expect(has(screen, "refused: not a SID file"), "with its own reason");
    screen.clear();
    expect(acknowledged(ask(qsid::CMD_TUNE_BEGIN, word(0)), qsid::RES_BAD_VALUE), "and an empty one");
    step(60);
    expect(has(screen, "refused: empty or too big"), "before any of it is sent");
    screen.clear();
    expect(acknowledged(ask(qsid::CMD_CONFIG, {qsid::CFG_VOLUME, 0, 1}), qsid::RES_BAD_VALUE), "a bad volume");
    step(60);
    expect(!has(screen, "refused"), "is not about a file");

    const std::string list = type_line("presets");
    for (size_t i = 0; i < qsid::preset_count(); ++i) {
        const std::string entry = " " + std::to_string(i) + " " + qsid::preset(i).instrument.name;
        expect(has(list, entry.c_str()), "the list has every sound");
    }
    const std::string last = std::to_string(qsid::kInstrumentSlots - 1);
    const std::string past = std::to_string(qsid::kInstrumentSlots);
    expect(has(type_line("help"), ("preset 0-" + last + " ").c_str()), "help names the last slot");
    expect(!has(type_line(("preset " + last).c_str()), "Give a number"), "the last slot can be chosen");
    expect(has(type_line(("preset " + past).c_str()), ("from 0 to " + last).c_str()), "and none after it");

    // The sound that the README times on the board.
    expect(has(type_line("play reed organ c4"), "Reed Organ, key 60"), "play takes a name of two words");
    // Says everything else that the console can say, to see that it fits. Not `boot`,
    // which waits for a clock that stands still here.
    for (const char* line : {"play", "sweep", "chip", "chip auto", "break", "vol", "nonsense", "led", "tone", "tone",
                             "demo", "status", "status reset", "stop"}) {
        expect(has(type_line(line), "\n> "), "a command ends with a new prompt");
    }
}

qsid::Board ask_board() {
    const Answer answer = ask(qsid::CMD_BOARD);
    qsid::Board board = {};
    expect(answer.type == qsid::MSG_BOARD && qsid::decode_board(answer.payload.data(), answer.payload.size(), board),
           "BOARD gets its answer");
    return board;
}

void facts() {
    block_cost_us = audio_core::kBlockUs / 4;
    start_module();
    expect(ask_board().temperature_x10 == qsid::kNoTemperature, "no temperature is made up before the first reading");
    step(40);
    const qsid::Board first = ask_board();
    expect(first.chip == 2350 && first.revision == 2 && first.cores == 2 && first.clock_hz == 150'000'000, "the chip");
    expect(first.temperature_x10 == 313, "the temperature, without the first sample");
    expect(first.last_start == qsid::START_NORMAL && first.uptime_s == 0, "it has just started");
    expect(converter.conversions == 17, "one round of samples");
    converter.code = 850;
    step(kBlocksPerSecond / 2);
    expect(converter.conversions == 17, "and no more within the second");
    step(kBlocksPerSecond * 3 / 2);
    const qsid::Board later = ask_board();
    expect(later.temperature_x10 > 380 && later.temperature_x10 < 402, "a later round follows the chip");
    expect(converter.conversions <= 17 + 2 * 16, "once a second");
    expect(later.uptime_s == 2, "the time it has been running");
    look_us = 100;  // so rendering a block takes that
    step(3);
    look_us = 0;
    expect(ask_board().worst_load == 100 * 1000 / audio_core::kBlockUs, "the slowest block");

    expect(acknowledged(ask(qsid::CMD_BOARD, {1}), qsid::RES_BAD_LENGTH), "BOARD takes no payload");
    // What an older host asks for stays as it was
    expect(ask(qsid::CMD_STATUS).payload.size() == 17 && ask(qsid::CMD_HELLO).payload.size() == 17, "old replies keep their length");
    // Nobody waits for the replies to these. A note in between sounds all the same.
    for (int i = 0; i < 200; ++i) host_sends(qsid::CMD_BOARD);
    host_sends(qsid::CMD_MIDI, {0, 0x90, 60, 100});
    step(20);
    expect(qsid::engine::light(0) != 0, "a flood of BOARD does not keep a note away");
    expect(ask_board().chip == 2350, "and the last one is answered");
    expect(has(type_line("status"), "chip temperature 39."), "the console says it too");
}

void cold() {
    converter.code = 964;  // 0.7766 V
    start_module();
    step(40);
    expect(ask_board().temperature_x10 == -140, "below zero");
    expect(has(type_line("status"), "chip temperature -14.0 C"), "with its sign");
}

void no_sensor() {
    converter.works = false;
    start_module();
    step(40);
    expect(ask_board().temperature_x10 == qsid::kNoTemperature, "a converter that does not answer gives no temperature");
    expect(has(type_line("status"), "chip temperature not known"), "nor on the console");
    converter.works = true;
    converter.code = 0;
    step(2 * kBlocksPerSecond);
    expect(ask_board().temperature_x10 == qsid::kNoTemperature, "nor does a voltage that no temperature has");
}

void after_a_crash() {
    fake_watchdog.scratch[0] = 0x51534600 | 3;
    start_module();
    expect(ask_board().last_start == qsid::START_AUDIO_HUNG, "the reason for the last start");
}

// The fourth start after three crashes in a row.
void sound_off() {
    fake_watchdog.scratch[0] = 0x51534600 | 1;
    fake_watchdog.scratch[2] = 2;
    start_module();
    expect(fault::safe_mode(), "the sound is off");
    expect(busy_is(Level::low), "BUSY is driven, and low");

    const Answer hello = ask(qsid::CMD_HELLO);
    qsid::Info info = {};
    expect(hello.type == qsid::MSG_INFO && qsid::decode_info(hello.payload.data(), hello.payload.size(), info),
           "HELLO still gets INFO");
    expect(info.protocol == qsid::kProtocolVersion && info.fw_minor == board::kVersionMinor &&
               info.sid_count == qsid::kSidCount && info.instrument_slots == qsid::kInstrumentSlots &&
               info.max_tune_size == qsid::kMaxTuneSize && info.flash_size == 2 * 1024 * 1024,
           "with everything in it");
    for (const uint8_t type : {qsid::CMD_STATUS, qsid::CMD_PLAY_DEMO, qsid::CMD_CONFIG, qsid::CMD_INSTR_READ}) {
        expect(acknowledged(ask(type), qsid::RES_SOUND_OFF), "other commands get result 7");
    }
    expect(acknowledged(ask(0x7f), qsid::RES_SOUND_OFF), "so does one that nobody knows");
    const qsid::Board reply = ask_board();
    expect(reply.chip == 2350 && reply.last_start == qsid::START_CRASH, "BOARD is answered all the same, with the reason");
    expect(reply.worst_load == 0, "and no load, for there is none");
    expect(ask(qsid::CMD_MIDI, {0, 0x90, 60, 100}).type == 0, "MIDI gets no reply");
    expect(ask(qsid::CMD_PANIC).type == 0, "nor does PANIC");

    // A host that sends a 68 KB tune without waiting for answers.
    answers.clear();
    const Bytes piece(4 + qsid::kMaxTuneChunk);
    for (int i = 0; i < 300; ++i) {
        host_sends(qsid::CMD_TUNE_DATA, piece);
        step();
    }
    step(20);
    expect(answers.size() == 300, "every piece gets an answer");
    expect(host_link::counters().lost_bytes == 0, "no byte is lost");

    const std::string status = type_line("status");
    expect(has(status, "core 1 not running"), "status does not invent a stack for core 1");
    expect(has(status, "sound is off"), "and says that the sound is off");
    expect(has(type_line("demo"), "not running"), "demo says why it stays silent");
    expect(!has(type_line("tone"), "tone on"), "tone does not claim to sound");
}

// Runs while the tune's init routine does, and returns how long that took in seconds.
int seconds_of_init() {
    int blocks = 0;
    do {
        step();
        ++blocks;
    } while (!qsid::engine::tune_init_done() && blocks < 30 * kBlocksPerSecond);
    return blocks / kBlocksPerSecond;
}

// Runs until the tune has been stopped, and returns after how many milliseconds.
uint64_t ms_until_stopped(uint64_t at_most_ms) {
    const uint64_t start_us = now_us;
    while (qsid::engine::busy() && now_us - start_us < at_most_ms * 1000) step();
    return (now_us - start_us) / 1000;
}

// What both the host and the console must be told when the module stops a tune.
void expect_told() {
    step(60);
    expect(audio_core::overload_stops() == 1 && got_event(qsid::EVT_TUNE_ERROR), "the host hears of it");
    expect(has(screen, "in real time"), "the console says why");
}

void unpacking() {
    start_module();
    block_cost_us = kTooLong;
    play(kUnpacks);
    expect(seconds_of_init() == 2, "the tune unpacks itself for seconds");
    expect(qsid::engine::light(0) != 0, "with a note that sounds all the while");
    expect(qsid::engine::busy(), "a tune may be late while it unpacks itself");
    step(kBlocksPerSecond / 2);
    expect(qsid::engine::busy(), "and that does not count once it plays");
    block_cost_us = audio_core::kBlockUs * 7 / 10;
    step(2 * kBlocksPerSecond);
    expect(qsid::engine::state() == qsid::STATE_TUNE, "it plays on");

    block_cost_us = kTooLong;  // again, straight from the tune that sounds
    expect(acknowledged(ask(qsid::CMD_PLAY, {0}), qsid::RES_OK), "PLAY while it plays");
    expect(seconds_of_init() == 2, "it unpacks itself again");
    expect(audio_core::overload_stops() == 0 && !got_event(qsid::EVT_TUNE_ERROR), "nobody stopped it");
}

void endless() {
    start_module();
    block_cost_us = 2 * audio_core::kBlockUs;
    play(kNeverEnds);
    for (int second = 0; second < 16; second += 2) {  // a block takes twice its time
        step(kBlocksPerSecond);
        const Answer answer = ask(qsid::CMD_STATUS);
        expect(answer.type == qsid::MSG_STATUS && answer.payload[0] == qsid::STATE_TUNE,
               "the host link answers, and the tune is left alone");
    }
    expect(has(type_line("status"), "sound   playing"), "the console answers");
    expect(busy_is(Level::high), "BUSY is high");
    expect(acknowledged(ask(qsid::CMD_STOP), qsid::RES_OK), "STOP gets through");
    step();
    expect(qsid::engine::state() == qsid::STATE_IDLE, "and ends it");
    expect(busy_is(Level::low), "BUSY is low again");

    const auto start_again = [] {
        expect(acknowledged(ask(qsid::CMD_PLAY, {0}), qsid::RES_OK), "it starts again");
        step(100);
        expect(qsid::engine::busy() && !qsid::engine::tune_init_done(), "and is still in its init routine");
    };
    start_again();
    host_sends(qsid::CMD_PANIC);
    step(3);
    expect(qsid::engine::state() == qsid::STATE_IDLE, "PANIC ends it");
    start_again();
    answers.clear();
    host_sends(qsid::CMD_MIDI, {0, 0x90, 60, 100});
    step(3);
    expect(qsid::engine::state() == qsid::STATE_KEYBOARD, "a key ends it and plays");
    expect(got_event(qsid::EVT_TUNE_STOPPED_BY_KEY), "the host hears that a key did it");
    start_again();
    type_line("stop");
    expect(qsid::engine::state() == qsid::STATE_IDLE, "stop on the console ends it");

    start_again();
    ms_until_stopped(15'000);
    expect(acknowledged(ask(qsid::CMD_PLAY, {0}), qsid::RES_OK), "and once more in place of itself");
    screen.clear();
    const uint64_t ms = ms_until_stopped(40'000);
    expect(ms >= 19'900 && ms < 20'200, "left to itself it is stopped after 20 s");
    expect_told();
    expect(reboots == 0 && !fault::stopping(), "nothing takes it for a hang");
    expect(acknowledged(ask(qsid::CMD_PLAY_DEMO), qsid::RES_OK), "the next tune can play");
}

void too_slow() {
    start_module();
    block_cost_us = kTooLong;
    play(kSilent);  // a tune that plays with the volume register shows no voice either
    seconds_of_init();
    expect(qsid::engine::busy(), "a tune that no voice sounds in");
    screen.clear();
    const uint64_t ms = ms_until_stopped(5'000);
    expect(ms >= 990 && ms < 1'100, "is stopped after a second too");
    expect_told();

    block_cost_us = audio_core::kBlockUs;
    for (const uint8_t key : {48, 52, 55}) ask(qsid::CMD_MIDI, {0, 0x90, key, 100});
    block_cost_us = kTooLong;
    step(2 * kBlocksPerSecond);
    expect(qsid::engine::state() == qsid::STATE_KEYBOARD, "the keyboard is never stopped");
    expect(audio_core::overload_stops() == 1, "and not counted as a tune");
}

}  // namespace

int main(int count, char** arguments) {
    const struct { const char* name; void (*run)(); } kTests[] = {
        {"core1_crash", [] { crash_then_hang(1, 0); }}, {"core0_crash", [] { crash_then_hang(0, 1); }},
        {"overload", overload}, {"stopwatch", stopwatch}, {"names", names}, {"start", start}, {"console", console},
        {"sound_off", sound_off}, {"unpacking", unpacking}, {"endless", endless}, {"too_slow", too_slow},
        {"board", facts}, {"cold", cold}, {"no_sensor", no_sensor}, {"after_a_crash", after_a_crash}};
    for (const auto& test : kTests) {
        if (count < 2 || strcmp(arguments[1], test.name) != 0) continue;
        test.run();
        fflush(stdout);
        std::_Exit(failures == 0 ? 0 : 1);  // the loops of both cores are still waiting
    }
    printf("no test of that name\n");
    return 2;
}
