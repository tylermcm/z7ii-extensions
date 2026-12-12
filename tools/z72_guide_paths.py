# SPDX-License-Identifier: MIT
"""Generate the composition guide paths for the framing grid module.

The module has no floating point or division at run time, so the geometry is
computed here once, normalized to a 32768 x 32768 frame, and written to
extensions/plugins/framing_grid/guide_assets.h. The camera maps it to the
720 x 480 rear-monitor GUI layer with a multiply and a shift, and mirrors it
by subtracting from 32768.

    python tools/z72_guide_paths.py            # rewrite the header
    python tools/z72_guide_paths.py --check    # fail if the header is stale
    python tools/z72_guide_paths.py --render DIR  # PNG previews (Pillow)
"""
import argparse
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HEADER = ROOT / 'extensions/plugins/framing_grid/guide_assets.h'
UNIT = 32768
MOVE, LINE, CUBIC = 2, 4, 12          # VG_MOVE_TO_ABS, VG_LINE_TO_ABS, VG_CUBIC_TO_ABS
FRAME_W, FRAME_H = 720, 480           # 3:2 GUI layer; triangles/armature depend on it
KAPPA = 4 * (math.sqrt(2) - 1) / 3    # quarter circle as one cubic
PHI = (1 + math.sqrt(5)) / 2
SPIRAL_ARCS = 10
SPIRAL_DIVIDERS = 7


class Path2:
    def __init__(self):
        self.commands, self.points, self.anchors = [], [], []

    def move(self, p):
        self.commands.append(MOVE); self.points.append(p)

    def line(self, p):
        self.commands.append(LINE); self.points.append(p)

    def cubic(self, a, b, c):
        self.commands.append(CUBIC); self.points.extend((a, b, c))

    def segment(self, a, b):
        self.move(a); self.line(b)


def spiral():
    """Golden spiral in a golden rectangle (phi x 1), squares cut left, top,
    right, bottom in turn, then stretched to the frame. Divider lines mark the
    first squares, as in common editor overlays."""
    path = Path2()
    x, y, w, h = 0.0, 0.0, PHI, 1.0
    arcs, dividers = [], []
    for i in range(SPIRAL_ARCS):
        side = i % 4
        if side == 0:      # square on the left
            s = h; c = (x + s, y + s); a = (x, y + s); b = (x + s, y)
            dividers.append(((x + s, y), (x + s, y + h))); x += s; w -= s
        elif side == 1:    # square on top
            s = w; c = (x, y + s); a = (x, y); b = (x + s, y + s)
            dividers.append(((x, y + s), (x + w, y + s))); y += s; h -= s
        elif side == 2:    # square on the right
            s = h; c = (x + w - s, y); a = (x + w, y); b = (x + w - s, y + s)
            dividers.append(((x + w - s, y), (x + w - s, y + h))); w -= s
        else:              # square at the bottom
            s = w; c = (x + w, y + h - s); a = (x + w, y + h); b = (x, y + h - s)
            dividers.append(((x, y + h - s), (x + w, y + h - s))); h -= s
        arcs.append((a, b, c))
    norm = lambda p: (p[0] / PHI, p[1])
    path.move(norm(arcs[0][0]))
    for a, b, c in arcs:
        p1 = (a[0] + KAPPA * (b[0] - c[0]), a[1] + KAPPA * (b[1] - c[1]))
        p2 = (b[0] + KAPPA * (a[0] - c[0]), b[1] + KAPPA * (a[1] - c[1]))
        path.cubic(norm(p1), norm(p2), norm(b))
        mid = (c[0] + (a[0] + b[0] - 2 * c[0]) / math.sqrt(2), c[1] + (a[1] + b[1] - 2 * c[1]) / math.sqrt(2))
        if len(path.anchors) < 4:
            path.anchors.append(norm(mid))
    for p, q in dividers[:SPIRAL_DIVIDERS]:
        path.segment(norm(p), norm(q))
    for p, q in dividers[:2]:
        path.anchors.append(norm(((p[0] + q[0]) / 2, (p[1] + q[1]) / 2)))
    eye = norm((x + w / 2, y + h / 2))
    return path, eye


def foot(p, a, b):
    """Foot of the perpendicular from p to the line a-b, in pixels."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    t = ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / (dx * dx + dy * dy)
    return (a[0] + t * dx, a[1] + t * dy)


def pixels(p):
    return (p[0] / FRAME_W, p[1] / FRAME_H)


def triangles():
    """Golden triangles: the top-left to bottom-right diagonal and the
    perpendiculars to it from the other two corners."""
    path = Path2()
    w, h = FRAME_W, FRAME_H
    tl, br, tr, bl = (0, 0), (w, h), (w, 0), (0, h)
    f1, f2 = foot(tr, tl, br), foot(bl, tl, br)
    for a, b in ((tl, br), (tr, f1), (bl, f2)):
        path.segment(pixels(a), pixels(b))
        path.anchors.append(pixels(((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)))
    path.anchors.append(pixels(((tl[0] + f2[0]) / 2, (tl[1] + f2[1]) / 2)))
    return path


def dynamic_symmetry():
    """Dynamic symmetry armature: both diagonals and the four reciprocals,
    each perpendicular to a diagonal through a corner, meeting the long side."""
    path = Path2()
    w, h = FRAME_W, FRAME_H
    r = h * h / w                       # reciprocal meets the long side here
    lines = [((0, 0), (w, h)), ((w, 0), (0, h)),
             ((0, 0), (r, h)), ((w, 0), (w - r, h)), ((0, h), (r, 0)), ((w, h), (w - r, 0))]
    for a, b in lines:
        path.segment(pixels(a), pixels(b))
        path.anchors.append(pixels((a[0] + (b[0] - a[0]) * 0.375, a[1] + (b[1] - a[1]) * 0.375)))
    return path


def quantize(p):
    return tuple(min(UNIT, max(0, round(v * UNIT))) for v in p)


def assets():
    s, eye = spiral()
    return [('spiral', s), ('triangles', triangles()), ('dynamic', dynamic_symmetry())], eye


def header_text():
    items, eye = assets()
    out = ['/* SPDX-License-Identifier: MIT */',
           '/* Generated by tools/z72_guide_paths.py; do not edit. Coordinates are',
           f' * normalized to {UNIT} across the frame width and height. */',
           '#ifndef Z72_GUIDE_ASSETS_H', '#define Z72_GUIDE_ASSETS_H',
           f'enum {{ GUIDE_UNIT={UNIT}, GUIDE_MOVE={MOVE}, GUIDE_LINE={LINE}, GUIDE_CUBIC={CUBIC} }};',
           f'/* Unmirrored spiral converges at ({eye[0]:.3f}, {eye[1]:.3f}) of the frame. */',
           'struct guide_asset {',
           '    unsigned short segments,points,anchors;',
           '    const unsigned char *commands;',
           '    const unsigned short *xy,*anchor_xy;',
           '};']
    table = []
    for name, path in items:
        pts = [c for p in path.points for c in quantize(p)]
        anc = [c for p in path.anchors for c in quantize(p)]
        out.append(f'static const unsigned char guide_{name}_commands[]={{{",".join(map(str, path.commands))}}};')
        out.append(f'static const unsigned short guide_{name}_xy[]={{')
        for i in range(0, len(pts), 12):
            out.append('    ' + ','.join(map(str, pts[i:i + 12])) + ',')
        out.append('};')
        out.append(f'static const unsigned short guide_{name}_anchors[]={{{",".join(map(str, anc))}}};')
        table.append(f'    {{{len(path.commands)},{len(path.points)},{len(path.anchors)},'
                     f'guide_{name}_commands,guide_{name}_xy,guide_{name}_anchors}}')
    out.append('enum { GUIDE_ASSET_SPIRAL, GUIDE_ASSET_TRIANGLES, GUIDE_ASSET_DYNAMIC, GUIDE_ASSET_COUNT };')
    out.append('static const struct guide_asset guide_assets[GUIDE_ASSET_COUNT]={')
    out.append(',\n'.join(table))
    out.append('};')
    out.append('#endif')
    return '\n'.join(out) + '\n'


def bezier(a, b, c, d, n=24):
    for i in range(1, n + 1):
        t = i / n; u = 1 - t
        yield tuple(u**3 * a[k] + 3 * u * u * t * b[k] + 3 * u * t * t * c[k] + t**3 * d[k] for k in (0, 1))


def polylines(commands, points, mirror_x=False, mirror_y=False, w=FRAME_W, h=FRAME_H):
    """Polylines in pixels from the quantized table, as the module maps it."""
    def px(p):
        x, y = p
        if mirror_x: x = UNIT - x
        if mirror_y: y = UNIT - y
        return (x * w / UNIT, y * h / UNIT)
    lines, i = [], 0
    for cmd in commands:
        if cmd == MOVE:
            lines.append([px(points[i])]); i += 1
        elif cmd == LINE:
            lines[-1].append(px(points[i])); i += 1
        else:
            a = lines[-1][-1]
            lines[-1].extend(bezier(a, px(points[i]), px(points[i + 1]), px(points[i + 2]))); i += 3
    return lines


VARIANTS = [  # style value, asset, mirror x, mirror y, file name
    (8, 'spiral', False, False), (9, 'spiral', True, False), (10, 'spiral', False, True), (11, 'spiral', True, True),
    (12, 'triangles', False, False), (13, 'triangles', True, False), (14, 'dynamic', False, False)]


def render(directory):
    from PIL import Image, ImageDraw
    directory.mkdir(parents=True, exist_ok=True)
    items, _ = assets()
    by_name = {n: p for n, p in items}
    for style, name, mx, my in VARIANTS:
        path = by_name[name]
        q = [quantize(p) for p in path.points]
        im = Image.new('RGB', (FRAME_W, FRAME_H), (40, 52, 64))
        d = ImageDraw.Draw(im)
        for line in polylines(path.commands, q, mx, my):
            d.line(line, fill=(216, 216, 216), width=2)
        for a in path.anchors:
            x, y = quantize(a)
            if mx: x = UNIT - x
            if my: y = UNIT - y
            d.rectangle([x * FRAME_W // UNIT - 2, y * FRAME_H // UNIT - 2, x * FRAME_W // UNIT + 2, y * FRAME_H // UNIT + 2], outline=(255, 80, 80))
        out = directory / f'guide-{style:02d}-{name}{"-mx" if mx else ""}{"-my" if my else ""}.png'
        im.save(out); print(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--render', type=Path)
    args = ap.parse_args()
    text = header_text()
    if args.check:
        if HEADER.read_text(encoding='utf-8') != text:
            raise SystemExit(f'{HEADER} is stale; run tools/z72_guide_paths.py')
    elif args.render:
        render(args.render)
    else:
        HEADER.write_text(text, encoding='utf-8', newline='\n')
        print(HEADER)


if __name__ == '__main__':
    main()
