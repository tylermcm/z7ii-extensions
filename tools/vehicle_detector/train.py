"""Train the Z72 full-frame car detector with the bird AF body network."""
import argparse
import json
import math
from pathlib import Path
import sys

import numpy as np
import torch
from torch.nn import functional as F

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'bird_cascade'))
from data import HEIGHT, WIDTH
from fit import Detector, loss


def load(cache, name, kind, stats):
    return np.load(cache / f'{name}-{kind}.npy', mmap_mode='r')[:stats[name]['rows']]


def decode(peaks, cells):
    """Decode the highest-scoring cell into a center and a clipped xyxy box."""
    origins = np.stack((cells % (WIDTH // 8), cells // (WIDTH // 8)), axis=-1)
    centers = (origins + 1 / (1 + np.exp(-np.clip(peaks[:, 1:3], -16, 16)))) * 8
    extent = np.exp(np.clip(peaks[:, 3:5], -3, 4.2)) * 8
    xyxy = np.concatenate((centers - extent / 2, centers + extent / 2), axis=1)
    return peaks[:, 0], centers, np.clip(xyxy, 0, [WIDTH, HEIGHT, WIDTH, HEIGHT])


def metric(result, targets, gate):
    scores, centers, boxes = result
    accepted = scores >= gate
    area = np.prod(targets[:, 2:] - targets[:, :2], axis=1)
    positive = area > 0
    inside = ((centers >= targets[:, :2]) & (centers < targets[:, 2:])).all(1)
    intersection = np.minimum(boxes[:, 2:], targets[:, 2:]) - np.maximum(boxes[:, :2], targets[:, :2])
    intersection = np.prod(intersection.clip(min=0), axis=1)
    iou = intersection / np.maximum(np.prod(boxes[:, 2:] - boxes[:, :2], axis=1) + area - intersection, 1)
    return dict(positive=int(positive.sum()), negative=int((~positive).sum()),
                accepted_positive=int((accepted & positive).sum()),
                center_hit=int((accepted & positive & inside).sum()),
                iou50=int((accepted & positive & (iou >= .50)).sum()),
                top1_center_inside=int((positive & inside).sum()),
                top1_iou50=int((positive & (iou >= .50)).sum()),
                median_top1_iou=round(float(np.median(iou[positive])), 4) if positive.any() else None,
                false_positive=int((accepted & ~positive).sum()))


def threshold(negative_scores, rate=.01):
    allowed = int(len(negative_scores) * rate)
    cutoff = np.sort(negative_scores)[-allowed - 1]
    return cutoff + 1 if np.issubdtype(negative_scores.dtype, np.integer) else np.nextafter(cutoff, np.float32(np.inf))


@torch.inference_mode()
def predict(model, images, device):
    results, cells = [], []
    for start in range(0, len(images), 256):
        x = to_input(images[start:start+256].copy(), device)
        output = model(x)[:, :5].flatten(2)
        index = output[:, 0].argmax(1)
        peak = output.gather(2, index[:, None, None].expand(-1, 5, 1)).squeeze(2)
        results.append(peak.cpu().numpy())
        cells.append(index.cpu().numpy())
    return decode(np.concatenate(results), np.concatenate(cells))


def to_input(values, device):
    return torch.from_numpy(values).to(device).float().div_(512).contiguous(memory_format=torch.channels_last)


def make_batch(batch, all_images, tiles, all_boxes, rng):
    size = len(batch)
    mosaic_count = max(1, size // 4)
    shape = (size + mosaic_count, *all_images.shape[1:])
    pixels = np.empty(shape, np.int16)
    labels = np.zeros((shape[0], 4, 4), np.float32)
    pixels[:size], labels[:size, 0] = all_images[batch], all_boxes[batch]
    for slot, ids in enumerate(rng.integers(len(all_images), size=(4, mosaic_count))):
        top, left = (slot // 2) * (HEIGHT // 16), (slot % 2) * (WIDTH // 16)
        pixels[size:, :, top:top+HEIGHT//16, left:left+WIDTH//16] = tiles[ids]
        boxes = all_boxes[ids] / 2
        visible = boxes[:, 2] > 0
        boxes[visible] += [8 * left, 8 * top, 8 * left, 8 * top]
        labels[size:, slot] = boxes
    if rng.random() < .5:
        pixels = pixels[:, [1, 0, 3, 2, 4], :, ::-1].copy()
        labels[..., [0, 2]] = np.where(labels[..., 2:3] > 0, WIDTH - labels[..., [2, 0]], 0)
    return pixels, labels


def frame_loss(output, centers, visible):
    """Increase separation between the strongest true car and background peaks."""
    logits = output[:, 0].flatten(1)
    x, y = (centers / 8).long().unbind(-1)
    cell = y * (WIDTH // 8) + x
    positive = visible.any(1)
    true_peak = logits.gather(1, cell).masked_fill(~visible, -16).amax(1)
    background_peak = logits.amax(1)
    return ((F.softplus(-true_peak) * positive).sum() / positive.sum().clamp_min(1)
            + (F.softplus(background_peak) * ~positive).sum() / (~positive).sum().clamp_min(1))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cache', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--epochs', type=int, default=16)
    parser.add_argument('--batch', type=int, default=128)
    parser.add_argument('--refine-from', type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    torch.set_num_threads(2)
    torch.manual_seed(72)
    rng = np.random.default_rng(72)
    device = torch.device('cuda' if torch.cuda.is_available() else 'cpu')
    torch.backends.cudnn.allow_tf32 = True
    stats = json.loads((args.cache / 'data.json').read_bytes())
    images, tiles, targets = [load(args.cache, 'train', kind, stats) for kind in ('x', 'tiles', 'boxes')]
    calibration = {name: [load(args.cache, name, kind, stats) for kind in ('x', 'boxes')]
                   for name in ('cal-background', 'cal-compcars', 'cal-stanford')}
    model = Detector(False)
    if args.refine_from:
        model.load_state_dict(torch.load(args.refine_from, weights_only=True, map_location='cpu'))
    else:
        with torch.no_grad():
            model.points.weight[5:].zero_()
            model.points.bias[5:].zero_()
    model.to(device, memory_format=torch.channels_last)
    lr = .0009 if args.refine_from else .0025
    optimizer = torch.optim.AdamW(model.parameters(), lr=lr, weight_decay=.001)
    steps = math.ceil(len(images) / args.batch)
    schedule = torch.optim.lr_scheduler.OneCycleLR(optimizer, lr, args.epochs * steps, pct_start=.12)
    print(f'{device}: {len(images)} training images, {steps} steps per epoch plus 25% mosaics', flush=True)
    best = (-1., -1.)
    history = []
    for epoch in range(1, args.epochs + 1):
        model.train()
        total = torch.zeros((), device=device)
        for step, ids in enumerate(np.array_split(rng.permutation(len(images)), steps), 1):
            pixels, boxes = make_batch(ids, images, tiles, targets, rng)
            x = to_input(pixels, device)
            x.mul_(rng.uniform(.72, 1.24))
            x[:, :4].add_(rng.uniform(-.18, .18)).clamp_(-1, 1)
            x[:, 4:].clamp_(0, 2)
            boxes = torch.from_numpy(boxes).to(device)
            extent = boxes[..., 2:] - boxes[..., :2]
            centers = (boxes[..., :2] + boxes[..., 2:]) * .5
            points = torch.cat((centers, extent), dim=-1)
            optimizer.zero_grad(set_to_none=True)
            with torch.autocast('cuda', torch.bfloat16, enabled=device.type == 'cuda'):
                output = model(x)[:, :5].float()
            visible = extent.amin(-1) > 0
            error = loss(output, points, visible, 8)
            if args.refine_from:
                error = error + .35 * frame_loss(output, centers, visible)
            error.backward()
            torch.nn.utils.clip_grad_norm_(model.parameters(), 10.)
            optimizer.step()
            schedule.step()
            total += error.detach()
            if step % 300 == 0:
                print(f'epoch {epoch} step {step}/{steps} loss {float(total / step):.4f}', flush=True)
        mean = float(total / steps)
        if not math.isfinite(mean):
            raise ValueError(f'Non-finite loss at epoch {epoch}: {mean}')
        model.eval()
        results = {name: predict(model, a, device) for name, (a, _) in calibration.items()}
        gate = threshold(results['cal-background'][0])
        report = {name: metric(value, calibration[name][1], gate) for name, value in results.items()}
        rates = tuple(np.mean([v[key] / v['positive'] for v in report.values() if v['positive']])
                      for key in ('iou50', 'center_hit'))
        row = dict(epoch=epoch, loss=round(mean, 6), gate=float(gate), iou50=float(rates[0]),
                   center_hit=float(rates[1]), splits=report)
        if rates > best:
            best = rates
            torch.save({key: value.cpu().contiguous() for key, value in model.state_dict().items()}, args.output / 'vehicle.pt')
            (args.output / 'selected-epoch.json').write_text(json.dumps(row, indent=2) + '\n', encoding='ascii')
        history.append(row)
        (args.output / 'history.json').write_text(json.dumps(history, indent=2) + '\n', encoding='ascii')
        print(f'epoch {epoch}/{args.epochs} loss {mean:.4f} calibration IoU50 {rates[0]:.2%} center {rates[1]:.2%}', flush=True)


if __name__ == '__main__':
    main()
