#!/usr/bin/env python3
"""Run the original C4 setter and DAP surround dispatcher with boundary mocks."""
import argparse
from itertools import product
from pathlib import Path
import runpy
import struct

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
    UC_ARM_REG_R3, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_CPSR)

common = runpy.run_path(str(Path(__file__).with_name("check-immersive-mode.py")))
BASE, STACK, SP, MOCK, STOP, CONTEXT = (common[k] for k in
    ("BASE", "STACK", "SP", "MOCK", "STOP", "CONTEXT"))
OBJECT = 0x30000000
STRING = OBJECT + 0x4000
ENTRY = BASE + 0x6ea4d
# GOT slots from the SHA256-pinned ELF. Mock only at function boundaries.
STUBS = {
    0x17c69c: ("convert", 0),
    0x17bf2c: ("log", 0),
    0x17bfc8: ("mode", 2),
    0x17bca4: ("psw", 1),
    0x17c388: ("dap_defaults", 1),
    0x17c48c: ("regulator", 3),
    0x17c700: ("speaker_angle", 3),
    0x17b924: ("virtualizer", 2),
    0x17bba8: ("decoder", 2),
    0x17bdd0: ("compressor", 4),
    0x17c324: ("height", 3),
    0x17bfb0: ("bass", 3),
}
PLT = (0x3ce80, 0x3b7d8, 0x3b9b8, 0x3a474, 0x3b014,
       0x3c520, 0x3c83c, 0x3cfac, 0x3a568, 0x3ad08,
       0x3b3b0, 0x3c3f0, 0x3b968)
DRIVERS = ("regulator", "speaker_angle", "virtualizer", "decoder",
           "compressor", "height", "bass")


def check(library):
    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    segments = common["load_image"](library)
    uc.mem_map(BASE, (max(va+n for va, _, n in segments)+4095)&~4095)
    for va, data, _ in segments:
        uc.mem_write(BASE+va, data)
    uc.mem_map(STACK, 0x10000)
    uc.mem_map(MOCK, 0x1000)
    uc.mem_map(OBJECT, 0x5000)

    def word(addr, value):
        uc.mem_write(addr, struct.pack("<I", value))

    def read(addr):
        return struct.unpack("<I", uc.mem_read(addr, 4))[0]

    word(BASE+0x17c828, BASE+0x186750)
    word(BASE+0x186750, CONTEXT)
    word(BASE+0x17b8d4, BASE+0x68fa9)  # actual DAP surround function
    handlers = {}
    for i, (slot, info) in enumerate(STUBS.items()):
        addr = MOCK+0x400+4*i
        word(BASE+slot, addr)
        word(addr, 0xe12fff1e)  # ARM bx lr; hook supplies return value
        handlers[addr] = info
    allowed_plt = {BASE+a+i for a in PLT for i in (0,4,8)}
    calls, trace, writes = [], [], []
    regs = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)
    enum = 0
    fail = ""

    def on_code(emu, addr, size, _):
        if addr in handlers:
            name, nargs = handlers[addr]
            args = tuple(emu.reg_read(reg) for reg in regs[:nargs])
            # Log payloads legitimately differ (the enum and its string).
            calls.append((name, args if name != "log" else
                          (emu.reg_read(UC_ARM_REG_R1),)))
            if name == "convert":
                assert emu.reg_read(UC_ARM_REG_R0) == STRING
                result = enum
            else:
                if name not in ("log", "convert"):
                    assert read(OBJECT+0x25c) == enum
                result = 9 if name == fail else 0
            emu.reg_write(UC_ARM_REG_R0, result)
        elif not (BASE+0x6ea4c <= addr < BASE+0x6eb6c or
                  BASE+0x68fa8 <= addr < BASE+0x691fc or addr in allowed_plt):
            raise RuntimeError(f"Unexpected instruction: {addr:#x}")
        trace.append(addr)

    def on_write(emu, access, addr, size, value, _):
        if not (STACK <= addr <= STACK+0x10000-size or
                (addr == OBJECT+0x25c and size == 4)):
            raise RuntimeError(f"Unexpected write: {addr:#x}, size={size}")
        writes.append((addr, size))

    uc.hook_add(UC_HOOK_CODE, on_code)
    uc.hook_add(UC_HOOK_MEM_WRITE, on_write)

    def run(value, init, dap, mode, level, failure, previous):
        nonlocal enum, fail
        enum, fail = value, failure
        uc.mem_write(OBJECT, bytes(0x5000))
        uc.mem_write(OBJECT, bytes([init]))
        uc.mem_write(OBJECT+4, bytes([dap]))
        word(OBJECT+0x284, mode)
        word(OBJECT+0x25c, previous)
        word(STRING, STRING+16)
        data = (b"none", b"atmos", b"dtsx")[value]
        word(STRING+4, len(data))
        uc.mem_write(STRING+16, data+b"\0")
        word(CONTEXT, level)
        uc.mem_write(SP-0x1000, bytes(0x2000))
        uc.reg_write(UC_ARM_REG_CPSR, 0x30)
        for reg in regs:
            uc.reg_write(reg, 0)
        uc.reg_write(UC_ARM_REG_R0, OBJECT)
        uc.reg_write(UC_ARM_REG_R1, STRING)
        uc.reg_write(UC_ARM_REG_SP, SP)
        uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        calls.clear(); trace.clear(); writes.clear()
        uc.emu_start(ENTRY, STOP, count=10000)
        if uc.reg_read(UC_ARM_REG_PC) != STOP or uc.reg_read(UC_ARM_REG_SP) != SP:
            raise RuntimeError("Setter did not return normally")
        names = [n for n, _ in calls if n != "log"]
        expected = []
        if init:
            expected = ["convert", "mode"]
            if fail != "mode":
                if dap and mode == 1:
                    expected += list(DRIVERS) if value == 1 else ["dap_defaults"]
                    if fail in expected:
                        expected = expected[:expected.index(fail)+1]
                if fail not in expected:
                    expected += ["psw"]
        assert names == expected, (names, expected)
        result = uc.reg_read(UC_ARM_REG_R0)
        assert result == (2 if not init else 9 if fail in names else 0), (result, names)
        assert read(OBJECT+0x25c) == (value if init else previous)
        # Only the intended enum field is allowed to differ in object state.
        word(OBJECT+0x25c, previous)
        return result, tuple(calls), tuple(trace), tuple(writes), bytes(uc.mem_read(OBJECT, 0x4000))

    cases = positive = 0
    for args in product((0,1), (0,1), (0,1,2), (0,6,7),
                        ("", "mode", "dap_defaults", "psw", *DRIVERS), (0,1,2)):
        none, dtsx, atmos = (run(v, *args) for v in (0,2,1))
        if none != dtsx:
            raise SystemExit(f"FAIL: NONE/DTSX differ: {args}")
        positive += none[1] != atmos[1]
        cases += 1
    assert positive, "Atmos control never changed call sequence"
    print(f"pairs={cases} calls={cases*3} mismatches=0 atmos_call_differences={positive}")
    print("PASS: setter and DAP dispatcher; boundary mocks only")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library", type=Path)
    check(parser.parse_args().library)
