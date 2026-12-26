"""Explain the display part of the camera_probe section of an exported Z72DG log."""
import re, sys
t = open(sys.argv[1], errors='replace').read().replace('\r', '')
OFF = [0x110,0x200,0x204,0x210,0x214,0x218,0x21c,0x220,0x224,0x228,0x22c,0x240,0x250,0x260,0x400,0x404,0x408,0x600,0x1100,0x1328,0x132c,0x2204,0x2208,0x2810]
lo, hi = (lambda x: x & 0xffff), (lambda x: x >> 16)
sg = lambda x: x - (x >> 31 << 32)
def pic(s, c, a, b): return f'{lo(s)}x{hi(s)} at ({lo(c)},{hi(c)}) -> ({lo(a)},{hi(a)})-({lo(b)},{hi(b)})' + (f' = {lo(b)-lo(a)}x{hi(b)-hi(a)}' if b else '')
ratio = lambda r: f'{r & 31}/{r >> 8 & 31}'
def scaler(v): return f'scaler {"ON" if v[1] == 1 else "off" if not v[1] else hex(v[1])} ratio {ratio(v[2])},{ratio(v[3])}'
START = t.find('enlarge_hooks=')
if START < 0: sys.exit('no display section of this version in this log')
lines = t[START:].split('\n'); at = 0
def take(key):
    global at
    out = []
    while at < len(lines) and lines[at].startswith(key + '='): out += [int(x, 16) for x in lines[at].split('=')[1].split()]; at += 1
    return out
STEPS = ['off', '2.0x', '1.4x', '2.0x by the display', '1.4x by the display']
KIND = {0: 'unknown', 0x14422: 'uncached', 0x14426: 'cached'}
def trial(n, z, title):
    print(f'\n** {STEPS[n]}: {z[0]} tries, latest' if title else '\n  longest try before that:', ['ran', 'ENDED: no frames', 'ENDED: not possible for this frame', 'ENDED: too slow'][z[1]])
    print(f'  normal {pic(*z[5:9])}\n  ours   {pic(*z[9:13])} ratio {ratio(z[13])} box scale {z[14] / 4096:.3f} start {sg(z[15]) / 4096:.3f},{sg(z[16]) / 4096:.3f}')
    ms = lambda x: f'{(x - z[2]) & 0xffffffff} ms' if x else 'never'
    print(f'  after the button: first enlarged frame {ms(z[3])}, first boxes {ms(z[21])}; ran for {(z[4] - z[3]) & 0xffffffff} ms')
    print(f'  frames enlarged {z[17]}, plain {z[18]}, longest pause {z[19]} ms, boxes drawn {z[20]}')
    if n < 3:
        for name, q in (('smooth', z[26:30]), ('plain', z[22:26])):
            if q[0]: print(f'  {name}: {q[0]} frames, {q[1] / q[0] / 1000:.2f} ms each, longest {q[2] / 1000:.2f} ms, {q[3] / q[0] / 1000:.1f} ms from frame to frame')
        print(f'  shown twice {z[30]}, unsuitable memory {z[31]}, two at once {z[32]}')
        a, b, c, e = z[33:37]
        print(f'  when the display takes the frame: enlarged picture intact {a}, first row lost {b}, last row lost {c}, both lost {e}',
              '-> THE CAMERA STILL WRITES AFTER HANDING OVER' if b + c + e > 3 + a // 20 else '')
    else:
        regs = lambda q: f'size {lo(q[0])}x{hi(q[0]) & 0x3fff} {scaler(q)} place ({lo(q[4])},{hi(q[4])})'
        print(f'  registers as wanted {z[37]} times, written {z[38]}, scaler in use by the camera {z[39]}\n    before {regs(z[40:45])}\n    after  {regs(z[45:50])}')
h = take('enlarge_hooks')
print('step at export:', STEPS[h[0]], '| native code', {0: 'not checked', 1: 'known', 2: 'DIFFERENT'}.get(h[1], h[1]), '| submit hooks', [('waiting', 'ok', 'REFUSED')[x] for x in h[2:]])
c, p = take('calls'), take('pressed')
print('submit calls 1-5 with a step on: first use', c[:5], 'second use', c[5:10], 'routes', [[i for i in range(32) if r >> i & 1] for r in c[10:15]])
WHY = ['no display', 'no picture size', 'crop not active', 'not live view', 'hooks not ready', 'refused earlier']
print('pressed:', dict(zip(STEPS, p[:5])), '| last reason not to run:', {STEPS[i]: [w for b, w in enumerate(WHY) if p[5 + i] >> b & 1] for i in range(1, 5) if p[5 + i]})
while at < len(lines):
    l = lines[at]
    if l.startswith('display='):
        print('\n=====', l[8:]); at += 1; v = take('view')
        print(f'frames {v[0]}, left alone {v[3]}, {v[2] / 1000:.1f} ms apart ({1e6 / v[2] if v[2] else 0:.1f} fps); quality now {["plain", "smooth"][v[4]]}; memory {KIND.get(v[6], hex(v[6]))}; latest frame: {STEPS[v[7]]}, boxes follow {STEPS[v[8]]}')
        s = v[11:18]
        print(f'  displays in use {v[9]:x}; second display {"never" if not v[10] else "shows memory %08x" % v[10]}')
        print(f'  latest frame: format {lo(s[0])} pitch {hi(s[0])} rows {lo(s[2])} shows', pic(hi(s[2]) | lo(s[3]) << 16, hi(s[3]) | lo(s[4]) << 16, v[18], v[19]), f'Y {s[5]:08x} UV {s[6]:08x} word1 {s[1]:08x}')
    elif l.startswith('state='):
        s = l[6:]; at += 1; k = take('taken'); c = take('cell'); r = dict(zip(OFF, take('registers')))
        print(f'\n-- {s} (time {k[0]}, frame {k[1]} ms old, picture grid {k[2]:08x} {k[3]:08x})')
        print(f'  frame: type {c[0]} format {lo(c[1])} pitch {hi(c[1])} size {hi(c[2])}x{lo(c[3])} shows', pic(c[3] >> 16 | (c[4] & 0xffff) << 16, c[4] >> 16 | (c[5] & 0xffff) << 16, c[28], c[29]), f'Y {c[6]:08x}')
        print(f'  registers: on {r[0x110]:x} format {r[0x200]:x} size {lo(r[0x204])}x{hi(r[0x204])} pitch {r[0x240]:x}/{r[0x250]:x} place ({lo(r[0x600])},{hi(r[0x600])})', scaler([0, r[0x400], r[0x404], r[0x408]]), f'display {r[0x1100]:x}')
        print('  planes:', ' '.join(f'{r[o]:08x}' for o in OFF[3:11]), '| other:', ' '.join(f'{o:x}={r[o]:x}' for o in (0x260, 0x1328, 0x132c, 0x2204, 0x2208, 0x2810)))
    elif l.startswith('trial='):
        n = int(l[6:]); at += 1; trial(n, take('result'), 1); z = take('longest')
        if z: trial(n, z, 0)
    else:
        if l.startswith('touch='): print(l)
        elif l.startswith('['): break
        at += 1
