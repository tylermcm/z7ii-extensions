# SPDX-License-Identifier: MIT
"""Fit the small line-occlusion gate used by the subject AF worker."""
import argparse
from pathlib import Path

import cv2
import numpy as np
from scipy.io import loadmat
from sklearn.tree import DecisionTreeClassifier


def samples(root):
    cub = root / '鸟类/CUB_200_2011'
    names = dict(line.split() for line in (cub / 'images.txt').read_text().splitlines())
    birds = {}
    for line in (cub / 'parts/part_locs.txt').read_text().splitlines():
        i, part, x, y, visible = line.split()
        if visible == '1' and part in ('7', '11') and i not in birds:
            birds[i] = (cub / 'images' / names[i], float(x), float(y), 100)
    yield 'bird', list(birds.values())
    air = root / '飞机/fgvc-aircraft-2013b/data'
    planes = []
    for line in (air / 'images_box.txt').read_text().splitlines():
        name, *box = line.split()
        l, t, r, b = map(int, box)
        planes.append((air / 'images' / (name + '.jpg'), (l+r)/2, (t+b)/2, (r-l)/2))
    yield 'aircraft', planes
    car = root / '车辆/stanford-cars-dataset/versions/1'
    ann = loadmat(car / 'car_devkit/devkit/cars_train_annos.mat', simplify_cells=True)
    cars = []
    for a in ann['annotations']:
        l, t, r, b = [a['bbox_'+k] for k in ('x1', 'y1', 'x2', 'y2')]
        cars.append((car / 'cars_train/cars_train' / a['fname'], (l+r)/2, (t+b)/2, (r-l)/2))
    yield 'vehicle', cars
    faces = {}
    for line in (root / '人/retinaface_gt_v1.1/train/label.txt').read_text().splitlines():
        if line.startswith('# '):
            name = line[2:].strip()
        elif line:
            x, y, w, h = map(float, line.split()[:4])
            if w >= 64 and name not in faces:
                faces[name] = (root / '人/WIDER/WIDER_train/images' / name, x+w/2, y+h*.4, w)
    yield 'people', list(faces.values())


def patches(source, rng, count):
    yy, xx = np.mgrid[-15:16, -15:16]
    pairs = []
    for i in rng.permutation(len(source)):
        path, x, y, size = source[i]
        if not path.exists():
            continue
        image = cv2.imdecode(np.fromfile(path, np.uint8), cv2.IMREAD_GRAYSCALE)
        if image is None:
            continue
        r = round(size*rng.uniform(.25, .75))
        x, y = round(x + rng.uniform(-.1,.1)*r), round(y)
        if min(x, y, image.shape[1]-x, image.shape[0]-y) < r or r < 16:
            continue
        patch = cv2.resize(image[y-r:y+r,x-r:x+r], (31,31), interpolation=cv2.INTER_AREA)
        angle = rng.uniform(0, np.pi)
        distance = np.abs(xx*np.cos(angle) + yy*np.sin(angle) - rng.uniform(-2, 2))
        mask = np.clip((rng.uniform(.7,2.3)-distance)/rng.uniform(.6,1.8)+.5,0,1)
        value = rng.uniform(10,75) if patch.mean() > 104 else rng.uniform(170,245)
        masked = patch*(1-mask) + mask*(value + rng.normal(0,6,patch.shape))
        pairs.append([patch, np.clip(masked,0,255).astype(np.uint8)])
        if len(pairs)==count:
            return np.array(pairs)
    raise ValueError(f'only {len(pairs)} usable patches')


def features(batch):
    p = batch.astype(np.int32)
    best = np.zeros((len(p), 7), np.int32)
    for swap in range(2):
        q = p.transpose(0,2,1) if swap else p
        for slope in (-2,-1,0,1,2):
            if swap and abs(slope)==2:
                continue
            x = np.arange(-4,5)
            for off in range(-2,3):
                y = 15 + off + slope*x
                mid = q[:, y, 15+2*x]
                a = mid - q[:, y-3, 15+2*x]
                b = mid - q[:, y+3, 15+2*x]
                variation = np.abs(np.diff(mid,axis=1)).sum(1)
                sides = np.abs(a-b).sum(1)
                texture = np.abs(np.diff(mid-a,axis=1)).sum(1)+np.abs(np.diff(mid-b,axis=1)).sum(1)
                for sign in (1,-1):
                    z = np.clip(np.minimum(a*sign, b*sign),0,80)
                    f = np.stack([z.sum(1), (z>=14).sum(1), z[:,[0,1,7,8]].sum(1),
                                  z[:,3:6].sum(1), variation, sides, texture],axis=1)
                    better = f[:,0]>best[:,0]
                    best[better] = f[better]
    return best


def export(tree, index=0, indent='    '):
    left, right = tree.children_left[index], tree.children_right[index]
    if left == right:
        counts = tree.value[index,0]
        return f'{indent}return {int(counts[1] >= .90*counts.sum())};\n'
    key = ('sum','hits','ends','middle','variation','sides','texture')[tree.feature[index]]
    yes = export(tree,left,indent+'    ')
    no = export(tree,right,indent+'    ')
    if yes == no:
        return yes[4:]
    return (f'{indent}if (line.{key}<={int(tree.threshold[index])}) {{\n' +
            yes + indent + '} else {\n' + no + indent + '}\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dataset',type=Path)
    parser.add_argument('header',type=Path)
    args = parser.parse_args()
    train, test = [], {}
    for i, (name, source) in enumerate(samples(args.dataset)):
        rng = np.random.default_rng(8400+i)
        pairs = patches(source,rng,1100)
        data = features(pairs.reshape(-1,31,31))
        train.append(data[:1600])
        test[name] = data[1600:]
        print(name, '800 training and 300 held-out sources')
    data = np.vstack(train)
    clf = DecisionTreeClassifier(max_depth=5,min_samples_leaf=48,random_state=7217)
    clf.fit(data,np.arange(len(data))%2)
    for name, part in test.items():
        pred = clf.predict_proba(part)[:,1]>=.90
        print(name, 'false positives', int(pred[::2].sum()), 'true positives', int(pred[1::2].sum()))
    args.header.write_text('/* SPDX-License-Identifier: MIT */\n'
                           '/* Generated by tools/train_subject_occlusion.py. */\n'
                           'static int meter_occluded(struct meter_line line)\n{\n' +
                           export(clf.tree_) + '}\n',encoding='ascii')


if __name__ == '__main__':
    main()
