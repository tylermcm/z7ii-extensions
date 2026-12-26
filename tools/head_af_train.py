"""Train a single-target grayscale head detector on local CrowdHuman archives."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from functools import partial
from itertools import islice
import json
import math
from pathlib import Path
from zipfile import ZipFile

import cv2
import numpy as np
import torch

import face_af_train as af
import face_af_wider as wider


W, H = af.WIDTH, af.HEIGHT
SEED = 72140


def examples(item, *, tiny=False):
    archive, name, boxes, valid, seed, training = item
    image = cv2.imdecode(np.frombuffer(archive.read(name), np.uint8), cv2.IMREAD_GRAYSCALE)
    if image is None:
        raise ValueError(name)
    h, w = image.shape
    rng = np.random.default_rng(seed)
    scale = min(W / w, H / h)
    nw, nh = max(1, round(w * scale)), max(1, round(h * scale))
    left, top = (W - nw) // 2, (H - nh) // 2
    frame = np.full((H, W), 128, np.uint8)
    frame[top:top+nh, left:left+nw] = cv2.resize(image, (nw, nh), interpolation=cv2.INTER_AREA)
    full = boxes * (nw / w, nh / h, nw / w, nh / h) + (left, top, left, top)
    limit = min(w, h * W / H)

    # Never treat ignored heads or crowd masks as verified background.
    negative = None
    for _ in range(12):
        cw = max(1, int(limit * rng.uniform(.25, .65)))
        ch = max(1, round(cw * H / W))
        x, y = rng.integers(w - cw + 1), rng.integers(h - ch + 1)
        if not ((boxes[:, 0] < x+cw) & (boxes[:, 2] > x) &
                (boxes[:, 1] < y+ch) & (boxes[:, 3] > y)).any():
            negative = cv2.resize(image[y:y+ch, x:x+cw], (W, H), interpolation=cv2.INTER_AREA)
            break
    if not training:
        return frame, np.clip(full[valid], 0, (W, H, W, H)) * 2, negative

    def target(rects):
        rects = np.clip(rects, 0, (W, H, W, H))
        sizes = (rects[:, 2:] - rects[:, :2]).min(1)
        keep = valid & (sizes >= 4)
        active = rects[keep]
        labels = af.targets(active[sizes[keep].argsort()])
        heat = labels[0]
        for x1, y1, x2, y2 in rects[~valid & (sizes > 0)]:
            region = heat[int(y1 // af.STRIDE):math.ceil(y2 / af.STRIDE),
                          int(x1 // af.STRIDE):math.ceil(x2 / af.STRIDE)]
            # Suppress negative focal loss without marking a positive center.
            np.maximum(region, .99, out=region)
        return labels

    views = [(frame, target(full))]
    if valid.any():
        candidates = boxes[valid]
        sizes = (candidates[:, 2:]-candidates[:, :2]).min(1)
        small = candidates[(sizes>=4) & (sizes*W/limit<8)] if tiny else ()
        if len(small) and rng.random()<.65:
            x1, y1, x2, y2 = rng.choice(small)
            side = rng.uniform(4.25, 7.75)
        else:
            x1, y1, x2, y2 = rng.choice(candidates)
            side = rng.uniform(10, 42)
        cw = max(2, int(min(limit, W * min(x2-x1, y2-y1) / side)))
        ch = max(1, round(cw * H / W))
        x = int(np.clip((x1+x2)/2 - cw*rng.uniform(.2, .8), 0, w-cw))
        y = int(np.clip((y1+y2)/2 - ch*rng.uniform(.25, .75), 0, h-ch))
        crop = cv2.resize(image[y:y+ch, x:x+cw], (W, H), interpolation=cv2.INTER_AREA)
        views.append((crop, target((boxes - (x, y, x, y)) * (W/cw, H/ch, W/cw, H/ch))))
    if negative is not None and rng.random() < .5:
        views.append((negative, af.targets([])))
    return views


def records(root, split):
    rows = {}
    with (root / f'annotation_{split}.odgt').open(encoding='utf-8') as stream:
        for line in stream:
            row = json.loads(line)
            boxes, valid = [], []
            for obj in row['gtboxes']:
                attr = obj.get('head_attr', {})
                x, y, w, h = obj['hbox'] if obj['tag'] == 'person' else obj['fbox']
                boxes.append((x, y, x+w, y+h))
                valid.append(obj['tag'] == 'person' and w > 0 and h > 0 and not
                             (obj.get('extra', {}).get('ignore') or attr.get('ignore') or attr.get('unsure')))
            rows[row['ID']] = np.asarray(boxes, np.float32).reshape(-1, 4), np.asarray(valid, bool)
    return rows


def load(root, split, device, *, tiny=False, cal_only=False, fit_ids=None):
    prepare = partial(examples, tiny=tiny)
    rows = records(root, split)
    cal = set(np.random.default_rng(SEED).permutation(list(rows))[:800]) if split == 'train' else set(rows)
    evaluation, images, targets = [], [], []
    count = 0
    with ThreadPoolExecutor(max_workers=6) as pool:
        for path in sorted(root.glob(f'CrowdHuman_{split}*.zip')):
            with ZipFile(path) as archive:
                entries = iter(n for n in archive.namelist() if n.lower().endswith('.jpg'))
                while batch := list(islice(entries, 128)):
                    items = []
                    for name in batch:
                        key = Path(name).stem
                        boxes, valid = rows.pop(key)
                        if not cal_only or key in cal:
                            items.append((archive, name, boxes, valid, SEED + count, key not in cal))
                        count += 1
                    views = []
                    for item, result in zip(items, pool.map(prepare, items)):
                        if item[-1]:
                            views.extend(result)
                            if fit_ids is not None:
                                fit_ids.extend([Path(item[1]).stem] * len(result))
                        else:
                            evaluation.append(result)
                    if views:
                        frames, labels = zip(*views)
                        images.append(torch.from_numpy(np.stack(frames)).to(device))
                        targets.append(torch.from_numpy(np.stack(labels)).to(device))
                    if count % 1024 < len(batch):
                        print(f'{split} decoded {count}', flush=True)
    if rows:
        raise ValueError(f'Missing {len(rows)} images from {split}')
    frames, coords, bg = zip(*evaluation)
    data = (np.stack(frames), coords, np.stack([x if x is not None else frames[0] for x in bg]),
            np.array([x is not None for x in bg]))
    print(f'{split} images {count}, evaluation {len(frames)}, backgrounds {data[3].sum()}', flush=True)
    if split == 'train' and not cal_only:
        return data, torch.cat(images), torch.cat(targets), count - len(frames)
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dataset', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--epochs', type=int, default=32)
    args = parser.parse_args()
    if args.epochs < 1:
        parser.error('epochs must be positive')
    args.output.mkdir(parents=True, exist_ok=True)
    cv2.setNumThreads(1)
    torch.set_num_threads(4)
    torch.manual_seed(SEED)
    device = torch.device('cuda')
    torch.backends.cudnn.allow_tf32 = False
    print(f'CrowdHuman head AF on {torch.cuda.get_device_name(0)}, {args.epochs} epochs', flush=True)
    cal, frames, labels, fit_count = load(args.dataset, 'train', device)
    print(f'{len(frames)} training views from {fit_count} images', flush=True)
    model = af.model().to(device, memory_format=torch.channels_last)
    optimizer = torch.optim.AdamW(model.parameters(), lr=.0025, fused=True)
    scheduler = torch.optim.lr_scheduler.CosineAnnealingLR(optimizer, args.epochs, eta_min=.0002)
    scaler = torch.amp.GradScaler('cuda')
    best = -1.
    for epoch in range(1, args.epochs + 1):
        model.train()
        total = torch.zeros((), device=device)
        for ids in torch.randperm(len(frames), device=device).split(128):
            x = frames[ids, None].float() / 128 - 1
            y = labels[ids]
            flip = torch.rand((len(ids), 1, 1, 1), device=device) < .5
            x = torch.where(flip, x.flip(3), x)
            mirror = y.flip(3)
            mirror[:, 1].neg_()
            y = torch.where(flip, mirror, y)
            contrast, offset = torch.rand((2, len(ids), 1, 1, 1), device=device)
            x = (x * (.65 + contrast * .65) + offset * .5 - .25).clamp_(-1, 1)
            optimizer.zero_grad(set_to_none=True)
            with torch.autocast('cuda'):
                pred = model(x)
            loss = af.loss(pred.float(), y)
            scaler.scale(loss).backward()
            scaler.step(optimizer)
            scaler.update()
            total += loss.detach() * len(ids)
        scheduler.step()
        layers = wider.quantized_layers(model)
        summary = wider.calibrate(wider.score_rows(layers, cal, np.arange(len(cal[0])), device))
        print(f"Epoch {epoch:02d} loss {float(total)/len(frames):.4f} "
              f"localized {summary['localized']}/{summary['usable']} "
              f"background {summary['background_false']}/{summary['background']} "
              f"F1 {summary['f1']:.4f}", flush=True)
        if summary['f1'] > best:
            best, selected, calibration, weights = summary['f1'], epoch, summary, layers
            torch.save(model.state_dict(), args.output / 'head_af.pt')
            af.export(args.output / 'head_af_weights.inc', weights, calibration['threshold'],
                      'tools/head_af_train.py from CrowdHuman head boxes')
    val = load(args.dataset, 'val', device)
    rows = wider.score_rows(weights, val, np.arange(len(val[0])), device)
    report = dict(seed=SEED, epochs=args.epochs, selected_epoch=selected, fit_images=fit_count,
                  training_views=len(frames), calibration_images=len(cal[0]), validation_images=len(val[0]),
                  input=[W, H], max_heads_per_image=1, min_head_short_side_input=4, iou=.5,
                  size_bin_canvas=[2*W, 2*H], calibration=calibration,
                  validation=wider.metrics(rows, calibration['threshold']))
    (args.output / 'metrics.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
