"""Decode the continuous-shooting period request in a C 1.70 master.

The Z 7II and Z 6II masters pick each continuous release's frame period in
code, not in a data table: a selector returns a rate index (0-13) from
release mode, continuous mode, bit depth, silent photography and AF area, and
an interval function maps the index to milliseconds through a `tbb` switch of
`movs`/`movw r4,#imm` cases. find_interval_constants.py cannot see these
immediates, so this tool reads them directly.

    python extensions/tools/decode_burst_periods.py Z7_2_0170.bin
    python extensions/tools/decode_burst_periods.py Z6_2_0170.bin

It accepts either original C 1.70 update package, decodes the master with
tools/build.py, checks the master's SHA-256 and the expected instructions at
each address, and prints the index -> ms table and the period requested for
each C H extended setting. Nothing is written. Addresses are those found by
the December 2026 desk research (docs/burst-rate-research.md); a mismatch
means the firmware is not the one that research read, and the tool stops.
No camera behaviour is shown: these are requested periods, not measured ones.
"""
import argparse
import hashlib
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import build  # noqa: E402  (build.container_members, build.transform_payload)

BASE = 0x10020000
PROFILES = {
    "Z 7II": {
        "package": build.STOCK_PACKAGE_SHA,
        "member": b"eg1840_mas_",
        "master": build.STOCK_SHA,
        "interval": 0x1035A7D2,
        "selector": 0x1035A712,
        "margin": 0x103ECCFE,
        # C H extended settings -> selector site (a `movs r4,#index`)
        "sites": [
            ("12-bit, Single-point AF", 0x1035A78A),
            ("12-bit, other AF areas", 0x1035A798),
            ("14-bit, Single-point AF", 0x1035A798),
            ("14-bit, other AF areas", 0x1035A7AA),
            ("silent, 12-bit", 0x1035A7AA),
            ("silent, 14-bit", 0x1035A792),
        ],
    },
    "Z 6II": {
        "package": "5a9640b4c07abe1ecbf5a52655cbec6b893bba045bb2a1a1d21055b9f8f9d06d",
        "member": b"eg1850_mas_",
        "master": "bb83613121f843d65101da936d942acdc513d86dbd3abc26259d0d870d03f5d4",
        "interval": 0x10356A9C,
        "selector": 0x103569DE,
        "margin": 0x103EDE5A,
        "sites": [
            ("12-bit, Single-point AF", 0x10356A50),
            ("12-bit, other AF areas", 0x10356A58),
            ("14-bit, Single-point AF", 0x10356A70),
            ("14-bit, other AF areas", 0x10356A74),
            ("silent, 12-bit", 0x10356A58),
            ("silent, 14-bit", 0x10356A6A),
        ],
    },
}
PROLOGUES = (bytes.fromhex("2de9f041"), bytes.fromhex("70b5"))  # push.w {r4-r8,lr}; push {r4-r6,lr}
TBB_PC_R5 = bytes.fromhex("dfe805f0")


def half(body, address):
    offset = address - BASE
    return int.from_bytes(body[offset:offset + 2], "little")


def r4_immediate(body, address):
    """Value of `movs r4,#imm8` or `movw r4,#imm16` at address, else None."""
    hw1 = half(body, address)
    if hw1 & 0xFF00 == 0x2400:
        return hw1 & 0xFF, 2
    hw2 = half(body, address + 2)
    if hw1 & 0xFBF0 == 0xF240 and (hw2 >> 8) & 0xF == 4 and not hw2 & 0x8000:
        imm = (hw1 & 0xF) << 12 | ((hw1 >> 10) & 1) << 11 | ((hw2 >> 12) & 7) << 8 | (hw2 & 0xFF)
        return imm, 4
    return None


def interval_table(body, address):
    """Index -> list of ms values (more than one when the case is conditional)."""
    offset = address - BASE
    if not any(body[offset:offset + len(p)] == p for p in PROLOGUES):
        raise SystemExit(f"{address:#x}: not the expected push prologue")
    tbb = body.find(TBB_PC_R5, offset, offset + 0x40)
    if tbb < 0:
        raise SystemExit(f"{address:#x}: no tbb [pc,r5] in the first 0x40 bytes")
    cmp = half(body, BASE + tbb - 4)  # cmp r5,#count; bhs default
    if cmp & 0xFF00 != 0x2D00:
        raise SystemExit(f"{BASE + tbb - 4:#x}: expected cmp r5,#count before tbb")
    count = cmp & 0xFF
    table = BASE + tbb + 4
    targets = [table + 2 * body[table - BASE + i] for i in range(count)]
    ordered = sorted(set(targets))
    out = []
    for target in targets:
        later = [t for t in ordered if t > target]
        end = later[0] if later else target + 4
        values, cursor = [], target
        while cursor < end:
            found = r4_immediate(body, cursor)
            if found:
                values.append(found[0])
                cursor += found[1]
            else:
                cursor += 2
        out.append((target, values))
    return BASE + tbb, out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("package", type=Path, help="original Z7_2_0170.bin or Z6_2_0170.bin")
    args = parser.parse_args()

    package = args.package.read_bytes()
    digest = build.sha(package)
    model = next((name for name, p in PROFILES.items() if p["package"] == digest), None)
    if model is None:
        parser.error("not an original Z 7II or Z 6II C 1.70 update package")
    profile = PROFILES[model]
    members = build.container_members(b" " * 32 + build.transform_payload(package[64:]))
    masters = [body for name, body in members if name.startswith(profile["member"])]
    if len(masters) != 1 or hashlib.sha256(masters[0]).hexdigest() != profile["master"]:
        raise SystemExit("master member missing or not the expected C 1.70 master")
    body = masters[0]

    tbb, table = interval_table(body, profile["interval"])
    print(f"{model} C 1.70 master: interval function {profile['interval']:#x} (Thumb "
          f"{profile['interval'] | 1:#x}), tbb at {tbb:#x}")
    print("index  case        ms (fps)")
    for index, (target, values) in enumerate(table):
        shown = " or ".join(f"{v} ({1000 / v:.2f})" for v in values) if values else "?"
        print(f"{index:5}  {target:#010x}  {shown}")

    print(f"\nC H extended, selector {profile['selector']:#x}:")
    for label, site in profile["sites"]:
        found = r4_immediate(body, site)
        if not found or found[1] != 2 or found[0] >= len(table):
            raise SystemExit(f"{site:#x}: expected movs r4,#index")
        values = table[found[0]][1]
        period = values[-1] if len(values) == 1 else "/".join(map(str, values))
        print(f"  {label:26} {site:#010x} movs r4,#{found[0]:<3} -> {period} ms")

    margin = half(body, profile["margin"])
    print(f"\nwait margin at {profile['margin']:#x}: "
          + ("adds r1,r1,#2 (2 ms)" if margin == 0x1C89 else f"unexpected halfword {margin:#06x}"))


if __name__ == "__main__":
    main()
