# SPDX-License-Identifier: MIT
"""Custom Settings d13 row value for composition guides, executed on ARM.

A guide keeps Nikon's line grid (d12 switch) Off, so Nikon's list paint shows
OFF for the row. The module supplies a short guide label after that paint;
Off and line grids keep Nikon's value. Run with Python + Unicorn and
clang/lld on PATH (or Z72_ZIG pointing at Zig). No firmware bytes: Nikon's
list helpers are Python stand-ins at their C 1.70 addresses.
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
import build_modules
from tools import module

BASE, STACK, STOP = 0x2000000, 0x4000000, 0x5000000
PAGE, POOL, WIDGET, HEADER, ROWS, STOCK = 0xb2a00000, 0xb2a00100, 0xb2a00200, 0xb2a00300, 0xb2a01000, 0xb2a02000
SLOTS, SLOT_TEXT = 0xb20287b4, 0xb2a03000
FIND_ROW, HAS_WIDGET, WIDGET_AT, SET_WIDGET, SET_TEXT = 0x10638957, 0x1063464f, 0x1063466d, 0x106361cd, 0x10636a07
D13_CONTROL, D13_ROW, VALUE_SLOT, NIKON_OFF = 0x1c12, 33, 288, 0xd1
STOCK_D13 = (0x707, 0x101, 0x707, 1, 0x1801, 0, D13_CONTROL)
GUIDES = {11: 'SUL', 10: 'SUR', 9: 'SLL', 8: 'SLR', 12: 'Tr\\', 13: 'Tr/', 14: 'Dyn'}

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
#include "guides.h"
#include "stock_value.h"
z72_u32 stored,save_ok=1,refreshed;
void z72_custom_menu_stock_values(void) { ++refreshed; }
int extension_settings_save(const struct extension_settings_file *s,z72_u32 value)
{
    if (!save_ok || !s->valid(value)) return 0;
    stored=value; return 1;
}
int extension_settings_select(struct extension_settings_file *s) { (void)s; return -1; }
int z72_lcd_preset_overlays(void) { return -1; }
int z72_lcd_photo_grid_style(void) { return -1; }
int z72_f2_photo_context(void) { return 1; }
int composition_owns_clear(void) { return 0; }
void z72_graphics_native(volatile z72_u32 *m) { (void)m; }
int z72_graphics_draw_content_after(z72_u32 (*handler)(volatile z72_u32 *),volatile z72_u32 *m) { (void)handler; z72_graphics_native(m); return 0; }
void z72_graphics_defer_completion(z72_u32 c,z72_u32 r) { (void)c; (void)r; }
extern __attribute__((visibility("hidden"))) const struct z72_feature z72_framing_grid;
const struct z72_feature *z72_feature_registry[]={&z72_framing_grid};
z72_u32 test_call(z72_u32 op,z72_u32 a,z72_u32 b,z72_u32 c)
{
    const struct z72_menu_resources *r=z72_framing_grid.resources;
    if (op==0) return grid_save(a);
    if (op==2) return (z72_u32)r->stock_value();
    if (op==3) { z72_stock_values_paint((const z72_u32 *)a); return 0; }
    if (op==4) { z72_u32 st[Z72_RESET_WORDS]={0}; grid_guides_reset(Z72_RESET_SNAPSHOT,st); grid_guides_reset(Z72_RESET_APPLY,st); return grid_style(); }
    if (op==5) { z72_stock_values_rows((z72_u32 (*)[7])a,b,(const z72_u32 (*)[7])c,40); return 0; }
    if (op==7) return r->stock_control|(r->stock_slot<<16);
    return 1;
}
z72_u32 z72_main(const struct z72_api *api) { (void)api; return 0; }
'''


class FramingGridValueTests(unittest.TestCase):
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
                plugins/'framing_grid/menu.c', ROOT/'extensions/sdk/core/runtime.c', d/'fixture.c',
                sdk_dir=build_modules.SDK,
                include_dirs=(*build_modules.SDK_INCLUDE_DIRS, plugins/'framing_grid', d))
        finally:
            subprocess.run = original

    @classmethod
    def tearDownClass(cls):
        cls.temp.cleanup()

    def setUp(self):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        for address, size in ((BASE, 0x100000), (STACK, 0x10000), (STOP, 0x1000), (0x10500000, 0x200000),
                              (0xb1800000, 0x100000), (0xb2000000, 0x100000), (0xb2a00000, 0x10000)):
            self.uc.mem_map(address, size)
        header = struct.unpack_from('<4s15I', self.image)
        code = bytearray(self.image[64:64+header[4]])
        for pos in range(64+header[4], len(self.image), 4):
            off, = struct.unpack_from('<I', self.image, pos)
            v, = struct.unpack_from('<I', code, off)
            struct.pack_into('<I', code, off, v+BASE)
        self.uc.mem_write(BASE, bytes(code))
        self.uc.mem_write(0x10500000, b'\x70\x47' * 0x100000)   # every native entry: bx lr
        self.uc.hook_add(UC_HOOK_CODE, self.native, begin=0x10500000, end=0x106fffff)
        self.set_widget, self.slot_texts, self.find = [], [], {D13_CONTROL: D13_ROW}
        # Custom list: 40 rows, d13 at D13_ROW, and Nikon's stock table at the same index.
        for base in (ROWS, STOCK):
            for i in range(40):
                self.write(base + 28*i, 0x900+i, 0xffff, 0xffff, 1, 0x1801, 0xd7, 0x1d00+i)
            self.write(base + 28*D13_ROW, *STOCK_D13)
        self.write(HEADER, 0x1200, 0, 0, ROWS, 0, 0x80000 + 40)
        self.write(PAGE + 0x24, POOL, HEADER)
        self.write(SLOTS + 12*VALUE_SLOT + 4, SLOT_TEXT)     # slot allocated by Nikon's menu service

    def write(self, address, *words):
        self.uc.mem_write(address, struct.pack('<'+'I'*len(words), *words))

    def row(self, base=ROWS, index=D13_ROW):
        return struct.unpack('<7I', self.uc.mem_read(base + 28*index, 28))

    def native(self, uc, address, size, _):
        r = [uc.reg_read(x) for x in (UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3)]
        a = address | 1
        result = 0
        if a == FIND_ROW:
            self.assertEqual(r[0], PAGE)
            result = self.find.get(r[1], 0xffffffff)
        elif a == HAS_WIDGET:
            result = int(r[0] == POOL and r[1] == D13_ROW and r[2] == 0)
        elif a == WIDGET_AT:
            result = WIDGET if (r[0], r[1], r[2]) == (POOL, D13_ROW, 0) else 0
        elif a == SET_WIDGET:
            self.set_widget.append((r[0], r[1]))
        elif a == SET_TEXT:
            text = bytes(uc.mem_read(r[0], 16)).split(b'\0', 1)[0].decode()
            self.slot_texts.append((text, r[1], r[2]))
        uc.reg_write(UC_ARM_REG_R0, result)
        uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))

    def op(self, *args):
        for reg, value in zip([UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3], args):
            self.uc.reg_write(reg, value)
        self.uc.reg_write(UC_ARM_REG_SP, STACK+0xf000)
        self.uc.reg_write(UC_ARM_REG_LR, STOP | 1)
        self.uc.emu_start((BASE+self.report['symbols']['test_call']) | 1, STOP, count=2000000)
        return self.uc.reg_read(UC_ARM_REG_R0)

    def value_text(self):
        p = self.op(2)
        return None if not p else bytes(self.uc.mem_read(p, 16)).split(b'\0', 1)[0].decode()

    def open_list(self): self.op(5, ROWS, 40, STOCK)

    def test_guides_show_short_label_line_grids_keep_nikon_value(self):
        self.assertEqual(self.op(7), D13_CONTROL | VALUE_SLOT << 16)
        for style in (0, 1, 2, 3, 4, 6):
            self.assertEqual(self.op(0, style), 1)
            self.assertIsNone(self.value_text(), style)    # Nikon's value (OFF/ON)
        for style, name in GUIDES.items():
            self.assertEqual(self.op(0, style), 1)
            self.assertEqual(self.value_text(), name, style)
            self.assertTrue(len(name) <= 3 and name.isascii())   # Nikon's OFF width

    def test_opening_list_points_row_at_slot_and_back_to_stock(self):
        self.op(0, 12); self.open_list()
        self.assertEqual(self.row(), STOCK_D13[:4] + (0x1809, VALUE_SLOT, D13_CONTROL))
        self.assertEqual(self.slot_texts, [('Tr\\', VALUE_SLOT, 2)])
        self.assertEqual(self.row(index=D13_ROW+1)[4:6], (0x1801, 0xd7))   # other rows untouched
        self.op(0, 3); self.open_list()                     # 4x4 line grid: Nikon's row again
        self.assertEqual(self.row(), STOCK_D13)
        self.assertEqual(len(self.slot_texts), 1)

    def test_paint_puts_slot_back_after_nikon_only_for_slot_row(self):
        self.op(0, 2); self.open_list()                     # 3x3: Nikon's ON stays
        self.op(3, PAGE)
        self.assertEqual(self.set_widget, [])
        self.op(0, 14); self.open_list()
        self.op(3, PAGE)                                    # after Nikon set its OFF id
        self.assertEqual(self.set_widget, [(WIDGET, VALUE_SLOT)])

    def test_paint_skips_row_built_before_guide_was_chosen(self):
        self.open_list()                                    # widgets built for Nikon's text
        self.op(0, 8)
        self.op(3, PAGE)
        self.assertEqual(self.set_widget, [])

    def test_paint_skips_page_without_row_or_widgets(self):
        self.op(0, 8); self.open_list()
        self.find = {}                                      # d13 not on this page
        self.op(3, PAGE)
        self.write(PAGE + 0x24, 0); self.find = {D13_CONTROL: D13_ROW}
        self.op(3, PAGE)                                    # list widgets not built yet
        self.assertEqual(self.set_widget, [])

    def test_unallocated_slot_keeps_nikon_row(self):
        self.write(SLOTS + 12*VALUE_SLOT + 4, 0)
        self.op(0, 9); self.open_list()
        self.assertEqual(self.row(), STOCK_D13)
        self.assertEqual(self.slot_texts, [])

    def refreshed(self):
        return struct.unpack('<I', self.uc.mem_read(BASE+self.report['symbols']['refreshed'], 4))[0]

    def test_every_saved_change_refreshes_custom_rows(self):
        self.op(0, 8); self.op(0, 3)
        self.assertEqual(self.refreshed(), 2)
        self.write(BASE+self.report['symbols']['save_ok'], 0)
        self.op(0, 9)                                       # card write failed: value unchanged
        self.assertEqual(self.refreshed(), 2)
        self.write(BASE+self.report['symbols']['save_ok'], 1)
        self.op(0, 9); self.assertEqual(self.op(4), 0)      # pick, then Reset custom settings
        self.assertEqual(self.refreshed(), 4)

    def test_reset_custom_settings_returns_to_nikon_value(self):
        self.op(0, 9); self.open_list()
        self.assertEqual(self.value_text(), 'SLL')
        self.assertEqual(self.op(4), 0)                     # guide -> Off
        self.open_list()
        self.assertIsNone(self.value_text())
        self.assertEqual(self.row(), STOCK_D13)


if __name__ == '__main__':
    unittest.main()
