# check_stack.py
# Works out the deepest stack the audio core can reach, from the disassembly of the
# finished image, and compares it with the size of that stack.
# Usage: python check_stack.py OBJDUMP ELF [--chain]. build.py runs it.
# Status: complete for the Thumb-2 code GCC makes here
# Required libraries: Python 3.7 standard library; arm-none-eabi-objdump
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
#
# - A function's frame is the sum of everything in it that lowers the stack pointer.
#   That can only be too high, never too low, unless it happens in a loop.
# - A jump to another function counts like a call.
# - A call through a pointer hides its target. Each one that the audio core can reach
#   must be listed in INDIRECT, or the check fails. So does recursion.
# - On top comes one interrupt. Only the DMA interrupt is enabled on this core. A
#   processor fault has a stack of its own.

import re
import subprocess
import sys

ROOT = "core1_wrapper"
INTERRUPT = "audio_out::(anonymous namespace)::dma_done()"
STACK = "audio_core::(anonymous namespace)::stack"
LAUNCH = 12           # multicore_launch_core1_with_stack puts three words at the top
EXCEPTION = 26 * 4 + 4  # eight registers, eighteen of the FPU, one for alignment
MARGIN = 1024
ROM = "a function in the boot ROM"
ROM_FRAME = 512       # a guess: the ROM is not in the image. Only start-up calls it.
# Function: what its calls through pointers lead to.
INDIRECT = {
    "core1_wrapper": ["audio_core::(anonymous namespace)::run()"],
    "runtime_init_per_core_bootrom_reset": [ROM],
    "rom_func_lookup": [ROM],
    # runtime_run_per_core_initializers is added from the image, see initializers().
}

HEAD = re.compile(r"^([0-9a-f]+) <(.+)>:$")
CODE = re.compile(r"^\s*([0-9a-f]+):\s+(\S+)\s*(.*?)\s*$")


class StackError(Exception):
    pass


def count_registers(text, prefix="r"):
    total = 0
    for part in text.strip("{}! ").split(","):
        ends = part.strip().split("-")
        if len(ends) == 2:
            total += int(ends[1].strip()[1:]) - int(ends[0].strip()[1:]) + 1
        else:
            total += 1
    return total


def lowers(op, args, where):
    """How many bytes this instruction takes off the stack pointer."""
    base = op.split(".")[0]
    if base == "push":
        return 4 * count_registers(args)
    if base == "vpush":
        return (8 if args.lstrip("{ ").startswith("d") else 4) * count_registers(args)
    if base in ("stmdb", "vstmdb") and args.startswith("sp!"):
        registers = args.split(",", 1)[1].strip()
        return (8 if registers.lstrip("{ ").startswith("d") else 4) * count_registers(registers)
    found = re.match(r"^sp, (?:sp, )?#(\d+)", args)
    if base in ("sub", "subw") and args.startswith("sp"):
        if not found:
            raise StackError("%s moves the stack pointer by an unknown amount: %s %s" % (where, op, args))
        return int(found.group(1))
    found = re.search(r"\[sp, #-(\d+)\]!", args)
    if found:
        return int(found.group(1))
    if base in ("mov", "msr") and re.match(r"^(sp|msp),", args, re.I):
        raise StackError("%s sets the stack pointer: %s %s" % (where, op, args))
    return 0


def read_functions(text):
    functions, name = {}, None
    for line in text.splitlines():
        found = HEAD.match(line)
        if found:
            name = int(found.group(1), 16)
            functions[name] = {"name": found.group(2), "code": []}
            continue
        found = CODE.match(line)
        if found and name is not None:
            functions[name]["code"].append((int(found.group(1), 16), found.group(2), found.group(3)))
    return functions


def deepest(functions, start_name, indirect):
    by_name = {}
    for address, function in functions.items():
        by_name.setdefault(function["name"], address)
    starts = sorted(functions)

    def owner(address):
        low, high = 0, len(starts)
        while low < high:
            middle = (low + high) // 2
            if starts[middle] <= address:
                low = middle + 1
            else:
                high = middle
        return starts[low - 1] if low else None

    def lookup(name):
        if name == ROM:
            return ROM
        if name not in by_name:
            raise StackError("%s is not in the image" % name)
        return by_name[name]

    done, active = {}, []

    def visit(address):
        """Returns the depth, the chain, and the active functions left out of them."""
        if address == ROM:
            return ROM_FRAME, [(ROM, ROM_FRAME)], set()
        if address in done:
            return done[address]
        function = functions[address]
        name = function["name"]
        active.append(address)
        frame, callees, jumps = 0, set(), set()
        for _, op, args in function["code"]:
            frame += lowers(op, args, name)
            base = op.split(".")[0]
            target = re.match(r"^(?:r\d+, |lr, |ip, )?([0-9a-f]{8}) <", args)
            if target and re.match(r"^(b|bl|blx|b[a-z]{2}|cbz|cbnz)$", base):
                callee = owner(int(target.group(1), 16))
                if base in ("bl", "blx"):
                    callees.add(callee)
                elif callee != address:
                    jumps.add(callee)
            elif (base in ("blx", "bx") and not args.startswith("lr")) or \
                    (base.startswith("ldr") and args.startswith("pc,") and "[sp]" not in args):  # not a return
                veneer = [int(value, 16) & ~1 for _, code, value in function["code"] if code == ".word"]
                if name.endswith("_veneer") and len(veneer) == 1:
                    jumps.add(owner(veneer[0]))  # the linker's bridge from flash to RAM
                    continue
                if name not in indirect:
                    raise StackError("%s calls through a pointer (%s %s): list its targets in INDIRECT"
                                     % (name, op, args))
                callees.update(lookup(target_name) for target_name in indirect[name])
        best, chain, left_out = 0, [], set()
        for callee in sorted(callees | jumps, key=str):
            if callee in active:
                if callee in callees:
                    raise StackError("recursion through %s" % functions[callee]["name"])
                # The SDK's double routines share code by jumping into each other.
                # A jump back adds nothing: that frame is in the chain already.
                left_out.add(callee)
                continue
            depth, below, missing = visit(callee)
            left_out |= missing
            if depth > best or not chain:
                best, chain = depth, below
        active.pop()
        left_out.discard(address)
        result = (frame + best, [(name, frame)] + chain, left_out)
        if not left_out:  # otherwise it holds only below the function left out
            done[address] = result
        return result

    return visit(lookup(start_name))[:2]


def initializers(table):
    """What the SDK runs at the start of each core: the end of __preinit_array."""
    entries = {}
    for line in table.splitlines():
        found = re.match(r"^([0-9a-f]+) .*\s__pre_init_(\w+)$", line)
        if found:
            entries[int(found.group(1), 16)] = found.group(2)
    first = [address for address, name in entries.items() if name == "first_per_core_initializer"]
    if not first:
        raise StackError("the per-core initializers are not in the image")
    # The marker itself is an empty function.
    return [name for address, name in sorted(entries.items()) if address > first[0]]


def stack_size(table):
    for line in table.splitlines():
        found = re.match(r"^[0-9a-f]+ .{7} \S+\s+([0-9a-f]+)\s+(.*)$", line)
        if found and found.group(2).strip() == STACK:
            return int(found.group(1), 16)
    raise StackError("%s is not in the image" % STACK)


def check(objdump, elf, show_chain=False):
    text = subprocess.run([objdump, "-d", "-C", "--no-show-raw-insn", elf], stdout=subprocess.PIPE,
                          check=True, universal_newlines=True).stdout
    table = subprocess.run([objdump, "-t", "-C", elf], stdout=subprocess.PIPE, check=True,
                           universal_newlines=True).stdout
    functions = read_functions(text)
    try:
        size = stack_size(table)
        indirect = dict(INDIRECT, runtime_run_per_core_initializers=initializers(table))
        depth, chain = deepest(functions, ROOT, indirect)
        handler, handler_chain = deepest(functions, INTERRUPT, indirect)
        total = LAUNCH + depth + EXCEPTION + handler
        if show_chain:
            for name, frame in chain + [("interrupt", EXCEPTION)] + handler_chain:
                print("%6d  %s" % (frame, name))
        if total + MARGIN > size:
            raise StackError("the audio core may need %d bytes of its %d, which leaves less than %d"
                             % (total, size, MARGIN))
    except StackError as error:
        sys.exit("check_stack: %s" % error)
    print("stack  %7d of %7d bytes at most on the audio core, interrupt included" % (total, size))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit("usage: check_stack.py OBJDUMP ELF [--chain]")
    check(sys.argv[1], sys.argv[2], "--chain" in sys.argv)
