/*
 * wifi.h
 * Description: own hotspot on first start, joins a home network from the page, hotspot returns on failure
 * Status: complete, not yet run on hardware
 * Required: ESP-IDF 5.4 (esp_wifi, nvs_flash)
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <string>

#include "util.h"

namespace wifi {

#ifdef QSID_MAIN_BOARD
constexpr const char *kHostName = "quantumband";
constexpr const char *kHotspotPrefix = "QuantumBand-";  // the units look for it
constexpr int kMostDevices = 15;  // asked for, all that ESP-IDF allows: 8 units, and who looks at the page
constexpr bool kStaysOn = true;   // the units are on it
constexpr bool kMany = false;     // one is enough for a band
#else
// Other instruments that use this code set their own names with these two
#ifndef QSID_HOST_NAME
#define QSID_HOST_NAME "quantumsid"
#endif
#ifndef QSID_HOTSPOT_PREFIX
#define QSID_HOTSPOT_PREFIX "QuantumSID-"
#endif
constexpr const char *kHostName = QSID_HOST_NAME;
constexpr const char *kHotspotPrefix = QSID_HOTSPOT_PREFIX;
constexpr int kMostDevices = 4;
constexpr bool kStaysOn = false;  // the hotspot goes off once the home network is joined
constexpr bool kMany = true;      // several in one band, so each has a name of its own
#endif

void tick();  // housekeeping task, a few times a second

// This board as a unit of a band. While ssid is set it belongs on the hotspot of that main
// board, and the home network rests. From the task that calls tick(), each time before it.
struct Band {
    char ssid[33];
    uint8_t address[6];  // of that hotspot. Anybody can open one with the same name
    uint8_t channel;     // where the main board was last, 0 for not known
    bool busy;        // somebody plays: no change of network now
    bool holding;     // a key is held. Then busy is set too
    uint32_t choice;  // another number when somebody has chosen again
    int64_t heard;    // when the radio last heard the main board, 0 for never
    bool free;        // nobody has this unit, so that any main board may take it
    int64_t called;   // when one last looked for units, 0 for never
};
void band(const Band &now);
void start(const Band &first = {});  // what band() would get, so that no other network is tried first
uint32_t band_address();  // this board's on that hotspot, 0 for none yet
void main_boards_json(Json &j, const char *key);  // what the last scan found

bool reachable();  // the hotspot is up, or the home network has given an address

void scan();  // starts a scan, results appear in to_json()
bool join(const std::string &ssid, const std::string &password);
bool again();  // tries the stored network now, false without one or in a band
void forget();

// Passwords are never part of this
void to_json(Json &j, const char *key, bool with_networks);

// Addresses for the name service: IPv4 and mask in network byte order, 0 if down
struct Address {
    uint32_t ip, mask;
};
Address hotspot_address();
std::string hotspot_name();
const char *own_name();  // kHostName, with the four characters of the hotspot's name where there are many
uint32_t hotspot_run();  // 0 while the hotspot is off, and another number each time it starts
bool hotspot_interface(char (&name)[6]);  // false while it has none
Address home_address();
int hotspot_devices();  // how many have joined the hotspot, -1 while it is off
int hotspot_room();     // how many it takes, as the driver has it. 0 for not known yet

}  // namespace wifi
