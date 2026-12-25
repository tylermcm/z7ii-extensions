"""Explain the camera_probe RAW section of an exported Z72DG log."""
import re, struct, sys
t = open(sys.argv[1], errors='replace').read().replace('\r', '')
AREA = {1: 'context', 2: 'owner', 3: 'request'}
VALUE = [f'address {i}' for i in range(4)] + [f'total {i}' for i in range(4)] + [f'size {i}' for i in range(4)] + ['file total']
def halves(w, n): return [(w[j // 2] >> (16 * (j % 2))) & 65535 for j in range(n)]
def page(e, a):
    if not e: return 'not mapped'
    f = e ^ (a >> 20 << 20)
    return {0x14422: 'uncached', 0x14426: 'CACHED'}.get(f, f'entry {e:08x}')
def words(lines, stop=('lens_id',)):
    d = {}
    for l in lines:
        k, _, v = l.partition('=')
        if k in stop or l.startswith('['): break
        if re.fullmatch(r'([0-9a-f]{8} ?)+', v): d.setdefault(k, []).extend(int(x, 16) for x in v.split())
    return d
for m in re.findall(r'^raw_(?:files|skipped)=.*$', t, re.M): print(m)
same = {}
for f in re.split(r'\nfile=', t)[1:]:
    d = words(f.split('\n')[1:]); r, i, s, c = d['when']; total = d['record'][6]
    print(f"\nfile {f.split()[0]}: {'companion' if r == 2 else 'main'} photo {(i >> 5) & 0x3fff} card {i >> 29} id {i:08x}, written in {(c - s) & 0xffffffff if c else '?'} ms, total {total}")
    if r == 1:
        w = d['wire']; print(f"  after the write: total {d['done'][0]} result {d['done'][1] - 256 if d['done'][1] else 'no notice'}; gates request+360 {w[3]}, e7 {w[4]}, 27fa {w[5]}, leases {w[6]:08x} {w[7]:08x}")
    P = [d['piece'][4 * k:4 * k + 4] for k in range(4)]; at = 0
    for k, (a, n, pad, cap) in enumerate(P):
        if d['state'][k] != 1: print(f"  piece {k}: {'not resolved' if not d['state'][k] else 'skipped by the camera (%d)' % (d['state'][k] - 1)}"); continue
        where = {name: [f'{g}[{j}]' for g in ('wire', 'record', 'heads') for j, x in enumerate(d.get(g, [])) if x == v and v] for name, v in (('address', a), ('total', n), ('size', n - pad))}
        print(f'  piece {k}: {a:08x} at file offset {at}, {n - pad} bytes + {pad} padding, capacity {cap}; also in {where}'); at += n
    if P[3][0]:
        if P[3][0] in same and same[P[3][0]] >> 5 & 0x3fff == i >> 5 & 0x3fff: print(f'  SAME STRIP BUFFER as {same[P[3][0]]:08x}')
        same[P[3][0]] = i
    print('  file total in', [f'{g}[{j}]' for g in ('wire', 'record', 'heads') for j, x in enumerate(d.get(g, [])) if x == total and total], '| pieces add up:', at == total)
    for h in d.get('hits', []): print(f"  found {VALUE[h >> 20 & 255]} in {AREA[h >> 28]}+{h & 0xfffff:#x}")
    m = d['maps']; print('  memory: header', page(m[0], P[0][0]), '| strip start', page(m[1], P[3][0]), '| strip end', page(m[2], P[3][0] + max(P[3][1] - P[3][2] - 1, 0)), '| window', f'{m[3]:08x}')
    q = d['tiff']
    if not q[1]: print('  header not read'); continue
    split = q[16] & 65535 if q[14] & 255 == 0x44 else 'none'
    print(f"  RAW {q[1]}x{q[2]} {q[3]} bit, strip {q[4]}+{q[5]} ({q[5] * 8 / q[1] / q[2]:.2f} bits/pixel), matches the last piece: {q[4] == at - P[3][1] and q[5] == P[3][1] - P[3][2]}")
    print(f"  crop {halves(q[6:], 4)} sensor {halves(q[8:], 7)} center {halves(q[12:], 2)} format {q[13]} curve {(q[14] & 65535).to_bytes(2, 'little').hex()} split {split} 35mm {q[17]} ISO {q[18]}")
    print('  first', struct.pack('<8I', *d['first']).hex(), '\n  last ', struct.pack('<8I', *d['last']).hex())
for l in re.split(r'\nlens_id=', t)[1:]:
    head, *rest = l.split('\n'); i, w, h = (int(x, 16) for x in head.split()); d = words(rest); b = struct.pack('<112I', *d['lens'])
    print(f'\nlens data for {w}x{h} (id {i:08x}):', b[:4]);
    if b[:4] == b'\0\0\0\0': continue
    print('  raw', b.hex())
