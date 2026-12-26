"""Prepare fixed-point camera features and cat/dog bounding boxes."""
import argparse
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import sys
import xml.etree.ElementTree as ET

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'bird_cascade'))
from data import HEIGHT, WIDTH, features, gray, on_canvas

ALL_SOURCES = ('oxford_pet', 'stanford_dogs', 'tsinghua_dogs', 'coco')


def stable_bucket(key, modulo):
    digest = hashlib.blake2b(str(key).encode('utf-8'), digest_size=4).digest()
    return int.from_bytes(digest, 'little') % modulo


def parse_voc_boxes(path, tags=('bndbox',)):
    tree = ET.parse(path)
    root = tree.getroot()
    boxes = []
    for obj in root.findall('object'):
        for tag in tags:
            node = obj.find(tag)
            if node is None:
                continue
            vals = [node.findtext(name) for name in ('xmin', 'ymin', 'xmax', 'ymax')]
            if any(v is None for v in vals):
                continue
            x0, y0, x1, y1 = (float(v) for v in vals)
            if x1 > x0 and y1 > y0:
                boxes.append((x0, y0, x1, y1))
    return boxes


def trimap_box(path):
    mask = gray(path)
    if mask is None:
        return []
    ys, xs = np.nonzero(mask == 1)
    if not len(xs):
        return []
    x0, x1 = int(xs.min()), int(xs.max()) + 1
    y0, y1 = int(ys.min()), int(ys.max()) + 1
    return [(x0, y0, x1, y1)] if x1 > x0 and y1 > y0 else []


def oxford_pet(root, target):
    folder = root / 'oxford-iiit-pet'
    images = folder / 'images'
    ann = folder / 'annotations'
    for list_name, default_split in (('trainval.txt', 'train'), ('test.txt', 'test')):
        list_path = ann / list_name
        if not list_path.exists():
            continue
        for line in list_path.read_text(encoding='utf-8').splitlines():
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            stem, _, species_id, _ = line.split()
            image_path = images / f'{stem}.jpg'
            if not image_path.exists():
                continue
            if target == 'head':
                xml_path = ann / 'xmls' / f'{stem}.xml'
                if not xml_path.exists():
                    continue
                boxes = parse_voc_boxes(xml_path, ('bndbox',))
                if not boxes:
                    continue
            else:
                mask_path = ann / 'trimaps' / f'{stem}.png'
                if not mask_path.exists():
                    continue
                boxes = trimap_box(mask_path)
                if not boxes:
                    continue
            split = 'test' if default_split == 'test' else ('val' if stable_bucket(stem, 5) == 0 else 'train')
            species = 'cat' if species_id == '1' else 'dog'
            yield split, 'oxford_pet', species, image_path, boxes


def stanford_dogs(root, target):
    if target != 'body':
        return
    from scipy.io import loadmat

    folder = root / 'stanford-dogs'
    images = folder / 'Images'
    ann = folder / 'Annotation'
    for mat_name, default_split in (('train_list.mat', 'train'), ('test_list.mat', 'test')):
        mat_path = folder / mat_name
        if not mat_path.exists():
            continue
        file_list = loadmat(str(mat_path))['file_list'].ravel()
        for entry in file_list:
            rel = str(entry[0])
            image_path = images / rel
            xml_path = ann / Path(rel).with_suffix('')
            if not image_path.exists() or not xml_path.exists():
                continue
            boxes = parse_voc_boxes(xml_path, ('bndbox',))
            if not boxes:
                continue
            if default_split == 'test':
                split = 'test'
            else:
                split = 'val' if stable_bucket(rel, 20) < 3 else 'train'
            yield split, 'stanford_dogs', 'dog', image_path, boxes


def _find_tsinghua_paths(folder):
    image_dir = None
    for candidate in ('low-resolution', 'high-resolution', 'images', 'Images'):
        p = folder / candidate
        if p.is_dir():
            image_dir = p
            break
    ann_dir = None
    for candidate in ('low-annotations', 'high-annotations', 'annotations', 'Annotations'):
        p = folder / candidate
        if p.is_dir():
            ann_dir = p
            break
    return image_dir, ann_dir


def _read_list(folder, names):
    for name in names:
        p = folder / name
        if p.exists():
            return [line.strip() for line in p.read_text(encoding='utf-8').splitlines() if line.strip()]
    return None


def tsinghua_dogs(root, target):
    folder = root / 'tsinghua-dogs'
    image_dir, ann_dir = _find_tsinghua_paths(folder)
    if image_dir is None or ann_dir is None:
        return
    tag = 'headbndbox' if target == 'head' else 'bodybndbox'
    train_list = _read_list(folder, ('train.lst', 'TrainAndValList/train.lst', 'train.txt'))
    val_list = _read_list(folder, ('validation.lst', 'val.lst', 'TrainAndValList/validation.lst', 'val.txt'))
    test_list = _read_list(folder, ('test.lst', 'test.txt'))

    entries = []
    if train_list is not None or val_list is not None:
        for rel in (train_list or ()):
            entries.append(('train', rel))
        for rel in (val_list or ()):
            split = 'val' if (test_list is not None or stable_bucket(rel, 2) == 0) else 'test'
            entries.append((split, rel))
        for rel in (test_list or ()):
            entries.append(('test', rel))
    else:
        for xml_path in sorted(ann_dir.rglob('*.xml')):
            rel = str(xml_path.relative_to(ann_dir).with_suffix(''))
            bucket = stable_bucket(rel, 10)
            split = 'train' if bucket < 8 else ('val' if bucket == 8 else 'test')
            entries.append((split, rel))

    for split, rel in entries:
        rel_path = Path(rel)
        xml_path = ann_dir / (rel_path if rel_path.suffix == '.xml' else rel_path.with_suffix('.xml'))
        if not xml_path.exists():
            xml_path = ann_dir / (rel + '.xml')
        if not xml_path.exists():
            continue
        image_path = image_dir / rel_path
        if not image_path.exists():
            for ext in ('.jpg', '.jpeg', '.png'):
                candidate = (image_dir / rel_path).with_suffix(ext)
                if candidate.exists():
                    image_path = candidate
                    break
        if not image_path.exists():
            continue
        boxes = parse_voc_boxes(xml_path, (tag,))
        if not boxes:
            continue
        yield split, 'tsinghua_dogs', 'dog', image_path, boxes


def coco(root, target, max_train_neg=4000, max_eval_neg=1000, seed=72):
    folder = root / 'coco'
    ann_dir = folder / 'annotations'
    rng = np.random.default_rng(seed)
    for split_file, img_folder, is_val in (
        ('instances_train2017.json', 'train2017', False),
        ('instances_val2017.json', 'val2017', True),
    ):
        ann_path = ann_dir / split_file
        img_dir = folder / img_folder
        if not ann_path.exists() or not img_dir.is_dir():
            continue
        table = json.loads(ann_path.read_bytes())
        cat_map = {c['id']: c['name'].lower() for c in table['categories'] if c['name'].lower() in ('cat', 'dog')}
        boxes_by_id = defaultdict(list)
        species_by_id = defaultdict(set)
        for row in table['annotations']:
            name = cat_map.get(row['category_id'])
            if name is None or row.get('iscrowd'):
                continue
            x, y, w, h = row['bbox']
            if min(w, h) > 0:
                boxes_by_id[row['image_id']].append((x, y, x + w, y + h))
                species_by_id[row['image_id']].add(name)

        negatives = {'train': [], 'val': [], 'test': []}
        for image in table['images']:
            image_id = image['id']
            file_path = img_dir / image['file_name']
            if not file_path.exists():
                continue
            split = ('val' if image_id % 2 == 0 else 'test') if is_val else 'train'
            boxes = boxes_by_id.get(image_id)
            if boxes:
                # Only use COCO body boxes for body mode; head mode uses COCO solely for background negatives.
                if target == 'body':
                    names = species_by_id[image_id]
                    species = next(iter(names)) if len(names) == 1 else 'cat+dog'
                    yield split, 'coco', species, file_path, boxes
            else:
                negatives[split].append((split, 'coco', 'none', file_path, []))

        for split, rows in negatives.items():
            cap = max_train_neg if split == 'train' else max_eval_neg
            if cap is not None and len(rows) > cap:
                indices = np.sort(rng.choice(len(rows), size=cap, replace=False))
                rows = [rows[i] for i in indices]
            for row in rows:
                yield row


def detect_sources(root, target):
    found = []
    if (root / 'oxford-iiit-pet' / 'annotations').is_dir():
        found.append('oxford_pet')
    if target == 'body' and (root / 'stanford-dogs' / 'Images').is_dir():
        found.append('stanford_dogs')
    img_dir, ann_dir = _find_tsinghua_paths(root / 'tsinghua-dogs')
    if img_dir is not None and ann_dir is not None:
        found.append('tsinghua_dogs')
    if (root / 'coco' / 'annotations').is_dir():
        found.append('coco')
    return found


def iter_rows(root, target, sources, max_train_neg, max_eval_neg, seed):
    if 'oxford_pet' in sources:
        yield from oxford_pet(root, target)
    if 'stanford_dogs' in sources:
        yield from stanford_dogs(root, target)
    if 'tsinghua_dogs' in sources:
        yield from tsinghua_dogs(root, target)
    if 'coco' in sources:
        yield from coco(root, target, max_train_neg, max_eval_neg, seed)


def render(row, rng=None):
    _, _, _, path, boxes = row
    image = gray(path)
    if image is None:
        raise ValueError(f'Cannot read {path}')
    zoom = rng.uniform(.78, 1) if rng is not None else 1.
    canvas, targets, _ = on_canvas(image, boxes, [], rng, zoom)
    targets[:, 0::2] = targets[:, 0::2].clip(0, WIDTH)
    targets[:, 1::2] = targets[:, 1::2].clip(0, HEIGHT)
    targets = targets[((targets[:, 2:] - targets[:, :2]) > 0).all(axis=1)]
    return canvas, targets


def cap_rows(groups, limit, seed):
    if limit is None:
        return groups
    rng = np.random.default_rng(seed)
    capped = {}
    for split, rows in groups.items():
        by_source = defaultdict(list)
        for row in rows:
            by_source[row[1]].append(row)
        kept = []
        for source, items in sorted(by_source.items()):
            if len(items) > limit:
                indices = np.sort(rng.choice(len(items), size=limit, replace=False))
                items = [items[i] for i in indices]
            kept.extend(items)
        capped[split] = kept
    return capped


def prepare(root, cache, target='body', sources=('auto',), max_train_neg=4000, max_eval_neg=1000,
            limit=None, seed=72, workers=8):
    cache.mkdir(parents=True, exist_ok=True)
    selected = detect_sources(root, target) if list(sources) == ['auto'] else list(sources)
    if not selected:
        raise ValueError(f'No supported pet datasets found under {root}')
    groups = defaultdict(list)
    for row in iter_rows(root, target, selected, max_train_neg, max_eval_neg, seed):
        groups[row[0]].append(row)
    if not groups:
        raise ValueError(f'No usable samples found for target={target}, sources={selected} under {root}')
    groups = cap_rows(groups, limit, seed)
    rng = np.random.default_rng(seed)
    stats = {'target': target, 'sources': selected, 'splits': {}}
    for split in ('train', 'val', 'test'):
        rows = groups.get(split)
        if not rows:
            continue
        present_sources = sorted({row[1] for row in rows})
        metadata = [{'source': row[1], 'species': row[2], 'file': str(row[3].relative_to(root))} for row in rows]
        max_boxes = max(1, max(len(row[4]) for row in rows))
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
        with ThreadPoolExecutor(max_workers=workers) as pool:
            for first in range(0, len(rows), 256):
                for i, (image, boxes) in enumerate(pool.map(sample, range(first, min(first + 256, len(rows)))), first):
                    pixels[i] = image
                    if len(boxes):
                        targets[i, :len(boxes)] = boxes
                    counts[rows[i][1], bool(len(boxes))] += 1
        pixels.flush()
        targets.flush()
        stats['splits'][split] = {
            key: dict(positive=counts[key, True], negative=counts[key, False]) for key in present_sources
        }
        (cache / f'{split}.json').write_text(json.dumps(metadata, ensure_ascii=False), encoding='utf-8')
        print(split, stats['splits'][split], 'max boxes', max_boxes, flush=True)
    return stats


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dataset', type=Path)
    parser.add_argument('cache', type=Path)
    parser.add_argument('--target', choices=('body', 'head'), default='body')
    parser.add_argument('--sources', nargs='+', choices=('auto', *ALL_SOURCES), default=['auto'])
    parser.add_argument('--max-train-neg', type=int, default=4000)
    parser.add_argument('--max-eval-neg', type=int, default=1000)
    parser.add_argument('--limit', type=int, help='Optional per-split, per-source sample cap for smoke tests')
    parser.add_argument('--seed', type=int, default=72)
    parser.add_argument('--workers', type=int, default=8, help='Workers used to render the fixed-point feature cache')
    args = parser.parse_args()
    stats = prepare(args.dataset, args.cache, target=args.target, sources=args.sources,
                    max_train_neg=args.max_train_neg, max_eval_neg=args.max_eval_neg,
                    limit=args.limit, seed=args.seed, workers=args.workers)
    (args.cache / 'dataset.json').write_text(json.dumps(stats, indent=2) + '\n', encoding='ascii')
