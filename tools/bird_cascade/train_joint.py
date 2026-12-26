"""Train and export the shared, full-frame bird body and head detector."""

import argparse
import hashlib
import json
import math
from pathlib import Path

import numpy as np
import torch
from torch.nn import functional as F

from data import HEIGHT, WIDTH
from export import export
from fit import loss
from model import Detector, enable_qat


def load(data, source):
    n = int((data/f'{source}-count.txt').read_text())
    return tuple(np.load(data/f'{source}-{kind}.npy', mmap_mode='r')[:n] for kind in ('x', 'y'))


def features(pixels, stride=8):
    n, h, w = pixels.shape
    side = stride//2
    cells = pixels.reshape(n, h//stride, 2, side, w//stride, 2, side)
    means = cells.sum((3, 6)).permute(0, 2, 4, 1, 3).reshape(n, 4, h//stride, w//stride)
    span = cells.amax((2, 3, 5, 6)) - cells.amin((2, 3, 5, 6))
    return torch.cat((torch.floor(means*(4/side**2))-512, 4*span[:, None]), dim=1)/512


def augment(pixels, labels, device, rng, stride=8):
    image = torch.from_numpy(pixels).to(device, dtype=torch.float32)
    if rng.random() < .5:
        image = image.flip((-1,))
        boxes = labels[:, :-3].reshape(len(labels), -1, 4)
        boxes[..., [0, 2]] = WIDTH-1-boxes[..., [2, 0]]
        labels[:, -3] = WIDTH-1-labels[:, -3]
    image = image/255
    shape = (len(image), 1, 1)
    gamma = torch.empty(shape, device=device).uniform_(.66, 1.55)
    image = image.clamp_min(1e-5).pow(gamma)
    mean = image.mean((1, 2), keepdim=True)
    image = (image-mean)*torch.empty(shape, device=device).uniform_(.65, 1.4) + mean
    image += torch.empty(shape, device=device).uniform_(-.16, .16)
    if rng.random() < .3:
        blurred = F.avg_pool2d(image[:, None], 3, 1, 1, count_include_pad=False)[:, 0]
        image = .75*blurred + .25*image
    noise = torch.empty(shape, device=device).uniform_(0, 4)
    pixels = (image*255 + noise*torch.randn_like(image)).round().clamp_(0, 255)
    return features(pixels, stride).contiguous(memory_format=torch.channels_last), torch.from_numpy(labels).to(device)


def training_loss(output, labels):
    boxes = labels[:, :-3].reshape(len(labels), -1, 4)
    size = boxes[..., 2:] - boxes[..., :2]
    center = (boxes[..., :2] + boxes[..., 2:])/2
    valid = (size > 0).all(-1)
    valid &= (center >= 0).all(-1) & (center < center.new_tensor([WIDTH, HEIGHT])).all(-1)
    body = loss(output[:, :5], torch.cat((center, size), dim=-1), valid, 8)
    heads = labels[:, None, -3:]
    visible = (heads[..., 2] > 0) & (heads[..., :2] >= 0).all(-1)
    visible &= (heads[..., :2] < center.new_tensor([WIDTH, HEIGHT])).all(-1)
    # Body-only positives cannot supervise the head background. Confirmed empty scenes can.
    known = visible[:, 0] | ~valid.any(1)
    head = loss(output[:, 5:9], heads, visible, 8, known, rank_weight=.08)
    # Distant birds can be smaller than two cells. Their body center is the target.
    small = valid & (size.amax(-1) <= 24)
    distant = loss(output[:, 9:], center, small, 8, torch.ones_like(known), rank_weight=.08)
    return body + head + .65*distant


def initialize(model, path, device):
    state = torch.load(path, map_location=device, weights_only=True)
    channels = state['points.weight'].shape[0]
    if channels < model.points.out_channels:
        # Preserve the body outputs and any head outputs already trained.
        current = model.state_dict()
        for key in ('points.weight', 'points.bias'):
            current[key][:channels].copy_(state[key])
            state[key] = current[key]
        if channels == 8:
            state['points.weight'][8].zero_()
            state['points.bias'][8] = math.log(16/8)
    model.load_state_dict(state)


def fit(data, out, epochs, qat_epochs, batch, warm_start=None):
    torch.manual_seed(72144)
    rng = np.random.default_rng(72144)
    device = torch.device('cuda')
    torch.set_num_threads(4)
    model = Detector(False, joint=True).to(device, memory_format=torch.channels_last)
    if warm_start:
        initialize(model, warm_start, device)
    data = [load(data, f'{name}-train') for name in ('cub', 'aerial', 'gbdd', 'video')]
    main, *extra = data
    steps = math.ceil(len(main[0])/(batch*2//5))
    sample_counts = (batch//5, batch//6, batch//4)
    out.mkdir(parents=True, exist_ok=True)
    for qat, count, lr in ((False, epochs, .001 if warm_start else .002), (True, qat_epochs, .00035)):
        if count == 0:
            continue
        if qat:
            model.eval()
            enable_qat(model)
        else:
            model.train()
        opt = torch.optim.AdamW(model.parameters(), lr=lr, weight_decay=.001)
        sched = torch.optim.lr_scheduler.CosineAnnealingLR(opt, count*steps, eta_min=lr*.08)
        for epoch in range(count):
            total = torch.zeros((), device=device)
            for step, ids in enumerate(np.array_split(rng.permutation(len(main[0])), steps), start=1):
                groups = [(main, ids)]
                for source, n in zip(extra, sample_counts, strict=True):
                    groups.append((source, rng.integers(len(source[0]), size=n)))
                raw, labels = (np.concatenate([pair[k][selected] for pair, selected in groups]) for k in (0, 1))
                image, target = augment(raw, labels, device, rng)
                opt.zero_grad(set_to_none=True)
                with torch.autocast('cuda', torch.bfloat16, enabled=not qat):
                    result = model(image).float()
                err = training_loss(result, target)
                err.backward()
                torch.nn.utils.clip_grad_norm_(model.parameters(), 10.)
                opt.step()
                sched.step()
                total += err.detach()
                if epoch == 0 and step % 50 == 0:
                    print(f'qat={qat} step={step}/{steps} loss={float(total/step):.4f}', flush=True)
            mean = float(total/steps)
            if not math.isfinite(mean):
                raise ValueError(f'Non-finite loss at epoch {epoch+1}: {mean}')
            print(f'qat={qat} epoch={epoch+1}/{count} loss={mean:.4f}', flush=True)
            temp = out/'joint.tmp'
            torch.save(model.state_dict(), temp)
            temp.replace(out/'joint.pt')
    emit(out)


def emit(out):
    model = Detector(False, joint=True).eval()
    model.load_state_dict(torch.load(out/'joint.pt', weights_only=True, map_location='cpu'))
    payload = bytearray()
    with (out/'bird_joint_weights.h').open('w', encoding='ascii', newline='\n') as dst:
        dst.write('/* SPDX-License-Identifier: MIT */\n/* Generated by tools/bird_cascade/train_joint.py. */\n')
        stats = export(model, dst, 'body', payload, prefix='bird_joint')
    (out/'joint-q16.bin').write_bytes(payload)
    stats['payload_sha256'] = hashlib.sha256(payload).hexdigest()
    (out/'network.json').write_text(json.dumps(stats, indent=2)+'\n', encoding='ascii')
    print(stats, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('data', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--epochs', type=int, default=10)
    parser.add_argument('--qat-epochs', type=int, default=3)
    parser.add_argument('--batch', type=int, default=128)
    parser.add_argument('--warm-start', type=Path)
    args = parser.parse_args()
    fit(args.data, args.out, args.epochs, args.qat_epochs, args.batch, args.warm_start)
