#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Recipes for menu value pictures composed on the camera from Nikon's own.

The right-hand value column shows Nikon's value pictures: 72x36 grayscale
masks in the firmware image table (descriptor table 0x110595dc on C 1.70,
20 bytes per image, PNG data). Values that Nikon has no picture for, such
as "0.3s" or "25%", are composed on the camera at start-up: the module cuts
whole letters out of Nikon's pictures (for "0.3s", the "0.3" of Nikon's
"0.3m" picture and the "s" of its "3s" picture) and places them in a new
72x36 picture. No Nikon pixels are stored in this repository; a recipe only
names source pictures, which letters to take (ink runs counted from the
left, separated by empty columns) and where to put them.

Placement follows Nikon's own pictures: letter-to-letter steps come from a
Nikon picture with the same pair where one exists, otherwise from a picture
with the same kind of neighbours, and the result is centred like a Nikon
picture of the same shape (noted per recipe).

  make_value_pictures.py --firmware master.bin --check
      resolve every recipe against the stock C 1.70 firmware image and check
      the generated header is current
  make_value_pictures.py --firmware master.bin --write
      regenerate extensions/sdk/menu/value_picture_recipes.h
  make_value_pictures.py --firmware master.bin --preview DIR
      write the composed pictures as PNG files for review (these contain
      Nikon's lettering: keep them out of the repository)
  make_value_pictures.py --audit
      without firmware: check the header's pieces fit the 72 px picture and
      do not overlap
"""
import argparse
import re
import struct
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / 'extensions/sdk/menu/value_picture_recipes.h'
FIRMWARE_BASE = 0x10020000
TABLE = 0x110595dc
WIDTH, HEIGHT = 72, 36


def piece(source, first, last=None, x=0):
    """Ink runs first..last (counted from 0) of Nikon picture `source`, left edge at x."""
    return (source, first, first if last is None else last, x)


# Name, text, pieces. Source pictures (Nikon IDs) and why each position:
RECIPES = [
    # First, so it always gets a place in the image table: the N-Log page has no
    # text for 32 GiB. Digit pair cut from Nikon's 320, first digit as in 30.
    ('32', '32', [piece(0x11c, 0, 1, x=19)]),
    # Start modes. Letters from SKIP, LOW, ALL, ON, D/M/Y and AF-C; spaced like
    # Nikon's three-letter values (OFF, ALL: 3-4 px between letters, centred).
    ('SW1', 'SW1', [piece(0x12ec, 0, x=9), piece(0xcf, 2, x=28), piece(0xe9, 0, x=54)]),
    # AF-ON is 85 px in Nikon's letters; AFON fills the column edge to edge
    # like AUTO and NORM (1-2 px between letters).
    ('AFON', 'AFON', [piece(0x44, 0, x=0), piece(0x44, 1, x=21), piece(0x2e6, 0, x=38), piece(0x2e6, 1, x=56)]),
    ('ANY', 'ANY', [piece(0xca, 0, x=8), piece(0x2e6, 1, x=31), piece(0x38f, 4, x=50)]),
    # Seconds. "0.", 3 and 7 from Nikon's 0.3m/0.7m, s from 3s, each at the
    # position of the same letter in Nikon's 0.5s.
    ('0.3s', '0.3s', [piece(0xa92, 0, 1, x=10), piece(0xa92, 2, x=35), piece(0x120, 1, x=52)]),
    ('0.7s', '0.7s', [piece(0xa96, 0, 1, x=10), piece(0xa96, 2, x=35), piece(0x120, 1, x=52)]),
    # 0 from Nikon's 0, s from 3s, at the positions of Nikon's 2s/3s.
    ('0s', '0s', [piece(0xe8, 0, x=22), piece(0x120, 1, x=40)]),
    # Two-digit counts, as 32 above: digit pairs cut from Nikon's 1100, 125
    # and 140 (Nikon's own step between those two digits), first digit where
    # Nikon's two-digit 15 / 10 put it.
    ('11', '11', [piece(0xf1, 0, 1, x=21)]),
    ('12', '12', [piece(0xf3, 0, 1, x=21)]),
    ('14', '14', [piece(0xf8, 0, 1, x=21)]),
    # Percentages: Nikon draws 50%, 95% and 100% with narrow digits, 16 px
    # apart, % 17 px after the last digit, first digit at 10 (1 sits 2 px
    # right in its cell, as in 100%). Narrow digits from 50%, 95%, 100% and
    # the colour temperatures 2500K, 2700K, 2860K, 3030K, 4000K, 6250K.
    ('10%', '10%', [piece(0x32a, 0, x=12), piece(0x130c, 1, 2, x=26)]),
    ('20%', '20%', [piece(0x3aa, 0, x=10), piece(0x130c, 1, 2, x=26)]),
    ('25%', '25%', [piece(0x3aa, 0, x=10), piece(0x130c, 0, x=26), piece(0x130c, 2, x=43)]),
    ('30%', '30%', [piece(0x3b8, 0, x=10), piece(0x130c, 1, 2, x=26)]),
    ('40%', '40%', [piece(0x3c8, 0, x=10), piece(0x130c, 1, 2, x=26)]),
    ('60%', '60%', [piece(0x3da, 0, x=10), piece(0x130c, 1, 2, x=26)]),
    ('70%', '70%', [piece(0x3b0, 1, x=10), piece(0x130c, 1, 2, x=26)]),
    ('75%', '75%', [piece(0x3b0, 1, x=10), piece(0x130c, 0, x=26), piece(0x130c, 2, x=43)]),
    ('80%', '80%', [piece(0x3b4, 1, x=10), piece(0x130c, 1, 2, x=26)]),
    ('90%', '90%', [piece(0x32b, 0, x=10), piece(0x130c, 1, 2, x=26)]),
    # Grid values. d from Nikon's d-1 (custom setting d12-d14, as renumbered
    # by the menu placement), digit pairs from 125, 13 and 140, 3 px after
    # the d; X from XQD between Nikon's single digits,
    # 3 px each side; GOLD from HIGH, OFF, LOW and XQD, spread like FULL.
    ('d12', 'd12', [piece(0x398, 0, x=11), piece(0xf3, 0, 1, x=30)]),
    ('d13', 'd13', [piece(0x398, 0, x=11), piece(0xf6, 0, 1, x=30)]),
    ('d14', 'd14', [piece(0x398, 0, x=10), piece(0xf8, 0, 1, x=29)]),
    ('2X2', '2X2', [piece(0x105, 0, x=11), piece(0xe, 1, x=29), piece(0x105, 0, x=46)]),
    ('3X3', '3X3', [piece(0x117, 0, x=10), piece(0xe, 1, x=29), piece(0x117, 0, x=46)]),
    ('4X4', '4X4', [piece(0x121, 0, x=8), piece(0xe, 1, x=29), piece(0x121, 0, x=46)]),
    ('6X6', '6X6', [piece(0x131, 0, x=10), piece(0xe, 1, x=29), piece(0x131, 0, x=46)]),
    ('GOLD', 'GOLD', [piece(0xce, 2, x=1), piece(0xd1, 0, x=20), piece(0xcf, 0, x=39), piece(0xe, 3, x=58)]),
    # Auto capture. FIRE in Nikon's FINE layout (R from RAW where FINE has
    # N); UP from FULL and SKIP at the positions of Nikon's ON; DOWN edge to
    # edge like NORM from XQD, OFF, LOW and ON.
    ('FIRE', 'FIRE', [piece(0x259, 0, 1, x=0), piece(0x25a, 0, x=35), piece(0x259, 3, x=56)]),
    ('UP', 'UP', [piece(0xcd, 1, x=16), piece(0x12ec, 3, x=40)]),
    ('DOWN', 'DOWN', [piece(0xe, 3, x=0), piece(0xd1, 0, x=15), piece(0xcf, 2, x=32), piece(0x2e6, 1, x=56)]),
]


def c_name(name):
    return 'Z72_PICTURE_' + name.replace('.', '_').replace('%', '_PERCENT').upper()


def png_gray(data):
    """Decode an 8-bit grayscale PNG to rows of bytes (as the module does)."""
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError('not a PNG')
    pos, idat, size = 8, b'', None
    while pos < len(data):
        length, kind = struct.unpack_from('>I4s', data, pos)
        body = data[pos + 8:pos + 8 + length]
        if kind == b'IHDR':
            size = struct.unpack('>IIBBBBB', body)
        elif kind == b'IDAT':
            idat += body
        pos += 12 + length
    width, height, depth, color, _, _, interlace = size
    if depth != 8 or color != 0 or interlace:
        raise ValueError('not 8-bit grayscale')
    raw, rows, prior = zlib.decompress(idat), [], bytes(width)
    for y in range(height):
        kind, line = raw[y * (width + 1)], bytearray(raw[y * (width + 1) + 1:(y + 1) * (width + 1)])
        for x in range(width):
            a = line[x - 1] if x else 0
            b, c = prior[x], prior[x - 1] if x else 0
            if kind == 1: line[x] = (line[x] + a) & 255
            elif kind == 2: line[x] = (line[x] + b) & 255
            elif kind == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif kind == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(bytes(line))
        prior = line
    return width, height, rows


def fnv(rows):
    h = 0x811c9dc5
    for row in rows:
        for v in row:
            h = ((h ^ v) * 0x01000193) & 0xffffffff
    return h


def runs(rows):
    """Ink runs: column ranges separated by empty columns."""
    used = [any(row[x] for row in rows) for x in range(len(rows[0]))]
    found, x = [], 0
    while x < len(used):
        if used[x]:
            start = x
            while x < len(used) and used[x]:
                x += 1
            found.append((start, x - 1))
        else:
            x += 1
    return found


class Firmware:
    def __init__(self, path):
        self.data = Path(path).read_bytes()
        self.cache = {}

    def descriptor(self, image):
        return struct.unpack_from('<5I', self.data, TABLE + 20 * image - FIRMWARE_BASE)

    def picture(self, image):
        if image not in self.cache:
            flags, length, _, _, address = self.descriptor(image)
            png = self.data[address - FIRMWARE_BASE:address - FIRMWARE_BASE + length]
            width, height, rows = png_gray(png)
            if (width, height, flags) != (WIDTH, HEIGHT, 0x100):
                raise ValueError(f'picture {image:#x} is not a 72x36 grayscale value picture')
            self.cache[image] = rows
        return self.cache[image]


def resolve(firmware):
    """Turn recipes into (sources, pictures): pieces as (source index, x0, width, dx)."""
    sources, pictures = [], []
    for name, text, pieces in RECIPES:
        out = []
        for image, first, last, dx in pieces:
            found = runs(firmware.picture(image))
            if last >= len(found):
                raise ValueError(f'{name}: picture {image:#x} has {len(found)} ink runs')
            x0, x1 = found[first][0], found[last][1]
            if image not in sources:
                sources.append(image)
            out.append((sources.index(image), x0, x1 - x0 + 1, dx))
        pictures.append((name, text, out))
    sums = [(image, len(firmware_png(firmware, image)), fnv(firmware.picture(image))) for image in sources]
    return sums, pictures


def firmware_png(firmware, image):
    _, length, _, _, address = firmware.descriptor(image)
    return firmware.data[address - FIRMWARE_BASE:address - FIRMWARE_BASE + length]


def compose(firmware, sources, pieces):
    canvas = [bytearray(WIDTH) for _ in range(HEIGHT)]
    for index, x0, width, dx in pieces:
        rows = firmware.picture(sources[index][0])
        for y in range(HEIGHT):
            for i in range(width):
                canvas[y][dx + i] = max(canvas[y][dx + i], rows[y][x0 + i])
    return [bytes(row) for row in canvas]


def check_pieces(name, pieces):
    problems, spans = [], []
    for _, x0, width, dx in pieces:
        if x0 < 0 or dx < 0 or dx + width > WIDTH or x0 + width > WIDTH:
            problems.append(f'{name}: piece at {dx} (width {width}) leaves the {WIDTH} px picture')
        spans.append((dx, dx + width - 1))
    spans.sort()
    for (a0, a1), (b0, b1) in zip(spans, spans[1:]):
        if b0 <= a1 + 1:
            problems.append(f'{name}: pieces at {a0}-{a1} and {b0}-{b1} touch')
    return problems


def header_text(sums, pictures):
    lines = [
        '/* SPDX-License-Identifier: MIT */',
        '/* Generated by tools/make_value_pictures.py; edit the recipes there. */',
        '#ifndef Z72_VALUE_PICTURE_RECIPES_H',
        '#define Z72_VALUE_PICTURE_RECIPES_H',
        '',
        '/* Positions only: the letters are cut from Nikon\'s own value pictures on',
        ' * the camera. Each source is checked by PNG length and pixel hash first. */',
        'enum z72_value_picture {',
    ]
    lines += [f'    {c_name(name)},{" " * (24 - len(c_name(name)))}/* {text} */' for name, text, _ in pictures]
    lines += ['    Z72_PICTURE_COUNT', '};', '', '#ifdef Z72_VALUE_PICTURE_DATA',
              'static const struct z72_picture_source z72_picture_sources[]={']
    lines += [f'    {{0x{image:04x}u,{length}u,0x{h:08x}u}},' for image, length, h in sums]
    lines += ['};', '', 'static const struct z72_picture_piece z72_picture_pieces[]={']
    first, total = [], 0
    for name, text, pieces in pictures:
        first.append(total)
        total += len(pieces)
        body = ','.join(f'{{{s},{x0},{w},{dx}}}' for s, x0, w, dx in pieces)
        lines.append(f'    {body}, /* {text} */')
    first.append(total)
    lines += ['};', '',
              'static const unsigned char z72_picture_first[Z72_PICTURE_COUNT+1]={',
              '    ' + ','.join(str(v) for v in first), '};', '#endif', '#endif', '']
    return '\n'.join(lines)


def parse_header(text):
    """Pieces per picture from the generated header (for --audit without firmware)."""
    names = re.findall(r'^\s+(Z72_PICTURE_\w+),\s+/\* (.*?) \*/', text, re.M)
    rows = re.findall(r'^\s+((?:\{\d+,\d+,\d+,\d+\},?)+) /\* (.*?) \*/', text, re.M)
    pictures = []
    for (_, text_name), (body, _) in zip(names, rows):
        pieces = [tuple(int(v) for v in p) for p in re.findall(r'\{(\d+),(\d+),(\d+),(\d+)\}', body)]
        pictures.append((text_name, pieces))
    return pictures


def audit():
    pictures = parse_header(HEADER.read_text(encoding='ascii'))
    problems = []
    for name, pieces in pictures:
        problems += check_pieces(name, pieces)
        left = min(dx for _, _, _, dx in pieces)
        right = max(dx + w - 1 for _, _, w, dx in pieces)
        print(f'{"ok" if not check_pieces(name, pieces) else "BAD":4} {name:6} ink {left:2}-{right:2} of 0-{WIDTH - 1}')
    for p in problems:
        print(p)
    print(f'{len(pictures)} composed pictures, {len(problems)} problems')
    return 1 if problems else 0


def write_png(path, rows):
    raw = b''.join(b'\0' + row for row in rows)
    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body))
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', len(rows[0]), len(rows), 8, 0, 0, 0, 0))
                     + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--firmware', help='stock Z 7II C 1.70 firmware image (master.bin, loaded at 0x10020000)')
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--check', action='store_true')
    mode.add_argument('--write', action='store_true')
    mode.add_argument('--preview', type=Path)
    mode.add_argument('--audit', action='store_true')
    args = parser.parse_args()
    if args.audit:
        return audit()
    if not args.firmware:
        parser.error('--firmware is required')
    firmware = Firmware(args.firmware)
    sums, pictures = resolve(firmware)
    problems = [p for name, _, pieces in pictures for p in check_pieces(name, pieces)]
    for p in problems:
        print(p)
    if problems:
        return 1
    text = header_text(sums, pictures)
    if args.write:
        HEADER.write_text(text, encoding='ascii', newline='\n')
        print(f'wrote {HEADER.relative_to(ROOT)}: {len(pictures)} pictures from {len(sums)} Nikon pictures')
    elif args.check:
        current = HEADER.read_text(encoding='ascii') if HEADER.exists() else ''
        if current != text:
            print(f'{HEADER.relative_to(ROOT)} is out of date; run with --write')
            return 1
        print(f'{HEADER.relative_to(ROOT)} is current: {len(pictures)} pictures from {len(sums)} Nikon pictures')
    else:
        args.preview.mkdir(parents=True, exist_ok=True)
        for name, text, pieces in pictures:
            safe = name.replace('%', 'pc').replace('.', '_')
            write_png(args.preview / f'{safe}.png', compose(firmware, sums, pieces))
        print(f'wrote {len(pictures)} previews to {args.preview}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
