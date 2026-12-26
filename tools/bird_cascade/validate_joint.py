"""Calibrate and compare the joint detector using the camera's integer C inference."""

import argparse
from contextlib import ExitStack
import ctypes as C
import itertools
import json
from pathlib import Path
import tempfile

import numpy as np

from data import HEIGHT, WIDTH
from train_eye import CORE, PLUGIN, build_detector, unpack_dll
from train_joint import load


def contain(points, boxes):
    inside = (points[:, None] >= boxes[:, :, :2]) & (points[:, None] < boxes[:, :, 2:])
    return inside.all(2).any(1)


def compare_set(picks, body, labels):
    boxes = labels[:, :-3].reshape(len(labels), -1, 4)
    head = labels[:, -3:]
    bird = (boxes[..., 2:] > boxes[..., :2]).all(2).any(1)
    labeled = head[:, 2] > 0
    used = picks[:, 2] > 0
    head_ok = np.linalg.norm(picks[:, :2]-head[:, :2], axis=1) <= np.maximum(5, .35*head[:, 2])
    in_box = contain(picks[:, :2], boxes)
    stats = dict(frames=len(bird), bird=int(bird.sum()), empty=int((~bird).sum()),
                 labeled_head=int(labeled.sum()), head_hit=int((used & labeled & head_ok).sum()),
                 wrong_head=int((used & labeled & ~head_ok).sum()),
                 point_in_bird=int((used & bird & in_box).sum()),
                 point_outside_bird=int((used & bird & ~in_box).sum()),
                 false_empty=int((used & ~bird).sum()))
    if body is not None:
        xy, wh = body[:, None, :2], body[:, None, 2:4]
        intersect = np.maximum(0, np.minimum(xy+wh/2, boxes[:, :, 2:]) -
                               np.maximum(xy-wh/2, boxes[:, :, :2])).prod(2)
        union = wh.prod(2) + (boxes[:, :, 2:]-boxes[:, :, :2]).prod(2)-intersect
        stats['top_body_iou50'] = int(((intersect >= .5*union.clip(1)).any(1) & bird).sum())
    return stats


class Scenes:
    def __init__(self, raw, labels):
        body, head, small = raw[:, :5], raw[:, 5:9], raw[:, 9:]
        boxes = labels[:, :-3].reshape(len(labels), -1, 4)
        truth = labels[:, -3:]
        self.bird = (boxes[..., 2:] > boxes[..., :2]).all(2).any(1)
        self.head = head
        self.body = body
        self.body_score = body[:, 4]
        self.head_score = head[:, 3]
        self.small = small
        self.small_score = small[:, 3]
        self.head_close = self._close(head, truth)
        self.small_close = self._close(small, truth)
        self.head_in = contain(head[:, :2], boxes)
        self.small_in = contain(small[:, :2], boxes)
        self.labeled = truth[:, 2] > 0

    @staticmethod
    def _close(predicted, truth):
        return np.linalg.norm(predicted[:, :2]-truth[:, :2], axis=1) <= np.maximum(5, .35*truth[:, 2])

    def select(self, gates):
        body_gate, head_gate, small_gate = gates
        precise = (self.body_score >= body_gate) & (self.head_score >= head_gate)
        fallback = ~precise & (self.small_score >= small_gate)
        return precise, fallback

    def quality(self, gates):
        head, body = self.select(gates)
        used = head | body
        correct = (head & self.head_close) | (body & self.small_close)
        inside = (head & self.head_in) | (body & self.small_in)
        return ((correct & self.labeled).sum(), (used & self.labeled & ~correct).sum(),
                (inside & self.bird).sum(), (used & self.bird & ~inside).sum(), (used & ~self.bird).sum())

    def picks(self, gates):
        head, body = self.select(gates)
        picks = np.zeros_like(self.head)
        picks[head] = self.head[head]
        picks[body] = self.small[body]
        return picks


class FineScenes(Scenes):
    def __init__(self, raw, labels):
        super().__init__(raw, labels)
        radius = self.body[:, 2:4]//2 + 4
        self.head_support = (np.abs(self.head[:, :2]-self.body[:, :2]) <= radius).all(1)
        self.small_support = (np.abs(self.small[:, :2]-self.body[:, :2]) <= radius).all(1)

    def select(self, gates):
        bonus, head_gate, small_gate = gates
        head = self.head_score + bonus*self.head_support >= head_gate
        small = self.small_score + bonus*self.small_support >= small_gate
        return head, small & ~head


def calibrate_fine(scenes):
    cub, video, aerial = scenes
    # Match the full-frame S8 experiment's 20% calibration budget. Keep empty
    # video frames below 6% (five of 86) and penalize off-bird points on positive frames.
    best = None
    for bonus in (0, 64, 128, 192, 256):
        head = aerial.head_score + bonus*aerial.head_support
        small = video.small_score + bonus*video.small_support
        head_gates = np.unique(np.quantile(head[~aerial.bird], np.linspace(.80, .99, 24), method='higher'))
        small_gates = np.unique(np.r_[np.quantile(small, np.linspace(.4, .995, 40), method='higher'), 32767])
        for gates in itertools.product([bonus], head_gates, small_gates):
            _, _, inside, outside, fp = video.quality(gates)
            if fp > .06*(~video.bird).sum():
                continue
            _, _, aerial_ok, aerial_wrong, false = aerial.quality(gates)
            if false > .20*(~aerial.bird).sum():
                continue
            hit, wrong, _, _, _ = cub.quality(gates)
            score = (hit-.45*wrong)/cub.labeled.sum()
            score += .65*(inside-.45*outside)/video.bird.sum()
            score += .2*(aerial_ok-.45*aerial_wrong)/aerial.bird.sum()
            key = (score, hit, inside, -false, -fp)
            if best is None or key > best[0]:
                best = key, gates
    if best is None:
        raise ValueError('No fine detector thresholds met both false-lock budgets')
    return tuple(map(int, best[1]))


def calibrate(scenes):
    cub, video, aerial = scenes
    scores = np.concatenate([scene.body_score for scene in scenes])
    head_scores = np.concatenate([scene.head_score for scene in scenes])
    body_gates = np.unique(np.quantile(scores, np.linspace(.08, .95, 21)).astype(int))
    head_gates = np.unique(np.quantile(head_scores, np.linspace(.04, .92, 20)).astype(int))
    small_scores = np.concatenate([video.small_score, aerial.small_score])
    small_gates = np.unique(np.r_[np.quantile(small_scores, np.linspace(.45, .99, 25)).astype(int), 32767])
    video_limit = int((~video.bird).sum()*.05)
    aerial_limit = int((~aerial.bird).sum()*.08)
    best = None
    for gates in itertools.product(body_gates, head_gates, small_gates):
        _, _, video_inside, video_wrong, video_false = video.quality(gates)
        if video_false > video_limit:
            continue
        _, _, aerial_inside, aerial_wrong, aerial_false = aerial.quality(gates)
        if aerial_false > aerial_limit:
            continue
        correct, wrong, _, _, _ = cub.quality(gates)
        score = (correct - .5*wrong)/cub.labeled.sum()
        score += .35*(video_inside-.5*video_wrong)/video.bird.sum()
        score += .20*(aerial_inside-.5*aerial_wrong)/aerial.bird.sum()
        key = (score, correct, -video_false, -aerial_false)
        if best is None or key > best[0]:
            best = key, gates
    if best is None:
        raise ValueError('No gate combination met the calibration false-lock budgets')
    return tuple(map(int, best[1]))


def run(data, out):
    header = out/'bird_joint_weights.h'
    weights = header.read_text(encoding='ascii')
    fine = '#define BIRD_JOINT_FINE' in weights
    names = ('cub', 'video', 'aerial')
    fields = ('support' if fine else 'body', 'head', 'small')
    with tempfile.TemporaryDirectory() as tmp, ExitStack() as cleanup:
        tmp = Path(tmp)
        lib = unpack_dll(cleanup, tmp/'joint.dll', Path(__file__).with_name('replay_joint.c'), [out, PLUGIN, CORE])
        infer = lib.bird_replay_joint
        infer.argtypes = [C.c_void_p]*3
        infer.restype = None
        roi = (C.c_uint*4)(0, 0, WIDTH, HEIGHT)

        def replay(name):
            frames, labels = load(data, name)
            picks = np.empty((len(frames), 13), np.int32)
            for frame, pick in zip(frames, picks, strict=True):
                infer(frame.ctypes.data, pick.ctypes.data, roi)
            return (FineScenes if fine else Scenes)(picks, labels), labels

        calibration = {name: replay(f'{name}-cal') for name in names}
        choose = calibrate_fine if fine else calibrate
        gates = choose([scene for scene, _ in calibration.values()])
        print('calibrated', dict(zip(fields, gates)), flush=True)
        macros = ('SUPPORT' if fine else 'BODY_GATE', 'HEAD_GATE', 'SMALL_GATE')
        prefix = weights.split('#define BIRD_JOINT_'+macros[0])[0]
        header.write_text(prefix + ''.join(f'#define BIRD_JOINT_{name} ({gate})\n'
                                          for name, gate in zip(macros, gates, strict=True)),
                          encoding='ascii', newline='\n')
        calibrated = unpack_dll(cleanup, tmp/'calibrated.dll', Path(__file__).with_name('replay_joint.c'),
                                [out, PLUGIN, CORE])
        select = calibrated.bird_replay_pick
        select.argtypes = [C.c_void_p]*2
        select.restype = None
        baseline = build_detector(cleanup, tmp/'cascade.dll')
        results = dict(gates=dict(zip(fields, gates, strict=True)), calibration={}, test={})
        for name in names:
            scene, labels = calibration[name]
            results['calibration'][name] = compare_set(scene.picks(gates), scene.body, labels)
            frames, labels = load(data, f'{name}-test')
            scene, _ = replay(f'{name}-test')
            raw = np.concatenate((scene.body, scene.head, scene.small), axis=1)
            joint, old = (np.empty((len(frames), 4), np.int32) for _ in range(2))
            for frame, row, new_pick, old_pick in zip(frames, raw, joint, old, strict=True):
                select(row.ctypes.data, new_pick.ctypes.data)
                baseline(frame.ctypes.data, old_pick.ctypes.data, roi)
            np.testing.assert_array_equal(joint[:, :3], scene.picks(gates)[:, :3])
            results['test'][name] = dict(joint=compare_set(joint, scene.body, labels), cascade=compare_set(old, None, labels))
            print(name, results['test'][name], flush=True)
        (out/'metrics.json').write_text(json.dumps(results, indent=2)+'\n', encoding='ascii')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('data', type=Path)
    parser.add_argument('out', type=Path)
    args = parser.parse_args()
    run(args.data.resolve(), args.out.resolve())
