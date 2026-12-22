"""Run the top display histogram test module's compiled ARM code in Unicorn.

Builds the --top-display-test module, loads it with its relocations applied
and calls its two hooks the way Nikon's tasks would: the EX send's queue call
(hook A, 0x10205532) and the EX manager's send pass (hook B, 0x106D0C3A).
Nikon's handlers are stubs that record their arguments, so this checks the
module's own logic: which snapshot bytes change (only 0x01..0x03 and the 32
bin bytes), the signature, the bin packing against an independent decoder
(and z7ii-qemu's z72_shoulder_patch.unpack_bins when that checkout is found),
OFF pass-through, stale-bin and foreign-frame refusal, the test pattern and
the forced-send dirty mark and its gates (no fresh or unchanged bins, capture,
Nikon's route-1 EX queue still holding a descriptor).

It also checks that the normal build is unchanged byte for byte
(NORMAL_SHA256, v0.39.4) and that the hook islands overlap nothing.

Given the stock Z 7II C 1.70 master (--firmware PATH or Z72_FIRMWARE;
decoded eg1840_mas_01700, never committed), Nikon's real tag-4 packer runs
before hook A, and both patched call sites are executed through their
islands. Requires: pip install unicorn; clang/ld.lld 19+.
"""
import argparse
import hashlib
import os
import random
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
                               UC_ARM_REG_R6, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC)

EXTENSIONS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(EXTENSIONS))
import build_modules  # noqa: E402
from tools import module  # noqa: E402

NORMAL_SHA256 = "5ba775209a03266418cc6a9871b5e3cb7426ba342a479a7fb96eddc7d2fa78ef"  # v0.39.4
LOAD_BASE = 0x20000000
RETURN = 0x0ff00000
STACK = 0x0fe00000
FIRMWARE_BASE, FIRMWARE_SHA256 = 0x10020000, "478caf02"
SNAPSHOT, TAG5_BUFFER = 0xb25db134, 0xb25db1a4
US_CLOCK, EX_QUEUE, SEND_PASS, MODEL_SERVICE, EVENT_SET = (0x103a30f0, 0x10205698, 0x1061d462,
                                                           0x1052e48c, 0x1061d3b6)
EX_QUEUE_BUSY = 0x10205632
MEMSET = 0x103e496a
QUEUE_SITE, QUEUE_ISLAND, SEND_SITE, SEND_ISLAND = 0x10205532, 0x100ffd68, 0x106d0c3a, 0x100ffd70
SERVICE, MODELS = 0xb1900000, 0xb1900100
OUT = 0xb1a00000
# Plan section 2 / z7ii-qemu z72_shoulder_patch.py: signature and bin bytes.
SIGNATURE_BYTES = (0x01, 0x02, 0x03)
BIN_BYTES = (tuple(range(0x26, 0x2c)) + tuple(range(0x33, 0x38)) + tuple(range(0x3b, 0x40)) +
             tuple(range(0x42, 0x48)) + tuple(range(0x53, 0x58)) + tuple(range(0x5f, 0x64)))
SPARE_BYTES = ((0x01, 0x02, 0x03, 0x07, 0x09, 0x0b, 0x15, 0x16, 0x17, 0x23) + tuple(range(0x26, 0x2c)) +
               tuple(range(0x33, 0x38)) + tuple(range(0x3b, 0x40)) + tuple(range(0x42, 0x48)) +
               tuple(range(0x53, 0x58)) + tuple(range(0x5f, 0x64)) + (0x6e, 0x6f))
ALLOWED = set(SIGNATURE_BYTES) | set(BIN_BYTES)
OFF, ON, PATTERN = 0, 1, 2
assert len(BIN_BYTES) == 32 and set(BIN_BYTES) <= set(SPARE_BYTES) and len(SPARE_BYTES) == 44


def check(condition, message):
    if not condition:
        raise AssertionError(message)
    print("ok", message)


def build_test():
    captured = {}
    original = module.from_elf

    def keep(data, **kwargs):
        captured["elf"] = data
        return original(data, **kwargs)

    saved = dict(build_modules.FEATURES)
    module.from_elf = keep
    try:
        features, defines = build_modules.top_display_test_config()
        build_modules.FEATURES.clear()
        build_modules.FEATURES.update(features)
        image, _ = build_modules.build(defines=("Z72_BIRD_S4", *defines))
    finally:
        module.from_elf = original
        build_modules.FEATURES.clear()
        build_modules.FEATURES.update(saved)
    with tempfile.NamedTemporaryFile(suffix=".elf") as elf:
        elf.write(captured["elf"])
        elf.flush()
        listing = subprocess.run(["llvm-readelf", "-sW", elf.name], check=True,
                                 capture_output=True, text=True).stdout
    symbols, source = {}, ""
    for line in listing.splitlines():
        parts = line.split()
        if len(parts) < 8 or not parts[0].rstrip(":").isdigit():
            continue
        kind, name = parts[3], parts[7]
        if kind == "FILE":
            source = name
            continue
        if source.startswith("tdh_") or (parts[4] == "GLOBAL" and name.startswith(("tdh_", "z72_diagnostics"))):
            symbols.setdefault(name, int(parts[1], 16) & ~1)
    return image, symbols


class Camera:
    def __init__(self, image, symbols, firmware=None):
        self.symbols = symbols
        self.time = 1_000_000
        self.calls = []
        self.queue_busy = 0
        _, _, _, _, image_size, bss, _, relocs = struct.unpack_from("<4s7I", image, 0)
        body = bytearray(image[64:64 + image_size])
        for i in range(relocs):
            offset = struct.unpack_from("<I", image, 64 + image_size + 4 * i)[0]
            value = struct.unpack_from("<I", body, offset)[0]
            struct.pack_into("<I", body, offset, value + LOAD_BASE)
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.mem_map(LOAD_BASE, (image_size + bss + 0xfffff) & ~0xfffff)
        uc.mem_write(LOAD_BASE, bytes(body))
        self.firmware = firmware
        if firmware:
            uc.mem_map(0x10000000, (FIRMWARE_BASE - 0x10000000 + len(firmware) + 0xfffff) & ~0xfffff)
            uc.mem_write(FIRMWARE_BASE, firmware)
            for stub in (US_CLOCK, EX_QUEUE, SEND_PASS, MODEL_SERVICE, EVENT_SET, EX_QUEUE_BUSY):
                uc.hook_add(UC_HOOK_CODE, self.native, begin=stub, end=stub)
        else:
            uc.mem_map(0x10000000, 0x01000000)
            uc.hook_add(UC_HOOK_CODE, self.native, begin=0x10000000, end=0x10ffffff)
        uc.mem_map(0xb1800000, 0x04800000)
        uc.mem_map(STACK - 0x100000, 0x100000)
        uc.mem_map(RETURN, 0x1000)
        uc.mem_write(0xb23f6a80, bytes([2]))          # capture idle

    def native(self, uc, address, size, data):
        r = [uc.reg_read(x) for x in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)]
        if address == US_CLOCK:
            uc.mem_write(r[0], struct.pack("<Q", self.time & 0xffffffff))
        elif address == EX_QUEUE:
            out = struct.unpack("<IIBxxxI", uc.mem_read(r[1], 16))
            payload = bytes(uc.mem_read(out[0], out[1])) if out[1] <= 0x100 else b""
            self.calls.append(("queue", r[0], r[1], out, payload))
            uc.reg_write(UC_ARM_REG_R0, 0x5a)
        elif address == SEND_PASS:
            self.calls.append(("send_pass", *r))
            uc.reg_write(UC_ARM_REG_R0, 0)
        elif address == MODEL_SERVICE:
            uc.reg_write(UC_ARM_REG_R0, SERVICE)
        elif address == EVENT_SET:
            self.calls.append(("event", r[0], r[1]))
        elif address == EX_QUEUE_BUSY:
            self.calls.append(("queue_busy", r[0]))
            uc.reg_write(UC_ARM_REG_R0, self.queue_busy)
        else:
            raise AssertionError(f"unexpected firmware call {address:#x}")
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))

    def call(self, name, *args, start=None, until=RETURN):
        uc = self.uc
        for register, value in zip((UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3), args):
            uc.reg_write(register, value & 0xffffffff)
        if start is None:
            uc.reg_write(UC_ARM_REG_SP, STACK)
        uc.reg_write(UC_ARM_REG_LR, RETURN | 1)
        entry = name if isinstance(name, int) else LOAD_BASE + self.symbols[name]
        uc.emu_start(entry | 1, until, count=5_000_000)
        return uc.reg_read(UC_ARM_REG_R0)

    def word(self, address):
        return struct.unpack("<I", self.uc.mem_read(address, 4))[0]

    def var(self, name):
        return LOAD_BASE + self.symbols[name]

    def set_mode(self, mode):
        self.uc.mem_write(self.var("mode"), struct.pack("<I", mode))

    def counters(self):
        names = ("hook_calls top_frames other_frames modified skip_off skip_tag skip_stale skip_nonzero "
                 "force_requested force_skip_capture force_skip_power force_unconsumed force_acknowledged "
                 "force_marked force_already_dirty force_model_missing frames_after_force send_pass_calls "
                 "hh_offers hh_published indep_ok indep_fail indep_empty indep_blocked pattern_frames "
                 "install_attempts restores force_skip_no_bins force_skip_unchanged force_skip_late_capture "
                 "force_skip_queue_busy").split()
        base = self.var("stat")
        return {n: self.word(base + 4 * i) for i, n in enumerate(names)}


def stock_snapshot(rng):
    """A stock-shaped tag-4 snapshot: random mapped fields, the 44 spare bytes zero."""
    data = bytearray(rng.randrange(256) for _ in range(0x70))
    data[0] = 4
    for offset in SPARE_BYTES:
        data[offset] = 0
    return bytes(data)


def put_out(cam, buffer, length, route, tag):
    cam.uc.mem_write(OUT, struct.pack("<IIBxxxI", buffer, length, route, tag))


def decode(payload):
    """Independent decoder of the documented layout (plan section 8)."""
    bins = []
    for offset in BIN_BYTES:
        bins += [payload[offset] >> 4, payload[offset] & 15]
    return bins


def reference_bins(samples):
    """Python model of the module's 256 -> 64 downsample and 0..15 scale."""
    sums = [min(sum(samples[4 * i:4 * i + 4]), 0xffffffff) for i in range(64)]
    nonzero = [s for s in sums if s]
    peak, mean = max(sums), min(sum(nonzero), 0xffffffff) // len(nonzero)  # saturating total
    scale = peak if mean > 0x3fffffff else min(peak, mean << 2)
    out = []
    for s in sums:
        if s >= scale:
            out.append(15)
            continue
        d = scale
        while d > 0x0fffffff:
            d >>= 1
            s >>= 1
        out.append(min(15, (s * 15 + (d >> 1)) // d))
    return out


def qemu_decoder():
    """z7ii-qemu's unpack_bins, used only to cross-check (imported, never copied)."""
    roots = [os.environ.get("Z72_QEMU_TOOLS"), str(EXTENSIONS.parents[1] / "z7ii-qemu" / "tools")]
    for root in filter(None, roots):
        if (Path(root) / "z72_shoulder_patch.py").is_file():
            sys.path.insert(0, root)
            try:
                import z72_shoulder_patch as patch
            except Exception as error:  # its imports need the z7ii-qemu environment
                print(f"skip z7ii-qemu cross-check: {error}")
                return None
            finally:
                sys.path.remove(root)
            return patch
    print("skip z7ii-qemu cross-check: no checkout (set Z72_QEMU_TOOLS)")
    return None


def send_frame(cam, payload, buffer=SNAPSHOT, length=0x70, route=1, tag=4, channel=4):
    cam.uc.mem_write(buffer, payload)
    put_out(cam, buffer, length, route, tag)
    cam.calls.clear()
    result = cam.call("queue_hook", channel, OUT, 0x11, 0x22)
    queue = [c for c in cam.calls if c[0] == "queue"]
    if not (len(queue) == 1 and queue[0][1] == channel and queue[0][2] == OUT and result == 0x5a):
        raise AssertionError(f"Nikon's queue not called once with the same arguments: {cam.calls}")
    return queue[0][4]


def changed(before, after):
    return {i for i in range(len(before)) if before[i] != after[i]}


def check_hooks(cam, patch):
    rng = random.Random(0x7d4)
    for name in ("queue_hook", "send_pass_hook", "tdh_offer_samples", "test_pattern", "request_send",
                 "mode", "stat", "force_pending", "hooks_active", "collect"):
        check(name in cam.symbols, f"symbol {name} present")

    print("every call below: Nikon's queue / send pass runs exactly once with the caller's arguments")
    # OFF: the snapshot passes untouched.
    cam.set_mode(OFF)
    stock = stock_snapshot(rng)
    after = send_frame(cam, stock)
    check(after == stock, "OFF: snapshot byte-identical")
    check(cam.counters()["skip_off"] == 1, "OFF: counted as skip_off")

    # ON without bins: untouched.
    cam.set_mode(ON)
    after = send_frame(cam, stock)
    check(after == stock and cam.counters()["skip_stale"] == 1, "ON without fresh bins: untouched")

    # ON with live bins from histogram_horizon's samples.
    for trial in range(20):
        samples = [rng.randrange(0, 4000) if rng.random() > 0.2 else 0 for _ in range(256)]
        if trial == 0:
            samples = [0] * 255 + [10_000_000]                   # a single clipped bin
        if trial == 1:
            samples = [0x40000000] * 256                         # saturating sums
        if not any(samples):
            continue
        address = 0xb1b00000
        cam.uc.mem_write(address, struct.pack("<256I", *samples))
        cam.call("tdh_offer_samples", address)
        stock = stock_snapshot(rng)
        after = send_frame(cam, stock)
        diff = changed(stock, after)
        if not diff <= ALLOWED:
            raise AssertionError(f"trial {trial}: changed bytes outside the layout: {sorted(diff - ALLOWED)}")
        if tuple(after[1:4]) != (0x48, 0x47, 1):
            raise AssertionError(f"trial {trial}: signature {after[1:4].hex()}")
        expected = reference_bins(samples)
        if decode(after) != expected:
            raise AssertionError(f"trial {trial}: bins {decode(after)} != {expected}")
        if patch and (patch.unpack_bins(after) != expected or not patch.has_signature(after)):
            raise AssertionError(f"trial {trial}: z7ii-qemu decoder disagrees")
    check(True, "ON: only 0x01-0x03 and the 32 bin bytes change; signature 'H','G',1; "
                "bins match the reference downsample" + (" and z7ii-qemu's decoder" if patch else ""))

    # Foreign frames: tag-5 buffer, wrong length/route/tag.
    for buffer, length, route, tag in ((TAG5_BUFFER, 0xf0, 1, 5), (SNAPSHOT, 0x6f, 1, 4),
                                       (SNAPSHOT, 0x70, 2, 4), (SNAPSHOT, 0x70, 1, 1)):
        payload = bytes(rng.randrange(256) for _ in range(length))
        if buffer == SNAPSHOT:
            payload = stock_snapshot(rng)[:length]
        after = send_frame(cam, payload, buffer, length, route, tag)
        if after != payload:
            raise AssertionError(f"foreign frame {buffer:#x}/{length:#x}/{route}/{tag} changed")
    check(True, "frames other than {0xB25DB134, 0x70, route 1, tag 4} untouched")

    # A spare byte not zero: Nikon wrote it, leave the frame alone.
    for offset in (0x02, 0x26, 0x63):
        stock = bytearray(stock_snapshot(rng))
        stock[offset] = 0x5a
        before = cam.counters()["skip_nonzero"]
        after = send_frame(cam, bytes(stock))
        if after != bytes(stock) or cam.counters()["skip_nonzero"] != before + 1:
            raise AssertionError(f"non-zero spare byte {offset:#x} not refused")
    check(True, "a non-zero target byte leaves the frame untouched")

    # Payload byte 0 must still be tag 4.
    stock = bytearray(stock_snapshot(rng))
    stock[0] = 3
    check(send_frame(cam, bytes(stock)) == bytes(stock), "snapshot byte 0 != 4: untouched")

    # Stale bins (older than 1.5 s) are not sent.
    cam.time += 1_600_000
    stock = stock_snapshot(rng)
    check(send_frame(cam, stock) == stock, "ON: bins older than 1.5 s not sent")

    # Test pattern: a moving ramp, only in test-pattern mode.
    cam.set_mode(PATTERN)
    for phase in (0, 1, 37):
        cam.call("test_pattern", phase)
        stock = stock_snapshot(rng)
        after = send_frame(cam, stock)
        ramp = [((i + phase) & 63) >> 2 for i in range(64)]
        if decode(after) != ramp or changed(stock, after) - ALLOWED or tuple(after[1:4]) != (0x48, 0x47, 1):
            raise AssertionError(f"test pattern phase {phase}: {decode(after)}")
        if patch and patch.unpack_bins(after) != ramp:
            raise AssertionError("z7ii-qemu decoder disagrees on the ramp")
    check(True, "test pattern: ramp 0..15 moving one bin per phase")
    # Live bins are refused in test-pattern mode, the ramp in ON mode.
    address = 0xb1b00000
    cam.uc.mem_write(address, struct.pack("<256I", *([100] * 256)))
    cam.call("tdh_offer_samples", address)            # ON-only: ignored in pattern mode
    stock = stock_snapshot(rng)
    check(decode(send_frame(cam, stock))[:4] == [9, 9, 9, 10], "pattern mode keeps the ramp")
    cam.set_mode(ON)
    stock = stock_snapshot(rng)
    check(send_frame(cam, stock) == stock, "ON mode refuses test-pattern bins")

    # Hook B: the forced send marks only the top-display model dirty.
    models = [(0x0b, 0x10435505, 0x10435541), (4, 0x1077e90f, 0x1077ea01), (5, 0, 0)]
    cam.uc.mem_write(SERVICE + 0xac, struct.pack("<II", MODELS, len(models)))
    for i, (channel, hook, getter) in enumerate(models):
        entry = MODELS + 0x28 * i
        cam.uc.mem_write(entry, struct.pack("<10I", channel, 0, 0, 0, 0, 0, hook, 0, 0, getter))
    dirty = MODELS + 0x28 + 4

    def send_pass(*args):
        cam.calls.clear()
        cam.call("send_pass_hook", *args)
        passes = [c for c in cam.calls if c[0] == "send_pass"]
        if not (len(passes) == 1 and tuple(passes[0][1:]) == args and cam.calls[-1][0] == "send_pass"):
            raise AssertionError(f"Nikon's send pass not called once with the same arguments: {cam.calls}")

    send_pass(1, 2, 3, 4)
    check(cam.word(dirty) == 0, "no request: model not marked")
    cam.uc.mem_write(cam.var("force_pending"), struct.pack("<I", 1))
    send_pass(5, 6, 7, 8)
    check(cam.word(dirty) == 1 and cam.word(MODELS + 4) == 0, "request: only the top-display model marked dirty")
    check(("queue_busy", 1) in cam.calls, "route-1 queue checked before the mark")
    check(cam.word(cam.var("force_pending")) == 0, "request consumed")
    c = cam.counters()
    check(c["force_acknowledged"] == 1 and c["force_marked"] == 1, "forced send counted")
    # The next top-display frame is counted as the forced one.
    cam.call("test_pattern", 3)  # stale-proof: ON refuses it, the frame still counts
    send_frame(cam, stock_snapshot(rng))
    check(cam.counters()["frames_after_force"] == 1, "frame after the forced mark counted")
    # Already dirty (Nikon's own change): not counted as forced.
    cam.uc.mem_write(cam.var("force_pending"), struct.pack("<I", 1))
    send_pass(0, 0, 0, 0)
    check(cam.counters()["force_already_dirty"] == 1, "already-dirty model left as Nikon set it")
    # Route-1 queue still holds a descriptor: no mark (the pack would rewrite
    # the buffer the link task may be copying).
    cam.uc.mem_write(dirty, struct.pack("<I", 0))
    cam.queue_busy = 1
    cam.uc.mem_write(cam.var("force_pending"), struct.pack("<I", 1))
    send_pass(0, 0, 0, 0)
    check(cam.word(dirty) == 0 and cam.counters()["force_skip_queue_busy"] == 1 and
          cam.word(cam.var("force_pending")) == 0, "queue busy: request consumed, model not marked")
    cam.queue_busy = 0
    # Capture started between the request and the batch: no mark.
    for address, value in ((0xb23f6a80, 1), (0xb2098509, 1)):
        cam.uc.mem_write(address, bytes([value]))
        cam.uc.mem_write(cam.var("force_pending"), struct.pack("<I", 1))
        send_pass(0, 0, 0, 0)
        cam.uc.mem_write(address, bytes([2 if address == 0xb23f6a80 else 0]))
    check(cam.word(dirty) == 0 and cam.counters()["force_skip_late_capture"] == 2,
          "capture or power-off at batch time: model not marked")
    # OFF: pending request ignored, model untouched.
    cam.set_mode(OFF)
    cam.uc.mem_write(cam.var("force_pending"), struct.pack("<I", 1))
    send_pass(0, 0, 0, 0)
    check(cam.word(dirty) == 0, "OFF: send pass passes through, nothing marked")
    # Missing model (tables not as expected): nothing written.
    cam.set_mode(ON)
    cam.uc.mem_write(MODELS + 0x28 + 0x18, struct.pack("<I", 0x1077e911))
    send_pass(0, 0, 0, 0)
    check(cam.word(dirty) == 0 and cam.counters()["force_model_missing"] == 1,
          "no top-display model found: nothing written")

    # Request: Nikon's update event, flag 0x40 on 0xB25D8720, only with fresh
    # bins that differ from the last bins sent, skipped during capture.
    cam.calls.clear()
    cam.call("request_send")
    check(not cam.calls and cam.counters()["force_skip_no_bins"] == 1, "no fresh bins: no request")
    address = 0xb1b00000
    cam.uc.mem_write(address, struct.pack("<256I", *[rng.randrange(1, 900) for _ in range(256)]))
    cam.call("tdh_offer_samples", address)
    cam.calls.clear()
    cam.call("request_send")
    check(("event", 0xb25d8720, 0x40) in cam.calls, "request posts flag 0x40 on 0xB25D8720")
    send_frame(cam, stock_snapshot(rng))  # these bins are now sent
    cam.calls.clear()
    cam.call("request_send")
    check(not cam.calls and cam.counters()["force_skip_unchanged"] == 1, "bins already sent: no request")
    cam.uc.mem_write(address, struct.pack("<256I", *[rng.randrange(1, 900) for _ in range(256)]))
    cam.call("tdh_offer_samples", address)
    cam.uc.mem_write(0xb23f6a80, bytes([1]))
    cam.calls.clear()
    cam.call("request_send")
    check(not cam.calls and cam.counters()["force_skip_capture"] == 1, "no request while capturing")
    cam.uc.mem_write(0xb23f6a80, bytes([2]))

    # Export log section (Setup > Export log), through the real exporter's writers.
    log = 0xb1d00000
    cam.uc.mem_write(log, bytes(LOG_BYTES + 8))
    cam.call("collect", log)
    size = cam.word(log + LOG_BYTES)
    text = bytes(cam.uc.mem_read(log, size)).decode("ascii")
    print(text.replace("\r\n", " | "))
    lines = dict(line.split("=", 1) for line in text.split("\r\n") if line)
    for key in ("mode", "state", "hooks", "forced_send_hz", "hook_calls", "top_frames", "frames_modified",
                "skip_off", "skip_no_fresh_bins", "skip_spare_nonzero", "force_requested",
                "force_acknowledged", "force_marked_dirty", "frames_after_force", "hh_published",
                "independent_ok", "independent_fail", "independent_blocked", "last_bins_fnv",
                "last_sent_fnv", "last_bins", "last_source"):
        if key not in lines:
            raise AssertionError(f"export lacks {key}")
    check(lines["forced_send_hz"] == "2" and lines["force_marked_dirty"] == "1" and
          lines["skip_spare_nonzero"] == "3" and len(lines["last_bins"]) == 64,
          "export log section carries the counters, rate and last bins")


LOG_BYTES = 64 * 1024  # Z72_DIAGNOSTIC_LOG_BYTES of the test build (build_modules.py)


def thumb_bl(site, destination):
    delta = destination - site - 4
    sign = (delta >> 24) & 1
    hw1 = 0xf000 | (sign << 10) | ((delta >> 12) & 0x3ff)
    hw2 = 0xd000 | ((1 ^ ((delta >> 23) & 1) ^ sign) << 13) | ((1 ^ ((delta >> 22) & 1) ^ sign) << 11) | \
        ((delta >> 1) & 0x7ff)
    return struct.pack("<HH", hw1, hw2)


def check_firmware(firmware, symbols, image):
    digest = hashlib.sha256(firmware).hexdigest()
    if not digest.startswith(FIRMWARE_SHA256):
        raise AssertionError(f"not the stock Z 7II C 1.70 master (sha256 {digest[:8]}...)")

    def at(address, size):
        return firmware[address - FIRMWARE_BASE:address - FIRMWARE_BASE + size]

    check(at(QUEUE_SITE, 8) == struct.pack("<II", 0xf8b1f000, 0x20004605) and
          at(QUEUE_SITE, 4) == thumb_bl(QUEUE_SITE, EX_QUEUE), "0x10205532 is BL 0x10205698 (stock words)")
    check(at(SEND_SITE, 8) == struct.pack("<II", 0xfc12f74c, 0xb1286c68) and
          at(SEND_SITE, 4) == thumb_bl(SEND_SITE, SEND_PASS), "0x106D0C3A is BL 0x1061D462 (stock words)")
    check(at(QUEUE_ISLAND, 8) == bytes(8) and at(SEND_ISLAND, 8) == bytes(8), "islands are zero in the stock master")
    literal = struct.pack("<I", 0xb25db120)
    check(firmware.count(literal) == 1, "snapshot base 0xB25DB120 has one literal (the packers' pool)")

    cam = Camera(image, symbols, firmware=firmware)
    cam.set_mode(ON)
    rng = random.Random(0x1043)
    address = 0xb1b00000
    cam.uc.mem_write(address, struct.pack("<256I", *[rng.randrange(1, 500) for _ in range(256)]))
    cam.call("tdh_offer_samples", address)
    # Install both hooks as inline_call.c does.
    for site, island, target in ((QUEUE_SITE, QUEUE_ISLAND, "queue_hook"), (SEND_SITE, SEND_ISLAND, "send_pass_hook")):
        cam.uc.mem_write(island, struct.pack("<II", 0xf000f8df, (LOAD_BASE + symbols[target]) | 1))
        cam.uc.mem_write(site, thumb_bl(site, island))
    record = 0xb1c00000
    for trial in range(50):
        fields = bytes(rng.randrange(256) for _ in range(0x43))
        cam.uc.mem_write(record, fields)
        cam.uc.mem_write(SNAPSHOT, bytes(rng.randrange(256) for _ in range(0x70)))  # stale contents
        message = 0xb1c01000
        cam.uc.mem_write(message, struct.pack("<II", 4, record))
        # Nikon's real tag-4 packer fills the snapshot and the out-struct.
        cam.call(0x1043028e, message, OUT)
        out = struct.unpack("<IIBxxxI", cam.uc.mem_read(OUT, 16))
        packed = bytes(cam.uc.mem_read(SNAPSHOT, 0x70))
        if out != (SNAPSHOT, 0x70, 1, 4) or packed[0] != 4:
            raise AssertionError(f"packer out-struct {out}")
        if any(packed[o] for o in SPARE_BYTES):
            raise AssertionError("packer left a spare byte non-zero")
        # Run the real call site: r6 = channel, sp = out-struct, BL through the island.
        cam.uc.mem_write(STACK - 0x40, bytes(cam.uc.mem_read(OUT, 16)))
        cam.uc.reg_write(UC_ARM_REG_SP, STACK - 0x40)
        cam.uc.reg_write(UC_ARM_REG_R6, 4)
        cam.calls.clear()
        cam.call(0x1020552e, start=True, until=0x10205536)
        queue = [c for c in cam.calls if c[0] == "queue"]
        sent = queue[0][4] if queue else b""
        if len(queue) != 1 or changed(packed, sent) - ALLOWED or tuple(sent[1:4]) != (0x48, 0x47, 1):
            raise AssertionError(f"trial {trial}: patched call site result {queue}")
    check(True, "real packer -> patched BL 0x10205532 -> hook: filter matches, only the layout bytes change")

    cam.uc.mem_write(SERVICE + 0xac, struct.pack("<II", MODELS, 2))
    cam.uc.mem_write(MODELS, struct.pack("<10I", 4, 0, 0, 0, 0, 0, 0x1077e90f, 0, 0, 0x1077ea01))
    cam.uc.mem_write(cam.var("force_pending"), struct.pack("<I", 1))
    cam.uc.reg_write(UC_ARM_REG_SP, STACK - 0x40)
    cam.calls.clear()
    cam.call(SEND_SITE, 1, start=True, until=SEND_SITE + 4)
    check([c[0] for c in cam.calls] == ["queue_busy", "send_pass"] and cam.word(MODELS + 4) == 1,
          "patched BL 0x106D0C3A -> hook marks the model, then Nikon's send pass")
    # Nikon's own model table (initialized data) holds the hooks the module looks for.
    table = 0x12441f10
    check(struct.unpack("<10I", at(table, 40))[6] == 0x1077e90f and
          struct.unpack("<10I", at(table, 40))[9] == 0x1077ea01 and at(table, 1) == b"\x04",
          "stock model table: top-display model (channel 4) has update hook 0x1077E90F, getter 0x1077EA01")


def check_normal_build():
    saved = dict(build_modules.FEATURES)
    check("z72_top_display_histogram" not in build_modules.FEATURES, "normal feature set excludes the test")
    image, _ = build_modules.build()
    check(dict(build_modules.FEATURES) == saved, "normal build leaves FEATURES as it was")
    digest = hashlib.sha256(image).hexdigest()
    check(digest == NORMAL_SHA256, f"normal build byte-identical to v0.39.4 ({digest[:12]})")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--firmware", type=Path, default=os.environ.get("Z72_FIRMWARE"),
                        help="stock Z 7II C 1.70 master (eg1840_mas_01700); also Z72_FIRMWARE")
    parser.add_argument("--skip-normal", action="store_true", help="skip the normal-build hash check")
    args = parser.parse_args()
    image, symbols = build_test()
    check(b"v0.39.4-tdh1" in image, "test build carries version v0.39.4-tdh1")
    check_hooks(Camera(image, symbols), qemu_decoder())
    if args.firmware:
        check_firmware(Path(args.firmware).read_bytes(), symbols, image)
    else:
        print("skip firmware checks: no --firmware or Z72_FIRMWARE")
    if not args.skip_normal:
        check_normal_build()
    print("all top display histogram checks passed")


if __name__ == "__main__":
    main()
