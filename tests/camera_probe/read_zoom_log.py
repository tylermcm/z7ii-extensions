"""Explain the display part of the camera_probe section of an exported Z72DG log."""
import re, sys
t = open(sys.argv[1], errors='replace').read().replace('\r', '')
OFF = [0x110,0x200,0x204,0x210,0x214,0x218,0x21c,0x220,0x224,0x228,0x22c,0x240,0x250,0x260,0x400,0x404,0x408,0x600,0x1100,0x1328,0x132c,0x2204,0x2208,0x2810]
lo, hi = (lambda x: x & 0xffff), (lambda x: x >> 16)
sg = lambda x: x - (x >> 31 << 32)
def pic(s, c, a, b): return f'{lo(s)}x{hi(s)} at ({lo(c)},{hi(c)}) -> ({lo(a)},{hi(a)})-({lo(b)},{hi(b)})' + (f' = {lo(b)-lo(a)}x{hi(b)-hi(a)}' if b else '')
ratio = lambda r: f'{r & 31}/{r >> 8 & 31}'
def scaler(v): return f'scaler {"ON" if v[1] == 1 else "off" if not v[1] else hex(v[1])} ratio {ratio(v[2])},{ratio(v[3])}'
START = t.find('zoom_hooks=')
if START < 0: sys.exit('no display section in this log')
lines = t[START:].split('\n'); at = 0
def take(key):
    global at
    out = []
    while at < len(lines) and lines[at].startswith(key + '='): out += [int(x, 16) for x in lines[at].split('=')[1].split()]; at += 1
    return out
h = take('zoom_hooks'); name = {0: 'waiting', 1: 'ok', 2: 'refused/other'}
print('step at export', h[0], '| native code', {0: 'not checked', 1: 'known', 2: 'DIFFERENT'}.get(h[1], h[1]), '| frame hook', h[2], '| submit hooks', h[3:])
c, p = take('calls'), take('pressed')
print('submit calls 1-5: first use', c[:5], 'second use', c[5:10], 'routes', [[i for i in range(32) if r >> i & 1] for r in c[10:15]])
WHY = ['no display', 'no picture size', 'crop not active', 'not live view', 'hooks not ready', 'refused earlier']
print('button: off/1/2/3 pressed', p[:4], '| last reason not to run', {i: [w for b, w in enumerate(WHY) if p[4 + i] >> b & 1] for i in range(1, 4) if p[4 + i]})
while at < len(lines):
    l = lines[at]
    if l.startswith('display='):
        print('\n=====', l[8:]); at += 1
        c = take('commands'); print('display commands', {hex(i): n for i, n in enumerate(c) if n})
        v = take('view'); n = 8
        print(f'frames {v[0]} steady {v[3]} method {["none", "SUBMIT CALL", "QUEUE EDIT", "SUBMIT CALL + QUEUE EDIT"][v[5]]} confirmed step {v[6]}; normal live view {pic(*v[8:12])}')
        for i in range(5):
            if v[12 + i] or v[17 + i]: print(f'  submit call {i + 1}: matched {v[12 + i]}, wrong {v[17 + i]}, route {v[22 + i]}')
        print('  frames without a submit call:', v[27])
        if any(v[28:50]): print('  first difference: submitted', [f'{x:08x}' for x in v[28:39]], '\n                    shown    ', [f'{x:08x}' for x in v[39:50]])
    elif l.startswith('state='):
        s = l[6:]; at += 1; k = take('taken'); c = take('cell'); p = take('packet'); im = take('image'); ca = take('cache'); r = dict(zip(OFF, take('registers')))
        print(f'\n-- {s} (time {k[0]}, key {k[1]:x}, frame {k[2]} ms old, image descriptor {k[3]} ms old)')
        print(f'  frame: type {c[0]} format {lo(c[1])} pitch {hi(c[1])} size {hi(c[2])}x{lo(c[3])} shows', pic(c[3] >> 16 | (c[4] & 0xffff) << 16, c[4] >> 16 | (c[5] & 0xffff) << 16, c[28], c[29]), f'Y {c[6]:08x}')
        print(f'  registers: on {r[0x110]:x} format {r[0x200]:x} size {lo(r[0x204])}x{hi(r[0x204])} pitch {r[0x240]:x}/{r[0x250]:x} place ({lo(r[0x600])},{hi(r[0x600])})', scaler([0, r[0x400], r[0x404], r[0x408]]), f'display {r[0x1100]:x}')
        for a, b in (('packet', p), ('image', im), ('cache', ca)): print(f'  {a}:', ' '.join(f'{x:08x}' for x in b))
        print('  planes:', ' '.join(f'{r[o]:08x}' for o in OFF[3:11]), '| other:', ' '.join(f'{o:x}={r[o]:x}' for o in (0x260, 0x1328, 0x132c, 0x2204, 0x2208, 0x2810)))
    elif l.startswith('trial='):
        n = int(l[6:]); at += 1; v = take('result'); z = v[:]
        print(f'\n** step {n} ({["2.0x", "1.4x", "2.0x + our scaler"][n - 1]}): {z[0]} tries,', ['ran', 'ENDED: no frames', 'ENDED: no ratio'][z[1]])
        print(f'  normal {pic(*z[6:10])}\n  ours   {pic(*z[10:14])} ratio {ratio(z[14])} box scale {z[15] / 4096:.3f} start {sg(z[16]) / 4096:.3f},{sg(z[17]) / 4096:.3f}')
        print(f'  button -> crop ready {z[3] - z[2]} ms -> first enlarged frame {z[4] - z[2] if z[4] else "never"} ms; first boxes {z[-1] - z[2] if z[-1] else "never"} ms')
        print(f'  frames enlarged {z[18]}, plain {z[19]}, longest pause {z[20]} ms; submits {z[21:26]}, queue edits {z[26]}, native answer {z[27]:x}')
        a, b, o = z[28:31]; q = z[31:36]
        if z[0] > 1: print('  longest run:', dict(zip(('enlarged', 'plain', 'pause', 'scaled', 'unscaled', 'other', 'first ms', 'boxes ms'), take('longest'))))
        else: take('longest')
        verdict = 'WE switched the scaler on' if z[36] else 'THE CAMERA SCALES BY ITSELF' if a > 10 * (b + o) and not z[36] else 'camera shows our crop but does NOT scale' if b > a else 'our crop does not reach the registers' if o > a + b else 'mixed'
        print(f'  displayed: scaled {a}, unscaled {b}, other size {o} -> {verdict}; last size {lo(q[0])}x{hi(q[0]) & 0x3fff} {scaler(q)} place ({lo(q[4])},{hi(q[4])}); switched on by us {z[36]}, release waited {z[37]}')
    elif l.startswith('look='):
        w = [int(x, 16) for x in l[5:].split()]; at += 1
        while len(w) < 19: w += [int(x, 16) for x in lines[at].split('=')[1].split()]; at += 1
        print(f'playback look at {w[0]} {"viewfinder" if w[1] else "screen"}: size {lo(w[2])}x{hi(w[2])} place ({lo(w[5])},{hi(w[5])}) scaler {w[3]:x} ratio {w[4]:x} image', ' '.join(f'{x:08x}' for x in w[6:]))
    else:
        if l.startswith(('callers=', 'touch=', 'other_commands=')): print(l)
        elif l.startswith('['): break
        at += 1
