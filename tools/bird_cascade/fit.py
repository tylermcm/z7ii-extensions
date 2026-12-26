"""Fit the two bird AF networks and fine-tune the head on predicted crops."""
import argparse
import json
import math
from pathlib import Path

import numpy as np
import torch
from torch.nn import functional as F

from data import CROP, WIDTH
from model import Detector


def arrays(cache, name, count=None):
    x, y = (np.load(cache / f'{name}-{kind}.npy', mmap_mode='r') for kind in ('x', 'y'))
    return x[:count], y[:count]


def maps(points, visible, shape, stride, device):
    coords = points[..., :2] / stride
    offsets = coords - coords.floor()
    centers = coords.long()
    width, height = shape
    rows, cols = torch.meshgrid(torch.arange(height, device=device), torch.arange(width, device=device), indexing='ij')
    sizes = points[..., 2:]
    radius = (sizes.amin(-1) / (4 * stride)).floor().clamp(1, 3) if sizes.shape[-1] else torch.ones_like(visible, dtype=torch.float32)
    dc = (cols - centers[..., 0, None, None]).square()
    dr = (rows - centers[..., 1, None, None]).square()
    heat = torch.exp(-(dr + dc) / radius[..., None, None])
    heat *= (dr <= radius[..., None, None].square()) & (dc <= radius[..., None, None].square())
    heat *= visible[..., None, None]
    return heat.amax(1), offsets, (sizes / stride).clamp_min(.125).log(), centers


def head_peak_ranking(logits, heat, known):
    logits = logits.flatten(1)
    heat = heat.flatten(1)
    target = heat == 1
    positive = target.any(1)
    empty = known & ~positive
    target_peak = logits.masked_fill(~target, -1e4).amax(1)
    other_peak = logits.masked_fill(heat > 0, -1e4).amax(1)

    # Require the labeled head to beat the best background cell by one logit.
    within = F.softplus(other_peak - target_peak + 1).masked_fill(~positive, 0)
    pairs = positive[:, None] & empty[None, :]
    across = F.softplus(other_peak[None, :] - target_peak[:, None] + 1)
    across = across.masked_fill(~pairs, 0)
    return .5 * (within.sum() / positive.sum().clamp_min(1)
                 + across.sum() / pairs.sum().clamp_min(1))


def loss(output, points, visible, stride, known=None, rank_weight=0., weights=None):
    height, width = output.shape[-2:]
    heat, offsets, geometry, centers = maps(points, visible, (width, height), stride, output.device)
    logits = output[:, 0]
    prob = logits.sigmoid()
    pos = heat == 1
    focal = -F.logsigmoid(logits) * (1 - prob).square() * pos
    focal -= F.logsigmoid(-logits) * prob.square() * (1 - heat).pow(4) * ~pos
    x, y = centers.unbind(-1)
    index = y.clamp(0, height - 1) * width + x.clamp(0, width - 1)
    picked = output[:, 1:].flatten(2).gather(2, index[:, None].expand(-1, output.size(1) - 1, -1)).transpose(1, 2)
    picked = torch.cat((picked[..., :2].sigmoid(), picked[..., 2:]), dim=-1)
    delta = F.smooth_l1_loss(picked, torch.cat((offsets, geometry), -1), reduction='none')
    if known is not None:
        focal = focal * known[:, None, None]
    if weights is not None:
        focal = focal * weights[:, None, None]
        delta = delta * weights[:, None, None]
    result = focal.sum() / pos.sum().clamp_min(1) + .3 * (delta * visible[..., None]).sum() / visible.sum().clamp_min(1)
    if rank_weight:
        result = result + rank_weight * head_peak_ranking(logits, heat, known)
    return result


def train_loss(prediction, labels, stride, head_rank_weight=0.):
    if stride == 8:
        boxes = labels[:, :-3].reshape(len(labels), -1, 4)
        sizes = boxes[..., 2:] - boxes[..., :2]
        points = torch.cat(((boxes[..., :2] + boxes[..., 2:]) / 2, sizes), -1)
        body = loss(prediction[:, :5], points, sizes.amin(-1) > 0, stride)
        hints = labels[:, None, -3:]
        known = hints[:, 0, 2] > 0
        return body + .65 * loss(prediction[:, 5:8], hints[..., :2], known[:, None], stride, known)
    point = labels[:, None, :3]
    head = loss(prediction[:, :4], point, point[..., 2] > 0, stride, labels[:, 2] >= 0, head_rank_weight)
    weak = labels[:, None, 3:5]
    visible = weak[..., 0] >= 0
    target, _, _, _ = maps(weak, visible, (CROP // 4, CROP // 4), stride, prediction.device)
    logits = prediction[:, 4]
    pos = target == 1
    score = logits.sigmoid()
    focal = -F.logsigmoid(logits) * (1 - score).square() * pos
    focal -= F.logsigmoid(-logits) * score.square() * (1 - target).pow(4) * ~pos
    weak_known = visible[:, 0] | (labels[:, 2] == 0)
    return head + .5 * (focal * weak_known[:, None, None]).sum() / pos.sum().clamp_min(1)


def train(model, main, extra, epochs, device, stride, lr=.002, *, head_rank_weight=0.):
    torch.manual_seed(67)
    rng = np.random.default_rng(67)
    model = model.to(device, memory_format=torch.channels_last)
    optimizer = torch.optim.AdamW(model.parameters(), lr=lr, weight_decay=.001)
    main_batch = 64 if stride == 8 else 96
    steps = math.ceil(len(main[0]) / main_batch)
    scheduler = torch.optim.lr_scheduler.OneCycleLR(optimizer, lr, epochs * steps, pct_start=.12)
    for epoch in range(epochs):
        model.train()
        total = 0.
        order = rng.permutation(len(main[0]))
        for step, ids in enumerate(np.array_split(order, steps)):
            data = [(main, ids), *((pair, rng.integers(len(pair[0]), size=count)) for pair, count in extra)]
            x = np.concatenate([pixels[i] for (pixels, _), i in data])
            labels = []
            for (_, values), selected in data:
                batch = values[selected].astype(np.float32)
                if stride == 8 and batch.ndim == 3:
                    batch = np.pad(batch.reshape(len(batch), -1), ((0, 0), (0, 3)))
                labels.append(batch)
            y = np.concatenate(labels)
            if step % 2:
                x = x[:, [1, 0, 3, 2, 4], :, ::-1].copy()
                if stride == 8:
                    boxes = y[:, :-3].reshape(len(y), -1, 4)
                    boxes[..., [0, 2]] = WIDTH - boxes[..., [2, 0]]
                    y[:, -3] = WIDTH - 1 - y[:, -3]
                else:
                    y[:, 0] = CROP - 1 - y[:, 0]
                    y[:, 3] = np.where(y[:, 3] >= 0, CROP - 1 - y[:, 3], -1)
            image = torch.from_numpy(x).to(device).float().div_(512)
            image[:, :4].mul_(rng.uniform(.72, 1.18)).add_(rng.uniform(-.16, .16)).clamp_(-1, 1)
            image = image.contiguous(memory_format=torch.channels_last)
            points = torch.from_numpy(y).to(device)
            optimizer.zero_grad(set_to_none=True)
            with torch.autocast('cuda', torch.bfloat16, enabled=device.type == 'cuda'):
                prediction = model(image).float()
            error = train_loss(prediction, points, stride, head_rank_weight)
            error.backward()
            torch.nn.utils.clip_grad_norm_(model.parameters(), 10.)
            optimizer.step()
            scheduler.step()
            total += error.detach()
            if not epoch and (step + 1) % 400 == 0:
                print(f'step {step + 1}/{steps} loss {float(total / (step + 1)):.4f}', flush=True)
        mean = float(total / steps)
        assert math.isfinite(mean)
        print(f'epoch {epoch + 1}/{epochs} loss {mean:.4f}', flush=True)
    return model.cpu().eval()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('stage', choices=['body', 'head', 'refine'])
    parser.add_argument('cache', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--epochs', type=int, default=8)
    parser.add_argument('--predicted-video', action='store_true')
    parser.add_argument('--start-head', default='head.pt')
    parser.add_argument('--supplement', action='store_true', help='Fine-tune v69 on MBAOD with replay')
    parser.add_argument('--include-sandpiper', action='store_true', help='Also use the optional sandpiper samples')
    parser.add_argument('--hard-negatives', action='store_true', help='Refine the local model with mined MBAOD crops')
    parser.add_argument('--head-rank-weight', type=float, default=0.,
                        help='Weight for local hard-negative peak ranking during refinement')
    args = parser.parse_args()
    if args.supplement and args.stage == 'head':
        parser.error('--supplement requires body or refine')
    if args.include_sandpiper and not args.supplement:
        parser.error('--include-sandpiper requires --supplement')
    if args.hard_negatives and (args.stage != 'refine' or args.supplement):
        parser.error('--hard-negatives requires refine with a local checkpoint in --start-head')
    if not math.isfinite(args.head_rank_weight) or args.head_rank_weight < 0:
        parser.error('--head-rank-weight must be finite and non-negative')
    if args.head_rank_weight and args.stage != 'refine':
        parser.error('--head-rank-weight requires refine')
    args.output.mkdir(parents=True, exist_ok=True)
    torch.set_num_threads(2)
    torch.backends.cudnn.allow_tf32 = True
    device = torch.device('cuda' if torch.cuda.is_available() else 'cpu')
    head = args.stage != 'body'
    torch.manual_seed(67)
    net = Detector(head)
    metadata = {}
    if args.hard_negatives:
        net.load_state_dict(torch.load(args.output / args.start_head, weights_only=True))
        mined = arrays(args.cache, 'predicted-mbaod-hard')
        empty = mined[1][:, 2] == 0
        mixed = (arrays(args.cache, 'predicted-head'), [
            (arrays(args.cache, 'cub-head'), 64), (arrays(args.cache, 'predicted-video'), 40),
            (tuple(a[empty] for a in mined), 40), (tuple(a[~empty] for a in mined), 16)])
        metadata['mbaod_hard_negatives'] = int(empty.sum())
    elif args.supplement and args.stage == 'body':
        net.load_state_dict(torch.load(args.output / 'v69-body.pt', weights_only=True))
        mixed = (arrays(args.cache, 'mbaod-body'), [
            (arrays(args.cache, 'gbdd-sample'), 32), (arrays(args.cache, 'cub-body'), 32),
            (arrays(args.cache, 'fbd-body'), 32)])
    elif args.supplement and args.stage == 'refine':
        net.load_state_dict(torch.load(args.output / args.start_head, weights_only=True))
        mixed = (arrays(args.cache, 'predicted-head'), [
            (arrays(args.cache, 'cub-head'), 40), (arrays(args.cache, 'fbd-head'), 28),
            (arrays(args.cache, 'predicted-video'), 24), (arrays(args.cache, 'predicted-mbaod'), 24)])
    elif not head:
        metadata = json.loads((args.cache / 'gbdd.json').read_bytes())
        gbdd = arrays(args.cache, 'gbdd', metadata['rows'])
        mixed = (gbdd, [(arrays(args.cache, 'cub-body'), 24), (arrays(args.cache, 'fbd-body'), 40)])
    else:
        mixed = (arrays(args.cache, 'cub-head'), [(arrays(args.cache, 'fbd-head'), 48)])
        if args.stage == 'refine':
            net.load_state_dict(torch.load(args.output / args.start_head, weights_only=True))
            mixed[1].append((arrays(args.cache, 'predicted-head'), 48 if args.predicted_video else 60))
            if args.predicted_video:
                mixed[1].append((arrays(args.cache, 'predicted-video'), 48))
    if args.supplement:
        if args.include_sandpiper:
            mixed[1].append((arrays(args.cache, 'sandpiper-head' if head else 'sandpiper-body'), 3 if head else 2))
        metadata['include_sandpiper'] = args.include_sandpiper
    print(args.stage, device, 'primary', len(mixed[0][0]), 'extras', [len(pair[0]) for pair, _ in mixed[1]],
          'parameters', sum(p.numel() for p in net.parameters()), flush=True)
    if args.hard_negatives:
        lr = .00055
    elif args.supplement:
        lr = .00035 if head else .00065
    else:
        lr = .00055 if args.stage == 'refine' else .002
    trained = train(net, *mixed, args.epochs, device, 4 if head else 8, lr,
                    head_rank_weight=args.head_rank_weight)
    torch.save({key: value.contiguous() for key, value in trained.state_dict().items()}, args.output / f'{args.stage}.pt')
    metadata.update(primary=len(mixed[0][0]), extras=[len(pair[0]) for pair, _ in mixed[1]], epochs=args.epochs)
    if args.head_rank_weight:
        metadata['head_rank_weight'] = args.head_rank_weight
    (args.output / f'{args.stage}-data.json').write_text(json.dumps(metadata, indent=2) + '\n', encoding='ascii')


if __name__ == '__main__':
    main()
