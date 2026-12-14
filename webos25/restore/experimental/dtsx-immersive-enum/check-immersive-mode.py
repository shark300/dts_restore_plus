#!/usr/bin/env python3
"""Execute the C4 43.21.96 ARM mode selector and its local helpers.
Only external logging and its context are mocked. Requires Unicorn 2.
"""
import argparse
import hashlib
import struct
from pathlib import Path

SHA256 = 'b28998bc9c281e016d730d844e08654390bbfce93a1b49f21563080c2e245074'
BASE = 0x01000000
STACK = 0x10000000
SP = STACK + 0x8000
MOCK = 0x20000000
STOP = MOCK + 0x100
CONTEXT = MOCK + 0x200
ENTRY = BASE + 0x11b55d
# Relocations for this exact image; preserve the Thumb bit on local helpers.
RELOCS = {
    0x17bf2c: MOCK,            # _PmLogMsgKV (ARM stub)
    0x17c568: BASE + 0x11b501, # isSoundModeForAiSound
    0x17bff4: BASE + 0x11b539, # isAiSoundGenAndLneSupportedForAiSound
    0x17bb50: BASE + 0x11b52d, # isVESupported
    0x17c470: BASE + 0x11b4e1, # isSESupported
    0x17c5c4: BASE + 0x11b4ed, # isSoundPlusSoundMode
    0x17c828: BASE + 0x186750, # GLOB_DAT aalSeLogContext
}
PLT = (0x3b7d8, 0x3cad0, 0x3ba3c, 0x3abfc, 0x3c7e8, 0x3cbf0)
CONFIGS = (
    (70, 1, 0, 0, 0, 0), (70, 1, 2, 1, 2, 6),
    (0, 1, 2, 5, 3, 0), (70, 2, 1, 16, 1, 2),
    (1, 0, 0, 22, 0, 1), (70, 1, 2, 10, 6, 6),
    (2, 1, 1, 11, 1, 0), (71, 3, 3, 20, 7, 7),
)
BOOL_ARGS = (4, 5, 6, 7, 10, 11, 12, 14, 15, 16)
SCALAR_ARGS = (0, 1, 2, 3, 9, 13)


def load_image(path):
    blob = Path(path).read_bytes()
    digest = hashlib.sha256(blob).hexdigest()
    if digest != SHA256:
        raise SystemExit(f'Unsupported library SHA256: {digest}')
    if blob[:6] != b'\x7fELF\x01\x01' or struct.unpack_from('<H', blob, 18)[0] != 40:
        raise SystemExit('Expected ARM ELF32 little-endian')
    off = struct.unpack_from('<I', blob, 28)[0]
    size, count = struct.unpack_from('<HH', blob, 42)
    segments = []
    for i in range(count):
        kind, pos, va, _, filesz, memsz, _, _ = struct.unpack_from('<8I', blob, off+i*size)
        if kind == 1:
            if filesz > memsz or pos+filesz > len(blob):
                raise SystemExit('Invalid ELF segment')
            segments.append((va, blob[pos:pos+filesz], memsz))
    return segments


def execute(path, quick):
    from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE, UC_HOOK_MEM_WRITE
    from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2,
        UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
        UC_ARM_REG_R8, UC_ARM_REG_R9, UC_ARM_REG_R10, UC_ARM_REG_R11, UC_ARM_REG_R12,
        UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_CPSR)
    regs = (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
        UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
        UC_ARM_REG_R8, UC_ARM_REG_R9, UC_ARM_REG_R10, UC_ARM_REG_R11, UC_ARM_REG_R12)
    segments = load_image(path)
    uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
    end = max(va+memsz for va, _, memsz in segments)
    uc.mem_map(BASE, (end+4095)&~4095)
    for va, data, _ in segments:
        uc.mem_write(BASE+va, data)
    uc.mem_map(STACK, 0x10000)
    uc.mem_map(MOCK, 0x1000)
    # mov r0,#0; bx lr (ARM; the original PLT calls via interworking).
    uc.mem_write(MOCK, struct.pack('<II', 0xe3a00000, 0xe12fff1e))
    for off, addr in RELOCS.items():
        uc.mem_write(BASE+off, struct.pack('<I', addr))
    trace = []
    writes = []
    logs = []
    allowed_plt = {BASE+a+i for a in PLT for i in (0,4,8)} | {BASE+0x3cbec, BASE+0x3cbee}

    def on_code(emu, address, size, _):
        if not (BASE+0x11b4e0 <= address < BASE+0x11b830 or
                address in allowed_plt or address in (MOCK, MOCK+4)):
            raise RuntimeError(f'Unexpected code at {address:#x}')
        trace.append(address)
        if address == MOCK:
            logs.append(1)

    def on_write(emu, access, address, size, value, _):
        if not STACK <= address <= STACK+0x10000-size:
            raise RuntimeError(f'Unexpected non-stack write at {address:#x}')
        writes.append((address-SP, size))

    uc.hook_add(UC_HOOK_CODE, on_code)
    uc.hook_add(UC_HOOK_MEM_WRITE, on_write)

    def run(args, level):
        uc.reg_write(UC_ARM_REG_CPSR, 0x30)
        for reg in regs:
            uc.reg_write(reg, 0)
        for reg, value in zip(regs[:4], args[:4]):
            uc.reg_write(reg, value & 0xffffffff)
        uc.mem_write(SP-0x400, bytes(0x800))
        uc.mem_write(SP, struct.pack('<13I', *(v & 0xffffffff for v in args[4:])))
        uc.mem_write(BASE+0x186750, struct.pack('<I', CONTEXT))
        uc.mem_write(CONTEXT, struct.pack('<I', level))
        uc.reg_write(UC_ARM_REG_SP, SP)
        uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        trace.clear(); writes.clear(); logs.clear()
        uc.emu_start(ENTRY, STOP, count=2000)
        if uc.reg_read(UC_ARM_REG_PC) != STOP or uc.reg_read(UC_ARM_REG_SP) != SP:
            raise RuntimeError('Function did not return normally')
        return (uc.reg_read(UC_ARM_REG_R0), tuple(trace), tuple(writes), len(logs))

    pairs = positive = 0
    modes = set()
    for config in CONFIGS:
        for flags in range(0, 1024, 17 if quick else 1):
            args = [0]*17
            for index, value in zip(SCALAR_ARGS, config):
                args[index] = value
            for bit, index in enumerate(BOOL_ARGS):
                args[index] = (flags >> bit) & 1
            for level in (0, 6):
                args[8] = 0
                none = run(args, level)
                args[8] = 2
                dtsx = run(args, level)
                if none != dtsx:
                    raise SystemExit(f'FAIL NONE vs DTSX: {args=} {level=} '
                                     f'{none[0]=} {dtsx[0]=}')
                args[8] = 1
                atmos = run(args, level)
                positive += none[0] != atmos[0]
                modes.add(none[0])
                pairs += 1
    print(f'pairs={pairs} calls={pairs*3} mismatches=0 '
          f'atmos_different={positive} modes={sorted(modes)}')
    if not positive:
        raise SystemExit('FAIL: Atmos positive control did not change any result')
    if not quick and (pairs, positive, modes) != (16384, 872, {1,2,4}):
        raise SystemExit('FAIL: ARM results differ from the local lifted-code reference')
    print('PASS: NONE/DTSX return, instruction path, stack-write footprint and logging calls')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('library', type=Path)
    parser.add_argument('--quick', action='store_true', help='smaller diagnostic matrix')
    options = parser.parse_args()
    execute(options.library, options.quick)
