"""Run the frame timing logger's compiled ARM code in Unicorn.

Builds the --frame-timing module, loads it with its relocations applied, and
drives it the way the camera would: shutter edges, RAW notices, image and
file notices and card writes, with a scripted microsecond clock. Nikon's
handlers are replaced by stubs that only record that they were called, so
this checks the logger's own logic (session gating, burst numbering, the
pass-through to Nikon's handler, the summary arithmetic and the export
text), not Nikon's firmware. Requires: pip install unicorn; clang/ld.lld 19+.
"""
import re
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
                               UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC)

EXTENSIONS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(EXTENSIONS))
import build_modules  # noqa: E402
from tools import module  # noqa: E402

LOAD_BASE = 0x20000000
RETURN = 0x0ff00000
STACK = 0x0fe00000
US_CLOCK, PROPERTY, DRIVE_MODE = 0x103a30f0, 0x10100490, 0x104d1e8a
NATIVES = {0x10321a4c: "photo", 0x103b9848: "stream", 0x102c109e: "card"}
FULL_DOWN, FULL_UP, HALF_DOWN, HALF_UP = 0x1022aa5d, 0x1022aa25, 0x1022aa83, 0x1022a9ed


def build(records=None):
    captured = {}
    original = module.from_elf

    def keep(data, **kwargs):
        captured["elf"] = data
        return original(data, **kwargs)

    module.from_elf = keep
    try:
        build_modules.FEATURES.clear()
        build_modules.FEATURES.update(build_modules.FRAME_TIMING_FEATURES)
        defines = ("Z72_BIRD_S4", *build_modules.FRAME_TIMING_DEFINES)
        if records:
            defines = (*defines, f"Z72_FRAME_TIMING_RECORDS={records}u")
        image, _ = build_modules.build(defines=defines)
    finally:
        module.from_elf = original
    with tempfile.NamedTemporaryFile(suffix=".elf") as elf:
        elf.write(captured["elf"])
        elf.flush()
        listing = subprocess.run(["llvm-readelf", "-sW", elf.name], check=True,
                                 capture_output=True, text=True).stdout
    # Static names repeat across files: keep the logger's and the exporter's.
    symbols, source = {}, ""
    for line in listing.splitlines():
        parts = line.split()
        if len(parts) < 8 or not parts[0].rstrip(":").isdigit():
            continue
        kind, name = parts[3], parts[7]
        if kind == "FILE":
            source = name
            continue
        if source.startswith(("frame_timing", "export")) or parts[4] == "GLOBAL":
            symbols[name] = int(parts[1], 16) & ~1
    return image, symbols


class Camera:
    def __init__(self, image, symbols, widest=False):
        self.symbols = symbols
        self.widest = widest
        self.time = 4_294_000_000 if widest else 1_000_000
        self.calls = []
        _, _, _, file_size, image_size, bss, _, relocs = struct.unpack_from("<4s7I", image, 0)
        body = bytearray(image[64:64 + image_size])
        for i in range(relocs):
            offset = struct.unpack_from("<I", image, 64 + image_size + 4 * i)[0]
            value = struct.unpack_from("<I", body, offset)[0]
            struct.pack_into("<I", body, offset, value + LOAD_BASE)
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.mem_map(LOAD_BASE, (image_size + bss + 0xfffff) & ~0xfffff)
        uc.mem_write(LOAD_BASE, bytes(body))
        uc.mem_map(0x10000000, 0x01000000)          # firmware code: stubs only
        uc.mem_map(0xb1800000, 0x04800000)          # camera RAM: slots, state bytes
        uc.mem_map(STACK - 0x100000, 0x100000)
        uc.mem_map(RETURN, 0x1000)
        uc.mem_write(0x10321a4c, struct.pack("<I", 0x4ff0e92d))  # prologue guard
        uc.mem_write(0x10230054, struct.pack("<I", 0x47904669))  # RAW call site guard
        uc.hook_add(UC_HOOK_CODE, self.native, begin=0x10000000, end=0x10ffffff)

    def native(self, uc, address, size, data):
        if address == US_CLOCK:
            pointer = uc.reg_read(UC_ARM_REG_R0)
            uc.mem_write(pointer, struct.pack("<Q", self.time & 0xffffffff))
        elif address == PROPERTY:
            uc.reg_write(UC_ARM_REG_R0, 0xffffffff if self.widest else uc.reg_read(UC_ARM_REG_R0) + 1000)
        elif address == DRIVE_MODE:
            uc.reg_write(UC_ARM_REG_R0, 0xffffffff if self.widest else 0x8019)
        elif address in NATIVES:
            self.calls.append((NATIVES[address], uc.reg_read(UC_ARM_REG_R0)))
        else:
            raise AssertionError(f"unexpected firmware call {address:#x}")
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))  # return at once

    def call(self, name, *args):
        uc = self.uc
        for register, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), args):
            uc.reg_write(register, value & 0xffffffff)
        uc.reg_write(UC_ARM_REG_SP, STACK)
        uc.reg_write(UC_ARM_REG_LR, RETURN | 1)
        uc.emu_start((LOAD_BASE + self.symbols[name]) | 1, RETURN, count=50_000_000)
        return uc.reg_read(UC_ARM_REG_R0)

    def word(self, address):
        return struct.unpack("<I", self.uc.mem_read(address, 4))[0]

    def export(self):
        log = LOAD_BASE + self.symbols["log"]
        self.call("collect", log)
        size_offset = (4 * 1024 * 1024)
        size = self.word(log + size_offset)
        return self.uc.mem_read(log, size).decode("ascii")


def check(condition, message):
    if not condition:
        raise AssertionError(message)
    print("ok", message)


def run_burst(cam, frames, period, image_id=0x1234_5600):
    cam.call("shutter", HALF_DOWN)
    cam.time += 50_000
    cam.call("shutter", FULL_DOWN)
    for n in range(frames):
        cam.time += period - 7_000 if n else 30_000      # RAW to RAW = period
        cam.call("raw_notify", 0x041a000f, 0xb1900000, 0, 0)
        cam.time += 2_000
        cam.call("card_dispatch", 1)                      # in/out at the same instant
        cam.time += 5_000
        arg = 0xb1a00000
        cam.uc.mem_write(arg, struct.pack("<I", image_id + 32 * n))
        cam.call("image_before", 0x041f0002, arg)
    cam.time += 10_000
    cam.call("shutter", FULL_UP)
    cam.call("shutter", HALF_UP)


def main():
    image, symbols = build()
    for name in ("shutter", "raw_notify", "photo_notify", "stream_event", "card_dispatch",
                 "image_before", "file_before", "update", "install", "collect", "log"):
        check(name in symbols, f"symbol {name} present")
    cam = Camera(image, symbols)

    # Slots hold Nikon's handlers, as the guards require; install takes them.
    slots = {0xb1864d5c: 0x10321a4d, 0xb1887e80: 0x10321a4d, 0xb18695b8: 0x103b9849, 0xb23af25c: 0x102c109f}
    for slot, native in slots.items():
        cam.uc.mem_write(slot, struct.pack("<I", native))
    cam.call("install")
    check(cam.word(0xb1864d5c) == LOAD_BASE + symbols["photo_notify"] + 1, "photo notice slot taken")
    check(cam.word(0xb1887e80) == LOAD_BASE + symbols["raw_notify"] + 1, "RAW notice slot taken")
    check(cam.word(0xb18695b8) == LOAD_BASE + symbols["stream_event"] + 1, "stream slot taken")
    check(cam.word(0xb23af25c) == LOAD_BASE + symbols["card_dispatch"] + 1, "card writer slot taken")

    # Outside a session nothing but shutter edges is recorded.
    cam.call("raw_notify", 0x041a000f, 0, 0, 0)
    check(cam.word(LOAD_BASE + symbols["head"]) == 0, "idle RAW notice not recorded")
    check(cam.calls[-1] == ("photo", 0x041a000f), "idle RAW notice still reaches Nikon's handler")

    cam.time += 1_000_000
    cam.call("update")
    run_burst(cam, frames=10, period=100_000)                # 10 fps
    cam.time += 10_000_000                                    # session tail expires
    cam.call("update")
    run_burst(cam, frames=8, period=125_000, image_id=0x2000_0000)  # 8 fps
    raw_calls = [c for c in cam.calls if c == ("photo", 0x041a000f)]
    card_calls = [c for c in cam.calls if c[0] == "card"]
    check(len(raw_calls) == 1 + 10 + 8, "every RAW notice passed to Nikon's handler")
    check(len(card_calls) == 18, "every card dispatch passed to Nikon's writer")

    text = cam.export()
    lines = text.splitlines()
    print("\n".join(lines[:40]))
    check("bursts=2" in lines, "two bursts counted")
    raw1 = next(l for l in lines if l.startswith("k=raw:041a000f") and "n=10" in l)
    raw2 = next(l for l in lines if l.startswith("k=raw:041a000f") and "n=8" in l)
    check("mean_us=100000" in raw1 and "min_us=100000" in raw1 and "max_us=100000" in raw1,
          "burst 1 RAW interval 100000 us")
    check("mean_us=125000" in raw2, "burst 2 RAW interval 125000 us")
    check("first_us=30000" in raw1, "first frame 30 ms after the full press")
    burst_keys = [l for l in lines if l.startswith("k=shutter:")]
    check(all(":1022aa5d" in l or ":1022aa25" in l for l in burst_keys),
          "only full-press edges in the burst summaries")
    burst1 = next(l for l in lines if l.startswith("burst1="))
    check("release_mode=1521" in burst1 and "continuous_mode=1522" in burst1 and
          "drive_mode=32793" in burst1,
          "settings snapshot copied into the burst")
    check(sum(1 for l in lines if l.startswith("r=")) == cam.word(LOAD_BASE + symbols["head"]),
          "one raw line per record")
    check("dropped=0" in lines, "no records dropped")

    # A full ring stops recording and counts what it dropped.
    small, small_symbols = build(records=8)
    tiny = Camera(small, small_symbols)
    for slot, native in slots.items():
        tiny.uc.mem_write(slot, struct.pack("<I", native))
    tiny.call("install")
    run_burst(tiny, frames=5, period=100_000)
    small_text = tiny.export().splitlines()
    check("records=8" in small_text, "ring stops at capacity")
    dropped = int(next(l for l in small_text if l.startswith("dropped="))[8:])
    check(dropped > 0, f"overflow counted ({dropped} dropped)")
    # Widest values: every number at ten digits, the clock wrapping mid-burst.
    wide = Camera(image, symbols, widest=True)
    for slot, native in slots.items():
        wide.uc.mem_write(slot, struct.pack("<I", native))
    wide.call("install")
    wide.call("update")
    run_burst(wide, frames=12, period=100_000)
    wide_text = wide.export().splitlines()
    head = next(l for l in wide_text if l.startswith("burst1="))
    check(head.count("=4294967295") == 7, f"widest burst line intact ({len(head)} bytes)")
    wrapped = next(l for l in wide_text if l.startswith("k=raw:041a000f"))
    check("mean_us=100000" in wrapped and "max_us=100000" in wrapped, "intervals survive the clock wrapping")
    print("all frame timing checks passed")


if __name__ == "__main__":
    main()
