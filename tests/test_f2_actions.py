# SPDX-License-Identifier: MIT
"""The f2 table has room for the functions of all features. With too little room the module does not start."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1] / 'extensions'
ACTIONS = re.compile(r'struct z72_f2_action \w+(?:\[\w*\])?=\{\n(.*?)^\};', re.S | re.M)


class F2ActionTests(unittest.TestCase):
    def test_all_functions_fit_and_can_be_reset(self):
        count = 0
        for path in sorted((ROOT / 'plugins').rglob('*.c')):
            text = path.read_text(encoding='utf-8')
            blocks = ACTIONS.findall(text)
            self.assertEqual(len(blocks), len(re.findall(r'struct z72_f2_action \w+(?:\[\w*\])? *= *\{', text)), path)
            for block in blocks:
                targets = len(re.findall(r'\.target=', block))
                self.assertGreater(targets, 0, path)
                self.assertEqual(targets, len(re.findall(r'\.save=', block)), path)  # Reset skips it without both.
                count += targets
        room = int(re.search(r'\bAF_ACTIONS=(\d+)', (ROOT / 'sdk/menu/f2_menu.c').read_text(encoding='utf-8'))[1])
        self.assertGreaterEqual(count, 18)
        self.assertLessEqual(count, room)


if __name__ == '__main__': unittest.main()
