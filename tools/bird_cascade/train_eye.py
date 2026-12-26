"""Train a local eye heatmap and export it for the bird AF fixed-point kernels."""

import argparse
from collections import defaultdict
import ctypes as C
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile
from contextlib import ExitStack

import cv2
import numpy as np
import torch
from torch import nn

from data import cub_index, gray, landmark, on_canvas
from export import export
from model import block, conv, enable_qat, quantized_conv

ROOT = Path(__file__).resolve().parents[2]
PLUGIN = ROOT / 'extensions/plugins/bird_af'
CORE = ROOT / 'extensions/sdk/core'
GRID = 16
SIZE = 2 * GRID
SEED = 72140


class EyeNet(nn.Module):
    def __init__(self):
        super().__init__()
        self.layers = nn.Sequential(conv(4, 8), *(block(8, 8) for _ in range(4)))
        self.points = nn.Conv2d(8, 1, 1)
        self.qat = False
        nn.init.constant_(self.points.bias, -3.)

    def forward(self, pixels):
        output = self.layers(nn.functional.pixel_unshuffle(pixels, 2))
        return (quantized_conv(output, self.points) if self.qat else self.points(output))[:, 0]


def unpack_dll(cleanup, path, source, includes, extra=()):
    subprocess.run(['clang', '-O3', '-shared', *[f'-I{d}' for d in includes], *extra,
                    str(source), '-o', str(path)], check=True)
    lib = C.CDLL(str(path))
    if hasattr(C, 'windll'):
        import _ctypes
        cleanup.callback(_ctypes.FreeLibrary, lib._handle)
    return lib


def build_detector(cleanup, path, joint=None):
    name = 'replay.c' if joint is None else 'replay_joint.c'
    includes = [PLUGIN] if joint is None else [joint, PLUGIN, CORE]
    lib = unpack_dll(cleanup, path, Path(__file__).with_name(name), includes)
    detect = lib.bird_replay_detect
    detect.argtypes = [C.c_void_p]*3
    detect.restype = None
    return detect


def axis(center, size, extent):
    left = int(np.clip(center-size//2, 0, extent-size))
    return left + ((2*np.arange(SIZE)+1)*size >> 6)


def crop(frame, head):
    x, y, side = head
    size = min(52, max(20, side+8))
    xs, ys = axis(x, size, 384), axis(y, size, 256)
    return frame[np.ix_(ys, xs)], xs[1::2], ys[1::2]


def camera_frame(path, key, eyes, head=()):
    im = gray(path)
    if im is None:
        raise ValueError(f'Cannot decode {path}')
    if key is None:
        frame, _, truth = on_canvas(im, [], eyes)
    else:
        h, w = im.shape
        scale = min(384/w, 256/h)
        dw, dh = round(w*scale), round(h*scale)
        left, top = (384-dw)//2, (256-dh)//2
        image = cv2.resize(im, (dw, dh), interpolation=cv2.INTER_AREA)
        frame = cv2.copyMakeBorder(image, top, 256-dh-top, left, 384-dw-left,
                                   cv2.BORDER_REPLICATE if key % 3 else cv2.BORDER_CONSTANT,
                                   value=int(image.mean()))
        pts = np.asarray([*eyes, *head], np.float32).reshape(-1, 2)*[dw/w, dh/h]+[left, top]
        return frame, pts[:len(eyes)], landmark(pts[len(eyes):])
    return frame, truth, landmark([])


def read_eyes(cub):
    eyes = defaultdict(list)
    for line in (cub/'parts/part_locs.txt').read_text().splitlines():
        i, part, x, y, visible = line.split()
        if part in ('7', '11') and visible == '1':
            eyes[int(i)].append((float(x)-1, float(y)-1))
    return eyes


def pack_rows(rows):
    raw, xs, ys, eyes, heads = zip(*rows, strict=True)
    eyes = [np.pad(p, ((0, 2-len(p)), (0, 0)), constant_values=-1000) for p in eyes]
    return dict(raw=np.stack(raw), xs=np.stack(xs), ys=np.stack(ys),
                eyes=np.stack(eyes).astype(np.float32), head=np.asarray(heads))


def prepare(cub, out, joint=None):
    eyes = read_eyes(cub)
    rng = np.random.default_rng(SEED)
    train = [row for row in cub_index(cub) if row[-1]]
    if joint is None:
        rng.shuffle(train)
    train_rows, calib_rows = [], []
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp, ExitStack() as cleanup:
        detect = build_detector(cleanup, Path(tmp)/'detector.dll', joint)
        roi = (C.c_uint*4)(0, 0, 384, 256)

        def prediction(frame):
            pick = (C.c_int*4)()
            detect(frame.ctypes.data, pick, roi)
            minimum = 8 if joint is not None else 0
            return (pick[0], pick[1], int(np.clip(pick[2], 8, 44))) if pick[2] > minimum else None

        def add(rows, frame, head, truth):
            if head is not None:
                rows.append((*crop(frame, head), truth[:2], head))

        for i, (key, path, _, head_points, _) in enumerate(train):
            frame, truth, anchor = camera_frame(path, key, eyes[key], head_points)
            pick = prediction(frame)
            if (i < 1100 if joint is None else i % 7 == 0):
                add(calib_rows, frame, pick, truth)
            else:
                add(train_rows, frame, pick, truth)
                if anchor[2] > 0 and len(truth):
                    side = int(np.clip(anchor[2]*rng.uniform(.80, 1.25), 8, 44))
                    for jitter in rng.normal(0, side*.16+1, size=(2, 2)):
                        x, y = np.clip(np.rint(anchor[:2]+jitter), (0, 0), (383, 255)).astype(int)
                        add(train_rows, frame, (x, y, side), truth)
            if (i+1)%1500 == 0:
                print('prepared', i+1, len(train_rows), len(calib_rows), flush=True)

    for name, rows in [('train', train_rows), ('calibration', calib_rows)]:
        np.savez(out/f'{name}.npz', **pack_rows(rows))
        print(name, len(rows), flush=True)


def load_data(path):
    with np.load(path) as rows:
        return dict(rows)


def distances(data):
    xx = data['xs'][:, None, :, None]
    yy = data['ys'][:, :, None, None]
    eye = data['eyes']
    return ((xx-eye[:, None, None, :, 0])**2 +
            (yy-eye[:, None, None, :, 1])**2).min(axis=-1)


def report(data, points, scores, gate):
    truth = data['eyes']
    base = np.linalg.norm(data['head'][:, None, :2]-truth, axis=2).min(axis=1)
    eye = np.linalg.norm(points[:, None]-truth, axis=2).min(axis=1)
    visible = truth[:, 0, 0] >= 0
    used = scores >= gate
    error = np.where(used, eye, base)
    gain = visible & (base > 3) & (error <= 3)
    loss = visible & (base <= 3) & (error > 3)
    return dict(frames=len(error), visible=int(visible.sum()), replaced=int((visible & used).sum()),
                controls=int((~visible).sum()), control_replaced=int((~visible & used).sum()),
                head3=int((visible & (base<=3)).sum()), result3=int((visible & (error<=3)).sum()),
                head5=int((visible & (base<=5)).sum()), result5=int((visible & (error<=5)).sum()),
                gain=int(gain.sum()), loss=int(loss.sum()), wrong=int((visible & used & (eye>3)).sum()),
                head_median=float(np.median(base[visible])), median=float(np.median(error[visible])))


def points_from_grid(data, index):
    i = np.arange(len(index))
    y, x = np.divmod(index, GRID)
    return np.stack((data['xs'][i, x], data['ys'][i, y]), axis=1)


def choose_gate(data, points, scores):
    options = [int(scores.max())+1, *np.unique(np.quantile(scores, np.linspace(0, 1, 81)).astype(int))]
    reports = [(g, report(data, points, scores, g)) for g in options]
    # Prefer gains over changing an already correct point. Use the higher
    # threshold when equal numbers of gains/losses support both candidates.
    return max(reports, key=lambda pair: (pair[1]['gain']-2*pair[1]['loss'],
                                         pair[1]['result5'], -pair[1]['wrong'], pair[0]))


def logits(model, raw, device):
    with torch.no_grad():
        model.eval()
        return torch.cat([model((x.to(device).float()[:, None]-128)/128).cpu()
                          for x in torch.from_numpy(raw).split(256)]).numpy()


def fit(out, epochs, qat_epochs=0, initial=None):
    torch.manual_seed(SEED)
    torch.set_num_threads(4)
    device = torch.device('cuda' if torch.cuda.is_available() else 'cpu')
    net = EyeNet().to(device)
    if initial is not None:
        net.load_state_dict(torch.load(initial, weights_only=True, map_location=device))
    train, val = [load_data(out/f'{name}.npz') for name in ('train', 'calibration')]
    raw = torch.from_numpy(train['raw']).to(device)
    d2 = distances(train)
    target = torch.from_numpy(np.exp(-d2/3.0).astype(np.float32)).to(device)
    opt = torch.optim.AdamW(net.parameters(), lr=.004)
    sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, max(1, epochs))
    best = None
    for epoch in range(epochs+qat_epochs):
        qat = epoch >= epochs
        if qat and epoch == epochs:
            if best is not None:
                net.load_state_dict(torch.load(out/'eye.pt', weights_only=True, map_location=device))
                best = None
            enable_qat(net)
            opt = torch.optim.AdamW(net.parameters(), lr=.0006)
            sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, qat_epochs)
        net.train(not qat)
        for idx in torch.randperm(len(raw), device=device).split(192):
            x = (raw[idx].float()[:, None]-128)/128
            y = target[idx]
            if bool(np.random.default_rng(SEED+epoch+int(idx[0])).integers(2)):
                x, y = x.flip((-1,)), y.flip((-1,))
            x = x*torch.empty(len(idx), 1, 1, 1, device=device).uniform_(.65, 1.35)
            x += torch.empty(len(idx), 1, 1, 1, device=device).uniform_(-.22, .22)
            if qat:
                x = (x*128).round().clamp(-128, 127)/128
            pred = net(x.clamp(-1, 1))
            if qat_epochs:
                positive = y == y.amax((1, 2), keepdim=True)
                positive &= y > .1
                score = pred.sigmoid()
                focal = -nn.functional.logsigmoid(pred)*(1-score).square()*positive
                focal -= nn.functional.logsigmoid(-pred)*score.square()*(1-y).pow(4)*~positive
                loss = focal.sum()/positive.sum().clamp_min(1)
            else:
                loss = nn.functional.binary_cross_entropy_with_logits(pred, y, weight=1+14*y)
            opt.zero_grad(set_to_none=True)
            loss.backward()
            opt.step()
        sched.step()
        if (epoch+1)%4 == 0 or epoch+1 in (epochs, epochs+qat_epochs):
            maps = logits(net, val['raw'], device).reshape(len(val['raw']), -1)
            index = maps.argmax(axis=1)
            pts = points_from_grid(val, index)
            scores = np.rint(512*maps.max(axis=1)).astype(np.int32)
            gate, m = choose_gate(val, pts, scores)
            key = (m['gain']-2*m['loss'], m['result5'], -m['wrong'])
            print(epoch+1, round(float(loss.detach()), 4), gate, m, flush=True)
            if best is None or key > best:
                best = key
                torch.save(net.state_dict(), out/'eye.pt')
    net.load_state_dict(torch.load(out/'eye.pt', weights_only=True, map_location=device))
    net.cpu().eval()
    payload = bytearray()
    with (out/'bird_eye_weights.h').open('w', encoding='ascii') as stream:
        stream.write('/* SPDX-License-Identifier: MIT */\n/* Generated by tools/bird_cascade/train_eye.py. */\n')
        info = export(net, stream, 'body', payload, prefix='bird_eye', positions=[GRID*GRID]*10)
    info['sha256'] = hashlib.sha256(payload).hexdigest()
    (out/'network.json').write_text(json.dumps(info, indent=2)+'\n')
    print(info, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='action', required=True)
    prep = sub.add_parser('prepare')
    prep.add_argument('cub', type=Path)
    prep.add_argument('output', type=Path)
    prep.add_argument('--joint', type=Path, help='Directory with the calibrated joint detector header')
    training = sub.add_parser('fit')
    training.add_argument('output', type=Path)
    training.add_argument('--epochs', type=int, default=32)
    training.add_argument('--qat-epochs', type=int, default=0)
    training.add_argument('--initial', type=Path)
    args = parser.parse_args()
    if args.action == 'prepare':
        prepare(args.cub.resolve(), args.output, args.joint)
    else:
        fit(args.output, args.epochs, args.qat_epochs, args.initial)


if __name__ == '__main__':
    main()
