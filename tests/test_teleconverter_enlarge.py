# SPDX-License-Identifier: MIT
"""Execute the compiled live view enlarger on ARM and compare every pixel.

Run with Python + Unicorn + NumPy and clang/lld on PATH. No firmware bytes: the
two native cache functions it calls are stand-ins.
"""
from fractions import Fraction
from math import floor
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import numpy as np
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_SP,
                               UC_CPU_ARM_CORTEX_A15)

ROOT = Path(__file__).resolve().parents[1]
BASE, STACK, STOP, FRAME, NATIVE = 0x20000000, 0x30000000, 0x31000000, 0xdc000000, 0x10300000
FORGET, WRITE_BACK = 0x1034fa28, 0x1034f9ec
WRAPPER = f'''
#include "{ROOT}/extensions/plugins/digital_teleconverter/enlarge.c"
struct enlarge_shape shape;
u32 test_shape(u32 pitch,u32 size,u32 corner,u32 twice,u32 kept,u32 whole) {{ return (u32)enlarge_shape(&shape,pitch,size,corner,(int)twice,kept,whole); }}
u32 test_frame(u32 y,u32 uv,u32 smooth,u32 cached) {{ return (u32)enlarge_frame(&shape,y,uv,(int)smooth,(int)cached); }}
u32 test_intact(u32 y) {{ return enlarge_intact(&shape,y); }}
'''
EXPORTS = ('test_shape', 'test_frame', 'test_intact', 'shape')
half = lambda w, h: w | h << 16
FX, DX, WIDE = (8256, 5504), (5408, 3600), (8256, 4640)
KEPT = {(FX, 1): (4032, 2688), (FX, 0): (5952, 3968), (DX, 1): (2720, 1808), (DX, 0): (3872, 2576),
        (WIDE, 1): (4032, 2264), (WIDE, 0): (5952, 3344)}


def compile_module():
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        (folder / 'm.ld').write_text('SECTIONS { . = %#x; .text : { *(.text*) } .rodata : { *(.rodata*) } '
                                     '.data : { *(.data*) } .bss : { *(.bss*) *(COMMON) } }' % BASE)
        (folder / 'm.c').write_text(WRAPPER)
        subprocess.run(['clang', '--target=arm-none-eabi', '-mcpu=cortex-a9', '-mthumb', '-mfloat-abi=soft', '-Os',
                        '-ffreestanding', '-fno-builtin', '-fno-stack-protector', '-Wall', '-Wextra', '-Werror',
                        '-I', ROOT / 'extensions/sdk', '-I', ROOT / 'extensions/sdk/abi', '-c', folder / 'm.c',
                        '-o', folder / 'm.o'], check=True)
        subprocess.run(['ld.lld', '-T', folder / 'm.ld', '-e', '0', '--no-undefined', folder / 'm.o', '-o', folder / 'm.elf'], check=True)
        return (folder / 'm.elf').read_bytes()


def elf_parts(elf):
    """Loadable parts and the wanted symbols of a 32-bit little-endian file."""
    phoff, shoff = struct.unpack_from('<II', elf, 28)
    phnum, shentsize, shnum = struct.unpack_from('<H', elf, 44)[0], *struct.unpack_from('<HH', elf, 46)
    parts = []
    for i in range(phnum):
        kind, offset, address, _, size = struct.unpack_from('<5I', elf, phoff + 32 * i)
        if kind == 1:
            parts.append((address, elf[offset:offset + size]))
    sections = [struct.unpack_from('<10I', elf, shoff + shentsize * i) for i in range(shnum)]
    symbols = {}
    for s in sections:
        if s[1] != 2:
            continue
        names = sections[s[6]][4]
        for at in range(s[4], s[4] + s[5], 16):
            name, value = struct.unpack_from('<II', elf, at)
            symbols[elf[names + name:elf.index(b'\0', names + name)].decode()] = value
    return parts, {name: symbols[name] for name in EXPORTS}


def reference(plane, unit, num, den, side, edge, fill, smooth):
    """The definition, one pixel at a time, with exact fractions."""
    rows, columns = plane.shape[0], plane.shape[1] // unit
    pixels = plane.reshape(rows, columns, unit).astype(np.uint16)

    def places(length, half_steps):
        out = []
        for i in range(length):
            at = (Fraction(2 * i + 1 - length, 2) * den / num) + Fraction(length - 1, 2)
            out.append(floor(2 * at + Fraction(1, 2)) if half_steps else 2 * floor(at + Fraction(1, 2)))
        return np.array(out)

    def take(image, at):
        first = at // 2
        return np.where((at & 1).reshape(-1, *[1] * (image.ndim - 1)) == 1,
                        (image[first] + image[np.minimum(first + 1, len(image) - 1)]) // 2, image[first])
    x, y = places(columns, smooth), places(rows, smooth)
    wide = take(pixels.transpose(1, 0, 2), x).transpose(1, 0, 2)
    out = take(wide, y).reshape(rows, -1).astype(np.uint8)
    out[:, :side] = fill
    out[:, out.shape[1] - side:] = fill
    out[:edge] = fill
    out[rows - edge:] = fill
    return out


class Machine:
    elf = None

    def __init__(self):
        if Machine.elf is None:
            Machine.elf = elf_parts(compile_module())
        parts, self.symbols = Machine.elf
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        for address, size in ((BASE, 0x40000), (STACK - 0x10000, 0x10000), (STOP, 0x1000), (FRAME, 0x400000), (NATIVE, 0x100000)):
            uc.mem_map(address, size)
        for address, data in parts:
            uc.mem_write(address, data)
        self.instructions, self.copied, self.cache, self.loads, self.order = 0, 0, [], {}, []
        uc.hook_add(UC_HOOK_CODE, self._native, begin=NATIVE, end=NATIVE + 0xfffff)

    def _native(self, uc, address, size, _):
        r0, r1 = uc.reg_read(UC_ARM_REG_R0), uc.reg_read(UC_ARM_REG_R1)
        assert address in (FORGET, WRITE_BACK) and 0 < r1 <= 0x40000 and not (r0 | r1) & 63
        self.cache.append((address, r0, r1))
        self.order.append(address)
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))

    def call(self, name, *args, count=False):
        uc = self.uc
        for i, value in enumerate(args[:4]):
            uc.reg_write(UC_ARM_REG_R0 + i, value)
        stack = STACK - 64
        uc.mem_write(stack, struct.pack('<%dI' % len(args[4:]), *args[4:]))
        uc.reg_write(UC_ARM_REG_SP, stack)
        uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        hook = uc.hook_add(UC_HOOK_CODE, self._count, begin=BASE, end=BASE + 0x3ffff) if count else None
        uc.emu_start(self.symbols[name] | 1, STOP)
        if hook:
            uc.hook_del(hook)
        assert uc.reg_read(UC_ARM_REG_SP) == stack
        return uc.reg_read(UC_ARM_REG_R0)

    def _count(self, uc, address, *_):
        """Counts instructions, and the bytes of the two loads in the copy loop."""
        self.instructions += 1
        if address not in self.loads:
            first, second = struct.unpack('<HH', uc.mem_read(address, 4))
            wide = first & 0xfff0 == 0xe8b0
            self.loads[address] = 32 if wide and second == 0x0f78 else 16 if wide and second == 0x78 or first & 0xf8ff == 0xc878 else 0
        if self.loads[address]:
            self.copied += self.loads[address]
            if self.order[-1:] != ['copy']:
                self.order.append('copy')

    def shape(self, pitch, size, corner, twice, kept, whole):
        if not self.call('test_shape', pitch, half(*size), half(*corner), twice, half(*kept), half(*whole)):
            return None
        return struct.unpack('<9I', self.uc.mem_read(self.symbols['shape'], 36))


SCREEN, FINDER = (1024, 704, (1024, 682), (0, 0)), (1280, 896, (1280, 852), (0, 0))
FRAMES = {'screen': (SCREEN, FX), 'viewfinder': (FINDER, FX), 'screen DX': (SCREEN, DX),
          'screen 16:9': ((1024, 704, (1024, 576), (0, 0)), WIDE), 'viewfinder 16:9': ((1280, 896, (1280, 720), (0, 0)), WIDE),
          'inside a larger frame': ((1280, 896, (1008, 674), (16, 10)), FX)}


class Enlarge(unittest.TestCase):
    def frame(self, seed, pitch, rows):
        noise = np.random.default_rng(seed)
        return noise.integers(0, 256, (rows * 3 // 2, pitch), dtype=np.uint8)

    def test_every_pixel(self):
        for name, ((pitch, rows, size, corner), whole) in FRAMES.items():
            for twice in (1, 0):
                for smooth in (1, 0):
                    with self.subTest(name, twice=twice, smooth=smooth):
                        m = Machine()
                        shape = m.shape(pitch, size, corner, twice, KEPT[whole, twice], whole)
                        self.assertIsNotNone(shape)
                        num, den, side, edge = shape[5:]
                        self.assertEqual((num, den), (2, 1) if twice else (11, 8))
                        before = self.frame(1, pitch, rows)
                        m.uc.mem_write(FRAME, before.tobytes())
                        uv = FRAME + pitch * rows
                        self.assertEqual(m.call('test_frame', FRAME, uv, smooth, 0), 1)
                        after = np.frombuffer(m.uc.mem_read(FRAME, before.size), np.uint8).reshape(before.shape)
                        (w, h), (x, y) = size, corner
                        want = before.copy()
                        want[y:y + h, x:x + w] = reference(before[y:y + h, x:x + w], 1, num, den, side, edge, 16, smooth)
                        c = rows + y // 2
                        want[c:c + h // 2, x:x + w] = reference(before[c:c + h // 2, x:x + w], 2, num, den, side, edge // 2, 128, smooth)
                        tag = after[y, x:x + 32].copy()
                        self.assertTrue(set(tag) == {16, 17})
                        want[y, x:x + 32] = tag
                        self.assertEqual(np.argwhere(after != want)[:5].tolist(), [])
                        self.assertEqual(m.cache, [])

    def test_black_lines_mark_the_photo(self):
        """The visible part is what the photo keeps, to about two pixels."""
        for name, ((pitch, _, (w, h), corner), whole) in FRAMES.items():
            for twice in (1, 0):
                shape = Machine().shape(pitch, (w, h), corner, twice, KEPT[whole, twice], whole)
                num, den, side, edge = shape[5:]
                kept = KEPT[whole, twice]
                self.assertLessEqual(abs((w - 2 * side) - min(w, w * kept[0] / whole[0] * num / den)), 5, name)
                self.assertLessEqual(abs((h - 2 * edge) - min(h, h * kept[1] / whole[1] * num / den)), 3, name)

    def test_once_only(self):
        for smooth in (0, 1):
            m = Machine()
            m.shape(1024, (1024, 682), (0, 0), 1, KEPT[FX, 1], FX)
            uv = FRAME + 1024 * 704
            m.uc.mem_write(FRAME, self.frame(2, 1024, 704).tobytes())
            self.assertEqual(m.call('test_frame', FRAME, uv, smooth, 0), 1)
            once = bytes(m.uc.mem_read(FRAME, 1024 * 1056))
            for _ in range(3):
                self.assertEqual(m.call('test_frame', FRAME, uv, smooth, 0), 0)
            self.assertEqual(bytes(m.uc.mem_read(FRAME, len(once))), once)
            # The camera reuses the memory for its next frame, here all black.
            m.uc.mem_write(FRAME, b'\x10' * (1024 * 704) + b'\x80' * (1024 * 352))
            self.assertEqual(m.call('test_frame', FRAME, uv, smooth, 0), 1)

    def test_overwritten_later(self):
        """Notices when the camera still writes into a frame that was handed over."""
        for name, ((pitch, rows, (w, h), (x, y)), whole) in FRAMES.items():
            for twice in (1, 0):
                m = Machine()
                shape = m.shape(pitch, (w, h), (x, y), twice, KEPT[whole, twice], whole)
                picture = self.frame(5, pitch, rows).tobytes()
                m.uc.mem_write(FRAME, picture)
                last = 0 if shape[8] else 2
                self.assertEqual(m.call('test_intact', FRAME), last)
                m.call('test_frame', FRAME, FRAME + pitch * rows, 0, 0)
                self.assertEqual(m.call('test_intact', FRAME), 3, name)
                row, end = y * pitch, (y + h - 1) * pitch
                m.uc.mem_write(FRAME + end, picture[end:end + pitch])
                self.assertEqual(m.call('test_intact', FRAME), 1 | last)
                m.uc.mem_write(FRAME + row, picture[row:row + pitch])
                self.assertEqual(m.call('test_intact', FRAME), last)

    def test_cache(self):
        """Cached memory is dropped before the first read and written back at the end."""
        m = Machine()
        m.shape(1280, (1280, 852), (0, 0), 0, KEPT[FX, 0], FX)
        m.uc.mem_write(FRAME, self.frame(3, 1280, 896).tobytes())
        uv = FRAME + 1280 * 896
        self.assertEqual(m.call('test_frame', FRAME, uv, 1, 1, count=True), 1)
        kinds = [a for i, a in enumerate(m.order) if not i or m.order[i - 1] != a]
        self.assertEqual(kinds, [FORGET, 'copy', WRITE_BACK])
        for what in (FORGET, WRITE_BACK):
            covered = sorted((at, size) for kind, at, size in m.cache if kind == what)
            spans = []
            for at, size in covered:
                if spans and spans[-1][1] == at:
                    spans[-1][1] = at + size
                else:
                    spans.append([at, at + size])
            self.assertEqual(spans, [[FRAME, FRAME + 1280 * 852], [uv, uv + 1280 * 426]])

    def test_refused_shapes(self):
        m, good = Machine(), (1024, (1024, 682), (0, 0), 1, KEPT[FX, 1], FX)
        self.assertIsNotNone(m.shape(*good))
        for bad in ((1000, *good[1:]), (1024, (1016, 682), *good[2:]), (1024, (1024, 681), *good[2:]),
                    (1024, (464, 682), *good[2:]), (1024, (1024, 682), (16, 0), *good[3:]), (1024, (992, 682), (8, 0), *good[3:]),
                    (1024, (1024, 682), (0, 1), *good[3:]), (4160, *good[1:]), (1344, (1344, 852), *good[2:]),
                    (1024, (1024, 682), (0, 0), 0, KEPT[FX, 1], FX), (1024, (1024, 682), (0, 0), 1, FX, (0, 0)),
                    (1024, (1024, 238), *good[2:]), (1024, (1024, 962), *good[2:])):
            self.assertIsNone(m.shape(*bad), bad)

    def test_cost(self):
        """Not a time, but it must not grow unnoticed."""
        for name, ((pitch, rows, size, corner), whole) in list(FRAMES.items())[:2]:
            for twice, smooth in ((1, 1), (1, 0), (0, 1), (0, 0)):
                m = Machine()
                m.shape(pitch, size, corner, twice, KEPT[whole, twice], whole)
                m.uc.mem_write(FRAME, self.frame(4, pitch, rows).tobytes())
                m.call('test_frame', FRAME, FRAME + pitch * rows, smooth, 0, count=True)
                per_pixel = m.instructions / (size[0] * size[1])
                print(f'\n{name} {"2.0x" if twice else "1.4x"} {"smooth" if smooth else "plain"}: '
                      f'{m.instructions / 1e6:.2f} million instructions, {m.copied / 1e6:.2f} MB copied', end='')
                self.assertLess(per_pixel, 6)


if __name__ == '__main__':
    unittest.main()
