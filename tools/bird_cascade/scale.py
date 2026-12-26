"""Resize fully annotated regions onto independent real backgrounds."""

import cv2
import numpy as np

from data import HEIGHT, WIDTH
from joint_data import pack


SCALES = ((8, 12), (12, 16), (16, 20), (20, 24), (24, 27.5))
REGIONS = ((.30, .27, .70, .73), (.01, .01, .44, .44), (.56, .01, .99, .44),
           (.01, .56, .44, .99), (.56, .56, .99, .99))
LIMITS = np.array((WIDTH, HEIGHT, WIDTH, HEIGHT), dtype=np.float32)


def valid_boxes(labels):
    boxes = np.clip(labels[..., :-3].reshape(*labels.shape[:-1], -1, 4), 0, LIMITS)
    valid = (boxes[..., 2:]-boxes[..., :2] > 0).all(-1)
    return boxes, valid


def compose(frame, label, background, variant, row, rng):
    boxes, valid = valid_boxes(label)
    boxes = boxes[valid]
    primary = boxes[(row+variant) % len(boxes)]
    side = max(primary[2:]-primary[:2])
    pad = max(1., .33*side)
    x, y = np.maximum(np.floor(primary[:2]-pad), 0).astype(int)
    right, bottom = np.minimum(np.ceil(primary[2:]+pad), [WIDTH, HEIGHT]).astype(int)
    crop = frame[y:bottom, x:right]
    size = min(rng.uniform(*SCALES[variant]), side*rng.uniform(.80, 1.0))
    ratio = size/side
    w, h = np.maximum(1, np.floor([crop.shape[1]*ratio, crop.shape[0]*ratio])).astype(int)
    patch = cv2.resize(crop, (w, h), interpolation=cv2.INTER_AREA).astype(np.float32)
    if rng.random() < .35:
        patch = cv2.GaussianBlur(patch, (3, 3), rng.uniform(.35, .7))
    factors = np.array([w/crop.shape[1], h/crop.shape[0]]*2, dtype=np.float32)
    local = (primary-[x,y,x,y])*factors
    center = (local[:2]+local[2:])/2
    shift = int((row*1103515245+12345) >> 16) % 5
    xl, yl, xr, yr = REGIONS[(variant+shift) % 5]
    left = int(np.clip(WIDTH*rng.uniform(xl, xr)-center[0], 0, WIDTH-w))
    top = int(np.clip(HEIGHT*rng.uniform(yl, yr)-center[1], 0, HEIGHT-h))
    canvas = background.copy()
    dest = canvas[top:top+h, left:left+w]
    patch = (patch-patch.mean())*rng.uniform(.65,1.05)+.65*patch.mean()+.35*dest.mean()
    # Keep any other labelled bird in the crop as part of the supervision.
    clipped = np.clip(boxes, [x,y,x,y], [right,bottom,right,bottom])
    retained = (clipped[:, 2:]>clipped[:, :2]).all(1)
    relative = (clipped[retained]-[x,y,x,y])*factors
    px, py = np.arange(w)+.5, np.arange(h)+.5
    alpha = np.minimum(np.minimum(px,w-px)/1.75,1)[None,:] * np.minimum(np.minimum(py,h-py)/1.75,1)[:,None]
    for a,b,c,d in relative:
        alpha[np.ix_((py>=b)&(py<=d), (px>=a)&(px<=c))] = 1
    dest[:] = (patch*alpha+dest*(1-alpha)).round().clip(0,255).astype(np.uint8)
    target = relative+[left,top,left,top]
    hx, hy, hs = label[-3:]
    if hs > 0 and x <= hx < right and y <= hy < bottom:
        head = (left+(hx-x)*factors[0], top+(hy-y)*factors[1], hs*min(factors[:2]))
    else:
        head = (-1, -1, 0)
    packed_frame, packed_labels = pack(canvas, target, head)
    return packed_frame, packed_labels, float(max(local[2:]-local[:2]))
