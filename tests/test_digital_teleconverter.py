# SPDX-License-Identifier: MIT
"""Execute the compiled digital teleconverter on ARM.

Run with Python + Unicorn and clang/lld on PATH. No firmware bytes: camera
state is synthetic memory at the documented C 1.70 addresses, and the native
JPEG and XMP writers are Python stand-ins.
"""
from pathlib import Path
import itertools
import re
import struct
import subprocess
import tempfile
import unittest
import zlib
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_CPSR, UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP,
                               UC_CPU_ARM_CORTEX_A15)

ROOT = Path(__file__).resolve().parents[1]
SDK = ROOT / 'extensions/sdk'

BASE, STACK, STOP = 0x20000000, 0x30000000, 0x31000000
NATIVE_XMP, GUI_BUSY, PROPERTY, ENCODER = 0x104f6f2d, 0x106355a1, 0x10100491, 0x10116001
CLOCK, MODE_DIAL, SAVE_USER = 0x1062e59d, 0x1063c7d5, 0x103e3e1d
DRAIN_MS = 2000  # jpeg.c
MODE_M, U1, U2, U3 = 3, 7, 8, 9
WORK = 0xb2a00000
OFF, X14, X20 = 0, 1, 2                                # TELECONV.CFG and the menu rows
AREA_SQUARE, AREA_WIDE, AREA_14, AREA_20 = 2, 5, 8, 9  # aspect.h
ROLE_14, ROLE_20, ROLE_CYCLE = 0, 1, 2
LCD, EVF = 1, 4                                        # display_state.h
FX, WIDE, DX = (8256, 5504), (8256, 4640), (5408, 3600)
AREAS = {0: FX, 4: WIDE, 1: DX}
# FX and 16:9 are the image sizes from the camera manual, with the RAW margin added.
RAW = {FX: (8288, 5520), WIDE: (8288, 4656)}
STOCK_JPEG = {(8256, 5504), (6192, 4128), (4128, 2752), (5408, 3600), (4048, 2696), (2704, 1800),
              (5504, 5504), (4128, 4128), (2752, 2752), (8256, 4640), (6192, 3480), (4128, 2320), (6880, 5504)}

CROP = r'''#include "../plugins/photo_xpan/jpeg_crop.h"
unsigned int test_crop(unsigned a,unsigned w,unsigned h,struct z72_aspect_crop *c) { return z72_aspect_crop(a,w,h,c); }
unsigned int test_jpeg(unsigned request,unsigned native,unsigned area)
{ return z72_xpan_crop_jpeg(request,z72_native_jpeg_encode,(void *)native,0xb1800000u,0xb5f00000u,area); }
'''
USER = r'''#include "../sdk/settings/user_settings.c"
u32 test_save_user(u32 slot) { return save_slot(slot); }
'''
NEF = r'''#include "../plugins/photo_xpan/nef_xmp.c"
u32 test_writer(const u8 *settings,u8 *packet) { return write_nef_xmp(1,0,settings,XMP_BYTES,packet); }
u32 test_raw(u32 w,u32 h) { const struct z72_crop_source *s=raw_source(w,h); return s ? s->width|((u32)s->height<<16) : 0; }
'''
XPAN = r'''#include "../plugins/photo_xpan/xpan.c"
void test_update(void) { update(); }
void test_hooks(void) { if (z72_photo_xpan.install_hooks) z72_photo_xpan.install_hooks(); }
void test_shape(u32 area,u32 crop) { selected=area; crop_enabled=crop; }
void test_bands(u32 w,u32 h,u32 area,struct rect *mask)
{ struct viewport v={0,packed(w,h),packed(w,h)}; bands(&v,packed(w,h),area,mask); }
'''
# The real settings files, on a card kept by the test.
STORAGE = r'''#include "host_version.h"
#define z72_host_load_slot() Z72_LOAD_SLOT_SD
#include "../sdk/settings/extension_settings.c"
'''
STUBS = r'''#include "../plugins/digital_teleconverter/teleconverter.h"
/* The display itself is a test of its own, so its calls are never hooked here. */
z72_u32 z72_inline_call_install_verified(const z72_u32 *site,z72_u32 target);
z72_u32 z72_inline_call_install_verified(const z72_u32 *site,z72_u32 target) { (void)site; (void)target; return 0; }
#include "host_version.h"
#include "photo_menu.h"
#include "extension_settings_internal.h"
z72_u32 host_r5=1,live=1,hook_result,pressed,encoder_area,saves;
z72_u32 owner=~0u;
enum z72_host_revision test_host(void);
enum z72_host_revision test_host(void) { return host_r5 ? Z72_HOST_R5 : (enum z72_host_revision)0; }
#ifndef REAL_CARD
z72_u32 stored[3],stored_count,save_ok=1;
z72_u32 saved_choice=~0u;
/* The menu factor on the card, for the regular modes and U1 to U3, as value+1. */
z72_u32 cards[4];
static extension_settings_save_route route;
/* TELELAST.CFG has its own tests with the real files. Here it is never read back. */
static int last_factor(const struct extension_settings_file *s) { return s->stem[4]=='L'; }
int extension_settings_select(struct extension_settings_file *s) { (void)s; return -1; }
void extension_settings_route_saves(extension_settings_save_route r) { route=r; }
int extension_settings_record_valid(const struct extension_settings_file *s,const z72_u32 *w,z72_u32 n,extension_record_valid valid)
{ (void)valid; return n==1 && s->valid(w[0]); }
int extension_settings_slot_exists(z72_u32 slot) { return cards[slot]!=0; }
int extension_settings_clear_slot(z72_u32 slot) { cards[slot]=0; return 1; }
char extension_settings_module_drive(void) { return 'B'; }
z72_u32 extension_settings_read_slot(struct extension_settings_file *s,z72_u32 *w,z72_u32 n,extension_record_valid valid,z72_u32 slot)
{ (void)s; (void)n; (void)valid; if (!cards[slot]) return 0; w[0]=cards[slot]-1; return 1; }
int extension_settings_write_slot(const struct extension_settings_file *s,const z72_u32 *w,z72_u32 n,extension_record_valid valid,z72_u32 slot)
{
    if (!save_ok || !extension_settings_record_valid(s,w,n,valid)) return 0;
    ++saves;
    if (!last_factor(s)) { cards[slot]=w[0]+1; saved_choice=w[0]; }
    return 1;
}
int extension_settings_save(const struct extension_settings_file *s,z72_u32 v)
{
    int result=route ? route(s,&v,1,0) : -1;
    return result>=0 ? result : extension_settings_write_slot(s,&v,1,0,0);
}
#endif
int z72_photo_capture_owned(const struct z72_feature *except) { (void)except; return 0; }
void z72_movie_menu_refresh_status(const struct z72_feature_setup *s) { (void)s; }
void z72_setup_menu_refresh_status(const struct z72_feature_setup *s) { (void)s; }
int z72_inline_entry_install(const z72_u32 *site,z72_u32 target) { (void)site; (void)target; return 1; }
extern __attribute__((visibility("hidden"))) const struct z72_feature z72_digital_teleconverter;
const struct z72_feature *const z72_feature_registry[]={&z72_digital_teleconverter};
z72_u32 grading;
z72_u32 full_jpeg_activity(void) { return grading; }
#ifndef REAL_CARD
int extension_settings_save_record(const struct extension_settings_file *s,const z72_u32 *w,z72_u32 n,extension_record_valid valid)
{
    (void)s;
    if (!save_ok || !valid(w,n)) return 0;
    for (z72_u32 i=0;i<n;++i) stored[i]=w[i];
    stored_count=n; ++saves; return 1;
}
z72_u32 extension_settings_load_record(struct extension_settings_file *s,z72_u32 *w,z72_u32 n,extension_record_valid valid)
{
    if (s->valid) return extension_settings_read_slot(s,w,n,valid,0);
    if (!stored_count || stored_count>n || !valid(stored,stored_count)) return 0;
    for (z72_u32 i=0;i<stored_count;++i) w[i]=stored[i];
    return stored_count;
}
#endif
/* The passes as startup.c runs them. */
void test_start(void) { z72_digital_teleconverter.load_settings(); }
void test_after(z72_u32 idle)
{ if (idle) z72_digital_teleconverter.after_live_idle(); else z72_digital_teleconverter.after_live(); }
int z72_f2_photo_context(void) { return (int)live; }
int z72_f2_pressed(z72_u32 packet,z72_u32 b) { (void)packet; return (pressed>>b)&1; }
z72_u32 z72_f2_active_target(const struct z72_f2_action *a,z72_u32 b) { return owner==~0u || owner==b ? a->target(b) : 0; }
void z72_photo_menu_refresh_status(const struct z72_feature_setup *s) { (void)s; }
const struct z72_feature_setup z72_xpan_menu={0};
z72_u32 opened;
static z72_u32 opener(const z72_u32 *header,const z72_u32 *callbacks) { (void)callbacks; opened=(z72_u32)header; return 7; }
void test_bind(void) { tele_resources.bind(100,500); }
z72_u32 test_icons(z72_u32 i) { return i<tele_resources.icons ? (z72_u32)&tele_resources.images[i] : 0; }
z72_u32 test_role(z72_u32 role,z72_u32 what)
{
    const struct z72_f2_action *a=&tele_actions[role];
    return what==0 ? a->title : what==1 ? a->name(1) : what==2 ? a->buttons : what==4 ? a->icon(1) : (z72_u32)(a->next ? a->next-tele_actions : 99);
}
z72_u32 test_page(void) { return (z72_u32)tele_menu.bind_page(200,(z72_open_setup_choice)opener).header; }
z72_u32 test_open(void) { return tele_menu.open(0,0,0,0); }
z72_u32 test_value(void) { return tele_menu.value(); }
z72_u32 test_text(void) { return (z72_u32)tele_menu.value_text_slot; }
z72_u32 test_visible(void) { return tele_menu.visible(); }
int z72_card_peer_active(void) { return 1; }
z72_u32 playback_asked,crops_forgotten;
void z72_xpan_forget_crops(void) { ++crops_forgotten; }
int z72_xpan_jpeg_playback_ready(void) { ++playback_asked; return 1; }
int full_master_grain_install(void) { return 1; }
z72_u32 preview_hooks,preview_works=7;
int z72_film_master_preview_install(void) { ++preview_hooks; return (int)(preview_works&1u); }
int z72_xpan_rgb_preview_install(void) { ++preview_hooks; return (int)(preview_works>>1&1u); }
int z72_xpan_nef_preview_install(void) { ++preview_hooks; return (int)(preview_works>>2&1u); }
z72_u32 encoder_ok=1;
int full_xpan_jpeg_set(z72_u32 area) { if (encoder_ok) encoder_area=area; return (int)encoder_ok; }
/* hook_result is the live view frame. The RAW tag writer has its own site and is always ready. */
int z72_inline_call_install(const z72_u32 *site,z72_u32 target) { (void)target; return site[0]==0x104f70a0u ? 1 : (int)hook_result; }
'''


class Camera:
    """The compiled feature in an ARM emulator."""
    image = symbols = None
    real_card = False

    @classmethod
    def build(cls):
        flags = ['--target=arm-none-eabi', '-mcpu=cortex-a9', '-mthumb', '-mfloat-abi=soft', '-Os', '-ffreestanding',
                 '-fno-builtin', '-fno-stack-protector', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-DZ72_PHOTO_XPAN', '-I' + str(SDK),
                 *(f'-I{path}' for path in sorted(SDK.iterdir()) if path.is_dir()), *['-DREAL_CARD'] * cls.real_card]
        with tempfile.TemporaryDirectory() as folder:
            here = ROOT / 'extensions/tools'
            Path(folder, 'feature_registry.h').write_text('enum { Z72_FEATURE_COUNT=1 };\n')
            objects = []
            units = {'crop': CROP, 'nef': NEF, 'user': USER, 'xpan': XPAN, 'stubs': STUBS,
                     'jpeg': '#define Z72_DATE_STAMP\n#include "../plugins/photo_xpan/jpeg.c"\n',
                     'zoom': '#include "../plugins/digital_teleconverter/live_zoom.c"\n',
                     'menu': '#include "../plugins/digital_teleconverter/menu.c"\n',
                     'last': '#include "../plugins/digital_teleconverter/last_factor.c"\n',
                     'control': '#include "host_version.h"\nenum z72_host_revision test_host(void);\n'
                                '#define z72_host_detect test_host\n#include "../plugins/digital_teleconverter/control.c"\n'}
            if cls.real_card:
                units['storage'] = STORAGE
            jobs = []
            for name, text in units.items():
                source, out = Path(folder, name + '.c'), Path(folder, name + '.o')
                source.write_text(text)
                objects.append(str(out))
                jobs.append(subprocess.Popen(['clang', *flags, f'-I{folder}', '-ffunction-sections', '-fdata-sections', '-iquote', str(here), '-c', str(source), '-o', str(out)]))
            if any([job.wait() for job in jobs]):
                raise RuntimeError('fixture does not compile')
            elf = Path(folder, 'test.elf')
            subprocess.run(['ld.lld', '-Ttext', hex(BASE), '--gc-sections', '-e', 'tele_update', '-z', 'max-page-size=4096',
                            *(f'--undefined={n}' for n in ('test_crop', 'test_jpeg', 'test_writer', 'test_raw', 'test_update',
                              'test_shape', 'test_bands', 'tele_load', 'tele_input', 'tele_apply', 'tele_choice', 'tele_button',
                              'tele_save_button', 'z72_xpan_area', 'z72_xpan_selection', 'z72_xpan_capture_area', 'z72_xpan_live_source', 'saves', 'saved_choice', 'opened',
                              'cards', 'grading', 'z72_user_settings_load', 'z72_user_settings_update', 'test_save_user',
                              'z72_xpan_photo_events', 'test_bind', 'test_role', 'test_page', 'test_open', 'test_value', 'test_text', 'test_visible',
                              'tele_zoom_running', 'tele_status_icon', 'test_icons', 'test_start', 'test_after',
                              'extension_settings_init', 'test_hooks')),
                            *objects, '-o', str(elf)], check=True)
            data = elf.read_bytes()
        offset, sections = struct.unpack_from('<I', data, 0x20)[0], []
        size, count = struct.unpack_from('<HH', data, 0x2e)
        for i in range(count):
            sections.append(struct.unpack_from('<10I', data, offset + i * size))
        cls.image, cls.symbols = [], {}
        for s in sections:
            if s[2] & 2 and s[1] != 8 and s[5]:
                cls.image.append((s[3], data[s[4]:s[4] + s[5]]))
            if s[1] == 2:
                names = data[sections[s[6]][4]:]
                for at in range(s[4], s[4] + s[5], 16):
                    name, value = struct.unpack_from('<II', data, at)
                    cls.symbols[names[name:names.index(b'\0', name)].decode()] = value

    def __init__(self):
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        # The Cortex-A9 of the main processor, plus the divide instructions its Nikon core has.
        uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        for start, length in ((BASE, 0x200000), (STACK - 0x100000, 0x200000), (STOP, 0x1000),
                              (0x10000000, 0x1000000), (0xb0000000, 0x6000000)):
            uc.mem_map(start, length)
        for address, data in self.image:
            uc.mem_write(address, data)
        self.busy, self.image_area, self.clock, self.dial = 0, 0, 0xffffff00, MODE_M  # the clock wraps soon
        self.native = {GUI_BUSY & ~1: lambda r: self.busy,
                       PROPERTY & ~1: lambda r: self.image_area if r[0] == 0x169e else 0,
                       CLOCK & ~1: lambda r: self.clock, MODE_DIAL & ~1: lambda r: self.dial, SAVE_USER & ~1: lambda r: 1}
        uc.hook_add(UC_HOOK_CODE, self._native, begin=0x10000000, end=0x10ffffff)
        self.poke(0xb202f728, 0xb1821b1c)  # photo live view
        self.poke(0xb181d3a4, 1)           # on the monitor, settled
        self.poke(0xb181b484, 1)
        self.shooting(False)
        self.set('hook_result', 1)

    def shooting(self, active): self.uc.mem_write(0xb23f6a80, bytes([2, active]))

    def _native(self, uc, address, size, user):
        regs = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        uc.reg_write(UC_ARM_REG_R0, self.native[address](regs) & 0xffffffff)
        back = uc.reg_read(UC_ARM_REG_LR)  # memcpy is ARM code, its callers are Thumb
        uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) | 0x20)
        uc.reg_write(UC_ARM_REG_PC, back)

    def call(self, name, *args):
        for i, value in enumerate(args):
            self.uc.reg_write(UC_ARM_REG_R0 + i, value & 0xffffffff)
        self.uc.reg_write(UC_ARM_REG_SP, STACK)
        self.uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        self.uc.emu_start(self.symbols[name] | 1, STOP, count=20_000_000)
        assert self.uc.reg_read(UC_ARM_REG_PC) == STOP, name + ' did not return'
        return self.uc.reg_read(UC_ARM_REG_R0)

    def poke(self, address, *words): self.uc.mem_write(address, struct.pack(f'<{len(words)}I', *words))
    def peek(self, address, count=1): return struct.unpack(f'<{count}I', self.uc.mem_read(address, 4 * count))
    def set(self, name, value): self.poke(self.symbols[name], value)
    def get(self, name, count=1):
        words = self.peek(self.symbols[name], count)
        return words if count > 1 else words[0]

    # One frame of the camera: input report, then the GUI task.
    def frame(self, *buttons):
        self.set('pressed', sum(1 << b for b in buttons))
        self.call('tele_input', WORK)
        self.set('pressed', 0)
        self.call('tele_update')
        self.call('test_update')
        self.call('test_after', 0)

    def crop(self, area, size):
        if not self.call('test_crop', area, *size, WORK):
            return None
        return struct.unpack('<4H', self.uc.mem_read(WORK, 8))

    def quiet(self):
        """Nothing taken or written for long enough to change the crop."""
        self.clock = (self.clock + DRAIN_MS + 2) & 0xffffffff
        self.frame()

    def notice(self, kind, event):
        handler = self.peek(self.symbols['z72_xpan_photo_events'] + 8 * kind)[0]
        self.symbols = {**self.symbols, 'notice': handler & ~1}
        assert self.call('notice', event, WORK) == 0

    def bind(self, role, button): return self.call('tele_save_button', role, button, 1)


class StartTests(unittest.TestCase):
    def test_playback_does_not_wait_for_live_view(self):
        camera = Camera()
        camera.call('test_hooks')
        self.assertEqual(camera.get('playback_asked'), 1)

    def test_a_new_photo_does_not_get_the_size_of_a_deleted_one(self):
        camera = Camera()
        for event in (0x041b0030, 0x041b0090, 0x041b0095, 0x041b0001):
            camera.notice(0, event)
        self.assertEqual(camera.get('crops_forgotten'), 3)


class Card:
    """The files on the memory card. They outlive the camera's memory."""
    FOLDER = 'B:\\EXTENSIONS'
    DONE, MISSING = 0x043a0080, 0x043a0084

    def __init__(self):
        self.files, self.locked, self.full, self.changes = {}, False, False, []
        self.broken = None  # a file that cannot be written
        self.cut = None  # changes left before the power goes

    def path(self, name): return f'{self.FOLDER}\\{name}'
    def read(self, name): return self.files.get(self.path(name))
    def leftovers(self): return [path for path in self.files if path.endswith('.TMP')]

    def put(self, name, magic, *words):
        data = b''.join(struct.pack('<II', word, ~word & 0xffffffff) for word in words)
        self.files[self.path(name)] = struct.pack('<I', magic) + data

    def change(self, kind, path):
        """Whether a change of the card happens. Every attempt is noted."""
        self.changes.append((kind, path))
        if self.cut is not None:
            self.cut -= 1
        return not self.locked and (self.cut is None or self.cut >= 0) and not (self.broken and self.broken in path)

    def attach(self, cam):
        text = lambda at: (lambda raw: raw[:raw.index(0)].decode())(bytes(cam.uc.mem_read(at, 64)))
        opened, handles, numbers = {}, {}, itertools.count(1)

        def begin(r):
            opened[r[0]] = text(r[1])
            return 0

        def open_file(r):
            data = self.files.get(opened[r[0]])
            if data is None:
                return self.MISSING
            cam.poke(r[0] + 24, len(data), 0)
            return self.DONE

        def read(r):
            data = self.files[opened[r[0]]][:r[2]]
            cam.uc.mem_write(cam.peek(r[1], 2)[1], data)
            cam.poke(r[3], len(data))
            return self.DONE

        def create(r):
            path = text(r[0])
            if not self.change('create', path):
                return -1
            self.files[path] = b''
            handles[handle := next(numbers)] = path
            return handle

        def write(r):
            length = 0 if self.full or not self.change('write', handles[r[0]]) else r[2]
            self.files[handles[r[0]]] = bytes(cam.uc.mem_read(cam.peek(r[1], 2)[1], length))
            cam.poke(r[3], length)
            return int(length != r[2])

        def remove(r):
            path = text(r[0])
            return int(not self.change('remove', path) or self.files.pop(path, None) is None)

        def rename(r):
            old, new = text(r[0]), text(r[1])
            if not self.change('rename', new) or old not in self.files or new in self.files:
                return 1
            self.files[new] = self.files.pop(old)
            return 0
        done = lambda r: self.DONE
        cam.native.update({at & ~1: job for at, job in {
            0x105bedc5: done, 0x104d3c01: begin, 0x104d3c05: open_file, 0x104d3d83: read, 0x104d3c91: done,
            0x1034fa29: done, 0x1034f9ed: done, 0x104d3ef1: lambda r: 1, 0x104d3ea5: done,
            0x105beb2b: create, 0x105bea79: write, 0x105be9dd: lambda r: 0, 0x105beb81: remove, 0x105beb5b: rename}.items()})


class CardCamera(Camera):
    """The same feature with the real settings files, started like the camera starts it."""
    real_card = True

    def __init__(self, card, dial=MODE_M):
        super().__init__()
        self.card, self.dial, self.clock = card, dial, 1500
        card.attach(self)
        self.call('extension_settings_init')
        assert self.call('z72_user_settings_load')
        self.call('test_start')

    def live(self, *buttons, idle=0):
        """One pass of live view, in the order of startup.c."""
        self.set('pressed', sum(1 << b for b in buttons))
        self.call('tele_input', WORK)
        self.set('pressed', 0)
        self.call('z72_user_settings_update')
        if not idle:
            self.call('tele_update')
        self.call('test_update')
        self.call('test_after', idle)
        self.clock = (self.clock + 100) & 0xffffffff
        return self.call('tele_choice')

    def wait(self, ms, idle=0):
        for _ in range(ms // 100):
            self.live(idle=idle)
        return self.call('tele_choice')


def setUpModule():
    Camera.build()
    CardCamera.build()


class CropWindows(unittest.TestCase):
    def test_teleconverter_windows(self):
        cam = Camera()
        for size in (FX, WIDE, DX):
            for area, factor in ((AREA_14, 1.4), (AREA_20, 2.0)):
                w, h, left, top = cam.crop(area, size)
                with self.subTest(size=size, factor=factor):
                    self.assertAlmostEqual(size[0] / w, factor, delta=0.05)
                    self.assertAlmostEqual(size[1] / h, factor, delta=0.06)
                    self.assertAlmostEqual(w / h, size[0] / size[1], delta=0.007)
                    self.assertEqual((2 * left + w, 2 * top + h), size)
                    self.assertEqual((left % 64, top % 2, w % 16, h % 8), (0, 0, 0, 0))
                    self.assertNotIn((w, h), STOCK_JPEG)

    def test_sizes_are_unique_so_playback_can_tell_them_apart(self):
        cam = Camera()
        tele = [cam.crop(a, s)[:2] for s in (FX, WIDE, DX) for a in (AREA_14, AREA_20)]
        shapes = [cam.crop(a, s) for s in (FX, WIDE) for a in range(1, 8)]
        self.assertEqual(len(set(tele)), len(tele))
        self.assertFalse(set(tele) & {c[:2] for c in shapes})

    def test_viewfinder_shapes_are_unchanged(self):
        cam = Camera()
        fx = [(8256, 3048), (5440, 5440), (6848, 5480), (7232, 5424), (8256, 4640), (8256, 4128), (8256, 3456)]
        wide = [(8256, 3048), (4544, 4544), (5696, 4560), (6080, 4560), (8256, 4640), (8256, 4128), (8256, 3456)]
        for size, table in ((FX, fx), (WIDE, wide)):
            for area, expected in enumerate(table, 1):
                self.assertEqual(cam.crop(area, size)[:2], expected)
        for area in range(1, 8):
            self.assertIsNone(cam.crop(area, DX))

    def test_other_sizes_are_never_cropped(self):
        cam = Camera()
        for size in STOCK_JPEG - {FX, WIDE, DX} | {(0, 0), RAW[FX]}:
            for area in range(11):
                self.assertIsNone(cam.crop(area, size), (area, size))
        for size in (FX, WIDE, DX):
            self.assertIsNone(cam.crop(0, size))
            self.assertIsNone(cam.crop(10, size))


class Jpeg(unittest.TestCase):
    REQUEST, SOURCE, DEST, RESULT = 0xb2b00000, 0xb2b01000, 0xb2b02000, 0xb2b03000

    def encode(self, area, size, declared=None, ok=1):
        cam, seen = Camera(), {}
        w, h = size
        pitch, y, uv = (w + 63) & ~63, 0xb3000000, 0xb8000000
        cam.uc.mem_write(self.SOURCE, struct.pack('<BBHHHHHHHIII', 1, 0, pitch, pitch, 0, 0, w, h, 0, 0, y, uv))
        cam.poke(self.REQUEST, self.SOURCE, self.DEST, *[0] * 9, self.RESULT)
        dw, dh = declared or size
        cam.uc.mem_write(self.DEST, struct.pack('<HHHHII', 0, dw, dh, 0, 0, 123456))
        cam.poke(self.RESULT, 1)

        def native(regs):
            surface = cam.peek(regs[0])[0]
            seen['surface'] = struct.unpack('<BBHHHHHHHIII', cam.uc.mem_read(surface, 0x1c))
            return ok
        cam.native[ENCODER & ~1] = native
        self.assertEqual(cam.call('test_jpeg', self.REQUEST, ENCODER, area), ok)
        self.assertEqual(cam.peek(self.REQUEST)[0], self.SOURCE)
        s = seen['surface']
        return s[6:8], (s[10] - y, s[11] - uv), struct.unpack('<HH', cam.uc.mem_read(self.DEST + 2, 4)), pitch

    def test_encoder_gets_the_centre(self):
        cam = Camera()
        for size in (FX, WIDE, DX):
            for area in (AREA_14, AREA_20):
                with self.subTest(size=size, area=area):
                    w, h, left, top = cam.crop(area, size)
                    surface, (dy, duv), recorded, pitch = self.encode(area, size)
                    self.assertEqual(surface, (w, h))
                    self.assertEqual(recorded, (w, h))
                    self.assertEqual(dy, top * pitch + left)
                    self.assertEqual(duv, dy)  # 4:2:2 keeps full chroma height
                    self.assertLessEqual(dy + (h - 1) * pitch + w, pitch * size[1])

    def test_anything_unexpected_is_saved_uncropped(self):
        for area, size, declared in ((AREA_14, (6192, 4128), None), (AREA_20, (5504, 5504), None),
                                     (AREA_14, FX, (6192, 4128)), (0, FX, None), (10, FX, None)):
            surface, moved, recorded, _ = self.encode(area, size, declared)
            self.assertEqual((surface, moved, recorded), (size, (0, 0), declared or size))

    def test_failed_encode_keeps_the_original_size(self):
        self.assertEqual(self.encode(AREA_20, FX, ok=0)[2], FX)


class RawTag(unittest.TestCase):
    PACKET, SETTINGS = 0xb2c00000, 0xb2c10000
    XMP = (b'<?xpacket begin="" id="W5M0MpCehiHzreSzNTczkc9d"?>\n<x:xmpmeta xmlns:x="adobe:ns:meta/"><rdf:RDF>'
           b'<rdf:Description/></rdf:RDF></x:xmpmeta>')
    END = b'<?xpacket end="w"?>'

    def write(self, capture, image_area, multiple=0):
        cam = Camera()
        packet = self.XMP + b' ' * (0x8000 - len(self.XMP) - len(self.END)) + self.END
        cam.image_area = image_area
        cam.call('z72_xpan_set_teleconverter', capture)
        cam.call('test_update')
        self.assertEqual(cam.call('z72_xpan_capture_area'), capture)
        cam.uc.mem_write(self.SETTINGS + 0x200, bytes([image_area]))
        cam.uc.mem_write(self.SETTINGS + 0x222, bytes([multiple]))

        def native(regs):
            cam.uc.mem_write(self.PACKET, packet)
            return 0x8000
        cam.native[NATIVE_XMP & ~1] = native
        self.assertEqual(cam.call('test_writer', self.SETTINGS, self.PACKET), 0x8000)
        out = bytes(cam.uc.mem_read(self.PACKET, 0x8000))
        self.assertTrue(out.endswith(self.END))
        return packet, out

    def test_crop_tag_matches_the_jpeg(self):
        cam = Camera()
        for image_area, size in AREAS.items():
            for area in (AREA_14, AREA_20):
                _, out = self.write(area, image_area)
                w, h, left, top = cam.crop(area, size)
                got = [float(re.search(rb'crs:Crop%s="([0-9.]+)"' % edge, out)[1]) for edge in (b'Left', b'Top', b'Right', b'Bottom')]
                for value, edge in zip(got, (left / size[0], top / size[1], (left + w) / size[0], (top + h) / size[1])):
                    self.assertAlmostEqual(value, edge, delta=2e-6)
                self.assertEqual(out.count(b'</rdf:RDF>'), 1)
                self.assertIn(b'</rdf:RDF></x:xmpmeta>', out)

    def test_no_tag_when_nothing_is_cropped(self):
        for area, image_area, multiple in ((0, 0, 0), (AREA_14, 8, 0), (AREA_20, 0, 1)):
            packet, out = self.write(area, image_area, multiple)
            self.assertEqual(packet, out)

    def test_raw_sizes(self):
        cam = Camera()
        pack = lambda s: s[0] | s[1] << 16
        for image, raw in RAW.items():
            self.assertEqual(cam.call('test_raw', *raw), pack(image))
        # No DX sample file was available. Accept any margin up to 64 pixels.
        for margin in ((0, 0), (32, 16), (64, 64)):
            self.assertEqual(cam.call('test_raw', DX[0] + margin[0], DX[1] + margin[1]), pack(DX))
        for other in ((6240, 4160), (4160, 2776), (5536, 5520), (8288, 5600), (8255, 5504), (160, 120), (0, 0)):
            self.assertEqual(cam.call('test_raw', *other), 0, other)


class Buttons(unittest.TestCase):
    FN1, FN2, OK = 0, 1, 12

    def camera(self):
        cam = Camera()
        self.assertEqual([cam.bind(ROLE_14, self.FN1), cam.bind(ROLE_20, self.FN2), cam.bind(ROLE_CYCLE, self.OK)], [1, 1, 1])
        return cam

    def test_each_key_toggles_its_own_factor(self):
        cam = self.camera()
        steps = [(self.FN1, X14), (self.FN1, OFF), (self.FN2, X20), (self.FN2, OFF),
                 (self.FN1, X14), (self.FN2, X20), (self.FN1, X14), (self.FN1, OFF)]
        for button, expected in steps:
            cam.frame(button)
            self.assertEqual(cam.call('tele_choice'), expected)
            self.assertEqual(cam.get('encoder_area'), (0, AREA_14, AREA_20)[expected])
            self.assertEqual(cam.call('z72_xpan_area'), (0, AREA_14, AREA_20)[expected])

    def test_cycle_key(self):
        cam = self.camera()
        seen = []
        for _ in range(4):
            cam.frame(self.OK)
            seen.append(cam.call('tele_choice'))
        self.assertEqual(seen, [X14, X20, OFF, X14])

    def test_stays_on_after_release_and_while_held(self):
        cam = self.camera()
        cam.frame(self.FN1)
        for _ in range(20):
            cam.frame()  # held or released: the camera reports no new press edge
            self.assertEqual(cam.call('tele_choice'), X14)

    def test_busy_screen_delays_and_menu_drops_a_press(self):
        cam = self.camera()
        cam.busy = 1
        cam.frame(self.FN1)
        self.assertEqual(cam.call('tele_choice'), OFF)
        cam.busy = 0
        cam.frame()
        self.assertEqual(cam.call('tele_choice'), X14)
        cam.busy = 1
        cam.frame(self.FN1)
        cam.busy = 0
        cam.set('live', 0)
        cam.frame()
        cam.set('live', 1)
        cam.frame()
        self.assertEqual(cam.call('tele_choice'), X14)

    def test_quick_presses_are_all_counted(self):
        for presses, expected in (((self.FN1, self.FN1), OFF), ((self.OK, self.OK), X20), ((self.FN1, self.FN2), X20),
                                  ((self.FN2, self.FN1, self.FN1), OFF), ((self.OK,) * 8, X20)):
            cam = self.camera()
            cam.busy = 1
            for button in presses:
                cam.frame(button)
            cam.busy = 0
            cam.frame()
            self.assertEqual(cam.call('tele_choice'), expected, presses)

    def test_opening_a_menu_drops_a_waiting_press(self):
        cam = self.camera()
        cam.busy = 1
        cam.frame(self.FN1)
        cam.set('live', 0)
        cam.call('tele_input', WORK)  # the GUI task does not run here
        cam.set('live', 1)
        cam.busy = 0
        cam.frame()
        self.assertEqual(cam.call('tele_choice'), OFF)

    def test_other_buttons_and_reassigned_keys_do_nothing(self):
        cam = self.camera()
        cam.frame(5)
        cam.set('owner', self.FN2)  # Fn1 now belongs to another function
        cam.frame(self.FN1)
        self.assertEqual(cam.call('tele_choice'), OFF)

    def test_assignments_are_saved_and_restored(self):
        cam = self.camera()
        self.assertEqual(cam.get('stored', 3), (1, 2, 1 << 12))
        saves = cam.get('saves')
        self.assertEqual((cam.bind(ROLE_14, self.FN1), cam.get('saves')), (1, saves))  # nothing changed, no card write
        self.assertEqual(cam.call('tele_save_button', ROLE_14, self.FN1, 0), 1)
        self.assertEqual(cam.call('tele_button', ROLE_14, self.FN1), 0)
        again = Camera()
        again.uc.mem_write(again.symbols['stored'], bytes(cam.uc.mem_read(cam.symbols['stored'], 12)))
        again.set('stored_count', 3)
        again.call('tele_load')
        self.assertTrue(again.call('tele_button', ROLE_20, self.FN2))
        again.set('save_ok', 0)
        self.assertEqual(again.bind(ROLE_14, 3), 0)
        self.assertEqual(again.call('tele_button', ROLE_14, 3), 0)

    def test_press_never_writes_the_card(self):
        cam = self.camera()
        saves = cam.get('saves')
        for _ in range(5):
            cam.frame(self.FN1)
        self.assertEqual(cam.get('saves'), saves)

    def test_older_host_firmware_stays_off(self):
        cam = Camera()
        cam.set('host_r5', 0)
        self.assertEqual(cam.bind(ROLE_14, self.FN1), 0)
        cam.call('tele_apply', X20)
        cam.call('test_update')
        self.assertEqual((cam.call('tele_choice'), cam.get('encoder_area')), (OFF, 0))


class Frame(unittest.TestCase):
    def test_frame_follows_what_is_recorded_in_a_burst(self):
        cam = Camera()
        cam.bind(ROLE_14, 0)
        cam.bind(ROLE_20, 1)
        cam.shooting(True)
        cam.frame(0)
        self.assertEqual(cam.call('z72_xpan_area'), 0)  # still recording full frames
        cam.shooting(False)
        cam.quiet()
        self.assertEqual(cam.call('z72_xpan_area'), AREA_14)
        cam.shooting(True)
        cam.frame(1)
        self.assertEqual(cam.call('z72_xpan_area'), AREA_14)
        cam.frame(1)
        self.assertEqual((cam.call('tele_choice'), cam.call('z72_xpan_area')), (OFF, AREA_14))
        cam.shooting(False)
        cam.quiet()
        self.assertEqual((cam.call('z72_xpan_area'), cam.get('encoder_area')), (0, 0))

    def test_shape_stays_visible_until_the_teleconverter_takes_over(self):
        cam = Camera()
        cam.bind(ROLE_14, 0)
        cam.call('test_shape', AREA_SQUARE, 1)
        cam.call('test_update')
        cam.shooting(True)
        cam.frame(0)
        self.assertEqual((cam.call('z72_xpan_area'), cam.get('encoder_area')), (AREA_SQUARE, AREA_SQUARE))
        cam.shooting(False)
        cam.quiet()
        self.assertEqual((cam.call('z72_xpan_area'), cam.get('encoder_area')), (AREA_14, AREA_14))

    def test_photos_still_being_processed_keep_their_crop(self):
        """The crop is read when a file is encoded, after the shutter is idle."""
        busy = {'exposure': lambda cam: (cam.shooting(True), cam.frame(), cam.shooting(False)),
                'file': lambda cam: cam.notice(0, 0x041b0090), 'raw file': lambda cam: cam.notice(0, 0x041b0030),
                'other file': lambda cam: cam.notice(0, 0x041b0095), 'closed file': lambda cam: cam.notice(1, 0x041f0002),
                'effects': lambda cam: (cam.set('grading', 1), cam.frame(), cam.set('grading', 0))}
        for name, happen in busy.items():
            for button, before, after in ((0, 0, AREA_14), (1, AREA_14, AREA_20), (0, AREA_14, 0)):
                cam = Camera()
                cam.bind(ROLE_14, 0)
                cam.bind(ROLE_20, 1)
                if before:
                    cam.frame(0)
                self.assertEqual(cam.get('encoder_area'), before)
                happen(cam)
                cam.frame(button)
                for _ in range(3):  # more files keep arriving
                    cam.clock = (cam.clock + DRAIN_MS - 200) & 0xffffffff
                    cam.frame()
                    self.assertEqual((cam.get('encoder_area'), cam.call('z72_xpan_area')), (before, before), name)
                    happen(cam)
                cam.quiet()
                self.assertEqual((cam.get('encoder_area'), cam.call('z72_xpan_area')), (after, after), name)

    def test_waits_the_full_time_at_any_clock_value(self):
        for start in (0, 1, 2, 7, 1000, 0x7fffffff, 0x80000000, 0xfffff900, 0xfffffffe, 0xffffffff):
            cam = Camera()
            cam.bind(ROLE_14, 0)
            cam.clock = start
            cam.notice(0, 0x041b0090)
            cam.frame(0)
            for passed, area in ((0, 0), (1, 0), (DRAIN_MS - 1, 0), (DRAIN_MS + 1, AREA_14)):
                cam.clock = (start + passed) & 0xffffffff
                cam.frame()
                self.assertEqual(cam.get('encoder_area'), area, (hex(start), passed))

    def test_change_is_immediate_when_nothing_was_taken(self):
        cam = Camera()
        cam.bind(ROLE_14, 0)
        for event in (0x041b0001, 0x041f0001):  # unrelated notices do not delay it
            cam.notice(0, event)
            cam.notice(1, event)
        cam.frame(0)
        self.assertEqual(cam.get('encoder_area'), AREA_14)

    def test_viewfinder_area_crop_keeps_its_own_timing(self):
        cam = Camera()
        cam.notice(0, 0x041b0090)
        cam.call('test_shape', AREA_SQUARE, 1)
        cam.call('test_update')
        self.assertEqual(cam.get('encoder_area'), AREA_SQUARE)

    def test_photos_are_only_cropped_together_with_their_previews(self):
        for works in range(8):
            cam = Camera()
            cam.set('preview_works', works)
            cam.frame()
            self.assertEqual(cam.get('preview_hooks'), 0)
            for area, factor in ((AREA_SQUARE, OFF), (AREA_20, X20)):
                cam.call('test_shape', AREA_SQUARE, 1)
                cam.call('tele_apply', factor)
                cam.quiet()
                self.assertEqual(cam.get('encoder_area'), area if works == 7 else 0, works)

    def test_previews_are_not_hooked_during_a_photo(self):
        cam = Camera()
        cam.call('tele_apply', X20)
        cam.shooting(True)
        cam.frame()
        self.assertEqual(cam.get('preview_hooks'), 0)
        cam.shooting(False)
        cam.quiet()
        self.assertGreater(cam.get('preview_hooks'), 0)
        self.assertEqual(cam.get('encoder_area'), AREA_20)

    def test_shape_stays_visible_if_the_teleconverter_cannot_crop(self):
        for reason in ('companion', 'image area'):
            cam = Camera()
            cam.set('encoder_ok', reason != 'companion')
            cam.image_area = 8 if reason == 'image area' else 0
            cam.call('test_shape', AREA_SQUARE, 0)
            cam.call('tele_apply', X14)
            cam.call('test_update')
            self.assertEqual(cam.call('z72_xpan_area'), AREA_SQUARE, reason)

    def test_no_crop_without_a_frame(self):
        cam = Camera()
        cam.set('hook_result', 0)
        cam.call('tele_apply', X14)
        cam.call('test_update')
        self.assertEqual((cam.get('encoder_area'), cam.call('z72_xpan_area')), (0, 0))
        cam.set('hook_result', 1)
        cam.call('test_update')
        self.assertEqual((cam.get('encoder_area'), cam.call('z72_xpan_area')), (AREA_14, AREA_14))

    def test_unsupported_image_area_shows_no_frame(self):
        cam = Camera()
        cam.image_area = 8
        cam.call('tele_apply', X14)
        cam.call('test_update')
        self.assertEqual(cam.call('z72_xpan_area'), 0)
        cam.image_area = 1
        cam.call('test_update')
        self.assertEqual((cam.call('z72_xpan_area'), cam.call('z72_xpan_live_source')), (AREA_14, DX[0] | DX[1] << 16))

    def test_saved_shape_returns_after_the_teleconverter(self):
        for crop in (0, 1):
            cam = Camera()
            cam.call('test_shape', AREA_SQUARE, crop)
            cam.call('test_update')
            self.assertEqual((cam.call('z72_xpan_area'), cam.get('encoder_area')), (AREA_SQUARE, AREA_SQUARE * crop))
            cam.call('tele_apply', X20)
            cam.call('test_update')
            self.assertEqual((cam.call('z72_xpan_area'), cam.get('encoder_area')), (AREA_20, AREA_20))
            self.assertEqual(cam.call('z72_xpan_selection'), AREA_SQUARE)
            cam.call('tele_apply', OFF)
            cam.call('test_update')
            self.assertEqual((cam.call('z72_xpan_area'), cam.get('encoder_area')), (AREA_SQUARE, AREA_SQUARE * crop))

    def test_drawn_frame_matches_the_crop(self):
        for image_area, size in AREAS.items():
            for view in ((720, 480), (1024, 682), (1280, 854)):
                for area, choice in ((AREA_14, X14), (AREA_20, X20)):
                    cam = Camera()
                    cam.image_area = image_area
                    cam.call('tele_apply', choice)
                    cam.call('test_update')
                    cam.call('test_bands', *view, area, WORK)
                    words = cam.peek(WORK, 16)
                    top, bottom, left, right = [words[i:i + 4] for i in range(0, 16, 4)]
                    w, h, x, y = cam.crop(area, size)
                    self.assertAlmostEqual((right[0] - left[2]) / view[0], w / size[0], delta=0.004)
                    self.assertAlmostEqual((bottom[1] - top[3]) / view[1], h / size[1], delta=0.005)
                    self.assertAlmostEqual(left[2] - left[0], view[0] - right[0], delta=1)
                    self.assertAlmostEqual(top[3], view[1] - bottom[1], delta=1)


class Overlay(unittest.TestCase):
    """A redraw of the whole overlay makes every control blink, so it needs a reason."""
    CLEAR, REFRESH, CANVAS, TABLE = 0x105a9669, 0x10554cf9, 0xc1000000, 0xb2d80000
    FN1, FN2, OK = 0, 1, 12

    def camera(self, area=0):
        cam = Camera()
        self.redraws = []
        cam.native.update({self.CLEAR & ~1: lambda r: self.redraws.append('clear') or 0,
                           self.REFRESH & ~1: lambda r: self.redraws.append('refresh') or 0,
                           0x106316d4: lambda r: 1, 0x1056a0da: lambda r: 1, 0x1062e288: lambda r: 0})
        cam.poke(0xb1808bd0, 1)               # graphics task
        cam.poke(0xb1808bf0, self.TABLE)      # its canvases: number 1 is the 720 x 480 overlay
        cam.poke(self.TABLE + 24, self.CANVAS, 0, 720 << 16, 480, 0, 0)
        cam.poke(0xb181d384, self.CANVAS)
        cam.poke(0xb23cd1d0, 0, 480 << 16 | 720)  # grid rectangle
        for role, button in ((ROLE_14, self.FN1), (ROLE_20, self.FN2), (ROLE_CYCLE, self.OK)):
            cam.bind(role, button)
        cam.call('test_bind')
        cam.call('test_shape', area, 0)
        self.settle(cam)
        self.redraws.clear()
        return cam

    def settle(self, cam, passes=5):
        for _ in range(passes):
            cam.frame()
            cam.clock = (cam.clock + 16) & 0xffffffff

    def press(self, cam, button):
        self.redraws.clear()
        cam.frame(button)
        self.settle(cam)
        return self.redraws

    def test_switching_an_enlarged_view_redraws_nothing(self):
        cam = self.camera()
        for button, factor in ((self.OK, X14), (self.OK, X20), (self.OK, OFF), (self.FN1, X14), (self.FN2, X20),
                               (self.FN1, X14), (self.FN1, OFF), (self.FN2, X20), (self.FN2, OFF)):
            self.assertEqual(self.press(cam, button), [], (button, factor))
            self.assertEqual((cam.call('tele_choice'), cam.call('tele_zoom_running')), (factor, factor != OFF))

    def test_view_keeps_its_factor_until_the_photos_are_finished(self):
        cam = self.camera()
        self.press(cam, self.FN1)
        for button, choice, area in ((self.FN2, X20, AREA_20), (self.FN2, OFF, 0)):
            before = cam.call('z72_xpan_capture_area')
            cam.notice(0, 0x041b0090)
            self.assertEqual(self.press(cam, button), [])
            self.assertEqual((cam.call('tele_choice'), cam.call('z72_xpan_area')), (choice, before))
            self.assertEqual((cam.call('tele_zoom_running'), cam.call('tele_status_icon', LCD)), (1, 505 + before - AREA_14))
            cam.quiet()
            self.settle(cam)
            self.assertEqual((self.redraws, cam.call('z72_xpan_area')), ([], area))

    def test_a_saved_shape_needs_one_redraw_each_way(self):
        cam = self.camera(AREA_SQUARE)
        for button in (self.OK, self.OK, self.OK, self.OK):
            shaded = cam.call('tele_choice') == OFF, cam.call('tele_choice') == X20  # leaving, coming back
            self.assertEqual(self.press(cam, button), ['clear', 'refresh'] * any(shaded))

    def test_a_waiting_crop_does_not_redraw_a_saved_shape(self):
        """A press right after a photo: nothing changes on screen before the crop does."""
        for shape in range(1, 8):
            with self.subTest(shape=shape):
                cam = self.camera(shape)
                cam.notice(0, 0x041b0090)
                self.assertEqual(self.press(cam, self.OK), [])
                self.assertEqual((cam.call('tele_choice'), cam.call('z72_xpan_area')), (X14, shape))
                cam.quiet()
                self.settle(cam)
                self.assertEqual((cam.call('z72_xpan_area'), self.redraws), (AREA_14, ['clear', 'refresh']))

    def test_a_display_without_enlarging_keeps_the_dark_frame(self):
        cam = self.camera()
        self.press(cam, self.FN1)
        self.settle(cam, 80)
        for button in (self.FN2, self.FN1):
            self.assertEqual(self.press(cam, button), ['clear', 'refresh'])
            self.redraws.clear()
            for _ in range(80):
                self.settle(cam, 1)
                self.assertEqual(cam.call('tele_zoom_running'), 0)
            self.assertEqual(self.redraws, [])

    def test_the_dark_frame_still_appears_when_enlarging_fails(self):
        cam = self.camera()
        self.assertEqual(self.press(cam, self.FN1), [])
        for _ in range(80):  # live view never sends an enlarged frame
            self.settle(cam, 1)
        self.assertEqual((cam.call('tele_zoom_running'), self.redraws), (0, ['clear', 'refresh']))
        self.assertEqual(self.press(cam, self.FN1), ['clear', 'refresh'])
        self.assertEqual(cam.call('z72_xpan_area'), 0)

    def test_a_busy_display_only_delays_the_redraw(self):
        cam = self.camera(AREA_SQUARE)
        cam.bind(ROLE_14, self.FN1)
        cam.call('tele_apply', X14)
        cam.busy = 1
        self.settle(cam)
        self.assertEqual(self.redraws, [])
        cam.busy = 0
        self.settle(cam)
        self.assertEqual(self.redraws, ['clear', 'refresh'])

    def test_indicator(self):
        cam = self.camera()
        icons = {OFF: (0, 0), X14: (505, 507), X20: (506, 508)}
        for button in (self.FN1, self.FN2, self.FN2, self.OK, self.OK, self.OK):
            self.press(cam, button)
            self.assertEqual(tuple(cam.call('tele_status_icon', output) for output in (LCD, EVF)), icons[cam.call('tele_choice')])
        cam.image_area = 8  # 1:1 is never cropped
        self.press(cam, self.FN1)
        self.assertEqual([cam.call('tele_choice')] + [cam.call('tele_status_icon', output) for output in (LCD, EVF)], [X14, 0, 0])


class Pictures(unittest.TestCase):
    def test_each_role_has_its_own_picture(self):
        cam = Camera()
        cam.call('test_bind')
        self.assertEqual([cam.call('test_role', role, 4) for role in (ROLE_14, ROLE_20, ROLE_CYCLE)], [500, 501, 502])

    def test_format_is_the_one_the_camera_draws(self):
        cam = Camera()
        seen = set()
        sizes = [(72, 36, 8, 0, 0)] * 5 + [(36, 36, 8, 6, 0)] * 2 + [(64, 36, 8, 6, 0)] * 2  # buttons, menu, rear screen, viewfinder
        for i, wanted in enumerate(sizes):
            entry = cam.call('test_icons', i)
            flags, length, a, b, data = cam.peek(entry, 5)
            png = bytes(cam.uc.mem_read(data, length))
            width, height, depth, color, _, _, interlace = struct.unpack('>IIBBBBB', png[16:29])
            kinds, at = [], 8
            while at < length:
                size, kind = struct.unpack_from('>I4s', png, at)
                self.assertEqual(zlib.crc32(png[at + 4:at + 8 + size]), struct.unpack_from('>I', png, at + 8 + size)[0])
                kinds.append(kind)
                if kind == b'IDAT':
                    pixels = zlib.decompress(png[at + 8:at + 8 + size])
                at += 12 + size
            self.assertEqual((flags, a, b, png[:8], kinds), (0x100 if i < 5 else 0, 0, 0, b'\x89PNG\r\n\x1a\n', [b'IHDR', b'IDAT', b'IEND']))
            mask = i < 5
            self.assertEqual((width, height, depth, color, interlace), wanted)
            self.assertEqual(len(pixels), height * (1 + width * (1 if mask else 4)))
            seen.add(pixels)
        self.assertEqual((len(seen), cam.call('test_icons', len(sizes))), (len(sizes), 0))


class UserModes(unittest.TestCase):
    """The real U1-U3 code, with the menu factor saved for M, U1 and U2 (None: never saved)."""
    def camera(self, m, u1, u2=None):
        cam = Camera()
        cam.poke(cam.symbols['cards'], *(0 if v is None else v + 1 for v in (m, u1, u2, None)))
        cam.bind(ROLE_14, 0)
        cam.bind(ROLE_20, 1)
        cam.call('z72_user_settings_load')
        cam.call('z72_user_settings_update')
        return cam

    def turn(self, cam, mode):
        cam.dial = mode
        cam.call('z72_user_settings_update')
        return cam.call('tele_choice')

    def test_power_on_restores_the_menu_factor(self):
        for factor in (OFF, X14, X20):
            self.assertEqual(self.camera(factor, None).call('tele_choice'), factor)

    def test_dial_restores_the_saved_factor_after_a_button(self):
        for m, u1, button in ((OFF, OFF, 0), (OFF, None, 0), (X20, X20, 1), (OFF, X20, 0), (X14, OFF, 1)):
            cam = self.camera(m, u1)
            cam.frame(button)
            self.assertNotEqual(cam.call('tele_choice'), m)
            self.assertEqual(self.turn(cam, U1), m if u1 is None else u1, (m, u1))
            cam.frame(button)
            self.assertEqual(self.turn(cam, MODE_M), m, (m, u1))

    def test_button_factor_stays_between_regular_modes_and_between_photos(self):
        cam = self.camera(OFF, X20)
        cam.frame(0)
        self.assertEqual([self.turn(cam, mode) for mode in (0, 1, 2, 3)], [X14] * 4)
        for _ in range(10):
            cam.call('z72_user_settings_update')
        self.assertEqual(cam.call('tele_choice'), X14)

    def test_save_user_settings_stores_the_menu_factor(self):
        cam = self.camera(X20, OFF)
        cam.frame(0)
        self.assertEqual(cam.call('test_save_user', 1), 1)
        self.assertEqual(cam.get('cards', 4)[:2], (X20 + 1, X20 + 1))


class Standby(unittest.TestCase):
    """A factor chosen with a button stays through standby. The camera may keep
    its memory while it sleeps, or load the module again. Both must work."""
    FN1, FN2, OK = 0, 1, 12
    KEY = {OFF: OK, X14: FN1, X20: FN2}
    MENU, LAST, KEYS = 0x31435444, 0x314c5444, 0x314b5444
    MINIMUM_MS = 1000  # far below the shortest standby timer

    def card(self, menu=None, u1=None, u2=None):
        card = Card()
        card.put('TELEKEYS.CFG', self.KEYS, 1 << self.FN1, 1 << self.FN2, 1 << self.OK)
        for name, factor in (('TELECONV.CFG', menu), ('U1\\TELECONV.CFG', u1), ('U2\\TELECONV.CFG', u2)):
            if factor is not None:
                card.put(name, self.MENU, factor)
        return card

    def start(self, card, dial=MODE_M):
        cam = CardCamera(card, dial)
        cam.live()
        return cam

    def writes(self, card):
        return [path for kind, path in card.changes if kind == 'create']

    def choose(self, cam, factor):
        while cam.call('tele_choice') != factor:
            cam.live(self.KEY[factor])

    def test_factor_returns_after_the_module_is_loaded_again(self):
        for menu, factor in ((None, X14), (None, X20), (OFF, X14), (OFF, X20), (X14, X20), (X14, OFF), (X20, OFF)):
            with self.subTest(menu=menu, factor=factor):
                card = self.card(menu)
                saved = card.read('TELECONV.CFG')
                cam = self.start(card)
                self.assertEqual(cam.call('tele_choice'), menu or OFF)
                self.choose(cam, factor)
                self.assertEqual(cam.wait(self.MINIMUM_MS), factor)
                for _ in range(3):  # and again after every later standby
                    cam = self.start(card)
                    area = (0, AREA_14, AREA_20)[factor]
                    self.assertEqual((cam.call('tele_choice'), cam.get('encoder_area'), cam.call('z72_xpan_area')), (factor, area, area))
                    self.assertEqual(cam.wait(self.MINIMUM_MS), factor)
                self.assertEqual(card.read('TELECONV.CFG'), saved)  # the menu file is left alone
                self.assertEqual(len(self.writes(card)), 1)

    def test_factor_stays_when_memory_is_kept(self):
        for asleep in (11_000, 3_600_000, 0x80000000, 0xfffffff0):
            card = self.card(OFF)
            cam = self.start(card)
            cam.live(self.FN1)
            cam.wait(self.MINIMUM_MS)
            cam.clock = (cam.clock + asleep) & 0xffffffff
            self.assertEqual(cam.wait(self.MINIMUM_MS), X14)
            self.assertEqual(cam.live(self.FN2), X20)
            self.assertEqual(cam.wait(self.MINIMUM_MS), X20)
            self.assertEqual((len(self.writes(card)), self.start(card).call('tele_choice')), (2, X20))

    def test_a_press_is_stored_soon_but_not_at_once(self):
        for idle in (0, 1):  # live view runs one of two passes
            card = self.card(OFF)
            cam = self.start(card)
            cam.live(self.FN1)
            cam.wait(300, idle)
            self.assertEqual(self.writes(card), [])
            cam.wait(self.MINIMUM_MS - 300, idle)
            self.assertEqual(self.writes(card), [card.path('TELELAST.TMP')])
            self.assertEqual(card.leftovers(), [])

    def test_only_the_gui_task_writes_after_its_live_pass(self):
        card = self.card(OFF)
        cam = self.start(card)
        cam.live(self.FN1)
        cam.clock += 60_000
        for name in ('tele_input', 'tele_update', 'z72_user_settings_update', 'test_update'):
            cam.call(name, 0)
        self.assertEqual(card.changes, [])
        cam.live()
        self.assertEqual(len(self.writes(card)), 1)

    def test_quick_presses_make_one_write(self):
        card = self.card(OFF)
        cam = self.start(card)
        for _ in range(16):
            cam.live(self.OK)
            cam.wait(200)
        self.assertEqual(self.writes(card), [])
        self.assertEqual(cam.wait(60_000), X14)
        self.assertEqual((len(self.writes(card)), self.start(card).call('tele_choice')), (1, X14))

    def test_going_back_before_the_write_writes_nothing(self):
        card = self.card(OFF)
        cam = self.start(card)
        cam.live(self.FN1)
        cam.wait(self.MINIMUM_MS)
        cam.live(self.FN2)
        cam.live(self.FN1)
        cam.wait(5000)
        self.assertEqual((len(self.writes(card)), self.start(card).call('tele_choice')), (1, X14))

    def test_the_dial_restores_the_saved_factor(self):
        """Turned while awake, asleep, or off. A button never changes the files of U1 to U3."""
        for u1, factor, dial in ((X14, X20, U1), (X20, OFF, U1), (X14, X20, MODE_M), (X20, X14, MODE_M)):
            for other, expected in {MODE_M: OFF, U1: u1, U2: OFF}.items():
                for turned in ('awake', 'asleep', 'reloaded'):
                    with self.subTest(u1=u1, dial=dial, other=other, turned=turned):
                        card = self.card(OFF, u1, OFF)
                        before = {path: data for path, data in card.files.items() if 'TELECONV' in path}
                        cam = self.start(card, dial)
                        self.choose(cam, factor)
                        cam.wait(self.MINIMUM_MS)
                        if other == dial:  # the dial has not moved
                            expected = factor
                        if turned == 'reloaded':
                            cam = self.start(card, other)
                        else:
                            cam.clock += 600_000 if turned == 'asleep' else 0
                            cam.dial = other
                            cam.live()
                        self.assertEqual(cam.call('tele_choice'), expected)
                        self.assertEqual(cam.wait(self.MINIMUM_MS), expected)
                        self.assertEqual(self.start(card, other).call('tele_choice'), expected)
                        # Back in the first position, the button factor is gone.
                        saved = {MODE_M: OFF, U1: u1, U2: OFF}[dial]
                        self.assertEqual(self.start(card, dial).call('tele_choice'), factor if other == dial else saved)
                        self.assertEqual({path: data for path, data in card.files.items() if 'TELECONV' in path}, before)

    def test_regular_modes_share_the_factor(self):
        card = self.card(OFF, X20)
        cam = self.start(card, 1)
        cam.live(self.FN1)
        cam.wait(self.MINIMUM_MS)
        self.assertEqual([self.start(card, dial).call('tele_choice') for dial in (0, 1, 2, 3)], [X14] * 4)

    def test_each_dial_position_wakes_with_its_own_factor(self):
        for dial, other in itertools.product((MODE_M, U1, U2, U3), repeat=2):
            card = self.card(OFF)
            cam = self.start(card, dial)
            cam.live(self.FN2)
            cam.wait(self.MINIMUM_MS)
            self.assertEqual(self.start(card, other).call('tele_choice'), X20 if other == dial else OFF, (dial, other))

    def test_a_turn_of_the_dial_drops_a_waiting_write(self):
        card = self.card(OFF, X20)
        cam = self.start(card)
        cam.live(self.FN1)
        cam.dial = U1
        self.assertEqual(cam.wait(5000), X20)
        self.assertEqual(card.changes, [])

    def test_there_and_back_on_the_dial_is_still_a_turn(self):
        for written in (True, False):  # with and without time to drop the record
            for reloaded in (False, True):
                card = self.card(OFF, X14)
                cam = self.start(card)
                cam.live(self.FN2)
                cam.wait(self.MINIMUM_MS)
                if reloaded:
                    cam = self.start(card)
                self.assertEqual(cam.call('tele_choice'), X20)
                card.broken = None if written else 'TELELAST'
                seen = []
                for cam.dial in (U1, MODE_M):
                    seen.append(cam.live())
                self.assertEqual((seen, cam.wait(5000)), ([X14, OFF], OFF), (written, reloaded))

    def confirm(self, cam, factor):
        """Pick a factor in the menu. Live view does not run there."""
        def copy(r):
            cam.uc.mem_write(r[0], bytes(cam.uc.mem_read(r[1], r[2])))
            return r[0]
        cam.native[Menu.COPY] = copy
        title, rows, maps, events = (Menu.MAP + n for n in (0, 0x100, 0x200, 0x300))
        cam.poke(Menu.STOCK, 1, 2, title, rows, maps, 0x70002)
        cam.poke(maps, events)
        cam.poke(events, 0x257, 0x1111, 0x2222, 0x3333)
        header = cam.call('test_page')
        cam.symbols = {**cam.symbols, 'confirm': cam.peek(cam.peek(cam.peek(header + 16)[0] + 4 * factor)[0] + 4)[0] & ~1}
        return cam.call('confirm', 0, 0, 0, 0)

    def test_a_menu_choice_wins(self):
        for dial, name in ((MODE_M, 'TELECONV.CFG'), (U1, 'U1\\TELECONV.CFG')):
            for saved, button, menu in itertools.product((OFF, X14, X20), repeat=3):
                if button == saved:
                    continue
                for waited in (0, self.MINIMUM_MS):
                    with self.subTest(dial=dial, saved=saved, button=button, menu=menu, waited=waited):
                        card = self.card(saved, saved)
                        cam = self.start(card, dial)
                        self.choose(cam, button)
                        cam.wait(waited)
                        self.assertEqual((self.confirm(cam, menu), cam.call('tele_choice')), (0, menu))
                        # The camera goes to sleep in the menu, without another live pass.
                        self.assertEqual(struct.unpack_from('<I', card.read(name), 4)[0], menu)
                        self.assertEqual(self.start(card, dial).call('tele_choice'), menu)
                        self.assertEqual(cam.wait(self.MINIMUM_MS), menu)
                        self.assertEqual(self.start(card, dial).call('tele_choice'), menu)

    def test_a_menu_choice_that_cannot_be_saved_changes_nothing(self):
        for waited in (0, self.MINIMUM_MS):
            card = self.card(OFF)
            cam = self.start(card)
            cam.live(self.FN1)
            cam.wait(waited)
            card.locked = True
            self.assertEqual((self.confirm(cam, X20), cam.call('tele_choice')), (1, X14))
            card.locked = False
            self.assertEqual(cam.wait(self.MINIMUM_MS), X14)
            self.assertEqual(self.start(card).call('tele_choice'), X14)

    def test_a_menu_choice_before_the_first_live_view_wins(self):
        card = self.card(OFF)
        card.put('TELELAST.CFG', self.LAST, X20 + 1)
        cam = CardCamera(card)
        self.assertEqual(self.confirm(cam, X14), 0)
        self.assertEqual(cam.wait(self.MINIMUM_MS), X14)
        self.assertEqual(self.start(card).call('tele_choice'), X14)

    def test_a_menu_choice_wins_even_if_the_old_factor_cannot_be_dropped(self):
        card = self.card(OFF, OFF)
        card.put('TELELAST.CFG', self.LAST, X20 + 1 | 1 << 4)  # 2.0x, chosen in U1
        card.broken = 'TELELAST'
        cam = CardCamera(card)
        self.assertEqual((self.confirm(cam, X14), cam.wait(5000)), (0, X14))
        cam.dial = U1
        self.assertEqual((cam.live(), cam.wait(5000)), (OFF, OFF))
        self.assertEqual(len(self.writes(card)), 1 + 2 + 2)  # the menu file, then two tries for each change

    def test_nothing_is_written_while_a_photo_begins(self):
        card = self.card(OFF)
        cam = self.start(card)
        cam.live(self.FN1)
        cam.clock += 60_000
        cam.call('test_update')
        cam.shooting(True)
        cam.call('test_after', 0)
        self.assertEqual(card.changes, [])

    def test_nothing_is_written_at_a_bad_moment(self):
        moments = {
            'taking a photo': (lambda cam: cam.shooting(True), lambda cam: cam.shooting(False)),
            'photo finished': (lambda cam: cam.notice(1, 0x041f0002), lambda cam: None),
            'writing a photo': (lambda cam: cam.notice(0, 0x041b0090), lambda cam: None),
            'effects': (lambda cam: cam.set('grading', 1), lambda cam: cam.set('grading', 0)),
            'busy screen': (lambda cam: setattr(cam, 'busy', 1), lambda cam: setattr(cam, 'busy', 0)),
            'menu or playback': (lambda cam: cam.set('live', 0), lambda cam: cam.set('live', 1)),
            'turning off': (lambda cam: cam.poke(0xb2098508, 0x100), lambda cam: cam.poke(0xb2098508, 0))}
        for name, (begin, end) in moments.items():
            for idle in (0, 1):
                with self.subTest(moment=name, idle=idle):
                    card = self.card(OFF)
                    cam = self.start(card)
                    cam.live(self.FN1)
                    for _ in range(50):
                        begin(cam)
                        cam.wait(1000, idle)
                        self.assertEqual(card.changes, [])
                    end(cam)
                    self.assertEqual(cam.wait(DRAIN_MS + 500), X14)
                    self.assertEqual((len(self.writes(card)), self.start(card).call('tele_choice')), (1, X14))

    def test_a_card_that_cannot_be_written_is_left_alone(self):
        for fault in ('locked', 'full'):
            card = self.card(OFF)
            cam = self.start(card)
            setattr(card, fault, True)
            cam.live(self.FN1)
            self.assertEqual(cam.wait(120_000), X14)  # it still works
            self.assertEqual((len(self.writes(card)), card.leftovers()), (2, []), fault)
            setattr(card, fault, False)
            cam.wait(120_000)
            self.assertEqual(len(self.writes(card)), 2)
            cam.live(self.FN2)  # the next press tries again
            cam.wait(self.MINIMUM_MS)
            self.assertEqual((len(self.writes(card)), self.start(card).call('tele_choice')), (3, X20), fault)

    def test_the_second_try_waits_as_well(self):
        card = self.card(OFF)
        cam = self.start(card)
        card.locked = True
        begun, tries = cam.clock, []
        cam.live(self.FN1)
        for _ in range(30):
            count, now = len(self.writes(card)), cam.clock
            cam.live()
            tries += [now - begun] * (len(self.writes(card)) - count)
        self.assertEqual(tries, [400, 800])

    def test_a_short_fault_gets_a_second_try(self):
        card = self.card(OFF)
        cam = self.start(card)
        cam.live(self.FN1)
        card.full = True
        for _ in range(9):
            if not self.writes(card):
                cam.live()
        card.full = False
        cam.wait(self.MINIMUM_MS)
        self.assertEqual((len(self.writes(card)), self.start(card).call('tele_choice')), (2, X14))

    def test_power_lost_during_the_write(self):
        """The next start finds the old factor or the new one, and no other."""
        for old in (None, X14):
            seen = set()
            for cut in range(8):
                card = self.card(OFF)
                cam = self.start(card)
                if old:
                    self.choose(cam, old)
                    cam.wait(self.MINIMUM_MS)
                self.choose(cam, X20)
                card.cut = cut
                cam.wait(self.MINIMUM_MS)
                card.cut = None
                again = self.start(card)
                seen.add(again.call('tele_choice'))
                self.assertIn(again.call('tele_choice'), (old or OFF, X20), cut)
                self.choose(again, X20 if again.call('tele_choice') != X20 else X14)
                again.wait(self.MINIMUM_MS)
                self.assertEqual(self.start(card).call('tele_choice'), again.call('tele_choice'))
                self.assertEqual(card.leftovers(), [])
            self.assertEqual(seen, {old or OFF, X20})

    def test_an_unknown_record_counts_as_none(self):
        good = struct.pack('<III', self.LAST, X20 + 1, ~(X20 + 1) & 0xffffffff)
        records = {'empty': b'', 'cut': good[:8], 'long': good + bytes(8), 'other file': b'XXXX' + good[4:],
                   'damaged': good[:4] + b'\x02' + good[5:]}
        for word in (4, 5, 15, 0x10, 0x14, 0x41, 0x43, 0x101, 0x80000003, 0xffffffff):
            records[hex(word)] = struct.pack('<III', self.LAST, word, ~word & 0xffffffff)
        for name, data in records.items():
            for menu in (OFF, X14):
                with self.subTest(record=name, menu=menu):
                    card = self.card(menu)
                    card.files[card.path('TELELAST.CFG')] = data
                    cam = self.start(card)
                    self.assertEqual((cam.call('tele_choice'), cam.wait(5000)), (menu, menu))
                    self.assertEqual(card.changes, [])
                    cam.live(self.FN2)
                    cam.wait(self.MINIMUM_MS)
                    self.assertEqual(self.start(card).call('tele_choice'), X20)

    def test_older_host_firmware_ignores_the_record(self):
        card = self.card(OFF)
        card.put('TELELAST.CFG', self.LAST, X20 + 1)
        cam = CardCamera(card)
        cam.set('host_r5', 0)
        self.assertEqual((cam.live(), cam.wait(5000)), (OFF, OFF))
        self.assertEqual(card.changes, [])

    def test_photos_keep_their_crop_when_the_factor_returns(self):
        card = self.card(OFF)
        card.put('TELELAST.CFG', self.LAST, X20 + 1)
        cam = CardCamera(card)
        cam.shooting(True)  # the press that woke the camera also takes a photo
        self.assertEqual((cam.live(), cam.get('encoder_area')), (X20, 0))
        cam.shooting(False)
        cam.wait(DRAIN_MS - 200)
        self.assertEqual(cam.get('encoder_area'), 0)
        cam.wait(500)
        self.assertEqual(cam.get('encoder_area'), AREA_20)


class Menu(unittest.TestCase):
    COPY, STOCK, MAP = 0x10360fac, 0xb18545fc, 0xb2d00000

    def setUp(self):
        self.cam = cam = Camera()

        def copy(r):
            cam.uc.mem_write(r[0], bytes(cam.uc.mem_read(r[1], r[2])))
            return r[0]
        cam.native.update({self.COPY: copy})
        title, rows, maps, events = (self.MAP + n for n in (0, 0x100, 0x200, 0x300))
        cam.poke(self.STOCK, 1, 2, title, rows, maps, 0x70002)
        cam.poke(maps, events)
        for i, event in enumerate((0x257, 0x25c, 0x27d, 0x252, 0x27f, 0x31a)):
            cam.poke(events + 16 * i, event, 0x1111, 0x2222, 0x3333)

    def test_value_shows_the_factor_as_a_picture(self):
        """In the text slot, the point takes the place of a digit: 2. 0x."""
        cam = self.cam
        cam.call('test_bind')
        self.assertEqual(cam.call('test_text'), 0)
        for choice, picture in ((OFF, 0xd1), (X14, 503), (X20, 504), (OFF, 0xd1)):
            cam.call('tele_apply', choice)
            self.assertEqual(cam.call('test_value'), picture)

    def test_choice_page(self):
        cam = self.cam
        header = cam.call('test_page')
        rows, maps, count = cam.peek(header + 12, 3)
        self.assertEqual(count, 0x30003)
        self.assertEqual([cam.peek(rows + 28 * i)[0] for i in range(3)], [0x17a, 201, 202])
        self.assertEqual([cam.peek(rows + 28 * i + 24)[0] for i in range(3)], [0x37d0, 0x37d1, 0x37d2])
        for row in (X14, X20, OFF):
            events = cam.peek(maps + 4 * row)[0]
            confirm = {cam.peek(events + 16 * i + 4)[0] for i in range(3)}
            self.assertEqual(len(confirm), 1)
            cam.symbols = {**cam.symbols, 'confirm': confirm.pop() & ~1}
            self.assertEqual(cam.call('confirm', 0, 0, 0, 0), 0)
            self.assertEqual((cam.call('tele_choice'), cam.get('saved_choice')), (row, row))
            for i in (3, 4):
                self.assertEqual(cam.peek(events + 16 * i, 4)[1:], (0, 0, 0x430))
        cam.set('save_ok', 0)
        cam.symbols['confirm'] = cam.peek(cam.peek(maps + 4 * X20)[0] + 4)[0] & ~1
        self.assertEqual((cam.call('confirm', 0, 0, 0, 0), cam.call('tele_choice')), (1, OFF))
        self.assertEqual((cam.call('test_open'), cam.get('opened')), (7, header))

    def test_button_roles(self):
        cam = self.cam
        cam.call('test_bind')
        roles = [[cam.call('test_role', role, what) for what in range(4)] for role in range(3)]
        self.assertEqual(roles, [[100, 100, 0, 1], [101, 101, 0, 2], [102, 102, 0, 99]])
        self.assertTrue(cam.call('test_visible'))
        old = Camera()
        old.set('host_r5', 0)
        old.call('test_bind')
        self.assertFalse(old.call('test_visible'))
        self.assertEqual([old.call('test_role', role, 2) for role in range(3)], [1 << 31] * 3)


if __name__ == '__main__':
    unittest.main()
