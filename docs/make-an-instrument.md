# Make an instrument for the band

For two readers: somebody who has never seen this code, and the coding tool they hand this page to. Everything needed is here or linked. State of 2026-12-20.

What is not there yet:

- A framework. Today the shared code is part of the firmware of the SID, and you use its files from where they are. Splitting it out is planned, see [What is planned](#what-is-planned).
- A long-tried band. A main board played the SID by radio for the first time on 2026-12-20. The example below builds, and nobody has run it on a board.

## What an instrument is

A board with an ESP32-S3 that makes sound from MIDI notes, or passes them on to something that does. The main board is another ESP32-S3 with a USB MIDI keyboard. It makes no sound, finds the instruments, and plays the one you pick by radio. Up to 8 instruments fit into a band.

The main board knows nothing about your sound. It sends notes, wheels and knobs as MIDI, and your instrument tells it a list of settings by name. So a new kind of instrument needs no change on the main board.

In the code and in file names an instrument is called a unit. Both words mean the same.

What the shared code does for you:

- Being found by a main board and taken in with one key press, saying hello to it, and again after a gap.
- Keys without stuck notes. What got lost is sent again, all but the start of a note, because late is worse than never. If the end of a note or the pedal still went missing, the next message puts it right. When the radio goes quiet for 0.3 s while a key or the pedal is down, your code is told to let go.
- Your settings, on the page of the main board and on any knob there.
- The beat, as a shared clock and a count of bars.
- The light on the board, if you want it.

What you write:

- Note on, note off, and the controllers you care about.
- Letting go of everything.
- The list of settings, and setting one.
- A few facts about your instrument: name, voices, version.
- Your sound.

What you do not get yet without copying code: a web page, updates over Wi-Fi, setting up Wi-Fi from a phone, and a USB keyboard on the instrument itself. They exist for the SID, but hang together with it.

## Two ways

- In C++ with the shared code. This is the short way, and the rest of this page down to [Without our code](#without-our-code).
- In any language, speaking the radio protocol yourself.

## What you need

- ESP32-S3 N16R8 dev board: 16 MB flash, 8 MB of octal PSRAM, two USB-C ports. Others may work and have not been tried.
- For sound: a MAX98357A I2S amp breakout and a 4 or 8 ohm speaker.
- A main board to play it, see [its page](../host/esp32-web/main_board/README.md).
- On the PC: git, Python 3.7 or later, and PlatformIO. The first build downloads ESP-IDF 5.4.0 and its compiler.

The code: `git clone https://github.com/rwmech/QuantumSID.git`. The example needs no submodules.

### Pins

| GPIO | Use |
|---|---|
| 19, 20 | the port marked USB |
| 33 to 37 | the PSRAM inside the module. Never use them on an N16R8 |
| 48 | the light on the board. Some makes have it elsewhere |
| 43, 44 | the port marked COM, marked TX and RX. The log comes out there, 115200 baud |
| 0, 3, 45, 46 | read at power-up to decide how the chip starts. 0 is the BOOT key. Leave them alone |
| 4, 5, 6 | free. The example and our Synth use them for the amp |
| the rest | free |

### Wiring the amp

Wire with USB unplugged.

| Amp | ESP32-S3 |
|---|---|
| VIN | 5V |
| GND | GND |
| BCLK | 4 |
| LRC | 5 |
| DIN | 6 |
| GAIN, SD | leave empty |

- Before the amp goes on it, plug in the COM port and measure the 5V pin against GND. It must read about 5 V. Some boards feed that pin only after a jumper is closed.
- The speaker goes on the terminal of the amp. Neither of its wires may touch GND.
- The same wiring as a picture, with what not to connect: [hardware](../hardware/README.md#synth).
- The MAX98357A does not take 11.025, 12, 22.05 or 24 kHz. We use 44.1 kHz.

## The smallest instrument

One sine voice with a volume, a mute and an octave. Built 2026-12-20 with ESP-IDF 5.4.0: 821 KB of firmware and 41 KB of fixed RAM, most of it Wi-Fi. It has not run on a board.

Make a folder `host/my-instrument` in the clone with these five files. The paths in them count on that place.

`host/my-instrument/CMakeLists.txt`:

```cmake
# CMakeLists.txt
# Description: ESP-IDF project file of my instrument
# Status: complete
# Required: ESP-IDF 5.4.0
# Copyright (C) 2026 YOUR NAME
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.16)
set(PROJECT_VER "0.1.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(my-instrument)
```

`host/my-instrument/platformio.ini`:

```ini
; platformio.ini
; Description: build settings of my instrument, ESP32-S3 N16R8
; Status: complete
; Required: PlatformIO, platform espressif32 6.10.0 (ESP-IDF 5.4.0)
; Copyright (C) 2026 YOUR NAME
; SPDX-License-Identifier: GPL-3.0-or-later

[platformio]
src_dir = main
cache_dir = .pio/cache

[env:esp32s3]
platform = espressif32@6.10.0
framework = espidf
board = esp32-s3-devkitc-1
board_upload.flash_size = 16MB
board_build.partitions = partitions_singleapp_large.csv
board_build.flash_mode = qio
monitor_speed = 115200
```

`host/my-instrument/sdkconfig.defaults`:

```ini
# sdkconfig.defaults
# Description: ESP-IDF options of my instrument
# Status: complete
# Required: ESP-IDF 5.4.0
# Copyright (C) 2026 YOUR NAME
# SPDX-License-Identifier: GPL-3.0-or-later

CONFIG_IDF_TARGET="esp32s3"
CONFIG_ESPTOOLPY_FLASHMODE_QIO=y
CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y
CONFIG_PARTITION_TABLE_SINGLE_APP_LARGE=y
CONFIG_SPIRAM=y
CONFIG_SPIRAM_MODE_OCT=y
CONFIG_SPIRAM_SPEED_80M=y
CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ_240=y
CONFIG_FREERTOS_HZ=1000
CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192
```

`host/my-instrument/main/CMakeLists.txt`:

```cmake
# CMakeLists.txt
# Description: sources of my instrument, and the parts it shares with the rest of the repository
# Status: complete
# Required: ESP-IDF 5.4.0, common/ and host/esp32-web/main of this repository
# Copyright (C) 2026 YOUR NAME
# SPDX-License-Identifier: GPL-3.0-or-later

get_filename_component(common "${CMAKE_CURRENT_LIST_DIR}/../../../common" ABSOLUTE)
get_filename_component(shared "${CMAKE_CURRENT_LIST_DIR}/../../esp32-web/main" ABSOLUTE)

idf_component_register(
    SRCS
        "main.cpp"
        "${common}/band_protocol.cpp"
        "${common}/qsid_crc.cpp"
        "${shared}/band_radio.cpp"
        "${shared}/band_unit.cpp"
        "${shared}/chip_sensor.cpp"
        "${shared}/status_light.cpp"
    INCLUDE_DIRS "." "${shared}" "${common}"
    REQUIRES
        esp_driver_i2s
        esp_driver_rmt
        esp_event
        esp_netif
        esp_timer
        esp_wifi
        nvs_flash
)

target_compile_options(${COMPONENT_LIB} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++17> -Wall)
# The Wi-Fi reads the temperature sensor through chip_sensor.cpp, see "When it hangs or crashes"
target_link_options(${COMPONENT_LIB} INTERFACE
    "-Wl,--wrap=temp_sensor_get_raw_value" "-Wl,--wrap=temp_sensor_sync_tsens_idx")
```

`host/my-instrument/main/main.cpp`:

```cpp
/*
 * main.cpp
 * Description: a smallest instrument for the band: one sine voice, three settings
 * Status: complete. It builds, and it has not run on a board
 * Required: ESP-IDF 5.4.0, common/ and host/esp32-web/main of the QuantumSID repository
 *
 * Copyright (C) 2026 YOUR NAME
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <math.h>
#include <string.h>

#include <atomic>
#include <vector>

#include "band_radio.h"
#include "band_unit.h"
#include "driver/i2s_std.h"
#include "esp_event.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "status_light.h"

// The sound ------------------------------------------------------------------------------
// The task of the band writes these, the audio task reads them. Nobody waits for anybody.

constexpr int kRate = 44100;
constexpr int kFrames = 256;  // 5.8 ms

std::atomic<int> g_key{-1};  // the one that sounds, -1 for none
std::atomic<int> g_velocity{0};
std::atomic<int> g_volume{70};  // 0 to 100
std::atomic<int> g_silent{0};
std::atomic<int> g_octave{0};  // -2 to 2

void audio_task(void *)
{
    i2s_chan_handle_t out;
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.dma_desc_num = 3;
    chan.dma_frame_num = kFrames;
    chan.auto_clear_after_cb = true;  // silence when a block is late, not the last one again
    ESP_ERROR_CHECK(i2s_new_channel(&chan, &out, nullptr));
    i2s_std_config_t std = {};
    std.clk_cfg.sample_rate_hz = kRate;
    std.clk_cfg.clk_src = I2S_CLK_SRC_DEFAULT;
    std.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    std.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
    std.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    std.gpio_cfg.bclk = GPIO_NUM_4;
    std.gpio_cfg.ws = GPIO_NUM_5;  // LRC on the amplifier
    std.gpio_cfg.dout = GPIO_NUM_6;
    std.gpio_cfg.din = I2S_GPIO_UNUSED;
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(out, &std));
    ESP_ERROR_CHECK(i2s_channel_enable(out));

    static int16_t block[kFrames * 2];
    float phase = 0, step = 0, level = 0;
    for (;;) {
        const int key = g_key;
        if (key >= 0) {
            step = 440.0f * powf(2.0f, (key - 69) / 12.0f + g_octave) / kRate;
        }
        const float goal = key < 0 || g_silent ? 0.0f : g_velocity / 127.0f * g_volume / 100.0f * 0.5f;
        for (int i = 0; i < kFrames; i++) {
            level += (goal - level) * 0.005f;  // a ramp, so that nothing clicks
            phase += step;
            phase -= floorf(phase);
            block[2 * i] = block[2 * i + 1] = static_cast<int16_t>(32767.0f * level * sinf(6.2831853f * phase));
        }
        size_t written;
        i2s_channel_write(out, block, sizeof block, &written, portMAX_DELAY);
    }
}

// What the band wants to know and to do ----------------------------------------------------
// Every call comes from the one task below. Return at once: no waiting, no files, no printing.

const band::SettingRow kRows[] = {
    // number, kind, lowest, highest, value (filled in below), name of 31 bytes at most
    {band::SET_VOLUME, band::SETTING_VALUE, 0, 100, 0, "Volume"},
    {band::SET_MUTE, band::SETTING_SWITCH, 0, 1, 0, "Silent"},
    {band::SET_OWN, band::SETTING_VALUE, -2, 2, 0, "Octave"},
};
std::atomic<int> *const kWhere[] = {&g_volume, &g_silent, &g_octave};
constexpr int kRowCount = sizeof kRows / sizeof kRows[0];

struct Instrument : BandUnit::Host {
    uint16_t notes = 0;
    bool played_by_radio = false;

    // The band: pass these on to the radio
    bool send(const uint8_t to[6], const uint8_t *frame, size_t len) override { return band_radio::send(to, frame, len); }
    uint64_t clock() override { return band_radio::clock(); }

    // About itself
    void describe(band::Hello &h) override
    {
        esp_read_mac(h.id, ESP_MAC_WIFI_STA);
        h.kind = band::UNIT_OTHER;
        h.fw[0] = 0, h.fw[1] = 1, h.fw[2] = 0;
        h.channels = 1;
        h.voices = 1;
        h.sounds = 1;
        h.abilities = band::CAN_VOLUME | band::CAN_MUTE | band::CAN_SETTINGS;
        h.ip = 0;  // it has no page
        strlcpy(h.name, "Beep", sizeof h.name);
    }
    void played(uint16_t &count, uint8_t &who) override
    {
        count = notes;
        who = played_by_radio ? band::PLAYED_RADIO : 0;
        played_by_radio = false;
    }

    // Keys
    void midi(const uint8_t m[3], uint16_t) override
    {
        const int kind = m[0] & 0xf0;  // the channel is m[0] & 0x0f. This one plays them all alike
        if (kind == 0x90 && m[2]) {
            g_velocity = m[2];
            g_key = m[1];
            notes++;
            played_by_radio = true;
            status_light::note();
        } else if ((kind == 0x80 || kind == 0x90) && m[1] == g_key) {
            g_key = -1;
        } else if (kind == 0xb0 && (m[1] == 120 || m[1] == 123)) {
            g_key = -1;
        }
    }
    void rest() override { g_key = -1; }  // the radio went quiet
    void gone() override { g_key = -1; }  // let go. The next note may follow at once
    void left() override {}
    void keyboard(const band::Keyboard &) override {}

    // Settings
    int rows() override { return kRowCount; }
    void row(int i, band::SettingRow &out) override
    {
        out = kRows[i];
        out.value = static_cast<uint16_t>(*kWhere[i] - out.low);
    }
    void values(uint16_t *out) override
    {
        for (int i = 0; i < kRowCount; i++) {
            out[i] = static_cast<uint16_t>(*kWhere[i] - kRows[i].low);
        }
    }
    void set(uint16_t number, uint16_t value) override
    {
        for (int i = 0; i < kRowCount; i++) {
            if (kRows[i].number == number && value <= kRows[i].high - kRows[i].low) {
                *kWhere[i] = kRows[i].low + value;
            }
        }
    }

    // SID tunes, which this one does not have
    void tune(const band::Tune &) override {}
    void tune_state(band::TuneState &out) override { out = {}; }
} g_instrument;

BandUnit g_unit(g_instrument);

// Finding the main board -------------------------------------------------------------------

std::atomic<bool> g_joined{false}, g_scanned{false};

void on_wifi(void *, esp_event_base_t, int32_t id, void *)
{
    if (id == WIFI_EVENT_STA_CONNECTED) {
        g_joined = true;
    } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        g_joined = false;
    } else if (id == WIFI_EVENT_SCAN_DONE) {
        g_scanned = true;
    }
}

// Joins the strongest main board of the last scan
bool join(BandUnit::Home &home)
{
    uint16_t n = 0;
    esp_wifi_scan_get_ap_num(&n);
    std::vector<wifi_ap_record_t> found(n);
    if (n == 0 || esp_wifi_scan_get_ap_records(&n, found.data()) != ESP_OK) {
        return false;
    }
    for (int i = 0; i < n; i++) {  // the strongest comes first
        const char *name = reinterpret_cast<const char *>(found[i].ssid);
        if (!band::is_main_hotspot(name)) {
            continue;
        }
        home = {};
        home.magic = BandUnit::Home::kMagic;
        home.channel = found[i].primary;
        memcpy(home.main, found[i].bssid, sizeof home.main);
        strlcpy(home.ssid, name, sizeof home.ssid);

        wifi_config_t c = {};
        memcpy(c.sta.ssid, found[i].ssid, sizeof c.sta.ssid);
        memcpy(c.sta.bssid, found[i].bssid, sizeof c.sta.bssid);
        c.sta.bssid_set = true;
        c.sta.channel = home.channel;
        return esp_wifi_set_config(WIFI_IF_STA, &c) == ESP_OK && esp_wifi_connect() == ESP_OK;
    }
    return false;
}

extern "C" void app_main()
{
    status_light::start(48);
    if (nvs_flash_init() != ESP_OK) {  // the Wi-Fi driver keeps its calibration there
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));  // saving power delays the keys
    ESP_ERROR_CHECK(band_radio::start(band_radio::Role::Unit) ? ESP_OK : ESP_FAIL);

    // The sound has core 1, the Wi-Fi and the loop below have core 0
    xTaskCreatePinnedToCore(audio_task, "audio", 4096, nullptr, 20, nullptr, 1);
    vTaskPrioritySet(nullptr, 18);

    BandUnit::Home home = {};
    int64_t scan_at = 0;
    bool was_joined = false;
    for (;;) {
        int64_t now = esp_timer_get_time();
        if (!g_joined && now >= scan_at) {
            scan_at = now + 10000000;  // once in 10 s
            esp_wifi_scan_start(nullptr, false);
        }
        if (g_scanned.exchange(false) && !g_joined) {
            join(home);
        }
        if (g_joined != was_joined) {
            was_joined = g_joined;
            // After a short gap it is still the same main board, and g_unit finds it by itself
            if (was_joined && (!g_unit.on() || memcmp(g_unit.home().main, home.main, sizeof home.main) != 0)) {
                g_unit.start(home, esp_random(), now);
            }
        }

        band_radio::Event e;
        if (band_radio::next(e, 10)) {
            now = esp_timer_get_time();
            if (e.kind == band_radio::Event::Frame) {
                g_unit.received(e.peer, e.to_all, e.data, e.len, e.at, now);
            } else {
                g_unit.sent(e.peer, e.arrived);
            }
        }
        now = esp_timer_get_time();
        g_unit.tick(now);
        status_light::looking(g_unit.state(now) != BandUnit::State::In);
    }
}
```

Build it, then flash it over the port marked COM. `pio device list` shows the ports:

```
cd host/my-instrument
pio run
pio run -t upload --upload-port PORT
pio device monitor --port PORT
```

Then:

- Switch on the main board and the instrument. The light of the instrument pulses slowly until it is in the band.
- Open the page of the main board. "Beep" shows up there, waiting to be added. Add it.
- Choose it and play the keyboard at the main board.

The example joins the strongest main board it hears and remembers nothing over a restart. The main board knows it again by its hardware address. An instrument for more than your own desk should keep the main board it belongs to in flash, as `host/esp32-web/main/unit.cpp` does, or it joins the neighbours.

## What your code is asked

`BandUnit` in `host/esp32-web/main/band_unit.h` does the talking. You write a class from `BandUnit::Host`. For all of its calls:

- They come from the one task that calls `received()`, `sent()` and `tick()`. You need no lock against yourself, but one against your audio task, or atomics as above.
- Return at once. While you wait, no key gets through. No files, no flash, no `printf`, no delay. Well under a millisecond is the aim, we have set no number.
- Do not allocate memory in them.
- Check what comes in. A number out of range does nothing.

| Call | When, and what to do |
|---|---|
| `midi(msg, age)` | A MIDI channel message of 3 bytes, unused ones 0. `age` says how old it was when it was sent, in 0.1 ms. Note on with velocity 0 is a note off. The MIDI channel is the low half of `msg[0]`, 0 to 15. The example takes all channels alike |
| `rest()` | Nothing came by radio for 0.3 s while a key or the pedal was down. Let go of keys, wheels and pedal that came by radio. Without a key or pedal down it does not come: a wheel off its middle then stays there until `gone()`, up to 10 s after the main board was lost |
| `gone()` | Let go of the same things. It comes when the keyboard picks another instrument or is unplugged, when the main board restarts or is lost, when you are taken out of the band, and also right after joining. It is not the end: the next note can follow in the same message. So shut nothing down in here |
| `left()` | Not in the band any more. Comes after `gone()`, if that comes |
| `keyboard(k)` | Which keyboard the main board has, by maker, product and name. Only for an instrument with a knob map for each keyboard |
| `describe(hello)` | Fill in everything but `place`: address, kind, version, channels, voices, number of sounds, abilities, address of your page or 0, name |
| `rows()` | How many settings you have, 256 at most |
| `row(i, out)` | One of them. Always the same ones in the same order |
| `values(out)` | All values now, as steps above the lowest, 0xffff for a press. Asked up to 25 times a second, so only copy |
| `set(number, value)` | Somebody moved one on the main board. `value` is steps above the lowest |
| `tune(t)`, `tune_state(out)` | SID tunes. Leave the first empty and answer the second with `out = {}` |
| `played(notes, who)` | Notes started since power-up, by anybody, and who played since the last call. The main board flashes a light from it. Without a sound of your own, count the notes you pass on |
| `send(to, frame, len)` | Hand it to `band_radio::send()` |
| `clock()` | Hand back `band_radio::clock()` |
| `set_skin(n)`, `skin()` | The skin of the band's pages, 0 to 63, 0 for none. Keep it over a restart, show it on your page, and give it back in `skin()`. Return true and say `band::CAN_SKIN` in `describe()`, or leave both out: then the main board never sends it. With unit.cpp both are done for you |

`voices` in `describe()` is how many notes sound at once. The main board only keeps it today and does nothing with it. Without a sound of your own, give the number of keys you can hold for the gear, 128 at most.

If you can change by yourself what `describe()` says, call `introduce()` afterwards. The main board then asks for the list again.

`band_radio` in `host/esp32-web/main/band_radio.h` is the radio. One task owns it and calls `next()` all the time. Start it after `esp_wifi_start()`, with power saving off.

Messages of the MIDI kind that reach you: notes, pressure of keys, controllers, programs, channel pressure and bend. Clock and system messages do not.

## Settings

Each one has a number, a kind, a lowest and highest value, and a name.

- 1 is the volume and 2 is mute, where 1 is silent. 3 to 5 are for SID tunes, 6 is the switch for a keyboard in your own port (see `usb_midi.cpp` below), 7 is the skin of the page, which never goes in your list (see `set_skin()`), and 8 to 15 are reserved. Yours start at 16 (`band::SET_OWN`).
- A number never changes its meaning in a later version, because main boards store it with a knob. Add new ones, never reuse an old one.
- A song on the main board keeps every one of yours that is a value, choice or switch, and the volume, and sets them again when the song is opened or played from its start, as SETTING. So a setting that says how your instrument is wired or set up rather than how it sounds, such as a MIDI channel, is set back by a song too. A way to mark one as not of the song is a later idea (docs/plan.md).
- Kinds: value, choice, switch, press (does something once) and level (like a wheel: not stored and not told back).
- A value is given as steps above the lowest, so it must lie in the row's span, 0 to highest minus lowest. Keep yours in range where you store them, as the SID does: in your list a main board reads one above the span as the highest, so it shows something you do not have. One below its lowest wraps in its 2 bytes, 2 below is 65534, and is read as the highest too: a volume 2 below its lowest is listed as 255 of 255. Told later as a change it is read as the highest as well, and the other values in that message count as they are. 1 below the lowest is 65535, which means no value, so that one is not told at all. A row whose highest is below its lowest, or whose span is above 16383, is left out, and the rest of your list is there. Main boards with firmware from before 2026-12-23 are stricter: such a value costs all the values in its message, and such a row costs the whole list.
- Lowest and highest are -32768 to 32767, and no more than 16383 steps apart.
- A name has 31 bytes at most. It is all the user sees, so write "Filter cutoff", not "flt_co".
- The names of a choice are not sent. The main board shows its number only.
- The name of the instrument has 23 bytes at most.

Keeping them over a restart is your part, and the example does not do it:

- `set()` changes the value in memory and returns. Never write to flash in there, because a knob calls it many times a second.
- Remember that something changed, and when. A task of low priority writes all values to NVS, the small storage of ESP-IDF, once nothing has changed for 2 seconds. So a turned knob costs one write and the flash lasts.
- Read them at power-up before the radio starts, and check each against its range.
- `save_if_quiet()` in `host/esp32-web/main/settings.cpp` does it this way.

Set the bits in `abilities` that are true: `CAN_VOLUME` and `CAN_MUTE` for settings 1 and 2, `CAN_SOUNDS` if a setting of the kind choice picks the sound, and `CAN_SETTINGS`, without which nobody asks for the list.

## Sound and time

- Give the audio task a core of its own and a priority above the rest there. In the example that is core 1. Wi-Fi runs on core 0.
- Blocks of 256 frames at 44.1 kHz last 5.8 ms. Three waiting blocks are 17 ms between a key and its sound. Fewer are quicker and leave less time for a slow moment.
- Writing to flash stops both cores for a moment, and then no block gets filled. `CONFIG_SPIRAM_XIP_FROM_PSRAM=y` runs the program from PSRAM and avoids that. The firmware of the SID uses it.
- Memory: 512 KB on the chip for stacks, DMA and Wi-Fi, and 8 MB of slower PSRAM for samples and tables. Stacks and DMA buffers belong on the chip. Read what is left with `heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)`. The SID with web page and radio still has 54 KB at its lowest.
- Change a volume in small steps, or it clicks.
- `BandUnit::bars()` turns the shared clock into bars and beats. Work out when a beat falls from the clock, do not count your own samples: two boards drift apart.

## Testing

Without a board:

- Keep your sound and your settings free of ESP-IDF, and they run on a PC. `BandUnit` and everything in `common/` does. It gets the time handed to it and never asks.
- `host/esp32-web/tests/band_air.h` is a made-up radio that loses, repeats and delays messages. `band_unit_test.cpp` beside it shows how to use it.
- `python host/esp32-web/tests/run.py` builds and runs those tests. It needs g++, and the cJSON that PlatformIO downloads with ESP-IDF.
- `host/esp32-web/main_board/tests/both_test.cpp` lets the real code of a main board play the real code of an instrument.

With boards, in this order:

- The sound alone, without the radio: play a fixed note at power-up.
- Joining: the light stops pulsing, and the card shows up on the main board.
- A chord held for a minute. No note may stop.
- Hold a key and switch off the main board. The sound must end within half a second.
- Move every setting on the page of the main board to both ends.
- Switch the instrument off and on while the main board stays on, and the other way round. It has to come back by itself.

## When it hangs or crashes

- ESP-IDF 5.4.0 waits for the temperature sensor of the ESP32-S3 without a limit, with the interrupts off, and the Wi-Fi asks for it once a second. If the sensor does not answer, the board restarts. `chip_sensor.cpp` with its two `--wrap` options puts an end to that wait. Keep them, also in an instrument that never reads the temperature. An original ESP32 does not need the file.
- To find out later where your instrument was when it crashed: add `crash_trace.cpp`, `health.cpp` and `text.cpp` from the same folder, `esp_app_format` to `REQUIRES`, the option `"-Wl,--wrap=esp_panic_handler"`, and call `crash_trace::start("name or commit")` first in `app_main()`. Answer `/api/stats` on your page with what `health::json()` writes, as `host/midi-unit/main/bridge_web.cpp` does. [tools/crash](../tools/crash/README.md) turns it into functions and lines.
- Something that has to stop at once in a crash, such as a sound that would repeat, goes into a function of your own: `extern "C" void IRAM_ATTR qsid_before_panic()`. The synth has one in `host/synth-unit/main/audio.cpp`.
- `python host/esp32-web/tools/check_wraps.py firmware.elf` says whether all of it is in your image.

## Without our code

For another language, or another chip by Espressif. ESP-NOW is their radio, so a board without it needs an ESP32 beside it. Nobody has built one this way yet. Everything is in [band-protocol.md](band-protocol.md), and `common/band_protocol.h` has the same in C++ with each field. The least that works:

- Scan for an open Wi-Fi network named `QuantumBand-` and four hex digits, 0 to 9 and A to F. Join it as a station, with power saving off. ESP-NOW then is on the right channel.
- Receive ESP-NOW. Drop a frame unless it has 12 to 250 bytes, starts with "QB" and version 1, and its CRC is right.
- The CRC is CRC-16/CCITT-FALSE: polynomial 0x1021, start 0xFFFF, not mirrored. "123456789" gives 0x29B1. All numbers are little endian.
- On HERE from the hotspot you joined: remember the band number in its frame, and send HELLO there once a second until you get WELCOME with a place from 1 to 8. Place 0 means not yet. Go on asking.
- Say HELLO again when the random number in HERE changes, on BYE with reason 1, and when HERE comes but nothing addressed to you for 3 seconds. On BYE with reason 2 somebody took you out of the band.
- Answer every PING at once. Who sends nothing for 5 seconds counts as gone.
- On MIDI: play the messages, then end every key that sounds and is not in the list of keys that are down. Let go of everything on bit 1, and after 300 ms without MIDI while something is held.
- Answer SETTINGS, do what SETTING says, and send CHANGED for every change. Without settings leave bit 32 out of HELLO, and none of this is needed.
- Number your frames from a random start, one count for each receiver. Drop what you have seen, and what is up to 32 older than the last.

A frame to test with: BYE with reason 0, band number 0x12345678, sequence number 1.

```
51 42 01 04 78 56 34 12 01 00 00 DE FB
```

Rules for everybody on this radio: never send from a made-up address, send to all only what the protocol says, and do not flood it. The keys of the whole band share it.

## An example of use: other MIDI gear

A digital piano in another room can be an instrument of the band. An ESP32-S3 beside it gets the notes by radio and passes them on. Such a MIDI bridge is being built in this project, in [host/midi-unit](../host/midi-unit/README.md). It plays the gear from a test console, has not run on a board, and does not join the band yet. What it has to solve shows up in others too:

- The way out is USB. The ESP32-S3 is the host and the piano the device, so the piano needs a USB port that takes MIDI. Power for such a port is often the hard part. See [the USB port](../hardware/test_module/README.md#midi-keyboard).
- Gear with 5-pin sockets only: put a bought USB MIDI adapter into the same port. It has to be class compliant, which means it works on a computer without a driver. The wire behind it still runs at 31250 baud, one note takes about 1 ms. The bridge cannot see whether anything is connected behind the adapter, it only knows the adapter. An adapter may report two ports (cables) and have one socket.
- Some gear has a setting for its USB driver. On the [Roland V51](https://static.roland.com/manuals/v51_reference/en-US/396860939398870667.html) drum module it is Generic or Vendor. Choose Generic: Vendor wants Roland's own driver, and an ESP32-S3 has none.

Gear remembers, and it has no idea of our radio. What it holds when you lose it, it holds for good:

- At every start and every time it is plugged in, send the pedal up, all notes off, and a real note off for each of the 128 keys. Some gear ignores "all notes off". Then choose its sound again.
- On `rest()`, `gone()` and `left()` send a real note off for every key that is down, the pedal up and the wheels to the middle.
- Remember for each key which note went out, and on which channel. If somebody changes transpose or channel while a key is down, its end still has to fit its start.
- Keep room for the ends in the queue to the gear. When it is full refuse a new note, never an end.
- A note that waited for long is better left out. Its end never is.
- Of a wheel send only the newest position, or it fills the line.
- Do not pass on controllers 6, 38 and 96 to 101. They can detune the gear, and it stays that way.
- A program change without a bank is picked out of the bank that was chosen last. Send bank 0/0 before it.
- Do not pass on controllers 122 and 124 to 127. They switch off the gear's own keys, or change how it takes channels and how many notes it plays, and it stays that way.
- The sound comes later than from the other instruments, because the piano takes its own time. The protocol has a timing offset of up to 500 ms for loops. No firmware has it yet, and for live playing nothing can help.
- The other way round, from the keys of the piano to the main board, the protocol has no message yet.

## Checklist

- No call from the band waits, allocates or prints.
- Every key ends on `rest()` and `gone()`, and a note right after either of them still plays.
- Settings are written to flash by another task, 2 s after the last change.
- Setting numbers start at 16, are written down, and never change.
- Every value from outside is checked before it is used.
- Names are short enough: 31 bytes for a setting, 23 for the instrument.
- It comes back after a power cut on either side.
- It makes no sound at power-up, and no click when a note ends.
- The speaker does not touch GND, and nothing uses GPIO 33 to 37.
- No passwords, addresses or paths of your PC are in what you publish.
- The licence is in order, see below.

For a coding tool: also read `common/band_protocol.h`, `host/esp32-web/main/band_unit.h` and `band_radio.h` before writing. If this page and a header differ, the header is right. Do not call a function you did not find in a header.

## Licence, in plain words

- The code here is GPL-3.0-or-later. An instrument built on it is too.
- For yourself: do what you like, and nobody has to see it.
- If you pass on the firmware, or a device with it, the source of exactly that version comes with it, or a written offer to hand it over. Add the licence text, and keep the notices that are there.
- In a product for consumers the buyer also has to get what it takes to install a changed firmware.
- Files you write carry your own name. Keep ours in the files you took.
- Drawings and boards under `hardware/` have another licence, CERN-OHL-S-2.0.

This is a summary and not legal advice. The text in [LICENSE](../LICENSE) counts.

## What is planned

After the current round the shared parts come out of the firmware of the SID into a folder of their own. The Synth and the MIDI bridge are the first two to use it. The proposal, nothing of it decided:

- An ESP-IDF component in this repository with the radio, joining, Wi-Fi with its setup page, web server, updates, settings, light, USB keyboard and the test tools.
- You would write one class much like the one above, and `app_main()` with one call that starts everything.
- An instrument would get a page of its own from its list of settings, without writing any HTML.
- A template folder to copy.

What is in the way today, all in `host/esp32-web/main/`:

- `web.cpp` knows the tunes, sounds and serial link of the SID, and asks in about 20 places whether it is the main board.
- `settings.cpp` has one fixed table with the settings of the SID in it.
- `unit.cpp` joins `BandUnit` to the radio, and calls the player, sounds and profiles of the SID directly.
- `wifi.cpp` gets the names of the networks and what it calls in others when it is compiled.
- `usb_midi.cpp` needs functions of `midi.h`, which is the keyboard code of the SID. Nothing else: an instrument whose own keyboard can also play the band when the main board asks for it (PORT) hands it three functions with `usb_midi::use_port()` before `usb_midi::start()`, as `main.cpp` of the SID does with those of `sid_unit.cpp`. Without that call everything is played on the instrument itself. Such an instrument lists setting 6, a switch "Band uses the keyboard here" that is on from the start and kept over restarts, and returns it from `shares_port()` of `BandUnit::Host`: while it is false, `BandUnit` keeps the port at 0 whatever the main board asks. The SID does it in `sid_unit.cpp`.
- The list of files, the flash layout and the build options belong to one project.

Clean already: `common/`, `band_unit`, `band_radio`, `band_net.h`, `status_light`, `text` and `portal`.

The order of the work is in [plan.md](plan.md).
