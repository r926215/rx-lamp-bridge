"""Emulates DELI_Pack_Encode from the APK's libmsglibrary.so (arm64) with Unicorn and
compares it with rxlight/encoder.py on 3000 random inputs.
Usage: python3 -I tools/verify_against_native.py path/to/libmsglibrary.so path/to/python
Needs: pip install unicorn pyelftools
"""
import sys, random
from unicorn import *
from unicorn.arm64_const import *
from elftools.elf.elffile import ELFFile
sys.path.insert(0, sys.argv[2])  # path to the python/ folder
from rxlight.encoder import deli_pack_encode

so = sys.argv[1]
mu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
f = open(so, 'rb'); elf = ELFFile(f)
mu.mem_map(0, 0x40000)
for seg in elf.iter_segments():
    if seg['p_type'] == 'PT_LOAD':
        mu.mem_write(seg['p_vaddr'], seg.data())
# GLOB_DAT relocations used by DELI_Pack_Encode
for got, tgt in [(0x32f78, 0x334b0), (0x32fb0, 0x26fc3), (0x32fb8, 0x26fd3)]:
    mu.mem_write(got, tgt.to_bytes(8, 'little'))
STACK, TLS, DATA, RET = 0x100000, 0x200000, 0x300000, 0x400000
mu.mem_map(STACK, 0x10000); mu.mem_map(TLS, 0x1000); mu.mem_map(DATA, 0x1000); mu.mem_map(RET, 0x1000)
mu.reg_write(UC_ARM64_REG_TPIDR_EL0, TLS)
def hook(uc, addr, size, ud):
    if addr in (0xe900, 0xdd50):   # hex-format helper and log: skip
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_LR))
mu.hook_add(UC_HOOK_CODE, hook, begin=0xdd50, end=0xe904)

def native(mode, addr, dev, pid, key, args, rnd):
    mu.mem_write(DATA, bytes(addr)); mu.mem_write(DATA+0x10, bytes(args)); mu.mem_write(DATA+0x20, bytes(31))
    regs = [mode, DATA, dev, pid, key, DATA+0x10, rnd & 0xffffffff, DATA+0x20]
    for r, v in zip([UC_ARM64_REG_X0,UC_ARM64_REG_X1,UC_ARM64_REG_X2,UC_ARM64_REG_X3,UC_ARM64_REG_X4,UC_ARM64_REG_X5,UC_ARM64_REG_X6,UC_ARM64_REG_X7], regs):
        mu.reg_write(r, v)
    mu.reg_write(UC_ARM64_REG_SP, STACK + 0x8000); mu.reg_write(UC_ARM64_REG_LR, RET)
    mu.emu_start(0xe5a8, RET)
    return bytes(mu.mem_read(DATA+0x20, 31))

ok = 0
rng = random.Random(1)
cases = [(0, [0x12,0x34,0x56,0x78], 255, 1, 0x11, [0x22,0x33,0x44], 4660)]
for _ in range(3000):
    key = rng.choice([0xB4,0xB3,0xB2,0xB0,0xB5,0xB7,0xA6,0xD3,0xD1, rng.randrange(256)])
    cases.append((rng.randrange(2), [rng.randrange(256) for _ in range(4)], rng.randrange(256), rng.randrange(257), key, [rng.randrange(256) for _ in range(3)], rng.randrange(-2**31, 2**31)))
for c in cases:
    n = native(*c); p = deli_pack_encode(*c)
    if n != p:
        print('MISMATCH', c, n.hex(), p.hex()); break
    ok += 1
print('matched', ok, 'of', len(cases))
print('sample', native(*cases[0]).hex(' '))
