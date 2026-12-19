# uf2.py
# Checks that a flash image can boot on an RP2350 and packs it as a UF2 file.
# Does what `picotool uf2 convert --family rp2350-arm-s --abs-block` does; picotool
# itself needs a compiler for this PC, which is not installed.
# Status: complete
# Required libraries: Python 3.7 standard library only
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later

import struct
import sys

FLASH_START = 0x10000000
PAGE = 256
SECTOR = 4096

# From pico-sdk boot/uf2.h.
MAGIC_START0, MAGIC_START1, MAGIC_END = 0x0A324655, 0x9E5D5157, 0x0AB16F30
FLAG_FAMILY, FLAG_EXTENSION = 0x2000, 0x8000
FAMILY_RP2350_ARM_S, FAMILY_ABSOLUTE = 0xE48BFF59, 0xE48BFF57
EXTENSION_IGNORE_BLOCK = 0x9957E304
ABSOLUTE_BLOCK_ADDRESS = 0x10FFFF00

# From pico-sdk boot/picobin.h.
BLOCK_START, BLOCK_END = 0xFFFFDED3, 0xAB123579
ITEM_IMAGE_TYPE, ITEM_LAST = 0x42, 0xFF
IMAGE_TYPE_EXE_ARM_SECURE_RP2350 = 0x1021


class ImageError(Exception):
    pass


def word(image, offset):
    if offset < 0 or offset + 4 > len(image):
        raise ImageError("block loop points outside the image, at 0x%x" % offset)
    return struct.unpack_from("<I", image, offset)[0]


def read_block(image, offset):
    """Returns (image type or None, offset of the next block)."""
    if word(image, offset) != BLOCK_START:
        raise ImageError("no block at 0x%x" % offset)
    image_type, at = None, offset + 4
    while True:
        item = word(image, at)
        kind = item & 0xFF
        if kind == ITEM_LAST:
            if item >> 8 & 0xFFFF != (at - offset - 4) // 4:
                raise ImageError("block at 0x%x: the last item has the wrong size" % offset)
            break
        # The top bit of the kind says that the size has two bytes.
        size = item >> 8 & (0xFFFF if kind & 0x80 else 0xFF)
        if size == 0 or at - offset > 0x280:
            raise ImageError("block at 0x%x: bad item" % offset)
        if kind == ITEM_IMAGE_TYPE:
            image_type = item >> 16
        at += 4 * size
    if word(image, at + 8) != BLOCK_END:
        raise ImageError("block at 0x%x: no end marker" % offset)
    return image_type, offset + struct.unpack("<i", struct.pack("<I", word(image, at + 4)))[0]


def check_bootable(image):
    """The boot ROM looks for an IMAGE_DEF in the first 4 KB, then follows the
    loop of blocks, which must close. Returns the offset of the IMAGE_DEF."""
    first = next((at for at in range(0, min(len(image), SECTOR) - 3, 4)
                  if word(image, at) == BLOCK_START), None)
    if first is None:
        raise ImageError("no IMAGE_DEF block in the first 4 KB: the board would not boot")
    image_type, at = read_block(image, first)
    if image_type != IMAGE_TYPE_EXE_ARM_SECURE_RP2350:
        raise ImageError("first block is not a secure ARM RP2350 image: %s" % image_type)
    for _ in range(8):
        if at == first:
            break
        at = read_block(image, at)[1]
    else:
        raise ImageError("the block loop does not close")
    stack, reset = struct.unpack_from("<II", image, 0)
    if not 0x20000000 < stack <= 0x20082000:
        raise ImageError("initial stack pointer 0x%08x is not in RAM" % stack)
    if not reset & 1 or not FLASH_START <= reset < FLASH_START + len(image):
        raise ImageError("reset vector 0x%08x is not in the image" % reset)
    return first


def uf2_block(address, data, number, total, family, flags=FLAG_FAMILY):
    return struct.pack("<8I476sI", MAGIC_START0, MAGIC_START1, flags, address, PAGE,
                       number, total, family, data, MAGIC_END)


def pack(image):
    # Erratum RP2350-E10: step A2 chips mishandle the file unless it opens with a
    # block in the absolute family. picotool writes this same block. It carries an
    # extension that tells later chips to skip it.
    blocks = [uf2_block(ABSOLUTE_BLOCK_ADDRESS, b"\xef" * PAGE + struct.pack("<I", EXTENSION_IGNORE_BLOCK),
                        0, 2, FAMILY_ABSOLUTE, FLAG_FAMILY | FLAG_EXTENSION)]
    pages = [image[at:at + PAGE] for at in range(0, len(image), PAGE)]
    blocks += [uf2_block(FLASH_START + i * PAGE, page, i, len(pages), FAMILY_RP2350_ARM_S)
               for i, page in enumerate(pages)]
    return b"".join(blocks)


def check_packed(data, image):
    """Reads a UF2 back the way the boot ROM does and compares it with the image."""
    if len(data) % 512:
        raise ImageError("UF2 length is not a multiple of 512")
    got, expected = b"", 0
    for at in range(0, len(data), 512):
        start0, start1, flags, address, size, number, total, family = struct.unpack_from("<8I", data, at)
        if (start0, start1, word(data, at + 508)) != (MAGIC_START0, MAGIC_START1, MAGIC_END) or size != PAGE:
            raise ImageError("UF2 block %d is malformed" % (at // 512))
        if family == FAMILY_ABSOLUTE and at == 0 and flags & FLAG_EXTENSION:
            continue
        if family != FAMILY_RP2350_ARM_S or number != expected or total != len(data) // 512 - 1:
            raise ImageError("UF2 block %d has the wrong family or number" % (at // 512))
        if address != FLASH_START + expected * PAGE:
            raise ImageError("UF2 block %d has the wrong address" % (at // 512))
        got += data[at + 32:at + 32 + PAGE]
        expected += 1
    if got[:len(image)] != image or got[len(image):].strip(b"\0"):
        raise ImageError("UF2 contents differ from the image")


def convert(bin_path, uf2_path, flash_size):
    with open(bin_path, "rb") as source:
        image = source.read()
    image_def = check_bootable(image)
    # On an A2 chip the absolute block may really be written. It then lands in the
    # last sector of the flash, whatever its size, so the image must end before that.
    if len(image) > flash_size - SECTOR:
        raise ImageError("image is %d bytes, the flash has room for %d" % (len(image), flash_size - SECTOR))
    data = pack(image)
    check_packed(data, image)
    with open(uf2_path, "wb") as target:
        target.write(data)
    return len(image), image_def


def self_test(image):
    """Every check must fail on the fault it is for."""
    def broken(offset, value):
        return image[:offset] + struct.pack("<I", value) + image[offset + 4:]

    image_def = check_bootable(image)
    cases = {
        "IMAGE_DEF missing": broken(image_def, 0),
        "IMAGE_DEF for another chip": broken(image_def + 4, 0x10110142),
        "IMAGE_DEF end marker missing": broken(image_def + 16, 0),
        "block loop open": broken(image_def + 12, 0x40),
        "reset vector outside the image": broken(4, 0x20000001),
    }
    for fault, bad in cases.items():
        try:
            check_bootable(bad)
        except ImageError as error:
            print("uf2: %s: refused, %s" % (fault, error))
        else:
            sys.exit("uf2: %s: NOT noticed" % fault)
    data = bytearray(pack(image))
    data[512 + 32 + 10] ^= 1
    try:
        check_packed(bytes(data), image)
    except ImageError as error:
        print("uf2: changed byte: refused, %s" % error)
    else:
        sys.exit("uf2: changed byte: NOT noticed")


if __name__ == "__main__":
    if len(sys.argv) != 3 or sys.argv[1] != "--self-test":
        sys.exit("usage: uf2.py --self-test image.bin   (build.py does the packing)")
    with open(sys.argv[2], "rb") as file:
        self_test(file.read())
