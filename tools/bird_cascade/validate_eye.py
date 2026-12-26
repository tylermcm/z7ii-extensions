"""Replay the fixed-point bird-eye model and select its gate from calibration only."""

import argparse
from contextlib import ExitStack
import ctypes as C
import json
from pathlib import Path
import tempfile

import numpy as np

from train_eye import (PLUGIN, axis, build_detector, camera_frame, crop, cub_index,
                       load_data, pack_rows, read_eyes, report, unpack_dll)


def fixed_picks(infer, frames, heads):
    result = np.empty((len(heads), 3), np.int32)
    for frame, head, pick in zip(frames, heads, result, strict=True):
        head = np.asarray(head, dtype=np.int32)
        infer(frame.ctypes.data, head.ctypes.data, pick.ctypes.data)
    return result


def unpack_patches(data):
    frame = np.zeros((256, 384), np.uint8)
    for raw, (x, y, side) in zip(data['raw'], data['head'], strict=True):
        extent = min(52, max(20, side+8))
        xs, ys = axis(x, extent, 384), axis(y, extent, 256)
        frame[np.ix_(ys, xs)] = raw
        yield frame


def select_policy(data, picks):
    distance = np.max(np.abs(picks[:, :2]-data['head'][:, :2]), axis=1)
    choices = []
    for move in (25, 35, 45, 55, 100):
        score = np.where(100*distance <= move*data['head'][:, 2], picks[:, 2], -32768)
        for gate in options(score):
            m = report(data, picks[:, :2], score, gate)
            objective = 10*m['gain']-25*m['loss']-2*m['wrong']-2*m['control_replaced']
            choices.append((objective, m['result5'], -m['wrong'], gate, move, m))
    _, _, _, gate, move, metrics = max(choices, key=lambda x: x[:5])
    return int(gate), move, metrics


def options(scores):
    eligible = scores[scores > -32768]
    if not len(eligible):
        return [32767]
    return np.unique(np.r_[32767, np.rint(np.quantile(eligible, np.linspace(0, 1, 101)))])


def evaluate(data, picks, gate, move):
    distance = np.max(np.abs(picks[:, :2]-data['head'][:, :2]), axis=1)
    score = np.where(100*distance<=move*data['head'][:, 2], picks[:, 2], -32768)
    return report(data, picks[:, :2], score, gate)


def replay_cub(cub, infer, detect, minimum=0):
    rows, results = [], []
    roi = (C.c_uint*4)(0, 0, 384, 256)
    eyes = read_eyes(cub)
    tested = 0
    for key, path, _, head_points, train in cub_index(cub):
        if train:
            continue
        tested += 1
        frame, truth, _ = camera_frame(path, key, eyes[key], head_points)
        head = np.empty(4, np.int32)
        detect(frame.ctypes.data, head.ctypes.data, roi)
        if head[2] <= minimum:
            continue
        head = (head[0], head[1], int(np.clip(head[2], 8, 44)))
        pick = fixed_picks(infer, [frame], [head])[0]
        rows.append((*crop(frame, head), truth, head))
        results.append(pick)
    return pack_rows(rows), np.asarray(results), tested


def validate(cub, out, header=None, joint=None):
    with tempfile.TemporaryDirectory() as tmp, ExitStack() as cleanup:
        infer = unpack_dll(cleanup, Path(tmp)/'eye.dll', Path(__file__).with_name('replay_eye.c'),
                           [out, PLUGIN]).z72_main
        infer.argtypes = [C.c_void_p]*3
        infer.restype = None
        detect = build_detector(cleanup, Path(tmp)/'detector.dll', joint)
        data = load_data(out/'calibration.npz')
        picks = fixed_picks(infer, unpack_patches(data), data['head'])
        gate, move, calibration = select_policy(data, picks)
        print('calibration', gate, move, calibration, flush=True)
        output = dict(gate=gate, max_move_percent=move, calibration=calibration)
        (out/'policy.json').write_text(json.dumps(output, indent=2)+'\n')
        data, picks, tested = replay_cub(cub, infer, detect, minimum=8 if joint else 0)
        output['cub_holdout'] = dict(source_frames=tested, **evaluate(data, picks, gate, move))
        print('cub holdout', output['cub_holdout'], flush=True)
        (out/'metrics.json').write_text(json.dumps(output, indent=2)+'\n')
        if header:
            weights = (out/'bird_eye_weights.h').read_text(encoding='ascii')
            header.write_text(weights+f'enum {{ BIRD_EYE_GATE={gate}, BIRD_EYE_MAX_MOVE_PERCENT={move} }};\n',
                              encoding='ascii')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('cub', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--header', type=Path, help='Write the calibrated module header')
    parser.add_argument('--joint', type=Path, help='Directory with the calibrated joint detector header')
    args = parser.parse_args()
    validate(args.cub.resolve(), args.output.resolve(), args.header, args.joint)
