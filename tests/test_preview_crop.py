# SPDX-License-Identifier: MIT
"""Execute the compiled preview crop of both processors on ARM.

Run with Python + Unicorn + NumPy and clang/lld on PATH. No firmware bytes:
camera state is synthetic memory at the documented C 1.70 addresses, and the
native encoders are Python stand-ins. The one for the previews looks at the
pictures.
"""
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import numpy as np
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE, UC_HOOK_MEM_WRITE
from unicorn.arm_const import (UC_ARM_REG_CP_REG, UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_A15)

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / 'extensions/sdk'
BASE, STACK, STOP, HEAP = 0x20000000, 0x30000000, 0x31000000, 0x32000000

AREA_WIDE, AREA_14, AREA_20 = 5, 8, 9  # aspect.h
FX, WIDE, DX = (8256, 5504), (8256, 4640), (5408, 3600)
IMAGE_AREA = {FX: 0, WIDE: 4, DX: 1}
CROPS = {(FX, AREA_14): (5952, 3968), (FX, AREA_20): (4032, 2688), (WIDE, AREA_14): (5952, 3344),
         (WIDE, AREA_20): (4032, 2264), (DX, AREA_14): (3872, 2576), (DX, AREA_20): (2720, 1808)}
MEDIUM = (6192, 4128)  # a JPEG of size M in FX
CROPPED, CONTEXT, SIZE, PLANES, MEMORY, BUSY, NO_AREA, NO_TAG = range(1, 9)
UNKNOWN, OWN_JPEG, PICTURE, LIKE_JPEG = range(4)  # where the size came from
JPEG_STEP, RAW_PREVIEWS, JPEG_PREVIEWS, STEPS = 1, 2, 3, 8
# The pictures inside a NEF of size L: a 1620 x 1080 and a 640 x 424 JPEG, and a
# 160 x 120 thumbnail with 7 black rows above and below the picture.
SIZES = ((1620, 1080), (640, 424), (160, 120))
THUMB_ROWS = (7, 113)
UNCACHED, CACHED = 0x14422, 0x14426

STUBS = r'''#include "../plugins/photo_xpan/preview_crop.h"
#include "../plugins/date_stamp/stamp.h"
uint32_t area,grain_settings; struct stamp_style style;
static int stamp(struct stamp_style *out) { *out=style; return style.enabled; }
#ifdef Z72_STAMP_SLAVE
struct z72_preview_status status;
uint32_t z72_xpan_slave_crop_area(void);
uint32_t z72_xpan_slave_crop_area(void) { return area; }
void __aeabi_memcpy4(void *to,const void *from,uint32_t bytes);
void __aeabi_memcpy4(void *to,const void *from,uint32_t bytes)
{ for (uint32_t i=0;i<bytes/4u;++i) ((volatile uint32_t *)to)[i]=((const uint32_t *)from)[i]; }
struct z72_preview_status *z72_xpan_slave_preview_status(void) { return &status; }
int z72_stamp_slave_snapshot(struct stamp_style *out) { return stamp(out); }
#else
#include "inline_call.h"
struct z72_diagnostic_log;
uint32_t z72_xpan_capture_area(void);
uint32_t z72_xpan_capture_area(void) { return area; }
int z72_stamp_master_snapshot(struct stamp_style *out) { return stamp(out); }
struct z72_preview_status peer_status; uint32_t peer_known,hook,logged; char log_text[8192];
int full_xpan_preview_status(struct z72_preview_status *out);
int full_xpan_preview_status(struct z72_preview_status *out)
{
    for (uint32_t i=0;i<sizeof(*out)/4u;++i) ((volatile uint32_t *)out)[i]=((uint32_t *)&peer_status)[i];
    return (int)peer_known;
}
static void add(const char *text) { while (*text) log_text[logged++]=*text++; }
void z72_diagnostics_text(struct z72_diagnostic_log *log,const char *key,const char *value);
void z72_diagnostics_text(struct z72_diagnostic_log *log,const char *key,const char *value)
{ (void)log; add(key); add("="); add(value); add("\r\n"); }
void z72_diagnostics_u32(struct z72_diagnostic_log *log,const char *key,uint32_t value);
__attribute__((target("hwdiv"))) void z72_diagnostics_u32(struct z72_diagnostic_log *log,const char *key,uint32_t value)
{
    char text[11],*digit=text+10;
    *digit=0;
    do *--digit=(char)('0'+value%10u); while (value/=10u);
    z72_diagnostics_text(log,key,digit);
}
uint32_t full_master_grain_settings(void) { return grain_settings; }
enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *site,z72_u32 target)
{ (void)site; (void)target; return Z72_INLINE_READY; }
enum z72_inline_result z72_inline_entry_install(const struct z72_inline_site *site,z72_u32 target)
{ (void)site; hook=target; return Z72_INLINE_READY; }
#endif
'''


class Processor:
    """One processor: its compiled module, addresses and memory."""

    def __init__(self, name, *defines, cpu, jpeg, jpeg_source, encoder, start, table, planes, memory, contexts, native,
                 saves_jpeg, copy, pools, alloc, free, room, clock=None, slots=()):
        self.name, self.defines, self.cpu, self.start, self.table = name, defines, cpu, start, table
        self.planes, self.memory, self.contexts, self.native, self.saves_jpeg = planes, memory, contexts, native, saves_jpeg
        self.copy, self.pools, self.alloc, self.free, self.room, self.clock = copy, pools, alloc, free, room, clock
        self.jpeg, self.jpeg_source, self.encoder, self.slots = jpeg, jpeg_source, encoder, slots

    def build(self):
        flags = ['--target=arm-none-eabi', '-mcpu=' + self.cpu, '-mthumb', '-mfloat-abi=soft', '-Os', '-ffreestanding',
                 '-fno-builtin', '-fno-stack-protector', '-Wall', '-Wextra', '-Werror', '-DZ72_PHOTO_XPAN', '-DZ72_DATE_STAMP',
                 *('-D' + d for d in self.defines), '-I' + str(SDK), *(f'-I{p}' for p in sorted(SDK.iterdir()) if p.is_dir())]
        plugins = ROOT / 'extensions/plugins'
        with tempfile.TemporaryDirectory() as folder:
            stubs = Path(folder, 'stubs.c')
            stubs.write_text(STUBS)
            Path(folder, 'feature_registry.h').write_text('enum { Z72_FEATURE_COUNT=1 };\n')
            objects = []
            for source in (stubs, plugins / 'photo_xpan/preview_crop.c', plugins / 'date_stamp/preview.c',
                           plugins / 'date_stamp/render.c', plugins / self.jpeg_source):
                objects.append(str(Path(folder, source.stem + '.o')))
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
                    name, value, _, info = struct.unpack_from('<IIIB', data, at)
                    name = names[name:names.index(b'\0', name)].decode()
                    if info >> 4 or name not in self.symbols:  # private names can repeat: preview_crop.c comes first
                        self.symbols[name] = value


MAIN = Processor('main', cpu='cortex-a9', jpeg='master_jpeg', jpeg_source='live_lut/master_grain.c', encoder=0x102b3362,
                 start='z72_stamp_master_preview_install', table=0xb2b74000, planes=0xb6000000,
                 memory=(0xb1000000, 0x6000000),
                 contexts=0xb2a00000, native=0x102c807a, saves_jpeg=0x103ad5c0, copy=0x10360fac, pools=0xb1f7cbac,
                 alloc=0x1034fe30, free=0x1034fe7e, room=0x10104788, clock=0x1062e59c)
COMPANION = Processor('companion', 'Z72_STAMP_SLAVE', 'Z72_SUBJECT_AF_SLAVE', cpu='cortex-a7', jpeg='encode_image',
                      jpeg_source='photo_xpan/jpeg_slave.c', encoder=0x1011600e, start='z72_stamp_slave_preview_install',
                      table=0xc18e4000, planes=0xc8000000, memory=(0xc1000000, 0x8000000), contexts=0xc2000000, native=0x1012e28e, saves_jpeg=0x10135ac0,
                      copy=0x101675b8, pools=0xc167b6b8, room=0x100361ec, alloc=0x10069db8, free=0x10069e06,
                      slots=((0xc1931dc4, 0x1012ec85), (0xc1933fc0, 0x1012e2c9)))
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


class Photo:
    """One photo while its previews are encoded."""

    def __init__(self, processor, source=FX, area=AREA_14, sizes=SIZES, jpeg=False, memory=UNCACHED, ready=(1, 1, 1),
                 main_size=None):
        self.p, self.sizes, self.jpeg, self.alloc_fails = processor, sizes, jpeg, False
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        for start, length in ((BASE, 0x200000), (STACK - 0x100000, 0x200000), (STOP, 0x1000), (HEAP, 0x1000000),
                              (0x10000000, 0x1000000), processor.memory, (processor.planes + 0x1000000, 0x1000000)):
            uc.mem_map(start, length)
        for address, data in processor.image:
            uc.mem_write(address, data)
        uc.reg_write(UC_ARM_REG_CP_REG, (15, 0, 0, 2, 0, 0, 0, processor.table | 0x4a))
        self.request, self.owner, self.settings = (processor.contexts + n for n in (0, 0x1000, 0x2000))
        self.set_, self.main = processor.contexts + 0x8000, processor.contexts + 0x9000
        self.poke(self.request + 12, self.owner)
        self.poke(self.owner + 0x408, self.main)
        self.poke(self.owner + 0x418, self.set_)
        self.poke(self.owner + 0x4f4, self.settings)
        uc.mem_write(self.settings + 0x200, bytes([IMAGE_AREA[source]]))
        uc.mem_write(self.settings + 0x2855, bytes([0]))
        uc.mem_write(self.settings + 0x2864, struct.pack('<H5B', 2026, 12, 26, 13, 14, 15))
        w, h = main_size or source
        self.descriptor(self.main + 0x18, w, h, 8256, processor.planes, processor.planes + 0x3000000)
        self.poke(self.set_ + 8, *ready)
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
        self.end = at
        for page in range(processor.planes >> 20, at + 0xfffff >> 20):
            self.poke(processor.table + 4 * page, page << 20 | memory)
        self.poke(processor.pools, 11)
        self.poke(processor.pools + 20, 12)
        self.poke(processor.symbols['area'], area)
        self.heap = HEAP + 4  # it promises only word alignment
        self.free_memory = [(0, 0x1000000, 0x1000000)] * 2  # tasks waiting, all bytes, largest block
        self.asked, self.blocks, self.freed, self.clock, self.result, self.encoded = [], [], [], 100, 0x1234, []
        self.jpegs, self.jpeg_done = [], 1
        self.natives = {processor.native: self.encode, processor.encoder: self.encode_jpeg,
                        processor.saves_jpeg: self.saves, processor.copy: self.copy,
                        processor.alloc: self.alloc, processor.free: self.free, processor.room: self.room}
        if processor.clock:
            self.natives[processor.clock] = self.tick
        uc.hook_add(UC_HOOK_CODE, self.native, begin=0x10000000, end=0x10ffffff)
        for slot, following in processor.slots:
            self.poke(slot - 12, 0x1012dd71, 0, 0, 0x1012e28f, 0, 0, following)
        self.call(processor.start)
        self.entry = self.peek(processor.slots[0][0])[0] if processor.slots else self.word('hook')

    # Memory
    def poke(self, address, *words): self.uc.mem_write(address, struct.pack(f'<{len(words)}I', *words))
    def peek(self, address, count=1): return struct.unpack(f'<{count}I', self.uc.mem_read(address, 4 * count))
    def word(self, name): return self.peek(self.p.symbols[name])[0]

    def descriptor(self, address, w, h, pitch, y, uv):
        self.uc.mem_write(address, struct.pack('<BBHHHHHHHIII', 1, 0, pitch, pitch, 0, 0, w, h, 0, 0, y, uv))

    def scene(self, i, source):
        w, h = self.sizes[i]
        rows = w * source[1] // source[0] & ~1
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
        back = uc.reg_read(UC_ARM_REG_LR)
        if address == self.p.native and self.p is MAIN:  # the hook has replayed push {r4,lr}
            sp = uc.reg_read(UC_ARM_REG_SP)
            back = self.peek(sp + 4)[0]
            uc.reg_write(UC_ARM_REG_SP, sp + 8)
        uc.reg_write(UC_ARM_REG_R0, self.natives[address](*regs) & 0xffffffff)
        uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) | 0x20)
        uc.reg_write(UC_ARM_REG_PC, back)

    def encode(self, request, *_):
        assert request == self.request
        self.encoded.append([self.shown(i) for i in range(len(self.sizes))])
        self.clock += 700
        return self.result

    def encode_jpeg(self, request, *_):
        """The size to encode, and what the hook has already noted for the previews."""
        size = struct.unpack('<HH', self.uc.mem_read(self.peek(request)[0] + 10, 4))
        self.jpegs.append((size, self.steps()[-1] if 'z72_xpan_jpeg_begin' in self.p.symbols and self.steps() else None))
        self.poke(self.peek(request + 44)[0], self.jpeg_done)
        self.clock += 300
        return self.jpeg_done

    def saves(self, settings, *_):
        assert settings == self.settings + 0x200
        return self.jpeg

    def copy(self, to, source, count, _):
        assert not (to | source | count) & 3, 'copies must be aligned'
        self.uc.mem_write(to, bytes(self.uc.mem_read(source, count)))
        self.clock += count >> 16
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

    def room(self, pool, info, *_):
        assert pool in (11, 12)
        self.poke(info, 0, *self.free_memory[pool - 11])
        return 0

    def tick(self, *_):
        self.clock += 1
        return self.clock

    def call(self, name, *args):
        address = self.p.symbols.get(name, name)
        for i, value in enumerate(args):
            self.uc.reg_write(UC_ARM_REG_R0 + i, value)
        self.uc.reg_write(UC_ARM_REG_SP, STACK)
        self.uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        self.uc.emu_start(address | 1, STOP)
        assert self.uc.reg_read(UC_ARM_REG_PC) == STOP
        return self.uc.reg_read(UC_ARM_REG_R0)

    def take(self):
        self.returned = self.call(self.entry, self.request)
        return self

    # The main JPEG and the previews of photos that follow each other
    def expose(self, time=0, jpeg=True, quality=1, place=0):
        """The settings of the next photo. The camera uses a few addresses again and again."""
        self.jpeg = jpeg
        self.request, self.owner, self.settings = (self.p.contexts + place * 0x10000 + n for n in (0, 0x1000, 0x2000))
        self.poke(self.request + 12, self.owner)
        self.poke(self.owner + 0x418, self.set_)
        self.poke(self.owner + 0x4f4, self.settings)
        self.poke(self.owner + 0x408, 0)  # as in the camera log: no main picture when a JPEG is saved
        self.uc.mem_write(self.settings + 0x210, bytes([quality]))
        self.uc.mem_write(self.settings + 0x2864, struct.pack('<H5B', 2026, 12, 26, 13, 14 + time // 60, time % 60))
        return self

    def main_jpeg(self, size, special=0):
        """One call of the main JPEG hook. Returns the size in the file."""
        at = self.p.contexts + 0x40000
        self.descriptor(at + 0x100, *size, size[0] + 63 & ~63, self.p.planes, self.p.planes + 0x3000000)
        self.uc.mem_write(at + 0x200, struct.pack('<HHHHII', 0, *size, 0, 0, 0x1000))
        self.poke(at + 0x300, 0)
        request = (at + 0x100, at + 0x200, 0, 0, 0, 0, 0, 0, 0, 0, special, at + 0x300)
        self.poke(at, *request)
        assert self.call(self.p.jpeg, at, self.owner) == self.jpeg_done
        assert self.peek(at, 12) == request  # the camera gets its request back as it was
        return struct.unpack('<HH', self.uc.mem_read(at + 0x202, 4))

    def shoot(self, order, size=FX, **exposure):
        """One photo in either order. Returns whether the previews were cropped."""
        self.expose(**exposure)
        for step in order:
            if step == 'jpeg':
                self.main_jpeg(size)
            else:
                self.take()
        return self.status()['result'] == CROPPED

    def status(self):
        names = ('photos', 'cropped', 'result', 'area', 'settings', 'picture', 'size0', 'size1', 'size2', 'ms')
        return dict(zip(names, self.peek(self.p.symbols['local' if self.p is MAIN else 'status'], 10)))

    def totals(self):
        """How many photos had each result."""
        counts = self.peek(self.p.symbols['local' if self.p is MAIN else 'status'] + 40, 9)
        return {result: count for result, count in enumerate(counts) if count}

    def steps(self):
        """The last calls of both hooks, oldest first."""
        at = self.p.symbols['local' if self.p is MAIN else 'status'] + 76
        count = self.peek(at)[0]
        names = ('time', 'context', 'settings', 'taken', 'shot', 'picture', 'size')
        found = []
        for i in range(max(0, count - STEPS), count):
            what, *words = self.peek(at + 4 + 64 * (i % STEPS), 16)
            found.append(dict(zip(names, words), result=what & 255, source=what >> 8 & 15, kind=what >> 12 & 15,
                              ms=what >> 16, format=tuple(words[7:])))
        return found


class Previews:
    processor = None

    def photo(self, **options): return Photo(self.processor, **options)

    def assertCropped(self, photo, source, area, which=None, off=2.0):
        """The encoder saw the cropped pictures once, and nothing changed for later users."""
        self.assertEqual((len(photo.encoded), photo.returned), (1, photo.result))
        kept = CROPS[source, area]
        for i, (w, h) in enumerate(photo.sizes):
            if which is not None and i not in which:
                self.assertSame(photo, i)
                continue
            rows = w * source[1] // source[0] & ~1
            top = (h - rows) // 2 if h - rows > h // 32 else 0
            rows = h - 2 * top
            for plane, pair in ((0, 1), (1, 2)):
                seen, old = photo.encoded[0][i][plane], photo.before[i][plane]
                wanted = enlarged(old[top:top + rows, :w], source, kept, pair)
                error = np.abs(seen[top:top + rows, :w] - wanted)
                self.assertLessEqual(error.max(), off, (i, plane))
                self.assertTrue((seen[:top] == old[:top]).all() and (seen[top + rows:] == old[top + rows:]).all())
                self.assertTrue((seen[:, w:] == old[:, w:]).all())  # row ends belong to nobody
        self.assertRestored(photo)

    def assertSame(self, photo, i):
        for seen, old in zip(photo.encoded[0][i], photo.before[i]):
            self.assertTrue((seen == old).all(), i)

    def assertRestored(self, photo):
        for i in range(len(photo.sizes)):
            for now, old in zip(photo.shown(i), photo.before[i]):
                self.assertTrue((now == old).all(), i)
        self.assertEqual(sorted(photo.freed), photo.blocks)

    def assertUntouched(self, photo):
        self.assertEqual((len(photo.encoded), photo.returned), (1, photo.result))
        for i in range(len(photo.sizes)):
            self.assertSame(photo, i)
        self.assertRestored(photo)

    def test_raw_only_photo_gets_cropped_previews(self):
        for area in (AREA_14, AREA_20):
            photo = self.photo(area=area)
            self.assertCropped(photo.take(), FX, area)
            status = photo.status()
            self.assertEqual([status[k] for k in ('photos', 'cropped', 'result', 'area')], [1, 1, CROPPED, area])
            self.assertEqual((status['settings'], status['picture']), (0, 8256 | 5504 << 16))
            self.assertEqual([status[f'size{i}'] for i in range(3)], [w | h << 16 for w, h in SIZES])

    def test_photo_with_a_jpeg(self):
        photo = self.photo(area=AREA_20, jpeg=True)
        self.assertCropped(photo.take(), FX, AREA_20)
        self.assertEqual(photo.status()['settings'], 1 << 16)

    def test_other_image_areas(self):
        for source, middle in ((WIDE, (1620, 910)), (WIDE, (1620, 1080)), (WIDE, (1920, 1080)), (DX, (1620, 1080))):
            for area in (AREA_14, AREA_20):
                photo = self.photo(source=source, area=area, sizes=(middle, (640, 424), (160, 120)))
                self.assertCropped(photo.take(), source, area)

    def test_cached_planes_reach_the_encoder(self):
        """Every line that changes must be written back before others read it."""
        photo = self.photo(area=AREA_20, memory=CACHED, sizes=((160, 120),) * 2, ready=(1, 1, 0))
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

        def lines(base, pitch, first, last):
            return {a & ~31 for row in range(first, last) for a in range(base + row * pitch, base + row * pitch + 160)}
        for y, uv, pitch in photo.planes:
            for base in (y, uv):
                self.assertLessEqual(lines(base, pitch, *THUMB_ROWS), cleaned[0])
                self.assertLessEqual(lines(base, pitch, 0, 120), cleaned[1])
                self.assertLessEqual(lines(base, pitch, 0, 120), dropped)  # the camera wrote them by DMA

    def test_date_is_drawn_on_the_cropped_picture(self):
        photo = self.photo(area=AREA_20, jpeg=True)
        style = bytearray(48)
        style[0:3] = bytes([1, ord('/'), 3])  # year/month
        style[32:43] = bytes([6, 4, 255, 100, 100, 0, 0, 1, 235, 128, 128])
        photo.uc.mem_write(photo.p.symbols['style'], bytes(style[:43]))
        photo.take()
        self.assertEqual(len(photo.encoded), 1)
        seen, old = photo.encoded[0][0][0][:, :1620], photo.before[0][0][:, :1620]
        crop = enlarged(old, FX, CROPS[FX, AREA_20], 1)
        changed = np.abs(seen - crop) > 3
        ys, xs = np.nonzero(changed)
        self.assertGreater(changed.sum(), 2000)
        self.assertGreater(ys.min(), 900)
        self.assertGreater(xs.min(), 900)
        self.assertGreater(seen[changed].max(), 230)
        self.assertRestored(photo)

    def test_no_teleconverter_no_change(self):
        for area in (0, 1, AREA_WIDE, 10):
            photo = self.photo(area=area, sizes=((160, 120),))
            self.assertUntouched(photo.take())
            self.assertEqual((photo.asked, photo.status()['photos']), ([], 0))

    def test_files_that_are_not_cropped_keep_their_previews(self):
        def area_1_1(photo): photo.uc.mem_write(photo.settings + 0x200, b'\x08')
        def no_tag(photo): photo.uc.mem_write(photo.settings + 0x222, b'\x01')
        for options, change, result in (({'main_size': MEDIUM}, None, SIZE), ({'main_size': MEDIUM, 'jpeg': True}, None, SIZE),
                                        ({}, area_1_1, NO_AREA), ({}, no_tag, NO_TAG)):
            photo = self.photo(sizes=((160, 120),), **options)
            if change:
                change(photo)
            self.assertUntouched(photo.take())
            self.assertEqual((photo.asked, photo.status()['result'], photo.totals()), ([], result, {result: 1}))

    def test_raw_only_photo_without_its_main_picture(self):
        photo = self.photo(sizes=((640, 424), (160, 120)))
        photo.poke(photo.owner + 0x408, 0)
        self.assertCropped(photo.take(), FX, AREA_14)
        self.assertEqual(photo.status()['picture'], 0)

    def test_raw_and_jpeg_in_both_orders(self):
        """The camera log has no main picture description for such a photo."""
        for order in (('jpeg', 'previews'), ('previews', 'jpeg')):
            for source, area in ((FX, AREA_14), (FX, AREA_20), (WIDE, AREA_20), (DX, AREA_14)):
                with self.subTest(order=order, source=source, area=area):
                    photo = self.photo(source=source, area=area).expose()
                    for step in order:
                        if step == 'jpeg':
                            self.assertEqual(photo.main_jpeg(source), CROPS[source, area])
                        else:
                            photo.take()
                    self.assertEqual([size for size, _ in photo.jpegs], [CROPS[source, area]])
                    self.assertCropped(photo, source, area)
                    self.assertEqual(photo.status()['picture'], 0)

    def test_previews_follow_the_jpeg_of_the_photo(self):
        """Its size changes from photo to photo. The settings that are compared show that, or not."""
        for quality in ((1, 1, 1, 1), (1, 2, 1, 3)):
            photo = self.photo(sizes=((160, 120),))
            for time, size in enumerate((FX, MEDIUM, FX, (4128, 2752))):
                photo.encoded.clear()
                self.assertEqual(photo.shoot(('jpeg', 'previews'), size, time=time, quality=quality[time]), size == FX)
                self.assertEqual(photo.steps()[-1]['source'], OWN_JPEG)
                if size == FX:
                    self.assertCropped(photo, FX, AREA_14)
                else:
                    self.assertUntouched(photo)

    def test_previews_first_and_another_size(self):
        """The last JPEG with the same settings tells it. Before there is one, do what fits a RAW."""
        order = ('previews', 'jpeg')
        photo = self.photo(sizes=((160, 120),))
        self.assertEqual([photo.shoot(order, MEDIUM, time=t) for t in range(3)], [True, False, False])
        self.assertEqual([s['source'] for s in photo.steps() if s['kind'] == JPEG_PREVIEWS], [UNKNOWN, LIKE_JPEG, LIKE_JPEG])
        # A setting that differs says nothing about this photo.
        self.assertTrue(photo.shoot(order, FX, time=4, quality=9))
        # If the size is kept elsewhere, only the first photo after a change can be wrong.
        self.assertEqual([photo.shoot(order, FX, time=t) for t in (5, 6, 7)], [False, True, True])

    def test_a_jpeg_of_an_older_photo_at_the_same_address(self):
        """In the camera log, several photos have the same settings address."""
        photo = self.photo(sizes=((160, 120),))
        photo.shoot(('jpeg', 'previews'), MEDIUM, time=1)
        self.assertTrue(photo.shoot(('previews',), time=2, quality=2))  # larger again, previews first
        photo.shoot(('jpeg',), MEDIUM, time=3)
        self.assertTrue(photo.shoot(('previews',), time=4, jpeg=False))  # RAW only
        self.assertTrue(photo.shoot(('previews',), time=3, jpeg=False))  # also within one second
        self.assertEqual([s['source'] for s in photo.steps() if s['kind'] == RAW_PREVIEWS], [UNKNOWN] * 2)

    def test_photos_in_the_buffer_keep_their_own_size(self):
        """The size setting changed while older photos wait for their previews."""
        photo = self.photo(sizes=((160, 120),))
        photos = [(FX, 0), (MEDIUM, 1), (FX, 2)]
        for size, place in photos:
            photo.shoot(('jpeg',), size, place=place, time=place // 2)
        self.assertEqual([photo.shoot(('previews',), place=p, time=p // 2) for _, p in photos], [True, False, True])
        self.assertEqual([s['source'] for s in photo.steps()[-3:]], [OWN_JPEG] * 3)

    def test_the_raw_tag_does_not_matter_for_a_known_jpeg(self):
        photo = self.photo(sizes=((160, 120),)).expose()
        photo.uc.mem_write(photo.settings + 0x222, b'\x01')
        self.assertUntouched(photo.take())
        self.assertEqual(photo.status()['result'], NO_TAG)
        photo.encoded.clear()
        self.assertEqual(photo.main_jpeg(FX), CROPS[FX, AREA_14])
        self.assertCropped(photo.take(), FX, AREA_14)

    def test_a_main_picture_that_is_still_described(self):
        for size in (FX, MEDIUM):
            photo = self.photo(sizes=((160, 120),), main_size=size, jpeg=True).take()
            self.assertEqual((photo.status()['result'] == CROPPED, photo.steps()[-1]['source']), (size == FX, PICTURE))

    def test_unusual_jpeg_requests_say_nothing(self):
        """They are encoded as they are, and the previews do what fits a RAW."""
        photo = self.photo(sizes=((160, 120),)).expose()
        self.assertEqual(photo.main_jpeg(MEDIUM, special=1), MEDIUM)
        photo.take()
        self.assertCropped(photo, FX, AREA_14)
        jpeg, previews = photo.steps()
        self.assertEqual((jpeg['size'], jpeg['result'], previews['source']), (0, CONTEXT, UNKNOWN))
        photo = self.photo(sizes=((160, 120),)).expose()
        photo.owner = 0x1000  # no context that can be read
        self.assertEqual(photo.main_jpeg(FX), CROPS[FX, AREA_14])
        self.assertEqual([(s['context'], s['settings'], s['result']) for s in photo.steps()], [(0x1000, 0, CROPPED)])

    def test_jpeg_without_the_teleconverter_is_not_noted(self):
        for area, size in ((0, FX), (AREA_WIDE, (8256, 4640))):
            photo = self.photo(area=area, sizes=((160, 120),)).expose()
            self.assertEqual((photo.main_jpeg(FX), photo.steps()), (size, []))

    def test_steps(self):
        photo = self.photo(sizes=((160, 120),)).expose(time=3)
        photo.poke(photo.owner + 0x408, photo.main)
        photo.poke(photo.settings + 0x2858, 4711)
        photo.main_jpeg(FX)
        during = photo.jpegs[0][1]  # another core may ask for the size while the JPEG is encoded
        self.assertEqual((during['kind'], during['size'], during['result']), (JPEG_STEP, 8256 | 5504 << 16, 0))
        photo.poke(photo.owner + 0x408, 0)
        photo.take()
        jpeg, previews = photo.steps()
        for step in (jpeg, previews):
            self.assertEqual((step['context'], step['settings'], step['taken'] & 0xffffff, step['shot'], step['result']),
                             (photo.owner, photo.settings, 13 | 14 << 8 | 3 << 16, 4711, CROPPED))
            self.assertEqual((step['format'][0], step['format'][4]), (IMAGE_AREA[FX], 1))
        self.assertEqual((jpeg['kind'], jpeg['picture'], jpeg['size']), (JPEG_STEP, photo.main, 8256 | 5504 << 16))
        self.assertEqual((previews['kind'], previews['source'], previews['picture'], previews['size']),
                         (JPEG_PREVIEWS, OWN_JPEG, 0, 0))
        self.assertGreaterEqual(previews['time'], jpeg['time'] + jpeg['ms'])
        if self.processor is MAIN:
            self.assertTrue(300 <= jpeg['ms'] < 320 and 700 <= previews['ms'] < 800)
        # A JPEG that failed is not called cropped, and the last calls are kept.
        photo.jpeg_done = 0
        self.assertEqual(photo.main_jpeg(FX), FX)
        self.assertEqual(photo.steps()[-1]['result'], SIZE)
        photo.jpeg_done = 1
        for time in range(10, 20):
            photo.shoot(('jpeg', 'previews'), MEDIUM, time=time)
        self.assertEqual([s['taken'] >> 16 & 255 for s in photo.steps()], [16, 16, 17, 17, 18, 18, 19, 19])
        self.assertEqual([s['kind'] for s in photo.steps()], [JPEG_STEP, JPEG_PREVIEWS] * 4)
        self.assertEqual((photo.totals(), photo.status()['photos']), ({CROPPED: 1, SIZE: 10}, 11))

    def test_other_photos_while_the_previews_wait(self):
        """Their calls take over the step of this one. It must still crop its own previews."""
        photo = self.photo(sizes=((160, 120),)).expose(place=1, quality=2)
        photo.main_jpeg(MEDIUM)
        photo.expose(place=0)
        steps = self.processor.symbols['local' if self.processor is MAIN else 'status'] + 80

        def others(uc, access, address, size, value, user):  # it has its step, and now takes the lock
            if value:
                own = bytes(uc.mem_read(steps, 64))
                uc.mem_write(steps, own * STEPS)
        photo.uc.hook_add(UC_HOOK_MEM_WRITE, others, begin=self.processor.symbols['busy'], end=self.processor.symbols['busy'] + 3)
        photo.take()
        self.assertEqual(photo.steps()[-1]['context'], photo.p.contexts + 0x11000)
        self.assertCropped(photo, FX, AREA_14)

    def test_only_previews_that_are_ready(self):
        photo = self.photo(ready=(0, 1, 2))
        self.assertCropped(photo.take(), FX, AREA_14, which=(1,))

    def test_one_picture_listed_twice_is_cropped_once(self):
        photo = self.photo(sizes=((640, 424), (640, 424)))
        y, uv, pitch = photo.planes[0]
        photo.descriptor(photo.set_ + 0x30, 640, 424, pitch, y, uv)
        photo.poke(photo.set_ + 8, 1, 1, 0)
        self.assertCropped(photo.take(), FX, AREA_14, which=(0,))

    def test_pictures_that_share_memory(self):
        """Only the first one is cropped, or it would show through in the other."""
        photo = self.photo(sizes=((160, 120), (160, 120)))
        y, uv, pitch = photo.planes[0]
        photo.descriptor(photo.set_ + 0x30, 160, 60, pitch, y + 64 * pitch, uv + 64 * pitch)
        photo.poke(photo.set_ + 8, 1, 1, 0)
        photo.take()
        self.assertEqual(photo.asked, [(2 * 160 * 120 + 7, 1)])
        self.assertCropped(photo, FX, AREA_14, which=(0,))

    def test_every_photo_is_cropped(self):
        """Also after a photo that had to be left alone."""
        photo = self.photo(sizes=((160, 120),))
        for count, fails in enumerate((False, False, True, False), 1):
            photo.alloc_fails = fails
            photo.encoded.clear()
            photo.take()
            if fails:
                self.assertUntouched(photo)
            else:
                self.assertCropped(photo, FX, AREA_14)
            self.assertEqual((photo.status()['photos'], photo.status()['result']), (count, MEMORY if fails else CROPPED))
        self.assertEqual(photo.status()['cropped'], 3)
        no_owner = self.photo(sizes=((160, 120),))
        no_owner.poke(no_owner.request + 12, 0)
        self.assertUntouched(no_owner.take())
        no_owner.poke(no_owner.request + 12, no_owner.owner)
        no_owner.encoded.clear()
        self.assertCropped(no_owner.take(), FX, AREA_14)

    def test_unexpected_planes_are_left_alone(self):
        def poke(offset, form, value):
            return lambda photo: photo.uc.mem_write(photo.set_ + 0x14 + offset, struct.pack(form, value))
        changes = {'format': poke(0, 'B', 2), 'offset': poke(0xe, '<H', 4), 'extra': poke(0x10, '<I', 1),
                   'width': poke(0xa, '<H', 2048), 'odd width': poke(0xa, '<H', 158), 'height': poke(0xc, '<H', 5504),
                   'no height': poke(0xc, '<H', 0), 'pitch': poke(2, '<H', 128), 'chroma pitch': poke(4, '<H', 4000),
                   'address': lambda p: poke(0x14, '<I', p.planes[0][0] + 4)(p),
                   'low address': poke(0x14, '<I', 0x1000000), 'high address': poke(0x18, '<I', 0xffffffc0),
                   'same plane': lambda p: poke(0x18, '<I', p.planes[0][0])(p),
                   'mapping': lambda p: p.poke(p.p.table + (p.planes[0][0] >> 20) * 4, 0)}
        for name, change in changes.items():
            photo = self.photo(sizes=((160, 120),))
            change(photo)
            self.assertUntouched(photo.take())
            self.assertEqual((photo.asked, photo.status()['result']), ([], PLANES), name)

    def test_unexpected_context(self):
        changes = {'request': lambda p: setattr(p, 'request', p.request + 2), 'owner': lambda p: p.poke(p.request + 12, 0x1000),
                   'page table': lambda p: p.uc.reg_write(UC_ARM_REG_CP_REG, (15, 0, 0, 2, 0, 0, 0, 0x4000)),
                   'settings': lambda p: p.poke(p.owner + 0x4f4, 0), 'previews': lambda p: p.poke(p.owner + 0x418, 3)}
        for name, change in changes.items():
            photo = self.photo(sizes=((160, 120),))
            change(photo)
            self.assertUntouched(photo.take())
            self.assertEqual((photo.asked, photo.status()['cropped']), ([], 0), name)

    def test_leaves_memory_for_the_camera(self):
        need, plenty = 2 * sum(w * h for w, h in SIZES) + 7, (0, 0x1000000, 0x1000000)
        spare = need + 0x200000
        for free, pools in (((plenty, plenty), [1]), ((plenty, (0, spare, need)), [1]), ((plenty, (0, spare - 1, need)), [0]),
                            ((plenty, (0, spare, need - 1)), [0]), ((plenty, (3, *plenty[1:])), [0]), (((0, 0, 0),) * 2, [])):
            photo = self.photo()
            photo.free_memory = free
            photo.take()
            self.assertEqual(photo.asked, [(need, pool) for pool in pools])
            self.assertEqual(photo.status()['result'], CROPPED if pools else MEMORY)
            self.assertRestored(photo)
        self.assertUntouched(photo)

    def test_no_memory(self):
        photo = self.photo()
        photo.alloc_fails = True
        self.assertUntouched(photo.take())
        self.assertEqual((photo.status()['result'], [pool for _, pool in photo.asked]), (MEMORY, [1, 0]))

    def test_two_photos_at_once(self):
        """The second one keeps its previews instead of waiting."""
        photo = self.photo(sizes=((160, 120),))
        photo.poke(photo.p.symbols['busy'], 1)
        self.assertUntouched(photo.take())
        self.assertEqual((photo.status()['photos'], photo.status()['result']), (1, BUSY))
        photo.poke(photo.p.symbols['busy'], 0)
        photo.encoded.clear()
        self.assertCropped(photo.take(), FX, AREA_14)
        self.assertEqual((photo.status()['photos'], photo.status()['cropped']), (2, 1))


class MainProcessor(Previews, unittest.TestCase):
    processor = MAIN

    def test_log(self):
        photo = Photo(MAIN, sizes=((160, 120),)).take()
        section, collect = photo.peek(MAIN.symbols['z72_xpan_diagnostics'], 2)
        self.assertEqual(bytes(photo.uc.mem_read(section, 13)), b'preview_crop\0')

        def text():
            photo.poke(MAIN.symbols['logged'], 0)
            photo.call(collect & ~1, 0)
            data = bytes(photo.uc.mem_read(MAIN.symbols['log_text'], photo.word('logged'))).decode()
            return data, [line.split('=') for line in data.split('\r\n')[:-1]]
        _, lines = text()
        log = {key: int(value) for key, value in lines[:-2]}
        self.assertEqual((len(log), log['main_photos'], log['main_cropped'], log['main_size_0']), (11, 1, 1, 160 | 120 << 16))
        self.assertEqual(log['main_total_1'], 1)
        self.assertGreater(log['main_ms'], 0)
        self.assertLess(log['main_ms'], 700)  # without the encoder
        (first, form), (second, step) = lines[-2:]
        self.assertEqual((first, form.split()), ('main_format', ['00000000'] * 8))
        self.assertEqual((second, step.split()[0][4:], step.split()[2:4]),
                         ('main_step', '2201', [f'{photo.owner:08x}', f'{photo.settings:08x}']))
        # The settings are printed again only when they change.
        for time in range(12):
            photo.shoot(('jpeg', 'previews'), time=time, quality=1 + time // 10)
        _, lines = text()
        self.assertEqual([key for key, _ in lines if key[5:] in ('step', 'format')],
                         ['main_format'] + ['main_step'] * 4 + ['main_format'] + ['main_step'] * 4)
        # The companion, and the longest section there can be: the log is lost if it gets too long.
        photo.poke(MAIN.symbols['peer_known'], 1)
        words = [0xffffffff] * 10 + [0xffffffff] * 9 + [0xffffffff]
        for n in range(8):
            words += [0xffffffff] * 8 + [n] * 8
        photo.poke(MAIN.symbols['peer_status'], *words)
        photo.poke(MAIN.symbols['local'], *words)
        data, lines = text()
        self.assertEqual(sum(key == 'companion_step' for key, _ in lines), 8)
        self.assertEqual(lines[-1], ['companion_step', ' '.join(['ffffffff'] * 8)])
        self.assertLess(len(data), 4096)


class Companion(Previews, unittest.TestCase):
    processor = COMPANION

    def test_status_reaches_the_main_processor(self):
        """It reads the memory, not the cache of the companion."""
        photo = Photo(COMPANION, sizes=((160, 120),))
        status, cleaned = COMPANION.symbols['status'], {}

        def watch(uc, address, size, user):
            code = struct.unpack('<HH', uc.mem_read(address, 4))
            if code[0] == 0xee07 and code[1] & 0xfff == 0xf3a:
                line = uc.reg_read(UC_ARM_REG_R0 + (code[1] >> 12)) & ~31
                cleaned[line] = bytes(uc.mem_read(line, 32))
        photo.uc.hook_add(UC_HOOK_CODE, watch, begin=BASE, end=BASE + 0x200000)
        photo.take()
        self.assertEqual(photo.status()['result'], CROPPED)
        def assertPublished():
            for address in range(status, status + 80 + 64 * STEPS, 4):
                line = address & ~31
                self.assertIn(line, cleaned)
                self.assertEqual(cleaned[line][address - line:address - line + 4], photo.uc.mem_read(address, 4))
        assertPublished()
        cleaned.clear()
        photo.expose().main_jpeg(FX)
        assertPublished()


if __name__ == '__main__':
    unittest.main()
