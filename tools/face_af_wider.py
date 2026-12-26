"""Train the Z7II Face AF model on local WIDER FACE / RetinaFace annotations."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from itertools import islice
import math
from pathlib import Path
import re

import cv2
import numpy as np
import torch
from torch.nn import functional as F

import face_af_train as af


WIDTH, HEIGHT = 2 * af.WIDTH, 2 * af.HEIGHT
MIN_FACE = 8
SIZE_BINS = ((8, 16), (16, 32), (32, 64), (64, 128), (128, 257))


def annotations(root, split):
    groups = {}
    labels = root / 'retinaface_gt_v1.1' / split / 'label.txt'
    if split == 'val' and not labels.is_file():
        # The RetinaFace archive may only provide training landmarks.
        wider = root / 'wider_face_split/wider_face_val_bbx_gt.txt'
        with wider.open(encoding='utf-8-sig') as stream:
            for name in stream:
                name = name.strip()
                if not name:
                    continue
                count = int(next(stream))
                boxes = groups[name] = []
                for _ in range(max(1, count)):
                    x, y, w, h = map(int, next(stream).split()[:4])
                    if count and w > 0 and h > 0:
                        boxes.append((x, y, x + w, y + h))
        return groups
    for line in labels.read_text(encoding='utf-8-sig').splitlines():
        if line.startswith('# '):
            boxes = groups.setdefault(line[2:].strip(), [])
        elif line.strip():
            x, y, w, h = map(float, line.split()[:4])
            if w > 0 and h > 0:
                boxes.append((x, y, x + w, y + h))
    return groups


def camera_frames(item, view=(0, 0, WIDTH, HEIGHT)):
    path, boxes, seed = item
    image = cv2.imdecode(np.fromfile(path, np.uint8), cv2.IMREAD_GRAYSCALE)
    if image is None:
        raise ValueError(f'Cannot decode {path}')
    h, w = image.shape
    left_margin, top_margin, view_width, view_height = view
    scale = min(view_width / w, view_height / h)
    nw, nh = max(1, round(w * scale)), max(1, round(h * scale))
    x = left_margin + (view_width - nw) // 2
    y = top_margin + (view_height - nh) // 2
    frame = np.full((HEIGHT, WIDTH), 128, np.uint8)
    frame[y:y + nh, x:x + nw] = cv2.resize(image, (nw, nh), interpolation=cv2.INTER_AREA)
    boxes = np.asarray(boxes, np.float32).reshape(-1, 4)
    boxes = np.clip(boxes, 0, (w, h, w, h)).astype(np.float32)
    pos = boxes * np.float32((nw / w, nh / h, nw / w, nh / h)) + (x, y, x, y)
    short_side = np.minimum(pos[:, 2] - pos[:, 0], pos[:, 3] - pos[:, 1])
    # The training head has one box per cell, so keep the largest on a collision.
    pos = pos[np.argsort(short_side, kind='stable')].astype(np.float32)

    # Use background crops that do not intersect any annotated face. These are
    # a proxy for empty scenes because WIDER has no verified negative split.
    crop = None
    rng = np.random.default_rng(seed)
    limit = min(w, h * view_width / view_height)
    for _ in range(10):
        cw = min(w, max(1, int(limit * rng.uniform(.32, .72))))
        ch = min(h, max(1, round(cw * view_height / view_width)))
        left, top = rng.integers(w - cw + 1), rng.integers(h - ch + 1)
        intersects = ((boxes[:, 0] < left + cw) & (boxes[:, 2] > left)
                      & (boxes[:, 1] < top + ch) & (boxes[:, 3] > top))
        if not intersects.any():
            crop = np.full_like(frame, 128)
            crop[top_margin:top_margin + view_height, left_margin:left_margin + view_width] = cv2.resize(
                image[top:top + ch, left:left + cw], (view_width, view_height), interpolation=cv2.INTER_AREA)
            break
    return ([frame] if crop is None else [frame, crop]), pos


def downsample(frame):
    return ((frame.astype(np.uint16).reshape(af.HEIGHT, 2, af.WIDTH, 2).sum(axis=(1, 3)) + 2) // 4
            ).astype(np.uint8)


def prepare(item):
    frames, pos = camera_frames(item)
    return [downsample(frame) for frame in frames], pos


def dataset(root, split, seed):
    groups = annotations(root, split)
    image_dir = root / f'WIDER_{split}' / 'images'
    items = ((image_dir / name, boxes, seed + i) for i, (name, boxes) in enumerate(groups.items()))
    positive = np.empty((len(groups), af.HEIGHT, af.WIDTH), np.uint8)
    background = np.empty_like(positive)
    background_ids = np.zeros(len(groups), bool)
    coords = []
    with ThreadPoolExecutor(max_workers=8) as pool:
        while batch := list(islice(items, 128)):
            for frames, pos in pool.map(prepare, batch):
                i = len(coords)
                positive[i] = frames[0]
                coords.append(pos)
                if len(frames) == 2:
                    background[i] = frames[1]
                    background_ids[i] = True
    print(f'{split}: {len(groups)} annotated images, {background_ids.sum()} background crops', flush=True)
    return positive, coords, background, background_ids


def legacy_weights(path):
    source = path.read_text(encoding='ascii')
    layers = []
    for i, (cin, cout, stride) in enumerate((*af.LAYERS, (af.LAYERS[-1][1], 5, 1))):
        w = re.search(rf'face_weights_{i}\[\] = \{{([^}}]+)', source)[1]
        b = re.search(rf'face_bias_{i}\[\] = \{{([^}}]+)', source)[1]
        kernel = 1 if i == len(af.LAYERS) else 3
        weight = torch.from_numpy(np.fromstring(w.strip().rstrip(','), dtype=np.int8, sep=','))
        weight = weight.reshape(cout, kernel, kernel, cin).permute(0, 3, 1, 2)
        bias = torch.from_numpy(np.fromstring(b, dtype=np.int32, sep=','))
        shift = re.search(rf'face_weights_{i}, face_bias_{i}, \d+, \d+, \d+, \d+, (\d+)', source)[1]
        layers.append((weight, bias, stride, int(shift)))
    return layers, int(re.search(r'FACE_LOGIT_THRESHOLD = (-?\d+)', source)[1])


def quantized_layers(model):
    return [(w.cpu(), b.cpu(), s, q) for w, b, s, q in af.quantize(model.eval())]


@torch.inference_mode()
def predict(layers, frames, device):
    layers = [(w.to(device, torch.float32), b.to(device, torch.float32), s, q)
              for w, b, s, q in layers]
    predictions = []
    for start in range(0, len(frames), 128):
        x = torch.from_numpy(frames[start:start + 128, None]).to(device, torch.float32) - 128
        for i, (weight, bias, stride, shift) in enumerate(layers):
            x = F.conv2d(x, weight, bias, stride, weight.shape[-1] // 2)
            x = ((x + (1 << (shift - 1))) / (1 << shift)).floor_()
            if i < len(af.LAYERS):
                x.clamp_(0, 255)
        x = x.flatten(2)
        peak = x[:, 0].argmax(1)
        output = x.gather(2, peak[:, None, None].expand(-1, 5, 1)).squeeze(2)
        predictions.append(torch.column_stack((peak, output)).cpu().numpy().astype(np.int32))
    index, score, dx, dy, w, h = np.concatenate(predictions).T
    cx = index % (af.WIDTH // af.STRIDE) * 16 + 8 + (np.clip(dx, -128, 128) * 16 >> 8)
    cy = index // (af.WIDTH // af.STRIDE) * 16 + 8 + (np.clip(dy, -128, 128) * 16 >> 8)
    cx, cy = np.clip(cx, 0, WIDTH - 1), np.clip(cy, 0, HEIGHT - 1)
    w = np.minimum(np.clip(w, 0, 256)**2 * WIDTH >> 16, 2 * np.minimum(cx, WIDTH - 1 - cx))
    h = np.minimum(np.clip(h, 0, 256)**2 * HEIGHT >> 16, 2 * np.minimum(cy, HEIGHT - 1 - cy))
    return score, np.column_stack((cx - w // 2, cy - h // 2, cx + w // 2, cy + h // 2))


def score_rows(layers, data, indices, device):
    frames, coords, background, has_background = data
    bg_ids = indices[has_background[indices]]
    scores, pred = predict(layers, np.concatenate((frames[indices], background[bg_ids])), device)
    areas = np.prod(pred[:, 2:] - pred[:, :2], axis=1)
    usable = np.zeros(len(indices), bool)
    found = np.zeros_like(usable)
    largest = np.zeros(len(indices), np.float32)
    for i, ind in enumerate(indices):
        boxes = coords[ind]
        short_side = (boxes[:, 2:] - boxes[:, :2]).min(axis=1)
        largest[i] = short_side.max(initial=0)
        boxes = boxes[short_side >= MIN_FACE]
        if not len(boxes):
            continue
        usable[i] = True
        intersection = np.maximum(0, np.minimum(pred[i, 2:], boxes[:, 2:])
                                  - np.maximum(pred[i, :2], boxes[:, :2])).prod(axis=1)
        union = areas[i] + (boxes[:, 2:] - boxes[:, :2]).prod(axis=1) - intersection
        found[i] = (intersection >= .5 * union).any()
    return scores, areas > 0, usable, found, largest


def metrics(rows, threshold):
    scores, valid, usable, found, size = rows
    emitted = (scores >= threshold) & valid
    count = len(usable)
    true = emitted[:count] & found
    selected = emitted[:count] & usable
    negatives = emitted[count:]
    bins = {}
    for lo, hi in SIZE_BINS:
        mask = (lo <= size) & (size < hi)
        bins[f'{lo}-{hi - 1}'] = dict(localized=int((true & mask).sum()), images=int(mask.sum()))
    return dict(threshold=int(threshold), localized=int(true.sum()), usable=int(usable.sum()),
                excluded=int((~usable).sum()), emitted=int(selected.sum()),
                background_false=int(negatives.sum()), background=int(len(negatives)),
                f1=float(2 * true.sum() / max(1, usable.sum() + selected.sum() + negatives.sum())),
                by_largest_short_side=bins)


def calibrate(rows):
    scores, valid, usable, found, _ = rows
    # Evaluate each distinct score once. A threshold above the maximum always
    # satisfies the background cap when no lower threshold does.
    thresholds = np.r_[np.unique(scores), scores.max() + 1]
    count = len(usable)
    truth = np.sort(scores[:count][found & valid[:count]])
    emitted = np.sort(scores[:count][usable & valid[:count]])
    negative = np.sort(scores[count:][valid[count:]])
    tp, selected, fp = (len(values) - np.searchsorted(values, thresholds)
                        for values in (truth, emitted, negative))
    f1 = 2 * tp / np.maximum(1, usable.sum() + selected + fp)
    allowed = fp <= .05 * (len(scores) - count)
    order = np.lexsort((thresholds[allowed], -fp[allowed], f1[allowed]))
    return metrics(rows, thresholds[allowed][order[-1]])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dataset', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--epochs', type=int, default=24)
    args = parser.parse_args()
    if args.epochs < 1:
        parser.error('--epochs must be positive')
    args.output.mkdir(parents=True, exist_ok=True)
    torch.set_num_threads(4)
    cv2.setNumThreads(1)
    seed = 7352
    torch.manual_seed(seed)
    rng = np.random.default_rng(seed)
    device = torch.device('cuda' if torch.cuda.is_available() else 'cpu')
    torch.backends.cudnn.allow_tf32 = False
    print(f'Training on {device}', flush=True)
    train = dataset(args.dataset, 'train', seed)
    frames, coords, background, has_background = train
    shuffled = rng.permutation(len(frames))
    cal, fit = shuffled[:640], shuffled[640:]
    bg_fit = fit[has_background[fit]]
    empty = np.empty((0, 4), np.float32)
    train_boxes = [b / 2 for b in coords]
    model = af.model().to(device, memory_format=torch.channels_last)
    optimizer = torch.optim.AdamW(model.parameters(), lr=.0025, fused=device.type == 'cuda')
    scheduler = torch.optim.lr_scheduler.CosineAnnealingLR(optimizer, args.epochs, eta_min=.0002)
    scaler = torch.amp.GradScaler('cuda', enabled=device.type == 'cuda')
    best_f1 = -1.
    for epoch in range(1, args.epochs + 1):
        model.train()
        cases = np.r_[fit, -1 - rng.choice(bg_fit, min(len(fit) // 3, len(bg_fit)), replace=False)]
        loss_total = torch.zeros((), device=device)
        for batch in np.array_split(rng.permutation(cases), math.ceil(len(cases) / 96)):
            pairs = [af.augment(frames[i], train_boxes[i], rng) if i >= 0
                     else af.augment(background[-1 - i], empty, rng) for i in batch]
            samples, target = map(np.stack, zip(*pairs))
            samples = torch.from_numpy(samples[:, None]).to(device, memory_format=torch.channels_last)
            target = torch.from_numpy(target).to(device)
            optimizer.zero_grad(set_to_none=True)
            with torch.autocast(device.type, enabled=device.type == 'cuda'):
                raw = model(samples)
            loss = af.loss(raw.float(), target)
            scaler.scale(loss).backward()
            scaler.step(optimizer)
            scaler.update()
            loss_total += loss.detach() * len(batch)
        scheduler.step()
        layers = quantized_layers(model)
        summary = calibrate(score_rows(layers, train, cal, device))
        print(f"Epoch {epoch:02d} loss {float(loss_total) / len(cases):.3f} "
              f"localized {summary['localized']}/{summary['usable']} "
              f"background {summary['background_false']}/{summary['background']} "
              f"F1 {summary['f1']:.4f}", flush=True)
        if summary['f1'] > best_f1:
            best_f1, best_epoch, best_layers, best_summary = summary['f1'], epoch, layers, summary
            torch.save(model.state_dict(), args.output / 'face_af_wider.pt')
            af.export(args.output / 'face_af_wider_weights.inc', best_layers, best_summary['threshold'],
                      'tools/face_af_wider.py from WIDER FACE bounding boxes')

    val = dataset(args.dataset, 'val', seed + len(frames))
    test_ids = np.arange(len(val[0]))
    current_rows = score_rows(best_layers, val, test_ids, device)
    report = dict(seed=seed, epochs=args.epochs, selected_epoch=best_epoch,
                  fit_images=len(fit), calibration_images=len(cal), validation_images=len(test_ids),
                  training_background_crops=int(len(bg_fit)),
                  evaluation_geometry=dict(width=WIDTH, height=HEIGHT, min_face_short_side=MIN_FACE,
                                           iou=.5, max_boxes_per_image=1),
                  wider=dict(calibration=best_summary, validation=metrics(current_rows, best_summary['threshold'])))
    (args.output / 'metrics.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
