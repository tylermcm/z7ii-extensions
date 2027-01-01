# SPDX-License-Identifier: MIT
"""Execute the compiled Reset custom settings hook and Custom DISP defaults on ARM.

Run with Python + Unicorn and clang/lld on PATH (or Z72_ZIG pointing at Zig).
Synthetic page metadata only: the header/map/event words are the documented
C 1.70 values from docs/native-menu-options-port.md, with no firmware bytes.
"""
import os
from pathlib import Path
import re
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
from tools import module, module_registry

BASE, STACK, STOP = 0x2000000, 0x4000000, 0x5000000
HEADER, ROWS, MAPS, YES_MAP, NO_MAP, YES = 0xb185054c, 0x116e00f8, 0x1171e4e0, 0x116e60d0, 0x116e61c0, 0x106c690a
STOCK_EVENTS = [(0x24f, 0x1063aec5, 0, 1), (0x250, 0x1063aec7, 0x1063af65, 0x430), (0x254, 0x106c1289, 0, 0x430),
                (0x255, 0x106c1307, 0, 0x430), (0x256, 0x1063aec1, 0, 0x431), (0x257, YES | 1, 0, 0x431),
                (0x26e, 0x106c1289, 0x1063af55, 0x430), (0x26f, 0x106c1307, 0x1063af55, 0x430),
                (0x270, 0x1063aec3, 0x1063af51, 0x430), (0x271, 0x1063aec1, 0x1063af55, 0x431),
                (0x27d, YES | 1, 0, 0x431), (0x252, 0x1063af3b, 0x1063af95, 0x430), (0x2cc, 0x106cab1b, 0, 0x430),
                (0x2cf, 0, 0, 0x431), (0x31a, 0, 0, 0x430)]
FOLLOW, HISTOGRAM, HORIZON, HIGHLIGHTS, AUDIO, EV = 5 << 8, 1 << 11, 1 << 12, 1 << 13, 1 << 14, 1 << 15
ON, INFO, FIFTH, FOCAL, WAVEFORM = 16, 32, 64, 1 << 7, 1 << 18  # Custom pages switch, information display, Display 5
# The camera's own screens until Custom pages is switched on; upstream's pages wait behind the switch.
PHOTO = [15 | FIFTH, 255 | FOLLOW, 7, 15 | HORIZON | HISTOGRAM, 255 | HISTOGRAM | HIGHLIGHTS, 0, FOCAL]
MOVIE = [15 | FIFTH, 255 | FOLLOW | AUDIO, 7 | AUDIO, 15 | HORIZON | HISTOGRAM | AUDIO, 255 | HISTOGRAM | AUDIO, 0, FOCAL]
FORK = [255 | FOLLOW, 15, 255 | FOLLOW | HISTOGRAM, 255 | FOLLOW | HORIZON]  # pages of v0.45.0-fork.6
LCD, EVF, MOVIE_LCD, MOVIE_EVF = (i << 8 for i in range(4))  # test_call operations on a record

FIXTURE = r'''#include "features.h"
#include "f2_menu.h"
#include "extension_settings.h"
#include "disp.h"
z72_u32 resets[2],saves[64][2],save_count,targets[Z72_F2_BUTTONS],record[4][8],counts[4],stored,changed,fields[4]={~0u,~0u,~0u,~0u},ev,layouts;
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
static const struct z72_feature f0={.reset_custom=reset0},f1={.f2=&action,.reset_custom=disp_reset_photo},f2={.reset_custom=reset1};
extern __attribute__((visibility("hidden"))) const struct z72_feature z72_custom_reset;
const struct z72_feature *z72_feature_registry[]={&f0,&f1,&f2,&z72_custom_reset};
static z72_u32 which(const struct extension_settings_file *s) /* DISPDEV, EVFDISP, VDISP, VEVFDISP */
{
    static const z72_u32 magic[]={0x31505344u,0x31445645u,0x31534456u,0x31445656u};
    z72_u32 i=0;
    while (i<3 && magic[i]!=s->magic) ++i;
    return i;
}
z72_u32 extension_settings_load_record(struct extension_settings_file *s,z72_u32 *w,z72_u32 n,extension_record_valid v)
{
    const z72_u32 i=which(s),count=counts[i];
    if (!count || !v(record[i],count)) return 0;
    for (z72_u32 j=0;j<count && j<n;++j) w[j]=record[i][j];
    return count;
}
int extension_settings_save_record(const struct extension_settings_file *s,const z72_u32 *w,z72_u32 n,extension_record_valid v)
{
    const z72_u32 i=which(s);
    if (!v(w,n) || (fail_at && !write_ok())) return 0;
    for (z72_u32 j=0;j<n;++j) record[i][j]=w[j];
    counts[i]=n; ++stored; return 1;
}
/* No saved page. The former focal length, battery, graph and level rows are one word each. */
int extension_settings_select(struct extension_settings_file *s)
{
    static const z72_u32 magic[]={0x31434f46u,0x31544142u,0x31505845u,0x31525a48u};
    for (z72_u32 i=0;i<4;++i) if (s->magic==magic[i]) return (int)fields[i];
    return -1;
}
int extension_settings_save(const struct extension_settings_file *s,z72_u32 v) { (void)s; (void)v; return 1; }
void disp_settings_changed(enum disp_target t) { (void)t; ++changed; }
void disp_restore_ev(void) {}
int disp_exposure_enabled(enum disp_target t) { return (ev>>t)&1u; }
int z72_lcd_prepare_options(unsigned options) { layouts|=options; return 1; }
z72_u32 test_call(z72_u32 op,z72_u32 a,z72_u32 b,z72_u32 c)
{
    (void)c;
    if (op==0) return z72_custom_reset.prepare_hooks();
    if (op==1) { z72_custom_reset.install_hooks(); return 0; }
    const enum disp_target target=(enum disp_target)(op>>8);
    op&=255;
    if (op==2) { disp_load_defaults(); disp_load(target); return 0; }
    if (op==3) return disp_customized(disp_mode_for(target));
    if (op==5) {
        z72_u32 state[Z72_RESET_WORDS];
        return target>=DISP_MOVIE_LCD ? disp_reset_movie(Z72_RESET_APPLY,state) : disp_reset_photo(Z72_RESET_APPLY,state);
    }
    if (op==6) return a==DISP_LIVE_PAGES ? disp_native_options(target) : disp_components(target,a);
    if (op==7) return disp_settings(target);
    if (op==8) return disp_save_layout(target,(const z72_u32 *)a);
    (void)b;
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


# The real composition reference with a card that returns a picture whose first byte is its number.
COMPOSITION = r'''
#include "features.h"
#include "reference.h"
#include "work_buffer.h"
#include "graphics.h"
#include "display_state.h"
#include "reference_files.h"
extern __attribute__((visibility("hidden"))) const struct z72_feature z72_custom_reset,z72_composition_reference;
const struct z72_feature *z72_feature_registry[]={&z72_composition_reference,&z72_custom_reset};
const struct z72_feature_setup composition_menu;
const struct z72_menu_resources composition_resources;
static z72_u32 target(z72_u32 button) { return composition_button(composition_options())==button+1; }
static int save(z72_u32 button,z72_u32 on)
{ return !on && !target(button) ? 1 : composition_save_binding(on ? composition_button_bits(button+1) : 0); }
struct z72_f2_action composition_action={.target=target,.save=save,.buttons=1};
static _Alignas(64) unsigned char buffer[sizeof(struct composition_file)+256];
static z72_u32 saves,deny;
int z72_buffer_acquire(struct z72_buffer *b,z72_u32 n,z72_u32 f) { (void)n; (void)f; b->data=buffer; return 1; }
void z72_buffer_release(struct z72_buffer *b) { (void)b; }
int z72_reference_open(z72_u32 *file,z72_u32 slot)
{
    struct composition_file *image=(void *)buffer;
    for (z72_u32 i=0;i<10;++i) file[i]=i==6 ? REFERENCE_BYTES : 0;
    image->header[0]=REFERENCE_MAGIC;
    image->header[1]=REFERENCE_W;
    image->header[2]=REFERENCE_H;
    image->header[3]=REFERENCE_STRIDE;
    image->rgba[0]=(unsigned char)(slot+1);
    image->rgba[3]=255;
    return 1;
}
z72_u32 z72_reference_revision(z72_u32 slot) { (void)slot; return 0; }
int extension_settings_save(const struct extension_settings_file *s,z72_u32 v) { (void)s; (void)v; ++saves; return !deny; }
int extension_settings_select(struct extension_settings_file *s) { (void)s; return -1; }
void z72_graphics_native(volatile z72_u32 *m) { (void)m; }
void z72_graphics_defer_completion(z72_u32 a,z72_u32 b) { (void)a; (void)b; }
void z72_graphics_bind_lcd_backdrop(int (*c)(const short r[4])) { (void)c; }
void z72_guide_underlay(int on) { (void)on; }
int z72_f2_photo_context(void) { return 1; }
int z72_f2_photo_view(void) { return 1; }
int z72_f2_pressed(z72_u32 p,z72_u32 b) { (void)p; (void)b; return 0; }
int z72_f2_held(z72_u32 p,z72_u32 b) { (void)p; (void)b; return 0; }
int z72_f2_was_held(z72_u32 p,z72_u32 b) { (void)p; (void)b; return 0; }
z72_u32 z72_f2_active_target(const struct z72_f2_action *a,z72_u32 b) { return a->target(b); }
z72_u32 test_select(z72_u32 slot,z72_u32 opacity) { return composition_select_image(slot) && composition_select_opacity(opacity); }
z72_u32 test_assign(void) { const z72_u32 done=(z72_u32)save(0,1); composition_load_selected(); return done; }
/* Success, and the number of saves above it. */
z72_u32 test_reset(z72_u32 refuse)
{ saves=0; deny=refuse; const z72_u32 done=(z72_u32)z72_custom_reset_run(); deny=0; return done|saves<<8; }
z72_u32 test_options(void) { return composition_options(); }
z72_u32 test_loaded(void) { return (z72_u32)composition_available(); }
z72_u32 z72_main(const struct z72_api *api) { (void)api; return 0; }
'''

# Trap focus and photo highlights with the real user mode routing and a card that can refuse writes.
USER_MODE = r'''
#include "features.h"
#include "user_settings.h"
#include "extension_settings_internal.h"
#include "trap.h"
#include "highlights.h"
extern const struct extension_settings_profile trap_settings_profiles[];
extern __attribute__((visibility("hidden"))) const struct z72_feature z72_custom_reset,z72_photo_highlights;
static const struct z72_feature trap={.settings_profiles=trap_settings_profiles,.reset_custom=trap_reset_custom};
const struct z72_feature *z72_feature_registry[]={&trap,&z72_photo_highlights,&z72_custom_reset};
static extension_settings_save_route route;
static z72_u32 writes,deny;
int trap_available(void) { return 1; }
const struct z72_feature_setup zebra_setup;
int zebra_menu_ready(void) { return 1; }
void zebra_install(void) {}
void zebra_live(void) {}
void zebra_packet_update(enum z72_display_channel c,void *m) { (void)c; (void)m; }
int zebra_packet_cancel(const void *m) { (void)m; return 0; }
void zebra_packet_complete(z72_u32 a,z72_u32 b) { (void)a; (void)b; }
int extension_settings_record_valid(const struct extension_settings_file *s,const z72_u32 *w,z72_u32 n,extension_record_valid v)
{ return v ? v(w,n) : n==1 && s->valid(w[0]); }
z72_u32 extension_settings_load_record(struct extension_settings_file *s,z72_u32 *w,z72_u32 n,extension_record_valid v)
{ (void)s; (void)w; (void)n; (void)v; return 0; }
z72_u32 extension_settings_read_slot(struct extension_settings_file *s,z72_u32 *w,z72_u32 n,extension_record_valid v,z72_u32 slot)
{ (void)s; (void)w; (void)n; (void)v; (void)slot; return 0; }
int extension_settings_write_slot(const struct extension_settings_file *s,const z72_u32 *w,z72_u32 n,extension_record_valid v,z72_u32 slot)
{ (void)s; (void)w; (void)n; (void)v; (void)slot; ++writes; return !deny; }
int extension_settings_slot_exists(z72_u32 slot) { (void)slot; return 0; }
int extension_settings_clear_slot(z72_u32 slot) { (void)slot; return 1; }
void extension_settings_route_saves(extension_settings_save_route r) { route=r; }
char extension_settings_module_drive(void) { return 'B'; }
int extension_settings_save(const struct extension_settings_file *s,z72_u32 v) { return route(s,&v,1,0); }
int z72_inline_call_install(void *p,z72_u32 a) { (void)p; (void)a; return 0; }
int z72_inline_entry_install(void *p,z72_u32 a) { (void)p; (void)a; return 0; }
void z72_photo_menu_refresh_status(const struct z72_feature_setup *s) { (void)s; }
void z72_movie_menu_refresh_status(const struct z72_feature_setup *s) { (void)s; }
void z72_setup_menu_refresh_status(const struct z72_feature_setup *s) { (void)s; }
z72_u32 test_load(void) { return (z72_u32)z72_user_settings_load(); }
z72_u32 test_change(void) { return trap_save(TRAP_DEFAULT^TRAP_ENABLED) && zebra_save(2,3); }
z72_u32 test_state(void) { return (trap_options()!=TRAP_DEFAULT)|(zebra_settings()!=ZEBRA_DEFAULT)<<1; }
z72_u32 test_reset(z72_u32 refuse)
{ writes=0; deny=refuse; const z72_u32 done=(z72_u32)z72_custom_reset_run(); deny=0; return done|writes<<8; }
z72_u32 z72_main(const struct z72_api *api) { (void)api; return 0; }
'''


# Stands in for Setup > Feature modules. The registry of a fixture already leaves out what is off.
SWITCHES = r'''#include "modules.h"
z72_u32 f2_off;
int z72_feature_registered(z72_u32 index) { return index!=Z72_INDEX_f2_controls || !f2_off; }
'''


def build(directory, features, fixture, *sources, include=()):
    """Module image and symbols of the sources with a fixture."""
    d = Path(directory)
    (d/'feature_registry.h').write_text(f'#define Z72_FEATURE_COUNT {features}u\n')
    module_registry.write(d, build_modules.FEATURES)
    (d/'fixture.c').write_text(SWITCHES+fixture)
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
    LIMIT = 1000000  # instructions per call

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
        self.uc.emu_start(address | 1, STOP, count=self.LIMIT)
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


class CompositionResetTests(Module):
    CARD_CLOSED, CARD_READ = 0x104d3c90, 0x104d3d82
    PICTURE_BYTES = 128+4*368*240
    LIMIT = 50000000  # a picture is copied pixel by pixel

    @classmethod
    def setUpClass(cls):
        plugins = ROOT/'extensions/plugins'
        with tempfile.TemporaryDirectory() as directory:
            cls.built = build(directory, 2, COMPOSITION, plugins/'custom_reset/reset.c', plugins/'composition_reference/overlay.c',
                              plugins/'composition_reference/settings.c', include=(plugins/'composition_reference',))

    def setUp(self):
        self.load(*self.built)
        self.uc.mem_map(0x10300000, 0x300000)
        for address in (0x1034f9ec, 0x1034fa28): self.uc.mem_write(address, struct.pack('<H', 0x4770))  # cache calls
        success = struct.pack('<HHI', 0x4800, 0x4770, 0x043a0080)  # ldr r0,[pc]; bx lr
        self.uc.mem_write(self.CARD_CLOSED, success)
        self.uc.mem_write(self.CARD_READ, struct.pack('<H', 0x4770))
        def read(uc, address, size, data):
            self.write(uc.reg_read(UC_ARM_REG_R3), self.PICTURE_BYTES)
            uc.reg_write(UC_ARM_REG_R0, 0x043a0080)
        self.uc.hook_add(UC_HOOK_CODE, read, begin=self.CARD_READ, end=self.CARD_READ)

    def op(self, name, *args): return self.call(self.symbol('test_'+name), *args)

    def picture(self):
        """(number, opacity 0..255) of the loaded picture"""
        first = self.uc.mem_read(self.symbol('composition_asset')+128, 4)
        return self.op('loaded') and (first[0], first[3])

    def test_reset_drops_the_loaded_picture(self):
        self.assertEqual((self.op('select', 2, 4), self.op('assign'), self.picture()), (1, 1, (3, 255)))
        self.assertEqual(self.op('reset', 0) & 255, 1)
        self.assertEqual((self.op('options'), self.picture()), (2 << 8, 0))
        self.assertEqual((self.op('assign'), self.picture()), (1, (1, 128)))

    def test_failed_reset_keeps_the_loaded_picture(self):
        self.op('select', 2, 4)
        before = self.op('options')
        self.assertEqual(self.op('reset', 1) & 255, 0)
        self.assertEqual((self.op('options'), self.picture()), (before, (3, 255)))

    def test_reset_at_the_defaults_saves_nothing(self):
        self.assertEqual(self.op('reset', 1), 1)


class UserModeResetTests(Module):
    MODES = {'M': 1, 'U1': 7}

    @classmethod
    def setUpClass(cls):
        plugins = ROOT/'extensions/plugins'
        with tempfile.TemporaryDirectory() as directory:
            cls.built = build(directory, 3, USER_MODE, plugins/'custom_reset/reset.c', plugins/'trap_focus/settings.c',
                              plugins/'photo_highlights/settings.c', ROOT/'extensions/sdk/settings/user_settings.c',
                              include=(plugins/'trap_focus', plugins/'photo_highlights'))

    def start(self, mode):
        self.load(*self.built)
        self.uc.mem_map(0x10600000, 0x100000)
        for address, value in ((0x1063c7d4, mode), (0x1062e59c, 100)):  # mode dial, playback state
            self.uc.mem_write(address, struct.pack('<HH', 0x2000 | value, 0x4770))
        self.assertEqual(self.op('load'), 1)

    def op(self, name, *args): return self.call(self.symbol('test_'+name), *args)

    def test_reset_at_the_defaults_needs_no_card(self):
        for name, mode in self.MODES.items():
            with self.subTest(mode=name):
                self.start(mode)
                self.assertEqual((self.op('state'), self.op('reset', 1), self.op('reset', 0)), (0, 1, 1))

    def test_changed_settings_are_reset_or_kept_together(self):
        for name, mode in self.MODES.items():
            with self.subTest(mode=name):
                self.start(mode)
                self.assertEqual((self.op('change'), self.op('state')), (1, 3))
                self.assertEqual((self.op('reset', 1) & 255, self.op('state')), (0, 3))
                self.assertEqual((self.op('reset', 0), self.op('state')), (1 | 2 << 8, 0))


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
        self.load_all()

    def op(self, *args): return self.call(self.symbol('test_call'), *args)

    def load_all(self):
        for target in (LCD, EVF, MOVIE_LCD, MOVIE_EVF): self.op(target | 2)

    def words(self, target): return [self.op(target | 7)] + [self.op(target | 6, p) for p in range(6)]

    def save(self, target, words):
        self.write(STACK+0x200, *words)
        return self.op(target | 8, STACK+0x200)

    def record(self, target):
        return list(self.read(self.symbol('record')+4*8*(target >> 8), self.read(self.symbol('counts')+4*(target >> 8))[0]))

    def load_record(self, words, target=LCD):
        if words: self.write(self.symbol('record')+4*8*(target >> 8), *words)
        self.write(self.symbol('counts')+4*(target >> 8), len(words))
        self.op(target | 2)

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

    def test_f2_controls_off_keeps_the_saved_functions(self):
        """The buttons have no extension function then. Switched on again, they are as before."""
        self.write(self.symbol('targets'), 3, 4, 5, 0, 6, 7, 8, 9)
        self.write(self.symbol('values'), 21, 22)
        self.write(self.symbol('f2_off'), 1)
        self.assertEqual(self.call(self.reset_wrapper(), 40, 0, 0, 2), 42)
        self.assertEqual(self.read(self.symbol('targets'), 8), (3, 4, 5, 0, 6, 7, 8, 9))
        self.assertEqual(self.read(self.symbol('save_count'))[0], 0)
        self.assertEqual(self.read(self.symbol('values'), 2), (0, 0))
        self.assertEqual((self.native_calls, self.read(self.symbol('commits'))[0]), (1, 2))

    def test_rows_that_are_off_are_not_touched(self):
        """A feature that is off is an empty entry, whatever its own state says."""
        registry, empty = self.symbol('z72_feature_registry'), STACK+0x800
        on = self.read(registry, 4)
        self.write(self.symbol('targets'), 3, 4, 5, 0, 6, 7, 8, 9)
        wrapper = self.reset_wrapper()
        for off in range(3):
            with self.subTest(off=off):
                self.write(registry, *(empty if i == off else f for i, f in enumerate(on)))
                self.write(self.symbol('values'), 21, 22)
                self.write(self.symbol('targets'), 3, 4, 5, 0, 6, 7, 8, 9)
                changed = [PHOTO[0] | ON, 1, *PHOTO[2:]]
                self.assertEqual([self.save(LCD, changed), self.save(EVF, changed)], [1, 1])
                self.write(self.symbol('snapshot_count'), 0 if off == 1 else 1)  # the fixture wants two before the first write
                self.native_calls = 0
                self.assertEqual(self.call(wrapper, 40, 0, 0, 2), 42)
                self.assertEqual(self.native_calls, 1)
                self.assertEqual(self.read(self.symbol('values'), 2), (21 if off == 0 else 0, 22 if off == 2 else 0))
                kept = off == 1
                self.assertEqual(self.read(self.symbol('targets'), 8), (3, 4, 5, 0, 6, 7, 8, 9) if kept else (0, 4, 0, 0, 0, 7, 8, 9))
                self.assertEqual(self.words(LCD) == changed, kept)

    def test_every_feature_with_a_reset_keeps_the_reset_on(self):
        """custom_reset runs while one of its clients is on, so each feature with a reset has to be one."""
        found = set()
        for path in (ROOT/'extensions/plugins').rglob('*.c'):
            for name, entry in re.findall(r'struct z72_feature z72_(\w+)=\{(.*?)\};', path.read_text(encoding='utf-8'), re.S):
                if '.reset_custom=' in entry: found.add(name)
        self.assertEqual(found | {'f2_controls'}, set(module_registry.SERVICES['custom_reset']))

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
        changed = [PHOTO[0] | ON, 1, *PHOTO[2:]]
        self.assertEqual([self.save(LCD, changed), self.save(EVF, changed)], [1, 1])
        wrapper = self.reset_wrapper()
        self.write(self.symbol('fail_at'), 7)  # three f2 saves, reset0, both displays, reset1
        self.assertEqual(self.call(wrapper, 40, 0, 0, 2), 1)
        self.assertEqual(self.native_calls, 0)
        for target in (LCD, EVF):
            self.assertEqual([self.record(target), self.words(target)], [changed, changed])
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
        self.assertEqual([self.words(t) for t in (LCD, EVF, MOVIE_LCD, MOVIE_EVF)], [PHOTO, PHOTO, MOVIE, MOVIE])
        self.assertEqual([self.op(LCD | 3), self.op(MOVIE_LCD | 3)], [0, 0])
        self.assertEqual(self.read(self.symbol('stored'))[0], 0)

    def test_unchanged_pages_of_the_former_fork_are_the_camera_screens(self):
        """It had no Custom pages switch: a record with its default pages meant Nikon's screens."""
        self.load_record([ON | INFO | 15, *FORK])
        self.load_record([ON | 15, *FORK], EVF)
        self.assertEqual([self.words(LCD), self.words(EVF), self.op(3)], [PHOTO, PHOTO, 0])

    def test_changed_pages_of_the_former_fork_are_kept(self):
        for target, flags in ((LCD, ON | INFO | 15), (EVF, ON | 15)):
            for page in range(4):
                with self.subTest(target=target, page=page):
                    pages = FORK.copy()
                    pages[page] = 15 | (6 << 8)  # 6 is the 6x6 grid
                    self.load_record([flags, *pages], target)
                    self.assertEqual(self.words(target), [flags, *pages, 0, FOCAL])  # Display 5 stays out of the cycle
                    self.assertEqual(self.op(3), 1)
            self.load_record([], target)

    def test_a_page_left_out_or_the_switch_off_is_kept(self):
        self.load_record([ON | INFO | 7, *FORK])
        self.assertEqual(self.words(LCD), [ON | INFO | 7, *FORK, 0, FOCAL])
        self.load_record([15, 1, 2, 3, 4])
        self.assertEqual(self.words(LCD), [15, 1, 2, 3, 4, 0, FOCAL])  # no switch: Nikon's screens

    def test_former_separate_rows_move_into_the_pages(self):
        for name, i, value in (('focal', 0, 0), ('graph', 2, 1), ('level', 3, 2)):
            self.write(self.symbol('fields')+4*i, value)
        self.write(self.symbol('ev'), 1)
        self.load_record([ON | INFO | 15, 255 | FOLLOW | HISTOGRAM, *FORK[1:]])
        styles = WAVEFORM | (2 << 19)
        self.assertEqual(self.words(LCD), [ON | INFO | 15] + [(w & ~FOCAL) | EV | styles for w in
                         (255 | FOLLOW | HISTOGRAM, *FORK[1:])] + [0, EV | styles])

    def test_saved_pages_come_back_after_a_restart(self):
        edited = [ON | INFO | FIFTH | 15, 255 | (6 << 8), 0, 15 | HISTOGRAM | WAVEFORM, 7 | EV, 1, FOCAL | EV]
        self.assertEqual(self.save(LCD, edited), 1)
        self.assertEqual([self.record(LCD), self.words(EVF), self.op(3)], [edited, PHOTO, 1])
        self.load_all()
        self.assertEqual([self.words(LCD), self.words(EVF), self.op(MOVIE_LCD | 3)], [edited, PHOTO, 0])

    def test_wrong_records_are_not_used_or_saved(self):
        wrong = ([], [31, 1], [31, 1, 2, 3], [31, 1, 2, 3, 4, 5], [16], [16 | 128, 1, 2, 3, 4], [63, 7 << 8, 2, 3, 4],
                 [ON | 15 | FIFTH, 7 << 8, 0, 0, 0, 0, 0], [ON, 0, 0, 0, 0, 0, 0], [ON | 1, 0, 0, 0, 0, 0, HISTOGRAM])
        for words in wrong:
            with self.subTest(words=words):
                self.load_record(words)
                self.assertEqual(self.words(LCD), PHOTO)
                if len(words) == 7: self.assertEqual(self.save(LCD, words), 0)

    def test_only_the_monitor_has_the_information_display(self):
        words = [ON | INFO, *PHOTO[1:]]
        self.assertEqual([self.save(t, words) for t in (LCD, EVF)], [1, 0])
        self.assertEqual([self.words(LCD), self.words(EVF)], [words, PHOTO])

    def test_reset_covers_both_displays_of_one_mode(self):
        changed = lambda words: [words[0] | ON, 1, *words[2:]]
        for target, words in ((LCD, PHOTO), (EVF, PHOTO), (MOVIE_LCD, MOVIE), (MOVIE_EVF, MOVIE)):
            self.assertEqual(self.save(target, changed(words)), 1)
        self.assertEqual([self.op(LCD | 3), self.op(MOVIE_LCD | 3)], [1, 1])
        self.assertEqual(self.op(LCD | 5), 1)
        self.assertEqual([self.record(LCD), self.record(EVF), self.words(EVF)], [PHOTO]*3)
        self.assertEqual([self.op(LCD | 3), self.op(MOVIE_LCD | 3)], [0, 1])
        self.assertEqual(self.op(MOVIE_LCD | 5), 1)
        self.assertEqual([self.record(MOVIE_LCD), self.record(MOVIE_EVF), self.op(MOVIE_LCD | 3)], [MOVIE, MOVIE, 0])
        stored = self.read(self.symbol('stored'))[0]
        self.assertEqual([self.op(LCD | 5), self.op(MOVIE_LCD | 5)], [1, 1])  # already default: no write
        self.assertEqual(self.read(self.symbol('stored'))[0], stored)


if __name__ == '__main__':
    unittest.main(verbosity=2)
