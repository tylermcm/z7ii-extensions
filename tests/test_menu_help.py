# SPDX-License-Identifier: MIT
"""Menu help (? key): the shared row/route helper and the help text tables.

z72_menu_help_bind() in extensions/sdk/menu/menu_help.h touches no camera
address; it is compiled for the host as a small shared library (clang on PATH, or Z72_ZIG
pointing at Zig). The help texts are read from the feature sources and checked
against Nikon's help page layout: explicit line breaks, line widths like the
stock C 1.70 help texts, all three menu languages.
"""
import ctypes
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unicodedata
import unittest

ROOT = Path(__file__).resolve().parents[1]

HARNESS = r'''
#include "menu_help.h"
#define EXPORT __attribute__((visibility("default")))
#ifdef _WIN32
#undef EXPORT
#define EXPORT __declspec(dllexport)
#endif
EXPORT z72_u32 t_bind(z72_u32 *row,z72_u32 *events,z72_u32 count,z72_u32 capacity,
                      z72_u32 body,z72_u32 title)
{
    return (z72_u32)z72_menu_help_bind(row,(z72_u32 (*)[4])events,count,capacity,body,title);
}
'''

LIST_ROUTE = (0x252, 0x1063af3b, 0x1063af95, 0x430)
PAGE_ROUTE = (0x27f, 0x1063af39, 0x1063afcb, 6)

# Nikon's C 1.70 help texts reach 45 Latin characters or 24 CJK characters per
# line; the widest Latin lines fill the page. Module texts stay inside that
# (wide glyphs count two units).
EN_MAX, CJK_MAX = 37, 32


def compiler():
    zig = os.environ.get('Z72_ZIG')
    if zig:
        return [zig, 'cc']
    clang = shutil.which('clang')
    return [clang] if clang else None


def units(text):
    return sum(2 if unicodedata.east_asian_width(c) in 'WFA' else 1 for c in text)


def c_literal(body):
    return re.sub(r'\\(.)', lambda m: {'n': '\n', '"': '"', '\\': '\\'}[m.group(1)], body)


def label_table(source, name='help_text'):
    """Entries of `name[][N]={...}`, one list per language."""
    start = source.index(name + '[][')
    depth, i, blocks, current = 0, source.index('{', start), [], None
    while True:
        c = source[i]
        if c == '"':
            j = i + 1
            while source[j] != '"':
                j += 2 if source[j] == '\\' else 1
            if current is not None:
                current.append(source[i:j + 1])
            i = j + 1
            continue
        if c == '{':
            depth += 1
            if depth == 2:
                current = []
        elif c == '}':
            if depth == 2:
                blocks.append(current)
                current = None
            depth -= 1
            if depth == 0:
                break
        elif c == ',' and depth == 2:
            current.append(',')
        i += 1
    tables = []
    for block in blocks:
        entries, text = [], ''
        for token in block:
            if token == ',':
                entries.append(text)
                text = ''
            else:
                text += c_literal(token[1:-1])
        if text:
            entries.append(text)
        tables.append(entries)
    return tables


def text_enum(source):
    body = source[source.index('enum {', source.index('typedef')):]
    body = body[:body.index('};')]
    body = re.sub(r'/\*.*?\*/', '', body, flags=re.S)
    names = [n.strip().split('=')[0].strip() for n in body[len('enum {'):].split(',') if n.strip()]
    return {name: i for i, name in enumerate(names)}


def help_sources():
    return sorted(p for p in (ROOT / 'extensions/plugins').glob('*/*.c')
                  if 'help_text[][' in p.read_text(encoding='utf-8'))


class MenuHelpRouteTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cc = compiler()
        if not cc:
            raise unittest.SkipTest('needs clang on PATH or Z72_ZIG')
        cls.temp = tempfile.TemporaryDirectory(prefix='z72-menu-help-')
        source = Path(cls.temp.name) / 'harness.c'
        source.write_text(HARNESS, encoding='ascii')
        library = Path(cls.temp.name) / ('harness.dll' if os.name == 'nt' else 'harness.so')
        subprocess.run([*cc, '-shared', '-fPIC', '-O2', '-std=c11', '-Wall', '-Werror',
                        '-Wno-int-to-pointer-cast',
                        '-I', str(ROOT / 'extensions/sdk/abi'), '-I', str(ROOT / 'extensions/sdk/menu'),
                        str(source), '-o', str(library)], check=True)
        cls.lib = ctypes.CDLL(str(library))
        cls.lib.t_bind.restype = ctypes.c_uint32

    @classmethod
    def tearDownClass(cls):
        handle = cls.lib._handle
        del cls.lib
        if os.name == 'nt':
            ctypes.windll.kernel32.FreeLibrary(ctypes.c_void_p(handle))
        cls.temp.cleanup()

    ROW = [0x1000, 0xffff, 0xffff, 0, 0x1001, 0xd7, 0x3780]

    def run_bind(self, events, body, title, room=0, count=None):
        """room: spare entries after the copied map, as host storage has."""
        row = (ctypes.c_uint32 * 7)(*self.ROW)
        events = list(events) + [(0xdead, 0xdead, 0xdead, 0xdead)] * room
        flat = [v for e in events for v in e]
        table = (ctypes.c_uint32 * len(flat))(*flat)
        count = len(events) - room if count is None else count
        bound = self.lib.t_bind(row, table, count, len(events), body, title)
        return bound, list(row), [tuple(table[i:i + 4]) for i in range(0, len(flat), 4)]

    def module_map(self):
        # A module child page with its help events retargeted to its own handlers.
        return [(0x24f, 0x1063aec5, 0, 1), (0x257, 0x2001, 0, 0x430), (0x256, 0x2002, 0, 0x430),
                (0x252, 0x2001, 0, 0x430), (0x2cf, 0x2002, 0, 0x430), (0x27f, 0, 0, 0x431),
                (0x31a, 0, 0, 0x430)]

    def list_map(self):
        # A top-level row copied from a stock row without help (Silent
        # photography, Firmware version): 0x252 with a cleared handler, no 0x27f.
        return [(0x257, 0x2001, 0, 0x430), (0x252, 0, 0, 0x430), (0x31a, 0, 0, 0x430)]

    def movie_map(self):
        # The Movie template already routes 0x27f directly and has no 0x252.
        return [(0x257, 0x2001, 0, 0x430), (0x27f, 0, 0, 0x431), (0x31a, 0, 0, 0x430)]

    def test_rows_without_help_keep_words_and_routes(self):
        events = self.list_map()
        for body, title in ((0, 0xa00), (0xffff, 0xa00), (0xa10, 0), (0xa10, 0xffff)):
            bound, row, after = self.run_bind(events, body, title, room=1)
            self.assertEqual(bound, 0)
            self.assertEqual(row, self.ROW)
            self.assertEqual(after[:3], events)

    def test_help_sets_words_and_restores_both_stock_routes(self):
        events = self.module_map()
        bound, row, after = self.run_bind(events, 0xa10, 0xa00)
        self.assertEqual(bound, 1)
        self.assertEqual(row, [0x1000, 0xa10, 0xa00, 0, 0x1001, 0xd7, 0x3780])
        self.assertEqual(after[3], LIST_ROUTE)
        self.assertEqual(after[5], PAGE_ROUTE)
        for i in (0, 1, 2, 4, 6):
            self.assertEqual(after[i], events[i])

    def test_list_map_gets_help_page_route_before_end(self):
        # Stock rows with help end with 0x27f -> page 6, then 0x31a.
        bound, _, after = self.run_bind(self.list_map(), 0xa10, 0xa00, room=1)
        self.assertEqual(bound, 1)
        self.assertEqual(after, [self.list_map()[0], LIST_ROUTE, PAGE_ROUTE, (0x31a, 0, 0, 0x430)])

    def test_movie_map_keeps_its_page_route(self):
        bound, row, after = self.run_bind(self.movie_map(), 0xa10, 0xa00)
        self.assertEqual(bound, 1)
        self.assertEqual(row[1:3], [0xa10, 0xa00])
        self.assertEqual(after, [self.movie_map()[0], PAGE_ROUTE, (0x31a, 0, 0, 0x430)])

    def test_no_room_binds_nothing(self):
        # Without space for the 0x27f entry the row would show ? but not open it.
        bound, row, after = self.run_bind(self.list_map(), 0xa10, 0xa00)
        self.assertEqual(bound, 0)
        self.assertEqual(row, self.ROW)
        self.assertEqual(after, self.list_map())

    def test_map_without_any_help_route_binds_nothing(self):
        events = [(0x257, 0x2001, 0, 0x430), (0x31a, 0, 0, 0x430)]
        bound, row, after = self.run_bind(events, 0xa10, 0xa00, room=1)
        self.assertEqual(bound, 0)
        self.assertEqual(row, self.ROW)
        self.assertEqual(after[:2], events)

    def test_existing_page_route_is_not_added_twice(self):
        events = self.module_map()
        bound, _, after = self.run_bind(events, 0xa10, 0xa00, room=1)
        self.assertEqual(bound, 1)
        self.assertEqual([e[0] for e in after].count(0x27f), 1)
        self.assertEqual(after[-1], (0xdead,) * 4)

    def test_stops_at_map_end(self):
        events = [(0x252, 0, 0, 0x430), (0x31a, 0, 0, 0x430), (0x27f, 0, 0, 0x431),
                  (0xdead, 0xdead, 0xdead, 0xdead)]
        bound, _, after = self.run_bind(events, 0xa10, 0xa00, count=2, room=0)
        self.assertEqual(bound, 1)
        self.assertEqual(after[:3], [LIST_ROUTE, PAGE_ROUTE, (0x31a, 0, 0, 0x430)])
        self.assertEqual(after[3], events[3])

    def test_count_limits_the_scan(self):
        # No end marker within count: the map is not trusted, nothing is added.
        events = [(0x257, 0x2001, 0, 0x430), (0x252, 0, 0, 0x430)]
        bound, row, after = self.run_bind(events, 0xa10, 0xa00, room=2, count=1)
        self.assertEqual(bound, 0)
        self.assertEqual(row, self.ROW)
        self.assertEqual(after[:2], events)

    def test_count_beyond_capacity_is_refused(self):
        bound, row, _ = self.run_bind(self.module_map(), 0xa10, 0xa00, count=8)
        self.assertEqual(bound, 0)
        self.assertEqual(row, self.ROW)


class MenuHelpTextTests(unittest.TestCase):
    def test_features_declare_help(self):
        names = [p.parent.name for p in help_sources()]
        for name in ('auto_capture', 'trap_focus', 'pre_capture', 'pixel_shift',
                     'composition_reference', 'starlight_view'):
            self.assertIn(name, names)
        for path in help_sources():
            self.assertRegex(path.read_text(encoding='utf-8'), r'\.help=\w+', path.parent.name)

    def test_help_texts_fit_nikon_help_page(self):
        for path in help_sources():
            tables = label_table(path.read_text(encoding='utf-8'))
            with self.subTest(feature=path.parent.name):
                self.assertEqual(len(tables), 3, 'English, Simplified and Traditional Chinese')
                self.assertEqual(len({len(t) for t in tables}), 1)
                for language, table in zip(('en', 'zh-cn', 'zh-tw'), tables):
                    for i, text in enumerate(table):
                        self.assertGreater(len(text), 20, (language, i))
                        limit = EN_MAX if language == 'en' else CJK_MAX
                        for line in text.split('\n'):
                            self.assertTrue(line and line == line.strip(), (language, i, line))
                            self.assertLessEqual(units(line), limit, (language, i, line))
                            if language != 'en':
                                self.assertNotIn(line[0], '，。、：；)」”', (language, i, line))
                                self.assertNotIn(line[-1], '(「“', (language, i, line))
                            else:
                                self.assertTrue(line.isascii(), line)
                        if language == 'en':
                            for british in ('colour', 'centre', 'analyse'):
                                self.assertNotIn(british, text)

    def test_auto_capture_rows_all_have_help(self):
        source = (ROOT / 'extensions/plugins/auto_capture/menu.c').read_text(encoding='utf-8')
        enum = text_enum(source)
        rows = ['TEXT_TITLE', 'TEXT_SUBJECT', 'TEXT_MOTION', 'TEXT_SPEED', 'TEXT_TARGET',
                'TEXT_SHOTS', 'TEXT_WAIT', 'TEXT_FOCUS']
        helps = ['TEXT_HELP_AUTO', 'TEXT_HELP_SUBJECT', 'TEXT_HELP_MOTION', 'TEXT_HELP_SPEED',
                 'TEXT_HELP_TARGET', 'TEXT_HELP_SHOTS', 'TEXT_HELP_WAIT', 'TEXT_HELP_FOCUS']
        # Row n's title and help are at the same distance from the first of each.
        self.assertEqual([enum[r] - enum['TEXT_TITLE'] for r in rows], list(range(8)))
        self.assertEqual([enum[h] - enum['TEXT_HELP_AUTO'] for h in helps], list(range(8)))
        self.assertEqual(enum['TEXT_END'], enum['TEXT_HELP_FOCUS'] + 1)
        self.assertRegex(source, r'TEXT_HELP_AUTO\s*\+\s*\w+\s*,\s*\w+\s*\+\s*TEXT_TITLE\s*\+')
        self.assertIn('.help=TEXT_HELP_AUTO', source)
        for name in helps[1:]:
            self.assertRegex(source, r'\[%s\]=Z72_LABEL_STYLE_HELP' % name)
        en = label_table(source)[0]
        self.assertEqual(len(en), 8)
        overview = en[0].replace('\n', ' ')
        for phrase in ('automatically', 'tripod', 'Auto-area AF', 'Wide-area AF', 'Enable', 'AF-C',
                       'MF', 'half-press', 'AF-ON', 'Disable', 'If not in focus'):
            self.assertIn(phrase, overview)
        self.assertIn('Skip the burst:', en[7])
        self.assertIn('Fire anyway:', en[7])


if __name__ == '__main__':
    unittest.main()
