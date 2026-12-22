# SPDX-License-Identifier: MIT
"""Static checks of the top display histogram test build (no compiler, no firmware).

The Unicorn checks of the compiled hooks are in
extensions/tools/test_top_display_histogram.py (they build the module).
"""
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'extensions'))
import build_modules  # noqa: E402

PLUGIN = ROOT / 'extensions/plugins/top_display_histogram'
# Plan section 2: the 32 always-zero bytes used for bins, in packing order.
BIN_BYTES = (list(range(0x26, 0x2c)) + list(range(0x33, 0x38)) + list(range(0x3b, 0x40)) +
             list(range(0x42, 0x48)) + list(range(0x53, 0x58)) + list(range(0x5f, 0x64)))


class TopDisplayHistogramLayout(unittest.TestCase):
    def test_bin_offsets_match_plan(self):
        header = (PLUGIN / 'tdh.h').read_text()
        body = header.split('#define TDH_BIN_OFFSETS', 1)[1].split('\n\n', 1)[0]
        offsets = [int(x, 16) for x in re.findall(r'0x[0-9a-f]+', body)]
        self.assertEqual(offsets, BIN_BYTES)
        self.assertNotIn(0x04, offsets)
        self.assertNotIn(0x08, offsets)
        self.assertNotIn(0x0a, offsets)

    def test_not_in_normal_build(self):
        self.assertNotIn('z72_top_display_histogram', build_modules.FEATURES)
        self.assertNotIn('z72_top_display_histogram', build_modules.KNOWN_FEATURES)
        features, defines = build_modules.top_display_test_config()
        self.assertEqual(list(features)[:-1], list(build_modules.FEATURES))
        self.assertEqual(list(features)[-1], 'z72_top_display_histogram')
        self.assertIn('Z72_MODULE_VERSION="v0.39.4-tdh1"', defines)
        self.assertIn('Z72_TOP_DISPLAY_TEST', defines)

    def test_guards(self):
        # Every shared-file change is behind Z72_TOP_DISPLAY_TEST, so the
        # normal build compiles the same source text.
        for path in ('extensions/plugins/histogram_horizon/histogram.c', 'extensions/sdk/menu/menu_placement.c'):
            text = (ROOT / path).read_text()
            for line in text.splitlines():
                if 'tdh' in line.lower() or 'top_display_histogram' in line:
                    start = text.index(line)
                    before = text[:start]
                    self.assertGreater(before.rfind('#ifdef Z72_TOP_DISPLAY_TEST'), before.rfind('#endif'),
                                       f'{path}: unguarded line {line!r}')
            # menu placement tests count lines starting with '    P('.
            if path.endswith('menu_placement.c'):
                guarded = text.split('#ifdef Z72_TOP_DISPLAY_TEST', 1)[1].split('#endif', 1)[0]
                self.assertFalse(any(l.startswith('    P(') for l in guarded.splitlines()))


if __name__ == '__main__':
    unittest.main()
