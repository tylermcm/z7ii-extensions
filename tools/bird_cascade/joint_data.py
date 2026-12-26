"""Prepare full-frame gray images and separate body and head targets."""

import argparse
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import cv2
import numpy as np

from data import (HEIGHT, MAX_BOXES, WIDTH, box_targets, cub_holdout, cub_index,
                  gbdd_index, gray, landmark, on_canvas, video_frames, video_labels, xyxy)
from supplement import MBAOD_SETS, mbaod_index


def load(path):
    image = gray(path)
    if image is None:
        raise ValueError(f'Cannot decode {path}')
    return image


def pack(frame, boxes, head=(-1, -1, 0)):
    return frame, np.r_[box_targets(boxes).ravel(), np.asarray(head, np.float32)]


def composite(image, boxes, marks, background, rng, zoom):
    h, w = image.shape
    factor = min(WIDTH / w, HEIGHT / h) * zoom
    dw, dh = max(1, round(w * factor)), max(1, round(h * factor))
    x, y = rng.integers((0, 0), (WIDTH - dw + 1, HEIGHT - dh + 1))
    frame = background.copy()
    frame[y:y+dh, x:x+dw] = cv2.resize(image, (dw, dh), interpolation=cv2.INTER_AREA)
    boxes = boxes * [dw/w, dh/h, dw/w, dh/h] + [x, y, x, y]
    marks = np.asarray(marks).reshape(-1, 2) * [dw/w, dh/h] + [x, y]
    return pack(frame, boxes, landmark(marks))


def choose(rows, count, rng):
    return [rows[i] for i in rng.permutation(len(rows))[:count]]


def save(out, name, rows, count):
    pixels = np.lib.format.open_memmap(out/f'{name}-x.npy', 'w+', np.uint8, (count, HEIGHT, WIDTH))
    labels = np.lib.format.open_memmap(out/f'{name}-y.npy', 'w+', np.float32, (count, 4*MAX_BOXES+3))
    used = 0
    for used, (frame, points) in enumerate(rows, start=1):
        pixels[used-1], labels[used-1] = frame, points
    pixels.flush()
    labels.flush()
    (out/f'{name}-count.txt').write_text(f'{used}\n', encoding='ascii')
    print(name, used, flush=True)


def prepare(root, out):
    rng = np.random.default_rng(72144)
    cub = cub_index(root/'CUB_200_2011')
    cub_train = [row for row in cub if row[-1]]
    aerial = {name: mbaod_index(root/'MBAOD', name) for name in (MBAOD_SETS[0], *MBAOD_SETS[2:])}

    def source_key(record):
        return record[0].name.lower().split('.rf.')[0]

    heldout = {source_key(row) for name in MBAOD_SETS[2:] for row in aerial[name]}
    aerial_train = [row for row in aerial[MBAOD_SETS[0]] if source_key(row) not in heldout]
    aerial_empty = choose([row for row in aerial_train if not len(row[1])], 3500, rng)
    aerial_birds = [row for row in aerial_train if len(row[1])]
    backgrounds = aerial_empty[:1024]

    def aerial_row(row):
        path, boxes = row
        frame, boxes, _ = on_canvas(load(path), boxes, [])
        return pack(frame, boxes)

    with ThreadPoolExecutor(max_workers=8) as pool:
        background_rows = list(pool.map(aerial_row, backgrounds))
        save(out, 'aerial-background-train', background_rows, len(background_rows))
        back = [frame for frame, _ in background_rows]

        def cub_rows(row):
            key, path, boxes, marks, _ = row
            r = np.random.default_rng(key)
            image = load(path)
            frame, rects, points = on_canvas(image, boxes, marks, r, r.uniform(.80, 1.))
            return [pack(frame, rects, landmark(points)),
                    composite(image, boxes, marks, back[r.integers(len(back))], r,
                              np.exp(r.uniform(np.log(.12), 0.)))]

        train = [row for i, row in enumerate(cub_train) if i % 7]
        save(out, 'cub-train', (item for pair in pool.map(cub_rows, train) for item in pair), 2*len(train))

        def cub_eval(row):
            result = cub_holdout(row)
            if result is not None:
                return pack(*result)
            frame, boxes, _ = on_canvas(load(row[1]), row[2], [])
            return pack(frame, boxes)

        for name, rows in (('cub-cal', cub_train[::7]), ('cub-test', [row for row in cub if not row[-1]])):
            save(out, name, pool.map(cub_eval, rows), len(rows))

        def aerial_composite(item):
            index, (path, boxes) = item
            r = np.random.default_rng(index+72144)
            return composite(load(path), boxes, [], back[r.integers(len(back))], r,
                             np.exp(r.uniform(np.log(.12), 0.)))

        save(out, 'aerial-train', _aerial_train(pool, aerial_row, aerial_composite, aerial_birds, aerial_empty),
             len(aerial_birds)+len(aerial_empty)+len(backgrounds))
        for name, split in zip(('aerial-cal', 'aerial-test'), MBAOD_SETS[2:], strict=True):
            rows = aerial[split]
            save(out, name, pool.map(aerial_row, rows), len(rows))

        gbdd, _ = gbdd_index(root/'GBDD1433-2023')
        species = defaultdict(list)
        for row in gbdd:
            species[row[-1]].append(row)
        records = [row for group in species.values() for row in choose(group, 6, rng)]

        def gbdd_row(row):
            key, path, fallback, boxes, _ = row
            image = gray(path) if path.is_file() else gray(fallback)
            if image is not None:
                r = np.random.default_rng(key)
                return composite(image, xyxy(boxes), [], back[r.integers(len(back))], r, r.uniform(.22, 1.))

        save(out, 'gbdd-train', (row for row in pool.map(gbdd_row, records) if row is not None), len(records))


def _aerial_train(pool, scene, composite_row, birds, empty):
    yield from pool.map(scene, birds + empty)
    yield from pool.map(composite_row, enumerate(empty[:1024]))


def video(root, out, train_step):
    labels = video_labels(root)
    train = sorted((root/'videos/train').glob('*.mp4'))
    test = sorted((root/'videos/val').glob('*.mp4'))
    if len(train) != 400 or len(test) != 83:
        raise ValueError(f'Expected 400/83 FBD clips, found {len(train)}/{len(test)}')
    reserved = set(np.random.default_rng(60).choice(len(train), 60, replace=False))
    with ThreadPoolExecutor(max_workers=8) as pool:
        for name, clips, step in (
            ('video-train', [p for i, p in enumerate(train) if i not in reserved], train_step),
            ('video-cal', [p for i, p in enumerate(train) if i in reserved], 8),
            ('video-test', test, 8),
        ):
            def read(path):
                return [pack(frame, boxes) for frame, boxes in video_frames(path, labels[path.stem], step)]

            count = sum(max(labels[p.stem])//step+1 for p in clips)
            save(out, name, (row for rows in pool.map(read, clips) for row in rows), count)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dataset', type=Path)
    parser.add_argument('out', type=Path)
    parser.add_argument('--video', action='store_true')
    parser.add_argument('--video-train-step', type=int, default=4)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    if args.video:
        video(args.dataset/'FBD-SV-2024', args.out, args.video_train_step)
    else:
        prepare(args.dataset, args.out)
