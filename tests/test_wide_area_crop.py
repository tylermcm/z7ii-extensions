# SPDX-License-Identifier: MIT
"""Wide-area AF with a teleconverter crop: the real focus area and its box shrink together.

Runs the compiled area tables, presets, focus boxes and dynamic-area points on
ARM against synthetic tables at the documented C 1.70 addresses. No firmware bytes.
"""
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent / 'live_zoom'))
import arm_build  # noqa: E402
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE  # noqa: E402
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP, UC_CPU_ARM_CORTEX_A15  # noqa: E402

FRAME, SOURCES, SLOTS = 0x118da648, (0x118da694, 0x118db2ac), (0xb1866db0, 0xb1866db8)
LIVE, CACHE, PROFILE, MODE, LOCK = 0xb23cd674, 0xb23cce18, 0xb1866d57, 0xb1866d5d, 0xb1866d68
MOVIE, BOXES, REQUEST = 0xb25519b8, 0xb1fa3bc0, 0xb1fa3dc8
FOCUS_BANK, FOCUS_MODE = 0xb1866d4e, 0xb1866d52
MOVIE_PROPS = {0xc29: 1, 0xc2a: 4, 0xc3b: 1}  # Movie live view with people detection in the large area.
SELECTOR = 0x168c  # The property that must agree with the word at MOVIE.
AREA, WIDE_SUBJECT, FOCUS = 0x56c, 0x58a, 0x56b
WIDTH, HEIGHT, PROFILES, MODES = 8256, 5504, 9, 12
VIEWS = {1: (0, 0, 1024, 682), 4: (0, 43, 1024, 725)}  # rear screen, viewfinder
OFF, X14, X20 = 0, 1, 2
PART = {OFF: 1, X14: 5 / 7, X20: 1 / 2}
ZOOM = {OFF: 1, X14: 8256 / 5888, X20: 2}

UNITS = {
    'geometry': '''#include "../plugins/custom_wide_af/geometry.c"
void test_load_focus(const unsigned char *mode,struct wide_focus_record *records) { load_wide_focus(mode,records); }
''',
    'display': '''#include "../plugins/custom_wide_af/display.c"
u32 test_draw(u32 count,u32 display) { return wide_display_draw(WIDE_DISPLAY_RENDERER,(const struct z72_af_display_rect *)0xb1fa3bc0u,
    (unsigned char *)WIDE_DISPLAY_REQUEST,count,display); }
void test_large_bitmaps(void) { bitmap_hook=Z72_INLINE_READY; }
''',
    'presets': '''#include "../plugins/custom_wide_af/presets.c"
void test_update(void) { update(); }
int test_choose(u32 preset,u32 size) { if (preset<3) configuration[Z72_AF_PHOTO]=with_preset(Z72_AF_PHOTO,preset-1u,size,1);
    return preset<3 ? select_preset(Z72_AF_PHOTO,preset) : select_subject(Z72_AF_PHOTO,Z72_AF_WIDE_S,1); }
int test_choose_movie(u32 preset) { return preset<3 ? select_preset(Z72_AF_MOVIE,preset) : select_subject(Z72_AF_MOVIE,Z72_AF_WIDE_S,1); }
int test_cycle(u32 preset,u32 subject) { return switch_subject(preset<3 ? Z72_AF_C1-1u+preset : Z72_AF_WIDE_S,subject); }
int test_leave(void) { return leave(z72_af_selector()); }
u32 test_pending(void) { return (u32)(geometry_pending|(applied_crop!=crop_for_bank(z72_af_bank()))); }
u32 test_active(void) { return active | active_bank<<8; }
''',
    'dynamic': '''#include "../plugins/dynamic_area_af/dynamic_area.c"
void test_dynamic(u32 radius) { active_radius=radius; }
const struct z72_photo_af_area *test_dynamic_area(void) { return active_radius ? &areas[active_radius-MEDIUM_RADIUS] : 0; }
''',
    'stubs': '''#include "../plugins/custom_wide_af/wide.h"
#include "../plugins/digital_teleconverter/live_zoom.h"
#include "photo_af.h"
#include "subject_af.h"
#include "services.h"
#include "wide_subject.h"
#include "extension_settings.h"
#include "diagnostics.h"
#include "inline_call.h"
u32 factor,zoomed;
struct zoom_plan plan;
static u32 zoom_crop(void) { return WORD(0xb25519b8u) ? ZOOM_OFF : factor; }
static const struct zoom_plan *zoom_boxes(u32 output) { (void)output; return zoomed ? &plan : 0; }
static const struct z72_services services={.zoom_crop=zoom_crop,.zoom_boxes=zoom_boxes};
const struct z72_services *const z72_services=&services;
/* Birds, aircraft, vehicles and the external detector are modules of their own, off here. */
int wide_subject_available(unsigned id,u32 bank) { (void)bank; return id<WIDE_SUBJECT_BIRDS; }
const struct wide_subject_provider *wide_subject_provider(unsigned id) { (void)id; return 0; }
int z72_c_photo_settings(void) { return 0; }
const struct z72_photo_af_area *test_dynamic_area(void);
const struct z72_photo_af_area *z72_photo_af_extension(u32 id) { return id ? test_dynamic_area() : 0; }
u32 z72_photo_af_selected_target(void) { return test_dynamic_area() ? test_dynamic_area()->target : 0; }
int z72_photo_af_live_ready(void) { return 1; }
/* No button is held for another area. */
int z72_photo_af_temporary(void) { return 0; }
u32 z72_photo_af_owner_bank(void) { return z72_af_bank(); }
void z72_subject_af_set(const struct z72_subject_af_detector *d,z72_u32 a,z72_u32 b) { (void)d; (void)a; (void)b; }
int extension_settings_save(const struct extension_settings_file *f,u32 v) { (void)f; (void)v; return 1; }
u32 extension_settings_load_record(struct extension_settings_file *f,u32 *w,u32 n,extension_record_valid m) { (void)f; (void)w; (void)n; (void)m; return 0; }
void z72_diagnostics_u32(struct z72_diagnostic_log *l,const char *k,u32 v) { (void)l; (void)k; (void)v; }
enum z72_inline_result z72_inline_call_install(const struct z72_inline_site *s,u32 c) { (void)s; (void)c; return Z72_INLINE_READY; }
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup wide_menu;
extern __attribute__((visibility("hidden"))) const struct z72_feature_setup wide_movie_menu;
const struct z72_feature_setup wide_menu={0},wide_movie_menu={0};
''',
}
EXPORTS = ('test_draw', 'test_large_bitmaps', 'test_update', 'test_choose', 'test_leave', 'test_pending', 'factor', 'zoomed', 'plan',
           'wide_geometry_set', 'wide_geometry_clear', 'wide_geometry_ready', 'wide_af_live_scale', 'wide_geometry_small_cropped',
           'wide_movie_save', 'wide_movie_active', 'test_choose_movie', 'test_cycle', 'test_active', 'test_dynamic', 'test_load_focus')


def row(width, height, columns, rows, pitch_x, pitch_y):
    left, top = (WIDTH - width - (columns - 1) * pitch_x) // 2, (HEIGHT - height - (rows - 1) * pitch_y) // 2
    return (left, top, WIDTH - left, HEIGHT - top, width, height, 8, 8, pitch_x, pitch_y, columns, rows)


def stock_table(bank):
    """Every mode and profile has its own numbers. Large and small area as the module expects them."""
    table = []
    for mode in range(MODES):
        for p in range(PROFILES):
            large = (2486, 1681) if (bank, p) == (1, 4) else (2244 + 14 * p * (bank + 1), 1503 + 10 * p * (bank + 1))
            if mode == 4:
                table.append(row(*large, 9, 7, 640, 560))
            elif mode == 3:
                table.append(row(large[0] * 53 // 100, large[1] * 53 // 100, 11, 9, 620, 520))
            elif mode == 11:
                table.append((0,) * 12)  # a mode without this profile
            else:
                table.append(row(300 + 40 * mode, 200 + 30 * mode, 15, 11, 420 + p, 380 + bank))
    return table


class Camera(arm_build.Program):
    def __init__(self, profile=0, bank=0):
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        self.uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        for start, size in ((arm_build.BASE, 0x100000), (arm_build.STACK - 0x10000, 0x20000), (arm_build.STOP, 0x1000),
                            (0x10000000, 0x2000000), (0xb1800000, 0x1000000)):
            self.uc.mem_map(start, size)
        for address, data in self.image:
            self.uc.mem_write(address, data)
        self.props, self.free, self.drawn = {AREA: 4, WIDE_SUBJECT: 1, FOCUS: 2}, True, None
        self.native = {0x10360f2e: lambda r: int(self.free), 0x10360f12: lambda r: 0, 0x10360fac: self.copy,
                       0x1063c7d4: lambda r: self.peek(MOVIE) if r[0] == SELECTOR else self.props.get(r[0], 0),
                       0x1063c7e0: self.set_property, 0x10767d10: self.draw, 0x103536ba: lambda r: 0}
        self.uc.hook_add(UC_HOOK_CODE, lambda uc, a, n, u: self._native(uc, a, n, u) if a in self.native else None,
                         begin=0x10000000, end=0x11000000)
        self.stock = [stock_table(b) for b in (0, 1)]
        for b in (0, 1):
            self.uc.mem_write(SOURCES[b], b''.join(struct.pack('<10H2I', *r) for r in self.stock[b]))
            self.poke(SLOTS[b], SOURCES[b])
        self.uc.mem_write(FRAME, struct.pack('<2H', WIDTH, HEIGHT))
        for address, value in ((0x103a573c, FRAME), (0x10354834, LIVE), (0x10353eec, CACHE), (LOCK, 1)):
            self.poke(address, value)
        self.bank, self.profile, self.display = bank, profile, 1
        self.uc.mem_write(PROFILE, bytes([profile]))
        self.load()

    def load(self):
        """The native copier: the tables in use become the live ones."""
        self.uc.mem_write(LIVE, bytes(self.uc.mem_read(self.peek(SLOTS[self.bank]), 28 * PROFILES * MODES)))

    def poke(self, address, value): self.uc.mem_write(address, struct.pack('<I', value & 0xffffffff))
    def peek(self, address): return struct.unpack('<I', self.uc.mem_read(address, 4))[0]
    def rows(self, address): return [struct.unpack('<10H2I', self.uc.mem_read(address + 28 * i, 28)) for i in range(PROFILES * MODES)]
    def live(self): return self.rows(LIVE)
    def area(self): return self.live()[self.props[AREA] * PROFILES + self.profile]

    def copy(self, r):
        self.uc.mem_write(r[0], bytes(self.uc.mem_read(r[1], r[2])))
        return 0

    def set_property(self, r):
        self.props[r[0]] = r[1]
        return 0

    def draw(self, r):
        count = struct.unpack('<I', self.uc.mem_read(self.uc.reg_read(UC_ARM_REG_SP) - 0, 4))[0]
        self.drawn = [struct.unpack('<4h', self.uc.mem_read(r[1] + 12 * i, 8)) for i in range(r[3])]
        return count and 1

    @property
    def view(self): return VIEWS[self.display]

    def in_use(self):
        """The area that AF uses: manual focus works with the single point, whatever is stored."""
        return self.props[AREA] if self.props[FOCUS] in (1, 2) else 1

    def tele(self, factor, zoomed=True):
        self.set('factor', factor)
        self.set('zoomed', int(zoomed and factor != OFF))
        scale, start = round(4096 * ZOOM[factor]), round(-4096 * (ZOOM[factor] - 1) / 2)
        self.uc.mem_write(self.symbols['plan'] + 36, struct.pack('<Iii', scale, start, start))
        self.call('test_update')

    def place(self, column, line, mode=None):
        """The native rectangle at a position of the area: sensor pixels, from the live table."""
        r = self.live()[(self.in_use() if mode is None else mode) * PROFILES + self.profile]
        x, y = r[0] + min(column, r[10] - 1) * r[8], r[1] + min(line, r[11] - 1) * r[9]
        return x, y, x + r[4], y + r[5]

    def box(self, column, line, kind=1, subject=None):
        """What the camera hands to the box renderer: the stock size, around the same center."""
        x0, y0, x1, y1 = self.place(column, line)
        stock = self.stock[self.bank][self.in_use() * PROFILES + self.profile]
        view, k = self.view, self.view[2] / WIDTH
        w, h = round(stock[4] * k), round(stock[5] * k)
        rects = [(round((x0 + x1) * k / 2 - w / 2), round((y0 + y1) * k / 2 - h / 2) + view[1], w, h)] + ([subject] if subject else [])
        self.uc.mem_write(BOXES, b''.join(struct.pack('<4hI', *r, 7) for r in rects))
        self.uc.mem_write(REQUEST, bytes([kind, 0]) + struct.pack('<8h', *view, *view))
        self.uc.mem_write(MODE, bytes([self.in_use()]))
        self.call('test_draw', len(rects), self.display)
        return self.drawn

    def seen(self, rect, factor):
        """A sensor rectangle on the enlarged screen, cut at its edges."""
        left, top, right, bottom = self.view
        k, r, high = right / WIDTH, ZOOM[factor], bottom - top
        x = [min(max((v * k - right / 2) * r + right / 2, left), right) for v in rect[::2]]
        y = [min(max((v * k - high / 2) * r + high / 2, 0), high) + top for v in rect[1::2]]
        return x[0], y[0], x[1] - x[0], y[1] - y[0]


Camera.build(UNITS, EXPORTS, 1)


class WideAreaCrop(unittest.TestCase):
    def centers(self, r):
        return [(2 * r[0] + r[4] + 2 * i * r[8]) for i in range(r[10])], [(2 * r[1] + r[5] + 2 * i * r[9]) for i in range(r[11])]

    def assertSeen(self, cam, factor, drawn, rect, slack=6):
        want = cam.seen(rect, factor)
        if min(want[2:]) < 24:  # almost outside: a thin mark at the edge
            return 0
        x, y, w, h = drawn
        # The camera pads the bitmap of a frame to 16 pixels. At the right edge the frame moves in by that much.
        side = 20 if want[0] + want[2] > cam.view[2] - 18 else slack
        for got, expected, allowed in ((x, want[0], side), (y, want[1], slack), (x + w, want[0] + want[2], side),
                                       (y + h, want[1] + want[3], slack)):
            self.assertLessEqual(abs(got - expected), allowed, (factor, drawn, want))
        return 1

    def test_large_and_small_area_shrink_around_every_position(self):
        for bank in (0, 1):
            for profile in range(PROFILES):
                cam = Camera(profile, bank)
                self.assertEqual(cam.call('wide_geometry_ready'), 1)
                before = cam.live()
                for factor in (X14, X20, X14, OFF, X20):
                    cam.tele(factor)
                    now = cam.live()
                    for i, (old, new) in enumerate(zip(before, now)):
                        if i // PROFILES not in (3, 4):
                            self.assertEqual(old, new)
                            continue
                        self.assertEqual(new[6:], old[6:])
                        self.assertEqual(new[4:6], tuple(int(v * PART[factor] + 1e-6) for v in old[4:6]))
                        for a, b in zip(self.centers(old), self.centers(new)):
                            self.assertTrue(all(abs(p - q) <= 1 for p, q in zip(a, b)))
                        self.assertEqual((new[2] - new[0], new[3] - new[1]), (new[4] + new[8] * (new[10] - 1) + old[2] - old[0] - old[4] - old[8] * (old[10] - 1),
                                                                             new[5] + new[9] * (new[11] - 1) + old[3] - old[1] - old[5] - old[9] * (old[11] - 1)))
                    # the camera reloads the live table from the same place
                    cam.load()
                    self.assertEqual(cam.live(), now)
                cam.tele(OFF)
                self.assertEqual(cam.live(), before)
                self.assertEqual([cam.peek(s) for s in SLOTS], list(SOURCES))

    def test_the_box_marks_the_real_focus_area(self):
        checked = 0
        for kind, area, display in ((1, 4, 1), (1, 4, 4), (1, 3, 1), (3, 3, 4)):
            for factor in (OFF, X14, X20):
                cam = Camera()
                cam.display = display
                cam.props[AREA] = area
                cam.call('test_large_bitmaps')
                cam.tele(factor)
                r = cam.area()
                for column in range(r[10]):
                    for line in range(r[11]):
                        checked += self.assertSeen(cam, factor, cam.box(column, line, kind)[0], cam.place(column, line))
        self.assertGreater(checked, 500)

    def test_same_size_on_the_screen_with_every_factor(self):
        for area in (3, 4):
            sizes = []
            for factor in (OFF, X14, X20):
                cam = Camera()
                cam.props[AREA] = area
                cam.call('test_large_bitmaps')
                cam.tele(factor)
                r = cam.area()
                sizes.append(cam.box(r[10] // 2, r[11] // 2)[0][2:])
            for size in sizes[1:]:
                self.assertTrue(all(abs(a - b) <= 4 for a, b in zip(size, sizes[0])), sizes)

    def test_custom_sizes(self):
        checked = 0
        steps = (5, 8, 14, 20, 25, 26, 33, 40)
        for preset in (1, 2):
            for w in steps:
                for h in (steps if preset == 1 else (5, 20, 40)):
                    cam = Camera()
                    cam.call('test_large_bitmaps')
                    self.assertEqual(cam.call('test_choose', preset, w | h << 8), 1)
                    plain = cam.area()
                    for factor in (X14, X20):
                        cam.tele(factor)
                        r = cam.area()
                        stock = cam.stock[0][4 * PROFILES]
                        for i in (0, 1):
                            least = min(stock[4 + i] * 5 // 20, plain[4 + i])
                            self.assertEqual(r[4 + i], max(int(plain[4 + i] * PART[factor] + 1e-6), least))
                        self.assertEqual(r[8:], plain[8:])
                        for column in (0, r[10] // 2, r[10] - 1):
                            for line in (0, r[11] // 2, r[11] - 1):
                                checked += self.assertSeen(cam, factor, cam.box(column, line)[0], cam.place(column, line), 10)
                        cam.set('zoomed', 0)  # not enlarged yet
                        x, y, w_now, h_now = cam.box(r[10] // 2, r[11] // 2)[0]
                        self.assertSeen(cam, OFF, (x, y, w_now, h_now), cam.place(r[10] // 2, r[11] // 2), 10)
                        if w > 20 or h > 20:
                            self.assertTrue(x >= 2 and y >= 2 and x + (w_now + 15 & ~15) <= 1022 and x % 2 == w_now % 2 == h_now % 2 == 0)
                    cam.tele(OFF)
                    self.assertEqual(cam.area(), plain)
                    self.assertEqual(cam.call('test_leave'), 1)
                    self.assertEqual(cam.live(), cam.stock[0])
        self.assertGreater(checked, 500)

    def test_small_area_with_a_subject(self):
        cam = Camera()
        cam.call('test_large_bitmaps')
        for factor in (OFF, X14, X20):
            cam.tele(factor)
            self.assertEqual(cam.call('test_choose', 3, 0), 1)
            large, small = cam.area(), cam.live()[3 * PROFILES]
            self.assertEqual(large[4:6], small[4:6])
            subject = (480, 320, 40, 40)
            drawn = cam.box(4, 3, 7, subject)
            self.assertEqual(self.assertSeen(cam, factor, drawn[0], cam.place(4, 3)), 1)
            self.assertAlmostEqual(drawn[1][2], 40 * ZOOM[factor], delta=2)
            self.assertEqual(cam.call('test_leave'), 1)

    def test_an_area_chosen_while_cropped(self):
        cam = Camera()
        cam.tele(X20)
        half = cam.area()
        self.assertEqual(cam.call('test_choose', 1, 10 | 10 << 8), 1)
        self.assertEqual(cam.area()[4:6], (2244 // 4, 1503 // 4))
        self.assertEqual(cam.call('test_leave'), 1)
        self.assertEqual(cam.area(), half)
        # another area picked on the camera ends the preset; the crop stays
        self.assertEqual(cam.call('test_choose', 1, 10 | 10 << 8), 1)
        cam.props[AREA] = 1
        cam.call('test_update')
        self.assertEqual(cam.live()[4 * PROFILES], half)

    def test_the_focus_rectangle_in_use_keeps_its_center(self):
        for area in (3, 4):
            cam = Camera()
            cam.props[AREA] = area
            cam.uc.mem_write(MODE, bytes([area]))
            start = cam.place(2, 5)
            cam.uc.mem_write(CACHE, struct.pack('<4H', *start))
            for factor in (X14, X20, OFF, X20, OFF):
                cam.tele(factor)
                now = struct.unpack('<4H', cam.uc.mem_read(CACHE, 8))
                self.assertEqual((now[2] - now[0], now[3] - now[1]), cam.area()[4:6])
                self.assertTrue(all(abs(a - b) <= 6 for a, b in zip((now[0] + now[2], now[1] + now[3]),
                                                                    (start[0] + start[2], start[1] + start[3]))))
            other = (100, 100, 400, 300)  # not this area: left alone
            cam.uc.mem_write(CACHE, struct.pack('<4H', *other))
            cam.tele(X20)
            self.assertEqual(struct.unpack('<4H', cam.uc.mem_read(CACHE, 8)), other)

    def test_movie_mode_uses_the_native_area(self):
        cam = Camera()
        cam.tele(X20)
        self.assertNotEqual(cam.live(), cam.stock[0])
        cam.poke(MOVIE, 1)
        self.assertEqual(cam.call('wide_af_live_scale'), 0)
        cam.call('test_update')
        self.assertEqual(cam.live(), cam.stock[0])
        cam.poke(MOVIE, 0)
        cam.call('test_update')
        self.assertEqual(cam.area()[4], 2244 // 2)

    def test_movie_presets_never_get_the_crop_of_a_photo(self):
        """Also when the preset is chosen before the first pass in movie mode, and while AF is busy."""
        for passes in (0, 1):
            for busy in (False, True):
                cam = Camera()
                cam.props.update(MOVIE_PROPS)
                self.assertEqual(cam.call('wide_movie_save', 0, 10 | 10 << 8, 1), 1)
                cam.tele(X20)
                cam.poke(MOVIE, 1)
                for _ in range(passes):
                    cam.call('test_update')
                if busy:
                    cam.free = False
                    self.assertEqual(cam.call('test_choose_movie', 1), 0)
                    cam.free = True
                self.assertEqual((cam.call('test_choose_movie', 1), cam.call('wide_movie_active')), (1, 1))
                self.assertEqual((cam.area()[4:6], cam.live()[3 * PROFILES]), ((2244 // 2, 1503 // 2), cam.stock[0][3 * PROFILES]))
                self.assertEqual(cam.call('wide_af_live_scale'), 10 | 10 << 8)
                cam.call('test_update')
                self.assertEqual(cam.area()[4], 2244 // 2)
                cam.poke(MOVIE, 0)
                self.assertEqual(cam.call('wide_af_live_scale'), 0)  # Not for a photo.
                cam.call('test_update')
                self.assertEqual((cam.call('wide_movie_active'), cam.area()[4], cam.call('test_pending')), (0, 2244 // 2, 0))
                self.assertEqual(cam.live()[3 * PROFILES][4], cam.stock[0][3 * PROFILES][4] // 2)
                # The last preset was one for movies. The boxes of a photo still follow the crop.
                self.assertEqual(cam.call('test_active'), 1 << 8)
                self.assertEqual(cam.call('wide_af_live_scale') >> 16 & 3, X20)
                cam.call('test_large_bitmaps')
                self.assertSeen(cam, X20, cam.box(4, 3)[0], cam.place(4, 3))
                cam.tele(OFF)
                self.assertEqual(cam.live(), cam.stock[0])

    def test_movie_boxes_do_not_change_with_the_factor(self):
        """The movie picture is not enlarged, whatever the factor for photos."""
        for preset in (0, 1, 2, 3):
            drawn = []
            for factor in (OFF, X14, X20):
                cam = Camera()
                cam.props.update(MOVIE_PROPS)
                cam.call('test_large_bitmaps')
                self.assertEqual(cam.call('wide_movie_save', 0, 10 | 12 << 8, 1), 1)
                self.assertEqual(cam.call('wide_movie_save', 1, 33 | 26 << 8, 2), 1)
                cam.tele(factor)
                cam.poke(MOVIE, 1)
                cam.set('zoomed', 0)  # as tele_zoom_boxes() in movie mode
                if preset:
                    self.assertEqual(cam.call('test_choose_movie', preset), 1)
                cam.call('test_update')
                drawn.append((cam.box(4, 3), cam.live(), cam.call('wide_af_live_scale') & 0xffffff))
            self.assertEqual(drawn[1:], drawn[:1] * 2)
            self.assertEqual(drawn[0][2] >> 16, 0)

    def test_cycling_subjects_from_the_small_area(self):
        """The new subject starts in the area of the camera's own small area, with and without a crop."""
        for factor in (OFF, X14, X20):
            cam = Camera()
            cam.call('test_large_bitmaps')
            cam.props[AREA] = 3
            cam.uc.mem_write(MODE, b'\x03')
            cam.tele(factor)
            small, before = cam.area(), cam.live()
            self.assertEqual(small[4], int(cam.stock[0][3 * PROFILES][4] * PART[factor] + 1e-6))
            focus = cam.place(6, 4)
            cam.uc.mem_write(CACHE - 4, struct.pack('<I4H', WIDTH | HEIGHT << 16, *focus))
            cam.uc.mem_write(FOCUS_BANK, bytes([2]))
            # Refused while the camera uses another area, and nothing changes.
            cam.uc.mem_write(FOCUS_MODE, bytes([1]))
            self.assertEqual((cam.call('test_cycle', 3, 2), cam.props[AREA], cam.live(), cam.call('test_pending')), (0, 3, before, 0))
            cam.uc.mem_write(FOCUS_MODE, bytes([3]))
            self.assertEqual((cam.call('test_cycle', 3, 2), cam.props[AREA], cam.props[WIDE_SUBJECT], cam.call('test_active')), (1, 4, 2, 3))
            large = cam.area()
            self.assertEqual(large[4:6], small[4:6])
            self.assertEqual(cam.live()[3 * PROFILES], small)
            # The focus point is a position of the new area, and the camera loads it.
            self.assertTrue((focus[0] - large[0]) % large[8] == 0 == (focus[1] - large[1]) % large[9])
            mode, records = 0xb1f00000, 0xb1f00100
            cam.uc.mem_write(mode, b'\0\4')
            cam.call('test_load_focus', mode, records)
            self.assertEqual(struct.unpack('<I4H', cam.uc.mem_read(records + 2 * 12, 12)), (WIDTH | HEIGHT << 16, *focus))
            # The box is the area, and the crop is still known.
            self.assertEqual(cam.call('wide_af_live_scale'), 1 | (factor << 16 | 1 << 18 if factor else 0))
            column, line = (focus[0] - large[0]) // large[8], (focus[1] - large[1]) // large[9]
            self.assertEqual(self.assertSeen(cam, factor, cam.box(column, line, 7, (480, 320, 40, 40))[0], focus, 10), 1)
            # Another subject, then another factor and back to the camera's own area.
            self.assertEqual((cam.call('test_cycle', 3, 1), cam.area(), cam.props[WIDE_SUBJECT]), (1, large, 1))
            cam.tele(X20 if factor != X20 else X14)
            self.assertEqual((cam.area()[4:6], cam.call('test_pending')), (cam.live()[3 * PROFILES][4:6], 0))
            self.assertEqual(cam.call('test_leave'), 1)
            cam.tele(OFF)
            self.assertEqual(cam.live(), cam.stock[0])

    def test_a_focus_point_that_waits_ends_with_a_new_factor(self):
        cam = Camera()
        cam.props[AREA] = 3
        cam.uc.mem_write(CACHE - 4, struct.pack('<I4H', WIDTH | HEIGHT << 16, *cam.place(6, 4)))
        cam.uc.mem_write(FOCUS_MODE, bytes([3]))
        self.assertEqual(cam.call('test_cycle', 3, 2), 1)
        cam.tele(X20)
        mode, records = 0xb1f00000, 0xb1f00100
        cam.uc.mem_write(mode, b'\0\4')
        cam.call('test_load_focus', mode, records)
        self.assertEqual(bytes(cam.uc.mem_read(records, 60)), bytes(60))

    def test_cycling_subjects_of_a_preset_keeps_the_crop(self):
        for factor in (OFF, X14, X20):
            cam = Camera()
            cam.tele(factor)
            self.assertEqual(cam.call('test_choose', 1, 10 | 14 << 8), 1)
            before = cam.live(), cam.call('wide_af_live_scale')
            self.assertEqual((cam.call('test_cycle', 1, 2), cam.props[WIDE_SUBJECT]), (1, 2))
            cam.call('test_update')
            self.assertEqual((cam.live(), cam.call('wide_af_live_scale')), before)

    def test_dynamic_area_points_move_with_the_picture(self):
        """Dynamic-area AF S, M and L: the points of each size, enlarged around the center of the picture."""
        middle, dot, radii = (500, 310, 24, 24), 8, {0: 2, 3: 3, 4: 4}
        center = middle[0] + 12, middle[1] + 12
        around = [(dx, dy) for dy in (-1, 0, 1) for dx in (-1, 0, 1) if dx or dy]
        for display, (left, top, right, bottom) in VIEWS.items():
            for radius, reach in radii.items():
                for factor in (OFF, X14, X20):
                    cam = Camera()
                    cam.display = display
                    cam.props[AREA] = 2
                    cam.tele(factor)
                    cam.call('test_dynamic', radius)
                    step = 24
                    rects = [middle] + [(center[0] + 2 * step * dx - dot // 2, center[1] + 2 * step * dy - dot // 2, dot, dot) for dx, dy in around]
                    cam.uc.mem_write(BOXES, b''.join(struct.pack('<4hI', *r, 7) for r in rects))
                    cam.uc.mem_write(REQUEST, bytes([6, 0]) + struct.pack('<8h', *cam.view, *cam.view))
                    cam.uc.mem_write(MODE, b'\2')
                    cam.call('test_draw', 9, display)
                    self.assertEqual(len(cam.drawn), 9)
                    r, mx, my = ZOOM[factor], right / 2, (top + bottom) / 2
                    want = [(center, 24)] + [((center[0] + reach * step * dx, center[1] + reach * step * dy), dot) for dx, dy in around]
                    for (x, y, w, h), ((cx, cy), side) in zip(cam.drawn, want):
                        for got, expected in ((x + w / 2, mx + (cx - mx) * r), (y + h / 2, my + (cy - my) * r), (w, side * r), (h, side * r)):
                            self.assertLessEqual(abs(got - expected), 2, (display, radius, factor))

    def test_dynamic_area_points_outside_the_picture_are_left_out(self):
        """The focus point stays as a mark at the edge. Its assist points do not."""
        for radius in (0, 3, 4):
            cam = Camera()
            cam.props[AREA] = 2
            cam.tele(X20)
            cam.call('test_dynamic', radius)
            rects = [(60, 310, 24, 24)] + [(60 + 8 + 48 * dx, 310 + 8 + 48 * dy, 8, 8) for dx, dy in ((-1, 0), (1, 0), (1, 1))]
            cam.uc.mem_write(BOXES, b''.join(struct.pack('<4hI', *r, 7) for r in rects))
            cam.uc.mem_write(REQUEST, bytes([6, 0]) + struct.pack('<8h', *cam.view, *cam.view))
            cam.uc.mem_write(MODE, b'\2')
            cam.call('test_draw', 4, 1)
            self.assertEqual([r[0] for r in cam.drawn], [0])

    def test_busy_autofocus_is_tried_again_and_the_box_waits_for_it(self):
        cam = Camera()
        cam.call('test_large_bitmaps')
        cam.free = False
        cam.tele(X20)
        self.assertEqual((cam.live(), cam.call('test_pending')), (cam.stock[0], 1))
        self.assertSeen(cam, X20, cam.box(4, 3)[0], cam.place(4, 3))
        cam.free = True
        cam.call('test_update')
        self.assertEqual((cam.area()[4], cam.call('test_pending')), (2244 // 2, 0))
        self.assertSeen(cam, X20, cam.box(4, 3)[0], cam.place(4, 3))

    def test_a_waiting_crop_does_not_block_another_area(self):
        cam = Camera()
        cam.free = False
        cam.tele(X20)
        self.assertEqual((cam.call('test_pending'), cam.call('test_leave')), (1, 1))
        cam.free = True
        cam.call('test_update')
        self.assertEqual((cam.area()[4], cam.call('test_pending')), (2244 // 2, 0))
        # the size of a preset must be gone first, as before
        self.assertEqual(cam.call('test_choose', 1, 10 | 10 << 8), 1)
        cam.free = False
        self.assertEqual(cam.call('test_leave'), 0)
        cam.free = True
        self.assertEqual((cam.call('test_leave'), cam.area()[4]), (1, 2244 // 2))
        # a preset that ended while AF was busy keeps waiting, with and without a new factor
        for factor in (X20, X14):
            self.assertEqual(cam.call('test_choose', 1, 10 | 10 << 8), 1)
            cam.props[AREA], cam.free = 1, False
            cam.tele(factor)
            self.assertEqual((cam.call('test_pending'), cam.call('test_leave')), (1, 0))
            cam.free = True
            cam.call('test_update')
            cam.props[AREA] = 4
            self.assertEqual((cam.area()[4], cam.call('test_pending')), (int(2244 * PART[factor] + 1e-6), 0))

    def test_an_unknown_small_table_keeps_its_size(self):
        cam = Camera()
        cam.call('test_large_bitmaps')
        cam.uc.mem_write(LIVE + 28 * (3 * PROFILES + 2), struct.pack('<H', 5))
        odd = cam.live()[3 * PROFILES:4 * PROFILES]
        cam.tele(X20)
        self.assertEqual(cam.live()[3 * PROFILES:4 * PROFILES], odd)
        self.assertEqual((cam.area()[4], cam.call('wide_geometry_small_cropped')), (2244 // 2, 0))
        cam.props[AREA] = 3
        self.assertEqual(self.assertSeen(cam, X20, cam.box(5, 4)[0], cam.place(5, 4)), 1)
        # another large table is not touched at all
        cam = Camera()
        cam.uc.mem_write(LIVE + 28 * (4 * PROFILES + 2), struct.pack('<H', 5))
        odd = cam.live()
        cam.tele(X20)
        self.assertEqual((cam.live(), cam.call('test_pending')), (odd, 1))
        self.assertEqual(cam.call('wide_af_live_scale') >> 16, 0)

    def test_without_the_enlarged_picture_the_box_still_fits_the_area(self):
        for area in (3, 4):
            cam = Camera()
            cam.props[AREA] = area
            cam.tele(X20, zoomed=False)
            self.assertEqual(self.assertSeen(cam, OFF, cam.box(4, 3)[0], cam.place(4, 3)), 1)

    def test_boxes_of_other_areas_only_move_with_the_picture(self):
        for area in (0, 1, 2, 6):
            cam = Camera()
            cam.call('test_large_bitmaps')
            cam.tele(X20)
            cam.props[AREA] = area
            for kind in (1, 3):
                x, y, w, h = cam.box(6, 5, kind)[0]
                stock = cam.stock[0][area * PROFILES]
                self.assertAlmostEqual(w, stock[4] * 1024 / WIDTH * 2, delta=4)
                self.assertAlmostEqual(h, stock[5] * 1024 / WIDTH * 2, delta=4)

    def test_manual_focus_keeps_the_box_of_the_single_point(self):
        for stored in (3, 4):
            for display in (1, 4):
                cam = Camera()
                cam.display = display
                cam.call('test_large_bitmaps')
                cam.tele(X20)
                cam.props.update({AREA: stored, FOCUS: 0})
                point = cam.place(7, 5)
                self.assertEqual(point[2] - point[0], cam.stock[0][PROFILES][4])
                self.assertEqual(self.assertSeen(cam, X20, cam.box(7, 5)[0], point), 1)


if __name__ == '__main__':
    unittest.main()
