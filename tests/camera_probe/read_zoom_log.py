"""Explain the display part of the camera_probe section of an exported Z72DG log."""
import re, sys
t = open(sys.argv[1], errors='replace').read().replace('\r', '')
OFF = [0x110,0x200,0x204,0x210,0x214,0x218,0x21c,0x220,0x224,0x228,0x22c,0x240,0x250,0x260,0x400,0x404,0x408,0x600,0x1100,0x1328,0x132c,0x2204,0x2208,0x2810]
lo, hi = (lambda x: x & 0xffff), (lambda x: x >> 16)
sg = lambda x: x - (x >> 31 << 32)
def pic(s, c, a, b): return f'{lo(s)}x{hi(s)} at ({lo(c)},{hi(c)}) -> ({lo(a)},{hi(a)})-({lo(b)},{hi(b)})' + (f' = {lo(b)-lo(a)}x{hi(b)-hi(a)}' if b else '')
ratio = lambda r: f'{r & 31}/{r >> 8 & 31}'
def scaler(v): return f'scaler {"ON" if v[1] == 1 else "off" if not v[1] else hex(v[1])} ratio {ratio(v[2])},{ratio(v[3])}'
START = t.find('scaler_hooks=')
if START < 0: sys.exit('no display section of this version in this log')
lines = t[START:].split('\n'); at = 0
def take(key):
    global at
    out = []
    while at < len(lines) and lines[at].startswith(key + '='): out += [int(x, 16) for x in lines[at].split('=')[1].split()]; at += 1
    return out
STEPS = ['off', '1.4x', '2.0x']
since = lambda a, b: (a - b) & 0xffffffff
def trial(n, z, title):
    print(f'\n** {STEPS[n]}: {z[0]} tries, latest' if title else '\n  longest try before that:', ['ran', 'ENDED: no frames', 'ENDED: not possible for this frame', 'ENDED: frames never reached the display'][z[1]])
    print(f'  normal {pic(*z[5:9])}\n  ours   {pic(*z[9:13])} ratio {ratio(z[13])} box scale {z[14] / 4096:.3f} start {sg(z[15]) / 4096:.3f},{sg(z[16]) / 4096:.3f}')
    ms = lambda x: f'{since(x, z[2])} ms' if x else 'never'
    print(f'  after the button: first enlarged frame {ms(z[3])}, first boxes {ms(z[21])}; ran for {since(z[4], z[3])} ms')
    print(f'  frames enlarged {z[17]}, plain {z[18]}, longest pause {z[19]} ms, boxes drawn {z[20]}')
    regs = lambda q: f'size {lo(q[0])}x{hi(q[0]) & 0x3fff} {scaler(q)} place ({lo(q[4])},{hi(q[4])})'
    print(f'  registers as wanted {z[22]} times, written {z[23]}, scaler in use by the camera {z[24]}\n    before {regs(z[25:30])}\n    after  {regs(z[30:35])}')
h = take('scaler_hooks')
print('factor at export:', STEPS[h[0]], '| native code', {0: 'not checked', 1: 'known', 2: 'DIFFERENT'}.get(h[1], h[1]), '| submit hooks', [('waiting', 'ok', 'REFUSED')[x] for x in h[2:]])
c, p = take('calls'), take('pressed')
print('submit calls 1-6 since the first factor: first use', c[:6], 'second use', c[6:12], 'routes', [[i for i in range(32) if r >> i & 1] for r in c[12:18]])
WHY = ['no display', 'no picture size', 'crop not active', 'not live view', 'hooks not ready', 'refused earlier']
print('chosen:', dict(zip(STEPS, p[:3])), '| last reason not to run:', {STEPS[i]: [w for b, w in enumerate(WHY) if p[3 + i] >> b & 1] for i in (1, 2) if p[3 + i]})
last = None
while at < len(lines):
    l = lines[at]
    if l.startswith('display='):
        print('\n=====', l[8:]); at += 1; v = take('view')
        print(f'frames {v[0]}; latest frame: {STEPS[v[3]]}, seen on the display: {STEPS[v[4]]}')
        print(f'  scaler off before a message {v[5]} times, off for good while our frame stayed {v[6]}, off for another picture {v[7]}; still pictures announced {v[8]}', '(normal when playback starts; otherwise another picture did not replace ours)' if v[6] else '')
        s = v[9:16]
        if len(v) > 18: print(f'  registers in use {v[20]:08x}; refreshes without readable registers {v[18]}, with a picture that is not a known frame {v[19]}')
        print(f'  displays in use {v[1]:x}; second display {"never" if not v[2] else "shows memory %08x" % v[2]}')
        print(f'  latest frame: format {lo(s[0])} pitch {hi(s[0])} rows {lo(s[2])} shows', pic(hi(s[2]) | lo(s[3]) << 16, hi(s[3]) | lo(s[4]) << 16, v[16], v[17]), f'Y {s[5]:08x} UV {s[6]:08x} word1 {s[1]:08x}')
    elif l.startswith('state='):
        s = l[6:]; at += 1; k = take('taken'); c = take('cell'); r = dict(zip(OFF, take('registers')))
        print(f'\n-- {s} (time {k[0]}, frame {k[1]} ms old, picture grid {k[2]:08x} {k[3]:08x})')
        print(f'  frame: type {c[0]} format {lo(c[1])} pitch {hi(c[1])} size {hi(c[2])}x{lo(c[3])} shows', pic(c[3] >> 16 | (c[4] & 0xffff) << 16, c[4] >> 16 | (c[5] & 0xffff) << 16, c[28], c[29]), f'Y {c[6]:08x}')
        print(f'  registers: on {r[0x110]:x} format {r[0x200]:x} size {lo(r[0x204])}x{hi(r[0x204])} pitch {r[0x240]:x}/{r[0x250]:x} place ({lo(r[0x600])},{hi(r[0x600])})', scaler([0, r[0x400], r[0x404], r[0x408]]), f'display {r[0x1100]:x}')
        print('  planes:', ' '.join(f'{r[o]:08x}' for o in OFF[3:11]), '| other:', ' '.join(f'{o:x}={r[o]:x}' for o in (0x260, 0x1328, 0x132c, 0x2204, 0x2208, 0x2810)))
    elif l.startswith('trial='):
        n = int(l[6:]); at += 1; trial(n, take('result'), 1); z = take('longest')
        if z: trial(n, z, 0)
    elif l.startswith('trace='):
        w = [int(x, 16) for x in l[6:].split()]; at += 1
        if last is None: print('\n===== messages around changes: display and registers after each')
        elif since(w[0], last) > 200: print(f'   ... {since(w[0], last)} ms')
        last = w[0]
        print(f'  {w[0]} {"viewfinder" if w[1] >> 8 & 0x20 else "screen"} {w[1] & 255:02x}: frame {w[7] & 0xffffff} factor {STEPS[w[7] >> 28]} latest {STEPS[w[7] >> 24 & 3]} | {w[2]:08x} {lo(w[3])}x{hi(w[3]) & 0x3fff} place ({lo(w[6])},{hi(w[6])}) {scaler([0, w[4], w[5], w[5]])}' + (f' UV {w[8]:08x} plane {w[9] >> 16 & 3}' if len(w) > 9 else ''))
    elif l.startswith('event='):
        w = [int(x, 16) for x in l[6:].split()]; at += 1; s = w[2]
        what = f'message {w[1] & 0xffffffff:08x}' if w[1] else 'scene changed'
        if w[1] >> 24 == 0x43: what = f'PHOTO announced by {w[1] - 0x1000000:08x}'
        print(f'  event {w[0]} {what}: playback {s & 15} menu {s >> 4 & 15} other picture {s >> 8 & 1} movie {s >> 9 & 1} screen kind {s >> 12 & 15} phase {s >> 16 & 255} exposure {s >> 24:05b}; driver {w[3]:08x} outputs {w[4] & 0xffff:x} eye {w[4] >> 16}; frames {w[5]}/{w[6]}; scaler off {lo(w[7])} times, for good {hi(w[7])}')
    else:
        if l.startswith('touch='): print(l)
        elif l.startswith('box='):
            w = [int(x, 16) for x in l[4:].split()]; h = [y for x in w[1:] for y in (lo(x), hi(x))]
            print(f'box in the {"viewfinder" if w[0] & 1 else "screen"} at {STEPS[w[0] >> 4 & 3]}: kind {h[0] & 255}, {w[0] >> 8 & 255} boxes, canvas {h[1:5]}, picture {h[5:9]}, AF task top {hi(w[0])}, first box at ({h[10]},{h[11]}) size {h[12]}x{h[13]}')
        elif l.startswith('['): break
        at += 1
