# SPDX-License-Identifier: MIT
"""Execute the compiled photo status icons on ARM, with a simulated widget painter.

Run with Python + Unicorn and clang/lld on PATH. No firmware bytes: camera
state is synthetic memory at the documented C 1.70 addresses.
"""
from pathlib import Path
import random
import struct
import subprocess
import tempfile
import unittest
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP,
                               UC_CPU_ARM_CORTEX_A15)

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / 'extensions/sdk'
BASE, STACK, STOP = 0x20000000, 0x30000000, 0x31000000
POOL, SLOTS, OBJECTS = 0xb2a00000, 0xb2a01000, 0xb2a10000
FIRST_SLOT, ICON_SIZE = 1189, 36
LCD, EVF = 1, 4
LCD_ROOT, EVF_ROOT = 0xb202ce28, 0xb202cfb8
STOCK_CONTROL, STOCK_OBJECT = 0xb181e59c, 0xb2a08000
ROW = {'lcd': (600, 90), 'aside': (480, 90), 'evf': (1084, 228)}
LEFT = {'lcd': (4, 230), 'aside': (4, 230), 'evf': (80, 228)}
LANDSCAPE, TURNED_LEFT, TURNED_RIGHT, INVERTED = range(4)
FEATURES = 4  # on the right, in registry order

STUBS = r'''#include "features.h"
#include "photo_status.h"
#include "inline_call.h"
z72_u32 right[4],left[2],movie,orientation;
#define ICON(n) static z72_u32 right_##n(void) { return right[n]; }
ICON(0) ICON(1) ICON(2) ICON(3)
static z72_u32 left_0(void) { return left[0]; }
static z72_u32 left_1(void) { return left[1]; }
static z72_u32 movie_icon(void) { return movie; }
static const struct z72_feature a={.photo_status_icon=right_0},b={.photo_status_icon=right_1},c={.photo_status_left_icon=left_0},
    d={.photo_status_icon=right_2},e={.photo_status_left_icon=left_1},f={.photo_status_icon=right_3,.movie_status_icon=movie_icon};
const struct z72_feature *const z72_feature_registry[]={&a,&b,&c,&d,&e,&f};
z72_u32 z72_lcd_live_orientation(void) { return orientation; }
enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *s,z72_u32 t) { (void)s; (void)t; return Z72_INLINE_BUSY; }
'''
LAYOUT = r'''#include "../plugins/portrait_display/layout.c"
u32 test_place(struct z72_lcd_box *box) { return relocate_live(box); }
'''


class Camera:
    @classmethod
    def build(cls):
        flags = ['--target=armv7a-none-eabi', '-mcpu=cortex-a9', '-mfpu=neon', '-mthumb', '-mfloat-abi=soft', '-Os', '-std=c11', '-ffreestanding',
                 '-fno-builtin', '-fno-stack-protector', '-Wall', '-Wextra', '-Werror', '-ffunction-sections', '-fdata-sections', '-I' + str(SDK),
                 *(f'-I{path}' for path in sorted(SDK.iterdir()) if path.is_dir())]
        with tempfile.TemporaryDirectory() as folder:
            Path(folder, 'feature_registry.h').write_text('enum { Z72_FEATURE_COUNT=6 };\n')
            objects = []
            for name, text in {'status': '#include "../sdk/display/photo_status.c"\n', 'stubs': STUBS, 'layout': LAYOUT}.items():
                source, out = Path(folder, name + '.c'), Path(folder, name + '.o')
                source.write_text(text)
                objects.append(str(out))
                subprocess.run(['clang', *flags, f'-I{folder}', '-iquote', str(ROOT / 'extensions/tools'), '-c', str(source), '-o', str(out)], check=True)
            elf = Path(folder, 'test.elf')
            subprocess.run(['ld.lld', '-Ttext', hex(BASE), '--gc-sections', '-e', 'z72_live_status_update', '-z', 'max-page-size=4096',
                            *(f'--undefined={n}' for n in ('test_place', 'right', 'left', 'movie', 'orientation', 'z72_photo_status_invalidate')),
                            *objects, '-o', str(elf)], check=True)
            data = elf.read_bytes()
        offset = struct.unpack_from('<I', data, 0x20)[0]
        size, count = struct.unpack_from('<HH', data, 0x2e)
        sections = [struct.unpack_from('<10I', data, offset + i * size) for i in range(count)]
        cls.image, cls.symbols = [], {}
        for s in sections:
            if s[2] & 2 and s[1] != 8 and s[5]:
                cls.image.append((s[3], data[s[4]:s[4] + s[5]]))
            if s[1] == 2:
                names = data[sections[s[6]][4]:]
                for at in range(s[4], s[4] + s[5], 16):
                    name, value = struct.unpack_from('<II', data, at)
                    cls.symbols[names[name:names.index(b'\0', name)].decode()] = value

    def __init__(self, order=0):
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        for start, length in ((BASE, 0x200000), (STACK - 0x100000, 0x200000), (STOP, 0x1000),
                              (0x10000000, 0x1000000), (0xb0000000, 0x6000000)):
            uc.mem_map(start, length)
        for address, data in self.image:
            uc.mem_write(address, data)
        self.objects, self.screens, self.redraws, self.submits = [], {LCD: {}, EVF: {}}, 0, 0
        self.busy, self.page, self.random = 0, 1, random.Random(order)
        self.native = {
            0x106355a1: lambda r: self.busy, 0x1062e289: lambda r: 0, 0x10631947: lambda r: EVF, 0x1052336b: lambda r: 1,
            0x1052273f: lambda r: 1, 0x10528e91: lambda r: 1, 0x1063c7d5: lambda r: self.page, 0x10635ceb: lambda r: 0,
            0x10634623: self.create, 0x1065101b: lambda r: self.poke(r[0] + 0x4c, 0x10650bd1), 0x106361c9: self.change_icon,
            0x106361b7: self.show, 0x105218bb: self.submit, 0x10554cf9: self.redraw}
        uc.hook_add(UC_HOOK_CODE, self._native, begin=0x10000000, end=0x10ffffff)
        self.poke(0xb202ce20, POOL)
        self.poke(POOL + 4, 1200)
        self.poke(POOL + 8, SLOTS)
        self.poke(0xb202f728, 0xb1821b1c)
        self.output(LCD)

    def output(self, output):
        self.shown = output
        self.poke(0xb181d3a4, output)
        self.uc.mem_write(0xb181da91, bytes([0 if output == LCD else 2]))

    def _native(self, uc, address, size, user):
        regs = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        uc.reg_write(UC_ARM_REG_R0, (self.native[address | 1](regs) or 0) & 0xffffffff)
        back = uc.reg_read(UC_ARM_REG_LR)
        uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) | 0x20)
        uc.reg_write(UC_ARM_REG_PC, back)

    def create(self, r):
        assert r[1] == 0 and FIRST_SLOT <= r[2] < FIRST_SLOT + 9 and not self.peek(SLOTS + 4 * r[2]), r
        made = OBJECTS + 0x140 * len(self.objects)
        self.objects.append(made)
        self.poke(SLOTS + 4 * r[2], made)
        return made

    def show(self, r): self.poke(r[0] + 0x28, r[1]); self.poke(r[0] + 0x44, 1)
    def change_icon(self, r): self.poke(r[0] + 8, r[1]); self.poke(r[0] + 0x44, 1)

    def box(self, made):
        a, b, c, d = self.peek(made + 0x98), self.peek(made + 0x9c), self.peek(made + 0x10), self.peek(made + 0x14)
        assert (a, b) == (c, d) and b - a == ICON_SIZE * 0x10001
        return a & 0xffff, a >> 16

    def submit(self, r=None):
        """Each changed widget clears its own box, then draws if it is visible. The order is not known."""
        self.submits += 1
        for made in self.random.sample(self.objects, len(self.objects)):
            screen = self.screens[LCD if self.peek(made + 0x48) == LCD_ROOT else EVF]
            if not self.peek(made + 0x44):
                continue
            x, y = self.box(made)
            for spot in [s for s in screen if abs(s[0] - x) < ICON_SIZE and abs(s[1] - y) < ICON_SIZE]:
                del screen[spot]
            if self.peek(made + 0x28):
                screen[x, y] = self.peek(made + 8)
            self.poke(made + 0x44, 0)

    def redraw(self, r): self.redraws += 1

    def call(self, name, *args):
        for i, value in enumerate(args):
            self.uc.reg_write(UC_ARM_REG_R0 + i, value & 0xffffffff)
        self.uc.reg_write(UC_ARM_REG_SP, STACK)
        self.uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        self.uc.emu_start(self.symbols[name] | 1, STOP, count=1_000_000)
        assert self.uc.reg_read(UC_ARM_REG_PC) == STOP, name + ' did not return'
        return self.uc.reg_read(UC_ARM_REG_R0)

    def poke(self, address, *words): self.uc.mem_write(address, struct.pack(f'<{len(words)}I', *words))
    def peek(self, address): return struct.unpack('<I', self.uc.mem_read(address, 4))[0]
    def set(self, name, *values): self.poke(self.symbols[name], *values)
    def icons(self, right=(), left=0): self.set('right', *(list(right) + [0] * FEATURES)[:FEATURES]); self.set('left', left)

    def update(self, passes=1):
        for _ in range(passes):
            self.call('z72_live_status_update', self.shown)

    def stock(self, visible):
        """A stock control above the i icon, for example a subject tracking hint."""
        self.uc.mem_write(STOCK_CONTROL + 1, bytes([visible]))
        self.poke(STOCK_CONTROL + 0x24, STOCK_OBJECT)
        self.poke(STOCK_OBJECT + 0x28, visible)
        self.poke(STOCK_OBJECT + 0x48, LCD_ROOT)


def expected(place, right=(), left=0):
    shown = [icon for icon in right if icon][:2 if left else 3]
    x, y = ROW[place]
    picture = {(x + 40 * (2 - i), y): icon for i, icon in enumerate(shown)}
    if left:
        picture[LEFT[place]] = left
    return picture


def setUpModule():
    Camera.build()


class Rows(unittest.TestCase):
    def test_teleconverter_sits_on_the_left_beside_the_other_icons(self):
        for output, place in ((LCD, 'lcd'), (EVF, 'evf')):
            for right in ((), (11,), (11, 12), (0, 12, 0, 14), (11, 12, 13), (11, 12, 13, 14)):
                for left in (0, 21):
                    cam = Camera()
                    cam.output(output)
                    cam.icons(right, left)
                    cam.update(2)
                    self.assertEqual(cam.screens[output], expected(place, right, left), (place, right, left))

    def test_every_change_ends_with_the_right_picture(self):
        """Random changes in any order of drawing, with a busy display in between."""
        for seed in range(40):
            cam, rng = Camera(seed), random.Random(seed)
            stock = 0
            for step in range(25):
                right = [rng.choice((0, 11 + i)) for i in range(FEATURES)]
                left = rng.choice((0, 21, 22))
                output = rng.choice((LCD, LCD, EVF))
                stock = rng.choice((0, 0, 1))
                if output != cam.shown:
                    cam.output(output)
                cam.stock(stock)
                cam.icons(right, left)
                cam.busy = rng.choice((0, 0, 1))
                cam.update(rng.choice((0, 1, 1, 2)))
                cam.busy = 0
                if rng.random() < 0.6:
                    cam.update(4)
                    place = 'evf' if output == EVF else 'aside' if stock else 'lcd'
                    self.assertEqual(cam.screens[output], expected(place, right, left), (seed, step))
            self.assertLessEqual(len(cam.objects), 9)

    def test_switching_never_redraws_the_whole_overlay(self):
        for output in (LCD, EVF):
            for stock in (0, 1):
                for right in ((), (11,), (11, 12)):
                    cam = Camera()
                    cam.output(output)
                    cam.stock(stock)
                    cam.icons(right)
                    cam.update(20)
                    cam.redraws = 0
                    for left in (21, 22, 0, 22, 21, 0):
                        cam.submits = 0
                        cam.icons(right, left)
                        cam.update(5)
                        self.assertEqual((cam.redraws, cam.submits), (0, 1), (output, stock, right, left))

    def test_stock_control_gets_its_place_back(self):
        cam = Camera()
        cam.icons((11, 12), 21)
        cam.update(12)
        self.assertEqual(cam.redraws, 0)
        cam.stock(1)
        cam.update(4)
        self.assertEqual((cam.redraws, cam.screens[LCD]), (1, expected('aside', (11, 12), 21)))

    def test_only_photo_mode_shows_the_left_icon(self):
        cam = Camera()
        cam.icons((11,), 21)
        cam.set('movie', 31)
        cam.update(2)
        cam.poke(0xb25519b8, 1)
        cam.update(3)
        self.assertEqual(cam.screens[LCD], expected('lcd', (31,)))

    def test_first_feature_wins(self):
        cam = Camera()
        cam.set('left', 0, 23)
        cam.update(2)
        self.assertEqual(cam.screens[LCD], expected('lcd', (), 23))
        cam.set('left', 21, 23)
        cam.update(2)
        self.assertEqual(cam.screens[LCD], expected('lcd', (), 21))


class Places(unittest.TestCase):
    # Outlines from the display drawing in Nikon's manual and the boxes in portrait_display/layout.c.
    STOCK = {'touch': (2, 128, 80, 48), 'vibration reduction': (4, 195, 34, 29), 'focal length': (38, 195, 57, 29), 'DLY': (4, 273, 46, 30),
             'silent': (4, 314, 36, 34), 'battery': (4, 400, 60, 26), 'metering': (4, 440, 40, 34)}

    @staticmethod
    def apart(a, b): return a[0] + a[2] <= b[0] or b[0] + b[2] <= a[0] or a[1] + a[3] <= b[1] or b[1] + b[3] <= a[1]

    def test_left_place_is_free(self):
        for name, box in self.STOCK.items():
            self.assertTrue(self.apart((*LEFT['lcd'], ICON_SIZE, ICON_SIZE), box), name)

    def test_left_place_is_free_in_portrait(self):
        cam = Camera()

        def move(box):
            cam.poke(OBJECTS, *box)
            self.assertNotEqual(cam.call('test_place', OBJECTS), 0, box)
            return struct.unpack('<4i', cam.uc.mem_read(OBJECTS, 16))
        icon = move((*LEFT['lcd'], ICON_SIZE, ICON_SIZE))
        self.assertTrue(0 <= icon[0] and icon[0] + icon[2] <= 480 and 0 <= icon[1] and icon[1] + icon[3] <= 720)
        self.assertEqual(icon[2:], (ICON_SIZE, ICON_SIZE))
        for name, box in self.STOCK.items():
            moved = move(box)
            self.assertTrue(self.apart(icon, moved), (name, icon, moved))


if __name__ == '__main__':
    unittest.main()
