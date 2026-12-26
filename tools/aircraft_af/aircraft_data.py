"""Prepare fixed-point camera features and airplane bounding boxes."""
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'bird_cascade'))
from data import HEIGHT, WIDTH, features, gray, on_canvas


def fgvc(root):
    folder = root / 'fgvc-aircraft-2013b' / 'data'
    boxes = {}
    for line in (folder / 'images_box.txt').read_text(encoding='ascii').splitlines():
        key, x0, y0, x1, y1 = line.split()
        boxes[key] = [(int(x0) - 1, int(y0) - 1, int(x1), int(y1))]
    for split in ('train', 'val', 'test'):
        keys = (folder / f'images_{split}.txt').read_text(encoding='ascii').split()
        for key in keys:
            yield split, 'fgvc', folder / 'images' / f'{key}.jpg', boxes[key], 20


def coco(path, image_root):
    table = json.loads(path.read_bytes())
    category = next(c['id'] for c in table['categories'] if c['name'].lower() == 'airplane')
    boxes = defaultdict(list)
    for row in table['annotations']:
        if row['category_id'] == category and not row.get('iscrowd'):
            x, y, w, h = row['bbox']
            if min(w, h) > 0:
                boxes[row['image_id']].append((x, y, x + w, y + h))
    for image in table['images']:
        yield image_root / image['file_name'], boxes[image['id']]


def mbaod(root):
    folder = root / 'MBAOD'
    for split, label, image in (
        ('train', 'Train - V1 - Clean', 'Train - V1 - Clean'),
        ('val', 'Valid', 'Vaild'),
        ('test', 'Test - Clean', 'Test - Clean'),
    ):
        path = folder / 'Annotations' / 'COCO' / label / '_annotations.coco.json'
        for file, boxes in coco(path, folder / 'Images' / image):
            yield split, 'mbaod', file, boxes, 0


def ki4flight(root):
    folder = root / 'KI4Flight_public_dataset'
    for path, boxes in coco(folder / 'boundingboxes.json', folder):
        parts = path.relative_to(folder).parts
        # Both viewpoints of each flight stay in the same partition.
        split = 'train' if 'flight_1' in parts else 'test' if 'flight_2' in parts else 'val'
        yield split, 'ki4flight', path, boxes, 0


def load(row):
    _, _, path, boxes, banner = row
    image = gray(path)
    if image is None:
        raise ValueError(f'Cannot read {path}')
    if banner:
        image = image[:-banner]
    return image, boxes


def render(row, rng=None):
    image, boxes = load(row)
    zoom = rng.uniform(.78, 1) if rng is not None else 1.
    canvas, targets, _ = on_canvas(image, boxes, [], rng, zoom)
    targets[:, 0::2] = targets[:, 0::2].clip(0, WIDTH)
    targets[:, 1::2] = targets[:, 1::2].clip(0, HEIGHT)
    targets = targets[((targets[:, 2:] - targets[:, :2]) > 0).all(axis=1)]
    return canvas, targets


def prepare(root, cache, seed):
    cache.mkdir(parents=True, exist_ok=True)
    groups = defaultdict(list)
    for row in (*fgvc(root), *mbaod(root), *ki4flight(root)):
        groups[row[0]].append(row)
    rng = np.random.default_rng(seed)
    stats = {}
    for split, rows in groups.items():
        sources = sorted({row[1] for row in rows})
        metadata = [{'source': row[1], 'file': str(row[2].relative_to(root))} for row in rows]
        max_boxes = max(len(row[3]) for row in rows)
        pixels = np.lib.format.open_memmap(cache / f'{split}-x.npy', mode='w+', dtype=np.int16,
                                           shape=(len(rows), 5, HEIGHT // 8, WIDTH // 8))
        targets = np.lib.format.open_memmap(cache / f'{split}-y.npy', mode='w+', dtype=np.float32,
                                            shape=(len(rows), max_boxes, 4))
        seeds = rng.integers(0, 2**32, size=len(rows))

        def sample(index):
            augment = np.random.default_rng(seeds[index]) if split == 'train' and seeds[index] % 2 else None
            canvas, boxes = render(rows[index], augment)
            return features(canvas, 8), boxes

        counts = Counter()
        with ThreadPoolExecutor(max_workers=8) as pool:
            for first in range(0, len(rows), 256):
                for i, (image, boxes) in enumerate(pool.map(sample, range(first, min(first+256, len(rows)))), first):
                    pixels[i] = image
                    targets[i, :len(boxes)] = boxes
                    counts[rows[i][1], bool(len(boxes))] += 1
        pixels.flush()
        targets.flush()
        stats[split] = {key: dict(positive=counts[key, True], negative=counts[key, False]) for key in sources}
        (cache / f'{split}.json').write_text(json.dumps(metadata, ensure_ascii=False), encoding='utf-8')
        print(split, stats[split], 'max boxes', max_boxes, flush=True)
    return stats


if __name__ == '__main__':
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dataset', type=Path)
    parser.add_argument('cache', type=Path)
    args = parser.parse_args()
    stats = prepare(args.dataset, args.cache, seed=72)
    (args.cache / 'dataset.json').write_text(json.dumps(stats, indent=2) + '\n', encoding='ascii')
