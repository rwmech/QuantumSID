# check_stack.py
# Works out the deepest stack each core can reach, from the disassembly of the
# finished image, and compares it with the size of that stack.
# Usage: python check_stack.py OBJDUMP ELF [--chain]. build.py runs it. Every run also
# plants a few mistakes and fails if one goes unnoticed.
# Status: complete for the Thumb-2 code GCC makes here
# Required libraries: Python 3.7 standard library; arm-none-eabi-objdump
# Copyright (C) 2026 Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
#
# - A function's frame is the sum of everything in it that lowers the stack pointer.
#   That can only be too high, never too low, unless it happens in a loop.
# - A jump to another function counts like a call.
# - A call through a pointer hides its target. Each one that a core can reach must be
#   listed in INDIRECT, or the check fails. So does recursion.
# - A switch can jump through a table. That is read from the image, and counts only
#   where it leaves the function.
# - On top come the interrupts. One can break into another only if its priority is
#   higher, so each priority in use adds its deepest handler and one exception frame.
#   The check fails if a function that it does not know installs a handler.
# - A processor fault has a stack of its own.

import re
import subprocess
import sys

EXCEPTION = 26 * 4 + 4  # eight registers, eighteen of the FPU, one for alignment
MARGIN = 1024
ROM = "a function in the boot ROM"
ROM_FRAME = 512       # a guess: the ROM is not in the image. Start-up and `boot` call it.

CORES = [
    {"name": "the audio core",
     "root": "core1_wrapper",
     "launch": 12,  # multicore_launch_core1_with_stack puts three words at the top
     "interrupts": [["audio_out::(anonymous namespace)::dma_done()"]]},
    {"name": "core 0",
     "root": "platform_entry",
     "launch": 0,
     # By priority: the UART at the highest, all others at the SDK's default.
     "interrupts": [["host_link::(anonymous namespace)::uart_interrupt()"],
                    ["irq_handler_chain_first_slot", "alarm_pool_irq_handler", "low_priority_worker_irq"]]},
]
# Who may install an interrupt handler. Anyone new must be added above as well.
INSTALLERS = {
    "audio_out::init()", "host_link::init()",
    "runtime_init_default_alarm_pool",   # alarm_pool_irq_handler
    "stdio_usb_init",                    # low_priority_worker_irq, and usb_irq in the USB chain
    "dcd_init",                          # dcd_rp2040_irq in the USB chain
    "irq_add_shared_handler",            # passes one on
}
INSTALL = ("irq_set_exclusive_handler", "irq_add_shared_handler")

# Function: what its calls through pointers lead to. A name after "table:" stands for
# every function whose address is in that object.
USB_DRIVERS = ["table:_usbd_driver", "table:_resetd_driver"]
INDIRECT = {
    "core1_wrapper": ["audio_core::(anonymous namespace)::run()"],
    "platform_entry": ["runtime_init", "main", "exit"],
    "runtime_init_bootrom_reset": [ROM],
    "runtime_init_per_core_bootrom_reset": [ROM],
    "rom_func_lookup": [ROM],
    "rom_reboot": [ROM],
    "watchdog_caused_reboot": [ROM],
    "_retrieve_unique_id_on_boot": [ROM],
    "flash_do_cmd": [ROM],
    "flash_devinfo_ptr": [ROM],
    "flash_enable_xip_via_boot2": [ROM],  # 256 bytes of boot2 code, which is no deeper
    "console::(anonymous namespace)::send_text()": ["stdio_usb_out_chars"],
    "console::poll()": ["stdio_usb_in_chars"],
    "register_tm_clones": [],            # only with transactional memory, never here
    "_ntoa_format": ["_out_buffer", "_out_null"],
    "_vsnprintf": ["_out_buffer", "_out_null"],
    "alarm_pool_irq_handler": ["timer_task", "sleep_until_callback"],
    "irq_handler_chain_first_slot": ["dcd_rp2040_irq", "usb_irq", "irq_handler_chain_remove_tail"],
    "irq_handler_chain_remove_tail": ["irq_add_tail_to_free_list"],
    "low_priority_worker_irq": [],       # stdio_usb_set_chars_available_callback is never called
    "tud_rhport_init": USB_DRIVERS,
    "tud_task_ext": USB_DRIVERS + ["usbd_control_xfer_cb"],
    "configuration_reset": USB_DRIVERS,
    "usbd_control_xfer_cb": USB_DRIVERS,
    "dcd_event_handler": USB_DRIVERS,
    # What the SDK runs from lists at start-up is added from the image, see start_lists().
}

# In the SDK's float library the body of sinf has no name of its own and stands behind
# this short routine, which calls nothing. So its calls look like recursion.
CALLED_FROM_BEHIND = {"frr_core"}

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


def plain(name):
    """The name in the source, without what GCC adds to its variants."""
    return re.sub(r"(\.(constprop|isra|part|cold)(\.\d+)?)+$", "", name)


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


def switch_targets(code, at):
    """Where the jump at this place in the code can go, if it is the one GCC makes for a
    switch: cmp and bhi check the number, add finds the table, which comes right after.
    None if it is anything else."""
    jump = re.match(r"^pc, \[(r\d+), (r\d+), lsl #2\]$", code[at][2])
    if not jump or at < 3:
        return None
    (_, compare, limit), (_, branch, _), (address, add, table) = code[at - 3:at]
    limit = re.match(r"^%s, #(\d+)\b" % jump.group(2), limit)
    table = re.match(r"^%s, pc, #(\d+)\b" % jump.group(1), table)
    if not (limit and table and compare.split(".")[0] == "cmp" and branch.split(".")[0] == "bhi"
            and add.split(".")[0] == "add"):
        return None
    start = (address + 4 & ~3) + int(table.group(1))
    words = {place: int(value.split()[0], 16) & ~1 for place, op, value in code if op == ".word"}
    places = [start + 4 * i for i in range(int(limit.group(1)) + 1)]
    return [words[place] for place in places] if all(place in words for place in places) else None


def deepest(functions, start_name, indirect):
    by_name = {}
    for address, function in functions.items():
        by_name.setdefault(plain(function["name"]), []).append(address)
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
            return [ROM]
        if name in functions:  # an address
            return [name]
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
        frame_pointer = any(op.startswith(("mov", "add")) and re.match(r"^r7, sp\b", args)
                            for _, op, args in function["code"])
        for at, (_, op, args) in enumerate(function["code"]):
            if frame_pointer and op == "mov" and args == "sp, r7":
                continue  # back to where it was
            frame += lowers(op, args, name)
            base = op.split(".")[0]
            target = re.match(r"^(?:r\d+, |lr, |ip, )?([0-9a-f]{8}) <", args)
            if target and re.match(r"^(b|bl|blx|b[a-z]{2}|cbz|cbnz)$", base):
                callee = owner(int(target.group(1), 16))
                if callee == address and plain(name) in CALLED_FROM_BEHIND:
                    continue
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
                cases = switch_targets(function["code"], at)
                if cases is not None:
                    jumps.update(owner(case) for case in cases if owner(case) != address)
                    continue
                if plain(name) not in indirect:
                    raise StackError("%s calls through a pointer (%s %s): list its targets in INDIRECT"
                                     % (name, op, args))
                for target_name in indirect[plain(name)]:
                    callees.update(lookup(target_name))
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

    return visit(lookup(start_name)[0])[:2]


class Image:
    """What objdump says about the finished image."""

    def __init__(self, objdump, elf):
        self.command = [objdump, elf]
        self.functions = read_functions(self.dump("-d", "-C", "--no-show-raw-insn"))
        self.objects = {}  # name: address and size
        for line in self.dump("-t", "-C").splitlines():
            found = re.match(r"^([0-9a-f]+) .{7} \S+\s+([0-9a-f]+)\s+(?:\.hidden )?(.*)$", line)
            if found:
                self.objects[found.group(3).strip()] = int(found.group(1), 16), int(found.group(2), 16)

    def dump(self, *options):
        return subprocess.run([self.command[0]] + list(options) + [self.command[1]], stdout=subprocess.PIPE,
                              check=True, universal_newlines=True).stdout

    def find(self, name):
        if name not in self.objects:
            raise StackError("%s is not in the image" % name)
        return self.objects[name]

    def pointers(self, start, end):
        """The functions whose addresses are stored between two places."""
        data = b""
        for line in self.dump("-s", "--start-address=%d" % start, "--stop-address=%d" % end).splitlines():
            found = re.match(r"^ [0-9a-f]{8} ((?:[0-9a-f]{2,8} ){1,4})", line)
            if found:
                data += bytes.fromhex(found.group(1))
        if len(data) != end - start:
            raise StackError("cannot read the image from %08x to %08x" % (start, end))
        words = [int.from_bytes(data[i:i + 4], "little") & ~1 for i in range(0, len(data), 4)]
        return [word for word in words if word in self.functions]

    def start_lists(self):
        """What the SDK runs from lists before main() and at the start of core 1."""
        begin, end = self.find("__preinit_array_start")[0], self.find("__preinit_array_end")[0]
        per_core = self.find("__pre_init_first_per_core_initializer")[0]
        lists = {"runtime_run_initializers": self.pointers(begin, end),
                 "runtime_run_per_core_initializers": self.pointers(per_core, end),
                 "runtime_init": self.pointers(self.find("__init_array_start")[0],
                                               self.find("__init_array_end")[0])}
        for name, targets in lists.items():
            if not targets:
                raise StackError("the list for %s is empty" % name)
        return lists

    def targets(self, indirect):
        """INDIRECT with the start lists added and every table: replaced by what it holds."""
        result = self.start_lists()
        for name, entries in indirect.items():
            result[name] = []
            for entry in entries:
                if entry.startswith("table:"):
                    start, size = self.find(entry[6:])
                    result[name] += self.pointers(start, start + size)
                else:
                    result[name].append(entry)
        return result

    def stack_size(self, core):
        if core["root"] == "core1_wrapper":
            return self.find("audio_core::(anonymous namespace)::stack")[1]
        return self.find("__StackTop")[0] - self.find("__StackBottom")[0]


def check_installers(functions, installers):
    for function in functions.values():
        for _, op, args in function["code"]:
            found = re.match(r"^[0-9a-f]{8} <(\w+)>$", args)
            if op.startswith("b") and found and found.group(1) in INSTALL and plain(function["name"]) not in installers:
                raise StackError("%s installs an interrupt handler: add it to CORES and INSTALLERS"
                                 % function["name"])


def measure(image, core, indirect, room=None):
    """Returns the bytes needed and the chain. Fails if they do not fit with MARGIN to spare."""
    targets = image.targets(indirect)
    total, chain = deepest(image.functions, core["root"], targets)
    total += core["launch"]
    for handlers in core["interrupts"]:
        depth, below = max((deepest(image.functions, name, targets) for name in handlers), key=lambda x: x[0])
        total += EXCEPTION + depth
        chain = chain + [("interrupt", EXCEPTION)] + below
    size = image.stack_size(core) if room is None else room
    if total + MARGIN > size:
        raise StackError("%s may need %d bytes of its %d, which leaves less than %d"
                         % (core["name"], total, size, MARGIN))
    return total, chain


def expect_failure(what, work):
    try:
        work()
    except StackError:
        return
    raise StackError("a planted mistake went unnoticed: %s" % what)


def check_switches():
    """A switch that jumps into another function, and two jumps that only look like one."""
    def image(compare, entry):
        return {0x100: {"name": "chooser", "code": [
            (0x100, "push", "{r4, lr}"), (0x102, "cmp", compare), (0x104, "bhi.w", "00000100 <chooser>"),
            (0x108, "add", "r1, pc, #4\t@ (adr r1, 110 <chooser+0x10>)"), (0x10a, "ldr.w", "pc, [r1, r6, lsl #2]"),
            (0x10e, "nop", ""), (0x110, ".word", "0x00000101"), (0x114, ".word", entry)]},
                0x200: {"name": "other", "code": [(0x200, "push", "{r4, r5, r6, lr}")]}}
    for entry, depth in (("0x00000101", 8), ("0x00000201", 24)):
        if deepest(image("r6, #1", entry), "chooser", {})[0] != depth:
            raise StackError("a switch is not read right")
    expect_failure("a table longer than what is there", lambda: deepest(image("r6, #2", "0x101"), "chooser", {}))
    expect_failure("a jump with nothing to limit it", lambda: deepest(image("r5, #1", "0x101"), "chooser", {}))


def plant_mistakes(image, core, total):
    expect_failure("a stack one word too small",
                   lambda: measure(image, core, INDIRECT, total + MARGIN - 4))
    for name in ("core1_wrapper",) if core["root"] == "core1_wrapper" else ("console::poll()", "tud_task_ext"):
        less = {key: value for key, value in INDIRECT.items() if key != name}
        expect_failure("%s not listed" % name, lambda: measure(image, core, less))


def check(objdump, elf, show_chain=False):
    try:
        image = Image(objdump, elf)
        check_installers(image.functions, INSTALLERS)
        check_switches()
        for name in INSTALLERS & {"audio_out::init()", "host_link::init()"}:
            expect_failure("an unknown interrupt", lambda: check_installers(image.functions, INSTALLERS - {name}))
        for core in CORES:
            total, chain = measure(image, core, INDIRECT)
            plant_mistakes(image, core, total)
            if show_chain:
                for name, frame in chain:
                    print("%6d  %s" % (frame, name))
            print("stack  %7d of %7d bytes at most on %s, interrupts included"
                  % (total, image.stack_size(core), core["name"]))
    except StackError as error:
        sys.exit("check_stack: %s" % error)


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit("usage: check_stack.py OBJDUMP ELF [--chain]")
    check(sys.argv[1], sys.argv[2], "--chain" in sys.argv)
