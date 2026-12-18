"""Search the C 1.70 firmware for constants matching measured frame intervals.

Takes intervals measured by the frame timing logger (microseconds) and looks
for them, in every unit the firmware is likely to use, in all five members of
the stock update: as aligned 16- and 32-bit data words (which also covers
literal pools), as Thumb-2 MOVW immediates, and as Thumb-2 modified
immediates (MOV.W, CMP.W, ADD.W, SUB.W with an encoded constant).

    python extensions/tools/find_interval_constants.py Z7_2_0170.bin 100000 125000

The package must be the original C 1.70 update; nothing is written. Hits are
leads to read, not answers: small numbers match everywhere, so the report
ranks places where several of the given intervals appear close together.
"""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import build  # noqa: E402  (JKWTCN's decoder: build.container_members, build.transform_payload)

BASES = {"eg1840_mas": 0x10020000}  # load address where known; others report file offsets


def units(us):
    """Plausible encodings of one interval, as (label, value)."""
    ms = us / 1000
    fps = 1_000_000 / us
    out = {
        "us": round(us),
        "ms": round(ms),
        "ms_floor": int(ms),
        "100us": round(us / 100),
        "10us": round(us / 10),
        "48MHz_ticks": round(us * 48),
        "24MHz_ticks": round(us * 24),
        "27MHz_ticks": round(us * 27),
        "90kHz_ticks": round(us * 90 / 1000),
        "fps_x10": round(fps * 10),
        "fps_x100": round(fps * 100),
        "fps_x1000": round(fps * 1000),
        "fps_q8": round(fps * 256),
        "fps_q16": round(fps * 65536),
    }
    return [(label, value) for label, value in out.items() if value >= 1]


def thumb_index(body):
    """Decode every halfword-aligned MOVW and Thumb-2 modified-immediate
    data-processing instruction once. Returns {kind: (offsets, values)}."""
    count = len(body) // 2 - 1
    half = np.frombuffer(body[:2 * (count + 1)], dtype="<u2").astype(np.uint32)
    hw1, hw2 = half[:-1], half[1:]
    offsets = np.arange(count, dtype=np.int64) * 2
    i = (hw1 >> 10) & 1
    imm3 = (hw2 >> 12) & 7
    imm8 = hw2 & 0xFF
    movw = ((hw1 & 0xFBF0) == 0xF240) & ((hw2 & 0x8000) == 0)
    movw_value = ((hw1 & 0xF) << 12) | (i << 11) | (imm3 << 8) | imm8
    # Data processing (modified immediate): 11110 i 0 op S Rn | 0 imm3 Rd imm8.
    op = (hw1 >> 5) & 0xF
    modified = ((hw1 & 0xFA00) == 0xF000) & ((hw2 & 0x8000) == 0) & np.isin(op, (0, 2, 3, 4, 8, 10, 11, 13, 14))
    code = (i << 11) | (imm3 << 8) | imm8
    kind = code >> 8
    value = np.where(kind == 0, imm8,
            np.where(kind == 1, (imm8 << 16) | imm8,
            np.where(kind == 2, (imm8 << 24) | (imm8 << 8),
            np.where(kind == 3, imm8 * 0x01010101, 0)))).astype(np.uint64)
    rot = (code >> 7).astype(np.uint64)
    unrot = (0x80 | (code & 0x7F)).astype(np.uint64)
    rotated = ((unrot >> rot) | (unrot << (np.uint64(32) - rot))) & np.uint64(0xFFFFFFFF)
    value = np.where(code < 0x400, value, rotated)
    return {
        "movw": (offsets[movw], movw_value[movw].astype(np.uint64)),
        "mod_imm": (offsets[modified], value[modified]),
    }


def data_index(body):
    index = {}
    for kind, dtype, step in (("u16", "<u2", 2), ("u32", "<u4", 4)):
        words = np.frombuffer(body[:len(body) // step * step], dtype=dtype).astype(np.uint64)
        index[kind] = (np.arange(len(words), dtype=np.int64) * step, words)
    return index


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("package", type=Path, help="original Z7_2_0170.bin")
    parser.add_argument("intervals", type=float, nargs="+", help="measured intervals in microseconds")
    parser.add_argument("--window", type=lambda s: int(s, 0), default=0x100,
                        help="bytes within which hits for different intervals count as a cluster")
    parser.add_argument("--max-hits", type=int, default=40, help="skip encodings matching more often than this")
    args = parser.parse_args()

    package = args.package.read_bytes()
    if build.sha(package) != build.STOCK_PACKAGE_SHA:
        parser.error("not the original C 1.70 update package")
    members = build.container_members(b" " * 32 + build.transform_payload(package[64:]))

    for raw_name, body in members:
        name = raw_name.rstrip(b"\0").decode(errors="replace")
        base = next((b for prefix, b in BASES.items() if name.startswith(prefix)), 0)
        index = {**data_index(body), **thumb_index(body)}
        hits = []  # (offset, interval_index, unit, kind, value)
        for interval_index, us in enumerate(args.intervals):
            for unit, value in units(us):
                for kind, (offsets, values) in index.items():
                    found = offsets[values == value]
                    if 0 < len(found) <= args.max_hits:
                        hits += [(int(o), interval_index, unit, kind, value) for o in found]
        hits.sort()
        clusters = []
        for start, (offset, *_rest) in enumerate(hits):
            group = [h for h in hits[start:] if h[0] - offset <= args.window]
            distinct = {h[1] for h in group}
            if len(distinct) >= min(2, len(args.intervals)):
                clusters.append((len(distinct), offset, group))
        clusters.sort(key=lambda c: (-c[0], c[1]))
        print(f"== {name} ({len(body)} bytes, base {base:#x}): {len(hits)} hits")
        shown = set()
        for distinct, offset, group in clusters:
            if offset in shown:
                continue
            shown.update(h[0] for h in group)
            print(f"  cluster at {base + offset:#010x}: {distinct} of {len(args.intervals)} intervals")
            for h_offset, index, unit, kind, value in group:
                print(f"    {base + h_offset:#010x} {kind:7} {unit:12} {value} (interval {args.intervals[index]:g} us)")
            if len(shown) > 400:
                print("  ...")
                break


if __name__ == "__main__":
    main()
