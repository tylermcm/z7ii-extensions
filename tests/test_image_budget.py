# SPDX-License-Identifier: MIT
"""Native image table budget under the C 1.70 live view limit.

Static count from the sources, no firmware: Nikon's images, every built
feature's icons, the a/d code images the placement table needs, and the
composed value pictures. features.c gives value pictures only what is left
under LIVE_VIEW_ICON_LIMIT after the others (feature_labels.c); the rest fall
back to text. Assumes every placement and every picture recipe succeeds.
"""
from pathlib import Path
import re
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'extensions'))
import build_modules  # noqa: E402

PLUGINS = ROOT / 'extensions/plugins'
MENU = ROOT / 'extensions/sdk/menu'
STOCK_CUSTOM_ROWS = {'A': 12, 'D': 14}  # a1..a12, d1..d14 (menu_placement.c groups)
# Value pictures that get an image in this tree. docs/native-menu-placement.md
# stage 12 lists which ones fall back to text; change both together.
PICTURES_SHOWN = 14


def array_entries(name, files):
    for path in files:
        text = path.read_text(encoding='utf-8')
        m = re.search(r'\b%s\s*\[[^\]]*\]\s*=\s*\{(.*?)\n\s*\};' % re.escape(name), text, re.S)
        if m:
            return len(re.findall(r'^\s*(?:\[\w+\]\s*=\s*)?\{', m.group(1), re.M))
    raise AssertionError('array %s not found' % name)


def feature_icons():
    total, per = 0, {}
    for feature, files in build_modules.FEATURES.items():
        paths = [PLUGINS / f for f in files]
        local = {p for f in paths for p in f.parent.glob('*.[ch]')}
        for path in paths:
            for expr in re.findall(r'\.icons\s*=\s*([^,}\n]+)', path.read_text(encoding='utf-8')):
                expr = expr.strip()
                if expr.isdigit():
                    n = int(expr)
                elif m := re.fullmatch(r'sizeof\((\w+)\)\s*/\s*sizeof\(\*?\w+(?:\[0\])?\)', expr):
                    n = array_entries(m.group(1), [path, *sorted(local)])
                else:
                    m = next(filter(None, (re.search(r'\b%s\s*=\s*(\d+)' % re.escape(expr),
                                                     p.read_text(encoding='utf-8')) for p in sorted(local))), None)
                    if not m:
                        raise AssertionError('%s: cannot count .icons=%s' % (path, expr))
                    n = int(m.group(1))
                per[feature] = per.get(feature, 0) + n
                total += n
    return total, per


def code_images():
    placed = re.findall(r'^\s*P\((\w+),(\w+),', (MENU / 'menu_placement.c').read_text(encoding='utf-8'), re.M)
    total = 0
    for host, stock in STOCK_CUSTOM_ROWS.items():
        top = min(29, stock + sum(1 for name, h in placed if h == host and 'z72_' + name in build_modules.FEATURES))
        if top >= 15:
            total += (top - 14) * 2
    return total


def constant(path, pattern):
    return int(re.search(pattern, path.read_text(encoding='utf-8')).group(1), 0)


class ImageBudgetTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.factory = constant(MENU / 'feature_labels.h', r'Z72_FACTORY_ICON_COUNT\s+(0x[0-9a-fA-F]+)')
        cls.limit = constant(MENU / 'feature_labels.c', r'LIVE_VIEW_ICON_LIMIT\s*=\s*(\d+)')
        cls.icons, cls.per_feature = feature_icons()
        cls.codes = code_images()
        recipes = (MENU / 'value_picture_recipes.h').read_text(encoding='utf-8')
        enum = recipes[recipes.index('enum'):recipes.index('Z72_PICTURE_COUNT')]
        cls.pictures = len(re.findall(r'^\s*Z72_PICTURE_\w+,', enum, re.M))

    def test_icons_and_code_images_fit(self):
        # Otherwise z72_feature_labels_install refuses the whole table.
        self.assertLessEqual(self.factory + self.icons + self.codes, self.limit, self.per_feature)

    def test_value_pictures_that_fit(self):
        room = max(0, self.limit - self.codes - self.factory - self.icons)
        self.assertEqual(min(room, self.pictures), PICTURES_SHOWN,
                         'factory %d + icons %d + codes %d + pictures %d vs limit %d: update '
                         'PICTURES_SHOWN and docs/native-menu-placement.md stage 12'
                         % (self.factory, self.icons, self.codes, self.pictures, self.limit))


if __name__ == '__main__':
    unittest.main()
