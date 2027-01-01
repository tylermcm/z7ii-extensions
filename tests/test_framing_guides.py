# SPDX-License-Identifier: MIT
"""Execute the compiled framing grid line styles and composition guides on ARM.

Run with Python + Unicorn and clang/lld on PATH (or Z72_ZIG pointing at Zig).
No firmware bytes: OpenVG entry points are Python stand-ins at their documented
C 1.70 addresses (docs/composition-guides.md), and the export table is a
synthetic copy of the names the module checks.
"""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3,
                               UC_ARM_REG_LR, UC_ARM_REG_SP, UC_ARM_REG_PC)

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'extensions'))
sys.path.insert(0, str(ROOT / 'tools'))
import build_modules
from tools import module
import z72_guide_paths

BASE, STACK, STOP = 0x2000000, 0x4000000, 0x5000000
MSG, BATCH, ENTRIES, DESC = 0xb2a00000, 0xb2a00100, 0xb2a00200, 0xb2a00300
CLEAR_MSG, CLEAR_RECT = 0xb2a01000, 0xb2a01100
CONTEXT, CLIPS = 0xb2a02000, 0xb2a02100
EXPORTS, NAMES = 0x1239ae28, 0x1209b000
VG = {'vgFinish': 0x106432cb, 'vgSetf': 0x106433af, 'vgSeti': 0x106433cb, 'vgSetfv': 0x106433e7,
      'vgSetiv': 0x10643407, 'vgGetf': 0x10643427, 'vgGeti': 0x10643441, 'vgGetVectorSize': 0x1064345b,
      'vgGetfv': 0x10643475, 'vgGetiv': 0x10643495, 'vgSetParameteri': 0x10643557,
      'vgSetParameterfv': 0x106435fb, 'vgCreatePath': 0x10643acf, 'vgDestroyPath': 0x10643b23,
      'vgAppendPathData': 0x10643b8d, 'vgDrawPath': 0x10643cbb, 'vgCreatePaint': 0x10643cf9,
      'vgDestroyPaint': 0x10643d13, 'vgSetPaint': 0x10643d2b, 'vgGetPaint': 0x10643d47}
ORDER = ['vgGetError', 'vgFlush', 'vgFinish', 'vgSetf', 'vgSeti', 'vgSetfv', 'vgSetiv', 'vgGetf', 'vgGeti',
         'vgGetVectorSize', 'vgGetfv', 'vgGetiv', 'vgSetParameterf', 'vgSetParameteri', 'vgSetParameterfv']
CONTEXT_FN, COMPLETE, SIZE_FN = 0x106449af, 0x105a8b17, 0x10635147

FIXTURE = r'''#include "features.h"
#include "inline_call.h"
#include "live_draw.h"
#include "diagnostics.h"
/* The viewfinder grid hooks of v0.46.0 need Nikon's code and stay out here. */
enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *s,z72_u32 t) { (void)s; (void)t; return Z72_INLINE_BUSY; }
enum z72_inline_result z72_inline_entry_install(const struct z72_inline_site *s,z72_u32 t) { (void)s; (void)t; return Z72_INLINE_BUSY; }
int z72_live_photo_ready(void) { return 0; }
void z72_diagnostics_u32(struct z72_diagnostic_log *l,const char *k,z72_u32 v) { (void)l; (void)k; (void)v; }
#include "extension_settings.h"
#include "graphics.h"
#include "guides.h"
z72_u32 stored,save_ok=1,native_calls,native_rect[4],photo=1,overlays=-1,photo_grid=-1;
int extension_settings_save(const struct extension_settings_file *s,z72_u32 value)
{
    if (!save_ok || !s->valid(value)) return 0;
    stored=value; return 1;
}
int extension_settings_select(struct extension_settings_file *s) { (void)s; return -1; }
int z72_lcd_preset_overlays(void) { return (int)overlays; }
int z72_lcd_photo_grid_style(void) { return (int)photo_grid; }
int z72_f2_photo_context(void) { return (int)photo; }
int composition_owns_clear(void) { return 0; }
void z72_graphics_native(volatile z72_u32 *m)
{
    const volatile z72_u32 *r=(const volatile z72_u32 *)m[5];
    for (int i=0;i<4;++i) native_rect[i]=r[i];
    ++native_calls; m[6]=0x77;
}
z72_u32 chained,deferred;
int z72_graphics_draw_content_after(z72_u32 (*handler)(volatile z72_u32 *),volatile z72_u32 *m)
{
    chained+=handler==grid_guide_draw;
    deferred+=m[3]==(z72_u32)z72_graphics_defer_completion;
    z72_graphics_native(m);
    return 0;
}
void z72_graphics_defer_completion(z72_u32 c,z72_u32 r) { (void)c; (void)r; }
int grid_menu_prepare(void) { return 1; }
void grid_menu_publish(void) {}
void z72_custom_menu_stock_values(void) {}
const struct z72_menu_resources grid_resources;
extern __attribute__((visibility("hidden"))) const struct z72_feature z72_framing_grid;
const struct z72_feature *z72_feature_registry[]={&z72_framing_grid};
int xy[96]; unsigned char commands[48]; z72_u32 anchors[8],anchor_count;
z72_u32 test_call(z72_u32 op,z72_u32 a,z72_u32 b,z72_u32 c)
{
    if (op==0) return grid_save(a);
    if (op==1) { z72_framing_grid.before_display_packet(a,(void *)b); return 0; }
    if (op==2) return grid_guide_build(a,xy,commands,anchors,&anchor_count);
    if (op==3) return grid_guides_prepare()+2*grid_guides_available();
    if (op==4) return grid_guide_draw((volatile z72_u32 *)a);
    if (op==5) { grid_guides_update(); return 0; }
    if (op==6) return grid_style();
    if (op==7) { z72_u32 st[Z72_RESET_WORDS]={0}; grid_guides_reset(Z72_RESET_SNAPSHOT,st); grid_guides_reset(Z72_RESET_APPLY,st); return grid_style(); }
    (void)c;
    return 1;
}
z72_u32 z72_main(const struct z72_api *api) { (void)api; return 0; }
'''

# Stock 4x4 descriptor on a 720 x 480 viewport at (0,0): 3 lines each way, 2 px.
def stock_descriptor():
    d = bytearray(48)
    struct.pack_into('<H', d, 0x14, 0); struct.pack_into('<H', d, 0x18, 720)
    struct.pack_into('<H', d, 0x22, 0); struct.pack_into('<H', d, 0x26, 480)
    struct.pack_into('<H', d, 0x16, 120); struct.pack_into('<H', d, 0x1a, 122); struct.pack_into('<H', d, 0x10, 120)
    struct.pack_into('<H', d, 0x20, 180); struct.pack_into('<H', d, 0x24, 182); struct.pack_into('<H', d, 0x1c, 180)
    d[0x12] = 3; d[0x1e] = 3
    return bytes(d)


class FramingGuideTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        d = Path(cls.temp.name)
        (d/'feature_registry.h').write_text('#define Z72_FEATURE_COUNT 1u\n')
        (d/'fixture.c').write_text(FIXTURE)
        original = subprocess.run
        zig = os.environ.get('Z72_ZIG')
        def run(args, *a, **kw):
            if zig and str(args[0]) in ('clang', 'ld.lld.exe', 'ld.lld'):
                args = [zig, 'clang' if args[0] == 'clang' else 'ld.lld', *args[1:]]
                if args[1] == 'clang': args += ['-isystem', str(Path(zig).parent/'lib/include')]
            return original(args, *a, **kw)
        try:
            subprocess.run = run
            plugins = ROOT/'extensions/plugins'
            cls.image, cls.report = module.build(plugins/'framing_grid/grid.c', plugins/'framing_grid/guides.c',
                ROOT/'extensions/sdk/core/runtime.c', d/'fixture.c', sdk_dir=build_modules.SDK,
                include_dirs=(*build_modules.SDK_INCLUDE_DIRS, plugins/'framing_grid', d))
        finally:
            subprocess.run = original

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def setUp(self):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        for address, size in ((BASE, 0x100000), (STACK, 0x10000), (STOP, 0x1000), (0x10500000, 0x200000),
                              (0x12090000, 0x10000), (0x12390000, 0x10000), (0xb1800000, 0x100000),
                              (0xb2a00000, 0x10000)):
            self.uc.mem_map(address, size)
        header = struct.unpack_from('<4s15I', self.image)
        code = bytearray(self.image[64:64+header[4]])
        for pos in range(64+header[4], len(self.image), 4):
            off, = struct.unpack_from('<I', self.image, pos)
            v, = struct.unpack_from('<I', code, off)
            struct.pack_into('<I', code, off, v+BASE)
        self.uc.mem_write(BASE, bytes(code))
        self.uc.mem_write(0x10500000, b'\x70\x47' * 0x100000)   # every native entry: bx lr
        self.write_exports()
        self.lcd = False
        self.log, self.state = [], {0x1100: 0x1401, 0x1104: 0x2001, 0x1111: 0x1702, 0x1112: 0x1800,
                                    0x1131: 1, 'width': 0x3f800000, 'paint': 0x55, 'scissor': [10, 20, 30, 40]}
        self.uc.hook_add(UC_HOOK_CODE, self.native, begin=0x10500000, end=0x106fffff)
        self.write(CONTEXT+0x1c, CLIPS); self.write(CLIPS+0x208, 1)
        self.write(0xb181d3a4, 1)                       # rear monitor live output

    def write_exports(self):
        names = dict((n, a) for n, a in VG.items())
        pos = NAMES
        table = {}
        full = ORDER + ['?'] * 60
        index = {n: i for i, n in enumerate(full)}
        for n in VG: index.setdefault(n, None)
        fixed = {'vgCreatePath': 36, 'vgDestroyPath': 38, 'vgAppendPathData': 42, 'vgDrawPath': 50,
                 'vgCreatePaint': 51, 'vgDestroyPaint': 52, 'vgSetPaint': 53, 'vgGetPaint': 54}
        for n, a in VG.items():
            i = fixed.get(n, ORDER.index(n) if n in ORDER else None)
            self.uc.mem_write(pos, n.encode() + b'\0')
            self.write(EXPORTS + 8*i, pos, a)
            pos += len(n) + 1

    def write(self, address, *words):
        self.uc.mem_write(address, struct.pack('<'+'I'*len(words), *words))

    def read(self, address, count=1):
        return struct.unpack('<'+'I'*count, self.uc.mem_read(address, count*4))

    def native(self, uc, address, size, _):
        r = [uc.reg_read(x) for x in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)]
        a = address | 1
        name = next((n for n, v in VG.items() if v == a), None)
        result = 0
        s = self.state
        if a == CONTEXT_FN: result = CONTEXT
        elif a == SIZE_FN:
            result = 0xb2a03000 if self.lcd else 0
            uc.mem_write(0xb2a03000, struct.pack('<2H', 720, 480))
        elif a == 0x1056a091:                            # canvas -> its number
            result = 1; uc.mem_write(r[3], struct.pack('<I', 3))
        elif a == 0x1056a0db: result = 3                 # the active one
        elif name == 'vgGeti': result = s.get(r[0], 0)
        elif name == 'vgSeti': s[r[0]] = r[1]
        elif name == 'vgGetf': result = s['width']
        elif name == 'vgSetf': s['width'] = r[1]
        elif name == 'vgGetVectorSize': result = 0
        elif name == 'vgGetPaint': result = s['paint']
        elif name == 'vgSetPaint': s['paint'] = r[0]
        elif name == 'vgGetiv': uc.mem_write(r[2], struct.pack('<4i', *s['scissor']))
        elif name == 'vgSetiv': s['scissor'] = list(struct.unpack('<%di' % r[1], uc.mem_read(r[2], 4*r[1])))
        elif name == 'vgDrawPath': self.drawn_scissor = list(s['scissor'])
        elif name == 'vgCreatePath': result = 0x700
        elif name == 'vgCreatePaint': result = 0x800
        elif name == 'vgAppendPathData':
            n = r[1]
            cmds = bytes(uc.mem_read(r[2], n))
            s['path'] = (n, cmds, r[3])
        if name or a in (CONTEXT_FN, COMPLETE):
            self.log.append((name or hex(a), r[:4], dict((k, v) for k, v in s.items() if not isinstance(k, str))))
        uc.reg_write(UC_ARM_REG_R0, result)
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))

    def symbol(self, name): return BASE+self.report['symbols'][name]

    def call(self, address, *args):
        for reg, value in zip([UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3], args):
            self.uc.reg_write(reg, value)
        self.uc.reg_write(UC_ARM_REG_SP, STACK+0xf000)
        self.uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        self.uc.emu_start(address | 1, STOP, count=2000000)
        return self.uc.reg_read(UC_ARM_REG_R0)

    def op(self, *args): return self.call(self.symbol('test_call'), *args)

    def transform(self, style):
        self.assertEqual(self.op(0, style), 1)
        self.write(MSG + 16, 0x42061004, BATCH)
        self.write(BATCH, 1, ENTRIES)
        self.write(ENTRIES, 4, DESC)
        self.uc.mem_write(DESC, stock_descriptor())
        self.op(1, 0, MSG)
        d = bytes(self.uc.mem_read(DESC, 48))
        h = lambda o: struct.unpack_from('<H', d, o)[0]
        return dict(y=h(0x16), y2=h(0x1a), x=h(0x20), x2=h(0x24), step_y=h(0x10), step_x=h(0x1c),
                    rows=d[0x12], cols=d[0x1e])

    def test_six_by_six_uses_five_even_lines(self):
        t = self.transform(6)
        self.assertEqual((t['x'], t['x2'], t['step_x'], t['cols']), (120, 122, 120, 5))
        self.assertEqual((t['y'], t['y2'], t['step_y'], t['rows']), (80, 82, 80, 5))

    def test_existing_line_styles_unchanged(self):
        self.assertEqual(self.transform(1)['cols'], 3)                       # stock 4x4 kept
        t = self.transform(2); self.assertEqual((t['x'], t['step_x'], t['cols']), (240, 240, 2))
        t = self.transform(4); self.assertEqual((t['x'], t['step_x'], t['cols']), (360, 360, 1))
        t = self.transform(3); self.assertEqual((t['x'], t['cols']), (276, 2))   # 0.382 x 720 even

    def test_guides_leave_nikon_grid_descriptor_alone(self):
        for style in range(8, 15):
            t = self.transform(style)
            self.assertEqual((t['x'], t['step_x'], t['cols'], t['rows']), (180, 180, 3, 3))

    def test_settings_accept_only_known_styles(self):
        for style in range(20):
            self.assertEqual(self.op(0, style), int(style in (0, 1, 2, 3, 4, 6) or 8 <= style <= 14), style)

    def test_paths_match_generator_and_mirror(self):
        items, _ = z72_guide_paths.assets()
        assets = {n: p for n, p in items}
        def built(style):
            n = self.op(2, style)
            cmds = bytes(self.uc.mem_read(self.symbol('commands'), n))
            count = sum(3 if c == 12 else 1 for c in cmds)
            xy = struct.unpack('<%di' % (2*count), self.uc.mem_read(self.symbol('xy'), 8*count))
            anchors = self.read(self.symbol('anchors'), self.read(self.symbol('anchor_count'))[0])
            return cmds, xy, anchors
        for style, name in ((8, 'spiral'), (12, 'triangles'), (14, 'dynamic')):
            cmds, xy, anchors = built(style)
            self.assertEqual(list(cmds), assets[name].commands)
            self.assertTrue(all(0 <= v <= 720*16 for v in xy[::2]) and all(0 <= v <= 480*16 for v in xy[1::2]))
            self.assertTrue(all(i < 720*480 for i in anchors))
        _, base, _ = built(8)
        for style, mx, my in ((9, 1, 0), (10, 0, 1), (11, 1, 1)):
            _, xy, _ = built(style)
            for i in range(0, len(xy), 2):
                ex = 11520 - base[i] if mx else base[i]
                ey = 7680 - base[i+1] if my else base[i+1]
                self.assertLessEqual(abs(xy[i] - ex), 1); self.assertLessEqual(abs(xy[i+1] - ey), 1)
        self.assertEqual(self.op(2, 6), 0)   # line grids have no path

    def test_generated_header_is_current(self):
        self.assertEqual((ROOT/'extensions/plugins/framing_grid/guide_assets.h').read_text(encoding='utf-8'),
                         z72_guide_paths.header_text())

    def test_export_table_gates_guides(self):
        self.assertEqual(self.op(3), 3)
        self.uc.mem_write(NAMES, b'vgFinisX')   # first name differs
        self.assertEqual(self.op(3), 1)

    def live_clear(self, rect, target=2):
        self.write(0xb181d3a4, 1)                       # rear monitor
        self.uc.mem_write(0xb1808bec, bytes([target]))
        self.write(CLEAR_RECT, *rect, 0, 0, 0)
        self.write(CLEAR_MSG, 1, 2, 3, COMPLETE, 0x42010017, CLEAR_RECT, 0)
        return self.op(4, CLEAR_MSG)

    def test_clear_draws_guide_scissored_and_restores_state(self):
        self.assertEqual(self.op(3), 3)
        self.assertEqual(self.op(0, 12), 1)
        self.op(5)                                       # GUI task picks the wanted guide
        self.state[0x1131] = 0                           # Nikon's scissoring off: clip to the clear
        before = dict((k, v) for k, v in self.state.items() if not isinstance(k, str))
        self.assertEqual(self.live_clear((100, 50, 200, 100)), 1)
        self.assertEqual(self.read(self.symbol('native_calls'))[0], 1)
        # The clear goes on to the handlers after the guide (Viewfinder area), once.
        self.assertEqual((self.read(self.symbol('chained'))[0], self.read(self.symbol('deferred'))[0]), (1, 1))
        self.assertEqual(self.read(self.symbol('native_rect'), 4), (100, 50, 200, 100))
        names = [e[0] for e in self.log]
        self.assertIn('vgDrawPath', names)
        draw = next(e for e in self.log if e[0] == 'vgDrawPath')
        self.assertEqual(draw[1][1], 1)                  # stroke only
        self.assertEqual(draw[2][0x1104], 0x2003)        # source-over blending while drawing
        self.assertEqual(draw[2][0x1131], 1)             # scissored to the cleared rectangle
        self.assertEqual(self.drawn_scissor, [100, 50, 200, 100])
        setiv = [e for e in self.log if e[0] == 'vgSetiv']
        self.assertEqual(self.state['scissor'], [10, 20, 30, 40])   # Nikon's scissor back
        n, cmds, _ = self.state['path']
        self.assertEqual(n, 6)                           # three move/line pairs
        self.assertGreaterEqual(len(setiv), 2)
        after = dict((k, v) for k, v in self.state.items() if not isinstance(k, str))
        self.assertEqual(before, after)
        self.assertEqual(self.state['width'], 0x3f800000)
        self.assertEqual(self.state['paint'], 0x55)
        self.assertEqual(names.index('vgDrawPath') < names.index('vgFinish') < names.index(hex(COMPLETE)), True)

    def test_scissor_is_clear_rect_intersected_with_nikon_scissor(self):
        self.op(3); self.op(0, 14); self.op(5)
        self.state['scissor'] = [0, 0, 400, 300]
        self.assertEqual(self.live_clear((300, 200, 200, 100)), 1)
        draw = [e for e in self.log if e[0] == 'vgSetiv']
        self.assertEqual(draw[0][1][1], 4)               # one rectangle while drawing
        self.assertEqual(self.drawn_scissor, [300, 200, 100, 100])
        self.assertEqual(self.state['scissor'], [0, 0, 400, 300])

    def test_path_is_cached_per_guide(self):
        self.op(3); self.op(0, 8); self.op(5)
        self.state[0x1131] = 0
        for _ in range(3): self.assertEqual(self.live_clear((0, 0, 720, 480)), 1)
        names = [e[0] for e in self.log]
        self.assertEqual((names.count('vgCreatePath'), names.count('vgDrawPath'), names.count('vgDestroyPath')), (1, 3, 0))
        self.op(0, 9); self.op(5)
        self.live_clear((0, 0, 720, 480))
        names = [e[0] for e in self.log]
        self.assertEqual((names.count('vgCreatePath'), names.count('vgDestroyPath'), names.count('vgCreatePaint')), (2, 1, 1))

    def test_no_guide_outside_live_view_or_on_own_page_grid(self):
        self.op(3); self.op(0, 8)
        self.write(self.symbol('photo'), 0); self.op(5)
        self.assertEqual(self.live_clear((0, 0, 720, 480)), 0)
        self.write(self.symbol('photo'), 1); self.write(self.symbol('overlays'), 2 << 8); self.op(5)
        self.assertEqual(self.live_clear((0, 0, 720, 480)), 0)   # Custom DISP page with 3x3
        self.write(self.symbol('overlays'), 5 << 8); self.op(5)
        self.assertEqual(self.live_clear((0, 0, 720, 480)), 1)   # page follows d13
        self.write(self.symbol('photo_grid'), 5); self.op(5)
        self.assertEqual(self.live_clear((0, 0, 720, 480)), 1)
        # A capture hides the page with 3x3 from the overlay policy.
        self.write(self.symbol('overlays'), 0xffffffff); self.write(self.symbol('photo_grid'), 2); self.op(5)
        self.assertEqual(self.live_clear((0, 0, 720, 480)), 0)
        self.write(self.symbol('photo_grid'), 0xffffffff); self.op(5)
        self.assertEqual(self.live_clear((0, 0, 720, 480)), 1)
        self.assertEqual(self.live_clear((0, 0, 100, 100), target=1), 0)   # scratch: full clears only
        self.assertEqual(self.live_clear((0, 0, 720, 480), target=1), 1)

    def test_guide_returns_after_a_silent_erase_also_below_the_dark_frame(self):
        canvas, shade, line = 0xbd200000, 0x81010101, 0xc0808080
        self.uc.mem_map(0xbd200000, 0x200000)
        for address in (0xb1d00000, 0xb2000000, 0xb2500000): self.uc.mem_map(address, 0x100000)
        self.op(3); self.op(0, 8)
        self.lcd = True                                  # both sizes and the canvas are known
        self.write(0xb181d384, canvas)
        self.uc.mem_write(0xb1808bd0, struct.pack('<H', 1))
        for _ in range(25): self.op(5)
        self.live_clear((0, 0, 720, 480))
        anchors = self.read(self.symbol('anchors'), self.read(self.symbol('anchor_count'))[0]) if self.op(2, 8) else ()
        self.assertGreater(len(anchors), 3)
        kicks = lambda: self.read(self.symbol('grid_guide_kicks'))[0]
        def paint(*pixels):
            for i, at in enumerate(anchors): self.write(canvas+4*at, pixels[i % len(pixels)])
        for erased in ((0,), (shade,), (0, shade)):
            paint(line); self.op(5); before = kicks()
            for seen in ((line, shade), (shade, 0, line)):
                paint(*seen); self.op(5); self.assertEqual(kicks(), before)
            paint(*erased); self.op(5); self.op(5)
            self.assertEqual(kicks(), before+1, erased)  # one request, then Nikon clears
            self.live_clear((0, 0, 720, 480))

    def test_line_style_never_draws_and_reset_clears_guide(self):
        self.op(3); self.op(0, 3); self.op(5)
        self.assertEqual(self.live_clear((0, 0, 720, 480)), 0)
        self.op(0, 11)
        self.assertEqual(self.op(7), 0)                   # Reset custom settings: guide -> Off
        self.op(0, 6)
        self.assertEqual(self.op(7), 6)                   # line grids keep upstream behavior


if __name__ == '__main__':
    unittest.main()
