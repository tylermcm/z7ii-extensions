"""Train a pair of eye heatmaps for a square BA2 face ROI, independent of the USB replay images."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import argparse
import json
import sys

import cv2
import numpy as np
import torch
from torch import nn
from torch.nn import functional as F

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
import face_af_train as af
import face_af_wider as wider
import head_af_refine as ref

SEED = 721411
CHANNELS = (1,6,8,12,16,16)


def model():
    layers = []
    for i,(a,b) in enumerate(zip(CHANNELS,CHANNELS[1:])):
        layers.extend([nn.Conv2d(a,b,3,2 if i<2 else 1,1,bias=False),nn.BatchNorm2d(b),nn.ReLU()])
    layers.append(nn.Conv2d(16,6,1))
    net = nn.Sequential(*layers)
    with torch.no_grad():
        net[-1].bias[:2].fill_(-3)
    return net


def samples(root):
    items = {}
    for line in (root/'retinaface_gt_v1.1/train/label.txt').read_text('utf-8-sig').splitlines():
        if line.startswith('# '):
            name = line[2:].strip()
        elif line.strip():
            items.setdefault(name,[]).append(list(map(float,line.split()[:10])))
    rng = np.random.default_rng(SEED)
    jobs = []
    for name in rng.permutation(sorted(items)):
        boxes = items[name]
        valid = []
        for row in boxes:
            if len(row)<10 or row[6] or row[9]:
                continue
            x,y,w,h,l,u,_,r,v,_ = row
            if (min(w,h)>=24 and x<=l<r<=x+w and y<=min(u,v)<=max(u,v)<=y+h
                    and .18*w<r-l<.68*w and abs(u-v)<.3*h):
                valid.append(row)
        if valid:
            jobs.append((root/'WIDER_train/images'/name,boxes,valid,int(rng.integers(2**31))))
    return jobs


def prepare(job):
    path,boxes,valid,seed=job
    rng=np.random.default_rng(seed)
    im=cv2.imdecode(np.fromfile(path,dtype=np.uint8),cv2.IMREAD_GRAYSCALE)
    H,W=im.shape
    data=[]
    for j in rng.permutation(len(valid))[:4]:
        x,y,w,h,l,u,_,r,v,_=valid[j]
        side=(w+.78*h)*.5*rng.uniform(.85,1.15)
        cx=x+w*(.5+rng.uniform(-.09,.09))
        cy=y+h*(.54+rng.uniform(-.07,.07))
        eyes=(np.array([[l,u],[r,v]])-[cx,cy])*(26/side)+16
        if not ((eyes>0)&(eyes<[32,24])).all():
            continue
        # Resample a view with camera-like pixel pitch before extracting the eye region.
        pitch=int(rng.integers(16,65))
        scale=pitch/side
        m=np.float32([[scale,0,pitch-cx*scale],[0,scale,pitch-cy*scale]])
        patch=cv2.warpAffine(im,m,(2*pitch,2*pitch),borderValue=128)
        data.append((crop(patch,pitch,pitch,pitch),eyes,pitch))
    boxes=np.array([r[:4] for r in boxes])
    for _ in range(8):
        side=int(rng.uniform(.08,.25)*min(H,W))
        x,y=rng.integers(0,[W-side+1,H-side+1])
        if np.any((boxes[:,0]<x+side)&(boxes[:,1]<y+side)&
                  (boxes[:,0]+boxes[:,2]>x)&(boxes[:,1]+boxes[:,3]>y)):
            continue
        data.append((cv2.resize(im[y:y+side,x:x+side],(32,24),interpolation=cv2.INTER_AREA),np.zeros((2,2)),0))
        break
    return data


def crop(frame,x,y,side):
    shifts=((2*np.arange(32)-31)*side+26)//52
    return frame[np.ix_((y+shifts[:24]).clip(0,len(frame)-1),(x+shifts).clip(0,frame.shape[1]-1))]


def dataset(jobs):
    with ThreadPoolExecutor(max_workers=5) as pool:
        views=[v for group in pool.map(prepare,jobs) for v in group]
    images,points,sizes=map(np.stack,zip(*views))
    print('Images',len(jobs),'views',len(images),'background',sum(sizes==0),flush=True)
    return images,points.astype(np.float32),sizes


def objective(pred,pts,positive,grid):
    d=pts[:,:,:,None,None]/4-grid
    center=(d.abs()<.5).all(2) & positive[:,None,None,None]
    logits=pred[:,:2]
    prob=logits.sigmoid()
    cls=torch.where(center,F.softplus(-logits)*(1-prob).square(),F.softplus(logits)*prob.square())
    err=F.smooth_l1_loss(pred[:,2:].reshape_as(d),d,beta=.15,reduction='none').sum(2)
    return (cls+center*err).sum()/center.sum().clamp_min(1)


def predict(layers,images):
    out=af.predict(layers,images).transpose(0,2,3,1).reshape(len(images),48,6)
    idx=out[:,:,:2].argmax(1)
    vals=out[np.arange(len(out))[:,None],idx]
    score=vals[:,[0,1],[0,1]]
    offset=np.stack([vals[:,0,2:4],vals[:,1,4:6]],1).clip(-128,128)
    xy=np.stack([idx%8,idx//8],2)*4+2+offset/64
    return score,xy


def evaluate(data,pred,gate,mask=None):
    _,target,size=data
    scores,xy=pred
    if mask is None:
        mask=np.ones(len(size),bool)
    ok=(size>0)&mask
    errors=np.linalg.norm(xy-target,axis=2)
    good=errors<=.2*np.linalg.norm(target[:,0]-target[:,1],axis=1)[:,None]
    active=(scores>=gate)&ok[:,None]
    return dict(threshold=int(gate),faces=int(ok.sum()),correct=int((active&good).sum()),
                wrong=int((active&~good).sum()),both=int((active&good).all(1).sum()),
                background=int(((size==0)&mask).sum()),
                false_background=int(((scores>=gate).any(1)&(size==0)&mask).sum()))


def calibrate(data,pred):
    scores,xy=pred
    _,target,size=data
    ok=size>0
    good=np.linalg.norm(xy-target,axis=2)<=.2*np.linalg.norm(target[:,0]-target[:,1],axis=1)[:,None]
    gates=np.r_[np.unique(scores),scores.max()+1]
    def count(v):
        return v.size-np.searchsorted(np.sort(v.flatten()),gates)
    right=count(scores[ok[:,None]&good])
    wrong=count(scores[ok[:,None]&~good])
    bg=count(scores[~ok].max(1))
    risk=(bg>.005*(~ok).sum())|(wrong>.025*(wrong+right))
    utility=right-4*wrong-10*bg
    utility[risk]=-1
    i=utility.argmax()
    return evaluate(data,pred,gates[i]),int(utility[i])


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('dataset',type=Path)
    p.add_argument('output',type=Path)
    p.add_argument('--epochs',type=int,default=32)
    args=p.parse_args()
    out=args.output
    out.mkdir(exist_ok=True,parents=True)
    cv2.setNumThreads(1)
    torch.set_num_threads(4)
    torch.manual_seed(SEED)
    jobs=samples(args.dataset)
    print('Usable source images',len(jobs),flush=True)
    cal=dataset(jobs[:800])
    train=dataset(jobs[1600:])
    imgs,pts,side=[torch.from_numpy(x).cuda() for x in train]
    grid=torch.stack(torch.meshgrid(torch.arange(8),torch.arange(6),indexing='xy')).cuda()+.5
    net=model().to('cuda',memory_format=torch.channels_last)
    opt=torch.optim.AdamW(net.parameters(),lr=.003,fused=True)
    schedule=torch.optim.lr_scheduler.CosineAnnealingLR(opt,args.epochs,eta_min=.00015)
    best=-1
    for epoch in range(1,args.epochs+1):
        net.train()
        for ids in torch.randperm(len(imgs),device='cuda').split(192):
            x=imgs[ids,None].float()/128-1
            y=pts[ids]
            flip=torch.rand((len(ids),1,1),device='cuda')<.5
            rev=y.flip(1)
            rev[:,:,0]=32-rev[:,:,0]
            y=torch.where(flip,rev,y)
            x=torch.where(flip[:,None],x.flip(3),x)
            contrast,offset=torch.rand((2,len(ids),1,1,1),device='cuda')
            x=(x*(.65+.7*contrast)+offset*.45-.225).clamp_(-1,127/128)
            opt.zero_grad(set_to_none=True)
            value=objective(ref.forward(net,x),y,side[ids]>0,grid)
            value.backward()
            opt.step()
        schedule.step()
        layers=wider.quantized_layers(net)
        result,rank=calibrate(cal,predict(layers,cal[0]))
        print(epoch,result,flush=True)
        if rank>best:
            best,chosen,weights,report=rank,epoch,layers,result
            torch.save(net.state_dict(),out/'eyes.pt')
    gate=report['threshold']
    af.export(out/'eyes.inc',weights,gate,'tools/portrait_af/train_eyes.py')
    header=out/'eyes.inc'
    header.write_text(header.read_text('ascii').replace('face_weights','eye_weights').replace('face_bias','eye_bias')
                      .replace('face_layers','eye_layers').replace('FACE_LOGIT_THRESHOLD','EYE_LOGIT_THRESHOLD'),'ascii')
    test=dataset(jobs[800:1600])
    pred=predict(weights,test[0])
    scores=dict(seed=SEED,epoch=chosen,training_images=len(jobs)-1600,calibration=report,
                test=evaluate(test,pred,gate),by_roi_size={})
    for lo,hi in [(16,32),(32,64),(64,65)]:
        scores['by_roi_size'][f'{lo}-{hi-1}']=evaluate(test,pred,gate,(test[2]>=lo)&(test[2]<hi))
    (out/'metrics.json').write_text(json.dumps(scores, indent=2)+'\n',encoding='utf-8')
    print(scores,flush=True)


if __name__=='__main__':
    main()
