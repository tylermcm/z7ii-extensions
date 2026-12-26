"""Shared stride-four head and distant-bird network with a stride-eight body output."""

import argparse
import hashlib
import json
import math
from pathlib import Path

import numpy as np
import torch
from torch import nn

from data import HEIGHT, WIDTH
from export import export
from fit import loss
from model import Detector, enable_qat, quantized_conv, up
from train_joint import augment, load


class FineDetector(Detector):
    def __init__(self):
        super().__init__(True)
        self.points = nn.Conv2d(12, 8, 1)
        self.body = nn.Conv2d(16, 5, 1)
        nn.init.constant_(self.body.bias[0], -4.6)

    def initialize(self, path):
        state = torch.load(path, weights_only=True, map_location='cpu')
        for name in ('points.weight', 'points.bias'):
            self.state_dict()[name][:5].copy_(state.pop(name))
        self.load_state_dict(state, strict=False)

    def forward(self, image):
        fine = self.fine(self.stem(image))
        mid = self.mid(fine)
        deep = self.context(self.deep(mid))
        mid = mid + up(self.project_mid(deep))
        if self.qat:
            mid = mid.clamp_max(8191/512)
        fine = fine + up(self.project_fine(mid))
        if self.qat:
            return quantized_conv(fine.clamp_max(8191/512), self.points), quantized_conv(mid, self.body)
        return self.points(fine), self.body(mid)


def objective(fine, body, labels, weights):
    boxes = labels[:, :-3].reshape(len(labels), -1, 4)
    sizes = boxes[..., 2:]-boxes[..., :2]
    centers = (boxes[..., 2:]+boxes[..., :2])/2
    valid = (sizes > 0).all(-1) & (centers >= 0).all(-1)
    valid &= (centers[..., 0] < WIDTH) & (centers[..., 1] < HEIGHT)
    body_loss = loss(body, torch.cat((centers, sizes), -1), valid, 8)
    heads = labels[:, None, -3:]
    visible = (heads[..., 2] > 0) & (heads[..., :2] >= 0).all(-1)
    visible &= (heads[..., 0] < WIDTH) & (heads[..., 1] < HEIGHT)
    known = visible[:, 0] | ~valid.any(1)
    head_loss = loss(fine[:, :4], heads, visible, 4, known, weights=weights)
    # The fourth distant-bird channel learns side length as auxiliary supervision.
    side = sizes.amax(-1)
    tiny = torch.cat((centers, side[..., None]), -1)
    small_loss = loss(fine[:, 4:], tiny, valid & (side <= 28), 4, torch.ones_like(known), .18)
    return head_loss + .75*small_loss + .45*body_loss


def sources(data):
    samples = {}
    for name in ('cub', 'video', 'aerial', 'gbdd'):
        x, y = load(data, name+'-train')
        y = y.copy()
        weights = np.ones(len(y), np.float32)
        teacher_path = data/f'{name}-teacher.npy'
        if name in ('aerial', 'gbdd') and teacher_path.is_file():
            teacher = np.load(teacher_path)
            guided = teacher[:, 3] > 0
            y[guided, -3:] = teacher[guided, :3]
            weights[guided] = teacher[guided, 3]
            weights[teacher[:, 3] < 0] = 1.6
        samples[name] = x, y, weights
    return samples


def fit(data, out, initial, epochs, qat_epochs):
    rng = np.random.default_rng(72145)
    torch.manual_seed(72145)
    torch.set_num_threads(4)
    model = FineDetector()
    if initial is not None:
        model.initialize(initial)
    model.to('cuda', memory_format=torch.channels_last)
    samples = sources(data)
    out.mkdir(parents=True, exist_ok=True)
    cub = samples.pop('cub')
    steps = math.ceil(len(cub[0])/48)
    for qat, count, lr in ((False, epochs, .0025), (True, qat_epochs, .00032)):
        model.train(not qat)
        if qat:
            enable_qat(model)
        opt = torch.optim.AdamW(model.parameters(), lr=lr, weight_decay=.001)
        sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, count*steps, eta_min=lr*.08)
        for epoch in range(count):
            total = torch.zeros((), device='cuda')
            for step, ids in enumerate(np.array_split(rng.permutation(len(cub[0])), steps), start=1):
                groups = [(cub, ids)]
                for name, n in (('video', 36), ('aerial', 28), ('gbdd', 16)):
                    sample = samples[name]
                    groups.append((sample, rng.integers(len(sample[0]), size=n)))
                x, y, weights = (np.concatenate([s[k][i] for s, i in groups]) for k in range(3))
                image, labels = augment(x, y, 'cuda', rng, stride=4)
                opt.zero_grad(set_to_none=True)
                with torch.autocast('cuda', torch.bfloat16, enabled=not qat):
                    fine, body = model(image)
                err = objective(fine.float(), body.float(), labels, torch.from_numpy(weights).cuda())
                err.backward()
                torch.nn.utils.clip_grad_norm_(model.parameters(), 10.)
                opt.step()
                sched.step()
                total += err.detach()
                if epoch == 0 and step % 50 == 0:
                    print(f'qat={qat} step={step}/{steps} loss={float(total/step):.4f}', flush=True)
            mean = float(total/steps)
            if not math.isfinite(mean):
                raise ValueError('Non-finite loss')
            print(f'qat={qat} epoch={epoch+1}/{count} loss={mean:.4f}', flush=True)
            temp = out/'joint.tmp'
            torch.save(model.state_dict(), temp)
            temp.replace(out/'joint.pt')
    emit(model.cpu().eval(), out)


def emit(model, out):
    payload = bytearray()
    positions = [6144]*3 + [1536]*2 + [384]*9 + [1536, 6144, 1536]
    with (out/'bird_joint_weights.h').open('w', encoding='ascii', newline='\n') as dst:
        dst.write('/* SPDX-License-Identifier: MIT */\n/* Generated by tools/bird_cascade/train_fine.py. */\n')
        dst.write('#define BIRD_JOINT_FINE 1\n')
        stats = export(model, dst, 'body', payload, prefix='bird_joint', positions=positions,
                       extra_outputs=(model.body,))
    (out/'joint-q16.bin').write_bytes(payload)
    stats['payload_sha256'] = hashlib.sha256(payload).hexdigest()
    (out/'network.json').write_text(json.dumps(stats, indent=2)+'\n', encoding='ascii')
    print(stats, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('data', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('initial', type=Path, nargs='?')
    parser.add_argument('--epochs', type=int, default=12)
    parser.add_argument('--qat-epochs', type=int, default=3)
    args = parser.parse_args()
    fit(args.data, args.out, args.initial, args.epochs, args.qat_epochs)
