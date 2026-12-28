#!/usr/bin/env python3
"""Differential test: run original x86 routines in an emulator and compare them
with the behaviour implemented in src/original.

Usage: python -I tools/verify_against_original.py <EvilTwin.exe>   (needs: pip install unicorn)
The game itself is never started; only single functions are emulated.
"""
import random
import struct
import sys

from unicorn import UC_ARCH_X86, UC_MODE_32, Uc
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_ESP

BASE, STACK, HEAP, STOP = 0x400000, 0x10000000, 0x20000000, 0x30000000
f32 = lambda x: struct.unpack("<f", struct.pack("<f", x))[0]


class Original:
    def __init__(self, path):
        data = open(path, "rb").read()
        self.uc = uc = Uc(UC_ARCH_X86, UC_MODE_32)
        uc.mem_map(BASE, 0x200000)
        uc.mem_write(BASE, data[:0xF7000])  # file offsets equal RVAs up to .rsrc
        for base in (STACK, HEAP, STOP):
            uc.mem_map(base, 0x10000)

    def call(self, address, this, *args):
        esp = STACK + 0x8000
        self.uc.mem_write(esp, struct.pack("<I", STOP) + b"".join(struct.pack("<I", a & 0xFFFFFFFF) for a in args))
        self.uc.reg_write(UC_X86_REG_ESP, esp)
        self.uc.reg_write(UC_X86_REG_ECX, this)
        self.uc.emu_start(address, STOP, count=100000)
        return self.uc.reg_read(UC_X86_REG_EAX)

    def put(self, address, fmt, *v):
        self.uc.mem_write(address, struct.pack("<" + fmt, *v))

    def get(self, address, fmt):
        return struct.unpack("<" + fmt, self.uc.mem_read(address, struct.calcsize(fmt)))[0]


def check_hash(o, rng):
    for _ in range(300):
        key = bytes(rng.randrange(256) for _ in range(12))
        this, buf = HEAP, HEAP + 0x1000
        o.put(this + 0x10, "ii", 12, 0x100)
        o.uc.mem_write(buf, key)
        got = o.call(0x4CD3A0, this, buf)
        total = sum(struct.unpack("12b", key))
        want = abs(total) % 0x100 * (1 if total >= 0 else -1)  # C remainder
        assert got == want & 0xFFFFFFFF, (key, got, want)
    print("0x004CD3A0 bfileHash:            300 cases identical")


def check_speed(o, rng):
    """GroundSpeed::stepOriginal versus the grounded branch of 0x00423060."""
    this, engine, contacts = HEAP, HEAP + 0x2000, HEAP + 0x3000
    phases = {0: 0, 1: 0, 2: 0}
    for _ in range(3000):
        o.uc.mem_write(HEAP, bytes(0x4000))
        o.put(0x4F6E0C, "I", engine)
        dt = f32(rng.uniform(0.002, 0.05))
        o.put(engine + 0x6C, "f", dt)
        for i, (field, touching) in enumerate(((0x234, 1), (0x238, 0), (0x23C, 0))):
            o.put(this + field, "I", contacts + i * 0x100)
            o.put(contacts + i * 0x100 + 0x38, "I", touching)
        target, current, maximum = (f32(rng.uniform(0, 12)) for _ in range(3))
        at, dtv = f32(rng.uniform(0, 2)), f32(rng.uniform(-2, 0))
        ar, dr = f32(rng.uniform(1, 15)), f32(rng.uniform(1, 15))
        ae, de = rng.randrange(2), rng.randrange(2)
        o.put(this + 0x344, "fff", target, current, maximum)
        o.put(this + 0x358, "ii", ae, de)
        o.put(this + 0x36C, "ffff", at, dtv, ar, dr)
        o.put(this + 0xF4, "fff", 0, 0, 1)
        o.put(this + 0x2E4, "ffff", 0, 1, 0, 1)
        o.put(this + 0x2F4, "ffff", 0, 1, 0, 1)
        o.call(0x423060, this)
        diff = target - current
        if diff > at and ae:
            phase, want = 1, current + ar * dt * diff
        elif diff < dtv and de and maximum - current > dtv:
            phase, want = 2, current + dr * dt * diff
        else:
            phase, want = 0, target
        got = o.get(this + 0x348, "f")
        phases[phase] += 1
        assert abs(got - want) < 1e-4, (phase, got, want)
    print(f"0x00423060 GroundSpeed:         3000 cases identical (direct/accelerate/decelerate = {tuple(phases.values())})")


if __name__ == "__main__":
    original, rng = Original(sys.argv[1]), random.Random(1)
    check_hash(original, rng)
    check_speed(original, rng)
