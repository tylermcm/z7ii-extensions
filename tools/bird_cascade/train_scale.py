"""Fine-tune S4 on all original rows and five online scales per eligible row."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import math
from pathlib import Path
from time import perf_counter

import numpy as np
import torch
from torch.nn import functional as F

from fit import loss
from model import enable_qat
from scale import compose, valid_boxes
from train_fine import FineDetector, emit, sources
from train_joint import augment, load


AUGMENTED = ('cub', 'gbdd', 'aerial', 'video')
WEIGHTS = {'cub': 1.35, 'gbdd': .70, 'aerial': 1.4, 'video': 1.4}


def network(path):
    model = FineDetector()
    model.load_state_dict(torch.load(path, map_location='cpu', weights_only=True))
    return model.to('cuda', memory_format=torch.channels_last).eval()


def pools(cache):
    training = sources(cache)
    frames, labels = load(cache, 'aerial-background-train')
    training['aerial-background'] = frames, labels, np.ones(len(frames), np.float32)
    return {name: (frames, labels, weights, np.arange(len(frames)))
            for name, (frames, labels, weights) in training.items()}


def objective(fine, body, labels, weights):
    boxes = labels[:, :-3].view(len(labels), -1, 4)
    wh = boxes[..., 2:]-boxes[..., :2]
    center = (boxes[..., :2]+boxes[..., 2:])/2
    valid = (wh > 0).all(2) & (center >= 0).all(2)
    valid &= (center[..., 0] < 384) & (center[..., 1] < 256)
    side = wh.amax(2)
    body_target = torch.where(side[..., None] > 36, wh/1.5, wh)
    known = torch.ones(len(labels), dtype=torch.bool, device=labels.device)
    body_loss = loss(body, torch.cat((center, body_target), 2), valid, 8, known, .12)
    head = labels[:, None, -3:]
    visible = (head[..., 2] > 0) & (head[..., :2] >= 0).all(-1)
    visible &= (head[..., 0] < 384) & (head[..., 1] < 256)
    empty = ~valid.any(1)
    precise = loss(fine[:, :4], head, visible, 4, visible[:, 0] | empty, .18, weights)
    small = loss(fine[:, 4:], torch.cat((center, side[..., None]), 2),
                 valid & (side <= 28), 4, known, .22)
    xx = torch.arange(2, 384, 4, device=fine.device)
    yy = torch.arange(2, 256, 4, device=fine.device)
    left, top, right, bottom = boxes.unbind(-1)
    cols = (xx >= left[..., None]) & (xx < right[..., None])
    rows = (yy >= top[..., None]) & (yy < bottom[..., None])
    mask = (rows[..., None] & cols[:, :, None, :] &
            (valid & (side > 28))[:, :, None, None]).any(1)
    weak = mask.flatten(1).any(1) & ~visible[:, 0]
    score = fine[:, 0]
    inside = score.masked_fill(~mask, -50).amax((1, 2))
    outside = score.masked_fill(mask, -50).amax((1, 2))
    improve = F.softplus(outside-inside+.65)+.8*F.softplus(-.6-inside)
    weak_loss = improve.masked_fill(~weak, 0).sum()/weak.sum().clamp_min(1)
    weak_loss += F.softplus(outside+1.9).masked_fill(~empty, 0).sum()/empty.sum().clamp_min(1)
    return precise+.85*small+.38*body_loss+.48*weak_loss


def schedule(groups, slots, phase):
    rng = np.random.default_rng(72167 if phase == 'float' else 72168)
    raw = {}
    synthetic = {}
    counts = {}
    for name, (_, labels, _, ids) in groups.items():
        take = len(ids) if phase == 'float' else math.ceil(len(ids)*.30)
        raw[name] = rng.permutation(ids)[:take]
        if name not in AUGMENTED:
            continue
        _, good = valid_boxes(labels[ids])
        eligible = ids[good.any(1)]
        indices = rng.permutation(len(eligible)*len(slots))
        synthetic[name] = eligible[indices//len(slots)], slots[indices % len(slots)]
        counts[name] = dict(eligible=len(eligible), slots=slots.tolist(), samples=len(indices))
    nrows = sum(len(rows) for rows in raw.values())+sum(r['samples'] for r in counts.values())
    return raw, synthetic, counts, math.ceil(nrows/156)


def by_step(rows, step, steps):
    return rows[(step-1)*len(rows)//steps:step*len(rows)//steps]


def training_batch(groups, raw, synthetic, step, steps, rng):
    parts = []
    weights = []
    for name, order in raw.items():
        idx = by_step(order, step, steps)
        if not len(idx):
            continue
        x, y, w, _ = groups[name]
        parts.append((x[idx], y[idx]))
        weights.append(w[idx])
    nraw = sum(len(frames) for frames, _ in parts)
    backgrounds = groups['aerial-background'][0]
    total = 0
    extent = [np.inf, 0.]
    for name, (order, slot) in synthetic.items():
        idx = by_step(order, step, steps)
        if not len(idx):
            continue
        variants = by_step(slot, step, steps)
        x, y, _, _ = groups[name]
        bg_idx = rng.integers(len(backgrounds), size=len(idx))
        composed = [compose(frame, label, bg, int(variant), int(row), rng)
                    for frame,label,bg,variant,row in zip(x[idx], y[idx], backgrounds[bg_idx], variants, idx, strict=True)]
        pixels, labs, sizes = zip(*composed, strict=True)
        parts.append((np.stack(pixels), np.stack(labs)))
        weights.append(np.full(len(idx), WEIGHTS[name], np.float32))
        total += len(idx)
        extent = [min(extent[0],min(sizes)), max(extent[1],max(sizes))]
    x, y = map(np.concatenate, zip(*parts))
    return x, y, np.concatenate(weights), nraw, total, extent


def small_loss(fine, labels, weights):
    boxes = labels[:, :-3].reshape(len(labels), -1, 4)
    wh = boxes[..., 2:]-boxes[..., :2]
    center = (boxes[..., 2:]+boxes[..., :2])/2
    side = wh.amax(2)
    return loss(fine[:, 4:], torch.cat((center, side[..., None]), 2),
                (wh>0).all(2)&(side<=28), 4,
                torch.ones(len(labels), dtype=torch.bool, device='cuda'), .22, weights)


def save_checkpoint(path, model, opt, lr, rng, step, observed, total):
    temp = path.with_suffix('.tmp')
    torch.save(dict(model=model.state_dict(), optimizer=opt.state_dict(), schedule=lr.state_dict(),
                    rng=rng.bit_generator.state, torch_rng=torch.get_rng_state(),
                    cuda_rng=torch.cuda.get_rng_state(), step=step, observed=observed,
                    total=float(total)), temp)
    temp.replace(path)


def prefetched_batches(groups, raw, synthetic, start, steps, phase):
    def prepare(step):
        seed = np.random.SeedSequence([72171, phase == 'qat', step])
        return training_batch(groups,raw,synthetic,step,steps,np.random.default_rng(seed))

    with ThreadPoolExecutor(max_workers=1) as loader:
        if start > steps:
            return
        pending = loader.submit(prepare,start)
        for step in range(start,steps+1):
            batch = pending.result()
            if step < steps:
                pending = loader.submit(prepare,step+1)
            yield step,batch


def fit(phase, cache, out, initial):
    torch.set_num_threads(4)
    torch.manual_seed(72169)
    rng = np.random.default_rng(72169)
    qat = phase == 'qat'
    groups = pools(cache)
    out.mkdir(parents=True, exist_ok=True)
    slots = np.array([1,3] if qat else [0,2,4])
    raw, synthetic, counts, steps = schedule(groups, slots, phase)
    print(phase, steps, 'raw', {n:len(v) for n,v in raw.items()}, 'synthetic', counts, flush=True)
    model = network(out/'float.pt' if qat else initial)
    prior = network(initial).requires_grad_(False)
    enable_qat(prior)
    if qat:
        enable_qat(model)
    opt = torch.optim.AdamW(model.parameters(), lr=.00012 if qat else .00025, weight_decay=.001)
    lr = torch.optim.lr_scheduler.CosineAnnealingLR(opt, steps, eta_min=.000022)
    total_loss = torch.zeros((), device='cuda')
    checkpoint = out/f'{phase}-progress.pt'
    observed = dict(count=0, sizes=[float('inf'),0.])
    start = 1
    if checkpoint.exists():
        state = torch.load(checkpoint, weights_only=True, map_location='cpu')
        model.load_state_dict(state['model'])
        opt.load_state_dict(state['optimizer'])
        lr.load_state_dict(state['schedule'])
        rng.bit_generator.state = state['rng']
        torch.set_rng_state(state['torch_rng'])
        torch.cuda.set_rng_state(state['cuda_rng'])
        start = state['step']+1
        observed = state['observed']
        total_loss.fill_(state['total'])
        print('resuming', phase, start, flush=True)

    tic = perf_counter()
    for step, batch in prefetched_batches(groups, raw, synthetic, start, steps, phase):
        pixels, labels, weights, nraw, nsynth, sizes = batch
        inputs, labels = augment(pixels, labels, 'cuda', rng, 4)
        sample_weights = torch.from_numpy(weights).cuda()
        opt.zero_grad(set_to_none=True)
        with torch.autocast('cuda',torch.bfloat16,enabled=not qat):
            fine, body = model(inputs)
        fine, body = fine.float(), body.float()
        error = objective(fine[:nraw],body[:nraw],labels[:nraw],sample_weights[:nraw])
        error += .8*small_loss(fine[nraw:], labels[nraw:], sample_weights[nraw:])
        ids = torch.arange(0,nraw,5,device='cuda')
        with torch.no_grad():
            p, b = prior(inputs[ids].contiguous(memory_format=torch.channels_last))
            pv, pi = p[:,(0,4)].flatten(2).topk(8,dim=2)
            bv, bi = b[:,0].flatten(1).topk(8,dim=1)
        error += .18*F.smooth_l1_loss(fine[ids][:,(0,4)].flatten(2).gather(2,pi),pv)
        error += .10*F.smooth_l1_loss(body[ids,0].flatten(1).gather(1,bi),bv)
        error.backward()
        torch.nn.utils.clip_grad_norm_(model.parameters(), 10, error_if_nonfinite=True)
        opt.step()
        lr.step()
        total_loss += error.detach()
        observed['count'] += nsynth
        observed['sizes'] = [min(observed['sizes'][0],sizes[0]), max(observed['sizes'][1],sizes[1])]
        if step == 1 or step % 150 == 0 or step == steps:
            print(phase, step, steps, round(float(total_loss/step),5),
                  round((perf_counter()-tic)/(step-start+1),3), 'sec/step', flush=True)
        if step % 400 == 0:
            save_checkpoint(checkpoint, model, opt, lr, rng, step, observed, total_loss)
    assert observed['count']==sum(v['samples'] for v in counts.values())
    options = dict(raw={name:len(order) for name, order in raw.items()}, synthetic=counts,
                   observed=observed, batches=steps)
    torch.save(model.state_dict(), out/f'{phase}.pt')
    if qat:
        emit(model.cpu().eval(), out)
    (out/f'{phase}-coverage.json').write_text(json.dumps(options, indent=2)+'\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('phase', choices=('float','qat'))
    parser.add_argument('cache', type=Path, help='Training cache from joint_data.py')
    parser.add_argument('out', type=Path, help='Output directory for this run')
    parser.add_argument('initial', type=Path, help='joint.pt from train_fine.py')
    args = parser.parse_args()
    fit(args.phase, args.cache, args.out, args.initial)
