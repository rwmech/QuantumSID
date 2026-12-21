/*
 * synth.h
 * Description: the interface of the sound part. A keyboard, the radio, a page or a looper only
 *              need this file
 * Status: complete, not yet run on hardware
 * Required: engine.h, audio.h
 *
 * Every call is safe from any task and returns at once. Values out of range are ignored.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

#include "audio.h"

namespace synth {

bool start();  // starts the audio too

void note_on(uint8_t note, uint8_t velocity);    // keys 1 to 127, velocity 0 is a key up
void note_off(uint8_t note);
void bend(int value);                            // -8192 to 8191
void controller(uint8_t number, uint8_t value);  // 1, 7, 11, 64, 74, 120, 121, 123
void sustain(bool down);
void release();  // lets go of everything and puts every controller back, for an unplugged keyboard
void stop();     // silence at once, also ends a demo or a load test

int count();
const char *name(int sound);  // null past the end
const char *group(int sound);
void choose(int sound);
void choose_patch(int number);  // bench image only: one of AMY's own, 0 to 256
void voices(int number);        // 1 to 32, less if the sound does not fit that often
void volume(int percent);       // 0 to 100
void mute(bool on);             // silent, and the volume stays where it is
void demo(int sound);           // chooses it and plays its piece

constexpr int kAllSounds = -1;
void load_test(int sound, int notes);  // prints a table on the console. One sound or kAllSounds

struct State {
    int sound;  // -1: one of AMY's own, or nothing
    int voices;
    int max_voices;
    int held_back;      // voices that the sound did not get, as the memory was short. Without PSRAM only
    int volume;
    bool demo, testing, muted;
    int held;           // keys and the pedal that are down, of a keyboard here and of the band. Not of a demo
    uint32_t missed;    // since the start, without load tests
    uint32_t refused;   // times AMY got no memory since the start: a note or a sound is missing then
    audio::Stats load;  // of the last half second
};
State state();

}  // namespace synth
