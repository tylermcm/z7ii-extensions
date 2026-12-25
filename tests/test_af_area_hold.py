# SPDX-License-Identifier: MIT
"""Execute the compiled "Hold: AF area + AF-ON" button role on ARM.

Run with Python + Unicorn and clang/lld on PATH. No firmware bytes: camera
state is synthetic memory at the documented C 1.70 addresses, and the native
property and AF-ON functions are Python stand-ins. The area switch, the
extension areas, the button code and the AF-ON engine are the shipped sources.
"""
import os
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
PACKET, ARGS = 0xb2a00000, 0xb2a01000
FN1, FN2, AF_ON, PLAY = 0, 1, 2, 5
GROUPS = {FN1: (0x04, 0x4000), FN2: (0x2c, 0x4000), AF_ON: (0x04, 0x200000), PLAY: (0x18, 2)}
PINPOINT, SINGLE, DYNAMIC, WIDE_S, WIDE_L, WIDE_PEOPLE, WIDE_ANIMALS, AUTO, AUTO_PEOPLE, AUTO_ANIMALS = range(1, 11)
C1, TRACKING, BIRD_WIDE, BIRD_AUTO = 11, 13, 14, 15
AREA, WIDE_SUBJECT, AUTO_SUBJECT, FOCUS_MODE = 0x56c, 0x58a, 0x58b, 0x56b
RAW = {PINPOINT: (0,), SINGLE: (1,), DYNAMIC: (2,), WIDE_S: (3,), WIDE_L: (4, 0), WIDE_PEOPLE: (4, 1),
       WIDE_ANIMALS: (4, 2), AUTO: (6, 0), AUTO_PEOPLE: (6, 1), AUTO_ANIMALS: (6, 2), C1: (4, 1), BIRD_WIDE: (4, 1), BIRD_AUTO: (6, 1)}
AF_S, AF_C, MF = 1, 2, 4
MODE_M, U1 = 3, 7
MENU, PLAYBACK, REVIEW, MOVIE, OUTPUT, SCENE = 0xb1824f0c, 0xb1828174, 0xb181dabc, 0xb25519b8, 0xb181d3a4, 0xb181da91
PHASE, AFON_GATE, AFON_KEY, POWER_OFF = 0xb23f6a80, 0xb23f7ee0, 0xb18698f4, 0xb2098509
AFON_DOWN, AFON_UP = 0x1022d0a7, 0x1022d08f
SEEDS = int(os.environ.get('SEEDS', 60))

UNITS = {
    'photo_af': '#include "../sdk/menu/photo_af.c"\n',
    'borrow': '#include "../sdk/menu/photo_af_borrow.c"\n',
    'f2': r'''
#define z72_f2_active_target real_active_target
#include "../sdk/menu/f2_menu.c"
#undef z72_f2_active_target
u32 z72_f2_active_target(const struct z72_f2_action *a,u32 b) { return available(a,b) ? a->target(b) : 0; }
''',
    'input': '#include "../plugins/af_area_shortcut/input.c"\n',
    'hold': '#include "../plugins/af_area_shortcut/hold.c"\n',
    'settings': '#include "../plugins/af_area_shortcut/settings.c"\n',
    'menu': '#include "../plugins/af_area_shortcut/menu.c"\n',
    'bird': '#include "../plugins/bird_af/areas.c"\n',
    'wide': '#include "../plugins/custom_wide_af/presets.c"\n',
    'tracking': '#include "../plugins/subject_tracking/tracking.c"\n',
    'engine': r'''
#include "../plugins/trap_focus/capture.c"
void test_poll(void) { trap_poll_input(0); }
z72_u32 test_shutter(z72_u32 callback) { return (z72_u32)trap_shutter_event(callback); }
void test_ready(void) { STORE(trap_ready,1); }
z72_u32 test_claimed(void) { return (z72_u32)trap_capture_owned(); }
''',
    'stubs': r'''
#include "photo_af.h"
#include "extension_settings.h"
#include "../plugins/custom_wide_af/wide.h"
#include "../plugins/custom_wide_af/subject.h"
#include "../plugins/trap_focus/trap.h"
#include "../plugins/bird_af/bird_af.h"
#include "diagnostics.h"
extern __attribute__((visibility("hidden"))) const struct z72_feature z72_af_area_shortcut,z72_subject_tracking,z72_custom_wide_af,z72_bird_af;
const struct z72_feature *const z72_feature_registry[]={&z72_af_area_shortcut,&z72_subject_tracking,&z72_custom_wide_af,&z72_bird_af};
z72_u32 saves,save_ok=1,armed,stored[3],stored_count,geometry,bird_area;
int extension_settings_save(const struct extension_settings_file *s,z72_u32 v) { (void)s; (void)v; if (!save_ok) return 0; ++saves; return 1; }
int extension_settings_select(struct extension_settings_file *s) { (void)s; return -1; }
int extension_settings_save_record(const struct extension_settings_file *s,const z72_u32 *w,z72_u32 n,extension_record_valid valid)
{
    (void)s;
    if (!save_ok || !valid(w,n)) return 0;
    for (z72_u32 i=0;i<n;++i) stored[i]=w[i];
    stored_count=n; ++saves; return 1;
}
z72_u32 extension_settings_load_record(struct extension_settings_file *s,z72_u32 *w,z72_u32 n,extension_record_valid valid)
{
    (void)s;
    if (!stored_count || !valid(stored,stored_count) || stored_count>n) return 0;
    for (z72_u32 i=0;i<stored_count;++i) w[i]=stored[i];
    return stored_count;
}
const struct z72_subject_af_detector bird_detector={0};
int bird_af_prepare(void) { return 1; }
void z72_subject_af_set(const struct z72_subject_af_detector *d,z72_u32 area) { (void)d; bird_area=area; }
z72_u32 wide_geometry_set(z72_u32 w,z72_u32 h) { geometry=w|(h<<8); return 0; }
z72_u32 wide_geometry_clear(void) { geometry=0; return 0; }
z72_u32 wide_geometry_ready(void) { return 1; }
z72_u32 wide_display_ready(void) { return 1; }
void wide_display_install(void) {}
void wide_display_update(void) {}
extern const struct z72_diagnostics_source wide_display_diagnostics;
const struct z72_diagnostics_source wide_display_diagnostics={0};
void __aeabi_memclr8(void *to,z72_u32 n) { for (volatile unsigned char *p=to;n--;) *p++=0; }
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup wide_menu;
const struct z72_feature_setup wide_menu={0};
int z72_photo_af_hud_ready(void) { return 1; }
int auto_armed(void) { return (int)armed; }
z72_u32 trap_options(void) { return TRAP_DEFAULT; }
const struct z72_feature_setup trap_menu={0};
const struct extension_settings_profile trap_settings_profiles[]={{0}};
z72_u32 mf_session(void) { return 0; }
int mf_rangefinder_state(z72_u32 t) { (void)t; return 0; }
int z72_photo_capture_owned(const struct z72_feature *f) { (void)f; return 0; }
void z72_photo_menu_refresh_status(const struct z72_feature_setup *s) { (void)s; }
void z72_shutter_notify(z72_u32 e) { (void)e; }
int z72_shutter_input_ready(void) { return 1; }
int z72_shutter_input_install(void) { return 1; }
void z72_features_observe_input(z72_u32 p) { (void)p; }
z72_u32 z72_setup_menu_open(const z72_u32 *h,const z72_u32 *c) { (void)c; return (z72_u32)h; }
void z72_diagnostics_u32(struct z72_diagnostic_log *log,const char *key,z72_u32 value) { (void)log; (void)key; (void)value; }
void test_start(void) { (void)z72_photo_af_prepare(); z72_af_area_shortcut.load_settings(); }
void test_input(z72_u32 packet) { z72_af_area_shortcut.observe_input(packet); }
void test_gui(void) { for (z72_u32 i=0;i<sizeof(z72_feature_registry)/sizeof(*z72_feature_registry);++i) z72_feature_registry[i]->update_live(); }
int af_hold_save(z72_u32,z72_u32); z72_u32 af_hold_target(z72_u32); void af_hold_load(void);
int test_bind(z72_u32 button,z72_u32 target) { return af_hold_save(button,target); }
z72_u32 test_bound(z72_u32 button) { return af_hold_target(button); }
/* As after power-on or a U-mode change: the saved bird area waits to resume. */
int test_bird_saved(z72_u32 area) { return z72_bird_af.settings_profiles[0].restore(&area,1); }
int test_tracking_saved(z72_u32 on) { return z72_subject_tracking.settings_profiles[0].restore(&on,1); }
''',
}
EXPORTS = ('test_start', 'test_input', 'test_gui', 'test_poll', 'test_shutter', 'test_ready', 'test_claimed', 'test_bind',
           'test_bound', 'test_bird_saved', 'test_tracking_saved', 'z72_photo_af_select', 'z72_photo_af_current', 'z72_photo_af_borrowed',
           'z72_photo_af_borrow_menu', 'z72_photo_af_leave_extensions', 'saves', 'save_ok', 'armed', 'stored', 'stored_count',
           'geometry', 'bird_area', 'refused_reason', 'af_hold_load', 'af_hold_down', 'af_hold_action')


class Camera:
    image = symbols = None

    @classmethod
    def build(cls):
        flags = ['--target=arm-none-eabi', '-mcpu=cortex-a9', '-mthumb', '-mfloat-abi=soft', '-Os', '-ffreestanding',
                 '-fno-builtin', '-fno-stack-protector', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                 *(f'-I{path}' for path in sorted(SDK.iterdir()) if path.is_dir())]
        with tempfile.TemporaryDirectory() as folder:
            Path(folder, 'feature_registry.h').write_text('#define Z72_FEATURE_COUNT 4u\n')
            jobs, objects = [], []
            for name, text in UNITS.items():
                source, out = Path(folder, name + '.c'), Path(folder, name + '.o')
                source.write_text(text)
                objects.append(str(out))
                jobs.append(subprocess.Popen(['clang', *flags, f'-I{folder}', '-iquote', str(ROOT / 'extensions/tools'),
                                              '-ffunction-sections', '-fdata-sections', '-c', str(source), '-o', str(out)]))
            if any([job.wait() for job in jobs]):
                raise RuntimeError('fixture does not compile')
            elf = Path(folder, 'test.elf')
            subprocess.run(['ld.lld', '-Ttext', hex(BASE), '--gc-sections', '-e', 'test_gui', '-z', 'max-page-size=4096',
                            *(f'--undefined={n}' for n in EXPORTS), *objects, '-o', str(elf)], check=True)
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

    def __init__(self, area=SINGLE, focus=AF_C, fn1=AUTO_PEOPLE, fn2=None, mode=MODE_M):
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        for start, length in ((BASE, 0x200000), (STACK - 0x100000, 0x200000), (STOP, 0x1000),
                              (0x10000000, 0x2000000), (0xb0000000, 0x6000000)):
            uc.mem_map(start, length)
        for address, data in self.image:
            uc.mem_write(address, data)
        self.banks = {slot: {AREA: 1, WIDE_SUBJECT: 1, AUTO_SUBJECT: 1} for slot in ('M', 'U1')}
        self.shared = {FOCUS_MODE: focus, 0x114f: 9}
        self.mode, self.busy, self.clock = mode, 0, 0xfffffe00  # the clock wraps soon
        self.down, self.log, self.posted, self.keys = False, [], [], set()
        self.native = {0x1063c7d4: self._get, 0x1063c7e0: self._set, 0x10580590: self._blocked,
                       0x106355a0: lambda r: self.busy, 0x1062e59c: lambda r: self.clock, 0x1052336a: lambda r: 1,
                       AFON_DOWN & ~1: lambda r: self._af_on(True), AFON_UP & ~1: lambda r: self._af_on(False),
                       0x10228d3a: self._post, 0x1061dcbe: lambda r: 0, 0x10633290: lambda r: 1,
                       0x10554cf8: lambda r: 0, 0x10553eec: lambda r: 0, 0x106332fe: lambda r: 0}
        uc.hook_add(UC_HOOK_CODE, self._native, begin=0x10000000, end=0x10ffffff)
        self.poke(0xb202f728, 0xb1821b1c)
        self.poke(OUTPUT, 1)
        self.byte(PHASE, 2)
        self.call('test_start')
        self.call('test_ready')
        self.pick(area)
        for button, target in ((FN1, fn1), (FN2, fn2)):
            if target:
                assert self.call('test_bind', button, target) == 1
        self.steps(30)  # the dial position settles
        self.log.clear()
        self.set('saves', 0)

    # Native stand-ins
    @property
    def bank(self): return self.banks['U1' if self.mode == U1 else 'M']
    def _get(self, r):
        return self.mode if r[0] == 0 else self.bank[r[0]] if r[0] in self.bank else self.shared.get(r[0], 0)

    def _set(self, r):
        (self.bank if r[0] in self.bank else self.shared)[r[0]] = r[1]
        if r[0] == AREA:
            self.log.append(('area', r[1]))
        return 0

    def _blocked(self, r):
        if r[0] == 0x44:
            return self.shared[FOCUS_MODE] == MF
        return self.shared[FOCUS_MODE] != (AF_S if r[0] == 0x45 else AF_C)

    def _af_on(self, down):
        assert down != self.down, 'AF-ON sent twice'
        self.down = down
        self.log.append(('focus', self.native_area()) if down else ('stop', None))
        return 0

    def _post(self, r):
        self.posted.append((r[0], bytes(self.uc.mem_read(r[1], r[2]))))
        return 0

    def _native(self, uc, address, size, user):
        regs = [uc.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        uc.reg_write(UC_ARM_REG_R0, self.native[address](regs) & 0xffffffff)
        back = uc.reg_read(UC_ARM_REG_LR)
        uc.reg_write(UC_ARM_REG_CPSR, uc.reg_read(UC_ARM_REG_CPSR) | 0x20)
        uc.reg_write(UC_ARM_REG_PC, back)

    def run(self, address, *args):
        for i, value in enumerate(args):
            self.uc.reg_write(UC_ARM_REG_R0 + i, value & 0xffffffff)
        self.uc.reg_write(UC_ARM_REG_SP, STACK)
        self.uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        self.uc.emu_start(address | 1, STOP, count=20_000_000)
        assert self.uc.reg_read(UC_ARM_REG_PC) == STOP, 'did not return'
        return self.uc.reg_read(UC_ARM_REG_R0)

    def call(self, name, *args): return self.run(self.symbols[name], *args)
    def poke(self, address, *words): self.uc.mem_write(address, struct.pack(f'<{len(words)}I', *words))
    def byte(self, address, value): self.uc.mem_write(address, bytes([value]))
    def set(self, name, value): self.poke(self.symbols[name], value)
    def get(self, name): return struct.unpack('<I', self.uc.mem_read(self.symbols[name], 4))[0]

    # The three tasks
    def input_task(self):
        while self.posted:
            function, data = self.posted.pop(0)
            self.uc.mem_write(ARGS, data)
            self.run(function, ARGS)

    def gui(self): self.call('test_gui')
    def poll(self):
        self.input_task()
        self.call('test_poll')

    def step(self, gui=True):
        self.clock = (self.clock + 16) & 0xffffffff
        self.poll()
        if gui and not self.menu_open:
            self.gui()
        self.poll()

    def steps(self, count):
        for _ in range(count):
            self.step()

    # The photographer
    @property
    def menu_open(self): return self.uc.mem_read(MENU, 1)[0] == 1

    def report(self, pressed=(), released=(), omit=False):
        """One input report. The held state of the other keys can be missing."""
        words = [0] * (0x100 // 4)
        before = set(self.keys)
        self.keys = (self.keys | set(pressed)) - set(released)
        for key, (offset, mask) in GROUPS.items():
            at = offset // 4
            now, was = key in self.keys, key in before
            if omit:
                continue
            words[at] |= mask * now
            words[at + 1] |= mask * was
            words[at + 3] |= mask * (key in pressed)
            words[at + 4] |= mask * (key in released)
        self.poke(PACKET, *words)
        self.call('test_input', PACKET)

    def press(self, *keys): self.report(pressed=keys)
    def release(self, *keys): self.report(released=keys)

    def af_on_button(self, down):
        """The real button: its handler runs unless the engine claims the edge."""
        self.poke(AFON_KEY, int(down))
        if down:
            if not self.call('test_shutter', AFON_DOWN):
                assert not self.down
                self.down = True
        else:
            self.down = False

    def pick(self, target): assert self.call('z72_photo_af_select', target) == 1
    def area(self): return self.call('z72_photo_af_current')

    def native_area(self):
        area = self.bank[AREA]
        raw = (area, self.bank[WIDE_SUBJECT]) if area == 4 else (area, self.bank[AUTO_SUBJECT]) if area == 6 else (area,)
        return next(i for i in range(1, 11) if RAW[i] == raw)

    def shooting(self, phase): self.byte(PHASE, phase)
    def menu(self, is_open): self.byte(MENU, int(is_open))


def setUpModule():
    Camera.build()


class Hold(unittest.TestCase):
    def rest(self, cam, area, saves=0):
        """Nothing borrowed, nothing focusing, no card write."""
        cam.steps(5)
        self.assertEqual((cam.area(), cam.down, cam.call('z72_photo_af_borrowed'), cam.get('saves')), (area, False, 0, saves))

    def test_area_first_then_focus_and_back(self):
        for target in range(1, 11):
            for home in range(1, 11):
                focus = AF_S if PINPOINT in (target, home) else AF_C
                if DYNAMIC in (target, home) and focus == AF_S:
                    continue
                with self.subTest(target=target, home=home):
                    cam = Camera(home, focus, target)
                    before = dict(cam.bank)
                    cam.press(FN1)
                    cam.steps(3)
                    self.assertEqual((cam.area(), cam.down), (target, True))
                    self.assertEqual(cam.log[-1], ('focus', target))
                    cam.release(FN1)
                    cam.steps(3)
                    self.rest(cam, home)
                    self.assertEqual(cam.bank, before)

    def test_focus_stops_before_the_area_returns(self):
        cam = Camera()
        cam.press(FN1)
        cam.steps(3)
        cam.release(FN1)
        cam.steps(3)
        self.assertEqual(cam.log, [('area', 6), ('focus', AUTO_PEOPLE), ('stop', None), ('area', 1)])

    def test_extension_areas_come_back_without_a_card_write(self):
        for home in (C1, BIRD_WIDE, BIRD_AUTO):
            for target in range(2, 11):
                with self.subTest(home=home, target=target):
                    cam = Camera(home, AF_C, target)
                    self.assertEqual(cam.area(), home)
                    picture = cam.get('geometry'), cam.get('bird_area')
                    cam.press(FN1)
                    cam.steps(4)
                    self.assertEqual((cam.area(), cam.down), (target, True))
                    self.assertEqual((cam.get('geometry'), cam.get('bird_area')), (0, 0))
                    cam.release(FN1)
                    self.rest(cam, home)
                    self.assertEqual((cam.get('geometry'), cam.get('bird_area')), picture)

    def test_a_waiting_extension_area_still_resumes(self):
        """Right after power-on the saved area may not be active yet."""
        cam = Camera(BIRD_AUTO, AF_C, SINGLE)
        cam.byte(MENU, 1)
        cam.call('test_bird_saved', 6)
        cam.byte(MENU, 0)
        self.assertEqual(cam.area(), AUTO_PEOPLE)
        cam.press(FN1)
        cam.steps(4)
        self.assertEqual((cam.area(), cam.down), (SINGLE, True))
        cam.release(FN1)
        self.rest(cam, BIRD_AUTO)

    def test_subject_tracking_is_left_alone(self):
        cam = Camera(TRACKING, AF_C, SINGLE)
        cam.press(FN1)
        cam.steps(4)
        self.assertEqual((cam.log, cam.get('refused_reason')), ([], 6))
        cam.release(FN1)
        self.rest(cam, TRACKING)

    def test_a_waiting_subject_tracking_does_not_start_in_the_borrowed_area(self):
        cam = Camera(SINGLE, AF_C, AUTO)
        cam.call('test_tracking_saved', 1)
        cam.press(FN1)
        cam.steps(4)
        self.assertEqual((cam.area(), cam.down), (AUTO, True))
        cam.release(FN1)
        self.rest(cam, SINGLE)

    def test_release_at_every_moment(self):
        """Also between the checks of the two tasks."""
        for ticks in range(8):
            cam = Camera(fn1=WIDE_PEOPLE)
            tasks = [cam.input_task, cam.gui, lambda: cam.call('test_poll'), cam.gui, cam.input_task, cam.gui, cam.input_task, cam.gui]
            cam.press(FN1)
            for task in tasks[:ticks]:
                task()
            cam.release(FN1)
            for task in tasks[ticks:]:
                task()
            self.rest(cam, SINGLE)

    def test_tap_in_one_report_does_nothing(self):
        cam = Camera()
        cam.report(pressed=(FN1,), released=(FN1,))
        cam.steps(5)
        self.assertEqual(cam.log, [])

    def test_quick_second_press_keeps_the_own_area(self):
        for gap in range(4):
            cam = Camera()
            cam.press(FN1)
            cam.steps(3)
            cam.release(FN1)
            for _ in range(gap):
                cam.poll()
            cam.press(FN1)
            cam.steps(4)
            self.assertEqual((cam.area(), cam.down), (AUTO_PEOPLE, True))
            cam.release(FN1)
            self.rest(cam, SINGLE)

    def test_newest_of_two_buttons_wins(self):
        for order in ((FN1, FN2), (FN2, FN1)):
            cam = Camera(fn1=AUTO_PEOPLE, fn2=WIDE_L)
            cam.press(FN1)
            cam.steps(3)
            cam.press(FN2)
            cam.steps(4)
            self.assertEqual((cam.area(), cam.down, cam.log[-1]), (WIDE_L, True, ('focus', WIDE_L)))
            cam.release(order[0])
            cam.steps(4)
            self.assertEqual(cam.down, order[0] == FN1)
            cam.release(order[1])
            self.rest(cam, SINGLE)

    def test_exposure_delays_the_area_but_not_the_release(self):
        for phase in (6, 8, 10):
            cam = Camera()
            cam.press(FN1)
            cam.steps(3)
            cam.shooting(phase)
            cam.release(FN1)
            cam.steps(5)
            self.assertEqual((cam.down, cam.area()), (False, AUTO_PEOPLE))
            cam.shooting(2)
            self.rest(cam, SINGLE)
            cam.shooting(phase)
            cam.press(FN1)
            cam.steps(5)
            self.assertEqual((cam.down, cam.area()), (False, SINGLE))
            cam.shooting(4)
            cam.steps(3)
            self.assertEqual((cam.down, cam.area()), (True, AUTO_PEOPLE))
            cam.release(FN1)
            self.rest(cam, SINGLE)

    def test_menu_ends_the_hold_and_restores_before_settings_are_saved(self):
        cam = Camera(BIRD_WIDE)
        cam.press(FN1)
        cam.steps(4)
        cam.menu(True)
        cam.steps(1)
        self.assertFalse(cam.down)
        cam.call('z72_photo_af_borrow_menu')  # the first key in the menu
        self.assertEqual((cam.native_area(), cam.call('z72_photo_af_borrowed')), (WIDE_PEOPLE, 0))
        cam.menu(False)
        cam.steps(5)
        self.assertFalse(cam.down)  # still held, but it needs a new press
        cam.release(FN1)
        self.rest(cam, BIRD_WIDE)

    def test_mode_dial_turned_inside_a_menu(self):
        cam = Camera()
        cam.banks['U1'].update({AREA: 3})
        cam.press(FN1)
        cam.steps(3)
        cam.menu(True)
        cam.mode = U1
        cam.steps(2)
        cam.call('z72_photo_af_borrow_menu')
        self.assertEqual(cam.banks['U1'][AREA], 3)
        cam.release(FN1)
        cam.menu(False)
        cam.steps(30)
        self.assertEqual(cam.area(), WIDE_S)
        cam.mode = MODE_M
        cam.steps(30)
        self.rest(cam, SINGLE)

    def test_playback_and_review_only_pause_focus(self):
        cam = Camera()
        cam.press(FN1)
        cam.steps(3)
        cam.byte(PLAYBACK, 1)
        cam.steps(2)
        self.assertFalse(cam.down)
        cam.byte(PLAYBACK, 0)
        cam.steps(2)
        self.assertTrue(cam.down)
        cam.poke(REVIEW, 1)
        cam.steps(2)
        self.assertTrue(cam.down)
        cam.release(FN1)
        cam.steps(2)
        self.assertEqual((cam.down, cam.area()), (False, AUTO_PEOPLE))
        cam.poke(REVIEW, 0)
        self.rest(cam, SINGLE)

    def test_viewfinder_switch_keeps_the_hold(self):
        cam = Camera()
        cam.press(FN1)
        cam.steps(3)
        for output, scene in ((4, 0), (4, 2), (1, 2), (1, 0)):
            cam.poke(OUTPUT, output)
            cam.byte(SCENE, scene)
            cam.steps(2)
            self.assertEqual((cam.down, cam.area()), (True, AUTO_PEOPLE))
        cam.release(FN1)
        self.rest(cam, SINGLE)

    def test_movie_mode_ends_the_hold(self):
        cam = Camera()
        cam.press(FN1)
        cam.steps(3)
        cam.poke(MOVIE, 1)
        cam.steps(3)
        self.assertFalse(cam.down)
        cam.release(FN1)
        cam.poke(MOVIE, 0)
        self.rest(cam, SINGLE)

    def test_mode_dial_during_a_hold(self):
        cam = Camera()
        cam.banks['U1'].update({AREA: 3})
        cam.press(FN1)
        cam.steps(3)
        cam.mode = U1
        cam.steps(3)
        self.assertEqual(cam.banks['U1'][AREA], 3)
        cam.release(FN1)
        cam.steps(40)
        self.assertEqual((cam.area(), cam.down), (WIDE_S, False))
        cam.press(FN1)  # a hold of its own in U1
        cam.steps(3)
        self.assertEqual((cam.area(), cam.down), (AUTO_PEOPLE, True))
        cam.release(FN1)
        cam.steps(5)
        self.assertEqual(cam.area(), WIDE_S)
        cam.mode = MODE_M
        cam.steps(3)
        self.assertEqual(cam.area(), AUTO_PEOPLE)  # waits for the dial to settle
        cam.steps(25)
        self.rest(cam, SINGLE)

    def test_area_chosen_during_a_hold_stays(self):
        for home in (SINGLE, BIRD_WIDE):
            cam = Camera(home)
            cam.press(FN1)
            cam.steps(4)
            cam.pick(DYNAMIC)
            cam.steps(3)
            self.assertTrue(cam.down)
            cam.release(FN1)
            self.rest(cam, DYNAMIC, saves=int(home == BIRD_WIDE))  # the bird area is given up for good
            cam.press(FN1)
            cam.steps(4)
            cam.pick(BIRD_AUTO)
            cam.release(FN1)
            cam.steps(5)
            self.assertEqual((cam.area(), cam.down), (BIRD_AUTO, False))

    def test_focus_mode_change_during_a_hold(self):
        for home, before, after, expected in ((PINPOINT, AF_S, AF_C, SINGLE), (DYNAMIC, AF_C, AF_S, SINGLE),
                                              (WIDE_S, AF_C, AF_S, WIDE_S), (DYNAMIC, AF_C, AF_C, DYNAMIC)):
            cam = Camera(home, before)
            cam.press(FN1)
            cam.steps(3)
            cam.shared[FOCUS_MODE] = after
            cam.release(FN1)
            self.rest(cam, expected)

    def test_real_af_on_button_during_a_hold(self):
        for hold_first in (True, False):
            cam = Camera()
            cam.press(FN1)
            cam.steps(3)
            cam.af_on_button(True)
            cam.steps(3)
            self.assertTrue(cam.down)
            if hold_first:
                cam.release(FN1)
                cam.steps(3)
                self.assertEqual((cam.down, cam.area()), (True, SINGLE))  # the real button keeps focusing
                cam.af_on_button(False)
            else:
                cam.af_on_button(False)
                cam.steps(3)
                self.assertTrue(cam.down)  # Fn1 is still held
                cam.release(FN1)
            self.rest(cam, SINGLE)

    def test_real_af_on_is_never_switched_off(self):
        cam = Camera()
        cam.press(FN1)
        cam.steps(3)
        cam.poke(AFON_KEY, 1)  # already down, its own event comes later
        cam.release(FN1)
        cam.steps(3)
        self.assertNotIn(('stop', None), cam.log)
        self.assertEqual(cam.area(), SINGLE)

    def test_af_on_that_cannot_change_yet_is_retried(self):
        cam = Camera()
        cam.poke(AFON_GATE, 1)
        cam.press(FN1)
        cam.steps(4)
        self.assertFalse(cam.down)
        cam.poke(AFON_GATE, 0)
        cam.steps(1)
        self.assertTrue(cam.down)
        cam.poke(AFON_GATE, 1)
        cam.release(FN1)
        cam.steps(4)
        self.assertEqual((cam.down, cam.area()), (True, AUTO_PEOPLE))  # never the own area with AF still on
        cam.poke(AFON_GATE, 0)
        self.rest(cam, SINGLE)

    def test_does_nothing_when_it_cannot_work(self):
        cases = {2: lambda c: c.shared.update({FOCUS_MODE: MF}), 4: lambda c: c.shared.update({0x114f: 5}),
                 5: lambda c: c.set('armed', 1)}
        for reason, change in cases.items():
            cam = Camera()
            change(cam)
            cam.press(FN1)
            cam.steps(4)
            self.assertEqual(cam.log, [], reason)
            if reason != 5:
                self.assertEqual(cam.get('refused_reason'), reason)
        cam = Camera()
        cam.set('armed', 1)  # Auto capture, and the GUI runs first
        cam.press(FN1)
        cam.gui()
        cam.steps(4)
        self.assertEqual(cam.log, [])
        cam = Camera(SINGLE, AF_C, PINPOINT)  # Pinpoint needs AF-S
        cam.press(FN1)
        cam.steps(4)
        self.assertEqual((cam.log, cam.get('refused_reason')), ([], 6))
        self.rest(cam, SINGLE)

    def test_reports_that_leave_the_button_out(self):
        cam = Camera()
        cam.press(FN1)
        cam.steps(3)
        for _ in range(20):  # turning a dial
            cam.report(omit=True)
            cam.steps(2)
            self.assertTrue(cam.down)
        cam.report()
        cam.release(FN1)
        self.rest(cam, SINGLE)
        cam.press(FN1)
        cam.steps(3)
        cam.keys.clear()  # the release report never came
        for _ in range(80):
            cam.report(omit=True)
            cam.steps(2)
        self.rest(cam, SINGLE)

    def test_shutter_press_does_not_end_it_and_it_claims_nothing(self):
        cam = Camera()
        cam.press(FN1)
        cam.steps(3)
        cam.call('test_shutter', 0x1022aa83)
        cam.call('test_shutter', 0x1022aa5d)
        cam.steps(3)
        self.assertEqual((cam.down, cam.call('test_claimed')), (True, 0))
        cam.release(FN1)
        self.rest(cam, SINGLE)

    def test_assignments(self):
        cam = Camera(fn1=None)
        for button in range(13):
            self.assertEqual(cam.call('test_bind', button, 1 + button % 10), 1)
        for button in range(13):
            self.assertEqual(cam.call('test_bound', button), 1 + button % 10)
        saves = cam.get('saves')
        self.assertEqual((cam.call('test_bind', 4, 5), cam.get('saves')), (1, saves))
        self.assertEqual((cam.call('test_bind', 13, 1), cam.call('test_bind', 0, 11)), (0, 0))
        cam.set('save_ok', 0)
        self.assertEqual((cam.call('test_bind', 0, 0), cam.call('test_bound', 0)), (0, 1))
        cam.poke(cam.symbols['stored'], 11, 0, 0)  # an area this version cannot use
        cam.call('af_hold_load')
        self.assertEqual(cam.call('test_bound', 0), 1)

    def test_af_on_button_cannot_get_the_role(self):
        cam = Camera(fn1=None)
        cam.call('test_bind', AF_ON, AUTO)
        cam.press(AF_ON)
        cam.steps(4)
        self.assertEqual((cam.log, cam.get('refused_reason')), ([], 1))

    def test_random_use_always_ends_in_the_own_area(self):
        areas = [SINGLE, DYNAMIC, WIDE_S, WIDE_L, WIDE_PEOPLE, AUTO, AUTO_PEOPLE, C1, BIRD_WIDE, BIRD_AUTO]
        for seed in range(SEEDS):
            rng = random.Random(seed)
            home, holds = rng.choice(areas), (rng.choice(areas[:7]), rng.choice(areas[:7]))
            cam = Camera(home, AF_C, *holds)
            picked = 0
            af_on = False
            for _ in range(120):
                event = rng.randrange(16)
                if event < 5:
                    key = rng.choice((FN1, FN2))
                    (cam.release if key in cam.keys else cam.press)(key)
                elif event == 5: cam.menu(not cam.menu_open)
                elif event == 6: cam.byte(PLAYBACK, rng.randrange(2))
                elif event == 7: cam.poke(REVIEW, rng.randrange(2))
                elif event == 8: cam.shooting(rng.choice((2, 2, 4, 8)))
                elif event == 9: cam.poke(AFON_GATE, rng.randrange(2))
                elif event == 10: cam.busy = rng.randrange(2)
                elif event == 11: cam.poke(MOVIE, rng.randrange(4) == 0)
                elif event == 12:
                    af_on = not af_on
                    if not cam.uc.mem_read(AFON_GATE, 1)[0]:
                        cam.af_on_button(af_on)
                    else:
                        af_on = not af_on
                elif event == 13:
                    cam.poke(OUTPUT, 4 if rng.randrange(2) else 1)
                elif event == 14 and rng.randrange(4) == 0 and not cam.menu_open and not cam.uc.mem_read(MOVIE, 1)[0]:
                    home, picked = rng.choice(areas), 1
                    cam.pick(home)
                else:
                    cam.report(omit=True)
                rng.choice((cam.step, cam.poll, cam.input_task, cam.gui if not cam.menu_open else cam.poll))()
                for entry in cam.log:
                    if entry[0] == 'focus' and not picked:
                        self.assertIn(entry[1], holds, seed)
            if af_on:
                cam.af_on_button(False)
            cam.menu(False)
            for address in (PLAYBACK, SCENE):
                cam.byte(address, 0)
            for address in (REVIEW, MOVIE, AFON_GATE):
                cam.poke(address, 0)
            cam.poke(OUTPUT, 1)
            cam.shooting(2)
            cam.busy = 0
            cam.release(*cam.keys)
            cam.steps(8)
            with self.subTest(seed=seed, home=home, holds=holds):
                self.assertEqual((cam.area(), cam.down, cam.call('z72_photo_af_borrowed')), (home, False, 0))
                if not picked:
                    self.assertEqual(cam.get('saves'), 0)


if __name__ == '__main__':
    unittest.main()
