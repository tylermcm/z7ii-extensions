# SPDX-License-Identifier: MIT
"""Execute the compiled placement planner/binder on ARM. No firmware fixture.

Run with Python + Unicorn and clang/lld on PATH (or Z72_ZIG pointing at Zig).
The synthetic stock metadata deliberately omits vendor instructions and images.
"""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib
import random
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_LR, UC_ARM_REG_SP

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'extensions'))
import build_modules
from tools import module, module_registry

BASE, STACK, STOP, BUFFER = 0x2000000, 0x4000000, 0x5000000, 0x6000000
HOSTS = [(0xb1853e64, 0x117d2e48, 0x11810d08, 42, 0xb2bbc6c8),
         (0xb18556dc, 0x11820628, 0x11872874, 36, 0xb2bb7e14),
         (0xb1852724, 0x11766f68, 0x1178a3ac, 29, 0xb2bb9d88),
         (0xb1853984, 0x117bae48, 0x117c3464, 11, 0xb2bb7524)]
# Features with root rows, grouped exactly as upstream v0.33.0.
GROUPS = {0: [0, 9, 14, 16, 18, 19, 28, 29, 30, 38], 5: [20, 21],
          4: [12, 13, 15, 22, 23, 27, 32, 33], 1: [3, 4], 6: [6], 3: [8], 2: [7]}
# Registry order these tests use. Features added later follow without root rows.
FIRST = ('iso_double_click', 'movie_limit', 'movie_rotation', 'movie_raw', 'slow_shutter', 'open_gate',
         'movie_bitrate', 'inverted_playback', 'filtered_playback', 'portrait_display',
         'flexible_color', 'pixel_merge', 'pixel_shift', 'pre_capture', 'custom_disp',
         'photo_highlights', 'focal_length', 'framing_grid', 'histogram_horizon', 'new_horizon',
         'firmware_info', 'diagnostics', 'shutter_sound', 'trap_focus', 'afc_feedback',
         'af_area_shortcut', 'f2_controls', 'composition_reference', 'wifi_settings', 'ftp_upload',
         'browser_gallery', 'subject_tracking', 'tracking_reacquire', 'custom_wide_af', 'bird_af',
         'aircraft_af', 'vehicle_af', 'usb_af', 'battery_percent', 'photo_orientation', 'custom_reset',
         'auto_capture')
HELP_FEATURE = 22  # declares root-row help (label offset 1)
EMPTY_HELP = 23    # the same, with an empty help text: no ? on that row
HIDDEN_FEATURE = 19  # its row can be hidden for a whole boot
POLICY = sum(1 for line in (ROOT/'extensions/sdk/menu/menu_placement.c').read_text().splitlines()
             if line.startswith('    P('))

# The layout as shipped: the setup group of every feature with a root row, and the
# blocks of rows with the stock row above each one (-1: top).
SHIPPED_GROUPS = {
    0: ('portrait_display', 'custom_disp', 'custom_movie_disp', 'operation_improvements', 'iso_double_click',
        'screenshots', 'wifi_settings', 'ftp_upload',
        'android_mta_send', 'browser_gallery', 'control_panel_battery'),
    5: ('firmware_info', 'diagnostics', 'module_menu'),
    4: ('hplus', 'flexible_color', 'film_simulation', 'soft_glow', 'skin_softening', 'starlight_view', 'c_series_switch',
        'release_mode', 'pixel_shift',
        'pre_capture', 'photo_highlights', 'shutter_sound', 'trap_focus', 'non_cpu_focus',
        'subject_boxes', 'photo_xpan', 'digital_teleconverter', 'date_stamp', 'composition_reference',
        'tracking_reacquire', 'people_af', 'pet_af', 'afc_tracking', 'subject_shield', 'custom_wide_af', 'unified_af',
        'self_timer_lamp', 'auto_capture', 'lens_exif'),
    1: ('movie_raw', 'slow_shutter', 'movie_nlog'),
    6: ('movie_bitrate', 'movie_record_countup', 'movie_af', 'movie_wide'),
    3: ('filtered_playback',), 2: ('inverted_playback',)}
# Photo features with a second row in the Movie Shooting Menu.
SHIPPED_MOVIE_ROWS = ('non_cpu_focus', 'tracking_reacquire', 'people_af', 'pet_af', 'subject_shield', 'unified_af')
INDEX = {name[4:]: i for i, name in enumerate(build_modules.FEATURES)}
SHIPPED_LABELS = {0: {11: 0x724, 22: 0x517, 30: 0x75b, 35: 0x3fe, 38: 0x795}, 1: {27: 0x22a, 34: 0x673},
                  2: {5: 0x3e1, 6: 0x5f9}, 3: {3: 0x7b9, 7: 0x178}}
SHIPPED_BLOCKS = {
    0: ((-1, 'operation_improvements', 'android_mta_send'),
        (11, 'portrait_display'),                                  # Limit monitor mode selection
        (22, 'shutter_sound'),                                     # Beep options
        (30, 'ftp_upload', 'browser_gallery', 'wifi_settings'),    # Connect to PC
        (35, 'control_panel_battery'),                             # Battery info
        (38, 'screenshots'),                                       # Save/load menu settings
        (41, 'firmware_info', 'diagnostics', 'module_menu')),
    1: ((27, 'custom_wide_af', 'people_af'),                       # AF-area mode
        (34, 'pixel_shift', 'auto_capture'),                       # Focus shift shooting
        (35, 'hplus', 'flexible_color', 'film_simulation', 'soft_glow', 'skin_softening', 'starlight_view',
         'c_series_switch', 'release_mode', 'non_cpu_focus', 'subject_boxes', 'photo_xpan', 'digital_teleconverter', 'date_stamp', 'pet_af',
         'afc_tracking', 'subject_shield', 'unified_af', 'self_timer_lamp', 'lens_exif')),
    2: ((5, 'movie_bitrate'),                                      # Movie quality
        (6, 'movie_raw', 'slow_shutter', 'movie_nlog'),            # Movie file type
        (28, 'movie_record_countup', 'movie_af', 'movie_wide', *SHIPPED_MOVIE_ROWS)),
    3: ((3, 'filtered_playback'), (7, 'inverted_playback'))}
SHIPPED_CODES = {4: {13: 'trap_focus', 14: 'tracking_reacquire'},
                 5: {3: 'pre_capture', 16: 'photo_highlights', 17: 'composition_reference',
                     18: 'custom_disp', 19: 'custom_movie_disp'},
                 6: {13: 'iso_double_click'}}

class Fixture(unittest.TestCase):
    """Builds the placement code with a registry of root rows and synthetic stock tables."""
    groups, first = GROUPS, FIRST
    extras = {HELP_FEATURE: ',.label_count=2,.label=label,.help=1',
              EMPTY_HELP: ',.label_count=2,.label=empty_label,.help=1',
              HIDDEN_FEATURE: ',.visible=visible'}

    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        d = Path(cls.temp.name)
        # The fixture keeps the v0.33.0 registry order (indices in GROUPS).
        # Features added upstream later get IDs after it, without root rows,
        # so their policy entries compile but take no part in these checks.
        names = ['z72_'+n for n in cls.first]
        names += [n for n in build_modules.FEATURES if n not in names]
        module_registry.write(d, names)
        (d/'feature_registry.h').write_text(f'#define Z72_FEATURE_COUNT {len(names)}u\n'
                                            f'#define Z72_MODULE_COUNT {len(module_registry.MODULES)}u\n')
        registry = []
        for i in range(len(names)):
            group = next((g for g, members in cls.groups.items() if i in members), None)
            if group is not None:
                extra = cls.extras.get(i, '')
                registry.append(f'static const struct z72_feature_setup s{i}={{.group={group},.value=value,.prepare=prepare{extra}}};\n'
                                f'static const struct z72_feature f{i}={{.setup=&s{i}}};\n')
            else:
                registry.append(f'static const struct z72_feature f{i}={{0}};\n')
        (d/'fixture.c').write_text('''#include "features.h"
#include "modules.h"
#include "extension_settings.h"
#include "setup_switch.h"
#include "movie_options.h"
#include "menu_placement.h"
#include "native_code_images.h"
#include "menu_child.h"
#include "menu_title.h"
static struct z72_menu_back_patch patch;
static struct setup_switch_menu choice;
static z72_u32 value(void) { return 0xd2; }
__attribute__((unused)) static z72_u32 movie_value(void) { return 0xd1; }
__attribute__((unused)) static const struct z72_feature_setup movie_row={.value=movie_value};
static z72_u32 modules_off[3];
z72_u32 extension_settings_load_record(struct extension_settings_file *s,z72_u32 *w,z72_u32 n,extension_record_valid v) {
    (void)s; (void)n; (void)v; for (z72_u32 i=0;i<3;++i) w[i]=modules_off[i]; return 3;
}
int extension_settings_save_record(const struct extension_settings_file *s,const z72_u32 *w,z72_u32 n,extension_record_valid v) {
    (void)s; (void)n; (void)v; for (z72_u32 i=0;i<3;++i) modules_off[i]=w[i]; return 1;
}
static z72_u32 prepared;
static const struct setup_switch_menu *prepare(z72_u32 label,z72_u32 *cell,z72_u32 row,z72_open_setup_choice open) {
    (void)cell; (void)row; (void)open; choice.header[0]=label; ++prepared; return &choice;
}
__attribute__((unused)) static const unsigned short *label(z72_u32 language,z72_u32 offset) { (void)language; (void)offset; return u"Text"; }
__attribute__((unused)) static const unsigned short *empty_label(z72_u32 language,z72_u32 offset) { (void)language; return offset ? u"" : u"Text"; }
static int hidden;
static int visible(void) { return !hidden; }
z72_u32 z72_feature_icon_limit(void) { return 5701; }
/* Every row's map: one event, the stock ? list route and the end marker. */
static z72_u32 maps[80],events[80][4][4];
static int custom_available;
int z72_custom_menu_available(void) { return custom_available; }
void extension_settings_finish_startup(void) {}
struct z72_menu_page z72_movie_options_bind(z72_u32 i,const struct z72_movie_options *options,z72_u32 label,z72_u32 *cell,z72_u32 row) {
    (void)i; (void)options; (void)label; (void)cell; (void)row; return (struct z72_menu_page){0};
}
''' + ''.join(registry) + '__attribute__((visibility("hidden"))) const struct z72_feature *const z72_feature_catalog[]={' +
            ','.join(f'&f{i}' for i in range(len(names))) + '''};
z72_u32 test_call(z72_u32 op,z72_u32 a,z72_u32 b,z72_u32 c) {
    (void)c;
    if (op==12) { modules_off[0]=a; modules_off[1]=b; modules_off[2]=c; return 0; }
    /* Start of the camera: switches, then places for the codes, then the rows. */
    if (!op) { z72_modules_register(); z72_code_images_set_base(0x15e4); z72_code_images_reserve(97); z72_placement_init(); z72_code_images_plan(); return 0; }
    if (op==1) { struct z72_placed_row r=z72_placement_row(a,b); return (r.feature<<16)|r.row; }
    if (op==2) {
        for (z72_u32 r=0;r<80;++r) {
            maps[r]=(z72_u32)events[r];
            for (z72_u32 c=0;c<16;++c) events[r][c/4][c%4]=0;
            events[r][0][0]=0x257; events[r][1][0]=0x252; events[r][2][0]=0x31a;
        }
        z72_placement_bind(a,(z72_u32 (*)[7])b,maps,3,0); return 0;
    }
    if (op==8) { hidden=a; return 0; }
    if (op==9) return (z72_u32)events[a];
    if (op==4) { custom_available=a; return 0; }
    if (op==5) return z72_menu_patch_back(&patch,(const z72_u32 *)a,(z72_menu_callback)b);
    if (op==3) { z72_placement_refresh(z72_feature_registry[a]->setup); return 0; }
    if (op==6) return z72_title_add_code((z72_u32 (*)[8])a,(const z72_u32 (*)[8])b,Z72_TITLE_ENTRIES,c,0x28a);
    if (op==10) return prepared;
    if (op==11) { z72_menu_restore_back(&patch); return 0; }
    if (op==7) return z72_title_copy((z72_u32 (*)[8])a,(const z72_u32 (*)[8])b,c);
    return 1;
}
z72_u32 z72_main(const struct z72_api *api) { (void)api; return 0; }
''')
        original = subprocess.run
        zig = os.environ.get('Z72_ZIG')
        def run(args, *a, **kw):
            if zig and str(args[0]) in ('clang', 'ld.lld.exe', 'ld.lld'):
                args = [zig, 'clang' if args[0]=='clang' else 'ld.lld', *args[1:]]
                if args[1]=='clang': args += ['-isystem', str(Path(zig).parent/'lib/include')]
            return original(args, *a, **kw)
        try:
            subprocess.run = run
            cls.image, cls.report = module.build(ROOT/'extensions/sdk/menu/menu_placement.c',
                ROOT/'extensions/sdk/core/features.c', ROOT/'extensions/sdk/core/modules.c', ROOT/'extensions/sdk/menu/native_code_images.c',
                ROOT/'extensions/sdk/menu/value_pictures.c', ROOT/'extensions/sdk/menu/value_picture_codec.c',
                ROOT/'extensions/sdk/core/runtime.c', d/'fixture.c', sdk_dir=build_modules.SDK,
                include_dirs=(*build_modules.SDK_INCLUDE_DIRS, d))
        finally:
            subprocess.run = original

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def setUp(self):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        self.uc.mem_map(BASE, 0x100000)
        self.uc.mem_map(STACK, 0x10000)
        self.uc.mem_map(STOP, 0x1000)
        self.uc.mem_map(BUFFER, 0x10000)
        self.uc.mem_map(0x11600000, 0x300000)
        self.uc.mem_map(0xb1800000, 0x100000)
        self.uc.mem_map(0xb2bb0000, 0x20000)
        header = struct.unpack_from('<4s15I', self.image)
        code = bytearray(self.image[64:64+header[4]])
        for pos in range(64+header[4], len(self.image), 4):
            off, = struct.unpack_from('<I', self.image, pos)
            v, = struct.unpack_from('<I', code, off)
            struct.pack_into('<I', code, off, v+BASE)
        self.uc.mem_write(BASE, bytes(code))
        for h, rows, maps, count, page in HOSTS:
            self.write(h+12, rows, maps, 0x80000+count)
            for i in range(count):
                self.write(rows+i*28, 0x900+i, 0xffff, 0xffff, 0, 0x1001, 0xd1, 0x100+i)
        self.write(HOSTS[1][1]+34*28, 0x673)
        self.write(HOSTS[0][1]+22*28, 0x517)
        self.write(HOSTS[0][1]+35*28, 0x3fe)
        self.write(HOSTS[2][1]+6*28, 0x5f9)
        self.write(HOSTS[3][1]+7*28, 0x178)
        self.table = BASE+self.report['symbols']['placements']
        self.original_policy = self.uc.mem_read(self.table, POLICY*16)

    def write(self, address, *words):
        self.uc.mem_write(address, struct.pack('<'+'I'*len(words), *words))

    def read(self, address, count=1):
        return struct.unpack('<'+'I'*count, self.uc.mem_read(address, count*4))

    def call(self, name, *args):
        for reg, value in zip([UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3], args):
            self.uc.reg_write(reg, value)
        self.uc.reg_write(UC_ARM_REG_SP, STACK+0xf000)
        self.uc.reg_write(UC_ARM_REG_LR, STOP|1)
        self.uc.emu_start((BASE+self.report['symbols'][name])|1, STOP, count=10000000)
        return self.uc.reg_read(UC_ARM_REG_R0)

    def init(self): self.call('test_call', 0, 0, 0, 0)
    def rows(self, host):
        n = self.call('z72_placement_count', host)
        return dict((r>>16, r&0xffff) for r in [self.call('test_call', 1, host, j, 0) for j in range(n)])

class PlacementTests(Fixture):
    def setUp(self):
        super().setUp()
        # Tests start with the complete upstream policy, then mutate table entries
        # in guest memory to exercise the very same compiled code as later moves.
        for pos in range(POLICY):
            feature, host, anchor, order = struct.unpack_from('<4I', self.original_policy, pos*16)
            group = next((g for g, members in GROUPS.items() if feature in members), None)
            if group is None: continue  # added after v0.33.0: no root row here
            host = {0:0,5:0,4:1,1:2,6:2,3:3,2:3}[group]
            anchor = {0:0,5:0xffff,4:0xffff,1:0x5f9,6:0xffff,3:0,2:0x178}[group]
            self.write(self.table+pos*16, feature, host, anchor, GROUPS[group].index(feature))

    def move(self, feature, host, anchor, order=0):
        # Some features of the fixture have no entry of their own (any more). They
        # take one from a later feature, which has no row in the fixture.
        entries = [self.read(self.table+i*16)[0] for i in range(POLICY)]
        rows = {f for members in GROUPS.values() for f in members}
        i = entries.index(feature) if feature in entries else next(i for i, f in enumerate(entries) if f not in rows)
        self.write(self.table+i*16, feature, host, anchor, order)

    def test_upstream_positions_and_ids(self):
        self.init()
        expected = [{**dict(zip(GROUPS[0],range(10))),20:52,21:53},
                    dict(zip(GROUPS[4],range(36,44))), {3:7,4:8,6:31}, {8:0,7:9}]
        for host, rows in enumerate(expected): self.assertEqual(self.rows(host), rows)
        locations = BASE+self.report['symbols']['locations']
        self.assertEqual(self.read(locations+38*24+16)[0], 0x2ff6)
        self.assertEqual(self.read(locations+22*24+16)[0], 0x3323)

    def test_several_blocks_and_explicit_order(self):
        self.move(38,0,0x3fe)
        self.move(22,0,0x517)
        self.move(12,1,0x673)
        self.move(19,0,0x517,2)
        self.init()
        self.assertEqual(self.rows(0)[22]+1,self.rows(0)[19])
        self.assertLess(self.rows(0)[19],self.rows(0)[38])
        self.assertEqual(self.rows(1)[12],35)
        allrows = list(self.rows(0).values())
        self.assertEqual(len(allrows),len(set(allrows)))

    def test_missing_cross_host_anchor_falls_back_without_losing_row(self):
        self.move(22,0,0xdead)
        self.init()
        self.assertNotIn(22,self.rows(0))
        self.assertEqual(self.rows(1)[22],39)
        self.assertEqual(sum(len(self.rows(h)) for h in range(4)),25)

    def test_duplicate_anchor_falls_back(self):
        self.move(22,0,0x517)
        self.write(HOSTS[0][1]+23*28,0x517)
        self.init()
        self.assertEqual(self.rows(1)[22],39)

    def test_unavailable_custom_host_falls_back(self):
        self.move(23,4,0xffff)
        self.init()
        self.assertEqual(self.rows(1)[23],40)

    def test_copy_keeps_every_stock_row_and_map(self):
        self.move(38,0,0x3fe)
        self.move(22,0,0x517)
        self.init()
        _, source, maps, count, _ = HOSTS[0]
        for i in range(count): self.write(maps+i*4,0x123000+i)
        # Fifth and sixth AAPCS args on stack for direct copy invocation.
        self.uc.reg_write(UC_ARM_REG_SP,STACK+0xf000)
        self.write(STACK+0xf000,maps,count)
        self.call('z72_placement_copy_stock',0,BUFFER,BUFFER+0x4000,source)
        added = set(self.rows(0).values())
        stock = [i for i in range(count+len(added)) if i not in added]
        for i,dest in enumerate(stock):
            self.assertEqual(self.read(BUFFER+dest*28,7),self.read(source+i*28,7))
            self.assertEqual(self.read(BUFFER+0x4000+dest*4)[0],0x123000+i)

    def test_binding_refresh_and_direct_cell_follow_destination(self):
        self.move(22,0,0x517)
        self.init()
        self.call('test_call',2,0,BUFFER,0)
        row = self.rows(0)[22]
        cell = BUFFER+row*28+20
        self.assertGreater(self.read(BUFFER+row*28)[0],0x9e4)
        self.call('test_call',3,22,0,0)
        self.assertEqual(self.read(cell)[0],0xd2)
        self.write(BUFFER+0x8000,0xb2bb7e14,999)
        self.call('z72_placement_status_parent',cell,BUFFER+0x8000,BUFFER+0x8004)
        self.assertEqual(self.read(BUFFER+0x8000,2),(HOSTS[0][4],row))

    LIST_ROUTE = (0x252, 0x1063af3b, 0x1063af95, 0x430)
    PAGE_ROUTE = (0x27f, 0x1063af39, 0x1063afcb, 6)

    def help_routes(self, valid=True, limit=0x4000):
        # Nikon's ? routes: Setup list map row 13 and a stock 0x27f entry, and
        # the label count beyond which Nikon draws label zero.
        self.write(0x1180b848+13*16, *self.LIST_ROUTE)
        self.write(0x117ef188, *self.PAGE_ROUTE[:3], 6 if valid else 0x431)
        self.write(0xb1810798, limit)

    def row_events(self, row):
        table = self.call('test_call',9,row,0,0)
        return [self.read(table+16*i, 4) for i in range(4)]

    def test_root_row_help_words_follow_declaration(self):
        self.help_routes()
        self.init()
        for i in range(36+8): self.write(BUFFER+i*28, 0, 0xffff, 0xffff, 0, 0, 0, 0)
        self.call('test_call',2,1,BUFFER,0)
        rows = self.rows(1)
        helped = self.read(BUFFER+rows[HELP_FEATURE]*28, 3)
        self.assertGreater(helped[0], 0x9e4)
        self.assertEqual(helped[1:], (helped[0]+1, helped[0]))
        # The ? page route is added in the spare entry, before the end marker.
        self.assertEqual(self.row_events(rows[HELP_FEATURE]),
                         [(0x257, 0, 0, 0), self.LIST_ROUTE, self.PAGE_ROUTE, (0x31a, 0, 0, 0)])
        for feature, row in rows.items():
            if feature != HELP_FEATURE:
                self.assertEqual(self.read(BUFFER+row*28, 3)[1:], (0xffff, 0xffff))
                self.assertEqual(self.row_events(row)[2:], [(0x31a, 0, 0, 0), (0, 0, 0, 0)])

    def test_root_row_help_needs_stock_routes_and_room_in_the_label_table(self):
        for wrong in (dict(valid=False), dict(limit=0x9e5)):
            with self.subTest(**wrong):
                self.help_routes(**wrong)
                self.init()
                for i in range(36+8): self.write(BUFFER+i*28, 0, 0xffff, 0xffff, 0, 0, 0, 0)
                self.call('test_call',2,1,BUFFER,0)
                row = self.rows(1)[HELP_FEATURE]
                self.assertEqual(self.read(BUFFER+row*28, 3)[1:], (0xffff, 0xffff))
                self.assertEqual(self.row_events(row)[2:], [(0x31a, 0, 0, 0), (0, 0, 0, 0)])

    def test_hidden_row_leaves_no_gap(self):
        self.init()
        shown, locations = self.rows(0), BASE+self.report['symbols']['locations']
        self.assertEqual(shown[HIDDEN_FEATURE], 5)
        self.call('test_call',8,1,0,0)
        self.init()
        hidden = self.rows(0)
        self.assertNotIn(HIDDEN_FEATURE, hidden)
        self.assertEqual(self.call('z72_placement_feature_host', HIDDEN_FEATURE), 8)  # Z72_HOST_COUNT
        self.assertEqual(sorted(hidden.values()), [*range(9), 51, 52])
        self.assertEqual(sorted(self.read(locations+f*24+16)[0] for f in hidden),
                         [0x2fff-i for i in reversed(range(11))])

    def test_hidden_custom_setting_takes_no_number(self):
        self.write(0xb1850564+12,0x116e0130,0x1171e4e8,0x8003d)
        self.call('test_call',4,1,0,0)
        self.write(0x116e0130+20*28,0x26c)
        self.move(HIDDEN_FEATURE,5,0x26c)
        self.init()
        self.assertEqual(self.call('z72_placement_stock_code',5,21),4)
        self.call('test_call',8,1,0,0)
        self.init()
        self.assertEqual(self.rows(5),{})
        self.assertEqual(self.call('z72_placement_stock_code',5,21),3)

    def test_code_image_reserve_covers_the_shipped_policy(self):
        self.uc.mem_write(self.table, bytes(self.original_policy))
        self.write(0xb1850564+12,0x116e0130,0x1171e4e8,0x8003d)
        self.call('test_call',4,1,0,0)
        for row, label in ((20,0x26c),(30,0x707)): self.write(0x116e0130+row*28,label)
        self.init()
        in_d = [struct.unpack_from('<4I', self.original_policy, i*16)[1] for i in range(POLICY)].count(5)
        self.assertEqual(self.call('z72_code_images_reserve',97), 2*in_d)  # d15 and up, plain and changed
        self.assertLessEqual(self.call('z72_code_images_plan'), 2*in_d)
        for room in range(40):  # Never more than there is room for; value pictures come second.
            places = self.call('z72_code_images_reserve',room)
            self.assertEqual(places, 0 if room<in_d else max(in_d,min(2*in_d,room-3)))

    def place_six_codes(self, room):
        self.write(0xb1850564+12,0x116e0130,0x1171e4e8,0x8003d)
        self.call('test_call',4,1,0,0)
        for i,feature in enumerate((13,15,22,23,0,27)): self.move(feature,5,0xffff,i)
        self.init()
        self.assertEqual(len(self.rows(5)),6)
        self.call('z72_code_images_reserve',room)
        return [n for n in range(15,30) if self.call('z72_code_known',5,n)]

    def test_a_page_title_waits_while_codes_have_one_picture(self):
        # The title must not take the only place of a code before the list shows its asterisk.
        for room,places,single in ((9,7,1),(11,8,1),(79,14,0)):
            self.place_six_codes(room)
            self.assertEqual(self.call('z72_code_images_reserve',room),places)
            self.assertEqual(self.call('z72_code_single',5,15),single,room)
            self.assertEqual([self.call('z72_code_single',5,14),self.call('z72_code_single',7,15)],[0,0])

    def test_codes_take_a_place_when_first_shown(self):
        self.assertEqual(self.place_six_codes(11),[15,16,17,18,19,20])  # d1 to d14 are Nikon's own
        image = lambda n,changed: self.call('z72_code_image',5,n,changed)
        self.assertEqual([image(18,1),image(15,0),image(18,0)],[0x15e4,0x15e5,0x15e6])
        self.assertEqual([image(18,1),image(15,0),image(18,0)],[0x15e4,0x15e5,0x15e6])  # kept
        self.assertEqual(image(15,1),0x15e7)       # the last one that leaves a place for the other four
        self.assertEqual([image(16,0),image(16,1)],[0x15e8]*2)  # an old asterisk, never a missing number
        self.assertEqual([image(17,1),image(19,0),image(20,1)],[0x15e9,0x15ea,0x15eb])
        self.assertEqual([image(17,0),image(19,1),image(20,0)],[0x15e9,0x15ea,0x15eb])
        self.assertEqual(image(21,0),0)

    def test_every_code_is_shown_in_any_order(self):
        rng = random.Random(3)
        self.place_six_codes(97)
        # The policy also counts features without a row in this fixture.
        least = next(room for room in range(40) if self.call('z72_code_images_reserve',room))
        self.assertIn(least,(6,7))
        for room in (least,9,10,11,12,15,17,97):
            for _ in range(6):
                self.setUp()
                known = self.place_six_codes(room)
                self.assertEqual(len(known),6)
                seen = {}
                for _ in range(40):
                    n,changed = rng.choice(known),rng.randrange(2)
                    got = self.call('z72_code_image',5,n,changed)
                    self.assertTrue(0x15e4<=got<0x15e4+min(room,16),(room,n,hex(got)))
                    self.assertEqual(seen.setdefault(got,n),n)  # one number per place
        self.setUp()
        self.assertEqual(self.place_six_codes(least-1),[])  # upstream's menu instead
        # The custom host is then unavailable, so rows keep their setup group's slot.
        self.assertEqual(self.call('z72_code_images_prepare'),0)

    def test_custom_groups_share_one_stock_list_and_keep_group_order(self):
        self.write(0xb1850564+12,0x116e0130,0x1171e4e8,0x8003d)
        self.call('test_call',4,1,0,0)
        self.move(23,4,0xffff)
        self.move(13,5,0xffff)
        self.move(0,6,0xffff)
        self.init()
        self.assertEqual(self.rows(4),{23:12})
        self.assertEqual(self.rows(5),{13:34})
        self.assertEqual(self.rows(6),{0:54})
        self.assertNotIn(23,self.rows(1))
        self.assertEqual(self.call('z72_code_image',4,13,0),0x749)
        self.assertEqual(self.call('z72_code_image',6,13,0),0x773)
        self.assertGreaterEqual(self.call('z72_code_image',5,15,1),0x15e4)

    def test_mid_group_insert_renumbers_following_codes(self):
        self.write(0xb1850564+12,0x116e0130,0x1171e4e8,0x8003d)
        self.call('test_call',4,1,0,0)
        custom=0x116e0130
        self.write(custom+20*28,0x26c)  # d2 Max. continuous release
        self.write(custom+30*28,0x707)  # d12 Framing grid display
        self.write(custom+51*28,0x7f9)  # f12 and g9 share this label
        self.write(custom+60*28,0x7f9)
        self.move(13,5,0x26c)
        self.move(15,5,0x707)
        self.move(22,5,0xffff)
        self.move(0,6,0x7f9)
        self.init()
        self.assertEqual(self.rows(5),{13:21,15:32,22:35})
        self.assertEqual(self.rows(6),{0:55})  # only f12 matches; g9 is ignored
        self.assertEqual([self.call('z72_placement_code',5,i) for i in range(3)],[3,14,17])
        self.assertEqual(self.call('z72_placement_code',6,0),13)
        self.assertEqual([self.call('z72_placement_stock_code',5,r) for r in (19,20,21,30,31,32)],[1,2,4,13,15,16])
        self.assertEqual(self.call('z72_placement_stock_code',4,11),12)
        self.assertEqual([self.call('z72_placement_stock_row',5,r) for r in (20,21,30,31,32)],[20,22,31,33,34])
        self.assertEqual(self.call('z72_placement_stock_row',6,51),54)
        # Native C 1.70 images for renumbered stock items, plain and changed.
        self.assertEqual([self.call('z72_code_image',5,n,0) for n in (1,3,10,11,13,14)],
                         [0x755,0x757,0x75e,0xecc,0xece,0x151b])
        self.assertEqual([self.call('z72_code_image',5,n,1) for n in (1,3,10,11,13,14)],
                         [0x797,0x799,0x7a0,0xed0,0xed2,0x151c])
        self.assertEqual([self.call('z72_code_image',4,n,c) for n,c in ((1,0),(12,1),(13,1))],[0x73d,0x78a,0x78b])

    def test_custom_anchor_outside_its_group_falls_back(self):
        self.write(0xb1850564+12,0x116e0130,0x1171e4e8,0x8003d)
        self.call('test_call',4,1,0,0)
        self.write(0x116e0130+40*28,0x26c)  # label exists, but in f, not d
        self.move(13,5,0x26c)
        self.init()
        self.assertEqual(self.rows(5),{})
        self.assertEqual(self.rows(1)[13],37)

    def test_child_back_patch_preserves_internal_callbacks_and_original_events(self):
        header,maps,events=BUFFER,BUFFER+0x100,BUFFER+0x200
        self.write(header,0x1000,0,0,0,maps,0x10001)
        self.write(maps,events)
        for i in range(16): self.write(events+i*16,0x200+i,0x100001,0x100003,0x430)
        self.write(events,0x256,0,0,0x431)
        self.write(events+16,0x271,0x100005,0,0x430)
        self.write(events+15*16,0x31a,0,0,0)
        original=bytes(self.uc.mem_read(events,256))
        self.assertEqual(self.call('test_call',5,header,0x100007,0),1)
        patched_maps=self.read(header+16)[0]
        patched=self.read(patched_maps)[0]
        self.assertEqual(self.read(patched,4),(0x256,0x100007,0,0x430))
        self.assertEqual(self.read(patched+16,4),(0x271,0x100005,0,0x430))
        self.assertEqual(bytes(self.uc.mem_read(events,256)),original)
        self.assertEqual(self.call('test_call',5,header,0x100007,0),1)
        self.assertEqual(self.read(header+16)[0],patched_maps)
        # Another menu opens the same page with its own Back, then Custom Settings again.
        self.call('test_call',11,0,0,0)
        self.assertEqual(self.read(header+16)[0],maps)
        self.assertEqual(self.call('test_call',5,header,0x100007,0),1)
        self.assertEqual(self.read(header+16)[0],patched_maps)

    def test_child_back_patch_covers_rows_added_to_the_same_list_later(self):
        """The viewfinder and the monitor display list share a header with 4 and 7 rows."""
        header,maps,events=BUFFER,BUFFER+0x100,BUFFER+0x400
        self.write(header,0,0,0,0,maps,0x40004)
        for row in range(7):
            self.write(maps+4*row,events+0x200*row)
            for i in range(16): self.write(events+0x200*row+16*i,0x31a if i==15 else 0x1000+i,row,0,0x430)
            self.write(events+0x200*row,0x256,0,0,0x431)
        def patched(rows):
            table=[self.read(p) for p in range(self.read(header+16)[0],self.read(header+16)[0]+4*rows,4)]
            return [self.read(p[0],4) if p[0] else None for p in table],[self.read(p[0]+16,2) if p[0] else None for p in table]
        for rows in (4,7,4,7):
            self.write(header+20,rows<<16|rows)
            self.assertEqual(self.call('test_call',5,header,0x100007,0),1)
            self.assertEqual(patched(rows),([(0x256,0x100007,0,0x430)]*rows,[(0x1001,row) for row in range(rows)]))
        self.write(header+20,0x90009)
        self.assertEqual(self.call('test_call',5,header,0x100007,0),0)

    def test_child_back_patch_accepts_a_row_map_with_one_appended_event(self):
        # Composition reference appends one event: 0x31a is the 17th entry.
        header,maps,events=BUFFER,BUFFER+0x100,BUFFER+0x200
        self.write(header,0x1000,0,0,0,maps,0x10001)
        self.write(maps,events)
        for i in range(17): self.write(events+i*16,0x200+i,0x100001,0x100003,0x430)
        self.write(events,0x256,0,0,0x431)
        self.write(events+16*16,0x31a,0,0,0)
        self.assertEqual(self.call('test_call',5,header,0x100007,0),1)
        patched=self.read(self.read(header+16)[0])[0]
        self.assertEqual(self.read(patched,4),(0x256,0x100007,0,0x430))
        self.assertEqual(self.read(patched+15*16,4),(0x20f,0x100001,0x100003,0x430))
        self.assertEqual(self.read(patched+16*16),(0x31a,))

    def test_module_title_gets_nikon_code_entry_after_existing_widgets(self):
        src,dest=BUFFER,BUFFER+0x400
        title=(0x52e,1,1,0,0x8004e,0x300272,1,0xa250000)
        back=(0xd43,4,0,0,0x4027c,0x3402cc,0x29b,0x40000)
        end=(0,0,0,0,0,0,1,1)
        self.write(src,*title,*back,*end,*(0x77,)*8)
        original=bytes(self.uc.mem_read(src,4*32))
        self.assertEqual(self.call('test_call',6,dest,src,0x1777),1)
        self.assertEqual(self.read(dest,8),(0x52e,1,1,0,0x80074,0x300272,1,0xa250000))
        self.assertEqual(self.read(dest+32,8),back)
        self.assertEqual(self.read(dest+64,8),(0x1777,4,1,0,0xa004e,0x2e0072,0x28a,0x7dc0000))
        self.assertEqual(self.read(dest+96,8),end)
        self.assertEqual(bytes(self.uc.mem_read(src,4*32)),original)
        # No Setup-style title text, no image or no terminator: unchanged layout.
        self.write(src+16,0x80074)
        self.assertEqual(self.call('test_call',6,dest,src,0x1777),0)
        self.write(src+16,0x8004e)
        self.assertEqual(self.call('test_call',6,dest,src,0),0)
        for e in range(10): self.write(src+e*32,*title)
        self.assertEqual(self.call('test_call',6,dest,src,0x1777),0)

    def test_stock_title_copy_stops_at_its_own_terminator(self):
        src,dest=BUFFER,BUFFER+0x400
        self.write(src,0x803,1,1,0,0x80074,0x300272,1,0x72b0000,
                   0xece,4,1,0,0xa004e,0x2e0072,0x28a,0x7dc0000,
                   0,0,0,0,0,0,1,1, 0x21a,1,1,0,0x8004e,0x300272,1,0x72c0000)
        self.write(dest+3*32,*(0x55,)*8)
        self.assertEqual(self.call('test_call',7,dest,src,10),2)
        self.assertEqual(self.read(dest+32,2),(0xece,4))
        self.assertEqual(self.read(dest+64,8),(0,0,0,0,0,0,1,1))
        self.assertEqual(self.read(dest+96),(0x55,))
        self.assertEqual(self.call('test_call',7,dest,src,2),0)

    @staticmethod
    def png(raw, level=6, strategy=zlib.Z_DEFAULT_STRATEGY):
        def chunk(kind,data):
            return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data))
        compressor=zlib.compressobj(level,zlib.DEFLATED,15,8,strategy)
        data=compressor.compress(raw)+compressor.flush()
        return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',36,36,8,0,0,0,0))+chunk(b'IDAT',data)+chunk(b'IEND',b'')

    def test_mask_codec_matches_zlib_for_stored_fixed_and_dynamic_blocks(self):
        rng=random.Random(7)
        for level,strategy in [(0,0),(6,zlib.Z_FIXED),(9,zlib.Z_DEFAULT_STRATEGY)]:
            pixels=bytes(rng.randrange(256) if i%4 else 0 for i in range(1296))
            raw=b''.join(b'\0'+pixels[y*36:(y+1)*36] for y in range(36))
            png=self.png(raw,level,strategy)
            self.uc.mem_write(BUFFER,png)
            self.assertEqual(self.call('z72_code_decode',BUFFER,len(png),BUFFER+0x4000),1)
            self.assertEqual(bytes(self.uc.mem_read(BUFFER+0x4000,1296)),pixels)
            self.call('z72_code_encode',BUFFER+0x4000,BUFFER+0x5000)
            encoded=bytes(self.uc.mem_read(BUFFER+0x5000,1400))
            self.assertEqual(zlib.decompress(encoded[41:1384]),raw)

    def test_mask_codec_rejects_bad_crc_truncation_and_oversized_stream(self):
        valid=self.png((b'\0'+bytes(36))*36)
        corrupt=bytearray(valid);corrupt[29]^=1
        oversized=self.png(bytes(1333))
        for png in [valid[:40],bytes(corrupt),oversized]:
            self.uc.mem_write(BUFFER,png)
            self.assertEqual(self.call('z72_code_decode',BUFFER,len(png),BUFFER+0x4000),0)

class ShippedLayoutTests(Fixture):
    """The placement table of this build, unchanged, with every feature that has a root row."""
    groups = {g: [INDEX[name] for name in names] for g, names in SHIPPED_GROUPS.items()}
    first, extras = (), {INDEX['control_panel_battery']: ',.visible=visible',
                         **{INDEX[name]: f',.movie=&s{INDEX[name]}' for name in SHIPPED_MOVIE_ROWS},
                         **{INDEX[name]: ',.movie=&movie_row' for name in ('people_af', 'pet_af')}}
    count = sum(map(len, SHIPPED_GROUPS.values()))+len(SHIPPED_MOVIE_ROWS)

    def setUp(self):
        super().setUp()
        for host, labels in SHIPPED_LABELS.items():
            for row in range(HOSTS[host][3]): self.write(HOSTS[host][1]+row*28, labels.get(row, 0x900+row))
        self.write(0xb1850564+12, 0x116e0130, 0x1171e4e8, 0x8003d)
        for row, label in ((20, 0x26c), (30, 0x707)): self.write(0x116e0130+row*28, label)
        self.call('test_call', 4, 1, 0, 0)

    def expected(self, host, hidden=()):
        rows, above = {}, 0
        for stock, *names in SHIPPED_BLOCKS[host]:
            for name in names:
                if name in hidden: continue
                rows[INDEX[name]] = stock+1+above; above += 1
        return rows

    def test_every_row_sits_at_its_native_place(self):
        self.init()
        for host in SHIPPED_BLOCKS: self.assertEqual(self.rows(host), self.expected(host), host)
        self.assertEqual(sum(len(self.rows(h)) for h in range(7)), self.count)

    def test_movie_rows_of_photo_features(self):
        """Their page is bound once, IDs are unique and a change shows in both menus."""
        self.init()
        for host in range(4): self.call('test_call', 2, host, BUFFER+0x2000*host, 0)
        bound = sum(len(self.rows(h)) for h in range(4))-len(SHIPPED_MOVIE_ROWS)
        self.assertEqual(self.call('test_call', 10, 0, 0, 0), bound)
        rows, locations = self.rows(2), BASE+self.report['symbols']['locations']
        count = len(build_modules.FEATURES)
        ids = [self.read(locations+f*24+16)[0] for f in rows if f not in {INDEX[n] for n in SHIPPED_MOVIE_ROWS}]
        ids += [self.read(locations+(count+INDEX[n])*24+16)[0] for n in SHIPPED_MOVIE_ROWS]
        self.assertEqual(sorted(ids), list(range(0x3270, 0x3270+len(rows))))
        for name in SHIPPED_MOVIE_ROWS:
            feature = INDEX[name]
            host = self.call('z72_placement_feature_host', feature)
            movie = BUFFER+0x4000+28*rows[feature]
            self.assertGreater(self.read(movie)[0], 0x9e4)
            if host < 4: self.assertEqual(self.read(BUFFER+0x2000*host+28*self.rows(host)[feature])[0], self.read(movie)[0])
            self.write(movie+20, 0)
            self.call('test_call', 3, feature, 0, 0)
            self.assertEqual(self.read(movie+20)[0], 0xd1 if name in ('people_af', 'pet_af') else 0xd2)
            if host < 4: self.assertEqual(self.read(BUFFER+0x2000*host+28*self.rows(host)[feature]+20)[0], 0xd2)
            self.write(BUFFER+0x8000, 0, 0)
            self.call('z72_placement_status_parent', movie+20, BUFFER+0x8000, BUFFER+0x8004)
            self.assertEqual(self.read(BUFFER+0x8000, 2), (HOSTS[2][4], rows[feature]))

    def test_custom_settings_codes_and_renumbered_stock_items(self):
        self.init()
        for host, codes in SHIPPED_CODES.items():
            got = {self.call('z72_placement_code', host, i): feature
                   for i, feature in enumerate(self.rows(host))}
            self.assertEqual(got, {n: INDEX[name] for n, name in codes.items()})
        stock = lambda host, first, count: [self.call('z72_placement_stock_code', host, first+i) for i in range(count)]
        self.assertEqual(stock(4, 0, 12), list(range(1, 13)))
        self.assertEqual(stock(5, 19, 14), [1, 2, *range(4, 16)])
        self.assertEqual(stock(6, 40, 12), list(range(1, 13)))

    def test_hidden_row_and_unknown_custom_menu(self):
        self.call('test_call', 8, 1, 0, 0)
        self.init()
        self.assertEqual(self.rows(0), self.expected(0, ('control_panel_battery',)))
        self.call('test_call', 4, 0, 0, 0)  # Custom Settings tables not recognized: Setup and Photo slots
        self.init()
        self.assertEqual([len(self.rows(h)) for h in (4, 5, 6)], [0, 0, 0])
        self.assertEqual(sum(len(self.rows(h)) for h in range(7)), self.count-1)


MODULE_OF = {name: number for number, members, *_ in module_registry.MODULES for name in members.split()}
PLACED = [name for codes in SHIPPED_CODES.values() for name in codes.values()]
ALL_MODULES = {number for number, *_ in module_registry.MODULES}


class ModuleSelectionTests(ShippedLayoutTests):
    """The shipped layout after features were switched off in Setup > Feature modules."""
    # Nikon's own items in a, d and f, and after which of them the extension rows go.
    STOCK = {4: (0, 12), 5: (19, 14), 6: (40, 12)}

    def select(self, off):
        words = [0]*3
        for number in off: words[(number-1)//32] |= 1 << (number-1) % 32
        self.call('test_call', 12, *words)
        self.init()

    def gone(self, off):
        """Features without an entry, worked out from the module list alone."""
        on = ALL_MODULES-set(off)
        for feature, needs in module_registry.REQUIRES_ANY.items():
            if not any(MODULE_OF[n] in on for n in needs): on -= {MODULE_OF[feature]}
        return ({name for name, number in MODULE_OF.items() if number not in on} |
                {name for name, clients in module_registry.SERVICES.items() if not any(MODULE_OF[c] in on for c in clients)})

    def check(self, off):
        self.select(off)
        gone = self.gone(off)
        for index, name in enumerate(build_modules.FEATURES):
            self.assertEqual(bool(self.call('z72_feature_registered', index)), name[4:] not in gone, name)
        for host in SHIPPED_BLOCKS:
            shown = {f: r for f, r in self.expected(host, gone).items()}
            self.assertEqual(self.rows(host), shown, (host, sorted(gone)))
        added = 0
        for host, (first, count) in self.STOCK.items():
            # The group as the user should see it: Nikon's items with our rows between them.
            group = []
            for native in range(1, count+1):
                group.append(native)
                if host == 5 and native == 2: group.append('pre_capture')
            group += [name for n, name in sorted(SHIPPED_CODES[host].items()) if name != 'pre_capture']
            group = [item for item in group if item not in gone]
            codes = {item: n for n, item in enumerate(group, 1)}
            got = {}
            for i, feature in enumerate(self.rows(host)): got[feature] = self.call('z72_placement_code', host, i)
            self.assertEqual(got, {INDEX[item]: n for item, n in codes.items() if isinstance(item, str)}, (host, off))
            for native in range(1, count+1):
                self.assertEqual(self.call('z72_placement_stock_code', host, first+native-1), codes[native], (host, off))
            # The list itself: the same order, one line after the other.
            lines = {**{item: self.call('z72_placement_stock_row', host, first+item-1) for item in group if isinstance(item, int)},
                     **{item: self.rows(host)[INDEX[item]] for item in group if isinstance(item, str)}}
            self.assertEqual([lines[item] for item in group], list(range(first+added, first+added+len(group))), (host, off))
            added += len(group)-count
            # A picture for every code, plain and with asterisk, none twice. Nikon draws f1 to f12 itself.
            pictures = [self.call('z72_code_image', host, n, changed) for n in range(13 if host == 6 else 1, len(group)+1) for changed in (0, 1)]
            self.assertNotIn(0, pictures)
            self.assertEqual(len(set(pictures)), len(pictures), (host, off))

    def test_every_feature_on(self): self.check(())

    def test_every_feature_off(self):
        """Only the three rows without a switch stay, and Custom Settings is Nikon's own list."""
        self.check(ALL_MODULES)
        self.assertEqual({h: len(self.rows(h)) for h in range(7)}, {0: 3, 1: 0, 2: 0, 3: 0, 4: 0, 5: 0, 6: 0})
        self.assertEqual(self.call('z72_code_images_reserve', 97), 0)

    def test_each_switch_alone(self):
        for number in sorted(ALL_MODULES):
            with self.subTest(off=number): self.check({number})
            with self.subTest(on=number): self.check(ALL_MODULES-{number})

    def test_every_mix_of_the_custom_settings_rows(self):
        numbers = sorted({MODULE_OF[name] for name in PLACED})
        for bits in range(1 << len(numbers)):
            self.check({n for i, n in enumerate(numbers) if bits >> i & 1})

    def test_random_mixes(self):
        rng = random.Random(49)
        for _ in range(60): self.check({n for n in ALL_MODULES if rng.random() < .5})

    def test_rows_that_are_off_take_no_picture_places(self):
        for off, codes in ((set(), 5), ({MODULE_OF['pre_capture']}, 4), ({MODULE_OF['custom_disp']}, 3)):
            self.select(off)
            self.assertEqual(self.call('z72_code_images_reserve', 97), 2*codes)

    def test_first_start_after_a_switch_uses_the_old_rows(self):
        """A switch takes effect at the next start, not in the running camera."""
        self.select(())
        before = [self.rows(h) for h in range(7)]
        row = [name for _, members, *_ in module_registry.MODULES for name in [members.split()[0]]].index('trap_focus')
        self.assertEqual(self.call('z72_module_toggle_next_boot', row), 1)
        self.assertEqual([self.rows(h) for h in range(7)], before)
        self.init()
        self.assertEqual(self.rows(4), {INDEX['tracking_reacquire']: 12})


if __name__=='__main__': unittest.main(verbosity=2)
