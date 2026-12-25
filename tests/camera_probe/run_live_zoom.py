"""Cases for the enlarged live view. Needs clang, ld.lld, unicorn and numpy. Optional argument: file for a sample log."""
from simulated_display import *
Z20=(512,340,256,170,0,1,1024,681); Z14=(736,496,144,92,6,0,1018,682); FULL=(1024,682,0,0,0,0,1024,682)
def code(c): return bytes(c.code.raw)
c=Cam(); start=code(c); c.live(40); assert c.shown[0]==FULL and all(x[2]==0xb0400000+0x100 for x in c.calls) and c.reg(0,0x400)==0
first=code(c); assert [i for i in range(len(first)) if first[i]!=start[i]][0]>=0xffcf0-0 and first[SITES[0]-CODE:SITES[0]-CODE+4]==start[SITES[0]-CODE:SITES[0]-CODE+4]; print('A before the button: only the frame hook, frames native')
assert c.press()==2; assert c.call('test_running')==0
seen=[];
for i in range(60): c.live(1); seen.append(c.shown[0])
k=seen.index(Z20); assert set(seen[:k])=={FULL} and set(seen[k:])=={Z20},(k,set(seen)); print('B 2.0x after',k,'frames; surface',[hex(x) for x in c.calls[-1][3]],[hex(x) for x in c.calls[-1][4]])
assert c.calls[-1][3][2:5]==(0x020002c0,0x01000154,0x0abc00aa) and c.calls[-1][4]==(0x00010000,0x02a90400) and c.reg(0,0x404)==0x102 and c.reg(0,0x204)==0x01540200 and c.reg(0,0x600)==0x10000
assert c.call('test_running') and c.call('test_scale',1)==8192 and c.call('test_scale',4)==0
c.press(); c.live(30); assert c.shown[0]==Z14 and c.calls[-1][3][2:5]==(0x02e002c0,0x009001f0,0x0abc005c) and c.calls[-1][4]==(6,0x02aa03fa) and c.reg(0,0x404)==0x80b and c.call('test_scale',1)==5632; print('C 1.4x ok')
c.press(); c.live(30); assert c.shown[0]==Z20 and c.trial(0,3)['tries']==1 and c.call('test_forced')==0; print('D step 3 changes nothing when the camera scales by itself')
assert c.press()==0; c.live(20); assert c.shown[0]==FULL and c.reg(0,0x400)==0 and c.call('test_scale',1)==0; print('E off: native again')
for name,(on,off) in {'menu':(lambda:c.byte(0xb1824f0c,1),lambda:c.byte(0xb1824f0c,0)),'playback':(lambda:c.byte(0xb1828174,2),lambda:c.byte(0xb1828174,0)),'magnifier':(lambda:c.poke(0xb202c016&~3,1<<16),lambda:c.poke(0xb202c016&~3,0)),'movie':(lambda:c.poke(0xb25519b8,1),lambda:c.poke(0xb25519b8,0)),'power':(lambda:c.byte(0xb2098509,1),lambda:c.byte(0xb2098509,0))}.items():
    if c.call('test_scale',1)==0 or name=='menu':
        while c.press()!=2: pass
        c.live(8)
    c.live(8); assert c.shown[0]==Z20,name; on(); c.calls.clear(); c.shown[0]=None
    for i in range(6): c.clock+=16; c.produce(0); c.queue[0] and c.consume(0); c.call('test_gui')
    assert all(x[2]==0xb0400100 for x in c.calls) and c.shown[0] in (FULL,None),(name,c.shown[0]); off(); c.live(12); assert c.shown[0]==Z20,(name,c.shown[0]); print('F',name,'native, and back')
# one step per display, viewfinder with its own size and route
c=Cam(route=(0,3)); c.geo[1]=dict(rows=816,pitch=1280,w=1220,h=814,l=0,t=0,x0=30,y0=73,x1=1250,y1=887); c.press(); c.live(30); c.display(1); c.live(40); a=c.shown[1]; print('G viewfinder 1220x814 2.0x',a,hex(c.reg(1,0x404))); assert c.reg(1,0x404)==0x102 and a[0]*2==a[6]-a[4] and a[1]*2==a[7]-a[5] and a[4]>=30 and a[6]<=1250
c.display(0); c.live(10); assert c.shown[0]==Z20; c.display(1); c.press(); c.live(20); print('  1.4x',c.shown[1],hex(c.reg(1,0x404)));
# viewfinder frame that the camera already enlarges by 5/4
c=Cam(); c.geo[1]=dict(LCD,x1=1280,y1=852); c.native_ratio[1]=0x405; c.display(1); c.press(); c.live(50); print('H already scaled 5/4:',c.shown[1],hex(c.reg(1,0x404)),'boxes',c.call('test_scale',4)/4096); c.press(); c.live(30); print('  1.4x',c.shown[1],hex(c.reg(1,0x404)),c.call('test_scale',4)/4096)
# native code does not scale
for model in ('small','resets'):
    c=Cam(model); c.poke(0x20144404,0x20000101,0x40000101); c.press(); c.live(60); t=c.trial(0,1); assert c.shown[0]==Z20 and c.reg(0,0x400)==0 and c.call('test_scale',1)==0
    c.press(); c.live(40); c.press(); c.live(40); assert c.reg(0,0x400)==1 and c.reg(0,0x404)&0x1f1f==0x102 and c.call('test_scale',1)==8192 and c.call('test_forced')==0x20144000
    if model=='small': assert c.reg(0,0x404)==0x20000102 and c.reg(0,0x408)==0x40000102
    # off: scaler must be off before a full frame is programmed
    c.press(); hist=[]
    real=c.consume
    for i in range(12):
        c.clock+=16; c.produce(0); real(0); c.call('test_gui'); hist.append((c.shown[0]==FULL,c.reg(0,0x400)))
    assert (True,1) not in hist and c.reg(0,0x400)==0 and c.reg(0,0x404)&0x1f1f==0x101 and c.call('test_forced')==0,hist
    if model=='small': assert c.reg(0,0x404)==0x20000101 and c.reg(0,0x408)==0x40000101
    print('I',model,'step 3 scales by itself and is undone')
c=Cam('small'); [(c.press(),c.live(30)) for _ in range(3)]; assert c.call('test_forced'); c.display(1); c.live(30); assert c.reg(0,0x400)==1; c.press(); c.live(10); assert c.reg(1,0x400)==0; c.display(0); c.live(3); assert c.reg(0,0x400)==0 and c.reg(0,0x404)==0x101; print('J display change: the scaler of the other display is released when it runs again')
c=Cam('small'); [(c.press(),c.live(30)) for _ in range(3)]; c.byte(0xb1824f0c,1); c.message(0,4); assert c.reg(0,0x400)==0 and c.reg(0,0x404)==0x101; print('K menu releases the scaler with its first picture')
c=Cam('ignores'); c.press(); c.live(60); t=c.trial(0,1); assert c.shown[0]==Z20 and c.reg(0,0x204)==0x02aa0400 and c.call('test_scale',1)==0; c.press();c.live(30);c.press(); c.live(30); assert c.reg(0,0x400)==0 and not c.call('test_forced'); print('L crop ignored: scaler never touched')
c=Cam('stops'); c.press(); c.live(40); assert c.dead;
for i in range(150):
    c.clock+=16; c.call('test_gui')
    if not c.call('test_running'): break
assert not c.call('test_running') and i<80; c.dead=False; c.model='scales'; c.live(60); assert c.shown[0]==FULL; print('M frames stop: given up after',i*16,'ms, stays native')
c=Cam(); c.press(); c.live(60); c.live(100);
for i in range(300): c.clock+=16; c.call('test_gui')  # long exposure later on
c.live(5); assert c.shown[0]==Z20; print('N a long exposure does not end the zoom')
c=Cam(); c.press(); c.live(130,bypass=True); assert c.shown[0]==Z20 and c.reg(0,0x404)==0x102; t=c.trial(0,1); print('O frames that bypass the submit calls: queue edits',t)
c.press(); c.live(40,bypass=True); assert c.shown[0]==Z14; c.press(); c.live(20,bypass=True); c.press(); c.live(10,bypass=True); assert c.shown[0]==FULL
c=Cam(known=False); c.press(); c.live(130); assert c.shown[0]==Z20 and code(c)[SITES[0]-CODE:SITES[0]-CODE+4]==struct.pack('<I',WORDS[0]); print('P unknown code: not patched, queue edits instead')
c=Cam(); c.set('parked',0); c.press(); c.live(20); assert c.shown[0]==FULL; c.set('parked',1); c.live(40); assert c.shown[0]==Z20; print('Q busy installer is retried')
c=Cam(); c.press(); c.live(40); c.geo[0]=dict(rows=600,pitch=1024,w=1024,h=576,l=0,t=0,x0=0,y0=53,x1=1024,y1=629); c.calls.clear(); c.live(20); print('R new frame shape:',c.shown[0]); assert c.shown[0][0]==512 and c.shown[0][5]>=53
c=Cam(); c.press(); c.live(40); c.calls.clear(); c.produce(0,secondary=1); assert c.calls[0][2]==0xb0400100
c.live(5); assert c.shown[0]==Z20
for site in range(1,5):
    c.live(19,site=site); assert c.calls[-1][2]==0xb0400100 and c.shown[0]==FULL,(site,'an unchecked call was changed')
    c.live(6,site=site); assert c.shown[0]==Z20; c.live(120,site=site)
t=c.trial(0,1); assert t['edits']==0 and all(t['submits']),t; print('S another call is checked for 20 frames first, then zooms as well')
# review findings
for d in (0,1):
    c=Cam(); c.display(d); c.live(40); c.press(); c.call('test_gui'); c.live(60); t=c.trial(d,1); assert t['edits']==0 and t['submits'][0]>30,t
c=Cam(); c.call('test_gui'); c.press(); c.call('test_gui'); c.live(60); assert c.trial(0,1)['edits']==0; print('R1 a GUI pass before the first frame keeps the main method')
for model in ('enable_only','ratio_only','resets','small'):
    c=Cam(model); [(c.press(),c.live(40)) for _ in range(3)]; n=0
    for i in range(60): c.live(1); n+=c.reg(0,0x400)==1 and c.reg(0,0x404)==c.reg(0,0x408)==0x102
    assert n==60,(model,n); c.press(); c.live(6); assert (c.reg(0,0x400),c.reg(0,0x404),c.reg(0,0x408))==(0,0x101,0x101) and not c.call('test_both'),model
print('R2 partial native writes: always enlarged, always restored')
c=Cam('small'); [(c.press(),c.live(30)) for _ in range(3)]; assert c.reg(0,0x400)==1; c.message(0,4); c.poke(0x20144204,0x02aa0400); c.after(); assert c.reg(0,0x400)==0 and c.reg(0,0x404)==0x101; c.live(3); assert c.reg(0,0x400)==1; print('R3 another picture switches our scaler off at once')
for step in (1,3):
    c=Cam('small'); [(c.press(),c.live(30)) for _ in range(step)]; c.power(0)
    for cmd in (2,4,7,0x1e,0x1f): c.message(0,cmd); c.after(); c.call('test_gui')
    c.power(1); c.live(5); assert c.shown[0]==Z20 and c.call('test_scale',1)==(8192 if step==3 else 0)
c=Cam(); c.byte(0xb1828174,2); c.power(0); [(c.message(0,x),c.after()) for x in (4,0x1e,7)]; print('R4 no register is touched while the display is off')
c=Cam(); c.press(); c.live(29); busy=lambda b: c.byte(0xb202be70,b)
c.byte(0xb1824f0c,1); c.live(3,gui=True); c.byte(0xb1824f0c,0); c.call('test_gui')
for i in range(80): c.clock+=16; c.call('test_gui')
c.live(5); assert c.shown[0]==Z20 and c.trial(0,1)['ended']==0; print('R5 a slow start of live view does not refuse the step')
c=Cam('stops'); c.press(); c.live(30); [(setattr(c,'clock',c.clock+16),c.call('test_gui')) for _ in range(90)]; assert c.trial(0,1)['ended']==1
c.dead=False; c.model='scales'; c.press(); c.live(30); assert c.shown[0]==Z14; c.press(); c.live(30); c.press(); c.live(20); c.press(); c.live(20); assert c.shown[0]==FULL and c.trial(0,1)['tries']==1 and c.call('test_why',1)==32 and c.call('test_running')==0; print('R6 a refused step shows the normal picture in the next round')
c=Cam('small'); [(c.press(),c.live(30)) for _ in range(2)]; f=c.press(); c.message(0,0x1e); c.after(); assert c.reg(0,0x400)==0; print('R7 no scaler with the plan of the step before')
c=Cam('small'); [(c.press(),c.live(30)) for _ in range(3)]; c.display(1); c.live(30); assert c.reg(1,0x400)==1 and c.call('test_both')==2; c.press(); c.live(5); assert c.reg(1,0x400)==0; c.display(0); c.live(5); assert c.reg(0,0x400)==0 and not c.call('test_both'); print('R8 step 3 works on both displays in turn')
c=Cam(); c.press(); c.set('live_source',5408|3600<<16); c.set('capture_area',9); c.live(40); a=c.reg(0,0x404); c.set('live_source',8256|5504<<16); c.live(12); print('R9 DX to FX while zoomed: ratio',hex(a),'->',hex(c.reg(0,0x404))); assert c.reg(0,0x404)==0x102
for late in range(1,8):
    c=Cam(); c.press(); c.live(40); [c.produce(0) for _ in range(late)]; c.press(); c.call('test_gui'); seen=[]
    for i in range(40): c.live(1); seen.append(c.shown[0])
    k=seen.index(Z14); assert set(seen[:k])<={Z20} and set(seen[k:])=={Z14} and c.trial(0,2)['tries']==1,(late,seen)
print('R10 waiting frames of the step before: one clean change')
c=Cam(); c.press(); c.live(200); c.byte(0xb1828174,2); c.call('test_gui'); c.byte(0xb1828174,0); c.live(10); t=c.trial(0,1); assert t['tries']==2 and c.call('test_longest',0,0,0)>=170,(t,c.call('test_longest',0,0,0)); print('R11 the longest run is kept')
c=Cam(); c.set('capture_area',0); c.call('test_press',0); c.set('choice',2); c.call('test_gui'); assert c.call('test_why',1)==6,c.call('test_why',1); c.live(1); print('R12 reasons are kept')
c=Cam(); c.press(); c.live(40); [(c.produce(0,secondary=1),) for _ in range(3)]; assert c.call('test_calls',1,0)==3
c=Cam(); c.press(); c.live(40); c.live(300,bypass=True); assert c.shown[0]==Z20 and c.trial(0,1)['edits']>200; c=Cam(); c.press(); c.live(60)
for i in range(120): c.live(1,bypass=i&1)
assert c.trial(0,1)['edits']>0 and c.shown[0]==Z20; print('R13 frames that start to bypass the calls, all or every other one, reach the queue edits')
# second review
for first in (0,1):
    for waiting in range(8):
        c=Cam(); c.display(first)
        for _ in range(4): c.press(); c.live(60)
        d=1-first; c.display(d); c.live(30); [c.produce(d) for _ in range(waiting)]; c.press(); c.live(60); t=c.trial(d,1)
        v=c.peek(c.call('test_view',d),28); assert v[5]==1 and v[17:22]==(0,)*5 and t['edits']==0 and t['submits'][0]>=25,(first,waiting,v,t)
c=Cam(); c.press(); c.live(40); c.poke(0xb25519b8,1); c.display(1); c.live(60); c.poke(0xb25519b8,0); c.live(60); assert c.peek(c.call('test_view',1)+20)==1 and c.shown[1]==Z20; print('R14 frames still waiting at the first press on the other display')
c=Cam('small'); [(c.press(),c.live(30)) for _ in range(3)]; c.message(0,0x1e); c.produce(0,bypass=True); cell=c.queue[0].pop(); c.poke(0xb0600000,*range(12)); c.call('test_frame',0,0xb0600000,cell); c.poke(0x20144204,0x02aa0400); c.after(); assert (c.reg(0,0x400),c.reg(0,0x404))==(0,0x101)
c.live(5); assert c.reg(0,0x400)==1; c.message(0,4); c.byte(0xb1828174,2); c.poke(0x20144204,0x02aa0400); c.after(); assert (c.reg(0,0x400),c.reg(0,0x404))==(0,0x101); print('R15 a change inside the native handler switches our scaler off, too')
c=Cam('small'); [(c.press(),c.live(30)) for _ in range(3)]; c.uc.mem_protect(0x20140000,0x10000,UC_PROT_NONE)
for d in (0,1,0):
    c.display(d); [(c.message(d,x),c.after()) for x in (2,7,9)]
c.uc.mem_protect(0x20140000,0x10000,UC_PROT_READ|UC_PROT_WRITE); c.live(5); print('R16 no register access for messages without a picture, also with our scaler on')
class Fixed(Cam):
    def after(s): b=BANKS[s.d]; s.poke(b+0x400,1,0x405,0x405); super().after()
c=Fixed('none'); c.geo[1]=dict(LCD,x1=1280,y1=852); c.display(1)
for step in (1,2,3): c.press(); c.live(60); t=c.trial(1,step); assert t['scaled']==0 and t['unscaled']>30 and t['forced']==0 and c.call('test_scale',4)==0,t
print('R17 a fixed native ratio is not taken for our enlargement')
# random orders of everything
import time; t0=time.time(); runs=0
while time.time()-t0<25:
    seed=runs; rng=random.Random(1000+seed); model=rng.choice(['scales','small','resets','enable_only','ratio_only']); c=Cam(model); runs+=1; flags={}
    for ev in range(rng.randrange(8,30)):
        k=rng.randrange(12)
        if k<4: c.press()
        elif k==4: c.display(1-c.d)
        elif k==5: a=rng.choice([0xb1824f0c,0xb1828174]); c.byte(a,2); flags[a]=1
        elif k==6: c.poke(0xb25519b8,1); flags[0xb25519b8]=1
        elif k==7:
            for a in list(flags): c.poke(a,0) if a==0xb25519b8 else c.byte(a,0)
            flags.clear()
        elif k==8: [c.produce(c.d) for _ in range(rng.randrange(1,5)) if len(c.queue[c.d])<6]
        elif k==9: c.geo[c.d]=rng.choice([dict(LCD),dict(rows=600,pitch=1024,w=1024,h=576,l=0,t=0,x0=0,y0=53,x1=1024,y1=629)])
        elif k==10: c.live(rng.randrange(1,8),bypass=True)
        for _ in range(rng.choice([0,1,3,25])):
            c.live(1,site=rng.choice([0,0,0,0,2])); b=BANKS[c.d]
            full=c.reg(c.d,0x204)==c.geo[c.d]['h']<<16|c.geo[c.d]['w']
            assert not(full and c.reg(c.d,0x400) and model!='scales'),(seed,ev,model,c.shown[c.d])
            if flags: assert c.calls[-1][2]==0xb0400100
    for a in list(flags): c.poke(a,0) if a==0xb25519b8 else c.byte(a,0)
    while c.press(): pass
    for d in (0,1): c.display(d); c.live(12); g=c.geo[d]; assert c.shown[d]==(g['w'],g['h'],0,0,g['x0'],g['y0'],g['x1'],g['y1']) and c.reg(d,0x400)==0 and c.reg(d,0x404)==0x101,(seed,model,d,c.shown[d])
    assert not c.call('test_both')
print('X',runs,'random sessions: crop inside the frame, no full picture with our scaler, all native after off')
# picture and boxes: a point of the native picture lands on the same detail
def where(c,d,sx,sy):
    w,h,l,t,x0,y0,x1,y1=c.shown[d]; return x0+(sx-l)*(x1-x0)/w,y0+(sy-t)*(y1-y0)/h
worst=0; rng=random.Random(5)
for trial in range(60):
    c=Cam(route=(0,2)); d=trial&1; g=dict(LCD)
    if trial>1: w=rng.randrange(800,1281,2); h=round(w*rng.choice([682/1024,9/16])/2)*2; g=dict(rows=h+h%4+2,pitch=1280,w=w,h=h,l=0,t=0,x0=rng.randrange(0,(1280-w)//2+1),y0=rng.randrange(0,(960-h)//2+1)); g.update(x1=g['x0']+w,y1=g['y0']+h)
    c.geo[d]=g; c.display(d); c.press(); c.live(26); view=(g['x0'],g['y0'],g['x1'],g['y1'])
    for step in (1,2):
        w,h,l,t,x0,y0,x1,y1=c.shown[d]; r=c.reg(d,0x404); r=(r&31)/(r>>8); F={1:8256/4032,2:8256/5952}[step]
        assert l%16==0 and w%2==h%2==t%2==0 and x0>=view[0] and y0>=view[1] and x1<=view[2] and y1<=view[3] and -.05<r/F-1<=.003 and w*r==x1-x0 and h*r==y1-y0,(g,c.shown[d],r)
        assert g['w']*g['h'] and (x1-x0)/(view[2]-view[0])>.95 and (y1-y0)/(view[3]-view[1])>.95,(g,c.shown[d])
        worst=max(worst,abs(r/F-1))
        rects=[];
        for i in range(rng.choice([1,2,9,42])):
            bx,by=rng.randrange(view[0],view[2]-30),rng.randrange(view[1],view[3]-30); rects.append((bx,by,rng.randrange(8,30),rng.randrange(8,30)))
        same,out=c.boxes(rects,3,d,view=view); assert not same
        for a,b in zip(rects,out):
            p=where(c,d,a[0]-view[0],a[1]-view[1]); q=where(c,d,a[0]+a[2]-view[0],a[1]+a[3]-view[1])
            for k in (0,1):
                lo,hi=view[k],view[k+2]; e0,e1=max(p[k],lo),min(q[k],hi)
                if e1-e0>=5 : assert abs(b[k]-e0)<=2 and abs(b[k]+b[k+2]-e1)<=2,(a,b,p,q,view)
                assert lo<=b[k] and b[k]+b[k+2]<=hi and b[k+2]>=4
        c.press(); c.live(12)
print('T 60 frame shapes: boxes within 2 pixels of the detail; worst ratio error %.1f%%'%(100*worst))
c=Cam(); assert c.boxes([(10,10,30,30)],3,0)[0]; c.press(); c.live(40)
over=0
for trial in range(3000):
    k=rng.choice([1,7]); w,h=rng.randrange(4,1000),rng.randrange(4,670); r=[(rng.randrange(0,1024-w),rng.randrange(0,682-h),w,h)]+([(500,300,40,40)] if k==7 else [])
    c.set('wide_scale',rng.choice([0,0x0a0a,0x1414,0x3f05,0x1e1e])); ready=rng.choice([0,1]); c.call('test_bitmap_ready',ready); same,b=c.boxes(r,k,0);
    pitch=(b[0][2]+15)&~15; size=pitch*b[0][3]*3
    if same: over+=1; continue
    assert b[0][0]>=2 and b[0][1]>=2 and b[0][0]+pitch<=1024 and b[0][1]+b[0][3]<=682 and b[0][2]%2==b[0][3]%2==0 and size<=(5 if ready else 1)*0x303f<<7,(r,b)
print('U 3000 wide-area frames stay inside view and bitmap memory; native size kept',over,'times')
# dark frame and step squares
c=Cam();
def mask(c,area,w=720,h=480): m=0xb0800000; c.call('test_mask',w,h,area,m); return [c.peek(m+16*i,4) for i in range(7)]
c.press(); a=mask(c,9); assert a[0]!=(0,)*4 and a[4]!=(0,)*4 and a[5]==(0,)*4; c.live(40); b=mask(c,9); assert b[:4]==[(0,)*4]*4 and b[4]==a[4]; c.press(); c.live(12); b=mask(c,8); assert b[5]!=(0,)*4 and b[6]==(0,)*4; print('V squares',a[4],b[5]); assert mask(c,3)[4]==(0,)*4
# a full log: every state on both displays
c=Cam('small')
def note(n=1600//16): c.live(n)
def halfword(a,v): c.uc.mem_write(a,struct.pack('<H',v))
assert re.findall('callers=(.*)\r',c.log())==[' '.join('%08x'%x for x in SITES)]
for d in (0,1):
    c.display(d)
    for a in (0,1,4,7): c.area=a; note(50)
    c.area=0
    for z in (3,5,8): halfword(0xb202c016,z); note(50)
    halfword(0xb202c016,0); c.poke(0xb25519b8,1); note(50); c.poke(0xb25519b8,0)
    c.byte(0xb1828174,2)
    for w in (0x02aa0400,0x01540200):
        for i in range(60): c.clock+=16; c.message(d,0x1e); c.poke(BANKS[d]+0x204,w); c.after()
    c.byte(0xb1828174,0); c.byte(0xb1824f0c,2); note(50); c.byte(0xb1824f0c,0)
for d in (0,1):
    c.display(d)
    for s_ in range(3): c.press(); c.live(130)
    c.press(); c.live(130)
for i in range(9): c.poke(0xb0900000,*range(i,i+15)); c.call('test_touch',0xb0900000)
t=c.log(); st=re.findall('state=(.*)\r',t); one=['fx','dx','16_9','other_area','magnified','magnified_more','movie','picture','picture_zoomed','step_1','step_2','step_3','after_test']
assert st==one*2,st
assert c.reg(0,0x400)==0 and c.reg(1,0x400)==0
print('W full display log',len(t),'bytes,',t.count('\n'),'lines, touches',t.count('touch=')//2)
if len(sys.argv)>1: open(sys.argv[1],'w').write(t)
