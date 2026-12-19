#!/usr/bin/env python3
# =============================================================================
# File:        gen_quantumsid.py
# Description: Generates the QuantumSID v0.1 prototype board as EAGLE-format files
#              (library, schematic, board) that Fusion Electronics imports,
#              plus a JLCPCB BOM and a board preview image.
# Status:      Complete listing
# Requires:    Python 3.9+, matplotlib (preview only)
#
# Sources for dimensions:
#   RP2350-Zero:     Waveshare dimension drawing (18.00 x 23.50 mm, pin rows
#                    2.54 mm, column centres 1.38 mm from the long edges, first
#                    row 1.59 mm from the top edge, bottom row level with GP14/GP8)
#   MAX98357AETE+T:  ADI datasheet pin table (TQFN-16 3x3, T1633+4), land
#                    pattern after KiCad TQFN-16-1EP_3x3mm_P0.5mm (Maxim 21-0136)
#   SM04B-SRSS-TB:   KiCad JST_SH_SM04B-SRSS-TB_1x04-1MP_P1.00mm_Horizontal
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: CERN-OHL-S-2.0
# =============================================================================

import csv
import os
import xml.etree.ElementTree as ET
from xml.dom import minidom

OUT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))  # hardware/
BASE = "quantumsid_v0_1"
LIB = "quantumsid"
P = 2.54  # 0.1 inch pitch

# -----------------------------------------------------------------------------
# Layers (standard EAGLE set, needed in every file)
# -----------------------------------------------------------------------------
LAYERS = [
    (1, "Top", 4), (16, "Bottom", 1), (17, "Pads", 2), (18, "Vias", 2),
    (19, "Unrouted", 6), (20, "Dimension", 24), (21, "tPlace", 7),
    (22, "bPlace", 7), (23, "tOrigins", 15), (24, "bOrigins", 15),
    (25, "tNames", 7), (26, "bNames", 7), (27, "tValues", 7),
    (28, "bValues", 7), (29, "tStop", 7), (30, "bStop", 7),
    (31, "tCream", 7), (32, "bCream", 7), (35, "tGlue", 7),
    (36, "bGlue", 7), (39, "tKeepout", 4), (40, "bKeepout", 1),
    (41, "tRestrict", 4), (42, "bRestrict", 1), (43, "vRestrict", 2),
    (44, "Drills", 7), (45, "Holes", 7), (46, "Milling", 3),
    (47, "Measures", 7), (48, "Document", 7), (49, "Reference", 7),
    (51, "tDocu", 7), (52, "bDocu", 7), (91, "Nets", 2), (92, "Busses", 1),
    (93, "Pins", 2), (94, "Symbols", 4), (95, "Names", 7),
    (96, "Values", 7), (97, "Info", 7), (98, "Guide", 6),
]


def f(v):
    """Format a coordinate for XML (mm, 4 decimals, no trailing zeros)."""
    s = f"{v:.4f}".rstrip("0").rstrip(".")
    return "0" if s in ("-0", "") else s


def sub(parent, tag, **attrs):
    """Create a child element; attribute values are stringified."""
    e = ET.SubElement(parent, tag)
    for k, v in attrs.items():
        e.set(k.rstrip("_"), f(v) if isinstance(v, float) else str(v))
    return e


# -----------------------------------------------------------------------------
# Packages (footprints). Each returns (pads, smds, graphics) in mm, y up.
# pads: list of (name, x, y, drill, diameter, shape)
# smds: list of (name, x, y, dx, dy, roundness, cream)
# graphics: list of (layer, x1, y1, x2, y2, width)
# -----------------------------------------------------------------------------
def pkg_zero_socket():
    """RP2350-Zero on 2.54 mm female headers. Origin = Zero board centre."""
    left = ["5V", "GND", "3V3", "GP29", "GP28", "GP27", "GP26", "GP15", "GP14"]
    right = ["GP0", "GP1", "GP2", "GP3", "GP4", "GP5", "GP6", "GP7", "GP8"]
    bottom = ["GP13", "GP12", "GP11", "GP10", "GP9"]
    xl, xr = -9.0 + 1.38, 9.0 - 1.38          # column centres
    ytop = 11.75 - 1.59                       # first row
    pads = []
    for k, n in enumerate(left):
        pads.append((n, xl, ytop - k * P, 1.0, 1.8, "square" if k == 0 else "round"))
    for k, n in enumerate(right):
        pads.append((n, xr, ytop - k * P, 1.0, 1.8, "round"))
    ybot = ytop - 8 * P
    for k, n in enumerate(bottom):
        pads.append((n, xl + (k + 1) * P, ybot, 1.0, 1.8, "round"))
    g = []
    # Zero outline (document layer) and USB-C position
    g += rect(51, -9.0, -11.75, 9.0, 11.75, 0.1)
    g += rect(51, -4.0, 6.5, 4.33, 11.75, 0.1)
    # Header housings on silk
    g += rect(21, xl - 1.27, ybot - 1.27, xl + 1.27, ytop + 1.27, 0.15)
    g += rect(21, xr - 1.27, ybot - 1.27, xr + 1.27, ytop + 1.27, 0.15)
    g += rect(21, xl + 1.27, ybot - 1.27, xr - 1.27, ybot + 1.27, 0.15)
    return pads, [], g


def pkg_tqfn16():
    """TQFN-16 3x3 mm, 0.5 mm pitch, exposed pad (MAX98357AETE+T)."""
    smds = []
    for i in range(4):                        # pins 1-4, left side, top to bottom
        smds.append((str(1 + i), -1.4375, 0.75 - 0.5 * i, 0.825, 0.25, 25, True))
    for i in range(4):                        # pins 5-8, bottom side, left to right
        smds.append((str(5 + i), -0.75 + 0.5 * i, -1.4375, 0.25, 0.825, 25, True))
    for i in range(4):                        # pins 9-12, right side, bottom to top
        smds.append((str(9 + i), 1.4375, -0.75 + 0.5 * i, 0.825, 0.25, 25, True))
    for i in range(4):                        # pins 13-16, top side, right to left
        smds.append((str(13 + i), 0.75 - 0.5 * i, 1.4375, 0.25, 0.825, 25, True))
    smds.append(("EP", 0.0, 0.0, 1.45, 1.45, 0, True))
    g = rect(51, -1.5, -1.5, 1.5, 1.5, 0.1)
    # Silk corners and pin-1 marker, clear of pads
    for sx in (-1, 1):
        for sy in (-1, 1):
            g.append((21, sx * 1.6, sy * 1.6, sx * 1.6, sy * 1.15, 0.12))
            g.append((21, sx * 1.6, sy * 1.6, sx * 1.15, sy * 1.6, 0.12))
    g.append((21, -2.2, 1.3, -2.2, 0.9, 0.2))
    return [], smds, g


def pkg_chip(size):
    """0603 / 0805 two-terminal chip (KiCad IPC nominal land)."""
    if size == "0603":
        x, dx, dy, bx, by = 0.825, 0.8, 0.95, 0.8, 0.4
    else:
        x, dx, dy, bx, by = 0.95, 1.0, 1.45, 1.0, 0.625
    smds = [("1", -x, 0.0, dx, dy, 25, True), ("2", x, 0.0, dx, dy, 25, True)]
    g = rect(51, -bx, -by, bx, by, 0.1)
    return [], smds, g


def pkg_sod123():
    """SOD-123 diode, pad C = cathode (band end)."""
    smds = [("C", -1.65, 0.0, 0.9, 1.2, 25, True), ("A", 1.65, 0.0, 0.9, 1.2, 25, True)]
    g = rect(51, -1.4, -0.8, 1.4, 0.8, 0.1)
    g += [(21, -0.9, 0.95, 0.9, 0.95, 0.15), (21, -0.9, -0.95, 0.9, -0.95, 0.15),
          (21, -0.6, 0.95, -0.6, -0.95, 0.3)]
    return [], smds, g


def pkg_jst_sh4():
    """JST SM04B-SRSS-TB right angle, mating face toward -y."""
    smds = [(str(i + 1), -1.5 + i, 2.0, 0.6, 1.55, 25, True) for i in range(4)]
    smds += [("MP1", -2.8, -1.875, 1.2, 1.8, 20, True), ("MP2", 2.8, -1.875, 1.2, 1.8, 20, True)]
    g = rect(51, -3.0, -2.575, 3.0, 1.675, 0.1)
    g += [(21, -2.0, -2.7, 2.0, -2.7, 0.15), (21, -2.2, 1.1, -2.2, 0.4, 0.15)]
    return [], smds, g


def pkg_hdr_1xn(n):
    """1xN 2.54 mm male header, pin 1 at x = 0, running +x."""
    pads = [(str(i + 1), i * P, 0.0, 1.0, 1.7, "square" if i == 0 else "round") for i in range(n)]
    g = rect(21, -1.27, -1.27, (n - 1) * P + 1.27, 1.27, 0.15)
    return pads, [], g


def pkg_term2_3_5():
    """2-pin 3.5 mm pitch screw terminal, pins along y, wire entry toward +x."""
    pads = [("1", 0.0, 1.75, 1.2, 2.2, "square"), ("2", 0.0, -1.75, 1.2, 2.2, "round")]
    g = rect(21, -3.6, -3.6, 3.6, 3.6, 0.15)
    g += [(21, 3.6, -3.0, 4.2, -3.0, 0.15), (21, 3.6, 3.0, 4.2, 3.0, 0.15)]
    return pads, [], g


def pkg_amp_breakout():
    """MAX98357A breakout (Adafruit-pattern clone) on a 1x7 female header.

    Header runs along y, pin 1 (LRC) at the top; the breakout body and its
    speaker terminal extend toward +x. Body outline 17.8 x 19.4 mm is the
    Adafruit board size: check against the clone before ordering."""
    names = ["LRC", "BCLK", "DIN", "GAIN", "SD", "GND", "VIN"]
    pads = [(n, 0.0, (3 - i) * P, 1.0, 1.8, "square" if i == 0 else "round")
            for i, n in enumerate(names)]
    g = rect(21, -1.27, -3.5 * P, 1.27, 3.5 * P, 0.15)
    g += rect(51, -1.27, -8.9, 18.13, 8.9, 0.1)
    g += [(51, 14.0, -3.0, 18.13, -3.0, 0.1), (51, 14.0, 3.0, 18.13, 3.0, 0.1)]
    return pads, [], g


def pkg_sj2():
    """2-pad solder jumper, open by default, no paste."""
    smds = [("1", -0.55, 0.0, 0.8, 1.2, 0, False), ("2", 0.55, 0.0, 0.8, 1.2, 0, False)]
    g = rect(21, -1.2, -0.9, 1.2, 0.9, 0.12)
    return [], smds, g


def rect(layer, x1, y1, x2, y2, w):
    return [(layer, x1, y1, x2, y1, w), (layer, x2, y1, x2, y2, w),
            (layer, x2, y2, x1, y2, w), (layer, x1, y2, x1, y1, w)]


PACKAGES = {
    "ZERO_SOCKET": (pkg_zero_socket, "RP2350-Zero on female headers (Waveshare outline)"),
    "R0603": (lambda: pkg_chip("0603"), "0603 chip"),
    "SOD123": (pkg_sod123, "SOD-123 diode"),
    "JST_SH4_RA": (pkg_jst_sh4, "JST SH 4-pin SM04B-SRSS-TB (Qwiic/STEMMA QT)"),
    "HDR_1X7": (lambda: pkg_hdr_1xn(7), "1x7 2.54 mm header"),
    "SJ2": (pkg_sj2, "2-pad solder jumper, open"),
    "AMP_BRK_1X7": (pkg_amp_breakout, "MAX98357A I2S amp breakout on 1x7 socket"),
}

# -----------------------------------------------------------------------------
# Symbols and devices. "pins" lists pin names per symbol side, top to bottom.
# Pin order on a symbol is chosen so the schematic wires run straight;
# it has nothing to do with physical pin order (connects map pin -> pads).
# "small" symbols are 2-pin parts with short pins at +/- 2 grid.
# Supply devicesets have no package and exist only on the schematic.
# -----------------------------------------------------------------------------
G = P  # schematic grid unit, 0.1 inch

ZERO_LEFT = ["5V", "3V3", "GND", "GP26", "GP27", "GP28", "GP29"]
ZERO_RIGHT = ["GP4", "GP5", "GP0", "GP1", "GP2", "GP3", "GP9", "GP10", "GP11",
              "GP6", "GP7", "GP8", "GP12", "GP13", "GP14", "GP15"]

DEVICESETS = {
    "RP2350-ZERO": {
        "prefix": "U", "pins": {"L": ZERO_LEFT, "R": ZERO_RIGHT},
        "devices": {"": ("ZERO_SOCKET", {p: p for p in ZERO_LEFT + ZERO_RIGHT})},
    },
    "MAX98357_BRK": {
        "prefix": "U",
        "pins": {"L": ["BCLK", "LRC", "DIN", "SD", "GAIN", "VIN", "GND"], "R": []},
        "devices": {"": ("AMP_BRK_1X7", {n: n for n in
                                         ["LRC", "BCLK", "DIN", "GAIN", "SD", "GND", "VIN"]})},
    },
    "R": {"prefix": "R", "small": True, "pins": {"L": ["1"], "R": ["2"]},
          "devices": {"0603": ("R0603", {"1": "1", "2": "2"})}},
    "SCHOTTKY": {"prefix": "D", "small": True, "pins": {"L": ["A"], "R": ["C"]},
                 "devices": {"": ("SOD123", {"A": "A", "C": "C"})}},
    "QWIIC": {"prefix": "J", "pins": {"L": ["3V3", "SDA", "SCL"], "R": ["GND", "SHIELD"]},
              "devices": {"": ("JST_SH4_RA", {"GND": "1", "3V3": "2", "SDA": "3", "SCL": "4",
                                              "SHIELD": "MP1 MP2"})}},
    "HOST_HDR": {"prefix": "J", "pins": {"L": ["SDA", "SCL", "TX", "RX", "BUSY"], "R": ["5V", "GND"]},
                 "devices": {"": ("HDR_1X7", {"5V": "1", "GND": "2", "TX": "3", "RX": "4",
                                              "SDA": "5", "SCL": "6", "BUSY": "7"})}},
    "SOLDERJUMPER": {"prefix": "SJ", "small": True, "pins": {"L": ["1"], "R": ["2"]},
                     "devices": {"": ("SJ2", {"1": "1", "2": "2"})}},
}
SUPPLIES = {"GND": "down", "+5V": "up", "+3V3": "up"}


def all_pins(ds):
    return DEVICESETS[ds]["pins"]["L"] + DEVICESETS[ds]["pins"]["R"]


def symbol_pins(ds):
    """Pin connection points (mm, symbol origin) and rotation for a deviceset.

    Returns (pins, half_w, top, rows, pin_len_name) where pins maps
    name -> (x, y, rot)."""
    spec = DEVICESETS[ds]
    left, right = spec["pins"]["L"], spec["pins"]["R"]
    rows = max(len(left), len(right))
    small = spec.get("small", False)
    half_w = 1 * G if small else 3 * G
    plen = 1 * G if small else 2 * G
    top = (rows - 1) * G / 2
    out = {}
    for i, p in enumerate(left):
        out[p] = (-(half_w + plen), round(top - i * G, 4), "R0")
    for i, p in enumerate(right):
        out[p] = (half_w + plen, round(top - i * G, 4), "R180")
    return out, half_w, top, rows, ("short" if small else "middle")


# -----------------------------------------------------------------------------
# The design: parts, values, attributes, nets, board placement
# -----------------------------------------------------------------------------
PARTS = {
    # name: (deviceset, device, value, LCSC or None, unused, brd(x,y,rot))
    "U1": ("RP2350-ZERO", "", "RP2350-Zero", None, None, (11.0, 17.25, "R0")),
    "U2": ("MAX98357_BRK", "", "MAX98357A breakout", None, None, (22.0, 19.38, "R0")),
    "D1": ("SCHOTTKY", "", "B5819W", "C8598", None, (26.0, 8.0, "R180")),
    "R2": ("R", "0603", "4.7k", "C23162", None, (26.6, 4.2, "R90")),
    "R3": ("R", "0603", "4.7k", "C23162", None, (28.4, 4.2, "R90")),
    "SJ1": ("SOLDERJUMPER", "", "QWIIC_3V3", None, None, (27.5, 1.6, "R0")),
    "J1": ("QWIIC", "", "QWIIC", "C160404", None, (33.0, 3.2, "R0")),
    "J2": ("HOST_HDR", "", "HOST", None, None, (3.38, 1.7, "R0")),
}

# net: list of (part, pin)
NETS = {
    "GND": [("U1", "GND"), ("U2", "GND"), ("J1", "GND"), ("J1", "SHIELD"), ("J2", "GND")],
    "+5V": [("U1", "5V"), ("D1", "C"), ("U2", "VIN")],
    "VHOST": [("J2", "5V"), ("D1", "A")],
    "+3V3": [("U1", "3V3"), ("R2", "1"), ("R3", "1"), ("SJ1", "1")],
    "QWIIC_3V3": [("SJ1", "2"), ("J1", "3V3")],
    "SDA": [("U1", "GP4"), ("J1", "SDA"), ("J2", "SDA"), ("R2", "2")],
    "SCL": [("U1", "GP5"), ("J1", "SCL"), ("J2", "SCL"), ("R3", "2")],
    "TX": [("U1", "GP0"), ("J2", "TX")],
    "RX": [("U1", "GP1"), ("J2", "RX")],
    "BUSY": [("U1", "GP2"), ("J2", "BUSY")],
    "I2S_BCLK": [("U1", "GP9"), ("U2", "BCLK")],
    "I2S_LRCLK": [("U1", "GP10"), ("U2", "LRC")],
    "I2S_DIN": [("U1", "GP11"), ("U2", "DIN")],
}
POWER_NETS = {"GND", "+5V", "VHOST"}

# -----------------------------------------------------------------------------
# Schematic drawing (grid units of 0.1 inch). Every connection is a drawn wire;
# power goes to GND/+5V/+3V3 supply symbols. Two deliberate wire crossings
# (SCL taps passing over SDA) carry no junction dot, so they do not connect.
# -----------------------------------------------------------------------------
SCH_PLACE = {          # part: (x, y, rotation)
    "U1": (0, 0.5, "R0"),
    "U2": (24, -1, "R0"),
    "D1": (43, 8, "R0"),
    "R2": (10, 11, "R270"),
    "R3": (12, 11, "R270"),
    "SJ1": (16, 14, "R0"),
    "J1": (24, 13, "R0"),
    "J2": (34, 6, "R0"),
}

SCH_TEXT = [
    ("QuantumSID v0.1 (prototype)", -12, 20, 3.81),
    ("Host link: I2C, UART, BUSY", 25, 9.6, 1.27),
    ("I2S to amp", 8, 2.6, 1.27),
    ("U2 is the MAX98357A breakout in a socket: it carries its own", 29.5, 0.5, 1.27),
    ("bypass caps, SD 1M (mono L+R) and speaker terminal.", 29.5, -0.6, 1.27),
    ("GAIN and SD left open: 9 dB, mono.", 29.5, -1.7, 1.27),
    ("SJ1 open: Qwiic 3V3 not tied to the Zero 3V3", 12, 17, 1.27),
    ("D1 stops host 5V back-feeding USB", 36, 11, 1.27),
]

SCH_NETS = {
    "GND": [
        dict(pins=[("U1", "GND")], paths=[[(-5, 6), (-8, 6)]], sup=[(-8, 6)]),
        dict(pins=[("U2", "GND")], paths=[[(19, -4), (19, -6)]], sup=[(19, -6)]),
        dict(pins=[("J1", "GND"), ("J1", "SHIELD")],
             paths=[[(29, 14), (31, 14), (31, 13)], [(29, 13), (31, 13)], [(31, 13), (31, 12)]],
             j=[(31, 13)], sup=[(31, 12)]),
        dict(pins=[("J2", "GND")], paths=[[(39, 7), (41, 7), (41, 6)]], sup=[(41, 6)]),
    ],
    "+5V": [
        dict(pins=[("U1", "5V")], paths=[[(-5, 8), (-8, 8)]], sup=[(-8, 8)]),
        dict(pins=[("U2", "VIN")], paths=[[(19, -3), (16, -3)]], sup=[(16, -3)]),
        dict(pins=[("D1", "C")], paths=[[(45, 8), (47, 8)]], sup=[(47, 8)]),
    ],
    "VHOST": [dict(pins=[("J2", "5V"), ("D1", "A")], paths=[[(39, 8), (41, 8)]], label=(39.2, 8.2))],
    "+3V3": [
        dict(pins=[("U1", "3V3")], paths=[[(-5, 7), (-10, 7)]], sup=[(-10, 7)]),
        dict(pins=[("R2", "1"), ("R3", "1"), ("SJ1", "1")],
             paths=[[(10, 13), (12, 13)], [(12, 13), (14, 13), (14, 14)], [(10, 13), (10, 14)]],
             j=[(10, 13), (12, 13)], sup=[(10, 14)]),
    ],
    "QWIIC_3V3": [dict(pins=[("SJ1", "2"), ("J1", "3V3")], paths=[[(18, 14), (19, 14)]])],
    "SDA": [dict(pins=[("U1", "GP4"), ("R2", "2"), ("J1", "SDA"), ("J2", "SDA")],
                 paths=[[(5, 8), (10, 8)], [(10, 8), (16, 8)], [(16, 8), (29, 8)],
                        [(10, 8), (10, 9)], [(16, 8), (16, 13), (19, 13)]],
                 j=[(10, 8), (16, 8)], label=(21, 8))],
    "SCL": [dict(pins=[("U1", "GP5"), ("R3", "2"), ("J1", "SCL"), ("J2", "SCL")],
                 paths=[[(5, 7), (12, 7)], [(12, 7), (17, 7)], [(17, 7), (29, 7)],
                        [(12, 7), (12, 9)], [(17, 7), (17, 12), (19, 12)]],
                 j=[(12, 7), (17, 7)], label=(21, 7))],
    "TX": [dict(pins=[("U1", "GP0"), ("J2", "TX")], paths=[[(5, 6), (29, 6)]], label=(21, 6))],
    "RX": [dict(pins=[("U1", "GP1"), ("J2", "RX")], paths=[[(5, 5), (29, 5)]], label=(21, 5))],
    "BUSY": [dict(pins=[("U1", "GP2"), ("J2", "BUSY")], paths=[[(5, 4), (29, 4)]], label=(21, 4))],
    "I2S_BCLK": [dict(pins=[("U1", "GP9"), ("U2", "BCLK")], paths=[[(5, 2), (19, 2)]], label=(11, 2))],
    "I2S_LRCLK": [dict(pins=[("U1", "GP10"), ("U2", "LRC")], paths=[[(5, 1), (19, 1)]], label=(11, 1))],
    "I2S_DIN": [dict(pins=[("U1", "GP11"), ("U2", "DIN")], paths=[[(5, 0), (19, 0)]], label=(11, 0))],
}

BOARD_W, BOARD_H = 42.0, 30.0
HOLES = [(39.5, 3.0), (39.5, 27.5)]  # M2.5 clearance
HOLE_DRILL = 2.7
SILK_TEXT = [
    ("QuantumSID v0.1", 25.0, 28.4, 1.0),
    ("5V GND TX RX SDA SCL BUSY", 2.4, 3.4, 0.7),
    ("AMP", 23.6, 27.6, 0.9),
    ("QWIIC", 31.2, 7.0, 0.8),
]


# -----------------------------------------------------------------------------
# XML builders
# -----------------------------------------------------------------------------
def new_drawing():
    root = ET.Element("eagle", version="9.6.2")
    drawing = sub(root, "drawing")
    settings = sub(drawing, "settings")
    sub(settings, "setting", alwaysvectorfont="no")
    sub(settings, "setting", verticaltext="up")
    sub(drawing, "grid", distance="0.1", unitdist="inch", unit="inch", style="lines",
        multiple="1", display="no", altdistance="0.01", altunitdist="inch", altunit="inch")
    layers = sub(drawing, "layers")
    for num, name, color in LAYERS:
        sub(layers, "layer", number=num, name=name, color=color, fill=1,
            visible="yes", active="yes")
    return root, drawing


def add_packages(lib_el):
    pk = sub(lib_el, "packages")
    for name, (fn, desc) in PACKAGES.items():
        pads, smds, graphics = fn()
        p = sub(pk, "package", name=name)
        sub(p, "description").text = desc
        for (n, x, y, drill, dia, shape) in pads:
            sub(p, "pad", name=n, x=float(x), y=float(y), drill=float(drill),
                diameter=float(dia), shape=shape)
        for (n, x, y, dx, dy, rnd, cream) in smds:
            a = dict(name=n, x=float(x), y=float(y), dx=float(dx), dy=float(dy), layer=1)
            if rnd:
                a["roundness"] = rnd
            if not cream:
                a["cream"] = "no"
            sub(p, "smd", **a)
        for (layer, x1, y1, x2, y2, w) in graphics:
            sub(p, "wire", x1=float(x1), y1=float(y1), x2=float(x2), y2=float(y2),
                width=float(w), layer=layer)
        t = sub(p, "text", x=-1.5, y=2.5 if name not in ("ZERO_SOCKET",) else 12.5,
                size=0.8, layer=25)
        t.text = ">NAME"
        t = sub(p, "text", x=-1.5, y=-3.2 if name not in ("ZERO_SOCKET",) else -13.2,
                size=0.6, layer=27)
        t.text = ">VALUE"


def add_symbols_and_devicesets(lib_el):
    sy = sub(lib_el, "symbols")
    for ds, spec in DEVICESETS.items():
        pins, half_w, top, rows, plen = symbol_pins(ds)
        small = spec.get("small", False)
        s = sub(sy, "symbol", name=ds)
        half_h = G / 2 if small and rows == 1 else top + G
        y1, y2 = top + (G / 2 if small and rows == 1 else G), -half_h if small and rows == 1 else top - (rows - 1) * G - G
        for w in rect(94, -half_w, y2, half_w, y1, 0.254):
            sub(s, "wire", x1=float(w[1]), y1=float(w[2]), x2=float(w[3]), y2=float(w[4]),
                width=float(w[5]), layer=94)
        if ds == "SCHOTTKY":   # cathode bar
            sub(s, "wire", x1=0.6, y1=-1.27, x2=0.6, y2=1.27, width=0.4064, layer=94)
        for pn, (x, y, rot) in pins.items():
            direction = "pwr" if pn in ("GND", "VDD", "VIN", "5V", "3V3") and ds not in ("QWIIC", "HOST_HDR") else "pas"
            if pn == "NC":
                direction = "nc"
            a = dict(name=pn, x=float(x), y=float(y), length=plen, direction=direction, rot=rot)
            if small and ds != "SPEAKER":
                a["visible"] = "off"
            sub(s, "pin", **a)
        t = sub(s, "text", x=-half_w, y=y1 + 0.8, size=1.778, layer=95)
        t.text = ">NAME"
        t = sub(s, "text", x=-half_w, y=y2 - 2.6, size=1.778, layer=96)
        t.text = ">VALUE"
    for name, way in SUPPLIES.items():
        s = sub(sy, "symbol", name="SUP_" + name.replace("+", "P"))
        d = -1 if way == "down" else 1
        sub(s, "wire", x1=0.0, y1=0.0, x2=0.0, y2=d * 1.27, width=0.254, layer=94)
        if way == "down":
            for (hw, yy) in ((1.27, -1.27), (0.762, -1.778), (0.254, -2.286)):
                sub(s, "wire", x1=-hw, y1=yy, x2=hw, y2=yy, width=0.254, layer=94)
            t = sub(s, "text", x=-1.905, y=-4.064, size=1.27, layer=96)
        else:
            sub(s, "wire", x1=-1.27, y1=1.27, x2=1.27, y2=1.27, width=0.254, layer=94)
            t = sub(s, "text", x=-1.905, y=1.778, size=1.27, layer=96)
        t.text = ">VALUE"
        sub(s, "pin", name=name, x=0.0, y=0.0, visible="off", length="point", direction="sup",
            rot="R0")
    dss = sub(lib_el, "devicesets")
    for ds, spec in DEVICESETS.items():
        d = sub(dss, "deviceset", name=ds, prefix=spec["prefix"], uservalue="yes")
        gates = sub(d, "gates")
        sub(gates, "gate", name="G$1", symbol=ds, x=0.0, y=0.0)
        devs = sub(d, "devices")
        for dev_name, (pkg, conn) in spec["devices"].items():
            dv = sub(devs, "device", name=dev_name, package=pkg)
            cs = sub(dv, "connects")
            for pin, pads in conn.items():
                sub(cs, "connect", gate="G$1", pin=pin, pad=pads)
            techs = sub(dv, "technologies")
            sub(techs, "technology", name="")
    for name in SUPPLIES:
        d = sub(dss, "deviceset", name=name, prefix="SUPPLY")
        gates = sub(d, "gates")
        sub(gates, "gate", name="G$1", symbol="SUP_" + name.replace("+", "P"), x=0.0, y=0.0)
        devs = sub(d, "devices")
        dv = sub(devs, "device", name="")
        techs = sub(dv, "technologies")
        sub(techs, "technology", name="")


def build_library_element(parent, with_symbols=True):
    lib = sub(parent, "library", name=LIB)
    sub(lib, "description").text = "QuantumSID v0.1 parts (generated)"
    add_packages(lib)
    if with_symbols:
        add_symbols_and_devicesets(lib)
    return lib


def write_xml(root, path):
    raw = ET.tostring(root, encoding="unicode")
    pretty = minidom.parseString(raw).toprettyxml(indent=" ")
    lines = pretty.splitlines()
    body = "\n".join(lines[1:])
    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write('<?xml version="1.0" encoding="utf-8"?>\n')
        fh.write('<!DOCTYPE eagle SYSTEM "eagle.dtd">\n')
        fh.write(body + "\n")


def build_lbr():
    root, drawing = new_drawing()
    lib_parent = drawing
    lib = sub(lib_parent, "library", name=LIB)
    sub(lib, "description").text = "QuantumSID v0.1 parts (generated)"
    add_packages(lib)
    add_symbols_and_devicesets(lib)
    write_xml(root, os.path.join(OUT_DIR, f"{LIB}.lbr"))


def sch_pin_xy(part, pin):
    """Absolute schematic coordinate (grid units) of a part pin."""
    ds = PARTS[part][0]
    sx, sy, rot = SCH_PLACE[part]
    pins, *_r = symbol_pins(ds)
    px, py, _prot = pins[pin]
    x, y = rot_xy(px / G, py / G, rot, sx, sy)
    return (round(x, 3), round(y, 3))


def sch_segments():
    """Expand SCH_NETS into segments with resolved supply parts.

    Returns {net: [ {pins:[(part,pin)], wires:[((x1,y1),(x2,y2))],
    junctions:[(x,y)], supplies:[(partname,(x,y))], label:(x,y)|None} ]}"""
    out, n = {}, 0
    for net, segs in SCH_NETS.items():
        out[net] = []
        for seg in segs:
            wires = []
            for path in seg.get("paths", []):
                for p1, p2 in zip(path, path[1:]):
                    wires.append((p1, p2))
            sups = []
            for pt in seg.get("sup", []):
                n += 1
                sups.append((f"SUPPLY{n}", pt))
            out[net].append(dict(pins=seg["pins"], wires=wires, junctions=seg.get("j", []),
                                 supplies=sups, label=seg.get("label")))
    return out


def build_sch():
    root, drawing = new_drawing()
    sch = sub(drawing, "schematic", xreflabel="%F%N/%S.%C%R", xrefpart="/%S.%C%R")
    libs = sub(sch, "libraries")
    build_library_element(libs)
    sub(sch, "attributes")
    sub(sch, "variantdefs")
    classes = sub(sch, "classes")
    sub(classes, "class", number=0, name="default", width=0.0, drill=0.0)
    sub(classes, "class", number=1, name="power", width=0.5, drill=0.0)
    segs = sch_segments()
    parts = sub(sch, "parts")
    for name, (ds, dev, value, lcsc, _s, _b) in PARTS.items():
        p = sub(parts, "part", name=name, library=LIB, deviceset=ds, device=dev, value=value)
        if lcsc:
            sub(p, "attribute", name="LCSC", value=lcsc)
    for net, sl in segs.items():
        for seg in sl:
            for (sname, _pt) in seg["supplies"]:
                sub(parts, "part", name=sname, library=LIB, deviceset=net, device="", value=net)
    sheets = sub(sch, "sheets")
    sheet = sub(sheets, "sheet")
    plain = sub(sheet, "plain")
    for (txt, x, y, size) in SCH_TEXT:
        t = sub(plain, "text", x=float(x * G), y=float(y * G), size=float(size), layer=97)
        t.text = txt
    insts = sub(sheet, "instances")
    for name in PARTS:
        sx, sy, rot = SCH_PLACE[name]
        sub(insts, "instance", part=name, gate="G$1", x=float(sx * G), y=float(sy * G), rot=rot)
    for net, sl in segs.items():
        for seg in sl:
            for (sname, (x, y)) in seg["supplies"]:
                sub(insts, "instance", part=sname, gate="G$1", x=float(x * G), y=float(y * G))
    sub(sheet, "busses")
    nets = sub(sheet, "nets")
    for net, sl in segs.items():
        n = sub(nets, "net", name=net, **{"class": 1 if net in POWER_NETS else 0})
        for seg in sl:
            sg = sub(n, "segment")
            for part, pin in seg["pins"]:
                sub(sg, "pinref", part=part, gate="G$1", pin=pin)
            for (sname, _pt) in seg["supplies"]:
                sub(sg, "pinref", part=sname, gate="G$1", pin=net)
            for (p1, p2) in seg["wires"]:
                sub(sg, "wire", x1=float(p1[0] * G), y1=float(p1[1] * G), x2=float(p2[0] * G),
                    y2=float(p2[1] * G), width=0.1524, layer=91)
            for (x, y) in seg["junctions"]:
                sub(sg, "junction", x=float(x * G), y=float(y * G))
            if seg["label"]:
                x, y = seg["label"]
                sub(sg, "label", x=float(x * G), y=float(y * G + 0.4), size=1.27, layer=95)
    write_xml(root, os.path.join(OUT_DIR, f"{BASE}.sch"))


def check_sch():
    """Every net pin appears once and sits on a wire end; no wire touches a
    foreign pin or another net's wire end; every wire end lands on a pin,
    a supply, or another wire of the same segment."""
    segs = sch_segments()
    pin_pts = {}
    for part in PARTS:
        for pin in all_pins(PARTS[part][0]):
            pin_pts[(part, pin)] = sch_pin_xy(part, pin)
    seen = set()
    owner = {}   # point -> net, for wire ends and pins
    for net, sl in segs.items():
        want = {tuple(m) for m in NETS[net]}
        got = set()
        for seg in sl:
            ends = [p for w in seg["wires"] for p in w]
            pts_here = set(ends)
            for (part, pin) in seg["pins"]:
                assert (part, pin) in want, f"{part}.{pin} drawn on {net} but not in NETS"
                assert (part, pin) not in seen, f"{part}.{pin} drawn twice"
                seen.add((part, pin)); got.add((part, pin))
                pt = pin_pts[(part, pin)]
                assert pt in pts_here, f"{net}: {part}.{pin} at {pt} not on a wire end"
            sup_pts = {pt for (_n, pt) in seg["supplies"]}
            for sp in sup_pts:
                assert sp in pts_here, f"{net}: supply at {sp} not on a wire end"
            # each wire end touches a pin, supply, or another wire end in the segment
            for p in ends:
                cnt = ends.count(p)
                on_pin = any(pin_pts[pp] == p for pp in seg["pins"]) or p in sup_pts
                assert cnt >= 2 or on_pin, f"{net}: dangling wire end at {p}"
            for p in pts_here:
                assert owner.get(p, net) == net, f"{p} shared by {owner[p]} and {net}"
                owner[p] = net
        assert got == want, f"{net}: missing {want - got}"
    # foreign pins lying on any wire (end or interior) would short in a drawing
    for net, sl in segs.items():
        mine = {pin_pts[pp] for seg in sl for pp in seg["pins"]}
        for seg in sl:
            for (a, b) in seg["wires"]:
                for pp, pt in pin_pts.items():
                    if pt in mine:
                        continue
                    if on_segment(pt, a, b):
                        raise AssertionError(f"{net} wire {a}-{b} touches {pp[0]}.{pp[1]} at {pt}")
    return sum(len(sl) for sl in segs.values())


def on_segment(p, a, b):
    (x, y), (x1, y1), (x2, y2) = p, a, b
    if x1 == x2 == x and min(y1, y2) <= y <= max(y1, y2):
        return True
    if y1 == y2 == y and min(x1, x2) <= x <= max(x1, x2):
        return True
    return False


def pad_xy(part, pad):
    """Absolute board coordinate of a pad (for checks and preview)."""
    ds, dev, _v, _l, _s, (bx, by, rot) = PARTS[part]
    pkg = DEVICESETS[ds]["devices"][dev][0]
    pads, smds, _g = PACKAGES[pkg][0]()
    allp = {n: (x, y) for (n, x, y, *_r) in pads}
    allp.update({n: (x, y) for (n, x, y, *_r) in smds})
    x, y = allp[pad]
    return rot_xy(x, y, rot, bx, by)


def rot_xy(x, y, rot, bx, by):
    r = {"R0": (x, y), "R90": (-y, x), "R180": (-x, -y), "R270": (y, -x)}[rot]
    return round(bx + r[0], 4), round(by + r[1], 4)


def build_brd():
    root, drawing = new_drawing()
    brd = sub(drawing, "board")
    plain = sub(brd, "plain")
    for w in rect(20, 0.0, 0.0, BOARD_W, BOARD_H, 0.0):
        sub(plain, "wire", x1=float(w[1]), y1=float(w[2]), x2=float(w[3]), y2=float(w[4]),
            width=0.0, layer=20)
    for (x, y) in HOLES:
        sub(plain, "hole", x=float(x), y=float(y), drill=HOLE_DRILL)
    for (txt, x, y, size) in SILK_TEXT:
        t = sub(plain, "text", x=float(x), y=float(y), size=float(size), layer=21)
        t.text = txt
    libs = sub(brd, "libraries")
    build_library_element(libs, with_symbols=False)
    sub(brd, "attributes")
    sub(brd, "variantdefs")
    classes = sub(brd, "classes")
    sub(classes, "class", number=0, name="default", width=0.0, drill=0.0)
    sub(classes, "class", number=1, name="power", width=0.5, drill=0.0)
    sub(brd, "designrules", name="default")
    sub(brd, "autorouter")
    els = sub(brd, "elements")
    for name, (ds, dev, value, lcsc, _s, (bx, by, rot)) in PARTS.items():
        pkg = DEVICESETS[ds]["devices"][dev][0]
        e = sub(els, "element", name=name, library=LIB, package=pkg, value=value,
                x=float(bx), y=float(by), rot=rot)
        if lcsc:
            sub(e, "attribute", name="LCSC", value=lcsc, x=float(bx), y=float(by),
                size=0.8, layer=27, display="off")
    sigs = sub(brd, "signals")
    for net, members in NETS.items():
        s = sub(sigs, "signal", name=net, **{"class": 1 if net in POWER_NETS else 0})
        for part, pin in members:
            ds, dev = PARTS[part][0], PARTS[part][1]
            conn = DEVICESETS[ds]["devices"][dev][1]
            for pad in conn[pin].split():
                sub(s, "contactref", element=part, pad=pad)
        if net == "GND":
            for layer in (1, 16):
                poly = sub(s, "polygon", width=0.254, layer=layer, isolate=0.3, rank=1)
                m = 0.4
                for (x, y) in [(m, m), (BOARD_W - m, m), (BOARD_W - m, BOARD_H - m), (m, BOARD_H - m)]:
                    sub(poly, "vertex", x=float(x), y=float(y))
    write_xml(root, os.path.join(OUT_DIR, f"{BASE}.brd"))


def write_bom():
    rows = {}
    for name, (ds, dev, value, lcsc, _s, _b) in PARTS.items():
        if not lcsc:
            continue
        pkg = DEVICESETS[ds]["devices"][dev][0]
        key = (value, pkg, lcsc)
        rows.setdefault(key, []).append(name)
    path = os.path.join(OUT_DIR, f"{BASE}_jlc_bom.csv")
    with open(path, "w", newline="", encoding="utf-8") as fh:
        w = csv.writer(fh)
        w.writerow(["Comment", "Designator", "Footprint", "LCSC Part #"])
        for (value, pkg, lcsc), names in sorted(rows.items(), key=lambda r: r[1][0]):
            w.writerow([value, ",".join(sorted(names)), pkg, lcsc])
    hand = [n for n, p in PARTS.items() if not p[3]]
    return hand


def check():
    """Connectivity and geometry sanity checks. Raises on any failure."""
    seen = {}
    for net, members in NETS.items():
        for part, pin in members:
            ds, dev = PARTS[part][0], PARTS[part][1]
            assert pin in all_pins(ds), f"{part}.{pin} not a pin"
            key = (part, pin)
            assert key not in seen, f"{part}.{pin} on {seen[key]} and {net}"
            seen[key] = net
    # every pad edge inside the board outline with 0.3 mm margin
    for (name, n, x, y, w, h) in pad_boxes():
        assert x - w / 2 > 0.3 and x + w / 2 < BOARD_W - 0.3 and \
            y - h / 2 > 0.3 and y + h / 2 < BOARD_H - 0.3, f"{name}.{n} at {x},{y} off board"
    # copper-to-copper clearance between pads of different elements (>= 0.3 mm),
    # pads treated as their bounding rectangles after rotation
    pts = pad_boxes()
    worst = 99.0
    for i in range(len(pts)):
        for j in range(i + 1, len(pts)):
            a, b = pts[i], pts[j]
            if a[0] == b[0]:
                continue
            gx = max(abs(a[2] - b[2]) - (a[4] + b[4]) / 2, 0.0)
            gy = max(abs(a[3] - b[3]) - (a[5] + b[5]) / 2, 0.0)
            gap = (gx ** 2 + gy ** 2) ** 0.5
            worst = min(worst, gap)
            assert gap >= 0.3, f"{a[0]}.{a[1]} and {b[0]}.{b[1]} gap {gap:.2f} mm"
    for (hx, hy) in HOLES:
        for p in pts:
            d = ((p[2] - hx) ** 2 + (p[3] - hy) ** 2) ** 0.5 - max(p[4], p[5]) / 2 - HOLE_DRILL / 2
            assert d > 1.5, f"hole at {hx},{hy} too close to {p[0]}.{p[1]}"
    return len(pts), worst


def pad_boxes():
    """(part, pad, x, y, w, h) for every pad, rotated into board coordinates."""
    out = []
    for name, (ds, dev, _v, _l, _s, (bx, by, rot)) in PARTS.items():
        pkg = DEVICESETS[ds]["devices"][dev][0]
        pads, smds, _g = PACKAGES[pkg][0]()
        items = [(n, x, y, d, d) for (n, x, y, _dr, d, _sh) in pads]
        items += [(n, x, y, dx, dy) for (n, x, y, dx, dy, _r, _c) in smds]
        for (n, x, y, w, h) in items:
            ax, ay = rot_xy(x, y, rot, bx, by)
            if rot in ("R90", "R270"):
                w, h = h, w
            out.append((name, n, ax, ay, w, h))
    return out


def main():
    n, worst = check()
    nseg = check_sch()
    build_lbr()
    build_sch()
    build_brd()
    hand = write_bom()
    print(f"checks ok, {n} pads, min pad gap {worst:.2f} mm, {nseg} schematic segments; files in {OUT_DIR}; "
          f"hand-solder parts: {hand}")


if __name__ == "__main__":
    main()
