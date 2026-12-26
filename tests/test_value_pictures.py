# SPDX-License-Identifier: MIT
"""Composed menu value pictures: the PNG codec the module runs on the camera,
and the recipes in extensions/sdk/menu/value_picture_recipes.h.

The codec is compiled for the host (clang on PATH, or Z72_ZIG pointing at
Zig) and driven through ctypes with synthetic pictures, so no firmware bytes
are needed. With Z72_FIRMWARE pointing at the stock C 1.70 master.bin, the
recipes are also resolved against Nikon's pictures and the module's decoder
is checked on every source picture.
"""
import ctypes
import os
from pathlib import Path
import random
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
MENU = ROOT / 'extensions/sdk/menu'
sys.path.insert(0, str(ROOT / 'tools'))
import make_value_pictures as recipes  # noqa: E402

W, H = 72, 36
PNG_BYTES = 8 + 25 + 12 + 2 + 5 + H * (W + 1) + 4 + 12


def compiler():
    zig = os.environ.get('Z72_ZIG')
    return [zig, 'cc'] if zig else ['clang']


def png(rows, filters=0, level=6, strategy=zlib.Z_DEFAULT_STRATEGY, depth=8, size=(W, H), idat_parts=1):
    """Grayscale PNG with a given filter per row (int or list) and zlib settings."""
    width, height = size
    raw, prior = bytearray(), bytes(width)
    for y, row in enumerate(rows):
        kind = filters[y % len(filters)] if isinstance(filters, list) else filters
        line = bytearray()
        for x in range(width):
            a = row[x - 1] if x else 0
            b, c = prior[x], prior[x - 1] if x else 0
            if kind == 0: p = 0
            elif kind == 1: p = a
            elif kind == 2: p = b
            elif kind == 3: p = (a + b) // 2
            else:
                q = a + b - c
                pa, pb, pc = abs(q - a), abs(q - b), abs(q - c)
                p = a if pa <= pb and pa <= pc else b if pb <= pc else c
            line.append((row[x] - p) & 255)
        raw += bytes([kind]) + line
        prior = row
    z = zlib.compressobj(level, zlib.DEFLATED, 15, 9, strategy)
    data = z.compress(bytes(raw)) + z.flush()
    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body))
    step = (len(data) + idat_parts - 1) // idat_parts
    idats = b''.join(chunk(b'IDAT', data[i:i + step]) for i in range(0, len(data), step))
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, depth, 0, 0, 0, 0))
            + idats + chunk(b'IEND', b''))


def letters(seed):
    """Anti-aliased strokes on black, like a value mask."""
    rnd = random.Random(seed)
    rows = [bytearray(W) for _ in range(H)]
    for _ in range(6):
        x0, w = rnd.randrange(0, W - 8), rnd.randrange(2, 8)
        y0, y1 = rnd.randrange(0, 12), rnd.randrange(24, H)
        for y in range(y0, y1):
            for x in range(x0, x0 + w):
                rows[y][x] = 255
            rows[y][x0 - 1 if x0 else x0] = max(rows[y][x0 - 1 if x0 else x0], rnd.randrange(0, 256))
    return [bytes(r) for r in rows]


def read_png(data):
    """Strict reader for the encoder's output: checks CRCs and the zlib stream."""
    assert data[:8] == b'\x89PNG\r\n\x1a\n'
    pos, chunks = 8, []
    while pos < len(data):
        length, kind = struct.unpack_from('>I4s', data, pos)
        body = data[pos + 8:pos + 8 + length]
        crc, = struct.unpack_from('>I', data, pos + 8 + length)
        assert crc == zlib.crc32(kind + body), kind
        chunks.append((kind, body))
        pos += 12 + length
    assert pos == len(data)
    assert [k for k, _ in chunks] == [b'IHDR', b'IDAT', b'IEND']
    assert struct.unpack('>IIBBBBB', chunks[0][1]) == (W, H, 8, 0, 0, 0, 0)
    raw = zlib.decompress(chunks[1][1])  # checks the Adler-32 too
    assert len(raw) == H * (W + 1)
    assert all(raw[y * (W + 1)] == 0 for y in range(H))
    return [raw[y * (W + 1) + 1:(y + 1) * (W + 1)] for y in range(H)]


# value_pictures.c with a synthetic image table; the hash check is Nikon-specific.
PLACES = r"""
#define Z72_VALUE_PICTURE_DATA
#include "feature_labels.h"
#include "value_pictures.h"
#include "features.h"
static struct z72_icon_resource table[0x1600];
#undef Z72_FACTORY_ICON_TABLE
#define Z72_FACTORY_ICON_TABLE table
#define z72_picture_hash(p) ((void)(p),want->hash)
#include "value_pictures.c"
__attribute__((visibility("default"))) void t_setup(unsigned char *image,unsigned length,unsigned limit)
{
    for (u32 i=0;i<SOURCE_COUNT;++i)
        table[z72_picture_sources[i].image]=(struct z72_icon_resource){MASK_FLAGS,z72_picture_sources[i].bytes,{0,0},image+i*length};
    z72_value_pictures_bind(1000,limit);
}
__attribute__((visibility("default"))) unsigned t_length(unsigned i) { return i<SOURCE_COUNT ? z72_picture_sources[i].bytes : 0; }
__attribute__((visibility("default"))) unsigned t_places(void) { return z72_value_picture_resources.icons; }
__attribute__((visibility("default"))) unsigned t_count(void) { return Z72_PICTURE_COUNT; }
__attribute__((visibility("default"))) unsigned t_id(unsigned p) { return z72_value_picture_id(p); }
__attribute__((visibility("default"))) const unsigned char *t_image(unsigned i) { return images[i].data; }
"""


class ValuePicturePlaceTests(unittest.TestCase):
    """More pictures than places: the first ones shown get them, for good."""
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        temp = Path(cls.temp.name)
        (temp / 'harness.c').write_text(PLACES, encoding='ascii')
        (temp / 'feature_registry.h').write_text('#define Z72_FEATURE_COUNT 1\n', encoding='ascii')
        sdk = ['-I' + str(ROOT / 'extensions/sdk' / d)
               for d in ('abi', 'menu', 'movie', 'settings', 'playback', 'display', 'network', 'storage')]
        subprocess.run([*compiler(), '-shared', '-O2', '-fPIC', '-Wno-int-to-pointer-cast', '-Wno-pointer-to-int-cast',
                        *sdk, '-iquote', str(ROOT / 'extensions/sdk/core'),  # glibc has a <features.h> too
                        '-iquote', str(temp), '-o', str(temp / 'places.so'), str(temp / 'harness.c'),
                        str(MENU / 'value_picture_codec.c')], check=True)
        cls.lib = ctypes.CDLL(str(temp / 'places.so'))
        cls.lib.t_image.restype = ctypes.c_void_p

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def bind(self, limit):
        lengths = []
        while self.lib.t_length(len(lengths)):
            lengths.append(self.lib.t_length(len(lengths)))
        size = max(lengths)
        # Every source gets its own shade, so composed pictures differ.
        images = [png([bytes([20 + 5 * i]) * W] * H, level=9).ljust(size, b'\0') for i in range(len(lengths))]
        self.assertTrue(all(len(i) == size for i in images))
        self.sources = ctypes.create_string_buffer(b''.join(images))
        self.lib.t_setup(self.sources, size, limit)

    def shown(self, place):
        return ctypes.string_at(self.lib.t_image(place), PNG_BYTES)

    def test_places_go_to_the_first_pictures_shown(self):
        self.bind(1000 + 3)
        self.assertEqual(self.lib.t_places(), 3)
        order = [30, 2, 17]
        self.assertEqual([self.lib.t_id(p) for p in order], [1000, 1001, 1002])
        before = [self.shown(i) for i in range(3)]
        for data in before:
            read_png(data)
        self.assertEqual([self.lib.t_id(p) for p in (0, 5, 29)], [0, 0, 0])       # text instead
        self.assertEqual([self.lib.t_id(p) for p in order], [1000, 1001, 1002])  # kept
        self.assertEqual([self.shown(i) for i in range(3)], before)              # never redrawn

    def test_every_picture_fits_when_there_is_room(self):
        count = self.lib.t_count()
        self.bind(5000)
        self.assertEqual(self.lib.t_places(), count)
        self.assertEqual([self.lib.t_id(p) for p in reversed(range(count))], [1000 + i for i in range(count)])
        self.assertEqual(self.lib.t_id(count), 0)

    def test_no_room_means_text(self):
        for limit in (0, 999, 1000):
            with self.subTest(limit=limit):
                self.bind(limit)
                self.assertEqual(self.lib.t_places(), 0)
                self.assertEqual(self.lib.t_id(0), 0)


class ValuePictureCodecTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        library = Path(cls.temp.name) / ('codec.dll' if os.name == 'nt' else 'codec.so')
        subprocess.run([*compiler(), '-shared', '-O2', '-fPIC', '-o', str(library),
                        str(MENU / 'value_picture_codec.c')], check=True)
        cls.lib = ctypes.CDLL(str(library))
        cls.lib.z72_picture_decode.restype = ctypes.c_int
        cls.lib.z72_picture_hash.restype = ctypes.c_uint
        cls.lib.z72_picture_place.restype = ctypes.c_int

    @classmethod
    def tearDownClass(cls):
        handle = cls.lib._handle
        del cls.lib
        if os.name == 'nt':
            ctypes.windll.kernel32.FreeLibrary(ctypes.c_void_p(handle))
        cls.temp.cleanup()

    def decode(self, data):
        pixels = ctypes.create_string_buffer(W * H)
        scratch = ctypes.create_string_buffer(H * (W + 1))
        ok = self.lib.z72_picture_decode(data, len(data), pixels, scratch)
        return [pixels.raw[y * W:(y + 1) * W] for y in range(H)] if ok else None

    def encode(self, rows):
        out = ctypes.create_string_buffer(PNG_BYTES)
        self.lib.z72_picture_encode(b''.join(rows), out)
        return out.raw

    def test_encoded_picture_is_a_valid_png_of_fixed_size(self):
        for seed in range(4):
            rows = letters(seed)
            data = self.encode(rows)
            self.assertEqual(len(data), PNG_BYTES)
            self.assertEqual(read_png(data), rows)

    def test_decodes_every_filter_and_deflate_kind(self):
        rows = letters(7)
        cases = [dict(level=0), dict(level=1), dict(level=6), dict(level=9),
                 dict(level=9, strategy=zlib.Z_FIXED), dict(level=9, strategy=zlib.Z_HUFFMAN_ONLY),
                 dict(level=9, strategy=zlib.Z_RLE)]
        for filters in (0, 1, 2, 3, 4, [0, 1, 2, 3, 4]):
            for case in cases:
                with self.subTest(filters=filters, **case):
                    self.assertEqual(self.decode(png(rows, filters, **case)), rows)

    def test_round_trip_through_own_encoder(self):
        rows = letters(11)
        self.assertEqual(self.decode(self.encode(rows)), rows)

    def test_rejects_other_pictures(self):
        rows = letters(3)
        good = png(rows)
        self.assertIsNotNone(self.decode(good))
        self.assertIsNone(self.decode(png([r[:36] for r in rows], size=(36, H))))
        self.assertIsNone(self.decode(png(rows, idat_parts=2)))
        self.assertIsNone(self.decode(good[:60]))
        broken = bytearray(good)
        broken[60] ^= 0xff  # inside the compressed rows
        decoded = self.decode(bytes(broken))
        self.assertNotEqual(decoded, rows)
        sixteen = bytearray(good)
        sixteen[24] = 16  # IHDR bit depth
        self.assertIsNone(self.decode(bytes(sixteen)))

    def test_hash_matches_the_recipe_tool(self):
        rows = letters(5)
        self.assertEqual(self.lib.z72_picture_hash(b''.join(rows)), recipes.fnv(rows))

    def test_place_copies_columns_and_keeps_the_brighter_pixel(self):
        source = bytes((x * 3 + y) & 255 for y in range(H) for x in range(W))
        canvas = ctypes.create_string_buffer(bytes([100]) * (W * H))
        piece = (ctypes.c_ubyte * 4)(0, 10, 5, 60)  # source, x0, width, dx
        self.assertEqual(self.lib.z72_picture_place(canvas, source, piece), 1)
        for y in range(H):
            for i in range(5):
                self.assertEqual(canvas.raw[y * W + 60 + i], max(100, source[y * W + 10 + i]))
            self.assertEqual(canvas.raw[y * W + 59], 100)
        for bad in ((0, 70, 5, 0), (0, 0, 5, 68)):
            self.assertEqual(self.lib.z72_picture_place(canvas, source, (ctypes.c_ubyte * 4)(*bad)), 0)

    def test_recipes_fit_the_picture(self):
        pictures = recipes.parse_header(recipes.HEADER.read_text(encoding='ascii'))
        self.assertGreater(len(pictures), 0)
        for name, pieces in pictures:
            with self.subTest(name=name):
                self.assertEqual(recipes.check_pieces(name, pieces), [])

    @unittest.skipUnless(os.environ.get('Z72_FIRMWARE'), 'set Z72_FIRMWARE to the stock C 1.70 master.bin')
    def test_recipes_against_firmware(self):
        firmware = recipes.Firmware(os.environ['Z72_FIRMWARE'])
        sums, pictures = recipes.resolve(firmware)
        self.assertEqual(recipes.header_text(sums, pictures), recipes.HEADER.read_text(encoding='ascii'))
        for image, length, digest in sums:
            data = recipes.firmware_png(firmware, image)
            self.assertEqual(len(data), length)
            decoded = self.decode(data)
            self.assertEqual(decoded, firmware.picture(image), hex(image))
            self.assertEqual(self.lib.z72_picture_hash(b''.join(decoded)), digest)
        for name, _, pieces in pictures:
            canvas = ctypes.create_string_buffer(W * H)
            for source, x0, width, dx in pieces:
                pixels = b''.join(firmware.picture(sums[source][0]))
                self.assertEqual(self.lib.z72_picture_place(canvas, pixels, (ctypes.c_ubyte * 4)(source, x0, width, dx)), 1)
            self.assertEqual(canvas.raw, b''.join(recipes.compose(firmware, sums, pieces)), name)


if __name__ == '__main__':
    unittest.main()
