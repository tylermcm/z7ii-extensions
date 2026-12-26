"""Prepare grayscale inputs and preserve the bird AF dataset splits."""
import argparse
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import re
import subprocess
import xml.etree.ElementTree as ET

import cv2
import numpy as np


WIDTH, HEIGHT = 384, 256
CROP = 64
MAX_BOXES = 16
HEAD_PARTS = {'beak', 'crown', 'forehead', 'left eye', 'right eye', 'nape', 'throat'}
ROCK_DOVE_HOLDOUT = {9465, 1001549, 13416, 1001555, 1159950, 1159946}
cv2.setNumThreads(1)


def gray(path):
    try:
        return cv2.imdecode(np.fromfile(path, np.uint8), cv2.IMREAD_GRAYSCALE)
    except (OSError, cv2.error):
        return None


def features(image, stride):
    """Four quadrant means and max-minus-min, as signed Q9 camera inputs."""
    height, width = image.shape
    side = stride // 2
    cells = image.reshape(height // stride, 2, side, width // stride, 2, side)
    means = cells.sum((2, 5), dtype=np.int16).transpose(1, 3, 0, 2)
    means = means.reshape(4, height // stride, width // stride) * 4 // side**2 - 512
    span = cells.max((1, 2, 4, 5)).astype(np.int16) - cells.min((1, 2, 4, 5))
    return np.concatenate((means, span[None] * 4), axis=0)


def on_canvas(image, boxes, points, rng=None, zoom=1.):
    height, width = image.shape
    scale = min(WIDTH / width, HEIGHT / height) * zoom
    w, h = max(1, round(width * scale)), max(1, round(height * scale))
    left = (WIDTH - w) // 2 if rng is None else int(rng.integers(WIDTH - w + 1))
    top = (HEIGHT - h) // 2 if rng is None else int(rng.integers(HEIGHT - h + 1))
    resized = cv2.resize(image, (w, h), interpolation=cv2.INTER_AREA)
    mode = cv2.BORDER_REPLICATE if rng is None or rng.random() < .5 else cv2.BORDER_CONSTANT
    canvas = cv2.copyMakeBorder(resized, top, HEIGHT - h - top, left, WIDTH - w - left,
                               mode, value=int(resized.mean()))
    boxes = np.asarray(boxes, np.float32).reshape(-1, 4)
    boxes = boxes * [w / width, h / height, w / width, h / height] + [left, top, left, top]
    points = np.asarray(points, np.float32).reshape(-1, 2) * [w / width, h / height] + [left, top]
    return canvas, boxes, points


def crop_at(image, x, y, step):
    extent = CROP * step
    left = int(np.clip(int(x) - extent // 2, 0, WIDTH - extent))
    top = int(np.clip(int(y) - extent // 2, 0, HEIGHT - extent))
    return image[top:top + extent:step, left:left + extent:step], left, top


def xyxy(boxes):
    value = np.asarray(boxes, np.float32).reshape(-1, 4).copy()
    value[:, 2:] += value[:, :2]
    return value


def cub_index(root):
    def rows(path):
        return (root / path).read_text(encoding='utf-8').splitlines()

    paths = {int(i): p for i, p in (row.split(maxsplit=1) for row in rows('images.txt'))}
    split = {int(i): bool(int(t)) for i, t in map(str.split, rows('train_test_split.txt'))}
    parts = {int(i): p for i, p in (row.split(maxsplit=1) for row in rows('parts/parts.txt'))}
    boxes = {int(i): xyxy([list(map(float, box))]) for i, *box in map(str.split, rows('bounding_boxes.txt'))}
    points = defaultdict(list)
    for i, p, x, y, visible in map(str.split, rows('parts/part_locs.txt')):
        if visible == '1' and parts[int(p)] in HEAD_PARTS:
            points[int(i)].append((float(x) - 1, float(y) - 1))
    return [(i, root / 'images' / path, boxes[i], points[i], split[i]) for i, path in sorted(paths.items())]


def landmark(points):
    if len(points) < 3:
        return np.array([-1, -1, 0], np.float32)
    return np.r_[points.mean(0), np.clip(np.ptp(points, axis=0).max() + 4, 6, 72)].astype(np.float32)


def cub_holdout(row):
    """Match the archived direct-head holdout canvas and head labels."""
    i, path, boxes, points, _ = row
    image = gray(path)
    if image is None or len(points) < 3:
        return None
    h, w = image.shape
    scale = min(WIDTH / w, HEIGHT / h)
    dw, dh = round(w * scale), round(h * scale)
    left, top = (WIDTH - dw) // 2, (HEIGHT - dh) // 2
    resized = cv2.resize(image, (dw, dh), interpolation=cv2.INTER_AREA)
    mode = cv2.BORDER_REPLICATE if i % 3 else cv2.BORDER_CONSTANT
    canvas = cv2.copyMakeBorder(resized, top, HEIGHT - dh - top, left, WIDTH - dw - left,
                               mode, value=int(resized.mean()))
    box = boxes * [dw / w, dh / h, dw / w, dh / h] + [left, top, left, top]
    truth = landmark(np.asarray(points) * [dw / w, dh / h] + [left, top])
    return canvas, box, truth


def gbdd_index(root):
    files, boxes = {}, defaultdict(list)
    for source in sorted((root / 'annotaions').glob('*.json')):
        content = json.loads(source.read_bytes())
        files.update((row['id'], row['file_name']) for row in content['images'])
        for row in content['annotations']:
            if not row['iscrowd'] and min(row['bbox'][2:]) > 1:
                boxes[row['image_id']].append(row['bbox'])
    species = defaultdict(list)
    for i, name in sorted(files.items()):
        species[int(name.split('.', 1)[0])].append(i)
    image_root = root / 'images_mhx/images_mhx'
    dirs = {int(match[0]): p for p in image_root.iterdir()
            if p.is_dir() and (match := re.match(r'\d+', p.name))}
    rng = np.random.default_rng(1433)
    train, heldout = [], []
    for category, ids in sorted(species.items()):
        shuffled = rng.permutation(ids).tolist()
        n = max(1, len(ids) // 25) if len(ids) > 2 else 0
        reserved = ROCK_DOVE_HOLDOUT if category == 1248 else set(shuffled[:n])
        for i in shuffled:
            if not boxes[i]:
                continue
            name = files[i]
            canonical = image_root / name
            fallback = dirs.get(category, canonical.parent) / canonical.name
            record = (i, canonical, fallback, boxes[i], category)
            (heldout if i in reserved else train).append(record)
    return train, heldout


def gbdd_frame(record, training):
    i, canonical, fallback, boxes, _ = record
    image = gray(canonical)
    if image is None and fallback != canonical:
        image = gray(fallback)
    if image is None:
        return None
    rng = np.random.default_rng(i)
    zoom = rng.uniform(.35, 1.) if training else rng.uniform(.65, 1.)
    frame, boxes, _ = on_canvas(image, xyxy(boxes), [], rng, zoom)
    return frame, boxes


def video_labels(root):
    raw = subprocess.run(['7z', 'x', '-so', str(root / 'VID/labels.rar'), '*.xml', '-r'],
                         check=True, capture_output=True).stdout
    clips = defaultdict(dict)
    for match in re.finditer(rb'<annotation>.*?</annotation>', raw, re.S):
        frame = ET.fromstring(match[0])
        w, h = (int(frame.findtext(f'size/{key}')) for key in ('width', 'height'))
        scale = min(288 / w, 208 / h)
        dw, dh = round(w * scale), round(h * scale)
        left, top = 48 + (288 - dw) // 2, 24 + (208 - dh) // 2
        boxes = []
        for obj in frame.findall('object'):
            x0, y0, x1, y1 = [int(obj.findtext(f'bndbox/{key}')) for key in ('xmin', 'ymin', 'xmax', 'ymax')]
            boxes.append([left + round(x0 * dw / w), top + round(y0 * dh / h),
                          left + round(x1 * dw / w), top + round(y1 * dh / h)])
        clips[frame.findtext('folder')][int(frame.findtext('filename'))] = (dw, dh, left, top, boxes)
    return clips


def video_frames(path, labels, step):
    cap = cv2.VideoCapture(str(path), cv2.CAP_FFMPEG, [cv2.CAP_PROP_N_THREADS, 1])
    try:
        for i in range(max(labels) + 1):
            if not cap.grab():
                raise ValueError(f'{path} ended before annotation {i}')
            if i % step:
                continue
            ok, picture = cap.retrieve()
            if not ok:
                raise ValueError(f'{path} could not decode {i}')
            dw, dh, x, y, boxes = labels[i]
            small = cv2.resize(cv2.cvtColor(picture, cv2.COLOR_BGR2GRAY), (dw, dh), interpolation=cv2.INTER_AREA)
            frame = np.full((HEIGHT, WIDTH), int(small.mean()), np.uint8)
            frame[y:y + dh, x:x + dw] = small
            yield frame, np.asarray(boxes, np.float32).reshape(-1, 4)
    finally:
        cap.release()


def save_rows(cache, name, rows):
    x, y = zip(*rows)
    np.save(cache / f'{name}-x.npy', np.stack(x))
    np.save(cache / f'{name}-y.npy', np.stack(y))


def box_targets(boxes):
    target = np.zeros((MAX_BOXES, 4), np.float32)
    selected = boxes[:MAX_BOXES]
    target[:len(selected)] = selected
    return target


def prepare_cub(root, cache):
    records = [row for row in cub_index(root) if row[-1]]

    def read(item):
        index, (key, path, box, points, _) = item
        if index % 7 == 0:
            result = cub_holdout(records[index])
            return None if result is None else ([], [], result)
        image = gray(path)
        if image is None:
            return None
        rng = np.random.default_rng(key)
        whole, head, replay = [], [], []
        for zoom in (rng.uniform(.65, 1.), rng.uniform(.22, .65), rng.uniform(.075, .22)):
            frame, boxes, marks = on_canvas(image, box, points, rng, zoom)
            target = landmark(marks)
            whole.append((features(frame, 8), np.r_[box_targets(boxes).flatten(), target]))
            if target[2] == 0:
                continue
            replay.append((frame, target))
            center = (boxes[0, :2] + boxes[0, 2:]) / 2
            for aim in (center, target[:2], center, target[:2]):
                step = 2 if (boxes[0, 2:] - boxes[0, :2]).max() >= 88 else 1
                x, y = aim + rng.normal(0, 6 * step, 2)
                crop, left, top = crop_at(frame, x, y, step)
                xx, yy = (target[:2] - [left, top]) / step
                local = [xx, yy, target[2] / step] if 0 <= xx < CROP and 0 <= yy < CROP else [-1, -1, 0]
                head.append((features(crop, 4), [*local, -1, -1]))
        return whole, head, replay

    whole, head, cal_frames, cal_boxes, cal_targets, replay = [], [], [], [], [], []
    with ThreadPoolExecutor(max_workers=8) as pool:
        for index, result in enumerate(pool.map(read, enumerate(records))):
            if result is None:
                continue
            if index % 7 == 0:
                frame, boxes, points = result[2]
                cal_frames.append(frame)
                cal_boxes.append(box_targets(boxes))
                cal_targets.append(points)
            else:
                whole.extend(result[0])
                head.extend(result[1])
                if index % 2 == 0:
                    replay.extend(result[2])
    save_rows(cache, 'cub-body', whole)
    save_rows(cache, 'cub-head', head)
    save_rows(cache, 'cub-refine', replay)
    np.savez(cache / 'cub-cal.npz', frames=np.stack(cal_frames), boxes=np.stack(cal_boxes), heads=np.stack(cal_targets))
    print(f'CUB {len(whole)} body variants, {len(head)} head crops, {len(cal_frames)} calibration images', flush=True)


def prepare_gbdd(root, cache):
    train, heldout = gbdd_index(root)

    def read(record):
        item = gbdd_frame(record, True)
        if item is not None:
            return features(item[0], 8), box_targets(item[1]), record[-1]
        return None

    size = len(train)
    image = np.lib.format.open_memmap(cache / 'gbdd-x.npy', 'w+', np.int16, (size, 5, 32, 48))
    target = np.lib.format.open_memmap(cache / 'gbdd-y.npy', 'w+', np.float32, (size, MAX_BOXES, 4))
    species = set()
    n = 0
    with ThreadPoolExecutor(max_workers=12) as pool:
        for start in range(0, size, 2048):
            for item in pool.map(read, train[start:start + 2048]):
                if item is not None:
                    image[n], target[n], category = item
                    species.add(category)
                    n += 1
            if start % 16384 == 0:
                print(f'GBDD decoded {n}/{size}', flush=True)
    image.flush()
    target.flush()
    stats = dict(rows=n, eligible=size, species=len(species), heldout=len(heldout))
    (cache / 'gbdd.json').write_text(json.dumps(stats), encoding='ascii')
    print('GBDD', stats, flush=True)


def prepare_fbd(root, cache):
    labels = video_labels(root)
    clips = sorted((root / 'videos/train').glob('*.mp4'))
    assert len(clips) == 400
    cal_ids = set(np.random.default_rng(60).choice(400, 60, replace=False))

    def read(item):
        i, path = item
        rows, local = [], []
        for j, (frame, boxes) in enumerate(video_frames(path, labels[path.stem], 4)):
            rows.append((frame if i in cal_ids else features(frame, 8), box_targets(boxes)))
            if i in cal_ids:
                continue
            rng = np.random.default_rng(i * 65536 + j)
            centers = (boxes[:, :2] + boxes[:, 2:]) / 2
            aim = centers[0] + rng.normal(0, 5, 2) if len(boxes) else rng.integers([70, 46], [315, 210])
            crop, left, top = crop_at(frame, *aim, 1)
            weak = [-1, -1]
            if len(boxes) and (boxes[0, 2:] - boxes[0, :2]).max() <= 18:
                weak = np.clip(centers[0] - [left, top], 0, CROP - 1)
            local.append((features(crop, 4), [-1, -1, 0 if not len(boxes) else -1, *weak]))
        return rows, local

    train, cal, local, cal_clips = [], [], [], []
    with ThreadPoolExecutor(max_workers=8) as pool:
        for i, (rows, crops) in enumerate(pool.map(read, enumerate(clips))):
            (cal if i in cal_ids else train).extend(rows)
            if i in cal_ids:
                cal_clips.extend([i] * len(rows))
            local.extend(crops)
            if (i + 1) % 50 == 0:
                print(f'FBD decoded {i + 1}/400 training clips', flush=True)
    save_rows(cache, 'fbd-body', train)
    save_rows(cache, 'fbd-cal', cal)
    _, ids = np.unique(cal_clips, return_inverse=True)
    np.save(cache / 'fbd-cal-clip.npy', ids)
    save_rows(cache, 'fbd-head', local)
    print(f'FBD {len(train)} training frames, {len(cal)} calibration frames, {len(local)} local weak-label crops', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dataset', choices=['cub', 'gbdd', 'fbd'])
    parser.add_argument('root', type=Path)
    parser.add_argument('cache', type=Path)
    args = parser.parse_args()
    args.cache.mkdir(parents=True, exist_ok=True)
    {'cub': prepare_cub, 'gbdd': prepare_gbdd, 'fbd': prepare_fbd}[args.dataset](args.root, args.cache)


if __name__ == '__main__':
    main()
