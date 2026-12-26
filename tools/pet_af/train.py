"""Train a cat/dog detector with the bird cascade's coarse network."""
import argparse
import json
import math
from pathlib import Path

import numpy as np
import torch

from pet_data import HEIGHT, WIDTH
from fit import arrays, loss
from model import Detector


STRIDE = 8


def top_box(prediction):
    outputs = prediction[:, :5].flatten(2)
    score, index = outputs[:, 0].max(1)
    values = outputs[torch.arange(len(index), device=prediction.device), 1:, index]
    columns = prediction.size(-1)
    centers = torch.stack((index % columns, index // columns), dim=1)
    centers = STRIDE * (centers + values[:, :2].sigmoid())
    half = STRIDE / 2 * values[:, 2:].clamp(-4, 4).exp()
    upper = torch.tensor([WIDTH, HEIGHT], device=prediction.device)
    return torch.cat(((centers - half).clamp_min(0), (centers + half).minimum(upper)), 1), score


def best_iou(boxes, targets):
    boxes = boxes[:, None]
    extent = (boxes[..., 2:].minimum(targets[..., 2:]) - boxes[..., :2].maximum(targets[..., :2])).clamp_min(0)
    intersection = extent.prod(dim=-1)
    union = (boxes[..., 2:] - boxes[..., :2]).prod(dim=-1) + (targets[..., 2:] - targets[..., :2]).prod(dim=-1) - intersection
    return (intersection / union.clamp_min(1e-8)).amax(1)


def top1_ap(score, match, positives):
    """Area under the interpolated precision-recall curve for one candidate per frame."""
    if not positives:
        return 0.
    order = np.argsort(-score, kind='stable')
    hits = match[order].cumsum()
    last_at_score = np.r_[np.diff(score[order]) != 0, True]
    hits_at_score = hits[last_at_score]
    precision = hits_at_score / (np.flatnonzero(last_at_score) + 1)
    envelope = np.maximum.accumulate(precision[::-1])[::-1]
    return float((np.diff(hits_at_score, prepend=0) * envelope).sum() / positives)


def image_batch(x, device):
    return torch.as_tensor(np.array(x), device=device).float().div_(512).contiguous(memory_format=torch.channels_last)


@torch.inference_mode()
def validate(model, x, y, indices, device):
    model.eval()
    predictions = []
    overlaps = []
    for selected in np.array_split(indices, math.ceil(len(indices) / 192)):
        boxes, scores = top_box(model(image_batch(x[selected], device)))
        overlaps.append(best_iou(boxes, torch.as_tensor(y[selected], device=device)).cpu().numpy())
        predictions.append(scores.cpu().numpy())
    return np.concatenate(predictions), np.concatenate(overlaps)


@torch.no_grad()
def refresh_batch_norm(model, x, indices, device):
    layers = [layer for layer in model.modules() if isinstance(layer, torch.nn.BatchNorm2d)]
    momentum = [layer.momentum for layer in layers]
    model.train()
    for layer in layers:
        layer.reset_running_stats()
        layer.momentum = None
    for batch in np.array_split(indices, max(1, min(24, len(indices)))):
        model(image_batch(x[batch], device))
    for layer, value in zip(layers, momentum, strict=True):
        layer.momentum = value


def select_validation_ids(sources, val_positive, rng, cap=3072):
    pos_sources = sorted({s for s in sources[val_positive]})
    if len(sources) <= cap:
        return np.arange(len(sources)), pos_sources
    return np.sort(rng.choice(len(sources), size=cap, replace=False)), pos_sources


def train(cache, output, epochs, batch_size, weights, threads=2, gpu_memory_fraction=None, pause_ms=0):
    torch.set_num_threads(threads)
    torch.manual_seed(72)
    rng = np.random.default_rng(72)
    device = torch.device('cuda' if torch.cuda.is_available() else 'cpu')
    if device.type == 'cuda' and gpu_memory_fraction is not None:
        torch.cuda.set_per_process_memory_fraction(gpu_memory_fraction, device.index if device.index is not None else 0)
    torch.backends.cudnn.allow_tf32 = True
    train_x, train_y = arrays(cache, 'train')
    val_x, val_y = arrays(cache, 'val')
    records = json.loads((cache / 'val.json').read_bytes())
    sources = np.asarray([row['source'] for row in records])
    val_positive_all = ((val_y[:, :, 2:] - val_y[:, :, :2]) > 0).all(-1).any(-1)
    val_ids, pos_sources = select_validation_ids(sources, val_positive_all, rng)
    val_positive = val_positive_all[val_ids]
    model = Detector(False).to(device, memory_format=torch.channels_last)
    if weights is not None:
        model.load_state_dict(torch.load(weights, map_location='cpu', weights_only=True))
    optimizer = torch.optim.AdamW(model.parameters(), lr=.002, weight_decay=.001)
    steps = max(1, math.ceil(len(train_x) / batch_size))
    rate = .002 if weights is None else .0007
    scheduler = torch.optim.lr_scheduler.OneCycleLR(optimizer, rate, epochs * steps, pct_start=.10)
    print(f'{device}: {len(train_x)} images, {steps} steps/epoch, {len(val_ids)} for checkpoint selection '
          f'(sources={pos_sources})', flush=True)
    best = -1.
    history = []
    for epoch in range(epochs):
        model.train()
        total = torch.zeros((), device=device)
        order = rng.permutation(len(train_x))
        for step, indices in enumerate(np.array_split(order, steps), 1):
            batch_x = train_x[indices]
            batch_y = train_y[indices].copy()
            visible = torch.as_tensor((batch_y[..., 2:] > batch_y[..., :2]).all(-1), device=device)
            if step % 2:
                batch_x = batch_x[:, [1, 0, 3, 2, 4], :, ::-1]
                batch_y[..., 0::2] = WIDTH - batch_y[..., (2, 0)]
            image = image_batch(batch_x, device)
            if weights is None:
                gain, brightness = rng.uniform(.78, 1.16), rng.uniform(-.12, .12)
            else:
                shape = (len(indices), 1, 1, 1)
                gain = torch.as_tensor(rng.uniform(.78, 1.16, shape), dtype=torch.float32, device=device)
                brightness = torch.as_tensor(rng.uniform(-.12, .12, shape), dtype=torch.float32, device=device)
            image[:, :4].mul_(gain).add_(brightness).clamp_(-1, 1)
            boxes = torch.as_tensor(batch_y, device=device)
            points = torch.cat(((boxes[..., :2] + boxes[..., 2:]) / 2, boxes[..., 2:] - boxes[..., :2]), dim=-1)
            optimizer.zero_grad(set_to_none=True)
            with torch.autocast('cuda', torch.bfloat16, enabled=device.type == 'cuda'):
                prediction = model(image)
            error = loss(prediction[:, :5].float(), points, visible, STRIDE)
            error.backward()
            torch.nn.utils.clip_grad_norm_(model.parameters(), 10.)
            optimizer.step()
            scheduler.step()
            if pause_ms > 0:
                torch.cuda.synchronize(device)
                import time
                time.sleep(pause_ms / 1000)
            total += error.detach()
            if epoch == 0 and step % 50 == 0:
                print(f'first epoch step {step}/{steps}, loss {float(total / step):.4f}', flush=True)
        average = float(total / steps)
        if not math.isfinite(average):
            raise ValueError(f'Non-finite loss in epoch {epoch + 1}')
        if weights is not None:
            refresh_batch_norm(model, train_x, order[:min(3072, len(order))], device)
        score, iou = validate(model, val_x, val_y, val_ids, device)
        ap = {}
        for source in pos_sources:
            mask = sources[val_ids] == source
            positives = int(val_positive[mask].sum())
            if positives:
                ap[source] = top1_ap(score[mask], iou[mask] >= .5, positives)
        rank = sum(ap.values()) / len(ap) if ap else top1_ap(score, iou >= .5, int(val_positive.sum()))
        history.append(dict(epoch=epoch + 1, loss=average, top1_ap50=ap, mean_ap50=rank))
        if rank > best:
            best = rank
            state = {key: value.detach().cpu().contiguous() for key, value in model.state_dict().items()}
            torch.save(state, output / 'pet.pt')
        (output / 'training.json').write_text(json.dumps(history, indent=2) + '\n', encoding='ascii')
        print(f'epoch {epoch + 1}/{epochs}, loss {average:.4f}, val top-1 AP50 {ap}, best {best:.4f}', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cache', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--epochs', type=int, default=24)
    parser.add_argument('--batch-size', type=int, default=128)
    parser.add_argument('--weights', type=Path)
    parser.add_argument('--threads', type=int, default=2, help='PyTorch CPU threads')
    parser.add_argument('--gpu-memory-fraction', type=float,
                        help='Cap this process at a fraction of one CUDA device memory')
    parser.add_argument('--pause-ms', type=int, default=0, help='Yield between optimizer steps for shared GPUs')
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    train(args.cache, args.output, args.epochs, args.batch_size, args.weights, threads=args.threads,
          gpu_memory_fraction=args.gpu_memory_fraction, pause_ms=args.pause_ms)
