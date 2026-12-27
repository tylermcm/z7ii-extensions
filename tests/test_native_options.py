# SPDX-License-Identifier: MIT
"""Execute the compiled Reset custom settings hook and Custom DISP defaults on ARM.

Run with Python + Unicorn and clang/lld on PATH (or Z72_ZIG pointing at Zig).
Synthetic page metadata only: the header/map/event words are the documented
C 1.70 values from docs/native-menu-options-port.md, with no firmware bytes.
"""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_LR, UC_ARM_REG_SP

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'extensions'))
import build_modules
from tools import module

BASE, STACK, STOP = 0x2000000, 0x4000000, 0x5000000
HEADER, ROWS, MAPS, YES_MAP, NO_MAP, YES = 0xb185054c, 0x116e00f8, 0x1171e4e0, 0x116e60d0, 0x116e61c0, 0x106c690a
STOCK_EVENTS = [(0x24f, 0x1063aec5, 0, 1), (0x250, 0x1063aec7, 0x1063af65, 0x430), (0x254, 0x106c1289, 0, 0x430),
                (0x255, 0x106c1307, 0, 0x430), (0x256, 0x1063aec1, 0, 0x431), (0x257, YES | 1, 0, 0x431),
                (0x26e, 0x106c1289, 0x1063af55, 0x430), (0x26f, 0x106c1307, 0x1063af55, 0x430),
                (0x270, 0x1063aec3, 0x1063af51, 0x430), (0x271, 0x1063aec1, 0x1063af55, 0x431),
                (0x27d, YES | 1, 0, 0x431), (0x252, 0x1063af3b, 0x1063af95, 0x430), (0x2cc, 0x106cab1b, 0, 0x430),
                (0x2cf, 0, 0, 0x431), (0x31a, 0, 0, 0x430)]
PAGES = [255 | (5 << 8), 15, 255 | (5 << 8) | (1 << 11), 255 | (5 << 8) | (1 << 12)]
DEFAULTS, EVF_DEFAULTS = [16 | 32 | 15] + PAGES, [16 | 15] + PAGES  # monitor, viewfinder
EVF = 1 << 8  # test_call operations on the viewfinder's record

FIXTURE = r'''#include "features.h"
#include "f2_menu.h"
#include "extension_settings.h"
#include "disp.h"
z72_u32 resets[2],saves[64][2],save_count,targets[Z72_F2_BUTTONS],record[8],record_count,evf_record[8],evf_count,stored,changed;
z72_u32 fail_at,write_count,fail_restore,values[2],commits,snapshot_count,reenter,reenter_result;
static int write_ok(void) {
    ++write_count;
    if (snapshot_count!=2) return 0; /* Every feature snapshot precedes any write. */
    return write_count!=fail_at && !(fail_restore && write_count>=fail_at);
}
static z72_u32 target(z72_u32 b) { return targets[b]; }
static int save(z72_u32 b,z72_u32 t) { if (!write_ok()) return 0; saves[save_count][0]=b; saves[save_count++][1]=t; targets[b]=t; return 1; }
static const struct z72_f2_action action={.target=target,.save=save,.buttons=0x15};
static int reset_value(z72_u32 index,enum z72_reset_phase phase,z72_u32 *state) {
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=values[index]; ++snapshot_count; return 1; }
    if (phase==Z72_RESET_COMMIT) { ++commits; return 1; }
    if (reenter) { reenter=0; reenter_result=z72_custom_reset_run(); }
    if (!write_ok()) return 0;
    values[index]=phase==Z72_RESET_RESTORE ? state[0] : 0;
    if (phase==Z72_RESET_APPLY) resets[index]=save_count+1;
    return 1;
}
static int reset0(enum z72_reset_phase phase,z72_u32 *state) { return reset_value(0,phase,state); }
static int reset1(enum z72_reset_phase phase,z72_u32 *state) { return reset_value(1,phase,state); }
static const struct z72_feature f0={.reset_custom=reset0},f1={.f2=&action,.reset_custom=disp_reset_monitor},f2={.reset_custom=reset1};
extern __attribute__((visibility("hidden"))) const struct z72_feature z72_custom_reset;
const struct z72_feature *const z72_feature_registry[]={&f0,&f1,&f2,&z72_custom_reset};
z72_u32 extension_settings_load_record(struct extension_settings_file *s,z72_u32 *w,z72_u32 n,extension_record_valid v)
{
    /* EVFDISP.CFG has its own magic; everything else is the monitor's record. */
    const int evf=s->magic==0x31445645u;
    const z72_u32 *from=evf ? evf_record : record,count=evf ? evf_count : record_count;
    if (!count || !v(from,count)) return 0;
    for (z72_u32 i=0;i<count && i<n;++i) w[i]=from[i];
    return count;
}
int extension_settings_save_record(const struct extension_settings_file *s,const z72_u32 *w,z72_u32 n,extension_record_valid v)
{
    const int evf=s->magic==0x31445645u;
    if (!v(w,n) || (fail_at && !write_ok())) return 0;
    for (z72_u32 i=0;i<n;++i) (evf ? evf_record : record)[i]=w[i];
    *(evf ? &evf_count : &record_count)=n; ++stored; return 1;
}
/* v0.33.1 page memory (DISPPAGE.CFG): no saved page in these checks. */
int extension_settings_select(struct extension_settings_file *s) { (void)s; return -1; }
int extension_settings_save(const struct extension_settings_file *s,z72_u32 v) { (void)s; (void)v; return 1; }
void disp_settings_changed(void) { ++changed; }
z72_u32 test_call(z72_u32 op,z72_u32 a,z72_u32 b,z72_u32 c)
{
    (void)c;
    if (op==0) return z72_custom_reset.prepare_hooks();
    if (op==1) { z72_custom_reset.install_hooks(); return 0; }
    const enum disp_target target=op>>8 ? DISP_EVF : DISP_LCD;
    op&=255;
    if (op==2) { disp_load(target); return 0; }
    if (op==3) return disp_customized(target);
    if (op==4) return disp_stock(target,a);
    if (op==5) {
        z72_u32 state[Z72_RESET_WORDS];
        return target==DISP_EVF ? disp_reset_viewfinder(Z72_RESET_APPLY,state) : disp_reset_monitor(Z72_RESET_APPLY,state);
    }
    if (op==6) return disp_components(target,a);
    if (op==7) return disp_settings(target);
    if (op==8) return disp_save_components(target,a,b);
    if (op==9) return disp_save_flags(target,a);
    return 1;
}
z72_u32 z72_main(const struct z72_api *api) { (void)api; return 0; }
'''


# One on/off row whose saves work like user_settings.c: a changed record is applied by the save itself.
REACQUIRE = '''
#include "reacquire.h"
extern __attribute__((visibility("hidden"))) const struct extension_settings_profile reacquire_profiles[];
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup reacquire_menu;
static z72_u32 stored,deny;
int extension_settings_save(const struct extension_settings_file *s,z72_u32 v)
{
    if (deny) return 0;
    if (v!=stored) { stored=v; if (s==reacquire_profiles[0].file) reacquire_profiles[0].apply(&stored,1); }
    return 1;
}
void z72_photo_menu_refresh_status(const struct z72_feature_setup *s) { (void)s; }
z72_u32 test_set(z72_u32 on) { return extension_settings_save(reacquire_profiles[0].file,on); }
z72_u32 test_state(void) { return stored|(reacquire_menu.value()==0xd2u)<<1; }
z72_u32 test_reset(z72_u32 phase,z72_u32 *state,z72_u32 refuse)
{ deny=refuse; const z72_u32 done=reacquire_reset_custom((enum z72_reset_phase)phase,state); deny=0; return done; }
z72_u32 z72_main(const struct z72_api *api) { (void)api; return 0; }
'''


def build(directory, features, fixture, *sources, include=()):
    """Module image and symbols of the sources with a fixture."""
    d = Path(directory)
    (d/'feature_registry.h').write_text(f'#define Z72_FEATURE_COUNT {features}u\n')
    (d/'fixture.c').write_text(fixture)
    original = subprocess.run
    zig = os.environ.get('Z72_ZIG')
    def run(args, *a, **kw):
        if zig and str(args[0]) in ('clang', 'ld.lld.exe', 'ld.lld'):
            args = [zig, 'clang' if args[0] == 'clang' else 'ld.lld', *args[1:]]
            if args[1] == 'clang': args += ['-isystem', str(Path(zig).parent/'lib/include')]
        return original(args, *a, **kw)
    try:
        subprocess.run = run
        return module.build(*sources, ROOT/'extensions/sdk/core/runtime.c', d/'fixture.c', sdk_dir=build_modules.SDK,
                            include_dirs=(*build_modules.SDK_INCLUDE_DIRS, *include, d))
    finally:
        subprocess.run = original


class Module(unittest.TestCase):
    """A module image in the simulator."""
    def load(self, image, report):
        self.report = report
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        for address, size in ((BASE, 0x100000), (STACK, 0x10000), (STOP, 0x1000)): self.uc.mem_map(address, size)
        header = struct.unpack_from('<4s15I', image)
        code = bytearray(image[64:64+header[4]])
        for pos in range(64+header[4], len(image), 4):
            off, = struct.unpack_from('<I', image, pos)
            v, = struct.unpack_from('<I', code, off)
            struct.pack_into('<I', code, off, v+BASE)
        self.uc.mem_write(BASE, bytes(code))

    def write(self, address, *words):
        self.uc.mem_write(address, struct.pack('<'+'I'*len(words), *words))

    def read(self, address, count=1):
        return struct.unpack('<'+'I'*count, self.uc.mem_read(address, count*4))

    def symbol(self, name): return BASE+self.report['symbols'][name]

    def call(self, address, *args):
        for reg, value in zip([UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3], args):
            self.uc.reg_write(reg, value)
        self.uc.reg_write(UC_ARM_REG_SP, STACK+0xf000)
        self.uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        self.uc.emu_start(address | 1, STOP, count=1000000)
        return self.uc.reg_read(UC_ARM_REG_R0)


class ReacquireResetTests(Module):
    SNAPSHOT, APPLY, RESTORE, COMMIT = range(4)
    STATE = STACK+0x100

    @classmethod
    def setUpClass(cls):
        plugin = ROOT/'extensions/plugins/tracking_reacquire'
        with tempfile.TemporaryDirectory() as directory:
            cls.built = build(directory, 1, REACQUIRE, plugin/'menu.c', include=(plugin,))

    def setUp(self): self.load(*self.built)

    def state(self):
        """(saved, shown as on)"""
        value = self.call(self.symbol('test_state'))
        return value & 1, value >> 1

    def set(self, on): self.assertEqual(self.call(self.symbol('test_set'), on), 1)

    def reset(self, phase, refuse=0): return self.call(self.symbol('test_reset'), phase, self.STATE, refuse)

    def test_reset_switches_off_and_a_failed_reset_puts_it_back(self):
        for on in (0, 1):
            with self.subTest(on=on):
                self.set(on)
                self.assertEqual((self.state(), self.reset(self.SNAPSHOT)), ((on, on), 1))
                self.assertEqual((self.reset(self.APPLY), self.state()), (1, (0, 0)))
                self.assertEqual((self.reset(self.RESTORE), self.state()), (1, (on, on)))
                self.assertEqual((self.reset(self.APPLY), self.reset(self.COMMIT), self.state()), (1, 1, (0, 0)))
                self.set(1)
                self.assertEqual((self.reset(self.APPLY, refuse=1), self.state()), (0, (1, 1)))
                self.set(0)
                self.assertEqual(self.state(), (0, 0))


class NativeOptionsTests(Module):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        plugins = ROOT/'extensions/plugins'
        cls.built = build(cls.temp.name, 4, FIXTURE, plugins/'custom_reset/reset.c', plugins/'custom_disp/settings.c',
                          include=(plugins/'custom_disp',))

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def setUp(self):
        self.load(*self.built)
        self.native_calls = 0
        def count_native(uc, address, size, data): self.native_calls += 1
        self.uc.hook_add(UC_HOOK_CODE, count_native, begin=YES, end=YES)
        for address, size in ((0x11600000, 0x200000), (0x106c6000, 0x1000), (0xb1800000, 0x100000)):
            self.uc.mem_map(address, size)
        self.write(HEADER, 0x1028, 0x1187c500, 0x116dd898, ROWS, MAPS, 0x20002)
        self.write(MAPS, YES_MAP, NO_MAP)
        for i, event in enumerate(STOCK_EVENTS): self.write(YES_MAP+16*i, *event)
        # Stand-in for Nikon's Yes handler: adds r0,r0,r3; bx lr (returns a+d).
        self.uc.mem_write(YES, struct.pack('<HH', 0x18c0, 0x4770))
        self.op(2)
        self.op(EVF | 2)

    def op(self, *args): return self.call(self.symbol('test_call'), *args)

    def test_yes_runs_module_resets_then_native_handler(self):
        self.write(self.symbol('targets'), 3, 4, 5, 0, 6, 7, 8, 9)
        self.assertEqual(self.op(0), 1)
        self.op(1)
        h = self.read(HEADER, 6)
        self.assertEqual(h[:4] + h[5:], (0x1028, 0x1187c500, 0x116dd898, ROWS, 0x20002))
        maps = self.read(h[4], 2)
        self.assertEqual(maps[1], NO_MAP)
        copied = [self.read(maps[0]+16*i, 4) for i in range(len(STOCK_EVENTS))]
        wrappers = {e[1] for e in copied if e[0] in (0x257, 0x27d)}
        self.assertEqual(len(wrappers), 1)
        wrapper = wrappers.pop()
        self.assertNotEqual(wrapper, YES | 1)
        for stock, copy in zip(STOCK_EVENTS, copied):
            if stock[0] not in (0x257, 0x27d): self.assertEqual(stock, copy)
        self.assertEqual(self.read(YES_MAP+16*5, 4), STOCK_EVENTS[5])  # ROM map untouched
        self.assertEqual(self.call(wrapper, 40, 0, 0, 2), 42)          # native result and arguments
        # f2 roles cleared only on the action's own buttons (mask 0x15), then each reset.
        saves = self.read(self.symbol('saves'), 2*self.read(self.symbol('save_count'))[0])
        self.assertEqual(list(zip(saves[::2], saves[1::2])), [(0, 0), (2, 0), (4, 0)])
        self.assertEqual(self.read(self.symbol('targets'), 8), (0, 4, 0, 0, 0, 7, 8, 9))
        self.assertEqual(self.read(self.symbol('resets'), 2), (4, 4))
        self.assertEqual(self.native_calls, 1)

    def reset_wrapper(self):
        self.op(0)
        self.op(1)
        copied = self.read(self.read(HEADER+16)[0])[0]
        return next(self.read(copied+16*i, 4)[1] for i in range(len(STOCK_EVENTS))
                    if self.read(copied+16*i)[0] == 0x257)

    def test_first_write_failure_keeps_page_and_all_settings_then_retry(self):
        self.write(self.symbol('targets'), 3, 4, 5, 0, 6, 7, 8, 9)
        self.write(self.symbol('values'), 21, 22)
        wrapper = self.reset_wrapper()
        installed_maps = self.read(HEADER+16)[0]
        self.write(self.symbol('fail_at'), 1)
        self.assertEqual(self.call(wrapper, 40, 0, 0, 2), 1)
        self.assertEqual(self.native_calls, 0)
        self.assertEqual(self.read(HEADER+16)[0], installed_maps)
        self.assertEqual(self.read(self.symbol('targets'), 8), (3, 4, 5, 0, 6, 7, 8, 9))
        self.assertEqual(self.read(self.symbol('values'), 2), (21, 22))
        self.assertEqual(self.read(self.symbol('commits'))[0], 0)
        self.write(self.symbol('fail_at'), 0)
        self.write(self.symbol('snapshot_count'), 0)
        self.assertEqual(self.call(wrapper, 40, 0, 0, 2), 42)
        self.assertEqual(self.native_calls, 1)

    def test_mid_f2_failure_restores_already_written_assignment(self):
        self.write(self.symbol('targets'), 3, 4, 5, 0, 6, 7, 8, 9)
        wrapper = self.reset_wrapper()
        self.write(self.symbol('fail_at'), 2)
        self.assertEqual(self.call(wrapper, 40, 0, 0, 2), 1)
        self.assertEqual(self.native_calls, 0)
        self.assertEqual(self.read(self.symbol('targets'), 8), (3, 4, 5, 0, 6, 7, 8, 9))

    def test_mid_feature_failure_rolls_back_real_disp_record_and_f2(self):
        self.write(self.symbol('targets'), 3, 0, 5, 0, 6, 0, 0, 0)
        self.write(self.symbol('values'), 21, 22)
        self.assertEqual(self.op(8, 0, 1), 1)
        before = self.read(self.symbol('record'), 5)
        wrapper = self.reset_wrapper()
        self.write(self.symbol('fail_at'), 6)  # three f2 saves, reset0, DISP, reset1
        self.assertEqual(self.call(wrapper, 40, 0, 0, 2), 1)
        self.assertEqual(self.native_calls, 0)
        self.assertEqual(self.read(self.symbol('record'), 5), before)
        self.assertEqual(self.op(6, 0), 1)
        self.assertEqual(self.read(self.symbol('values'), 2), (21, 22))
        self.assertEqual(self.read(self.symbol('targets'), 5), (3, 0, 5, 0, 6))
        self.assertEqual(self.read(self.symbol('commits'))[0], 0)

    def test_rollback_keeps_trying_when_storage_stays_failed(self):
        self.write(self.symbol('targets'), 3, 0, 5, 0, 6, 0, 0, 0)
        wrapper = self.reset_wrapper()
        self.write(self.symbol('fail_at'), 2)
        self.write(self.symbol('fail_restore'), 1)
        self.assertEqual(self.call(wrapper, 40, 0, 0, 2), 1)
        self.assertEqual(self.native_calls, 0)
        self.assertEqual(self.read(self.symbol('write_count'))[0], 4)  # both restores attempted

    def test_reentry_does_not_overwrite_outer_snapshots(self):
        wrapper = self.reset_wrapper()
        self.write(self.symbol('reenter'), 1)
        self.assertEqual(self.call(wrapper, 40, 0, 0, 2), 42)
        self.assertEqual(self.read(self.symbol('reenter_result'))[0], 0)
        self.assertEqual(self.native_calls, 1)

    def test_unknown_page_keeps_native_reset(self):
        self.write(HEADER+20, 0x30003)
        self.assertEqual(self.op(0), 1)  # the module still loads
        self.op(1)
        self.assertEqual(self.read(HEADER+16)[0], MAPS)

    def test_changed_native_yes_handler_keeps_native_reset(self):
        self.write(YES_MAP+16*10+4, 0x106c6961)
        self.assertEqual(self.op(0), 1)
        self.op(1)
        self.assertEqual(self.read(HEADER+16)[0], MAPS)

    def test_disp_defaults_are_the_camera_screens(self):
        self.op(2)
        self.assertEqual(self.op(7), DEFAULTS[0])
        self.assertEqual([self.op(6, p) for p in range(4)], DEFAULTS[1:])
        self.assertEqual(self.op(3), 0)
        self.assertEqual([self.op(4, p) for p in range(5)], [1, 1, 1, 1, 0])

    def test_old_master_off_record_loads_as_camera_screens(self):
        self.write(self.symbol('record'), 15, 1, 2, 3, 4)
        self.write(self.symbol('record_count'), 5)
        self.op(2)
        self.assertEqual(self.op(7), DEFAULTS[0])
        self.assertEqual(self.op(3), 0)

    def test_old_master_on_record_keeps_pages_and_reset_restores(self):
        upstream = [16 | 15, 255 | (5 << 8), 15, (5 << 8) | (1 << 12), 255 | (1 << 11) | (1 << 13)]
        self.write(self.symbol('record'), *upstream)
        self.write(self.symbol('record_count'), 5)
        self.op(2)
        self.assertEqual(self.op(7), upstream[0])
        self.assertEqual(self.op(3), 1)
        self.assertEqual([self.op(4, p) for p in range(4)], [1, 1, 0, 0])
        self.op(5)
        self.assertEqual(self.read(self.symbol('record'), 5), tuple(DEFAULTS))
        self.assertEqual(self.op(3), 0)
        self.assertEqual(self.read(self.symbol('changed'))[0], 1)
        stored = self.read(self.symbol('stored'))[0]
        self.op(5)  # already default: no write
        self.assertEqual(self.read(self.symbol('stored'))[0], stored)

    def load_record(self, words):
        if words: self.write(self.symbol('record'), *words)
        self.write(self.symbol('record_count'), len(words))
        self.op(2)

    def assert_edit_save_reload(self, expected):
        self.assertEqual(self.op(7), expected[0])
        self.assertEqual([self.op(6, p) for p in range(4)], expected[1:])
        edited = expected.copy()
        edited[1] ^= 1 << 11  # Histogram
        self.assertEqual(self.op(8, 0, edited[1]), 1)
        self.assertEqual(self.read(self.symbol('record_count'))[0], 5)
        self.assertEqual(list(self.read(self.symbol('record'), 5)), edited)
        self.op(2)
        self.assertEqual(self.op(7), edited[0])
        self.assertEqual([self.op(6, p) for p in range(4)], edited[1:])

    def test_one_word_master_on_keeps_legacy_pages_through_first_save(self):
        self.load_record([31])
        self.assert_edit_save_reload([31, 1535, 15, 5376, 10495])

    def test_five_word_master_on_keeps_explicit_pages_through_save(self):
        explicit = [63, 0, 15, 240 | (1 << 11), 255 | (6 << 8)]  # 6 is the 6x6 grid
        self.load_record(explicit)
        self.assert_edit_save_reload(explicit)

    def test_single_information_switches_show_their_whole_group(self):
        """Pages saved with the former eight switches: any item keeps its group on."""
        self.load_record([63, 1 | (1 << 11), 16, 8 | 128, 7])
        self.assertEqual([self.op(6, p) for p in range(4)], [15 | (1 << 11), 240, 255, 15])
        self.load_record([63, 255 | (5 << 8), 7, 255 | (5 << 8) | (1 << 11), 255 | (5 << 8) | (1 << 12)])
        self.assertEqual(self.op(3), 0)  # this fork's former defaults are still the camera's screens

    def test_both_supported_master_off_lengths_migrate_and_save_defaults(self):
        for words in ([15], [15, 1, 2, 3, 4]):
            with self.subTest(words=words):
                self.load_record(words)
                self.assert_edit_save_reload(DEFAULTS)

    def test_missing_and_invalid_records_use_new_defaults_then_save(self):
        for words in ([], [31, 1], [31, 1, 2], [31, 1, 2, 3],
                      [31, 1, 2, 3, 4, 5], [16], [64], [63, 1 << 14, 2, 3, 4], [63, 7 << 8, 2, 3, 4]):
            with self.subTest(words=words):
                self.load_record(words)
                self.assert_edit_save_reload(DEFAULTS)

    def test_one_changed_display_leaves_others_stock(self):
        self.op(2)
        self.assertEqual(self.op(8, 1, 15 | (1 << 11)), 1)
        self.assertEqual(self.op(3), 1)
        self.assertEqual([self.op(4, p) for p in range(4)], [1, 0, 1, 1])

    def test_viewfinder_has_its_own_record_defaults_and_reset(self):
        self.assertEqual(self.op(EVF | 7), EVF_DEFAULTS[0])
        self.assertEqual([self.op(EVF | 6, p) for p in range(4)], EVF_DEFAULTS[1:])
        self.assertEqual([self.op(EVF | 3), self.op(3)], [0, 0])
        self.assertEqual(self.op(EVF | 8, 2, 240), 1)
        self.assertEqual([self.op(EVF | 3), self.op(3)], [1, 0])  # the monitor stays stock
        self.assertEqual([self.op(EVF | 4, p) for p in range(4)], [1, 1, 0, 1])
        self.assertEqual(self.read(self.symbol('record_count'))[0], 0)
        self.op(EVF | 2)
        self.assertEqual(self.op(EVF | 6, 2), 240)
        self.assertEqual(self.op(5), 1)  # monitor reset: nothing changed there
        self.assertEqual(self.op(EVF | 3), 1)
        self.assertEqual(self.op(EVF | 5), 1)
        self.assertEqual(self.op(EVF | 3), 0)
        self.assertEqual(list(self.read(self.symbol('evf_record'), 5)), EVF_DEFAULTS)

    def test_viewfinder_never_gets_the_information_display(self):
        self.assertEqual(self.op(EVF | 9, 16 | 32 | 15), 0)
        self.assertEqual(self.op(EVF | 7), EVF_DEFAULTS[0])
        for words in ([16 | 32 | 1, *PAGES], [31]):
            self.write(self.symbol('evf_record'), *words)
            self.write(self.symbol('evf_count'), len(words))
            self.op(EVF | 2)
            self.assertEqual(self.op(EVF | 3), 0)

    def test_last_page_cannot_be_turned_off(self):
        self.assertEqual(self.op(EVF | 9, 16), 0)
        self.assertEqual(self.op(9, 16), 0)
        self.assertEqual(self.op(9, 16 | 32), 1)  # the information display alone is fine


if __name__ == '__main__':
    unittest.main(verbosity=2)
