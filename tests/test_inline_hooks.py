# SPDX-License-Identifier: MIT
"""The build check for hooks: no two may patch the same place. Needs clang on PATH."""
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
    """Since v0.49.0 the SDK reserves a branch slot per distinct target itself, so only the sites must not overlap."""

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

    def test_the_old_island_field_does_not_matter(self):
        self.check(array('a', (0x10200000, 0x100ff000), (0x10200100, 0x100ff000), (0x10200200, 0x100ff008)),
                   single('b', 0x10200300, 0x100ff000) + single('c', 0x10200400, 0x10200100))

    def test_overlapping_sites_are_refused(self):
        self.refused(array('a', (0x10200000, 0x100ff000), (0x10200004, 0x100ff008)))           # in one array
        self.refused(single('b', 0x10200200, 0x100ff000) + single('c', 0x10200206, 0x100ff008))  # in one file
        self.refused(single('b', 0x10200200, 0x100ff000), array('a', (0x10200100, 0x100ff008), (0x10200200, 0x100ff010)))

    def test_a_site_outside_the_code_is_refused(self):
        for site in (0x10200001, 0x0ffffff8, 0x108ffffc):
            with self.assertRaisesRegex(inline_hooks.HookConflict, 'invalid site'): self.check(single('b', site, 0x100ff000))


if __name__ == '__main__':
    unittest.main()
