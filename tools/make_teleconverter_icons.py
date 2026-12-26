#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw the digital teleconverter pictures from plain strokes.

Needs Pillow. No font or firmware picture is used. TC is the name Nikon gives
its teleconverters, as in TC-1.4x.

  make_teleconverter_icons.py            write the header
  make_teleconverter_icons.py --check    compare its pixels with the drawings
  make_teleconverter_icons.py --preview FILE   save all pictures, enlarged
"""
import argparse
import io
import math
from pathlib import Path
import re
import struct
import sys
import zlib

from PIL import Image, ImageDraw, ImageFilter

HEADER = Path(__file__).resolve().parents[1] / 'extensions/plugins/digital_teleconverter/icons.h'
FINE = 16  # Drawn this much larger, then averaged.
WHITE, EDGE = 250, 200  # Ink, and the thin dark edge that keeps it readable on a bright picture.


class Drawing:
    def __init__(self, width, height):
        self.size = width, height
        self.image = Image.new('L', (width * FINE, height * FINE), 0)
        self.draw = ImageDraw.Draw(self.image)

    def line(self, points, stroke, ink=255):
        points = [(x * FINE, y * FINE) for x, y in points]
        self.draw.line(points, fill=ink, width=round(stroke * FINE), joint='curve')
        for x, y in (points[0], points[-1]):
            self.dot(x / FINE, y / FINE, stroke / 2, ink)

    def dot(self, x, y, radius, ink=255):
        self.draw.ellipse([(x - radius) * FINE, (y - radius) * FINE,
                           (x + radius) * FINE - 1, (y + radius) * FINE - 1], fill=ink)

    def box(self, left, top, right, bottom, radius, ink=255):
        self.draw.rounded_rectangle([left * FINE, top * FINE, right * FINE - 1, bottom * FINE - 1],
                                    radius * FINE, fill=ink)

    def pixels(self):
        return self.image.resize(self.size, Image.BOX)


def arc(x, y, rx, ry, start, end, steps=40):
    angles = (math.radians(start + (end - start) * i / steps) for i in range(steps + 1))
    return [(x + rx * math.cos(a), y + ry * math.sin(a)) for a in angles]


def letter(drawing, character, x, y, width, height, stroke, ink):
    """The stroke stays inside the box from x, y with this width and height."""
    left, right, top, bottom = x + stroke / 2, x + width - stroke / 2, y + stroke / 2, y + height - stroke / 2
    middle, rx = (left + right) / 2, (right - left) / 2
    lines = {
        '1': lambda: [[(left, top + height * .17), (right, top), (right, bottom)]],
        '4': lambda: [[(right - width * .22, bottom), (right - width * .22, top),
                       (left, bottom - height * .27), (right, bottom - height * .27)]],
        '2': lambda: [arc(middle, top + min(rx, height * .27), rx, min(rx, height * .27), 180, 372) +
                      [(left, bottom), (right, bottom)]],
        '0': lambda: [arc(middle, top + ry, rx, ry, 180, 360) + arc(middle, bottom - ry, rx, ry, 0, 180) +
                      [(left, top + ry)]],
        'T': lambda: [[(left, top), (right, top)], [(middle, top), (middle, bottom)]],
        'C': lambda: [arc(middle, top + ry, rx, ry, -25, -180) + arc(middle, bottom - ry, rx, ry, 180, 25)],
    }
    ry = min(rx, height * .3)
    if character == '.':
        drawing.dot(x + width / 2, bottom - stroke * .12, stroke * .62, ink)
        return
    for points in lines[character]():
        drawing.line(points, stroke, ink)


def text(drawing, characters, middle, y, height, stroke, widths, gap, ink=255):
    x = middle - (sum(widths[c] for c in characters) + gap * (len(characters) - 1)) / 2
    for character in characters:
        if character != ' ':
            letter(drawing, character, x, y, widths[character], height, stroke, ink)
        x += widths[character] + gap


def cycle(drawing, x, y, radius, stroke, ink):
    """Two arrows that follow each other in a circle."""
    for start in (0, 180):
        drawing.line(arc(x, y, radius, radius, start + 28, start + 150), stroke, ink)
        angle = math.radians(start + 165)
        out, along = (math.cos(angle), math.sin(angle)), (-math.sin(angle), math.cos(angle))
        tip_x, tip_y = x + radius * out[0], y + radius * out[1]
        points = [(tip_x + 4.7 * along[0], tip_y + 4.7 * along[1])]
        points += [(tip_x + s * 4.4 * out[0] - 2 * along[0], tip_y + s * 4.4 * out[1] - 2 * along[1]) for s in (1, -1)]
        drawing.draw.polygon([(px * FINE, py * FINE) for px, py in points], fill=ink)


MENU = dict(zip('142 0.TC', (6.5, 12.5, 11.5, 0, 11.5, 3.6, 11.5, 11.5)))
SMALL = dict(T=10.5, C=10.5)
LARGE = dict(zip('1420.', (5.5, 12, 11, 11, 3.4)))
# Narrow and tall, like the focal length in the same bar of the viewfinder.
NARROW = dict(zip('TC 1420.', (11, 10.5, 2, 6, 12, 10.5, 10.5, 5)))


def menu(factor):
    """72 x 36 mask for the button page, a filled box like the picture for AF-ON."""
    drawing = Drawing(72, 36)
    drawing.box(0, 1, 72, 35, 2)
    if factor:
        text(drawing, 'TC' + factor, 36, 6, 24, 2.5, MENU, 2.6, 0)
    else:
        text(drawing, 'TC', 20, 6, 24, 2.5, MENU, 3, 0)
        cycle(drawing, 51, 18, 9, 2.8, 0)
    return drawing.pixels()


def shape(drawing, points):
    drawing.draw.polygon([(x * FINE, y * FINE) for x, y in points], fill=255)


def ring(drawing, x, y, width, height, stroke, end=360):
    """An upright 0 with straight sides, or with `end` only its curve from the left side on."""
    outer, inner = width / 2, width / 2 - stroke
    middle, top, bottom = x + outer, y + outer * 1.12, y + height - outer * 1.12
    if end == 360:
        around = [arc(middle, top, r, r * 1.12 if r == outer else r * 1.05, 180, 360) +
                  arc(middle, bottom, r, r * 1.12 if r == outer else r * 1.05, 0, 180) for r in (outer, inner)]
        shape(drawing, around[0])
        drawing.draw.polygon([(a * FINE, b * FINE) for a, b in around[1]], fill=0)
    else:
        shape(drawing, arc(middle, top, outer, outer * 1.12, 180, end) + arc(middle, top, inner, inner * 1.05, end, 180))


def value(factor):
    """72 x 36 mask for the value column, in the size and weight of the camera's OFF and ON."""
    drawing, stroke, top, height = Drawing(72, 36), 4, 2.2, 32
    base, widths, gap = top + height, {'1': 9.5, '4': 18, '2': 15, '0': 16, '.': 4.4, 'x': 15}, 3
    x = 36 - (sum(widths[c] for c in factor) + gap * (len(factor) - 1)) / 2
    for c in factor:
        w = widths[c]
        if c == '.':
            shape(drawing, [(x, base - w), (x + w, base - w), (x + w, base), (x, base)])
        elif c == '1':
            shape(drawing, [(x + w - stroke, top), (x + w, top), (x + w, base), (x + w - stroke, base),
                            (x + w - stroke, top + 5), (x, top + 8.2), (x, top + 4.2)])
        elif c == '4':
            stem, bar = x + w - 3.4, base - 7.2
            shape(drawing, [(stem - stroke, top), (stem, top), (stem, base), (stem - stroke, base)])
            shape(drawing, [(x, bar - stroke), (x + w, bar - stroke), (x + w, bar), (x, bar)])
            shape(drawing, [(stem - stroke, top), (stem - stroke + 1.2, top + 4), (x + 4.2, bar - stroke), (x, bar - stroke)])
        elif c == '2':
            ring(drawing, x, top - .3, w, height, stroke, 372)
            shape(drawing, [(x + w - stroke, top + 8), (x + w, top + 8), (x + w - .9, top + 12.6),
                            (x + 4.9, base - stroke), (x + w, base - stroke), (x + w, base), (x, base), (x, base - stroke)])
        elif c == '0':
            ring(drawing, x, top - .3, w, height + .6, stroke)
        else:
            high, cut = base - 21.5, 4.4
            shape(drawing, [(x, high), (x + cut, high), (x + w, base), (x + w - cut, base)])
            shape(drawing, [(x + w - cut, high), (x + w, high), (x + cut, base), (x, base)])
        x += w + gap
    return drawing.pixels()


def live_view(ink):
    """The text in white, with a thin dark edge like that of the camera's own text beside it."""
    # One pixel to every side, softened.
    edge = ink.image.filter(ImageFilter.MaxFilter(2 * FINE + 1)).filter(ImageFilter.GaussianBlur(FINE * .35))
    white, dark = ink.pixels(), edge.resize(ink.size, Image.BOX)
    picture = Image.new('RGBA', ink.size)
    for y in range(picture.height):
        for x in range(picture.width):
            # Ink over its black edge, without a second blend on the camera.
            cover, alpha = white.getpixel((x, y)) / 255, dark.getpixel((x, y)) / 255 * EDGE / 255
            total = cover + alpha * (1 - cover)
            level = round(WHITE * cover / total) if total else 0
            picture.putpixel((x, y), (level, level, level, round(255 * total)))
    return picture


def status(factor):
    """36 x 36 picture for the left edge of the rear screen, in two lines."""
    ink = Drawing(36, 36)
    text(ink, 'TC', 18, 2.5, 12.5, 2.4, SMALL, 2.6)
    text(ink, factor, 18, 17.5, 16, 2.9, LARGE, 1.8)
    return live_view(ink)


def viewfinder(factor):
    """64 x 36 picture for the black bar above the picture in the viewfinder, in one line."""
    ink = Drawing(64, 36)
    text(ink, 'TC ' + factor, 32, 5, 26, 3.2, NARROW, 1.8)
    return live_view(ink)


PICTURES = {
    'menu_1_4': ('Button page: 72 x 36 grayscale masks.', lambda: menu('1.4')),
    'menu_2_0': (None, lambda: menu('2.0')),
    'menu_cycle': (None, lambda: menu('')),
    'value_1_4': ('Value in the Photo Shooting Menu: 72 x 36 grayscale masks.', lambda: value('1.4x')),
    'value_2_0': (None, lambda: value('2.0x')),
    'status_1_4': ('Live view on the rear screen: 36 x 36 RGBA.', lambda: status('1.4')),
    'status_2_0': (None, lambda: status('2.0')),
    'viewfinder_1_4': ('Viewfinder: 64 x 36 RGBA.', lambda: viewfinder('1.4')),
    'viewfinder_2_0': (None, lambda: viewfinder('2.0')),
}


def png(picture):
    """Only the chunks and the filter that the pictures in use have too."""
    width, height = picture.size
    channels = len(picture.getbands())
    data, row = picture.tobytes(), width * channels
    lines = b''.join(b'\0' + data[y * row:(y + 1) * row] for y in range(height))
    chunks = ((b'IHDR', struct.pack('>IIBBBBB', width, height, 8, {1: 0, 4: 6}[channels], 0, 0, 0)),
              (b'IDAT', zlib.compress(lines, 9)), (b'IEND', b''))
    return b'\x89PNG\r\n\x1a\n' + b''.join(
        struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body)) for kind, body in chunks)


def header(drawn):
    out = ['/* SPDX-License-Identifier: MIT */',
           '/* Drawn by tools/make_teleconverter_icons.py. */']
    for name, picture in drawn.items():
        note, data = PICTURES[name][0], png(picture)
        if note:
            out.append(f'/* {note} */')
        out.append(f'static const unsigned char tele_{name}[]={{')
        out += ['    ' + ','.join(f'0x{b:02x}' for b in data[i:i + 16]) + ',' for i in range(0, len(data), 16)]
        out.append('};')
    return '\n'.join(out) + '\n'


def stored(source):
    found = {}
    for name, body in re.findall(r'tele_(\w+)\[\]=\{(.*?)\};', source, re.S):
        found[name] = Image.open(io.BytesIO(bytes(int(b, 16) for b in re.findall(r'0x(..)', body))))
    return found


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--preview', type=Path)
    args = parser.parse_args()
    drawn = {name: make() for name, (_, make) in PICTURES.items()}
    if args.preview:
        sheet = Image.new('RGB', (len(drawn) * 300, 156), (60, 70, 80))
        for i, picture in enumerate(drawn.values()):
            large = picture.resize((picture.width * 4, 144), Image.NEAREST)
            sheet.paste(large.convert('RGB'), (i * 300 + 6, 6), large if large.mode == 'RGBA' else None)
        sheet.save(args.preview)
    elif args.check:
        found = stored(HEADER.read_text())
        wrong = [n for n, p in drawn.items() if n not in found or found[n].mode != p.mode or found[n].tobytes() != p.tobytes()]
        if wrong or len(found) != len(drawn):
            sys.exit(f'{HEADER.name} does not match the drawings: {", ".join(wrong) or "unknown pictures"}')
        print(f'{len(drawn)} pictures match')
    else:
        HEADER.write_text(header(drawn))
        print(f'{HEADER}: {", ".join(f"{n} {len(png(p))}" for n, p in drawn.items())} bytes')


if __name__ == '__main__':
    main()
