"""Read the public MBAOD partitions for bird training."""

from collections import defaultdict
import json

from data import xyxy


MBAOD_SETS = ('Train - V1 - Clean', 'Train - V2 - Weather-Augmented', 'Valid', 'Test - Clean')


def mbaod_index(root, name):
    data = json.loads((root / 'Annotations/COCO' / name / '_annotations.coco.json').read_bytes())
    directory = root / 'Images' / ('Vaild' if name == 'Valid' else name)
    bird = next(c['id'] for c in data['categories'] if c['name'] == 'bird')
    boxes, annotated = defaultdict(list), set()
    for row in data['annotations']:
        key = row['image_id']
        annotated.add(key)
        if row['category_id'] == bird:
            boxes[key].append(row['bbox'])
    return [(directory / row['file_name'], xyxy(boxes[row['id']])) for row in data['images'] if row['id'] in annotated]
