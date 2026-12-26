"""Fine-tune the single-target CrowdHuman model with quantization and overlap loss."""
import argparse
import json
from pathlib import Path

import cv2
import numpy as np
import torch
from torch.nn import functional as F

import face_af_train as af
import face_af_wider as wider
import head_af_train as head


def rounded(x):
    return x + (x.round() - x).detach()


def forward(model, x):
    # Match the existing activation range and binary point in the integer runner.
    for i in range(len(af.LAYERS)):
        conv, bn, relu = model[i*3:i*3+3]
        x = relu(bn(conv(x)))
        x = rounded(x.float().clamp(max=255/64)*64)/64
    return model[-1](x).float()


def loss(pred, target, *, tiny=False, portrait=False):
    heat = target[:, 0]
    center = heat == 1
    count = center.sum().clamp_min(1)
    # Work in feature-map cells. Center offsets and sqrt sizes retain the
    # encoding used by the original 192 x 128 detector and C postprocessor.
    dx = (pred[:, 1]-target[:, 1]).abs()
    dy = (pred[:, 2]-target[:, 2]).abs()
    w = pred[:, 3].clamp(.01, 1).square()*heat.size(2)
    h = pred[:, 4].clamp(.01, 1).square()*heat.size(1)
    tw = target[:, 3].square()*heat.size(2)
    th = target[:, 4].square()*heat.size(1)
    iw = torch.minimum(torch.minimum(w,tw), (w+tw)/2-dx).clamp_min(0)
    ih = torch.minimum(torch.minimum(h,th), (h+th)/2-dy).clamp_min(0)
    iou = iw*ih/(w*h+tw*th-iw*ih).clamp_min(1e-6)
    logits = pred[:, 0]
    prob = logits.sigmoid()
    # Good localization should win when two heads compete for the first box.
    quality = (.45+.55*iou.detach())
    positive = (F.softplus(logits)-quality*logits)*(quality-prob).square()
    negative = F.softplus(logits)*prob.square()*(1-heat).pow(4)
    box = F.smooth_l1_loss(pred[:, 1:],target[:, 1:],beta=.1,reduction='none').sum(1)
    penalty = positive + 1.4*box + .65*(1-iou)
    if tiny:
        # The smallest usable heads span less than one output cell.
        small = torch.minimum(tw,th)<1
        penalty = penalty + small*(.45*positive + .55*box + .4*(1-iou))
    if portrait:
        side = torch.minimum(tw,th)
        emphasis = ((side>=1)&(side<4)).float() + ((side>=2)&(side<4)).float()
        penalty = penalty + emphasis*(.18*positive + .32*box + .14*(1-iou))
    return torch.where(center,penalty,negative).sum()/count


def calibrate(rows):
    scores, valid, usable, found, _ = rows
    thresholds = np.r_[np.unique(scores),scores.max()+1]
    n = len(usable)
    def counts(mask):
        values = np.sort(scores[mask])
        return len(values)-np.searchsorted(values,thresholds)
    hits = counts(valid & np.r_[found, np.zeros(len(scores)-n,bool)])
    wrong = counts(valid & np.r_[usable & ~found, np.zeros(len(scores)-n,bool)])
    bg = counts(valid & (np.arange(len(scores))>=n))
    # Restrict background returns on the training split only.
    score = 2*hits/np.maximum(1,usable.sum()+hits+wrong+bg)
    score[bg>.03*(len(scores)-n)] = -1
    return wider.metrics(rows, thresholds[score.argmax()])


def tiny_metrics(rows, threshold):
    scores, valid, usable, found, size = rows
    report = wider.metrics(rows,threshold)
    mask = usable & (size<16)
    emitted = valid[:len(size)] & (scores[:len(size)]>=threshold)
    report['small_wrong'] = int((emitted & mask & ~found).sum())
    report['wrong'] = report['emitted']-report['localized']
    return report


def tiny_calibration(rows, baseline, *, portrait=False):
    scores, valid, usable, found, size = rows
    n = len(usable)
    thresholds = np.r_[np.unique(scores),scores.max()+1]
    def counts(values):
        return len(values)-np.searchsorted(np.sort(values),thresholds)
    def positives(mask):
        return counts(scores[:n][valid[:n] & usable & mask])
    small = size<16
    hits = positives(found)
    tiny_hits = positives(small & found)
    wrong = positives(~found)
    bg = counts(scores[n:][valid[n:]])
    allowed = ((bg<=baseline['background_false']*.85) & (wrong<=baseline['wrong']*.92)
               & (positives(small & ~found)<=baseline['small_wrong']))
    utility = hits + 2*tiny_hits - .25*wrong - bg
    if portrait:
        allowed = (bg<=baseline['background_false']) & (wrong<=baseline['wrong'])
        medium = positives(found & (size>=16) & (size<32))
        large = positives(found & (size>=32) & (size<64))
        utility = hits + medium + 3*large - .35*wrong - 1.5*bg
    utility[~allowed] = -np.inf
    best = utility.argmax()
    return tiny_metrics(rows,thresholds[best]),float(utility[best])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dataset', type=Path)
    parser.add_argument('previous', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--epochs', type=int, default=20)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--tiny',action='store_true',help='Refine 8–15 px heads from a v2 checkpoint')
    mode.add_argument('--portrait',action='store_true',help='Prefer 16–63 px heads, especially 32–63 px')
    args = parser.parse_args()
    args.output.mkdir(parents=True,exist_ok=True)
    cv2.setNumThreads(1)
    torch.set_num_threads(4)
    seed = head.SEED + (3 if args.portrait else 2 if args.tiny else 1)
    torch.manual_seed(seed)
    torch.backends.cudnn.allow_tf32 = False
    device = torch.device('cuda')
    print('Head AF refinement on',torch.cuda.get_device_name(0),flush=True)
    model = af.model()
    model.load_state_dict(torch.load(args.previous/'head_af.pt',map_location='cpu',weights_only=True))
    model = model.to(device,memory_format=torch.channels_last)
    cal, frames, labels, fit_count = head.load(args.dataset,'train',device,tiny=args.tiny)
    ids_cal = np.arange(len(cal[0]))
    prior, prior_threshold = wider.legacy_weights(args.previous/'head_af_weights.inc')
    metrics = tiny_metrics if args.tiny or args.portrait else wider.metrics
    baseline = metrics(wider.score_rows(prior,cal,ids_cal,device),prior_threshold)
    print('Reference calibration',baseline,flush=True)
    optimizer = torch.optim.AdamW(model.parameters(),lr=.00035 if args.portrait else .00055 if args.tiny else .00085,fused=True)
    scheduler = torch.optim.lr_scheduler.CosineAnnealingLR(optimizer,args.epochs,eta_min=.00006)
    scaler = torch.amp.GradScaler('cuda')
    best = -1.
    history = []
    # Fold half-pixel center and width rounding corrections into the existing
    # output bias. The firmware decoder and the number of MACs stay unchanged.
    if args.tiny or args.portrait:
        correction = model[-1].bias.new_tensor([0,8,8,2,2])/256
    for epoch in range(1,args.epochs+1):
        model.train()
        total = torch.zeros((),device=device)
        for ids in torch.randperm(len(frames),device=device).split(128):
            x = frames[ids,None].float()/128-1
            y = labels[ids]
            flip = torch.rand((len(ids),1,1,1),device=device)<.5
            mirror = y.flip(3)
            mirror[:,1].neg_()
            y = torch.where(flip,mirror,y)
            x = torch.where(flip,x.flip(3),x)
            contrast, offset = torch.rand((2,len(ids),1,1,1),device=device)
            x = (x*(.7+contrast*.57)+offset*.44-.22).clamp_(-1,127/128)
            optimizer.zero_grad(set_to_none=True)
            with torch.autocast('cuda'):
                pred = forward(model,x)
            value = loss(pred,y,tiny=args.tiny,portrait=args.portrait)
            scaler.scale(value).backward()
            scaler.step(optimizer)
            scaler.update()
            total += value.detach()*len(ids)
        scheduler.step()
        if args.tiny or args.portrait:
            raw_bias = model[-1].bias.detach().clone()
            model[-1].bias.detach().add_(correction)
        layers = wider.quantized_layers(model)
        rows = wider.score_rows(layers,cal,ids_cal,device)
        if args.tiny or args.portrait:
            score, rank = tiny_calibration(rows,baseline,portrait=args.portrait)
        else:
            score = calibrate(rows)
            rank = score['f1']
        history.append(dict(epoch=epoch,loss=float(total)/len(frames),calibration=score))
        print(f"Epoch {epoch:02d} loss {history[-1]['loss']:.4f} hits {score['localized']}/{score['usable']} "
              f"wrong {score['emitted']-score['localized']} bg {score['background_false']}/{score['background']} "
              f"F1 {score['f1']:.4f} tiny {score['by_largest_short_side']['8-15']['localized']}",flush=True)
        if rank>best:
            best, selected, weights, calibration = rank, epoch, layers, score
            torch.save(model.state_dict(),args.output/'head_af.pt')
            af.export(args.output/'head_af_weights.inc',weights,score['threshold'],
                      'tools/head_af_refine.py from CrowdHuman head boxes')
        if args.tiny or args.portrait:
            model[-1].bias.detach().copy_(raw_bias)
    del frames,labels
    val = head.load(args.dataset,'val',device)
    ids_val = np.arange(len(val[0]))
    report = dict(seed=seed, tiny=args.tiny, portrait=args.portrait, fit_images=fit_count, selected_epoch=selected, epochs=args.epochs,
                  calibration=calibration, baseline_calibration=baseline, history=history,
                  validation=metrics(wider.score_rows(weights,val,ids_val,device),calibration['threshold']),
                  baseline_validation=metrics(wider.score_rows(prior,val,ids_val,device),prior_threshold))
    (args.output/'metrics.json').write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print('Selected',selected,report['validation'],flush=True)


if __name__ == '__main__':
    main()
