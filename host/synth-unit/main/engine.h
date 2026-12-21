/*
 * engine.h
 * Description: one AMY synth with the sounds of sounds.h. Everything that knows AMY is in here
 * Status: complete, tested on a PC by tests/
 * Required: AMY (third_party/amy), sounds.h
 *
 * Not safe from several tasks: call it from one, synth.h does that. What renders is the other
 * side, audio.cpp on the board and tests/render.cpp on a PC.
 *
 * Copyright (C) 2026 Robert Mech
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <stdint.h>

namespace engine {

constexpr int kMaxVoices = 32;  // AMY's limit for one synth

// balance: the voices are dealt out to both halves of the oscillators, one for each core
bool start(bool balance);

// index into sounds::kTable. voices 0 takes the number in the table. False if it does not exist
// or memory ran out. Then the sound from before plays on, or nothing if that no longer fits either.
// The controllers stay where they are.
bool choose(int index, int voices = 0);
#ifdef QSID_UPSTREAM_SOUNDS
bool choose_amy_patch(int number);  // 0 to 256, to look through AMY's own
#endif
int chosen();
int voices();
int max_voices();  // as many as fit for the chosen sound
uint32_t refused();  // how often AMY got no memory since the start
int held_back();     // voices that the last load left out, without PSRAM, to leave memory to the Wi-Fi

// Everything is in MIDI units and out of range values are ignored. Key 0 does not exist in AMY.
void note_on(int note, int velocity);
void note_off(int note);
void bend(int value);  // -8192 to 8191, two semitones
void controller(int number, int value);  // 1, 7, 11, 64, 74, 120, 121, 123
void all_off();  // lets go of every key and the pedal, the sounds fade as they do
bool silence();  // ends every sound at once. False if memory ran out, and then nothing plays

}  // namespace engine
