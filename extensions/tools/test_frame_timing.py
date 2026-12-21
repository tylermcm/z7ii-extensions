"""Run the frame timing logger's compiled ARM code in Unicorn.

Builds the --frame-timing module, loads it with its relocations applied, and
drives it the way the camera would: shutter edges, RAW notices, image and
file notices and card writes, with a scripted microsecond clock. Nikon's
handlers are replaced by stubs that only record that they were called, so
this checks the logger's own logic (session gating, burst numbering, the
pass-through to Nikon's handler, the summary arithmetic and the export
text), not Nikon's firmware. Requires: pip install unicorn; clang/ld.lld 19+.

The burst period test build (--burst-period MS) is checked the same way, with
a stub for Nikon's interval function. Given the stock Z 7II C 1.70 master
(--firmware PATH or Z72_FIRMWARE; decoded eg1840_mas_01700, never committed),
Nikon's real selector and interval function also run through the module's
callback and trampoline. Without it those checks are skipped.
"""
import argparse
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
                               UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7,
                               UC_ARM_REG_R8, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC)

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
# Burst period test: Nikon's interval function, its continuation after the
# replayed push, the property reads it and the selector make, the release state.
INTERVAL, CONTINUATION, ISLAND = 0x1035a7d2, 0x1035a7d6, 0x100fff30
SELECTOR_PERIOD, CLAMP_PERIOD = 0x1035a850, 0x1035a87c
PROPERTY_494, PROPERTY_BYTE, PROPERTY_200 = 0x103c09e8, 0x1034ffbe, 0x10350d86
RELEASE_STATE = 0xb23f7e64
FIRMWARE_BASE, FIRMWARE_SHA256 = 0x10020000, "478caf02"
STOCK_MS = (1000, 500, 333, 250, 200, 182, 154, 125, 111, 100, 90, 83, 76, 71)


def build(records=None, burst_period=None):
    captured = {}
    original = module.from_elf

    def keep(data, **kwargs):
        captured["elf"] = data
        return original(data, **kwargs)

    module.from_elf = keep
    try:
        features, defines = build_modules.frame_timing_config(burst_period)
        build_modules.FEATURES.clear()
        build_modules.FEATURES.update(features)
        defines = ("Z72_BIRD_S4", *defines)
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
        if source.startswith(("frame_timing", "burst_period", "export")) or parts[4] == "GLOBAL":
            symbols[name] = int(parts[1], 16) & ~1
    return image, symbols


class Camera:
    def __init__(self, image, symbols, widest=False, firmware=None):
        self.symbols = symbols
        self.widest = widest
        self.firmware = firmware
        self.time = 4_294_000_000 if widest else 1_000_000
        self.calls = []
        self.property_494 = 0                      # 1: Nikon's interval function returns 0
        self.af_property = 0                       # property 0x1625: 0 = Single-point condition
        _, _, _, file_size, image_size, bss, _, relocs = struct.unpack_from("<4s7I", image, 0)
        body = bytearray(image[64:64 + image_size])
        for i in range(relocs):
            offset = struct.unpack_from("<I", image, 64 + image_size + 4 * i)[0]
            value = struct.unpack_from("<I", body, offset)[0]
            struct.pack_into("<I", body, offset, value + LOAD_BASE)
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.mem_map(LOAD_BASE, (image_size + bss + 0xfffff) & ~0xfffff)
        uc.mem_write(LOAD_BASE, bytes(body))
        if firmware:
            uc.mem_map(0x10000000, (FIRMWARE_BASE - 0x10000000 + len(firmware) + 0xfffff) & ~0xfffff)
            uc.mem_write(FIRMWARE_BASE, firmware)    # Nikon's code runs, except the stubs below
            stubs = (US_CLOCK, PROPERTY, DRIVE_MODE, PROPERTY_494, PROPERTY_BYTE, PROPERTY_200)
            for stub in stubs:
                uc.hook_add(UC_HOOK_CODE, self.native, begin=stub, end=stub)
        else:
            uc.mem_map(0x10000000, 0x01000000)      # firmware code: stubs only
            uc.hook_add(UC_HOOK_CODE, self.native, begin=0x10000000, end=0x10ffffff)
        uc.mem_map(0xb1800000, 0x04800000)          # camera RAM: slots, state bytes
        uc.mem_map(STACK - 0x100000, 0x100000)
        uc.mem_map(RETURN, 0x1000)
        if not firmware:
            uc.mem_write(0x10321a4c, struct.pack("<I", 0x4ff0e92d))  # prologue guard
            uc.mem_write(0x10230054, struct.pack("<I", 0x47904669))  # RAW call site guard

    def native(self, uc, address, size, data):
        if address == PROPERTY_494:
            uc.reg_write(UC_ARM_REG_R0, self.property_494)
        elif address == PROPERTY_BYTE:
            uc.reg_write(UC_ARM_REG_R0, self.af_property if uc.reg_read(UC_ARM_REG_R0) == 0x1625 else 0)
        elif address == PROPERTY_200:
            uc.reg_write(UC_ARM_REG_R0, 0)
        elif address == CONTINUATION and not self.firmware:
            # Stub of Nikon's interval function after the replayed push.w {r4-r8,lr}.
            index = uc.reg_read(UC_ARM_REG_R0)
            self.calls.append(("interval", index))
            sp = uc.reg_read(UC_ARM_REG_SP)
            saved = struct.unpack("<6I", uc.mem_read(sp, 24))
            for register, value in zip((UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6,
                                        UC_ARM_REG_R7, UC_ARM_REG_R8), saved):
                uc.reg_write(register, value)
            uc.reg_write(UC_ARM_REG_SP, sp + 24)
            value = STOCK_MS_override.get(index, STOCK_MS[index] if index < 14 else 0)
            uc.reg_write(UC_ARM_REG_R0, value)
            uc.reg_write(UC_ARM_REG_PC, saved[5])
            return
        elif address == US_CLOCK:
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

    def call(self, name, *args, stack=()):
        """Call a module symbol, or a firmware address, with r0-r3 and stack arguments."""
        uc = self.uc
        for register, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), args):
            uc.reg_write(register, value & 0xffffffff)
        sp = STACK - 4 * len(stack)
        uc.mem_write(sp, b"".join(struct.pack("<I", value) for value in stack))
        uc.reg_write(UC_ARM_REG_SP, sp)
        uc.reg_write(UC_ARM_REG_LR, RETURN | 1)
        entry = name if isinstance(name, int) else LOAD_BASE + self.symbols[name]
        uc.emu_start(entry | 1, RETURN, count=50_000_000)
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


def install_slots(cam):
    for slot, native in SLOTS.items():
        cam.uc.mem_write(slot, struct.pack("<I", native))
    cam.call("install")


# Slots hold Nikon's handlers, as the guards require; install takes them.
SLOTS = {0xb1864d5c: 0x10321a4d, 0xb1887e80: 0x10321a4d, 0xb18695b8: 0x103b9849, 0xb23af25c: 0x102c109f}


def check_logger():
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
    check(not any(l.startswith(("hook_period", "burst_period")) or "period" in l.split(",")[1:2]
                  for l in lines), "plain logger has no burst period lines")


def period_records(text):
    """(caller, index, nikon_ms, returned_ms, burst) of every 'period' raw line."""
    out = []
    for line in text.splitlines():
        if not line.startswith("r="):
            continue
        t, source, event, argument, aux, burst = line[2:].split(",")
        if source == "period":
            aux = int(aux, 16)
            out.append((int(event, 16), int(argument, 16), aux >> 16, aux & 0xffff, int(burst)))
    return out


def check_burst_period(ms):
    """Module only: the callback with a stub of Nikon's interval function."""
    image, symbols = build(burst_period=ms)
    for name in ("interval", "nikon_interval", "stock", "z72_burst_period_install", "hook_state"):
        check(name in symbols, f"bp{ms}: symbol {name} present")
    trampoline = image[64 + symbols["nikon_interval"]:64 + symbols["nikon_interval"] + 12]
    check(symbols["nikon_interval"] % 4 == 0 and
          trampoline == bytes.fromhex("2de9f041dff800f0") + struct.pack("<I", CONTINUATION | 1),
          f"bp{ms}: trampoline replays push.w {{r4-r8,lr}} and continues at {CONTINUATION + 1:#x}")
    cam = Camera(image, symbols)
    install_slots(cam)
    # The stub master is zero, so the install guard refuses before any write.
    check(cam.word(LOAD_BASE + symbols["hook_state"]) == 2, f"bp{ms}: hash guard refuses a non-stock master")
    check(cam.word(INTERVAL) == 0 and cam.word(ISLAND) == 0, f"bp{ms}: nothing written on mismatch")
    text = cam.export()
    check("hook_period=mismatch" in text.splitlines(), f"bp{ms}: mismatch reported in the log")
    check(f"burst_period_target_ms={ms}" in text.splitlines(), f"bp{ms}: test target in the log header")

    # Outside a session: values only, no records.
    for index in range(14):
        for bit14 in (0, 1):
            for silent in (0, 1):
                expected = ms if (index, bit14, silent) == (9, 0, 0) else STOCK_MS[index]
                got = cam.call("interval", index, bit14, silent)
                if got != expected:
                    raise AssertionError(f"index {index} bit14 {bit14} silent {silent}: {got} != {expected}")
    check(cam.calls.count(("interval", 9)) == 4, f"bp{ms}: Nikon's function runs on every call")
    check(cam.word(LOAD_BASE + symbols["head"]) == 0, f"bp{ms}: no period record outside a session")
    print(f"ok bp{ms}: only index 9, 12-bit, not silent, returns {ms}; 55 other cases unchanged")
    for nikon in (0, 99, 101, 111):                    # index 9 with any other value: untouched
        cam.calls.clear()
        STOCK_MS_override[9] = nikon
        try:
            got = cam.call("interval", 9, 0, 0)
        finally:
            STOCK_MS_override.clear()
        if got != nikon:
            raise AssertionError(f"index 9 with Nikon {nikon} ms returned {got}")
    check(True, f"bp{ms}: index 9 is changed only when Nikon returns exactly 100 ms")

    # In a burst: every call is recorded with both values; the state words land in the burst line.
    cam.uc.mem_write(RELEASE_STATE + 0x48, struct.pack("<I", 100))
    cam.uc.mem_write(RELEASE_STATE + 0x4c, bytes([9]))
    cam.uc.mem_write(RELEASE_STATE + 0x50, struct.pack("<I", ms))
    cam.call("update")
    cam.call("shutter", HALF_DOWN)
    cam.call("shutter", FULL_DOWN)
    for index in (9, 9, 8):
        cam.time += 1000
        cam.call("interval", index, 0, 0)
    cam.uc.mem_write(RELEASE_STATE + 0x48, struct.pack("<I", 111))
    cam.call("shutter", FULL_UP)
    cam.call("shutter", HALF_UP)
    cam.uc.mem_write(LOAD_BASE + symbols["hook_state"], struct.pack("<I", 1))
    text = cam.export()
    lines = text.splitlines()
    records = period_records(text)
    check([r[1:] for r in records] == [(9, 100, ms, 1), (9, 100, ms, 1), (8, 111, 111, 1)],
          f"bp{ms}: period records carry index, Nikon's and the returned period")
    check(all(r[0] == RETURN | 1 for r in records), f"bp{ms}: record event is the caller's return address")
    burst1 = next(l for l in lines if l.startswith("burst1="))
    check(f"press_period_ms=100 press_index=9 press_clamped_ms={ms} release_period_ms=111" in burst1,
          f"bp{ms}: release state words in the burst line")
    check("hook_period=on" in lines, f"bp{ms}: installed state reported")
    # Widest burst line with the state words.
    wide = Camera(image, symbols, widest=True)
    for offset in (0x48, 0x4c, 0x50):
        wide.uc.mem_write(RELEASE_STATE + offset, b"\xff\xff\xff\xff")
    install_slots(wide)
    wide.call("update")
    run_burst(wide, frames=3, period=100_000)
    head = next(l for l in wide.export().splitlines() if l.startswith("burst1="))
    check(head.count("=4294967295") == 11 and head.endswith("key_overflow=0"),
          f"bp{ms}: widest burst line intact ({len(head)} bytes)")


STOCK_MS_override = {}


def thumb_branch(site, destination):
    """B.W from site to destination, as inline_call.c's branch() encodes it."""
    delta = (destination - site - 4) & 0xffffffff
    sign = (delta >> 24) & 1
    first = 0xf000 | (sign << 10) | ((delta >> 12) & 0x3ff)
    second = (0x9000 | ((1 ^ ((delta >> 23) & 1) ^ sign) << 13) | ((1 ^ ((delta >> 22) & 1) ^ sign) << 11) |
              ((delta >> 1) & 0x7ff))
    return struct.pack("<HH", first, second)


def fnv(data):
    value = 2166136261
    for byte in data:
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return value


def check_firmware(firmware, ms):
    """Nikon's real selector and interval function, through the module's callback."""
    import hashlib
    digest = hashlib.sha256(firmware).hexdigest()
    if not digest.startswith(FIRMWARE_SHA256):
        raise AssertionError(f"not the stock Z 7II C 1.70 master (sha256 {digest[:8]}…)")
    image, symbols = build(burst_period=ms)
    cam = Camera(image, symbols, firmware=firmware)
    rel = INTERVAL - FIRMWARE_BASE
    check(firmware[rel:rel + 8] == bytes.fromhex("2de9f04100241646"), "stock entry and continuation words")
    check(firmware[ISLAND - FIRMWARE_BASE:ISLAND - FIRMWARE_BASE + 8] == bytes(8), "island 0x100fff30 is zero")
    check(fnv(firmware[0x1035a712 - FIRMWARE_BASE:0x1035a896 - FIRMWARE_BASE]) == 0xf138e607 and
          fnv(firmware[0x1035a14a - FIRMWARE_BASE:0x1035a14e - FIRMWARE_BASE]) == 0x50867b83,
          "hash constants match the stock master")
    check(cam.call("stock") == 1, f"bp{ms}: module hash guard accepts the stock master")
    cam.uc.mem_write(0x1035a83a, bytes([0x5a]))      # 'movs r4,#100' -> '#90' in Nikon's copy
    check(cam.call("stock") == 0, f"bp{ms}: module hash guard refuses a one-byte change")
    cam.uc.mem_write(0x1035a83a, bytes([0x64]))

    # 1. Each index, directly: Nikon's function against the callback.
    for property_494 in (0, 1):
        cam.property_494 = property_494
        for index in range(14):
            for bit14, silent in ((0, 0), (1, 0), (0, 1), (1, 1)):
                nikon = cam.call(INTERVAL, index, bit14, silent)
                hooked = cam.call("interval", index, bit14, silent)
                expected = ms if (property_494, index, bit14, silent) == (0, 9, 0, 0) else nikon
                if property_494 == 0 and (bit14, silent) == (0, 0) and nikon != STOCK_MS[index]:
                    raise AssertionError(f"Nikon index {index}: {nikon} ms")
                if property_494 and nikon != 0:
                    raise AssertionError(f"property 0x494 = 1 should give 0, got {nikon}")
                if hooked != expected:
                    raise AssertionError(f"index {index} bit14 {bit14} silent {silent} prop {property_494}: "
                                         f"{hooked} != {expected}")
    cam.property_494 = 0
    check(True, f"bp{ms}: real interval function, indices 0-13 x 14-bit x silent: "
                f"identical to Nikon except index 9 (12-bit, not silent) -> {ms} ms")
    cam.property_494 = 1
    check(cam.call("interval", 9, 0, 0) == 0, f"bp{ms}: property 0x494 = 1: Nikon's 0 passes through")
    cam.property_494 = 0

    # 2. Installed as inline_call.c installs it, through Nikon's selector and both tail wrappers.
    cam.uc.mem_write(ISLAND, struct.pack("<II", 0xf000f8df, (LOAD_BASE + symbols["interval"]) | 1))
    cam.uc.mem_write(INTERVAL, thumb_branch(INTERVAL, ISLAND))
    cam.uc.ctl_remove_cache(INTERVAL, INTERVAL + 8)    # drop the translation of the stock entry
    check(cam.call(INTERVAL, 9, 0, 0) == ms, f"bp{ms}: patched entry branches through the island")
    cases = []   # (release, continuous, bit14, silent, af, expected Nikon ms)
    for bit14 in (0, 1):
        for silent in (0, 1):
            for af in (0, 3):                       # 0x1625: 0 Single-point condition, 3 other areas
                if silent:
                    nikon = 154 if bit14 else 125
                elif bit14:
                    nikon = 111 if af == 0 else 125
                else:
                    nikon = 100 if af == 0 else 111
                cases.append((1, 2, bit14, silent, af, nikon))
                cases.append((1, 1, bit14, silent, af, 250 if silent else (200 if bit14 else 182)))
                cases.append((1, 0, bit14, silent, af, 250 if silent and bit14 else 200))
                cases.append((0, 0, bit14, silent, af, 200))
    changed = 0
    for release, continuous, bit14, silent, af, nikon in cases:
        cam.af_property = af
        if silent and bit14 and nikon == 250:
            nikon = 286                              # index 3, silent 14-bit
        expected = ms if nikon == 100 else nikon
        got = cam.call(SELECTOR_PERIOD, 0, release, continuous, 0, stack=(bit14, silent))
        clamped = cam.call(CLAMP_PERIOD, 0, release, continuous, 13, stack=(bit14, silent))
        if got != expected or clamped != expected:
            raise AssertionError(f"release {release} continuous {continuous} 14-bit {bit14} silent {silent} "
                                 f"AF {af}: {got}/{clamped} != {expected}")
        changed += expected != nikon
    check(changed == 1, f"bp{ms}: through Nikon's selector: only C H extended 12-bit Single-point "
                        f"changes (100 -> {ms} ms), {len(cases) - 1} other settings unchanged")
    cam.af_property = 0

    # 3. Recorded during a session, with the caller.
    cam.call("shutter", HALF_DOWN)
    cam.call("shutter", FULL_DOWN)
    cam.call(SELECTOR_PERIOD, 0, 1, 2, 0, stack=(0, 0))
    cam.call(SELECTOR_PERIOD, 0, 1, 2, 0, stack=(1, 0))
    records = period_records(cam.export())
    check([r[1:4] for r in records] == [(9, 100, ms), (8, 111, 111)],
          f"bp{ms}: real calls recorded as period records")


def check_island_unused():
    """The test hook's site and island overlap no hook of the normal feature set."""
    class Checked(Exception):
        pass

    original = module.build
    extra = EXTENSIONS / "plugins/frame_timing/burst_period.c"

    def only_check(*sources, check_sources=None, defines=(), **kwargs):
        compiler = ["clang", "--target=arm-none-eabi", "-mcpu=cortex-a9", "-mthumb", "-mfloat-abi=soft",
                    "-Os", "-ffreestanding", *[f"-I{path}" for path in kwargs.get("include_dirs", ())],
                    *[f"-D{name}" for name in (*defines, "Z72_BURST_PERIOD_MS=90")],
                    "-I", str(build_modules.SDK), "-I", str(build_modules.SDK / "abi")]
        check_sources(compiler, (*sources, extra))
        raise Checked

    saved = dict(build_modules.FEATURES)
    module.build = only_check
    try:
        build_modules.build()
    except Checked:
        pass
    finally:
        module.build = original
        build_modules.FEATURES.clear()
        build_modules.FEATURES.update(saved)
    check(True, "burst period site 0x1035a7d2 and island 0x100fff30 overlap no hook of the normal build")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firmware", type=Path, default=os.environ.get("Z72_FIRMWARE"),
                        help="stock Z 7II C 1.70 master (eg1840_mas_01700); also Z72_FIRMWARE")
    args = parser.parse_args()
    saved = dict(build_modules.FEATURES)
    check_logger()
    for ms in build_modules.BURST_PERIODS:
        check_burst_period(ms)
    build_modules.FEATURES.clear()
    build_modules.FEATURES.update(saved)
    check_island_unused()
    if args.firmware:
        firmware = Path(args.firmware).read_bytes()
        for ms in build_modules.BURST_PERIODS:
            check_firmware(firmware, ms)
    else:
        print("skip firmware checks: no --firmware or Z72_FIRMWARE")
    print("all frame timing checks passed")


if __name__ == "__main__":
    main()
