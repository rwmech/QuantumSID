#!/usr/bin/env python3
# =============================================================================
# File:        gen_line_out_wiring.py
# Description: Draws a PCM5102A line out beside the MAX98357A amp of each
#              instrument, on the same three I2S wires:
#              hardware/line_out/sid.png        the SID (RP2350-Zero, amp, ESP32-S3)
#              hardware/line_out/synth.png      the synth on a stock ESP32 (DevKitC V4)
#              hardware/line_out/synth_s3.png   the synth on an ESP32-S3
#              The three I2S pins of the board already carry a jumper to the
#              amp, so the DAC hangs on a split of each: a Y jumper or one row
#              of a small breadboard. A dot in the picture is such a split.
#              Parts and settings: hardware/line_out/README.md.
# Status:      Complete listing
# Requires:    matplotlib, wiring_kit.py beside it
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: CERN-OHL-S-2.0
# =============================================================================
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wiring_kit import Sheet, s3_board, AMP_PINS, WROOM_LEFT, WROOM_RIGHT  # noqa: E402

OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "line_out")

SPLIT_NOTE = ("A dot is a split: a Y jumper, or three female/male jumpers in one row of a small breadboard. "
              "Wire by the printed pin names.")
DAC_SET = ["DAC pads on the back: FLT L, DEMP L, XSMT H, FMT L",
           "Speaker and line out sound together. Unplug the",
           "speaker while the line out is recorded"]


def dac(s, x, y, order, side, title_x, jack):
    """The purple PCM5102A module: pins in a column at x from y down, labels on `side`."""
    s.column("DAC", order, x, y, 3.2, side)
    if side == "r":
        s.board(x - 2, y - 18.5, 18, 21.5, "#4b2a7b", "PCM5102A", title_x, y - 6, rotation=90, size=12)
    else:
        s.board(x - 16, y - 18.5, 18, 21.5, "#4b2a7b", "PCM5102A", title_x, y - 6, rotation=90, size=12)
    jx, jy = jack
    s.box(jx, jy, 4.5, 7, "line\nout", jx + 2.25, jy + 3.5, 8)


def speaker(s, x, y_plus, y_minus, amp_x):
    s.box(x, y_minus - 2, 6, 9, "4 or 8\nohm\nspeaker", x + 3, y_minus + 2.5, 8, "#444444", "white")
    for yy, sign in ((y_plus, "+"), (y_minus, "-")):
        s.line([x + 6, amp_x], [yy, yy])
        s.text((x + 6 + amp_x) / 2, yy + 0.4, sign, fontsize=11, ha="center", va="bottom")


def sid():
    s = Sheet(size=(19, 14.5))
    Z, A, E, D = "ZERO", "AMP", "ESP", "DAC"
    s.column(Z, ["5V", "GND", "3V3", "GP29", "GP28", "GP27", "GP26", "GP15", "GP14"], 40, 78, 3.2, "r")
    s.column(Z, ["GP0", "GP1", "GP2", "GP3", "GP4", "GP5", "GP6", "GP7", "GP8"], 62, 78, 3.2, "l")
    s.row(Z, ["GP13", "GP12", "GP11", "GP10", "GP9"], 44.6, 43.5, 3.2, "u")
    s.board(38, 41.5, 26, 39.5, "#1d3a5f", "RP2350-\nZero", 51, 67, "USB-C at top")
    s.box(47.5, 79.5, 7, 4, "USB-C", 51, 81.5)
    s.column(A, AMP_PINS, 20, 48, 3.2, "l")
    s.board(5, 26.5, 17, 24, "#5b2a6e", "MAX98357A", 8.5, 38.5, rotation=90)
    speaker(s, -9, 39.5, 35.5, 5.2)
    s3_board(s, E, 92, 82)
    dac(s, 60, 27, ["SCK", "BCK", "DIN", "LCK", "GND", "VIN"], "r", 69.5, (71.5, 11))

    W = s.wire
    # The wires of hardware/test_module/wiring.png, unchanged
    W(1, (Z, "5V"), (A, "VIN"), "red", "#d62728", [(2.2, 78), (2.2, 23), (25.5, 23), (25.5, 28.8)], (2.2, 60),
      "Zero 5V to Amp VIN")
    W(2, (Z, "GP9"), (A, "BCLK"), "yellow", "#d9a400", [(57.4, 32), (31, 32), (31, 44.8)], (40, 32),
      "Zero GP9 to Amp BCLK")
    W(3, (Z, "GP10"), (A, "LRC"), "green", "#2ca02c", [(54.2, 35), (34, 35), (34, 48)], (47, 35),
      "Zero GP10 to Amp LRC")
    W(4, (Z, "GP11"), (A, "DIN"), "blue", "#1f77b4", [(51, 38), (28, 38), (28, 41.6)], (48.5, 38),
      "Zero GP11 to Amp DIN")
    W(5, (Z, "GND"), (E, "GND"), "black", "#222222", [(35, 74.8), (35, 88), (80, 88), (80, 14.8)], (66, 88),
      "Zero GND to ESP32 GND")
    W(6, (A, "GND"), (E, "G#b"), "brown", "#8c564b", [(28, 32), (28, 3), (124, 3), (124, 18)], (104, 3),
      "Amp GND to ESP32 G")
    W(7, (Z, "GP0"), (E, "16"), "orange", "#ff7f0e", [(76, 78), (76, 56.4)], (84, 56.4), "Zero GP0 to ESP32 16")
    W(8, (Z, "GP1"), (E, "17"), "purple", "#9467bd", [(73, 74.8), (73, 53.2)], (84, 53.2), "Zero GP1 to ESP32 17")
    W(9, (Z, "GP2"), (E, "18"), "grey", "#7f7f7f", [(70, 71.6), (70, 50)], (84, 50), "Zero GP2 to ESP32 18")
    # The line out
    W(10, ("split", 2, (50, 32)), (D, "BCK"), "yellow", "#d9a400", [(50, 23.8)], (50, 27.5),
      "split of 2 to DAC BCK")
    W(11, ("split", 3, (38, 35)), (D, "LCK"), "green", "#2ca02c", [(38, 17.4)], (38, 24), "split of 3 to DAC LCK")
    W(12, ("split", 4, (44, 38)), (D, "DIN"), "blue", "#1f77b4", [(44, 20.6)], (44, 27.5), "split of 4 to DAC DIN")
    W(13, (E, "5V"), (D, "VIN"), "pink", "#e377c2", [(84, 18), (84, 7.5), (56, 7.5), (56, 11)], (70, 7.5),
      "ESP32 5V to DAC VIN")
    W(14, (E, "G#c"), (D, "GND"), "dark grey", "#4d4d4d", [(120, 14.8), (120, 5.5), (48, 5.5), (48, 14.2)],
      (90, 5.5), "ESP32 G to DAC GND")

    s.render(OUT, "sid", "SID with a line out",
             "The test module of hardware/test_module, wires 1 to 9 as there, and a PCM5102A on the same I2S wires. "
             + SPLIT_NOTE.split(". ")[0] + ".",
             [(-9, -21, "Do not connect", "#b00000",
               ["No 5V or 3V3 wire between Zero and ESP32",
                "Amp GAIN and SD stay empty",
                "Neither speaker terminal goes to GND",
                "DAC SCK: no wire, close the pad beside it",
                "Line out only into a line input"]),
              (60, -21, "Set before power-up", "#222222", DAC_SET)],
             xlim=(-11, 140), ylim=(-40, 108), list_top=-1, cols=3, col_w=42)


def synth_esp32():
    s = Sheet(size=(19, 14.5))
    A, E, D = "AMP", "ESP", "DAC"
    s.column(E, WROOM_LEFT, 92, 82, 3.2, "r")
    s.column(E, WROOM_RIGHT, 116, 82, 3.2, "l")
    s.board(90, 20, 28, 65, "#26262b", "ESP32\nDevKitC", 104, 58, "antenna at top")
    s.box(97, 70, 14, 14, "WROOM-32", 104, 77, 9, "#b9b9b9")
    s.box(100.5, 16, 7, 4, "USB", 104, 18)
    s.column(A, AMP_PINS, 34, 62, 3.2, "l")
    s.board(19, 40.5, 17, 24, "#5b2a6e", "MAX98357A", 22.5, 52.5, rotation=90)
    speaker(s, 4, 55.5, 51.5, 19.2)
    dac(s, 34, 87, ["VIN", "GND", "LCK", "DIN", "BCK", "SCK"], "l", 21.5, (12.5, 74))

    W = s.wire
    W(1, (E, "5V"), (A, "VIN"), "red", "#d62728", [(50, 24.4), (50, 42.8)], (70, 24.4), "ESP32 5V to Amp VIN")
    W(2, (E, "IO26"), (A, "BCLK"), "yellow", "#d9a400", [(60, 53.2), (60, 58.8)], (76, 53.2),
      "ESP32 IO26 to Amp BCLK")
    W(3, (E, "IO25"), (A, "LRC"), "green", "#2ca02c", [(64, 56.4), (64, 62)], (80, 56.4), "ESP32 IO25 to Amp LRC")
    W(4, (E, "IO27"), (A, "DIN"), "blue", "#1f77b4", [(56, 50), (56, 55.6)], (72, 50), "ESP32 IO27 to Amp DIN")
    W(5, (E, "GND#a"), (A, "GND"), "black", "#222222", [(53, 40.4), (53, 46)], (66, 40.4), "ESP32 GND to Amp GND")
    W(6, ("split", 2, (42, 58.8)), (D, "BCK"), "yellow", "#d9a400", [(42, 74.2)], (42, 68), "split of 2 to DAC BCK")
    W(7, ("split", 3, (48, 62)), (D, "LCK"), "green", "#2ca02c", [(48, 80.6)], (48, 71), "split of 3 to DAC LCK")
    W(8, ("split", 4, (45, 55.6)), (D, "DIN"), "blue", "#1f77b4", [(45, 77.4)], (45, 66), "split of 4 to DAC DIN")
    W(9, (E, "3V3"), (D, "VIN"), "pink", "#e377c2", [(60, 82), (60, 87)], (76, 82), "ESP32 3V3 to DAC VIN")
    W(10, (E, "GND#b"), (D, "GND"), "dark grey", "#4d4d4d", [(121, 82), (121, 93), (38, 93), (38, 83.8)],
      (80, 93), "ESP32 GND to DAC GND")

    s.render(OUT, "synth", "Synth on a stock ESP32 with a line out",
             "ESP32-DevKitC V4 (38 pins), I2S pins of host/synth-unit: LRC IO25, BCLK IO26, DIN IO27. "
             + SPLIT_NOTE.split(". ")[0] + ".",
             [(96, 12, "Do not connect", "#b00000",
               ["Amp GAIN and SD stay empty",
                "Neither speaker terminal goes to GND",
                "DAC SCK: no wire, close the pad beside it",
                "Line out only into a line input"]),
              (96, -4, "Set before power-up", "#222222", DAC_SET)],
             xlim=(2, 140), ylim=(-13, 104), list_top=12, cols=2, col_w=46)


def synth_s3():
    s = Sheet(size=(19, 14.5))
    A, E, D = "AMP", "ESP", "DAC"
    s3_board(s, E, 92, 82)
    s.column(A, AMP_PINS, 34, 62, 3.2, "l")
    s.board(19, 40.5, 17, 24, "#5b2a6e", "MAX98357A", 22.5, 52.5, rotation=90)
    speaker(s, 4, 55.5, 51.5, 19.2)
    dac(s, 34, 89, ["VIN", "GND", "LCK", "DIN", "BCK", "SCK"], "l", 21.5, (12.5, 76))

    W = s.wire
    # As in hardware/synth_unit/wiring.png, with the amp 4 units lower
    W(1, (E, "5V"), (A, "VIN"), "red", "#d62728", [(50, 18), (50, 42.8)], (70, 18), "ESP32 5V to Amp VIN")
    W(2, (E, "4"), (A, "BCLK"), "yellow", "#d9a400", [(58, 72.4), (58, 58.8)], (76, 72.4), "ESP32 4 to Amp BCLK")
    W(3, (E, "5"), (A, "LRC"), "green", "#2ca02c", [(54, 69.2), (54, 62)], (76, 69.2), "ESP32 5 to Amp LRC")
    W(4, (E, "6"), (A, "DIN"), "blue", "#1f77b4", [(62, 66), (62, 55.6)], (76, 66), "ESP32 6 to Amp DIN")
    W(5, (E, "GND"), (A, "GND"), "black", "#222222", [(46, 14.8), (46, 46)], (70, 14.8), "ESP32 GND to Amp GND")
    W(6, ("split", 2, (66, 72.4)), (D, "BCK"), "yellow", "#d9a400", [(66, 76.2)], (50, 76.2),
      "split of 2 to DAC BCK")
    W(7, ("split", 3, (56, 69.2)), (D, "LCK"), "green", "#2ca02c", [(56, 82.6)], (45, 82.6), "split of 3 to DAC LCK")
    W(8, ("split", 4, (70, 66)), (D, "DIN"), "blue", "#1f77b4", [(70, 79.4)], (70, 74), "split of 4 to DAC DIN")
    W(9, (E, "3V3#a"), (D, "VIN"), "pink", "#e377c2", [(88.5, 82), (88.5, 89)], (80, 89), "ESP32 3V3 to DAC VIN")
    W(10, (E, "G#a"), (D, "GND"), "dark grey", "#4d4d4d", [(121, 82), (121, 95), (40, 95), (40, 85.8)],
      (100, 95), "ESP32 G to DAC GND")

    s.render(OUT, "synth_s3", "Synth on an ESP32-S3 with a line out",
             "ESP32-S3 N16R8 as in hardware/synth_unit: BCLK 4, LRC 5, DIN 6. "
             + SPLIT_NOTE.split(". ")[0] + ".",
             [(96, -1, "Do not connect", "#b00000",
               ["Amp GAIN and SD stay empty",
                "Neither speaker terminal goes to GND",
                "DAC SCK: no wire, close the pad beside it",
                "Line out only into a line input"]),
              (96, -17, "Set before power-up", "#222222", DAC_SET)],
             xlim=(2, 140), ylim=(-25, 106), list_top=-1, cols=2, col_w=46)


if __name__ == "__main__":
    sid()
    synth_esp32()
    synth_s3()
