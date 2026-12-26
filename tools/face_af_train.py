"""Train, calibrate and export the integer model for the Face AF SD trial."""

import argparse
import json
import math
from pathlib import Path

import cv2
import numpy as np
import torch
from torch import nn
from torch.nn import functional as F


WIDTH, HEIGHT, STRIDE = 192, 128, 8
LAYERS = ((1, 8, 2), (8, 12, 2), (12, 20, 2), (20, 24, 1), (24, 24, 1))


def model():
    layers = []
    for cin, cout, stride in LAYERS:
        layers.extend((nn.Conv2d(cin, cout, 3, stride, 1, bias=False), nn.BatchNorm2d(cout), nn.ReLU()))
    head = nn.Conv2d(LAYERS[-1][1], 5, 1)
    with torch.no_grad():
        head.bias[:] = torch.tensor([-4., 0., 0., .3, .3])
    return nn.Sequential(*layers, head)


def targets(boxes):
    output = np.zeros((5, HEIGHT // STRIDE, WIDTH // STRIDE), np.float32)
    for left, top, right, bottom in boxes:
        w, h = right - left, bottom - top
        if w < 4 or h < 4:
            continue
        x, y = (left + right) / (2 * STRIDE), (top + bottom) / (2 * STRIDE)
        col, row = int(x), int(y)
        for dy, dx in ((0, 0), (-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (1, 1), (-1, 1), (1, -1)):
            gy, gx = row + dy, col + dx
            if 0 <= gy < output.shape[1] and 0 <= gx < output.shape[2]:
                output[0, gy, gx] = max(output[0, gy, gx], 1. if not (dx or dy) else .6)
        output[1:, row, col] = x - col - .5, y - row - .5, math.sqrt(w / WIDTH), math.sqrt(h / HEIGHT)
    return output


def augment(frame, boxes, rng):
    scale = rng.uniform(.72, 1.35)
    dx = (1 - scale) * WIDTH / 2 + rng.uniform(-16, 16)
    dy = (1 - scale) * HEIGHT / 2 + rng.uniform(-13, 13)
    frame = cv2.warpAffine(frame, np.float32([[scale, 0, dx], [0, scale, dy]]),
                           (WIDTH, HEIGHT), borderValue=128)
    boxes = boxes[boxes[:, 2] > boxes[:, 0]] * scale + (dx, dy, dx, dy)
    boxes = boxes[(boxes[:, 0] + boxes[:, 2] >= 0) & (boxes[:, 0] + boxes[:, 2] < 2 * WIDTH)
                  & (boxes[:, 1] + boxes[:, 3] >= 0) & (boxes[:, 1] + boxes[:, 3] < 2 * HEIGHT)]
    boxes = np.clip(boxes, 0, (WIDTH, HEIGHT, WIDTH, HEIGHT))
    if rng.random() < .5:
        frame = frame[:, ::-1]
        boxes[:, [0, 2]] = WIDTH - boxes[:, [2, 0]]
    frame = (frame.astype(np.float32) - 128) * rng.uniform(.62, 1.27) + rng.uniform(-37, 30)
    return np.clip(frame, -128, 127) / 128, targets(boxes)


def loss(pred, target):
    logits, heat = pred[:, 0], target[:, 0]
    center = heat == 1
    count = center.sum().clamp_min(1)
    prob = logits.sigmoid()
    focal = torch.where(center, F.softplus(-logits) * (1 - prob).square(),
                        F.softplus(logits) * prob.square() * (1 - heat).pow(4))
    box = F.smooth_l1_loss(pred[:, 1:], target[:, 1:], beta=.15, reduction='none')
    return (focal.sum() + 1.5 * (box * center[:, None]).sum()) / count


def quantize(network):
    layers = []
    for i in range(len(LAYERS) + 1):
        conv = network[3 * i]
        weight = conv.weight.detach()
        bias = conv.bias
        if i < len(LAYERS):
            bn = network[3 * i + 1]
            gain = bn.weight.detach() / (bn.running_var + bn.eps).sqrt()
            weight = weight * gain[:, None, None, None]
            bias = bn.bias.detach() - bn.running_mean * gain
        output_bits = 8 if i == len(LAYERS) else 6
        input_bits = 7 if i == 0 else 6
        weight_bits = max(3, min(12, math.floor(math.log2(127 / float(weight.abs().max())))))
        shift = input_bits + weight_bits - output_bits
        weight = (weight * (1 << weight_bits)).round().clamp(-127, 127).to(torch.int8)
        bias = (bias.detach() * (1 << (input_bits + weight_bits))).round().to(torch.int32)
        layers.append((weight, bias, conv.stride[0], shift))
    return layers


def predict(layers, frames):
    results = []
    with torch.inference_mode():
        for batch in np.array_split(frames, math.ceil(len(frames) / 64)):
            x = torch.from_numpy(batch[:, None].astype(np.float32)) - 128
            for i, (weight, bias, stride, shift) in enumerate(layers):
                x = F.conv2d(x, weight.float(), bias.float(), stride, weight.shape[-1] // 2)
                x = ((x + (1 << (shift - 1))) / (1 << shift)).floor()
                if i < len(LAYERS):
                    x.clamp_(0, 255)
            results.append(x.numpy().astype(np.int32))
    return np.concatenate(results)


def assess(pred, boxes):
    score = pred[:, 0].reshape(len(pred), -1)
    peak = score.argmax(axis=1)
    row, col = np.divmod(peak, WIDTH // STRIDE)
    logit, dx, dy, w, h = pred[np.arange(len(pred)), :, row, col].T
    center_x = (col + .5 + np.clip(dx, -128, 128) / 256) * STRIDE
    center_y = (row + .5 + np.clip(dy, -128, 128) / 256) * STRIDE
    w = (np.clip(w, 0, 256) / 256) ** 2 * WIDTH
    h = (np.clip(h, 0, 256) / 256) ** 2 * HEIGHT
    left, top, right, bottom = boxes.transpose(2, 0, 1)
    bw, bh = right - left, bottom - top
    annotation = (bw >= 4) & (bh >= 4)
    cx, cy, w, h = [v[:, None] for v in (center_x, center_y, w, h)]
    # The native record and GUI use a symmetric rectangle about the center.
    w = np.minimum(w, 2 * np.minimum(cx, WIDTH - .5 - cx))
    h = np.minimum(h, 2 * np.minimum(cy, HEIGHT - .5 - cy))
    overlap_w = np.maximum(0, np.minimum(right, cx + w / 2) - np.maximum(left, cx - w / 2))
    overlap_h = np.maximum(0, np.minimum(bottom, cy + h / 2) - np.maximum(top, cy - h / 2))
    overlap = overlap_w * overlap_h
    iou = overlap / np.maximum(1, w * h + bw * bh - overlap)
    return logit, (iou >= .5).any(1), annotation.any(1), (bw > 0).any(1)


def metrics(rows, threshold):
    score, located, usable, has_face = rows
    selected = score >= threshold
    return dict(threshold=int(threshold), localized=int((selected & located).sum()),
                face_images=int(usable.sum()), emitted=int(selected.sum()),
                empty_false=int((selected & ~has_face).sum()), empty_images=int((~has_face).sum()))


def calibrate(rows):
    scores = range(-384, 1025, 16)
    candidates = (metrics(rows, score) for score in scores)
    return max(candidates, key=lambda m: (m['empty_false'] <= .05 * m['empty_images'],
                                         2 * m['localized'] / max(1, m['face_images'] + m['emitted']),
                                         -m['empty_false']))


def export(path, layers, threshold, source='tools/face_af_train.py from Open Images bounding-box annotations'):
    lines = [f'/* Generated by {source}. */']
    for i, (weight, bias, _, _) in enumerate(layers):
        flat = weight.permute(0, 2, 3, 1).reshape(-1).tolist()
        lines.append(f'static const int8_t face_weights_{i}[] = {{')
        for j in range(0, len(flat), 24):
            lines.append('    ' + ', '.join(str(value) for value in flat[j:j + 24]) + ',')
        lines.extend(('};', f'static const int32_t face_bias_{i}[] = {{',
                      '    ' + ', '.join(str(value) for value in bias.tolist()), '};'))
    lines.append('static const struct face_layer face_layers[] = {')
    for i, (weight, _, stride, shift) in enumerate(layers):
        cout, cin, kernel, _ = weight.shape
        lines.append(f'    {{face_weights_{i}, face_bias_{i}, {cin}, {cout}, {kernel}, {stride}, {shift}}},')
    lines.extend(('};', f'enum {{ FACE_LOGIT_THRESHOLD = {threshold} }};', ''))
    path.write_text('\n'.join(lines), encoding='ascii')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dataset', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--epochs', type=int, default=30)
    args = parser.parse_args()
    torch.set_num_threads(6)
    cv2.setNumThreads(1)
    torch.manual_seed(7352)
    rng = np.random.default_rng(7352)
    data = np.load(args.dataset)
    frames, boxes = data['frames'], data['boxes']
    indices = rng.permutation(len(frames))
    count = min(500, len(frames) // 8)
    test, calibration, train = indices[:count], indices[count:2 * count], indices[2 * count:]
    network = model()
    optimizer = torch.optim.AdamW(network.parameters(), lr=.0025)
    scheduler = torch.optim.lr_scheduler.CosineAnnealingLR(optimizer, args.epochs, eta_min=.0002)
    best = -1.
    for epoch in range(1, args.epochs + 1):
        network.train()
        running = 0.
        for batch in np.array_split(rng.permutation(train), math.ceil(len(train) / 48)):
            pairs = [augment(frames[i], boxes[i], rng) for i in batch]
            samples, target = map(np.stack, zip(*pairs))
            optimizer.zero_grad(set_to_none=True)
            value = loss(network(torch.from_numpy(samples[:, None])), torch.from_numpy(target))
            value.backward()
            optimizer.step()
            running += float(value.detach()) * len(batch)
        scheduler.step()
        layers = quantize(network.eval())
        summary = calibrate(assess(predict(layers, frames[calibration]), boxes[calibration]))
        print(f'Epoch {epoch:02} loss {running / len(train):.3f} {summary}', flush=True)
        criterion = 2 * summary['localized'] / max(1, summary['face_images'] + summary['emitted'])
        if summary['empty_false'] > .05 * summary['empty_images']:
            criterion -= 1
        if criterion > best:
            best = criterion
            best_epoch, best_layers, best_summary = epoch, layers, summary
    threshold = best_summary['threshold']
    report = dict(epoch=best_epoch, train=len(train), calibration=best_summary,
                  test=metrics(assess(predict(best_layers, frames[test]), boxes[test]), threshold))
    export(args.output, best_layers, threshold)
    args.output.with_suffix('.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
