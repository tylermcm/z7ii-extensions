#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check that menu value labels fit Nikon's right-hand value column.

Module settings pages show their current value through the native text slot
call 0x10636a07(text, slot, 2). On the Z 7II (C 1.70) that text kind uses a
fixed-advance font and is centered in a value column 80 px wide (x 622-701 on
the 720x480 GUI). Anything wider runs past the column: the camera clips it at
the row edge or draws it over the screen border. Nikon's own widest short
values in this column, such as "JPEG" and "Card", are exactly four cells.

The advance widths below were measured by rendering every printable ASCII
character in the C 1.70 menu in an emulator (left ink edge of "c" versus "ccc").

Values Nikon has no picture for are composed on the camera from Nikon's own
letters (tools/make_value_pictures.py); those pictures are 72 px wide like
Nikon's, and the audit checks their letters stay inside the picture. The
text-slot labels that remain behind them are only used if a picture cannot
be made, and are still checked against the column.

usage: measure_menu_values.py [STRING ...]
  Without strings, audits every text-slot value label in extensions/plugins
  and every composed value picture.
  Exits 1 if any label is wider than the column or any picture overflows.
"""
import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COLUMN = 80          # value column width in GUI pixels (x 622-701)
ADVANCE = 20         # measured advance of every printable ASCII glyph
MEASURED = {chr(c): ADVANCE for c in range(0x20, 0x7f)}

# Values built at run time rather than from string literals.
DYNAMIC = {
    'ftp_upload/menu.c': ['0/4', '4/4'],   # selected transfer types
}

HELPERS = ('text_status', 'set_text_status', 'right_text')


def width(text):
    missing = sorted({c for c in text if c not in MEASURED})
    if missing:
        raise ValueError(f'{text!r}: no measured advance for {missing}')
    return sum(MEASURED[c] for c in text)


def literals(body):
    return re.findall(r'(?<!u)"((?:[^"\\]|\\.)*)"', body)


def audit_file(path):
    """String literals that reach a font-2 text slot in one menu source."""
    source = path.read_text(encoding='utf-8')
    if not re.search(r'0x10636a07u?\s*,[^;]*\)\s*\([^;]*,\s*2\s*\)', source):
        return []
    found = []
    for name, body in re.findall(r'static const char \*const (\w+)\[\]\s*=\s*\{(.*?)\};', source, re.S):
        found += [(name, text) for text in literals(body)]
    for helper in HELPERS:
        for call in re.findall(r'\b%s\(([^;]*)\);' % helper, source):
            found += [(helper, text) for text in literals(call)]
    return found


def audit():
    rows = []
    for path in sorted((ROOT / 'extensions/plugins').glob('*/menu.c')):
        key = path.parent.name + '/menu.c'
        found = audit_file(path) + [('dynamic', text) for text in DYNAMIC.get(key, [])]
        seen = set()
        for table, text in found:
            if text not in seen:
                seen.add(text)
                rows.append((key, table, text))
    return rows


def audit_pictures():
    """Composed value pictures: letters inside the 72 px picture, not touching."""
    sys.path.insert(0, str(ROOT / 'tools'))
    import make_value_pictures as pictures
    rows = pictures.parse_header(pictures.HEADER.read_text(encoding='ascii'))
    bad = 0
    for name, pieces in rows:
        problems = pictures.check_pieces(name, pieces)
        left = min(dx for _, _, _, dx in pieces)
        right = max(dx + w - 1 for _, _, w, dx in pieces)
        bad += bool(problems)
        print(f'{"OVER" if problems else "ok":4} ink {left:2}-{right:2} of 0-{pictures.WIDTH - 1}  {name!r:14} picture')
        for problem in problems:
            print('     ' + problem)
    print(f'{len(rows)} composed pictures, {bad} outside the {pictures.WIDTH} px picture')
    return bad


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('strings', nargs='*')
    args = parser.parse_args()
    rows = [('argument', '-', text) for text in args.strings] if args.strings else audit()
    over = 0
    for source, table, text in rows:
        w = width(text)
        flag = 'OVER' if w > COLUMN else 'ok'
        over += w > COLUMN
        print(f'{flag:4} {w:3d} px  {text!r:14} {source} {table}')
    print(f'{len(rows)} labels, {over} wider than the {COLUMN} px value column')
    if not args.strings:
        over += audit_pictures()
    return 1 if over else 0


if __name__ == '__main__':
    sys.exit(main())
