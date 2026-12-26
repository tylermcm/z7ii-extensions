"""Cases for the enlarged live view on the simulated display. Needs clang, ld.lld, unicorn and numpy.
--pixels: real picture memory, few cases. Otherwise the enlarger only marks the memory.
--random N: random button presses and state changes for about 20 seconds, N is the first seed.
Optional argument: file for a sample log. The three can run at the same time."""
from simulated_display import *
import random,re,time
OFF,A,B,C,D=range(5)  # Steps of the cycle button: 2.0x and 1.4x in memory, then both by the display.
ALL=('camera','width','never','resets','late')
only=lambda out,*kinds: set(out)<=set(kinds)
def start(model='camera',step=OFF,d=0,**k):
    c=Cam(model,**k); c.display(d); c.live(3)
    for _ in range(step): c.press(); c.live(8)
    return c
def finish(out,kind):
    """Normal frames first, then only the wanted kind."""
    at=out.index(kind); return set(out[:at])<={'normal'} and set(out[at:])=={kind},at

if REAL_PIXELS:
    sys.path.insert(0,str(Path(__file__).resolve().parents[1])); import test_teleconverter_enlarge as E
    noise=np.random.default_rng(7)
    def scene(s,g):
        p=noise.integers(16,236,(g['rows']*3//2,g['pitch']),dtype=np.uint8); s.pictures[s.n%SLOTS]=p; return p.tobytes()
    Cam.scene,Cam.pictures=scene,{}
    def screen(c,d):
        """The brightness the display shows, from its registers alone."""
        v=c.shown(d); g=c.geo[d]; m=np.frombuffer(c.uc.mem_read(FRAMES+SLOT*v['slot'],g['pitch']*g['rows']),np.uint8).reshape(g['rows'],g['pitch'])
        part=m[v['top']:v['top']+v['h'],v['left']:v['left']+v['w']]; rows=np.arange(v['h']*v['num']//v['den'])*v['den']//v['num']; cols=np.arange(v['w']*v['num']//v['den'])*v['den']//v['num']
        return part[rows][:,cols],v
    for d in (0,1):
        for step,(num,den) in ((A,(2,1)),(B,(11,8))):
            c=Cam(); c.display(d); [c.press() for _ in range(step)]; c.live(7); g=c.geo[d]; seen,v=screen(c,d)
            sent=c.pictures[v['slot']][:g['h'],:g['w']]; W=(4032/8256,2688/5504) if step==A else (5952/8256,3968/5504)
            side,edge=[(max(0,n-int(n*w*num/den))//2+a)//b*b for n,w,a,b in ((g['w'],W[0],2,4),(g['h'],W[1],1,2))]
            want=E.reference(sent,1,num,den,side,edge,16,1); want[0,:32]=seen[0,:32]
            assert c.kind()=='memory' and seen.shape==want.shape and (seen==want).all(); t=c.trial(d,step); assert t['work_smooth'][0]>0 and t['unsuitable']==0
            print('pixels:','viewfinder' if d else 'screen',f'{num}/{den}: every pixel on the display is the middle of the frame, enlarged; black border {side}x{edge}')
    sys.exit()

# random orders of everything
if '--random' in sys.argv:
    first=int(sys.argv[sys.argv.index('--random')+1]); t0=time.time(); runs=first; refreshes=0
    while time.time()-t0<20:
        rng=random.Random(2000+runs); model=rng.choice(ALL); c=Cam(model); runs+=1; flags={}; late=model=='late'
        for ev in range(rng.randrange(8,30)):
            k=rng.randrange(12)
            if k<4: c.press()
            elif k==4: c.choose(rng.randrange(3))
            elif k==5: c.display(1-c.d); [q.clear() for q in c.queue.values()]
            elif k==6: a=rng.choice([0xb1824f0c,0xb1828174]); c.byte(a,2); flags[a]=1
            elif k==7:
                for a in list(flags): c.byte(a,0)
                flags.clear()
            elif k==8: [c.produce(c.d) for _ in range(rng.randrange(1,3)) if len(c.queue[c.d])<2]
            elif k==9 and model!='never': c.shape_to(**(dict(h=576,y0=52,y1=628) if c.d==0 and rng.random()<.5 else {}))
            for _ in range(rng.choice([0,1,3,12])):
                out=c.live(1,site=rng.choice([None,None,None,2])); refreshes+=2
                for x in out:
                    assert x!='broken' or late,(runs-1,ev,model,out,c.shown(),c.geo[c.d])
        for a in list(flags): c.byte(a,0)
        c.choose(0)
        for d in (0,1):
            c.display(d); [q.clear() for q in c.queue.values()]; c.geo[d]=dict(EVF if d else LCD); out=c.live(6)
            if model!='never': assert out[-1]=='normal' and c.reg(d,0x400)==0 and c.reg(d,0x404)==0x101,(runs-1,model,d,out,c.shown())
        assert not c.call('test_both')
    print('X',runs-first,'random sessions,',refreshes,'refreshes: never a wrong part of the frame, all native after off')
    sys.exit()

c=Cam(); start_code=bytes(c.code.raw); assert only(c.live(20),'normal'); code=bytes(c.code.raw); changed=[i for i in range(len(code)) if code[i]!=start_code[i]]
assert all(code[x-CODE:x-CODE+4]==start_code[x-CODE:x-CODE+4] for x in SITES); print('A before the button: submit calls are native')
for model in ALL:
    for d in (0,1):
        c=Cam(model); c.display(d); c.live(3); times=[]
        for step,kind in ((A,'memory'),(B,'memory'),(C,'scaler'),(D,'scaler')):
            assert c.press()=={A:2,B:1,C:2,D:1}[step]; out=c.live(14);
            bad=out.count('broken'); assert bad<=(1 if model=='late' else 0),(model,d,step,out); after=out.index(kind); times.append(after)
            assert {x for x in out[after:] if x!='broken'}=={kind} and set(out[6 if after<6 else after:])=={kind},(model,d,step,out)
            v=c.shown(); t=c.trial(d,step); assert t['zoomed']>8 and t['unsuitable']==0 and c.call('test_running') and c.call('test_scale',4 if d else 1)==(8192 if step in (A,C) else 5632),(t,)
            if step in (A,B): assert c.whole(v) and v['mark'][1]==(2 if step==A else 11)
            else: assert c.reg(d,0x400)==1 and t['written']>=1 and t['foreign']==0 and (model=='late' or t['kept']>10)
        assert c.press()==0; out=c.live(8); assert set(out[4:])=={'normal'} and out.count('broken')<=(model=='late') and c.reg(d,0x400)==0 and c.reg(d,0x404)==c.reg(d,0x408)==0x101 and not c.call('test_both'),(model,d,out)
    print('B',model,'- all steps on screen and viewfinder, no broken picture'+(' for longer than one refresh' if model=='late' else '')+'; refreshes until enlarged',times)
# what the owner saw: the crop at submit without the registers
old=Cam(); old.live(3)
real=old.after; old.after=lambda d,cmd: None
[old.press() for _ in range(3)]; [old.call('test_gui') for _ in range(2)]; out=old.live(12); v=old.shown(); assert out[-1]=='broken' or v['num']==1; print('C the build of the first test would show:',out[-1],{k:v[k] for k in ('left','top','w','h','num')})
# toggles
c=Cam(); c.live(3); c.choose(2); ok,at=finish(c.live(10),'memory'); assert ok; assert c.call('test_running') and c.get('choice')==2
c.choose(1); out=c.live(8); assert only(out,'memory') and c.shown()['mark'][1]==11,out; c.choose(0); out=c.live(6); assert set(out[4:])=={'normal'}; print('D the 1.4x and 2.0x buttons; a switch between them never shows the full picture')
# leaving and coming back
for step,kind in ((A,'memory'),(C,'scaler')):
    for name,(on,off) in {'menu':(lambda c:c.byte(0xb1824f0c,1),lambda c:c.byte(0xb1824f0c,0)),'playback':(lambda c:c.byte(0xb1828174,2),lambda c:c.byte(0xb1828174,0)),'magnifier':(lambda c:c.poke(0xb202c014,1<<16),lambda c:c.poke(0xb202c014,0)),'movie':(lambda c:c.poke(0xb25519b8,1),lambda c:c.poke(0xb25519b8,0))}.items():
        c=start(step=step); assert c.kind()==kind; on(c); out=c.live(8); assert c.call('test_scale',1)==0 and not c.call('test_running') and c.boxes([(100,100,40,40)],3,0)[0],name; assert name=='movie' or (set(out[4:])=={'normal'} and 'broken' not in out),(step,name,out); off(c); out=c.live(6); assert 'broken' not in out and set(out[4:])=={kind},(name,out)
        assert all(x[2]==0xb0400100 for x in c.calls[-20:]) or step==C
    print('E',kind,'- native in menu, playback, magnifier and movie, enlarged again at the first frame after')
# playback picture while our scaler is on: another address
c=start(step=C); c.byte(0xb1828174,2); c.poke(0x20144210,0xcbf33000); c.after(0,0x1f); assert c.reg(0,0x400)==0 and c.reg(0,0x204)==0x02aa0400 and c.reg(0,0x600)==0; print('F another picture gets its normal size back with its first message')
# other display
c=start(step=A); c.display(1); out=c.live(10); assert finish(out,'memory')[0],out; c.display(0); out=c.live(4); assert only(out,'memory'); c=start(step=C); c.display(1); out=c.live(10); assert finish(out,'scaler')[0],out
c.press(); c.press(); c.live(6); assert c.kind()=='normal'; c.display(0); out=c.live(6); assert set(out[2:])=={'normal'} and not c.call('test_both'),out; print('G each display on its own; back on the screen it is enlarged at once')
# the same memory shown twice, a frame for a second display
c=start(step=A); c.produce(0,again=True); assert c.trial(0,A)['again']==1; c.message(0); assert c.kind()=='memory'; assert c.live(3).count('memory')==6; n=len(c.calls); c.produce(0,secondary=1); assert c.call('test_calls',1,0)==1 and len(c.calls)==n+1; print('H a frame that is shown twice is enlarged once')
# routes and calls seen on the camera
c=Cam(); c.live(3); c.choose(2); c.call('test_gui')
for i in range(6): c.produce(0,site=2,route=0); c.produce(0,site=2,route=1,again=True); c.message(0); c.message(0); c.us+=c.period-(c.us-5000000)%c.period
assert 32000<c.view(0)['interval']<34000 and c.view(0)['measured']>=4,c.view(0)
c=start(step=A);
for site,route in ((0,1),(2,0),(2,1),(3,1),(4,0)): assert only(c.live(3,site=site,route=route),'memory')
c=start(step=A,d=1); assert only(c.live(3,site=1,route=5),'memory'); c=start(step=A); c.calls.clear(); c.produce(0,route=3); assert c.calls[-1][2]==0xb0400100; print('I every call on both displays; an unknown route stays native')
# speed
def slow(us,period,step=A,d=0): c=Cam(cost=us); c.period=period; c.display(d); c.live(6); [c.press() for _ in range(step)]; c.live(30); return c
c=slow(8000,33333); v=c.view(0); assert v['quality']==1 and v['interval'] in range(33000,34000),v
c=slow(28000,33333); v=c.view(0); t=c.trial(0,A); assert v['quality']==0 and t['work_smooth'][0]==4 and t['ended']==0 and c.kind()=='memory',(v,t)
c=slow(14000,16667,d=1); v=c.view(1); assert v['quality']==0 and c.kind()=='memory',v; c=slow(11000,16667,d=1); assert c.view(1)['quality']==1
c=slow(50000,33333); t=c.trial(0,A); assert t['ended']==3 and c.kind()=='normal' and not c.call('test_running') and c.call('test_why',A)==32,(t,c.call('test_why',A)); c.press(); c.live(20); assert c.kind()=='normal' and c.trial(0,B)['ended']==3; c.press(); c.live(5); assert c.kind()=='scaler'
c.press(); c.press(); c.live(4); c.cost=8000; c.press(); assert set(c.live(6)[-4:])=={'memory'}; print('J too slow: first without smoothing, then native; a new press tries again')
for us,period,stays in ((36000,33333,0),(44000,33333,0),(28000,33333,1),(20000,16667,0),(14000,16667,1),(44000,60000,1)):
    c=slow(us,period); assert (c.kind()=='memory')==bool(stays) and c.trial(0,A)['ended']==(0 if stays else 3),(us,period,c.trial(0,A))
c=slow(8000,33333); c.cost=47000; c.press(); c.live(20); assert c.kind()=='normal' and c.call('test_refused',0)==0x10000<<B; c.cost=20000; c.choose(2); c.live(5); assert c.kind()=='memory'
c=slow(8000,33333); c.cost=60000; c.byte(0xb23f6a80,4); c.live(20); assert c.kind()=='memory' and c.trial(0,A)['ended']==0; c.byte(0xb23f6a80,2); print('  the task always rests, a slow 1.4x does not block 2.0x, a burst does not end a step')
c=slow(8000,33333); c.cost=60000; c.live(3); c.cost=8000; c.live(5); assert c.view(0)['quality']==1; c.cost=60000; c.live(5); c.cost=8000; assert c.view(0)['quality']==0; c.choose(2); c.live(5); assert c.view(0)['quality']==1; print('  three slow frames are forgiven; every press tries the smooth way again')
# memory of unknown kind, uncached and cached
c=start(step=A); c.memory(0x14426); c.live(3); assert c.shown()['mark'][3]==1; c.memory(0x14422); c.live(3); assert c.shown()['mark'][3]==0; c.memory(0x10c0e); out=c.live(4); assert set(out[2:])=={'normal'} and c.trial(0,A)['unsuitable']>=3; print('K unknown memory is left alone')
# shapes
c=start(step=A); c.shape_to(h=576,y0=52,y1=628); out=c.live(8); assert 'broken' not in [x for x in out[2:]] and out[-1]=='memory'; s=c.trial(0,A); assert s['native'][0]==576<<16|1024
c.shape_to(w=1000,x1=1000); out=c.live(8); assert set(out[3:])=={'normal'} and c.trial(0,A)['ended']==2; c.shape_to(); assert c.live(6)[-1]=='memory'
c=start(step=C); c.shape_to(h=576,y0=52,y1=628); out=c.live(8); assert out[-1]=='scaler',out
for d in (0,1):
    for step in (A,B,C,D): c=start(d=d); c.press(); c.set('live_source',8256|4640<<16); [(c.press(),c.set('live_source',8256|4640<<16)) for _ in range(step-1)]; out=c.live(10); assert set(out)=={'normal'} and c.trial(d,step)['ended']==2 and not c.call('test_running'),(d,step,out)
print('L another frame shape gets its own plan, an unsuitable one stays native')
# conditions
c=Cam(); c.live(3); c.call('test_press',0); c.set('choice',2); c.set('capture_area',0); c.set('live_source',8256|5504<<16); assert only(c.live(10),'normal') and c.call('test_why',A)==4; c.set('capture_area',9); assert finish(c.live(8),'memory')[0]; c.set('choice',1); assert only(c.live(4)[2:],'normal') and c.call('test_running')==0; print('M waits for the crop, ends with another choice in the menu')
c=Cam(known=False); c.live(3); c.press(); assert only(c.live(12),'normal') and c.call('test_why',A)==16 and bytes(c.code.raw)[SITES[0]-CODE:SITES[0]-CODE+4]==struct.pack('<I',WORDS[0]); print('N unknown code: not patched')
c=start(step=A); c.live(30); n=c.trial(0,A)['zoomed']; f=c.call('test_press',2); c.produce(0); c.message(0); t=c.trial(0,A); assert t['tries']==1 and t['zoomed']>=n and t['plain']==0,t; c.apply(f); c.set('capture_area',0); c.live(5); assert c.trial(0,A)['plain']==0; c.set('capture_area',8); assert c.live(4)[-1]=='memory'; print('  a frame between a press and the next pass belongs to the step before')
c=start(step=A); c.call('test_changing',1); assert set(c.live(4)[2:])=={'normal'} and c.trial(0,A)['busy']>=4; c.call('test_changing',0); assert c.live(3)[-1]=='memory'
c=Cam(model='writes'); c.live(3); c.press(); c.live(12); t=c.trial(0,A); assert t['lost']>4 and t['intact']==0,t; c=start(step=A); c.live(12); t=c.trial(0,A); assert t['intact']>10 and t['lost']<=1,t; print('  the log tells if the camera writes into a frame it has handed over')
c=Cam(); c.set('parked',0); c.press(); assert only(c.live(8),'normal'); c.set('parked',1); assert finish(c.live(12),'memory')[0]; print('O busy installer is retried')
# frames stop
for step in (A,C):
    c=start(step=step-1) if step>1 else start(); c.press(); c.live(8); assert c.trial(0,step)['zoomed']>1;
    for i in range(80): c.us+=16000; c.call('test_gui')
    assert c.trial(0,step)['ended']==1; c.live(6); assert c.kind()=='normal' and c.call('test_why',step)==32
c=start(step=A); c.live(30)
for i in range(300): c.us+=16000; c.call('test_gui')
assert c.live(3)[-1]=='memory'
c=start(); c.press(); c.live(8); assert 1<c.trial(0,A)['zoomed']<20; c.us+=4000000; c.call('test_gui'); assert c.trial(0,A)['ended']==0 and c.live(3)[-1]=='memory'
print('P frames that stop at once end the step; a long exposure later on does not')
# registers of a display that is off, foreign scaler
c=start(step=C); c.power(0); [(c.after(0,x),c.call('test_gui')) for x in (4,5,0x1e,0x1f,7)]; c.power(1); assert c.live(4)[-1]=='scaler'
c=start(step=C); c.uc.mem_protect(0x20140000,0x10000,UC_PROT_NONE); [c.after(0,x) for x in (2,7,9,0x11)]; c.uc.mem_protect(0x20140000,0x10000,UC_PROT_READ|UC_PROT_WRITE)
c=Cam(); c.poke(0x20144400,1,0x405,0x405); c.live(3); [c.press() for _ in range(3)]; c.live(10); assert c.trial(0,C)['foreign']>5 and c.reg(0,0x404)==0x405 and not c.call('test_both')
c=Cam(); c.poke(0x20144404,0x20000101,0x40000101); c.live(3); [c.press() for _ in range(3)]; c.live(10); assert (c.reg(0,0x404),c.reg(0,0x408))==(0x20000102,0x40000102); c.press(); c.press(); c.live(6); assert (c.reg(0,0x404),c.reg(0,0x408),c.reg(0,0x400))==(0x20000101,0x40000101,0); print('Q registers: not while the display is off, never against a scaler of the camera, other bits kept')
# boxes: a point of the native picture lands on the same detail
rng=random.Random(5)
for trial in range(24):
    c=Cam(); d=trial&1; c.display(d); g=c.geo[d]; c.live(5); view=(g['x0'],g['y0'],g['x1'],g['y1'])
    for step in (A,B,C,D):
        c.press(); c.live(8); r=11/8 if step in (B,D) else 2; v=c.shown()
        if step in (A,B): where=lambda x,y: (g['x0']+g['w']/2+(x-g['w']/2)*r,g['y0']+g['h']/2+(y-g['h']/2)*r)
        else: where=lambda x,y: (v['x']+(x-v['left'])*r,v['y']+(y-v['top'])*r)
        rects=[(rng.randrange(view[0],view[2]-30),rng.randrange(view[1],view[3]-30),rng.randrange(8,30),rng.randrange(8,30)) for _ in range(rng.choice([1,2,9,42]))]
        same,out=c.boxes(rects,3,d,view=view); assert not same
        for a,b in zip(rects,out):
            p=where(a[0]-view[0],a[1]-view[1]); q=where(a[0]+a[2]-view[0],a[1]+a[3]-view[1])
            for k in (0,1):
                lo,hi=view[k],view[k+2]; e0,e1=max(p[k],lo),min(q[k],hi)
                if e1-e0>=5: assert abs(b[k]-e0)<=2 and abs(b[k]+b[k+2]-e1)<=2,(step,a,b,p,q,view)
                assert lo<=b[k] and b[k]+b[k+2]<=hi and b[k+2]>=4
print('T focus boxes within 2 pixels of the detail in every step')
c=Cam(); assert c.boxes([(10,10,30,30)],3,0)[0]; c.live(5); c.press(); c.live(8); over=0
for trial in range(2000):
    k=rng.choice([1,7]); w,h=rng.randrange(4,1000),rng.randrange(4,670); r=[(rng.randrange(0,1024-w),rng.randrange(0,682-h),w,h)]+([(500,300,40,40)] if k==7 else [])
    c.set('wide_scale',rng.choice([0,0x0a0a,0x1414,0x3f05,0x1e1e])); ready=rng.choice([0,1]); c.call('test_bitmap_ready',ready); same,b=c.boxes(r,k,0)
    pitch=(b[0][2]+15)&~15; size=pitch*b[0][3]*3
    if same: over+=1; continue
    assert b[0][0]>=2 and b[0][1]>=2 and b[0][0]+pitch<=1024 and b[0][1]+b[0][3]<=682 and b[0][2]%2==b[0][3]%2==0 and size<=(5 if ready else 1)*0x303f<<7,(r,b)
print('U 2000 wide-area frames stay inside view and bitmap memory; native size kept',over,'times')
# dark frame and step squares
def mask(c,area,w=720,h=480): m=0xb0800000; c.call('test_mask',w,h,area,m); return [c.peek(m+16*i,4) for i in range(8)]
none=(0,)*4; c=Cam(); c.live(5); c.press(); a=mask(c,9); assert none not in a[:5] and a[5:]==[none]*3; c.live(8); b=mask(c,9); assert b[:4]==[none]*4 and b[4]==a[4]
for step in (B,C,D): c.press(); c.live(5); b=mask(c,8 if step in (B,D) else 9); assert b[:4]==[none]*4 and [x!=none for x in b[4:]]==[i<step for i in range(4)],(step,b)
c.press(); c.choose(2); assert none not in mask(c,9)[:4] and mask(c,9)[4:]==[none]*4; c.live(5); assert mask(c,9)==[none]*8; print('V dark frame only until enlarged; squares only for the cycle button')
# a full log: every state on both displays
c=Cam()
for d in (0,1):
    c.display(d)
    for a in (0,1,4,7): c.area=a; c.live(25)
    c.area=0
for d in (0,1):
    c.display(d)
    for step in range(4): c.press(); c.live(60)
    c.press(); c.live(60)
for i in range(9): c.poke(0xb0900000,*range(i,i+15)); c.call('test_touch',0xb0900000)
t=c.log(); st=re.findall('state=(.*)\r',t); one=['fx','dx','16_9','other_area','step_1','step_2','step_3','step_4','after_test']; assert st==one*2,st
print('W full display log',len(t),'bytes,',t.count('\n'),'lines, touches',t.count('touch=')//2)
if sys.argv[1:]: open(sys.argv[1],'w').write(t)
