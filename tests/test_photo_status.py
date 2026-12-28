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
NATIVE_DRAW, ABORT = 0x1052273e, 0x10800000
POOL, BOX, ICON_SIZE = 0xb2a00000, 0xb2a10000, 36
LAYOUTS, ICONS, SPRITE_BYTES, FIRST_ID = 3, 3, 0x11c, 0x2f24
LCD, EVF = 1, 4
LCD_ROOT, EVF_ROOT = 0xb202ce28, 0xb202cfb8
STOCK_CONTROL, STOCK_OBJECT = 0xb181e59c, 0xb2a08000
ROW = {'lcd': (600, 90), 'aside': (480, 90), 'evf': (1084, 228)}
LEFT = {'lcd': (4, 230), 'aside': (4, 230), 'evf': (160, 10), 'evf with preview indicator': (8, 10)}
ROW['evf with preview indicator'] = ROW['evf']
# The viewfinder has its own wide pictures. Their numbers start at WIDE here.
WIDE, WIDE_SIZE = 100, (64, 36)
WIDGETS, PREVIEW_WIDGET = 0x1094aa24, 56
PREVIEW_DESCRIPTOR, PREVIEW_CONTROLS, PREVIEW_OBJECT = 0xb1820000, 0xb1820100, 0xb2a08200
PREVIEW_BOX = (175, 10, 54, 36)
LANDSCAPE, TURNED_LEFT, TURNED_RIGHT, INVERTED = range(4)
FEATURES = 4  # on the right, in registry order

STUBS = r'''#include "features.h"
#include "photo_status.h"
#include "inline_call.h"
z72_u32 right[4],left[2],movie,orientation;
#define ICON(n) static z72_u32 right_##n(void) { return right[n]; }
ICON(0) ICON(1) ICON(2) ICON(3)
static z72_u32 for_display(z72_u32 icon,z72_u32 output) { return icon && output==Z72_EVF_OUTPUT ? icon+100u : icon; }
static z72_u32 left_0(z72_u32 output) { return for_display(left[0],output); }
static z72_u32 left_1(z72_u32 output) { return for_display(left[1],output); }
static z72_u32 movie_icon(void) { return movie; }
static const struct z72_feature a={.photo_status_icon=right_0},b={.photo_status_icon=right_1},c={.photo_status_left_icon=left_0},
    d={.photo_status_icon=right_2},e={.photo_status_left_icon=left_1},f={.photo_status_icon=right_3,.movie_status_icon=movie_icon};
const struct z72_feature *const z72_feature_registry[]={&a,&b,&c,&d,&e,&f};
z72_u32 z72_lcd_live_orientation(void) { return orientation; }
static z72_u32 (*draw_hook)(z72_u32,z72_u32);
enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *s,z72_u32 t) { (void)s; draw_hook=(z72_u32 (*)(z72_u32,z72_u32))t; return Z72_INLINE_READY; }
/* The native scene pass, with our hook in place of its call that draws the widget list. */
z72_u32 test_draw(z72_u32 root,z72_u32 abort_draw) { return (draw_hook ? draw_hook : (z72_u32 (*)(z72_u32,z72_u32))0x104847c3u)(root,abort_draw); }
'''
LAYOUT = r'''#include "../plugins/portrait_display/layout.c"
u32 test_place(struct z72_lcd_box *box) { return relocate_live(box); }
'''


def apart(a, b): return a[0] + a[2] <= b[0] or b[0] + b[2] <= a[0] or a[1] + a[3] <= b[1] or b[1] + b[3] <= a[1]
def picture_size(icon): return WIDE_SIZE if icon >= WIDE else (ICON_SIZE, ICON_SIZE)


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
                            *(f'--undefined={n}' for n in ('test_place', 'right', 'left', 'movie', 'orientation', 'z72_photo_status_invalidate', 'test_draw')),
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
        self.canvas, self.screens = {LCD: {}, EVF: {}}, {LCD: {}, EVF: {}}
        self.redraws = self.submits = 0
        self.busy, self.page, self.random = 0, 1, random.Random(order)
        self.aborts = lambda: False  # Whether the camera stops drawing after a widget.
        self.indicator = self.indicator_painted = False
        self.objects = [self.symbols['sprites'] + SPRITE_BYTES * i for i in range(LAYOUTS * ICONS)]
        self.native = {
            0x106355a1: lambda r: self.busy, 0x1062e289: lambda r: 0, 0x10631947: lambda r: EVF, 0x1052336b: lambda r: 1,
            0x10528e91: lambda r: 1, 0x1063c7d5: lambda r: self.page, 0x104847c3: lambda r: 1,
            0x1065101b: lambda r: self.poke(r[0] + 0x4c, 0x10650bd1), 0x106361c9: self.change_icon, 0x106361b7: self.show,
            0x10650bd1: self.paint, ABORT | 1: lambda r: self.aborts(), 0x105218bb: self.present, 0x10554cf9: self.redraw}
        uc.hook_add(UC_HOOK_CODE, self._native, begin=0x10000000, end=0x10ffffff)
        self.poke(0xb202ce20, POOL)
        self.uc.mem_write(0xb181b498 + 4, struct.pack('<H', SPRITE_BYTES))
        self.poke(0xb202f728, 0xb1821b1c)
        self.output(LCD)

    def output(self, output):
        self.shown = output
        self.poke(0xb181d3a4, output)
        self.uc.mem_write(0xb181da91, bytes([0 if output == LCD else 2]))

    def _native(self, uc, address, size, user):
        if address == NATIVE_DRAW and NATIVE_DRAW | 1 not in self.native:
            uc.reg_write(UC_ARM_REG_R0, self.root)
            uc.reg_write(UC_ARM_REG_R0 + 1, ABORT | 1)
            uc.reg_write(UC_ARM_REG_PC, self.symbols['test_draw'] | 1)
            return
        regs = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        uc.reg_write(UC_ARM_REG_R0, (self.native[address | 1](regs) or 0) & 0xffffffff)
        back = uc.reg_read(UC_ARM_REG_LR)
        uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) | 0x20)
        uc.reg_write(UC_ARM_REG_PC, back)

    @property
    def root(self): return LCD_ROOT if self.shown == LCD else EVF_ROOT

    def show(self, r): self.poke(r[0] + 0x28, r[1]); self.poke(r[0] + 0x44, 1)
    def change_icon(self, r): self.poke(r[0] + 8, r[1]); self.poke(r[0] + 0x44, 1)

    def box(self, made):
        a, b, c, d = self.peek(made + 0x98), self.peek(made + 0x9c), self.peek(made + 0x10), self.peek(made + 0x14)
        width, height = b - a & 0xffff, (b >> 16) - (a >> 16)
        assert (a, b) == (c, d) and (width, height) in (WIDE_SIZE, (ICON_SIZE, ICON_SIZE))
        return a & 0xffff, a >> 16, width, height

    def paint(self, r):
        """A widget clears its own box, then draws if it is visible."""
        made, output = r[0], self.shown
        canvas, box, number = self.canvas[output], self.box(made), self.objects.index(made)
        assert (self.peek(made), self.peek(made + 0x48), self.peek(made + 0xc)) == (FIRST_ID + number, self.root, 0)
        for spot in [s for s in canvas if not apart((*s, *picture_size(canvas[s])), box)]:
            del canvas[spot]
        if output == EVF and not apart(box, PREVIEW_BOX):
            self.indicator_painted = False
        if self.peek(made + 0x28):
            icon = self.peek(made + 8)
            assert box[2:] == picture_size(icon), (box, icon)
            canvas[box[:2]] = icon

    def present(self, r=None):
        self.submits += 1
        self.screens[self.shown] = dict(self.canvas[self.shown])

    def native_pass(self):
        """The camera draws its own widgets, and ours with them."""
        if self.call('test_draw', self.root, ABORT | 1):
            self.present()

    def redraw(self, r): self.redraws += 1; self.indicator_painted = self.indicator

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

    def preview(self, visible):
        """The live view preview indicator in the bar of the viewfinder. The camera paints it when it appears."""
        self.poke(WIDGETS + 4 * PREVIEW_WIDGET, PREVIEW_DESCRIPTOR)
        self.poke(PREVIEW_DESCRIPTOR + 0x28, 2, PREVIEW_CONTROLS)
        self.uc.mem_write(PREVIEW_CONTROLS + 48 + 1, bytes([visible]))
        self.poke(PREVIEW_CONTROLS + 48 + 0x24, PREVIEW_OBJECT)
        self.poke(PREVIEW_OBJECT + 0x28, visible)
        self.poke(PREVIEW_OBJECT + 0x48, EVF_ROOT)
        if visible != self.indicator:
            self.indicator = self.indicator_painted = visible
            self.native_pass()


def expected(place, right=(), left=0):
    shown = [icon for icon in right if icon][:2 if left else 3]
    x, y = ROW[place]
    picture = {(x + 40 * (2 - i), y): icon for i, icon in enumerate(shown)}
    if left:
        picture[LEFT[place]] = left + (WIDE if place.startswith('evf') else 0)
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
        """Random changes, with a busy display and interrupted drawing in between."""
        for seed in range(40):
            cam, rng = Camera(seed), random.Random(seed)
            stock = preview = 0
            for step in range(25):
                right = [rng.choice((0, 11 + i)) for i in range(FEATURES)]
                left = rng.choice((0, 21, 22))
                output = rng.choice((LCD, LCD, EVF))
                stock, preview = rng.choice((0, 0, 1)), rng.choice((preview, preview, 0, 1))
                if output != cam.shown:
                    cam.output(output)
                cam.stock(stock)
                if output == EVF:
                    cam.preview(bool(preview))
                cam.icons(right, left)
                cam.busy = rng.choice((0, 0, 1))
                cam.aborts = lambda: rng.random() < 0.2
                for _ in range(rng.choice((0, 1, 1, 2))):
                    cam.update()
                    if rng.random() < 0.5:
                        cam.native_pass()
                cam.busy, cam.aborts = 0, lambda: False
                if rng.random() < 0.6:
                    cam.update(4)
                    place = 'aside' if stock else 'lcd'
                    if output == EVF:
                        place = 'evf with preview indicator' if cam.indicator else 'evf'
                    self.assertEqual(cam.screens[output], expected(place, right, left), (seed, step))
                    if output == EVF:
                        self.assertEqual(cam.indicator_painted, cam.indicator, (seed, step))

    def test_switching_never_redraws_the_whole_overlay(self):
        for output in (LCD, EVF):
            for stock in (0, 1):
                for right in ((), (11,), (11, 12)):
                    cam = Camera()
                    cam.output(output)
                    cam.stock(stock)
                    cam.icons(right, 21)  # The first icon installs our drawing.
                    cam.update(20)
                    cam.icons(right)
                    cam.update(5)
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

    def test_icon_makes_room_for_the_preview_indicator(self):
        cam = Camera()
        cam.output(EVF)
        cam.icons((11,), 21)
        cam.update(12)
        self.assertEqual((cam.redraws, cam.screens[EVF]), (0, expected('evf', (11,), 21)))
        cam.preview(True)
        cam.update(4)
        self.assertEqual((cam.redraws, cam.screens[EVF]), (1, expected('evf with preview indicator', (11,), 21)))
        self.assertTrue(cam.indicator_painted)
        for left in (22, 0, 21):  # The indicator stays whole from now on.
            cam.icons((11,), left)
            cam.update(4)
            self.assertEqual((cam.redraws, cam.screens[EVF]), (1, expected('evf with preview indicator', (11,), left)))
        cam.preview(False)
        cam.update(4)
        self.assertEqual((cam.redraws, cam.screens[EVF]), (1, expected('evf', (11,), 21)))

    def test_indicator_stays_whole_when_the_icon_is_cleared_late(self):
        """The display gets busy between hiding our icon and drawing that change. The native pass clears it instead."""
        cam = Camera()
        cam.output(EVF)
        cam.icons((), 21)
        cam.update(12)
        cam.preview(True)
        show = cam.native[0x106361b7]
        cam.native[0x106361b7] = lambda r: show(r) or setattr(cam, 'busy', 1)
        cam.update()
        self.assertEqual(cam.screens[EVF], expected('evf', (), 21))  # Not drawn yet.
        cam.native[0x106361b7] = show
        cam.native_pass()
        cam.busy = 0
        cam.update(4)
        self.assertEqual(cam.screens[EVF], expected('evf with preview indicator', (), 21))
        self.assertTrue(cam.indicator_painted)

    def test_indicator_stays_whole_when_drawing_is_interrupted_twice(self):
        """Our icon is cleared and has moved before a pass gets through. The stock redraw must still follow."""
        cam = Camera()
        cam.output(EVF)
        cam.icons((), 21)
        cam.update(12)
        cam.preview(True)
        cam.aborts = lambda: True  # Painted, but the display wants something else.
        cam.update(2)
        cam.aborts = lambda: False
        cam.update(4)
        self.assertEqual((cam.redraws, cam.screens[EVF]), (1, expected('evf with preview indicator', (), 21)))
        self.assertTrue(cam.indicator_painted)

    def test_only_the_indicator_of_the_viewfinder_counts(self):
        cam = Camera()
        cam.output(EVF)
        cam.icons((), 21)
        cam.preview(True)
        cam.poke(PREVIEW_OBJECT + 0x48, LCD_ROOT)
        cam.update(4)
        self.assertEqual(cam.screens[EVF], expected('evf', (), 21))
        cam.poke(WIDGETS + 4 * PREVIEW_WIDGET, 0x12345671)  # Not a widget: keep the usual place.
        cam.update(4)
        self.assertEqual(cam.screens[EVF], expected('evf', (), 21))

    def test_page_change_paints_the_viewfinder_again(self):
        cam = Camera()
        cam.output(EVF)
        cam.icons((11,), 21)
        cam.update(12)
        cam.canvas[EVF].clear()  # DISP rebuilds the stock layer.
        cam.screens[EVF].clear()
        cam.page = 2
        cam.update()
        self.assertEqual(cam.screens[EVF], expected('evf', (11,), 21))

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
    # The bar above the viewfinder picture, measured in photos of the viewfinder and in the drawing in Nikon's manual.
    # The focal length has room for 1000.5mm, the release mode for the wide CH+.
    BAR = {'battery': (81, 14, 59, 27), 'plug or grip slot': (140, 14, 18, 27), 'vibration reduction': (246, 14, 37, 32),
           'focal length': (283, 14, 100, 32), 'flash': (403, 10, 31, 36), 'release mode': (470, 10, 90, 42)}
    BAR_HEIGHT = 54

    def test_left_place_is_free(self):
        for name, box in self.STOCK.items():
            self.assertTrue(apart((*LEFT['lcd'], ICON_SIZE, ICON_SIZE), box), name)

    def test_left_place_is_free_in_portrait(self):
        cam = Camera()

        def move(box):
            cam.poke(BOX, *box)
            self.assertNotEqual(cam.call('test_place', BOX), 0, box)
            return struct.unpack('<4i', cam.uc.mem_read(BOX, 16))
        icon = move((*LEFT['lcd'], ICON_SIZE, ICON_SIZE))
        self.assertTrue(0 <= icon[0] and icon[0] + icon[2] <= 480 and 0 <= icon[1] and icon[1] + icon[3] <= 720)
        self.assertEqual(icon[2:], (ICON_SIZE, ICON_SIZE))
        for name, box in self.STOCK.items():
            moved = move(box)
            self.assertTrue(apart(icon, moved), (name, icon, moved))

    def test_places_in_the_bar_of_the_viewfinder_are_free(self):
        usual, aside = ((*LEFT[place], *WIDE_SIZE) for place in ('evf', 'evf with preview indicator'))
        for name, box in self.BAR.items():
            self.assertTrue(apart(usual, box) and apart(aside, box), name)
        for x, y, width, height in (usual, aside):
            self.assertTrue(x >= 0 and y >= 0 and y + height <= self.BAR_HEIGHT)
        self.assertEqual((apart(usual, PREVIEW_BOX), apart(aside, PREVIEW_BOX)), (False, True))


if __name__ == '__main__':
    unittest.main()
