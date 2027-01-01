# SPDX-License-Identifier: MIT
"""Execute the compiled live view part of Screen capture on ARM.

With the digital teleconverter on, the display enlarges the middle of each
frame. The screenshot has to show the same part, or the focus boxes and the
picture do not match. Run with Python + Unicorn and clang/lld on PATH. No
firmware bytes: frames are synthetic memory at the documented addresses.
"""
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_A15)

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / 'extensions/sdk'
BASE, STACK, STOP = 0x20000000, 0x30000000, 0x31000000
FRAMES, OUT, PAGE_TABLE = 0xdc000000, 0x40000000, 0xb2b74000
FIRST = {0: 0xb1d697dc + 0xf8, 2: 0xb1d6ad3c + 0xf8}  # first frame description of each display
WIDTH, HEIGHT, UNIT = 720, 480, 4096
WRAPPER = r'''#include "../plugins/screenshots/viewport.c"
static struct shot_frame info;
static struct zoom_plan plan;
static struct shot_display display;  /* Photo mode. */
u32 zoomed;  /* Display that is enlarged. */
static const struct zoom_plan *zoom_boxes(u32 output) { return zoomed && output==zoomed ? &plan : 0; }
static const struct z72_services services={.zoom_boxes=zoom_boxes};
const struct z72_services *const z72_services=&services;
int screenshots_can_write(int gui_only) { (void)gui_only; return 1; }
void test_plan(u32 output,u32 scale,int x,int y) { zoomed=output; plan.scale=scale; plan.x=x; plan.y=y; }
u32 test_frame(u32 route,u32 frame) { return (u32)screenshots_frame_info(route,frame,&info); }
u32 test_compose(unsigned char *out,const unsigned char *planes) { return (u32)compose_live(out,planes,&info,&display); }
'''
# Whole frame, its place, and for each factor: size and corner of the part the
# display shows, its place, numerator and denominator. From a camera log.
LCD = dict(route=0, output=1, pitch=1024, rows=704, size=(1024, 682), place=(0, 0, 1024, 682), steps={
    '1.4x': ((736, 496), (144, 92), (6, 0), 11, 8), '2.0x': ((512, 340), (256, 170), (0, 0), 2, 1)})
EVF = dict(route=2, output=4, pitch=1280, rows=864, size=(1280, 852), place=(0, 54, 1280, 906), steps={
    '1.4x': ((928, 616), (176, 118), (2, 56), 11, 8), '2.0x': ((640, 426), (320, 213), (0, 54), 2, 1)})


class Camera:
    @classmethod
    def build(cls):
        flags = ['--target=armv7a-none-eabi', '-mcpu=cortex-a9', '-mfpu=neon', '-mthumb', '-mfloat-abi=soft', '-Os', '-std=c11', '-ffreestanding',
                 '-fno-builtin', '-fno-stack-protector', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-ffunction-sections', '-fdata-sections',
                 *(f'-I{path}' for path in sorted(SDK.iterdir()) if path.is_dir())]
        names = ('test_plan', 'test_frame', 'test_compose')
        with tempfile.TemporaryDirectory() as folder:
            source, out, elf = (Path(folder, 'test' + end) for end in ('.c', '.o', '.elf'))
            source.write_text(WRAPPER)
            subprocess.run(['clang', *flags, '-iquote', str(ROOT / 'extensions/tools'), '-c', str(source), '-o', str(out)], check=True)
            subprocess.run(['ld.lld', '--gc-sections', f'--image-base={BASE:#x}', '--entry=0', '--no-dynamic-linker',
                            *(f'--undefined={name}' for name in names), str(out), '-o', str(elf)], check=True)
            data = elf.read_bytes()
            table = subprocess.run(['llvm-nm', str(elf)], check=True, capture_output=True, text=True).stdout
        cls.symbols = {line.split()[2]: int(line.split()[0], 16) for line in table.splitlines() if len(line.split()) == 3}
        start, size, count = struct.unpack_from('<I', data, 28)[0], *struct.unpack_from('<HH', data, 42)
        cls.image = [(struct.unpack_from('<8I', data, start + i * size)) for i in range(count)]
        cls.image = [(s[2], data[s[1]:s[1] + s[4]]) for s in cls.image if s[0] == 1]

    def __init__(self, display):
        self.d = display
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        for base, size in ((BASE, 0x100000), (STACK - 0x10000, 0x10000), (STOP, 0x1000), (0xb1d00000, 0x100000), (0xb2b00000, 0x100000),
                           (FRAMES, 0x400000), (OUT, 0x200000)):
            uc.mem_map(base, size)
        for address, data in self.image:
            uc.mem_write(address, data)
        for page in range(FRAMES >> 20, (FRAMES >> 20) + 4):
            uc.mem_write(PAGE_TABLE + 4 * page, struct.pack('<I', page << 20 | 0x14422))
        d, frame = display, bytearray(0x88)
        self.uv = FRAMES + d['pitch'] * d['rows'] + 0x1400
        struct.pack_into('<IHH', frame, 0, 1, 2, d['pitch'])
        struct.pack_into('<5H', frame, 0xc, d['rows'], *d['size'], 0, 0)
        struct.pack_into('<II', frame, 0x18, FRAMES, self.uv)
        struct.pack_into('<4H', frame, 0x70, *d['place'])
        self.frame = FIRST[d['route']]
        uc.mem_write(self.frame, bytes(frame))

    def call(self, name, *args):
        uc = self.uc
        for i, value in enumerate(args):
            uc.reg_write(UC_ARM_REG_R0 + i, value & 0xffffffff)
        uc.reg_write(UC_ARM_REG_SP, STACK - 0x100)
        uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        uc.emu_start(self.symbols[name] | 1, STOP)
        assert uc.reg_read(UC_ARM_REG_PC) == STOP
        return uc.reg_read(UC_ARM_REG_R0)

    def screenshot(self, across):
        """Gray levels of a screenshot of a frame that gets brighter to the right, or downwards."""
        d = self.d
        pitch, rows = d['pitch'], d['rows']
        size = d['size'][0 if across else 1]
        level = lambda at: 20 + min(at, size - 1) * 200 // size
        row = bytes(level(x) for x in range(pitch))
        luma = row * rows if across else b''.join(bytes([level(y)]) * pitch for y in range(rows))
        planes = 0x50000000  # the copy of the frame
        self.uc.mem_map(planes, 0x200000)
        self.uc.mem_write(planes, luma + b'\x80' * (pitch * rows // 2))
        assert self.call('test_frame', d['route'], self.frame) == 1
        assert self.call('test_compose', OUT, planes) == 1
        self.uc.mem_unmap(planes, 0x200000)
        out = self.uc.mem_read(OUT, WIDTH * HEIGHT * 4)
        return (lambda x, y: out[4 * (y * WIDTH + x)]), level


class ScreenCapture(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        Camera.build()

    def compare(self, display, step):
        """Every point has to show what the display shows there."""
        d = display
        left, top, right, bottom = d['place']
        size, corner, start, num, den = step or (d['size'], (0, 0), (left, top), 1, 1)
        for axis in (0, 1):
            cam = Camera(d)
            if step:
                target = (right - left, bottom - top)[axis]
                x, y = (int((start[i] - (left, top)[i] - corner[i] * num / den) * UNIT / (right - left, bottom - top)[i]) for i in (0, 1))
                cam.call('test_plan', d['output'], UNIT * num // den, x, y)
            pixel, level = cam.screenshot(axis == 0)
            count, full, edge = ((WIDTH, right, left), (HEIGHT, bottom, top))[axis]
            seen = 0
            for at in range(0, count, 7):
                point = at * full // count - start[axis]
                if not 0 <= point < size[axis] * num // den:
                    continue  # a narrow black border on the display
                want = level(corner[axis] + point * den // num)
                got = pixel(at, HEIGHT // 2) if axis == 0 else pixel(WIDTH // 2, at)
                self.assertAlmostEqual(got, 298 * (want - 16) >> 8, delta=2, msg=(axis, at))
                seen += 1
            self.assertGreater(seen, count // 8)

    def test_normal_live_view(self):
        for display in (LCD, EVF):
            self.compare(display, None)

    def test_enlarged_live_view(self):
        for display in (LCD, EVF):
            for name, step in display['steps'].items():
                with self.subTest(route=display['route'], step=name):
                    self.compare(display, step)

    def test_the_other_display_is_not_enlarged(self):
        """Only the display with the enlarged picture is cropped."""
        cam = Camera(LCD)
        cam.call('test_plan', EVF['output'], 2 * UNIT, -UNIT // 2, -UNIT // 2)
        pixel, level = cam.screenshot(True)
        self.assertAlmostEqual(pixel(WIDTH - 1, 0), 298 * (level(1022) - 16) >> 8, delta=2)

    def test_odd_plans_leave_the_frame_alone(self):
        for scale, x, y in ((UNIT, 0, 0), (0, 0, 0), (2 * UNIT, 5, 0), (2 * UNIT, 0, 5), (2 * UNIT, -3 * UNIT, 0), (2 * UNIT, 0, -3 * UNIT)):
            cam = Camera(LCD)
            cam.call('test_plan', LCD['output'], scale, x, y)
            pixel, level = cam.screenshot(True)
            self.assertAlmostEqual(pixel(0, 0), 298 * (level(0) - 16) >> 8, delta=2, msg=(scale, x, y))
            self.assertAlmostEqual(pixel(WIDTH - 1, 0), 298 * (level(1022) - 16) >> 8, delta=2, msg=(scale, x, y))


if __name__ == '__main__':
    unittest.main()
