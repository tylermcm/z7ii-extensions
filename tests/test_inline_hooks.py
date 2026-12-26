# SPDX-License-Identifier: MIT
"""The build check for hooks: which ones may share a branch island. Needs clang on PATH."""
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'extensions'))
from tools import inline_hooks

COMPILER = ['clang', '--target=arm-none-eabi', '-mcpu=cortex-a9', '-mthumb', '-Os', '-ffreestanding',
            f"-I{ROOT}/extensions/sdk/abi", f'-I{ROOT / "extensions/sdk/core"}']
SITE = '{{.site={:#x}u,.original=1,.continuation=2,.island={:#x}u}}'
USE = 'z72_u32 {0}(z72_u32 i) {{ return z72_inline_call_install({1},i); }}\n'


def array(name, *sites):
    return (f'static const struct z72_inline_site {name}[]={{{",".join(SITE.format(*s) for s in sites)}}};\n'
            + USE.format('use_' + name, f'&{name}[i]'))


def single(name, site, island):
    return f'static const struct z72_inline_site {name}={SITE.format(site, island)};\n' + USE.format('use_' + name, '&' + name)


class InlineHookTests(unittest.TestCase):
    def check(self, *units):
        with tempfile.TemporaryDirectory() as folder:
            paths = []
            for i, text in enumerate(units):
                paths.append(str(Path(folder, f'unit{i}.c')))
                Path(paths[-1]).write_text('#include "inline_call.h"\n' + text)
            inline_hooks.check(COMPILER, paths)

    def refused(self, *units):
        with self.assertRaisesRegex(inline_hooks.HookConflict, 'overlap'):
            self.check(*units)

    def test_hooks_of_one_array_with_one_target_may_share_an_island(self):
        self.check(array('same_target_a', (0x10200000, 0x100ff000), (0x10200100, 0x100ff000), (0x10200200, 0x100ff008)))

    def test_all_other_overlaps_are_refused(self):
        self.refused(array('a', (0x10200000, 0x100ff000), (0x10200100, 0x100ff000)))   # maybe two functions
        a = array('same_target_a', (0x10200000, 0x100ff000), (0x10200100, 0x100ff000))
        self.refused(a, array('same_target_b', (0x10200200, 0x100ff000), (0x10200300, 0x100ff000)))
        self.refused(a + array('same_target_b', (0x10200200, 0x100ff000), (0x10200300, 0x100ff000)))
        self.refused(a, single('b', 0x10200200, 0x100ff000))
        self.refused(single('b', 0x10200200, 0x100ff000), a)
        self.refused(single('b', 0x10200200, 0x100ff000) + single('c', 0x10200300, 0x100ff000))
        self.refused(array('same_target_a', (0x10200000, 0x100ff000), (0x10200004, 0x100ff000)))   # sites
        self.refused(array('same_target_a', (0x100ff000, 0x100ff100), (0x10200004, 0x100ff000)))   # island on a site


if __name__ == '__main__':
    unittest.main()
