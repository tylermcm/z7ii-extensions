# SPDX-License-Identifier: MIT
"""Execute the compiled preview crop of both processors on ARM.

Run with Python + Unicorn + NumPy and clang/lld on PATH. No firmware bytes:
camera state is synthetic memory at the documented C 1.70 addresses, and the
native JPEG encoder is a Python stand-in that looks at the pictures.
"""
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import numpy as np
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_CP_REG, UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_A15)

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / 'extensions/sdk'
BASE, STACK, STOP, HEAP = 0x20000000, 0x30000000, 0x31000000, 0x32000000

AREA_SQUARE, AREA_WIDE, AREA_2_1, AREA_14, AREA_20 = 2, 5, 6, 8, 9  # aspect.h
FX, WIDE, DX = (8256, 5504), (8256, 4640), (5408, 3600)
IMAGE_AREA = {FX: 0, WIDE: 4, DX: 1}
CROPS = {(FX, AREA_14): (5952, 3968), (FX, AREA_20): (4032, 2688), (WIDE, AREA_14): (5952, 3344),
         (WIDE, AREA_20): (4032, 2264), (DX, AREA_14): (3872, 2576), (DX, AREA_20): (2720, 1808)}
# The pictures inside a file of size L: a 1620 x 1080 and a 640 x 424 JPEG, and a
# 160 x 120 thumbnail with 7 black rows above and below the picture.
SIZES = ((1620, 1080), (640, 424), (160, 120))
SMALL = (160, 120)
THUMB_ROWS = (7, 113)
UNCACHED, CACHED = 0x14422, 0x14426
# Where the camera keeps the encoded pictures, and which of the three it encodes for them.
JPEG, NEF = {0x78: 0, 0x8c: 1, 0xa0: 2}, {0xc8: 0, 0xdc: 1}
FULL_JPEG, RGB = 0x38, 0xf0

STUBS = r'''#include "../plugins/photo_xpan/preview_crop.h"
#include "../plugins/date_stamp/stamp.h"
uint32_t area,grain_settings,owner,entry,job_count,jobs[8]; struct stamp_style style;
static int stamp(struct stamp_style *out) { *out=style; return style.enabled; }
#ifdef Z72_ISP_SLAVE_SERVICE
uint32_t z72_film_slave_preview_settings(void);
uint32_t z72_film_slave_preview_settings(void) { return grain_settings; }
uint32_t z72_xpan_slave_crop_area(void) { return area; }
int z72_stamp_slave_snapshot(struct stamp_style *out) { return stamp(out); }
#else
#include "inline_call.h"
#include "work_buffer.h"
/* The private memory of the module. Pool 9 stands for it. */
int z72_buffer_acquire(struct z72_buffer *buffer,z72_u32 bytes,z72_u32 flags)
{
    if (buffer->data || buffer->owner) return 0;
    buffer->data=((unsigned char *(*)(z72_u32,z72_u32))0x1034fe31u)(bytes,flags==Z72_LOCAL_ONLY ? 9u : 0);
    return buffer->data!=0;
}
void z72_buffer_release(struct z72_buffer *buffer) { ((void (*)(void *))0x1034fe7fu)(buffer->data); buffer->data=0; }
uint32_t z72_xpan_capture_area(void);
uint32_t full_master_grain_settings(void);
uint32_t full_master_grain_settings(void) { return grain_settings; }
uint32_t z72_xpan_capture_area(void) { return area; }
int z72_stamp_master_snapshot(struct stamp_style *out) { return stamp(out); }
uint32_t hook,rgb_hook,encode_hook;
int z72_feature_registered(z72_u32 index) { (void)index; return 1; }  /* every module is on */
enum z72_inline_result z72_inline_entry_install(const struct z72_inline_site *site,z72_u32 target)
{ (void)site; hook=target; return Z72_INLINE_READY; }
enum z72_inline_result z72_inline_replace_install(const struct z72_inline_site *site,z72_u32 target)
{ (void)site; rgb_hook=target; return Z72_INLINE_READY; }
enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *site,z72_u32 target)
{ (void)site; encode_hook=target; return Z72_INLINE_READY; }
#endif
/* The camera's own step: it encodes one picture after the other, with the owner in r4. */
uint32_t camera_action(uint32_t request);
uint32_t camera_action(uint32_t request)
{
    for (uint32_t i=0;i<job_count;++i) {
        register uint32_t r0 __asm__("r0")=jobs[i];
        __asm__ volatile("push {r4,r5}\n mov r4,%1\n blx %2\n pop {r4,r5}" : "+r"(r0)
                         : "r"(owner),"r"(entry) : "r1","r2","r3","r12","lr","cc","memory");
    }
    return request ? 0x1234 : 0;
}
'''


class Processor:
    """One processor: its compiled module, addresses and memory."""

    def __init__(self, name, *defines, cpu, table, planes, memory, contexts, native, encoder, saves_jpeg, copy, stamp_copy, alloc, free,
                 rgb):
        self.name, self.defines, self.cpu, self.table = name, defines, cpu, table
        self.planes, self.memory, self.contexts, self.native, self.encoder = planes, memory, contexts, native, encoder
        self.saves_jpeg, self.copy, self.stamp_copy, self.alloc, self.free, self.rgb = (saves_jpeg, copy, stamp_copy, alloc, free,
                                                                                       rgb)

    def build(self):
        flags = ['--target=arm-none-eabi', '-mcpu=' + self.cpu, '-mthumb', '-mfloat-abi=soft', '-Os', '-ffreestanding',
                 '-fno-builtin', '-fno-stack-protector', '-Wall', '-Wextra', '-Werror', '-DZ72_PHOTO_XPAN', '-DZ72_DATE_STAMP',
                 *('-D' + d for d in self.defines), '-I' + str(SDK), *(f'-I{p}' for p in sorted(SDK.iterdir()) if p.is_dir())]
        names = ['photo_xpan/preview_crop.c', 'photo_xpan/preview_enlarge.c', 'live_lut/jpeg_preview.c', 'date_stamp/render.c']
        if not self.defines:
            names.append('date_stamp/preview.c')
        with tempfile.TemporaryDirectory() as folder:
            stubs = Path(folder, 'stubs.c')
            stubs.write_text(STUBS)
            Path(folder, 'feature_registry.h').write_text('enum { Z72_FEATURE_COUNT=3 };\n')
            Path(folder, 'module_ids.h').write_text('enum { Z72_INDEX_photo_crop, Z72_INDEX_date_stamp, Z72_INDEX_skin_softening };\n')
            objects = []
            for source in (stubs, *(ROOT / 'extensions/plugins' / name for name in names)):
                objects.append(str(Path(folder, f'{len(objects)}.o')))
                subprocess.run(['clang', *flags, '-I' + folder, '-iquote', str(ROOT / 'extensions/tools'), '-c', str(source),
                                '-o', objects[-1]], check=True)
            elf = Path(folder, 'test.elf')
            subprocess.run(['ld.lld', '-Ttext', hex(BASE), '-e', 'area', '-z', 'max-page-size=4096', *objects, '-o', str(elf)],
                           check=True)
            data = elf.read_bytes()
        offset = struct.unpack_from('<I', data, 0x20)[0]
        size, count = struct.unpack_from('<HH', data, 0x2e)
        sections = [struct.unpack_from('<10I', data, offset + i * size) for i in range(count)]
        self.image, self.symbols = [], {}
        for s in sections:
            if s[2] & 2 and s[1] != 8 and s[5]:
                self.image.append((s[3], data[s[4]:s[4] + s[5]]))
            if s[1] == 2:
                names = data[sections[s[6]][4]:]
                for at in range(s[4], s[4] + s[5], 16):
                    name, value = struct.unpack_from('<II', data, at)
                    self.symbols[names[name:names.index(b'\0', name)].decode()] = value


MAIN = Processor('main', cpu='cortex-a9', table=0xb2b74000, planes=0xb6000000, memory=(0xb1000000, 0x6000000),
                 contexts=0xb2a00000, native=0x102c807a, encoder=0x102b3362, saves_jpeg=0x103ad5c0, copy=0x10360fac,
                 stamp_copy=0x10360fac, alloc=0x1034fe30, free=0x1034fe7e, rgb=0x102c527a)
COMPANION = Processor('companion', 'Z72_ISP_SLAVE_SERVICE', 'Z72_STAMP_SLAVE', cpu='cortex-a7', table=0xc18e4000,
                      planes=0xc8000000, memory=(0xc1000000, 0x8000000), contexts=0xc2000000, native=0x1012e28e,
                      encoder=0x1011600e, saves_jpeg=0x10135ac0, copy=0x10167704, stamp_copy=0x101675b8, alloc=0x10069db8,
                      free=0x10069e06, rgb=0x1012d4ac)
PROCESSORS = (MAIN, COMPANION)


def setUpModule():
    for processor in PROCESSORS:
        processor.build()


def picture(size, seed=1):
    """A smooth picture whose brightness and color tell the place in the frame."""
    w, h = size
    x, y = np.arange(w)[None, :], np.arange(h)[:, None]
    luma = 20 + 100 * x / w + 60 * y / h + 25 * np.sin(x * 23 / w + seed) * np.cos(y * 17 / h)
    pairs = np.arange(w // 2)[None, :]
    chroma = np.empty((h, w))
    chroma[:, 0::2] = 60 + 130 * pairs / (w // 2) + 0 * y
    chroma[:, 1::2] = 200 - 140 * y / h + 0 * pairs
    return np.rint(luma).astype(np.uint8), np.rint(chroma).astype(np.uint8)


def enlarged(plane, source, kept, pair):
    """The same crop in floating point."""
    h, w = plane.shape[0], plane.shape[1] // pair
    grid = plane.reshape(h, w, pair).astype(float)

    def places(n, whole, part):
        at = ((whole - part) / 2 + (np.arange(n) + .5) * part / n) * n / whole - .5
        return np.floor(at).astype(int), at - np.floor(at)
    (x, fx), (y, fy) = places(w, source[0], kept[0]), places(h, source[1], kept[1])
    fx, fy = fx[None, :, None], fy[:, None, None]
    rows = grid[:, x] * (1 - fx) + grid[:, x + 1] * fx
    return (rows[y] * (1 - fy) + rows[y + 1] * fy).reshape(h, w * pair)


def fitted(width, source):
    """Rows of a picture that wide."""
    return (width * source[1] + source[0]) // source[0] & ~1


def place(crop, source, w, h):
    """Where a crop of a w x h picture starts and its size, in the steps the encoder can take."""
    kept = [(n * c * 2 + s) // (2 * s) & ~(step - 1) for n, c, s, step in zip((w, h), crop, source, (4, 8))]
    return (w - kept[0]) // 2 & ~1, (h - kept[1]) // 2, *kept


class Photo:
    """One photo while its previews are encoded."""

    def __init__(self, processor, source=FX, area=AREA_14, sizes=SIZES, jpeg=None, raw=True, memory=UNCACHED):
        """jpeg: size of the full JPEG that was saved before, or None without one."""
        self.p, self.sizes, self.jpeg, self.alloc_fails = processor, sizes, jpeg, False
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        for start, length in ((BASE, 0x200000), (STACK - 0x100000, 0x200000), (STOP, 0x1000), (HEAP, 0x4000000),
                              (0x10000000, 0x1000000), processor.memory, (processor.planes + 0x1000000, 0x1000000)):
            uc.mem_map(start, length)
        for address, data in processor.image:
            uc.mem_write(address, data)
        uc.reg_write(UC_ARM_REG_CP_REG, (15, 0, 0, 2, 0, 0, 0, processor.table | 0x4a))
        self.request, self.owner, self.settings, self.output, self.set_ = (processor.contexts + n * 0x4000 for n in range(5))
        self.poke(self.request + 12, self.owner)
        self.poke(self.owner + 0x418, self.set_)
        self.poke(self.owner + 0x41c, self.output)
        self.poke(self.owner + 0x4f4, self.settings)
        uc.mem_write(self.settings + 0x200, bytes([IMAGE_AREA[source]]))
        uc.mem_write(self.settings + 0x2855, bytes([0]))
        uc.mem_write(self.settings + 0x2864, struct.pack('<H5B', 2026, 12, 26, 13, 14, 15))
        self.poke(self.set_ + 8, 1, 1, 1)
        self.planes, self.before, at = [], [], processor.planes + 0x1000000
        for i, (w, h) in enumerate(sizes):
            pitch = (w + 63 & ~63) + (0 if memory == CACHED else 12)  # cached rows start on a cache line
            y, uv = at, at + (pitch * h + 63 & ~63)
            at = uv + (pitch * h + 63 & ~63)
            self.descriptor(self.set_ + 0x14 + 0x1c * i, w, h, pitch, y, uv)
            self.planes.append((y, uv, pitch))
            for address, pixels in zip((y, uv), self.scene(i, source)):
                padded = np.full((h, pitch), 0x5a, np.uint8)
                padded[:, :w] = pixels
                uc.mem_write(address, padded.tobytes())
            self.before.append(self.shown(i))
        for page in range(processor.planes >> 20, at + 0xfffff >> 20):
            self.poke(processor.table + 4 * page, page << 20 | memory)
        if jpeg:
            self.size(FULL_JPEG, *jpeg)
        self.jobs = [(offset, i) for files, used in ((JPEG, jpeg), (NEF, raw)) if used
                     for offset, i in files.items() if i < len(sizes)]
        self.requests = {}
        for n, (offset, i) in enumerate(self.jobs):
            job, result = self.request + 0x100 + 0x100 * n, self.request + 0x180 + 0x100 * n
            self.poke(job, self.set_ + 0x14 + 0x1c * i, self.output + offset)
            self.poke(job + 0x2c, result)
            self.size(offset, *sizes[i])
            self.requests[job] = (offset, i, result)
        for name, value in (('area', area), ('owner', self.owner), ('job_count', len(self.jobs)),
                            ('entry', processor.symbols['encode_preview_entry'] | 1)):
            self.poke(processor.symbols[name], value)
        self.poke(processor.symbols['jobs'], *self.requests)
        self.heap, self.success, self.on_encode = HEAP + 8, 1, None
        self.asked, self.blocks, self.freed, self.encoded, self.started = [], [], [], [], []
        self.natives = {processor.encoder: self.encode, processor.saves_jpeg: self.saves, processor.copy: self.copy,
                        processor.stamp_copy: self.copy, processor.alloc: self.alloc, processor.free: self.free,
                        processor.rgb: self.rgb}
        uc.hook_add(UC_HOOK_CODE, self.native, begin=0x10000000, end=0x10ffffff)
        if processor is MAIN:
            for name in ('z72_stamp_master_preview_install', 'z72_xpan_rgb_preview_install', 'z72_film_master_preview_install'):
                assert self.call(name) == 1
            self.action, self.rgb_action = self.word('hook'), self.word('rgb_hook')
            assert self.word('encode_hook') == self.word('entry')
        else:
            self.action, self.rgb_action = processor.symbols['preview'], processor.symbols['rgb_preview']

    # Memory
    def poke(self, address, *words): self.uc.mem_write(address, struct.pack(f'<{len(words)}I', *words))
    def peek(self, address, count=1): return struct.unpack(f'<{count}I', self.uc.mem_read(address, 4 * count))
    def word(self, name): return self.peek(self.p.symbols[name])[0]

    def size(self, offset, *wh):
        """Set or read the size of an encoded picture."""
        if wh:
            self.uc.mem_write(self.output + offset, struct.pack('<HHHHII', 7, *wh, 0, 0, 0xb7000000))
        return struct.unpack('<HH', self.uc.mem_read(self.output + offset + 2, 4))

    def descriptor(self, address, w, h, pitch, y, uv):
        self.uc.mem_write(address, struct.pack('<BBHHHHHHHIII', 1, 0, pitch, pitch, 0, 0, w, h, 0, 0, y, uv))

    def scene(self, i, source):
        w, h = self.sizes[i]
        rows = fitted(w, source)
        if h - rows <= h // 32:
            return picture((w, h))
        luma, chroma = np.full((h, w), 16, np.uint8), np.full((h, w), 128, np.uint8)
        top = (h - rows) // 2
        luma[top:top + rows], chroma[top:top + rows] = picture((w, rows))
        return luma, chroma

    def shown(self, i):
        """The whole planes, with the unused end of each row."""
        h, (y, uv, pitch) = self.sizes[i][1], self.planes[i]
        return [np.frombuffer(bytes(self.uc.mem_read(a, pitch * h)), np.uint8).reshape(h, pitch) for a in (y, uv)]

    # The camera
    def native(self, uc, address, size, user):
        regs = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        back, sp = uc.reg_read(UC_ARM_REG_LR), uc.reg_read(UC_ARM_REG_SP)
        saved = ()  # the hooks have replayed the first instructions
        if self.p is MAIN and address == self.p.native:
            saved = (UC_ARM_REG_R4,)
        if self.p is MAIN and address == self.p.rgb:
            assert uc.reg_read(UC_ARM_REG_R4) == self.owner
            saved = (UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6)
        if saved:
            *old, back = self.peek(sp, len(saved) + 1)
            for register, value in zip(saved, old):
                uc.reg_write(register, value)
            uc.reg_write(UC_ARM_REG_SP, sp + 4 * len(saved) + 4)
        if address == self.p.native:
            assert regs[0] == self.request
            self.started.append([self.shown(i) for i in range(len(self.sizes))])
            uc.reg_write(UC_ARM_REG_LR, back)
            uc.reg_write(UC_ARM_REG_PC, self.p.symbols['camera_action'] | 1)
            return
        uc.reg_write(UC_ARM_REG_R0, self.natives[address](*regs) & 0xffffffff)
        uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) | 0x20)
        uc.reg_write(UC_ARM_REG_PC, back)

    def encode(self, request, *_):
        offset, i, result = self.requests[request]
        kind, _, py, puv, _, _, w, h, _, _, y, uv = struct.unpack('<BBHHHHHHHIII', self.uc.mem_read(self.peek(request)[0], 28))
        assert (kind, py, puv, y, uv) == (1, self.planes[i][2], self.planes[i][2], *self.planes[i][:2])
        self.encoded.append((offset, i, (w, h), self.shown(i)))
        self.poke(result, self.success)
        if self.on_encode:
            self.on_encode()
        return self.success

    def saves(self, settings, *_):
        assert settings == self.settings + 0x200
        return bool(self.jpeg)

    def copy(self, to, source, count, _):
        self.uc.mem_write(to, bytes(self.uc.mem_read(source, count)))
        return to

    def alloc(self, count, pool, *_):
        self.asked.append((count, pool))
        if self.alloc_fails:
            return 0
        block, self.heap = self.heap, self.heap + (count + 7 & ~7)
        self.blocks.append(block)
        return block

    def free(self, block, *_):
        self.freed.append(block)
        return 0

    def rgb(self, request, *_):
        assert request == self.request
        self.uc.mem_write(self.thumb, self.thumb_pixels.tobytes())
        self.uc.mem_write(self.output + RGB, struct.pack('<5H', 480, 0, 0, 160, 120))
        self.poke(self.output + 0x2c, 1)
        self.poke(self.output + 0x100, self.thumb)
        return 0x77

    def call(self, name, *args):
        address = self.p.symbols.get(name, name)
        for i, value in enumerate(args):
            self.uc.reg_write(UC_ARM_REG_R0 + i, value)
        self.uc.reg_write(UC_ARM_REG_SP, STACK)
        self.uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        self.uc.emu_start(address | 1, STOP)
        assert self.uc.reg_read(UC_ARM_REG_PC) == STOP
        assert self.uc.reg_read(UC_ARM_REG_SP) == STACK
        return self.uc.reg_read(UC_ARM_REG_R0)

    def take(self):
        self.returned = self.call(self.action, self.request)
        return self


class Previews:
    processor = None

    def photo(self, **options): return Photo(self.processor, **options)

    def style(self, photo):
        style = bytearray(48)
        style[0:3] = bytes([1, ord('/'), 3])  # year/month
        style[32:43] = bytes([6, 4, 255, 100, 100, 0, 0, 1, 235, 128, 128])
        photo.uc.mem_write(photo.p.symbols['style'], bytes(style[:43]))

    def wanted(self, photo, i, source, area, plane):
        """The preview as it should look, and its rows without the black bars."""
        w, h = photo.sizes[i]
        rows = fitted(w, source)
        top = (h - rows) // 2 if h - rows > h // 32 else 0
        rows = h - 2 * top
        picture = photo.before[i][plane][top:top + rows, :w]
        return enlarged(picture, source, CROPS[source, area], plane + 1), top, top + rows

    def assertCropped(self, photo, source, area, whole=(), off=2.0):
        """The encoder saw the cropped pictures in their usual sizes, and nothing changed for later users."""
        self.assertEqual([(offset, i) for offset, i, _, _ in photo.encoded], photo.jobs)
        self.assertEqual(photo.returned, 0x1234)
        for offset, i, size, shown in photo.encoded:
            self.assertEqual((size, photo.size(offset)), (photo.sizes[i],) * 2)
            if offset in whole:
                self.assertSame(shown, photo.before[i])
                continue
            for plane in (0, 1):
                seen, old, w = shown[plane], photo.before[i][plane], size[0]
                wanted, top, end = self.wanted(photo, i, source, area, plane)
                self.assertLessEqual(np.abs(seen[top:end, :w] - wanted).max(), off, (hex(offset), plane))
                self.assertTrue((seen[:top] == old[:top]).all() and (seen[end:] == old[end:]).all())
                self.assertTrue((seen[:, w:] == old[:, w:]).all())  # row ends belong to nobody
        self.assertRestored(photo)

    def assertSame(self, seen, old):
        for a, b in zip(seen, old):
            self.assertTrue((a == b).all())

    def assertRestored(self, photo):
        for i in range(len(photo.sizes)):
            self.assertSame(photo.shown(i), photo.before[i])
        self.assertEqual(sorted(photo.freed), photo.blocks)
        for request, (offset, i, _) in photo.requests.items():
            self.assertEqual(photo.peek(request)[0], photo.set_ + 0x14 + 0x1c * i)

    def assertUntouched(self, photo):
        self.assertCropped(photo, None, None, whole=(*JPEG, *NEF))

    def test_raw_only_photo(self):
        for area in (AREA_14, AREA_20):
            photo = self.photo(area=area).take()
            self.assertEqual([offset for offset, *_ in photo.encoded], [0xc8, 0xdc])
            self.assertCropped(photo, FX, area)

    def test_raw_and_jpeg(self):
        """Both files get the same crop although they share the pictures."""
        for area in (AREA_14, AREA_20):
            photo = self.photo(area=area, jpeg=CROPS[FX, area], sizes=(SIZES[1], SIZES[1], SMALL)).take()
            self.assertEqual(len(photo.encoded), 5)
            self.assertCropped(photo, FX, area)

    def test_jpeg_only(self):
        self.assertCropped(self.photo(area=AREA_20, jpeg=CROPS[FX, AREA_20], raw=False).take(), FX, AREA_20)

    def test_full_jpeg_not_encoded_yet(self):
        for size in ((0, 0), FX):
            photo = self.photo(jpeg=size, raw=False, sizes=(SMALL,) * 3).take()
            self.assertCropped(photo, FX, AREA_14)

    def test_smaller_jpegs_stay_whole(self):
        """The camera crops only size L. The RAW file is cropped anyway."""
        for source, size in ((FX, (6192, 4128)), (FX, (4128, 2752)), (DX, (4048, 2696)), (WIDE, (6192, 3480))):
            photo = self.photo(source=source, area=AREA_20, jpeg=size, sizes=(SMALL,) * 3).take()
            self.assertCropped(photo, source, AREA_20, whole=JPEG)

    def test_other_image_areas(self):
        for source, middle in ((WIDE, (640, 360)), (WIDE, (640, 424)), (DX, (640, 424))):
            for area in (AREA_14, AREA_20):
                photo = self.photo(source=source, area=area, jpeg=CROPS[source, area], sizes=(middle, SMALL, SMALL)).take()
                self.assertCropped(photo, source, area)

    def test_cached_planes_reach_the_encoder(self):
        """Every line that changes must be written back before others read it."""
        photo = self.photo(area=AREA_20, memory=CACHED, sizes=(SMALL,))
        cleaned = [set(), set()]  # before and after the encoder
        dropped = set()  # before the first copy

        def watch(uc, address, size, user):
            code = struct.unpack('<HH', uc.mem_read(address, 4))
            if code[0] != 0xee07 or code[1] & 0xfff not in (0xf3a, 0xf36):
                return
            line = uc.reg_read(UC_ARM_REG_R0 + (code[1] >> 12)) & ~31
            if code[1] & 0xfff == 0xf3a:  # mcr p15,0,Rt,c7,c10,1
                cleaned[len(photo.encoded)].add(line)
            elif not cleaned[0]:  # mcr p15,0,Rt,c7,c6,1
                dropped.add(line)
        photo.uc.hook_add(UC_HOOK_CODE, watch, begin=BASE, end=BASE + 0x200000)
        self.assertCropped(photo.take(), FX, AREA_20)

        y, uv, pitch = photo.planes[0]
        for base in (y, uv):
            def lines(first, last):
                return {a & ~31 for row in range(first, last) for a in range(base + row * pitch, base + row * pitch + 160)}
            self.assertLessEqual(lines(*THUMB_ROWS), cleaned[0])
            self.assertLessEqual(lines(0, 120), cleaned[1])
            self.assertLessEqual(lines(0, 120), dropped)  # the camera wrote them by DMA

    def assertDated(self, photo, i, shown, area, whole=False):
        """The preview as expected, apart from a date near its lower right corner."""
        w, h = photo.sizes[i]
        crop, top, end = (photo.before[i][0][:h, :w], 0, h) if whole else self.wanted(photo, i, FX, area, 0)
        seen = shown[0][top:end, :w].astype(int)
        changed = np.abs(seen - crop) > 3
        ys, xs = np.nonzero(changed)
        self.assertGreater(changed.sum(), w * h // 900)
        self.assertGreater(ys.min(), h * .7)
        self.assertGreater(xs.min(), w * .55)

    def test_date_is_drawn_on_the_cropped_picture(self):
        for memory in (UNCACHED, CACHED):
            photo = self.photo(area=AREA_20, jpeg=CROPS[FX, AREA_20], memory=memory)
            self.style(photo)
            photo.take()
            self.assertEqual(len(photo.encoded), 5)
            for i, planes in enumerate(photo.started[0]):  # not on the whole picture
                self.assertSame(planes, photo.before[i])
            for offset, i, (w, h), shown in photo.encoded:
                crop, top, end = self.wanted(photo, i, FX, AREA_20, 0)
                seen = shown[0][top:end, :w].astype(int)
                changed = np.abs(seen - crop) > 3
                ys, xs = np.nonzero(changed)
                self.assertGreater(changed.sum(), w * h // 900)
                self.assertGreater(ys.min(), h * .8)
                self.assertGreater(xs.min(), w * .55)
                self.assertGreater(seen[changed].max(), 230)
            self.assertRestored(photo)

    def test_date_next_to_a_smaller_jpeg(self):
        """The JPEG previews stay whole; their date must not stay on the pictures the RAW file uses next."""
        photo = self.photo(area=AREA_20, jpeg=(6192, 4128), sizes=(SMALL,) * 3)
        self.style(photo)
        photo.take()
        self.assertEqual(len(photo.encoded), 5)
        for offset, i, size, shown in photo.encoded:
            self.assertDated(photo, i, shown, AREA_20, whole=offset in JPEG)
        self.assertRestored(photo)

    def test_date_returns_after_a_photo_without_memory(self):
        photo = self.photo(area=AREA_20, jpeg=CROPS[FX, AREA_20], sizes=(SMALL,) * 3)
        self.style(photo)
        photo.alloc_fails = True
        photo.take()
        photo.alloc_fails = False
        photo.encoded.clear()
        photo.take()
        self.assertEqual(len(photo.encoded), 5)
        for offset, i, size, shown in photo.encoded:
            self.assertDated(photo, i, shown, AREA_20)

    def test_no_date_without_a_jpeg(self):
        photo = self.photo(sizes=(SMALL, SMALL))
        self.style(photo)
        self.assertCropped(photo.take(), FX, AREA_14)

    def test_date_with_a_viewfinder_area(self):
        """It is on the whole picture before the camera starts, as without a crop."""
        for area in (0, AREA_WIDE):
            photo = self.photo(area=area, jpeg=FX)
            self.style(photo)
            photo.take()
            for i, planes in enumerate(photo.started[0]):
                self.assertTrue((planes[0] != photo.before[i][0]).any())
            self.assertRestored(photo)

    def test_viewfinder_area_makes_a_smaller_preview(self):
        for area, kept in ((AREA_WIDE, (8256, 4640)), (AREA_SQUARE, (5440, 5440)), (AREA_2_1, (8256, 4128))):
            photo = self.photo(area=area, jpeg=FX).take()
            for offset, i, size, shown in photo.encoded:
                self.assertEqual(photo.size(offset), size)
                if i == 2:  # the thumbnail keeps its size
                    self.assertEqual(size, SMALL)
                    self.assertFalse((shown[0] == photo.before[i][0]).all())
                    continue
                left, top, w, h = place(kept, FX, *photo.sizes[i])
                self.assertEqual(size, (w, h))
                for seen, old in zip(shown, photo.before[i]):
                    self.assertTrue((seen[:h, :w] == old[top:top + h, left:left + w]).all())
            self.assertRestored(photo)

    def test_film_grain(self):
        """The grain is drawn first and both are undone."""
        photo = self.photo(area=AREA_14, jpeg=CROPS[FX, AREA_14], sizes=((640, 424), SMALL, SMALL))
        photo.poke(photo.p.symbols['grain_settings'], 3 | 2 << 8 | 16 << 16)
        photo.take()
        for offset, i, size, shown in photo.encoded[:3]:
            wanted, top, end = self.wanted(photo, i, FX, AREA_14, 0)
            noise = shown[0][top:end, :size[0]] - wanted
            self.assertGreater(noise.std(), .1)
            self.assertLess(np.abs(noise).mean(), 3)  # About 16 for a preview of the whole picture.
        photo.encoded = photo.encoded[3:]  # the RAW file has no grain
        photo.jobs = photo.jobs[3:]
        self.assertCropped(photo, FX, AREA_14)

    def test_no_crop_no_change(self):
        for area in (0, 10):
            photo = self.photo(area=area, jpeg=FX, sizes=(SMALL,) * 3)
            self.assertUntouched(photo.take())
            self.assertEqual(photo.asked, [])

    def test_image_area_without_a_teleconverter(self):
        photo = self.photo(jpeg=(5504, 5504), sizes=(SMALL,) * 3)
        photo.uc.mem_write(photo.settings + 0x200, b'\x08')  # 1:1
        self.assertUntouched(photo.take())

    def test_every_picture_is_cropped(self):
        """Also after one that had to be left alone."""
        photo = self.photo(sizes=(SMALL,))
        for fails in (False, False, True, False):
            photo.alloc_fails = fails
            photo.encoded.clear()
            photo.take()
            if fails:
                self.assertUntouched(photo)
            else:
                self.assertCropped(photo, FX, AREA_14)

    def test_no_memory(self):
        photo = self.photo(sizes=(SMALL,))
        photo.alloc_fails = True
        self.assertUntouched(photo.take())
        self.assertEqual(photo.asked, [(2 * 160 * 121, pool) for pool in ((9,) if photo.p is MAIN else (0, 1))])

    def test_encoder_failure(self):
        photo = self.photo(sizes=(SMALL,))
        photo.success = 0
        self.assertCropped(photo.take(), FX, AREA_14)

    def test_unexpected_planes_are_left_alone(self):
        def poke(offset, form, value):
            return lambda photo: photo.uc.mem_write(photo.set_ + 0x14 + offset, struct.pack(form, value))
        changes = {'format': poke(0, 'B', 2), 'offset': poke(0xe, '<H', 4), 'extra': poke(0x10, '<I', 1),
                   'width': poke(0xa, '<H', 2048), 'odd width': poke(0xa, '<H', 159), 'height': poke(0xc, '<H', 5504),
                   'no height': poke(0xc, '<H', 0), 'pitch': poke(2, '<H', 128), 'chroma pitch': poke(4, '<H', 4000),
                   'odd pitch': poke(2, '<H', 206), 'address': lambda p: poke(0x14, '<I', p.planes[0][0] + 4)(p),
                   'low address': poke(0x14, '<I', 0x1000000), 'high address': poke(0x18, '<I', 0xffffffc0),
                   'same plane': lambda p: poke(0x18, '<I', p.planes[0][0])(p),
                   'mapping': lambda p: p.poke(p.p.table + (p.planes[0][0] >> 20) * 4, 0),
                   'other size': lambda p: p.size(0xc8, 640, 424),
                   'page table': lambda p: p.uc.reg_write(UC_ARM_REG_CP_REG, (15, 0, 0, 2, 0, 0, 0, 0x4000)),
                   'settings': lambda p: p.poke(p.owner + 0x4f4, 0), 'previews': lambda p: p.poke(p.owner + 0x418, 3),
                   'output': lambda p: p.poke(p.owner + 0x41c, 3), 'flags': lambda p: p.poke(p.request + 0x100 + 12, 1),
                   'second picture': lambda p: p.poke(p.request + 0x100 + 40, 1),
                   'destination': lambda p: p.poke(p.request + 0x104, p.output + 0xb4),
                   'source': lambda p: p.poke(p.request + 0x100, p.set_ + 0x30)}
        for name, change in changes.items():
            photo = self.photo(sizes=(SMALL,))
            change(photo)
            seen = []
            photo.natives[photo.p.encoder] = lambda *_: seen.append(photo.shown(0)) or 1
            photo.take()
            self.assertEqual((len(seen), photo.asked), (1, []), name)
            self.assertSame(seen[0], photo.before[0])

    def test_rgb_thumbnail_of_a_raw_file(self):
        for area in (0, AREA_14, AREA_20):
            photo = self.photo(area=area, sizes=(SMALL,))
            photo.thumb = photo.p.planes + 0x1800000
            photo.poke(photo.p.table + 4 * (photo.thumb >> 20), photo.thumb & ~0xfffff | UNCACHED)
            top, end = THUMB_ROWS
            pixels = np.zeros((120, 160, 3), np.uint8)
            pixels[top:end] = np.stack([picture((160, end - top), seed)[0] for seed in (1, 2, 3)], 2)
            photo.thumb_pixels = pixels
            self.assertEqual(photo.call(photo.rgb_action, photo.request), 0x77)
            seen = np.frombuffer(bytes(photo.uc.mem_read(photo.thumb, 480 * 120)), np.uint8).reshape(120, 160, 3)
            if not area:
                self.assertTrue((seen == pixels).all())
                continue
            wanted = np.stack([enlarged(pixels[top:end, :, c], FX, CROPS[FX, area], 1) for c in range(3)], 2)
            self.assertLessEqual(np.abs(seen[top:end] - wanted).max(), 10)  # the nearest pixel
            self.assertFalse(seen[:top].any() or seen[end:].any())
            self.assertEqual(sorted(photo.freed), photo.blocks)


class MainProcessor(Previews, unittest.TestCase):
    processor = MAIN


class Companion(Previews, unittest.TestCase):
    processor = COMPANION


if __name__ == '__main__':
    unittest.main()
