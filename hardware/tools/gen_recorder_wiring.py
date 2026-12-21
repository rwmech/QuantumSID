#!/usr/bin/env python3
# =============================================================================
# File:        gen_recorder_wiring.py
# Description: Draws the jumper wiring of the recorder: ESP32-S3 N16R8 dev
#              board, PCM1808 ADC module for the line in, PCM5102A DAC module
#              for the line out, and a 3.5 mm jack breakout.
#              Writes hardware/recorder/wiring.png. The design is in
#              docs/recorder.md, the parts in hardware/recorder/README.md.
#              The DAC is on I2S0 (GPIO 4, 5, 6), the ADC on I2S1 (GPIO 41,
#              1, 42, 2), so every pin takes one jumper and nothing is split.
# Status:      Complete listing
# Requires:    matplotlib, wiring_kit.py beside it
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: CERN-OHL-S-2.0
# =============================================================================
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wiring_kit import Sheet, s3_board, dac_board  # noqa: E402

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "recorder")

E, D, A, J = "ESP", "DAC", "ADC", "JACK"
# The PCM1808 module: one row of pins towards the ESP32, one on the far side, the inputs on top.
# Names as on the common module, seen in its documentation; makes differ.
ADC_NEAR = ["BCK", "OUT", "LRC", "SCK", "GND#a", "3.3V#a"]
ADC_FAR = ["FMT", "MD1", "MD0", "GND#b", "3.3V#b", "5V"]
ADC_IN = ["R", "G", "L"]
JACK_PINS = ["RING1", "SLEEVE", "TIP", "RING2"]


def main():
    s = Sheet(size=(21, 15))
    s3_board(s, E, 92, 82)
    dac_board(s, D, 52, 81, ["VIN", "GND", "LCK", "DIN", "BCK", "SCK"])

    s.column(A, ADC_NEAR, 130, 72.4, 3.2, "r")
    s.column(A, ADC_FAR, 156, 72.4, 3.2, "l")
    s.row(A, ADC_IN, 139, 77.5, 4, "d")
    s.board(128, 53, 30, 27, "#1e5631", "PCM1808", 143, 61.5, size=12)
    s.text(143, 57.5, "ADC module", color="#dddddd", fontsize=9, ha="center", va="center")

    s.row(J, JACK_PINS, 139, 87, 4, "u")
    s.board(135.5, 86, 19, 8.5, "#a32b2b", "", 0, 0)
    s.text(145, 97.5, "3.5 mm jack breakout: line in", fontsize=10, ha="center", va="center")

    W = s.wire
    W(1, (E, "5V"), (A, "5V"), "red", "#d62728", [(88, 18), (88, 5), (164, 5), (164, 56.4)], (126, 5),
      "ESP32 5V to ADC 5V")
    W(2, (E, "3V3#a"), (A, "3.3V#b"), "orange", "#ff7f0e", [(88.5, 82), (88.5, 99.5), (162, 99.5), (162, 59.6)],
      (126, 99.5), "ESP32 3V3 to ADC 3.3V")
    W(3, (E, "G#b"), (A, "GND#a"), "black", "#222222", [(125, 18), (125, 59.6)], (125, 40),
      "ESP32 G to ADC GND")
    W(4, (E, "41"), (A, "SCK"), "pink", "#e377c2", [], (123, 62.8), "ESP32 41 to ADC SCK")
    W(5, (E, "1"), (A, "BCK"), "yellow", "#d9a400", [], (123, 72.4), "ESP32 1 to ADC BCK")
    W(6, (E, "42"), (A, "LRC"), "green", "#2ca02c", [], (123, 66), "ESP32 42 to ADC LRC")
    W(7, (A, "OUT"), (E, "2"), "purple", "#9467bd", [], (123, 69.2), "ADC OUT to ESP32 2")
    W(8, (E, "3V3#b"), (D, "VIN"), "dark red", "#8b1a1a", [(62.5, 78.8), (62.5, 81)], (77, 78.8),
      "ESP32 3V3 to DAC VIN")
    W(9, (E, "G#a"), (D, "GND"), "brown", "#8c564b", [(121, 82), (121, 92), (56.5, 92), (56.5, 77.8)],
      (104, 92), "ESP32 G to DAC GND")
    W(10, (E, "6"), (D, "BCK"), "olive", "#9a9a1e", [(55, 66), (55, 68.2)], (77, 66), "ESP32 6 to DAC BCK")
    W(11, (E, "4"), (D, "LCK"), "teal", "#17becf", [(60, 72.4), (60, 74.6)], (77, 72.4), "ESP32 4 to DAC LCK")
    W(12, (E, "5"), (D, "DIN"), "blue", "#1f77b4", [(57.5, 69.2), (57.5, 71.4)], (77, 69.2),
      "ESP32 5 to DAC DIN")
    W(13, (J, "TIP"), (A, "L"), "grey", "#7f7f7f", [], (147, 82.5), "jack TIP to ADC L")
    W(14, (J, "RING1"), (A, "R"), "sky blue", "#56b4e9", [], (139, 82.5), "jack RING1 to ADC R")
    W(15, (J, "SLEEVE"), (A, "G"), "dark grey", "#4d4d4d", [], (143, 82.5), "jack SLEEVE to ADC G")

    s.render(OUT, "wiring", "QuantumSID recorder wiring",
             "15 female jumpers, no breadboard, no resistors. Boards seen from above. "
             "Pin order differs between makes: wire by the printed names.",
             [(134, 0, "Do not connect", "#b00000",
               ["ADC FMT, MD0, MD1: no wire, the module holds them low",
                "DAC SCK: no wire, close the pad beside it",
                "No 5V on any 3V3 or GPIO pin",
                "No guitar or microphone straight into line in",
                "Line out never into a speaker"]),
              (134, -19, "Set before power-up", "#222222",
               ["DAC pads on the back: FLT L, DEMP L, XSMT H, FMT L",
                "ADC: I2S, slave, 64 bit clocks a frame"])],
             xlim=(20, 172), ylim=(-26, 112), list_top=0, cols=3, col_w=37)


if __name__ == "__main__":
    main()
