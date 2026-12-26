"""Prepare grayscale car boxes and non-vehicle backgrounds for Z72 AF."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import sys

import cv2
import numpy as np
from scipy.io import loadmat

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from bird_cascade.data import HEIGHT, WIDTH, features, gray, on_canvas


def compcars(root, rng, limit):
    holdout = set((root / 'train_test_split/classification/test.txt').read_text().splitlines())
    labels = root / 'label'
    train = sorted(p.relative_to(labels).with_suffix('.jpg').as_posix() for p in labels.rglob('*.txt'))
    train = [p for p in train if p not in holdout]
    train = [train[i] for i in rng.permutation(len(train))[:limit + 1800]]

    def rows(names):
        return [(root / 'image' / name, (labels / name).with_suffix('.txt')) for name in names]

    return rows(train[1800:]), rows(train[:1800]), rows(sorted(holdout))


def stanford(root, rng):
    def rows(split):
        annotation = root / f'devkit/cars_{split}_annos.mat'
        records = loadmat(annotation, simplify_cells=True)['annotations']
        image_dir = root / f'cars_{split}'
        return [(image_dir / r['fname'], tuple(r['bbox_' + k] for k in ('x1', 'y1', 'x2', 'y2')))
                for r in records]

    train = rows('train')
    train = [train[i] for i in rng.permutation(len(train))]
    return train[1000:], train[:1000], rows('test')


def backgrounds(root, rng):
    for annotation, folder, count in (('Train - V1 - Clean', 'Train - V1 - Clean', 14000),
                                      ('Valid', 'Vaild', 1800), ('Test - Clean', 'Test - Clean', 3519)):
        source = root / 'Annotations/COCO' / annotation / '_annotations.coco.json'
        images = json.loads(source.read_bytes())['images']
        names = sorted({row['file_name'] for row in images})
        yield [(root / 'Images' / folder / names[i], None) for i in rng.permutation(len(names))[:count]]


def view(image, box, rng):
    """Vary field of view without distorting the subject or using a solid border exclusively."""
    if rng.random() < .30:
        return on_canvas(image, box, [], rng, rng.uniform(.55, 1.))[:2]
    height, width = image.shape
    cut_w = min(width, round(height * WIDTH / HEIGHT))
    cut_h = min(height, round(width * HEIGHT / WIDTH))
    zoom = rng.uniform(.60, 1.)
    if len(box):
        span = box[0, 2:] - box[0, :2]
        zoom = min(1., max(zoom, .8 * span[0] / cut_w, .8 * span[1] / cut_h))
        cx, cy = box[0].reshape(2, 2).mean(0)
    else:
        cx, cy = width / 2, height / 2
    w, h = max(1, round(cut_w * zoom)), max(1, round(cut_h * zoom))
    x = int(np.clip(cx - w * rng.uniform(.30, .70), 0, width - w))
    y = int(np.clip(cy - h * rng.uniform(.30, .70), 0, height - h))
    if len(box):
        box = np.clip(box - [x, y, x, y], 0, [w, h, w, h])
        box *= [WIDTH / w, HEIGHT / h, WIDTH / w, HEIGHT / h]
    return cv2.resize(image[y:y+h, x:x+w], (WIDTH, HEIGHT), interpolation=cv2.INTER_AREA), box


def prepare(rows, output, name):
    training = name == 'train'
    size = len(rows)
    targets = np.lib.format.open_memmap(output / f'{name}-boxes.npy', 'w+', np.float32, (size, 4))
    inputs = np.lib.format.open_memmap(output / f'{name}-x.npy', 'w+', np.int16,
                                      (size, 5, HEIGHT // 8, WIDTH // 8))
    tiles = None
    if training:
        tiles = np.lib.format.open_memmap(output / 'train-tiles.npy', 'w+', np.int16,
                                         (size, 5, HEIGHT // 16, WIDTH // 16))
    else:
        frames = np.lib.format.open_memmap(output / f'{name}-frames.npy', 'w+', np.uint8, (size, HEIGHT, WIDTH))

    def read(item):
        i, (path, box) = item
        image = gray(path)
        if image is None:
            return None
        if isinstance(box, Path):
            fields = box.read_text(encoding='ascii').split()
            if len(fields) != 6 or fields[1] != '1':
                return None
            box = tuple(map(int, fields[2:]))
        label = np.empty((0, 4), np.float32)
        if box is not None:
            h, w = image.shape
            label = np.clip([[box[0] - 1, box[1] - 1, box[2], box[3]]], 0, [w, h, w, h]).astype(np.float32)
            if (label[0, 2:] - label[0, :2]).min() < 2:
                return None
        if training:
            frame, label = view(image, label, np.random.default_rng(72 + i))
        else:
            frame, label, _ = on_canvas(image, label, [])
        if label.size and (label[0, 2:] - label[0, :2]).min() < 2:
            return None
        return frame, features(frame, 8), label[0] if label.size else 0

    count = 0
    with ThreadPoolExecutor(max_workers=10) as pool:
        for start in range(0, size, 2048):
            chunk = rows[start:start+2048]
            for result in pool.map(read, enumerate(chunk, start)):
                if result is None:
                    continue
                frame, feature, target = result
                inputs[count] = feature
                targets[count] = target
                if tiles is not None:
                    tiles[count] = features(cv2.resize(frame, (WIDTH//2, HEIGHT//2), interpolation=cv2.INTER_AREA), 8)
                else:
                    frames[count] = frame
                count += 1
            if start % 16384 == 0:
                print(f'{name}: {count}/{size}', flush=True)
    inputs.flush()
    targets.flush()
    (tiles if training else frames).flush()
    positives = int(np.count_nonzero(targets[:count, 2]))
    if not count or count < .95 * size:
        raise ValueError(f'{name}: could only decode {count} of {size} inputs')
    return dict(rows=count, positives=positives, negatives=count - positives, skipped=size - count)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dataset', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--compcars-train', type=int, default=80000)
    args = parser.parse_args()
    root = args.dataset
    args.output.mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(72)
    comp = compcars(root / 'CompCars/data', rng, args.compcars_train)
    stan = stanford(root / 'StanfordCars', rng)
    neg = list(backgrounds(args.dataset / 'MBAOD', rng))
    train = comp[0] + stan[0] + neg[0]
    splits = {'train': [train[i] for i in rng.permutation(len(train))],
              'cal-compcars': comp[1], 'cal-stanford': stan[1], 'cal-background': neg[1],
              'test-compcars': comp[2], 'test-stanford': stan[2], 'test-background': neg[2]}
    stats = {name: prepare(rows, args.output, name) for name, rows in splits.items()}
    stats['train_sources_requested'] = dict(compcars=len(comp[0]), stanford=len(stan[0]), mbaod=len(neg[0]))
    (args.output / 'data.json').write_text(json.dumps(stats, indent=2) + '\n', encoding='ascii')
    print(stats, flush=True)


if __name__ == '__main__':
    main()
