# SPDX-License-Identifier: MIT
"""Cases for the enlarged live view on the simulated display. Needs clang, ld.lld, unicorn and numpy.
--changes [fit any latch pending submit retry last nothing] [0 1]: what the display shows in every refresh while the enlarged view ends or changes.
--matrix [fit any latch pending submit retry last nothing] [0 1]: every simulated camera, or those with these rules and displays. --random N: random buttons and state changes for about 20 seconds, N is the first seed.
--split, with any of them: each display has its own registers.
They can run at the same time. No firmware bytes."""
import sys; sys.dont_write_bytecode=True
from simulated_display import *
import random,re,time
MODELS=('camera','width','never','resets','late','remembers','again'); REFUSES=('fit','any','latch','pending','submit','retry','last','')
only=lambda out,*kinds: set(out)<=set(kinds)
chosen_rules=lambda chosen: [x for x in REFUSES if (x or 'nothing') in chosen] or REFUSES
MENU,PLAY=0xb1824f0c,0xb1828174
def start(factor=0,d=0,model='camera',refuses='fit',**k):
    c=Cam(model,refuses,**k); c.display(d); c.live(3)
    if factor: c.choose(factor); c.live(6); assert c.kind()=='scaler'
    return c
def finish(out,kind): at=out.index(kind); return set(out[:at])<={'normal'} and set(out[at:])=={kind}
def clean(c,d): return c.reg(d,0x400)==0 and c.reg(d,0x404)&0x1f1f==c.reg(d,0x408)&0x1f1f==0x101 and c.use[d][0x400]==0
def settled(out,kind,wrong,small):
    """At most so many refreshes with a wrong picture, or with the crop not enlarged, before the new one stays."""
    at=len(out)-next((i for i,x in enumerate(reversed(out)) if x!=kind),len(out)); return at<len(out) and out.count('broken')<=wrong and out.count('small')<=small

if '--matrix' in sys.argv:
    chosen=sys.argv[sys.argv.index('--matrix')+1:]; displays=[int(x) for x in chosen if x in '01'] or (0,1)
    for refuses in chosen_rules(chosen):
        most=0; dropped=0
        for model in MODELS:
            # 'late', 'never', 'width' and 'latch' are worse than the camera of the log. The others change without one wrong picture.
            wrong,small=(2 if refuses=='latch' else 1 if model in ('late','never','width') else 0),(4 if refuses=='last' else 2 if model=='late' else 1 if refuses in ('latch','submit') else 0)
            for d in displays:
                c=start(d=d,model=model,refuses=refuses); s=c.reg(d,0x404)
                for f in (1,2,0,1,0,2,1,2,0):
                    before=c.kind(); c.choose(f); kind='scaler' if f else 'normal'; out=c.live(14)
                    assert settled(out,kind,wrong,small),(refuses,model,d,f,before,out)
                    if model=='camera' and refuses not in ('submit','latch','last'): assert only(out,before,kind) and out.index(kind)<=2,(refuses,f,out)
                    most=max(most,c.worst); assert c.worst<=(3 if model=='late' or refuses in ('submit','last') else 1),(refuses,model,d,f,c.worst)
                    if f:
                        v=c.shown(); t=c.trial(d,f); assert (v['num'],v['den'])==((2,1) if f==2 else (11,8)) and t['kept']>5 and t['foreign']<=(refuses=='latch') and t['ended']==0 and c.call('test_running') and c.call('test_scale',4 if d else 1)==(8192 if f==2 else 5632),(v,t)
                    else: assert clean(c,d) and not c.call('test_both') and not c.call('test_running') and not c.call('test_scale',4 if d else 1)
                # A still picture is shown up to six messages after it was announced, maybe right after another message.
                # The camera notes playback before that (nine messages in the log) or after it.
                for f in (1,2) if model!='late' else ():
                    for wait,late,rare in [(w,l,r) for w in (0,1,3,6) for l in (-9,0,1,3,99) for r in (0,1)]:
                        if 1:
                            c.choose(f); c.live(8); assert c.kind()=='scaler'
                            if late<=0: c.byte(PLAY,2); [(setattr(c,'us',c.us+16667),c.message(d),c.call('test_gui')) for _ in range(-late)]
                            if rare: c.message(d,3)
                            c.picture(wait); out=[]
                            for i in range(40):
                                if i==late: c.byte(PLAY,2)
                                c.us+=16667; c.message(d); c.call('test_gui'); out.append(c.kind())
                            assert set(out[wait+(6 if refuses=='last' else 2):])=={'still'} and clean(c,d) and not c.call('test_both') and out.count('broken')<=wrong,(refuses,model,d,f,wait,late,rare,out)
                            c.byte(PLAY,0); out=c.live(10); assert set(out[-8:])=={'scaler'},(refuses,model,out)
                dropped+=c.dropped
        print('B',repr(refuses or 'nothing'),'refused: both factors, off, and playback on',len(MODELS),'cameras, displays',*displays,'; at most',most,'frames late,',dropped,'dropped')
    # the build the owner tested did not switch the scaler off first and lost the frames after 1.4x
    for refuses in ('fit','any'):
        c=start(refuses=refuses); real=c.hook; c.hook=lambda n,*a: None if n=='test_before' else real(n,*a); c.choose(1); c.live(8); c.choose(0); out=c.live(7); assert set(out)=={'scaler'} and c.behind()==7 and c.dropped==7
    print('C without the new first step the display stays at 1.4x on one old frame, as on the camera'); sys.exit()

if '--changes' in sys.argv:
    # No refresh ever shows the middle of a frame in its own size, as a small picture in the corner. The whole frame may show instead: `whole` refreshes at most.
    chosen=sys.argv[sys.argv.index('--changes')+1:]; displays=[int(x) for x in chosen if x in '01'] or (0,1); ACTIVE,FILM=0xb181d3a4,0xb25519b8
    def go(c,n,frames=True):
        for i in range(n):
            if frames and not i&1 and (c.refuses!='retry' or len(c.queue[c.d])<3): c.produce(c.d)
            c.us+=16667; c.message(c.d); c.call('test_gui')
    def playback(before,after,wait,queued=0):
        """Live view stops with a message that is no picture, the camera notes playback, and the photo is announced. In the log it came with the refresh after that."""
        def run(c):
            [c.produce(c.d) for _ in range(queued)]; c.message(c.d,3); go(c,before,False); c.byte(PLAY,2); go(c,after,False)
            # The camera has shown photos only when the scaler had been off for a refresh or more before that. It is not known whether it must be.
            assert after<8 or not c.use[c.d][0x400]
            c.picture(wait); go(c,wait+1,False); assert c.kind()=='still',c.seen
            views=[a for a,b in zip(c.seen,[None]+c.seen) if a!=b]; assert c.refuses=='latch' or views in (['normal','still'],['scaler','normal','still']),(c.model,c.inside,c.d,c.seen)  # One change before the photo, not two.
            go(c,5,False); assert set(c.seen[-5:])=={'still'}; c.byte(PLAY,0); go(c,8)
        return run
    def overlays(c): c.byte(PLAY,2); [(go(c,1,False),c.message(c.d,4,(1,2))) for _ in range(6)]; c.picture(0); go(c,3,False); assert c.kind()=='still'; c.byte(PLAY,0); go(c,8)
    def menu(c): go(c,3); c.byte(MENU,1); go(c,12,False); go(c,6); c.byte(MENU,0); go(c,8)
    def off(waits):
        def run(c): go(c,3); c.choose(0); go(c,waits,False); go(c,8); assert set(c.seen[-6:])=={'normal'}; c.choose(1); go(c,8)
        return run
    def off_waiting(c):
        """Two enlarged frames still wait when the button turns it off: the view must not jump between them."""
        go(c,4); c.produce(c.d); c.produce(c.d); c.choose(0); c.seen.clear(); go(c,3,False); assert c.refuses=='latch' or set(c.seen)=={'normal'},c.seen
        go(c,8); c.choose(1); go(c,8)
    def factor(queued):
        def run(c): go(c,3); [c.produce(c.d) for _ in range(queued)]; c.choose(3-c.get('choice')); go(c,8)
        return run
    def eye(order):
        def run(c): c.switch(1-c.d,order); go(c,8); c.switch(1-c.d,order); go(c,8)
        return run
    def asleep(early):
        def run(c): c.poke(ACTIVE,0) if early else None; go(c,2,False); c.message(c.d,2); c.power(0); c.us+=2000000; c.power(1); c.message(c.d,9); go(c,8)
        return run
    def movie(shape):
        """The camera's movie frames use the same memory. They have another size or the same one."""
        def run(c):
            c.movies=True; c.poke(FILM,1); go(c,3,False); assert c.refuses=='latch' or set(c.seen)=={'normal'},c.seen; photo=c.geo[c.d]; c.geo[c.d]=dict(photo,**shape[c.d]) if shape else photo
            go(c,12); assert set(c.seen[-6:])=={'normal'} and clean(c,c.d) and c.behind()<=1; c.geo[c.d]=photo; c.poke(FILM,0); go(c,8)
        return run
    def review(c): [(go(c,3,False),c.picture(w),go(c,w+6,False),go(c,7)) for w in (0,1)]; c.picture(1); go(c,8)
    def other(c): [(c.message(c.d,3),go(c,3)) for _ in range(3)]; go(c,6)
    def stalled(c): c.message(c.d,3); go(c,30,False); assert set(c.seen[-10:])=={'scaler'},c.seen; go(c,8)
    def exposure(flag):
        def run(c): c.byte(flag,1); [(c.message(c.d,3),go(c,10,False)) for _ in range(3)]; c.byte(flag,0); go(c,8)
        return run
    def exposed_late(c): c.message(c.d,3); go(c,1,False); c.byte(0xb1869364,1); go(c,40,False); c.byte(0xb1869364,0); go(c,8)
    def twice(c):
        """The same memory may be handed over twice, for route 0 and 1. The menu opens in between, so the second frame is a normal one: it must not be enlarged."""
        c.produce(c.d); c.byte(MENU,1); c.produce(c.d,again=True)
        for _ in range(12): go(c,1,False); assert c.refuses=='latch' or c.behind() or c.kind()=='normal',(c.refuses,c.model,c.seen)
        c.byte(MENU,0); go(c,8)
    def magnifier(c): c.poke(0xb202c014,1<<16); go(c,8); assert c.kind()=='normal'; c.poke(0xb202c014,0); go(c,8)
    CASES={'playback as in the log 1':(playback(6,8,0),17),'playback as in the log 2':(playback(0,16,0),19),'playback as in the log 3':(playback(7,9,0),19),'playback, a frame waiting':(playback(6,8,0,1),18),'playback noted late':(playback(17,8,0),30),'photo at once':(playback(0,0,0),4),'slow photo':(playback(3,40,2),48),
        'overlays before the photo':(overlays,3),'menu':(menu,20),'off':(off(0),9),'off in a long exposure':(off(12),21),'off, frames waiting':(off_waiting,12),'other factor':(factor(0),2),'other factor, frames waiting':(factor(2),2),'eye sensor 0':(eye(0),4),'eye sensor 1':(eye(1),4),'eye sensor 2':(eye(2),4),
        'sleep':(asleep(0),4),'sleep, noted before':(asleep(1),4),'movie':(movie(None),16),'16:9 movie':(movie((dict(h=576,y0=52,y1=628),dict(h=720,y0=120,y1=840))),16),'photo review':(review,12),'other messages':(other,6),'message without new frames':(stalled,20),'messages in an exposure':(exposure(0xb1869364),4),'exposure noted after the message':(exposed_late,3),'same memory twice':(twice,12),'magnifier':(magnifier,9)}
    for refuses in chosen_rules(chosen):
        most={}; refreshes=0
        for model in ('camera','resets','remembers','again'):
            for inside in (0,1):
                for d in displays:
                    for f in (1,2):
                        for name,(run,whole) in CASES.items():
                            c=start(f,d=d,model=model,refuses=refuses); c.inside=inside; c.seen.clear(); run(c); out=c.seen; refreshes+=len(out); n=out.count('normal'); most[name]=max(most.get(name,0),n)
                            # 'latch' shows the small picture as before. The log contradicts it: registers read back at once what was written.
                            assert (refuses=='latch' or 'small' not in out) and n<=whole+2*inside and out[-1]=='scaler' and out.count('broken')<=2*(refuses=='latch'),(refuses,model,inside,d,f,name,out)
        print('W',repr(refuses or 'nothing'),'refused:',refreshes,'refreshes,','the small picture as before' if refuses=='latch' else 'never the small picture','and the whole one at most:',', '.join(f'{k} {v}' for k,v in most.items()))
    sys.exit()

if '--random' in sys.argv:
    first=int(sys.argv[sys.argv.index('--random')+1]); t0=time.time(); runs=first; refreshes=0; small=0
    while time.time()-t0<20:
        rng=random.Random(2000+runs); model=rng.choice(MODELS); refuses=rng.choice(REFUSES); c=start(model=model,refuses=refuses,keeps=runs&1,gap=(0,0,115,170,300)[runs%5]); runs+=1; flags={}; exact=model in ('camera','resets','remembers','again') and refuses not in ('submit','latch','last')
        for ev in range(rng.randrange(8,30)):
            k=rng.randrange(15); c.seen.clear()
            if k<4: c.press()
            elif k==4: c.choose(rng.randrange(3))
            elif k==5: c.display(1-c.d); c.power(1); [q.clear() for q in c.queue.values()]
            elif k==6: a=rng.choice([MENU,PLAY]); c.byte(a,2); flags[a]=1
            elif k==7:
                for a in list(flags): c.byte(a,0)
                flags.clear()
            elif k==8: [c.produce(c.d) for _ in range(rng.randrange(1,3)) if len(c.queue[c.d])<2]
            elif k==9 and model!='never': c.shape_to(**(dict(h=576,y0=52,y1=628) if c.d==0 and rng.random()<.5 else {}))
            elif k==10: c.picture(rng.randrange(5))
            elif k==11: c.message(c.d,rng.choice([1,3,6,7,0x11,0x14,0x19]))
            elif k==13: c.switch(1-c.d,rng.randrange(3))
            elif k==12: c.byte(0xb202be70,rng.randrange(6))
            for _ in range(rng.choice([0,1,3,12])):
                out=c.live(1,site=rng.choice([None,None,None,2])); refreshes+=2; small+=out.count('small')
                if exact and k not in (5,9,13): assert 'broken' not in out,(runs-1,ev,k,model,refuses,out,c.shown(),c.geo[c.d])
            # In the cameras that can follow the log, no refresh shows the middle of a frame in its own size.
            assert model in ('late','never','width') or refuses=='latch' or 'small' not in c.seen,(runs-1,ev,k,model,refuses,c.seen)
        for a in list(flags): c.byte(a,0)
        c.live(4); f=c.get('choice')
        if model!='never' and f: c.shape_to(); assert set(c.live(20)[-6:])=={'scaler'},(runs-1,model,refuses,c.shown(),c.trial(c.d,f))
        c.choose(0)
        for d in (0,1):
            c.display(d); c.power(1); [q.clear() for q in c.queue.values()]; c.geo[d]=dict(EVF if d else LCD); out=c.live(10)
            if model!='never': assert out[-1]=='normal' and clean(c,d) and c.behind()<=1,(runs-1,model,refuses,d,out,c.shown())
        assert not c.call('test_both')
    print('X',runs-first,'random sessions,',refreshes,'refreshes: enlarged whenever a factor is on, all native after off; not enlarged for',small,'refreshes'); sys.exit()

c=Cam(); code0=bytes(c.code.raw); assert only(c.live(20),'normal'); assert all(bytes(c.code.raw)[x-CODE:x-CODE+4]==code0[x-CODE:x-CODE+4] for x in SITES) and not any(x[2]!=0xb0400100 for x in c.calls); print('A before the first factor, live view is native')
# a factor from the menu or from the card
c=Cam(); c.apply(1); assert finish(c.live(8),'scaler') and c.call('test_running'); c.apply(0); assert c.live(4)[-1]=='normal'; print('D the factor may come from the menu or the card, too')
# leaving and coming back
for refuses in REFUSES:
    for f in (1,2):
        for name,on,off in (('menu',lambda c:c.byte(MENU,1),lambda c:c.byte(MENU,0)),('playback',lambda c:c.byte(PLAY,2),lambda c:c.byte(PLAY,0)),('magnifier',lambda c:c.poke(0xb202c014,1<<16),lambda c:c.poke(0xb202c014,0)),('movie',lambda c:c.poke(0xb25519b8,1),lambda c:c.poke(0xb25519b8,0)),('rotated',lambda c:c.poke(0xb181dabc,1),lambda c:c.poke(0xb181dabc,0))):
            c=start(f,refuses=refuses); on(c); out=c.live(10); assert c.call('test_scale',1)==0 and c.boxes([(100,100,40,40)],3,0)[0],name
            assert (set(out[-12:])<={'normal','still'} or name=='movie') and out.count('broken')<=2*(refuses=='latch'),(refuses,name,out)
            if name=='movie': [setattr(c,'us',c.us+16667) or c.message(0) for _ in range(30)]; assert c.reg(0,0x400)==0 and not c.use[0][0x400]
            off(c); out=c.live(8); assert set(out[-10:])=={'scaler'} and out.count('broken')<=2*(refuses=='latch'),(refuses,name,out)
print('E native in menu, playback, magnifier, movie and a turned screen, enlarged again after it')
for op in range(8): c=start(1); c.byte(0xb202be70,op); assert only(c.live(5),'scaler')
print('  it stays enlarged while a button changes a setting')
# other display
c=start(1); c.display(1); assert finish(c.live(10),'scaler'); c.display(0); assert only(c.live(4)[1:],'scaler'); c.display(1); c.choose(0); assert set(c.live(6)[2:])=={'normal'}; c.display(0); out=c.live(8); assert set(out[4:])=={'normal'} and 'broken' not in out and not c.call('test_both') and clean(c,0),out
c=start(1); c.display(1); c.live(3); c.choose(2); c.live(4); c.display(0); out=c.live(8); assert set(out[4:])=={'scaler'} and c.shown()['num']==2,out;
for refuses in REFUSES:
    for order in (0,1,2):
        for f in (1,2):
          for keeps in (0,1):
            c=start(f,refuses=refuses,keeps=keeps)
            for d in (1,0,1,0): c.switch(d,order); out=c.live(8); assert set(out[8:])=={'scaler'},(refuses,order,f,d,out)
            c.switch(1,order); c.live(3); c.choose(0); c.live(3); c.switch(0,order); out=c.live(8); assert set(out[8:])=={'normal'} and clean(c,0) and not c.call('test_both'),(refuses,order,f,out)
            c.choose(f); c.live(8); c.message(0,2); c.power(0); c.us+=2000000; c.display(1); c.power(1); out=c.live(8); assert set(out[8:])=={'scaler'},(refuses,order,f,out)  # Asleep, then awake at the eye.
for order in (0,1,2): c=start(2); c.switch(1,order); c.live(5); c.view0=c.view(1)['paused']; assert only(c.live(30),'scaler') and c.view(1)['paused']==c.view0
print('G each display on its own, also when the factor changed on the other one; registers of a display that is off are never touched')
# the same memory shown twice, a frame for a second display, routes and calls seen on the camera
c=start(1); c.produce(0,again=True); c.message(0); assert c.kind()=='scaler'; n=len(c.calls); c.produce(0,secondary=1); assert c.call('test_calls',1,0)==1 and len(c.calls)==n+1 and c.calls[-1][2]==0xb0400100; assert only(c.live(4),'scaler')
c=start(); c.choose(2)
for i in range(8): c.produce(0,site=2,route=0); c.produce(0,site=2,route=1,again=True); c.message(0); c.message(0); c.us+=c.period
assert c.kind()=='scaler'; c.choose(0)
for i in range(4): c.produce(0,site=2,route=0); c.produce(0,site=2,route=1,again=True); c.message(0); c.message(0); c.us+=c.period
assert c.kind()=='normal' and clean(c,0)
c=start(1)
for site,route in ((0,1),(2,0),(2,1),(3,1),(4,0),(5,1)): assert only(c.live(3,site=site,route=route),'scaler')
c=start(1,d=1); assert only(c.live(3,site=1,route=5),'scaler'); c=start(1); c.calls.clear(); c.produce(0,route=3); assert c.calls[-1][2]==0xb0400100; print('H the same frame twice, a second display, every call and route')
# shapes
c=start(1); c.shape_to(h=576,y0=52,y1=628); out=c.live(8); assert out[-1]=='scaler' and out.count('broken')<=2,out; assert c.trial(0,1)['native'][0]==576<<16|1024
c.shape_to(w=1000,x1=1000); out=c.live(8); assert set(out[5:])=={'normal'} and c.trial(0,1)['ended']==2 and clean(c,0),out; c.shape_to(); assert c.live(6)[-1]=='scaler'
for d in (0,1):
    for f in (1,2): c=start(d=d); c.apply(f); c.set('live_source',8256|4640<<16); c.call('test_gui'); assert set(c.live(20))=={'normal'} and c.trial(d,f)['ended']==2 and not c.call('test_running')
print('L another frame shape gets its own plan, an unsuitable one stays native')
# conditions
c=start(); c.set('choice',2); c.set('live_source',8256|5504<<16); assert only(c.live(10),'normal') and c.call('test_why',2)==4; c.set('capture_area',9); assert finish(c.live(8),'scaler'); c.set('capture_area',0); assert c.live(5)[-1]=='normal' and clean(c,0); print('M it follows the crop that photos really get')
c=Cam(known=False); c.live(3); c.press(); assert only(c.live(20),'normal') and c.call('test_why',1)==16 and bytes(c.code.raw)[SITES[0]-CODE:SITES[0]-CODE+4]==struct.pack('<I',WORDS[0]) and not c.call('test_running'); print('N unknown code: not patched')
c=start(1); c.call('test_changing',1); out=c.live(6); assert out[-1]!='broken'; c.call('test_changing',0); assert set(c.live(4)[4:])=={'scaler'}
c=Cam(); c.set('parked',0); c.press(); assert only(c.live(8),'normal'); c.set('parked',1); assert finish(c.live(12),'scaler'); print('O busy installer is retried')
# frames stop, or never reach the display
c=start(); c.choose(1); c.live(8); assert 1<c.trial(0,1)['zoomed']<20
for i in range(80): c.us+=16000; c.call('test_gui')
assert c.trial(0,1)['ended']==1; c.live(6); assert c.kind()=='normal' and c.call('test_why',1)==32 and clean(c,0) and not c.call('test_running')
c=start(1); c.live(30)
for i in range(300): c.us+=16000; c.message(0); c.call('test_gui'); assert c.kind()=='scaler'
assert c.live(3)[-1]=='scaler'
for gap in (0,115,170,250): c=start(gap=gap); real=c.submit; c.native[0x102692ca]=lambda r: 0x1234; c.choose(1); c.live(230 if gap else 90); assert c.trial(0,1)['ended']==3 and not c.call('test_running') and c.call('test_why',1)==32; c.native[0x102692ca]=real; assert set(c.live(6)[2:])=={'normal'}; c.choose(0); c.live(2); c.choose(1); assert set(c.live(8)[4:])=={'scaler'} and c.trial(0,1)['ended']==0
c=start(1,d=1); c.d=0; c.display(1); [c.produce(0) for _ in range(40)]; c.queue[0].clear(); c.display(0); assert set(c.live(8)[4:])=={'scaler'} and c.call('test_refused',0)==0
print('P frames that stop, or never arrive, end the step until the next press; a long exposure does not')
# the viewfinder of the owner's log used the registers of the screen, and an earlier build never enlarged there
for f in (1,2):
    c=Cam(split=False); c.live(5); c.display(1); c.live(5); c.choose(f); out=c.live(60); t=c.trial(1,f); v=c.view(1)
    assert finish(out,'scaler') and t['written']==1 and t['kept']>100 and v['bank']==c.banks[1]==0x20144000 and v['blind']==0 and c.call('test_running'),(t,v)
# whatever keeps a display from enlarging: a small picture for a short time, three times, then normal frames
for d in (0,1):
    for f in (1,2):
      for gap in (0,115,170,250):
        c=Cam(gap=gap); c.display(d); c.live(5); c.driver[d]=0xb1801288; c.names(d); c.choose(f); out=c.live(250 if gap else 130); runs=[len(x) for x in re.findall('s+',''.join('s' if x=='small' else '-' for x in out))]
        assert only(out,'small','normal') and len(runs)==3 and max(runs)<=20+gap*.06*1.2 and set(out[-60:])=={'normal'} and c.trial(d,f)['ended']==3 and c.call('test_why',f)==32 and not c.call('test_running') and c.view(d)['blind']>200,(runs,c.view(d))
        c.choose(0); c.live(4); c.driver[d]=Cam().driver[d]; c.names(d); c.choose(f); assert set(c.live(8)[4:])=={'scaler'} and c.call('test_running')
        # only for a while: the next attempt works
        for wait in (3,8,12,30,200):
            c=Cam(gap=gap); c.display(d); c.live(5); good=c.driver[d]; c.driver[d]=0xb1801288; c.names(d); c.choose(f); c.live(wait); assert wait<30 or not c.call('test_running'); c.driver[d]=good; c.names(d); out=c.live(10+int(gap*.06)); assert only(out,'normal','small','scaler') and set(out[4:])=={'scaler'} and c.call('test_running') and c.call('test_refused',d)==0,(gap,wait,out)
        # it worked, then no longer
        c=start(f,d=d,gap=gap); c.live(10); c.driver[d]=0xb1801288; c.names(d); out=c.live(330 if gap else 160); assert out.count('small')+out.count('scaler')<=100+gap*.25 and set(out[-60:])=={'normal'} and not c.call('test_running') and c.call('test_why',f)==32,(gap,out)
        # frames come, but no picture is on display yet
        for wait in (10,30,200): c=Cam(gap=gap); c.display(d); c.poke(c.banks[d]+0x110,0); c.live(5); c.choose(f); c.live(wait); assert c.call('test_refused',d)==0; c.poke(c.banks[d]+0x110,1); assert set(c.live(12)[4:])=={'scaler'},(gap,wait)
    # the photo is the first picture on the other display, which still has our scaler
    for early in (0,1):
        c=start(f,d=d); c.poke(0xb181d3a4,0) if early else c.names(1-d)
        if not early: c.message(1-d)
        c.message(d,2); c.us+=2000000; c.names(1-d); c.byte(0xb1828174,2); c.message(1-d,9); c.picture(0); out=[(setattr(c,'us',c.us+16667),c.message(1-d),c.kind())[2] for _ in range(20)]; assert set(out[2:])=={'still'},(d,f,early,out)
print('Y the viewfinder enlarges with the registers of the screen; a display that cannot enlarge soon shows the whole picture again')
# registers of a display that is off, foreign scaler
for d in (0,1):
    c=start(1,d=d); c.message(d,2)  # Off, although the camera still names it as in use.
    [c.message(d,x) for x in (1,3,0x11,0x14,4,5,6,7)]; c.power(1); assert set(c.live(4)[1:])=={'scaler'}
    c=start(1,d=d); c.power(0); [(c.message(d,x),c.call('test_gui')) for x in (4,5,0x1e,0x1f,7,3,4,5)]; c.power(1); assert set(c.live(4)[1:])=={'scaler'}; c.power(0); c.choose(0); [c.message(d,x) for x in (0x1f,3)]; c.power(1); assert c.live(6)[-1]=='normal' and clean(c,d)
c=start(); c.poke(0x20144400,1,0x405,0x405); c.refuses=''; c.choose(1); c.live(10); assert c.trial(0,1)['foreign']>5 and c.reg(0,0x404)==0x405 and not c.call('test_both')
c=start(); c.poke(0x20144404,0x20000101,0x40000101); c.choose(2); c.live(10); assert (c.reg(0,0x404),c.reg(0,0x408))==(0x20000102,0x40000102); c.choose(0); c.live(6); assert (c.reg(0,0x404),c.reg(0,0x408),c.reg(0,0x400))==(0x20000101,0x40000101,0); print('Q registers of a display that is off are never touched, those of others and unknown bits stay')
# the state words of the camera change one by one, also without the messages that switch the displays
ACTIVE=0xb181d3a4
def tick(c,n,frames=True,gui=True):
    out=[]
    for i in range(n):
        if frames and not i&1 and (c.refuses!='retry' or len(c.queue[c.d])<3): c.produce(c.d)
        c.us+=16667; c.message(c.d); out.append(c.kind())
        if gui: c.call('test_gui')
    return out
for refuses in REFUSES:
    for f in (1,2):
        c=start(f,refuses=refuses); c.poke(ACTIVE,4); tick(c,4); c.choose(0); assert set(tick(c,60)[6:])=={'normal'} and c.behind()<=1; c.poke(ACTIVE,1); assert set(tick(c,10))=={'normal'}
        c=start(f,refuses=refuses); c.poke(ACTIVE,2); assert set(tick(c,60)[6:])=={'normal'}; c.poke(ACTIVE,1); assert set(tick(c,20)[6:])=={'scaler'}
        for between in (0,1):  # asleep, then awake with the playback button, the photo comes with the first refresh
            c=start(f,refuses=refuses); c.poke(ACTIVE,0); tick(c,between,False); c.message(0,2); c.us+=30000000; c.byte(PLAY,2); c.message(0,9); c.poke(ACTIVE,1); c.picture(0); out=tick(c,60,False); assert out[-1]=='still' or refuses=='last',(refuses,f,between,out)
print('R the photo and normal live view appear although the camera names another display, or none, for a moment')
for f in (1,2):
    for gap in (0,2,4,8,12):  # a still picture just before live view goes on
        c=start(f); c.byte(PLAY,2); tick(c,9,False); c.picture(1); tick(c,40,False); c.byte(PLAY,0); c.us+=16667; c.picture(1); tick(c,gap,False); out=tick(c,40); assert out.count('small')<=1 and set(out[4:])=={'scaler'},(f,gap,out)
    c=start(f); out=[]
    for shot in range(10): c.us+=16667; c.picture(0); out+=tick(c,4,False)+tick(c,8)
    assert out.count('small')<=10 and 'broken' not in out,out
for d in (0,1):  # chosen while both displays are dark
    c=Cam(); c.display(d); c.live(3); c.power(0,bits=1); c.apply(2)
    for i in range(90): c.produce(d); c.queue[d]=c.queue[d][-2:]; c.call('test_gui'); c.us+=c.period
    c.power(1); assert set(c.live(6)[2:])=={'scaler'} and c.call('test_refused',d)==0
for wait in (6,10,16,24):  # live view takes a while to come back
    c=start(1); c.byte(MENU,1); tick(c,4,gui=False); tick(c,60,False,False); c.byte(MENU,0)
    for i in range(wait): tick(c,1,False); assert c.call('test_running')
    for i in range(6): tick(c,1); assert c.call('test_running')
for refuses in REFUSES:  # pressed while photos are still being processed: the crop follows later
    for f,g in ((1,2),(2,1),(1,0),(2,0)):
        c=start(f,refuses=refuses); step=c.shown()['num']; c.set('choice',g); out=tick(c,60); assert set(out)=={'scaler'} and c.shown()['num']==step and c.call('test_running'),(refuses,f,g,out)
        c.choose(g); out=tick(c,20); assert set(out[6:])=={'scaler' if g else 'normal'} and (not g or c.shown()['num']!=step),(refuses,f,g,out)
print('S the enlarged view stays until the crop itself changes')
print('S still pictures during live view, a factor chosen in the dark, and a slow return of live view')
# boxes: a point of the native picture lands on the same detail
rng=random.Random(5)
for trial in range(24):
    d=trial&1; c=start(d=d); g=c.geo[d]; view=(g['x0'],g['y0'],g['x1'],g['y1'])
    for f in (1,2):
        c.choose(f); c.live(8); r=11/8 if f==1 else 2; v=c.shown(); where=lambda x,y: (v['x']+(x-v['left'])*r,v['y']+(y-v['top'])*r)
        rects=[(rng.randrange(view[0],view[2]-30),rng.randrange(view[1],view[3]-30),rng.randrange(8,30),rng.randrange(8,30)) for _ in range(rng.choice([1,2,9,42]))]
        same,out=c.boxes(rects,3,d,view=view); assert not same
        for a,b in zip(rects,out):
            p=where(a[0]-view[0],a[1]-view[1]); q=where(a[0]+a[2]-view[0],a[1]+a[3]-view[1])
            for k in (0,1):
                lo,hi=view[k],view[k+2]; e0,e1=max(p[k],lo),min(q[k],hi)
                if e1-e0>=5: assert abs(b[k]-e0)<=2 and abs(b[k]+b[k+2]-e1)<=2,(f,a,b,p,q,view)
                assert lo<=b[k] and b[k]+b[k+2]<=hi and b[k+2]>=4
        # Wide-area AF (S) and Dynamic-area AF (M) of the extensions: their size on the whole picture, then the zoom
        x,y=[round((view[k]+view[k+2])/2) for k in (0,1)]; big=(x-45,y-30,90,60)
        c.call('test_bitmap_ready',1); c.set('wide_scale',1); _,small=c.boxes([big],1,d,view=view,canvas=view); c.set('small_known',0); _,stock=c.boxes([big],1,d,view=view,canvas=view); c.set('small_known',1); c.set('wide_scale',0)
        for b,w,h in ((small[0],60,40),(stock[0],90,60)):
            p=where(x-w/2-view[0],y-h/2-view[1]); assert abs(b[0]-p[0])<=3 and abs(b[1]-p[1])<=3 and abs(b[2]-w*r)<=3 and abs(b[3]-h*r)<=3,(f,b,p)
        dots=[(x-10,y-10,20,20),(x-34,y-4,8,8),(x+26,y-4,8,8),(x-4,y+26,8,8)]
        c.set('medium_on',1); c.fewer=1; _,out=c.boxes(dots,6,d,view=view); c.set('medium_on',0); c.fewer=0
        for a,b in zip([dots[0],(x-46,y-1,8,8),(x+44,y-1,8,8)],out):
            p=where(a[0]-view[0],a[1]-view[1]); assert abs(b[0]-p[0])<=3 and abs(b[1]-p[1])<=3 and abs(b[2]-a[2]*r)<=3,(f,a,b,p)
        # assist points outside the enlarged picture are left out; the focus point itself stays at the edge
        for medium in (0,1):
            for _ in range(20):
                x,y=rng.randrange(view[0]+70,view[2]-90),rng.randrange(view[1]+70,view[3]-90); dots=[(x,y,20,20)]+[(x+dx,y+dy,8,8) for dx in (-44,6,56) for dy in (-44,6,56) if (dx,dy)!=(6,6)]
                spread=[(a[0]+(a[0]-x)//2,a[1]+(a[1]-y)//2,8,8) for a in dots[1:-1]] if medium else dots[1:]
                places=[(*where(a[0]-view[0],a[1]-view[1]),*where(a[0]+8-view[0],a[1]+8-view[1])) for a in spread]; margin=lambda p: min(p[0]-view[0],p[1]-view[1],view[2]-p[2],view[3]-p[3])
                c.set('medium_on',medium); _,out=c.boxes(dots,6,d,view=view,fewer=None); c.set('medium_on',0)
                near=lambda b,p: max(abs(b[0]-p[0]),abs(b[1]-p[1]),abs(b[0]+b[2]-p[2]),abs(b[1]+b[3]-p[3]))<=2
                assert all(any(near(b,p) and margin(p)>-2 for p in places) for b in out[1:]) and all(any(near(b,p) for b in out[1:]) for p in places if margin(p)>2),(f,medium,dots,out,places)
print('T focus boxes within 2 pixels of the detail')
c=Cam(); assert c.boxes([(10,10,30,30)],3,0)[0]; c.live(5); c.choose(2); c.live(8); over=0
for trial in range(2000):
    k=rng.choice([1,7]); w,h=rng.randrange(4,1000),rng.randrange(4,670); r=[(rng.randrange(0,1024-w),rng.randrange(0,682-h),w,h)]+([(500,300,40,40)] if k==7 else [])
    c.set('wide_scale',rng.choice([0,0x0a0a,0x1414,0x3f05,0x1e1e])); ready=rng.choice([0,1]); c.call('test_bitmap_ready',ready); same,b=c.boxes(r,k,0)
    pitch=(b[0][2]+15)&~15; size=pitch*b[0][3]*3
    if same: over+=1; continue
    assert b[0][0]>=2 and b[0][1]>=2 and b[0][0]+pitch<=1024 and b[0][1]+b[0][3]<=682 and b[0][2]%2==b[0][3]%2==0 and size<=(5 if ready else 1)*0x303f<<7,(r,b)
for d in (0,1):  # the frame of a subject moves with it, and a large area frame gets the large bitmap memory
    for f in (1,2):
        c=start(f,d=d); g=c.geo[d]; view=(g['x0'],g['y0'],g['x1'],g['y1']); v=c.shown(); r=11/8 if f==1 else 2; c.call('test_bitmap_ready',1)
        for trial in range(60):
            c.set('wide_scale',rng.choice([0,0x0a0a,0x1414,0x1e1e])); w,h=rng.randrange(8,300),rng.randrange(8,200); s=(rng.randrange(view[0],view[2]-60),rng.randrange(view[1],view[3]-60),rng.randrange(10,60),rng.randrange(10,60))
            same,b=c.boxes([(rng.randrange(view[0],view[2]-w),rng.randrange(view[1],view[3]-h),w,h),s],7,d,view=view,canvas=(0,0,g['w'],g['h']+2*g['y0']))
            if same: assert not c.get('enlarged_request'); continue
            if ((b[0][2]+15)&~15)*b[0][3]*3>0x303f<<7: assert c.get('enlarged_request')==1
            for k in (0,1):
                e=[(v['x'],v['y'])[k]+(s[k]+n-view[k]-(v['left'],v['top'])[k])*r for n in (0,s[k+2])]; e=max(e[0],view[k]),min(e[1],view[k+2])
                assert e[1]-e[0]<5 or (abs(b[1][k]-e[0])<=2.5 and abs(b[1][k]+b[1][k+2]-e[1])<=2.5),(d,f,s,b,e)
print('U 2000 wide-area frames stay inside view and bitmap memory; native size kept',over,'times; subject frames follow')
# dark frame
def mask(c,area,w=720,h=480): m=0xb0800000; c.call('test_mask',w,h,area,m); return [c.peek(m+16*i,4) for i in range(4)]
none=[(0,)*4]*4
for d in (0,1):
    for f in (1,2):
        # xpan.c draws in the pass of the button before the enlarger sees the new factor, native code may clear at any time
        c=start(d=d); c.apply(f); assert mask(c,7+f)==none; c.call('test_gui'); assert mask(c,7+f)==none
        for i in range(12): c.live(1); assert mask(c,7+f)==none
        for a,on in ((0xb202c014,1<<16),(MENU,1)):
            keep=c.peek(a&~3); c.poke(a&~3,on<<8*(a&3)); c.live(20); c.poke(a&~3,keep)
            for i in range(12): assert mask(c,7+f)==none; c.live(1)
        # the crop of the earlier factor stays in use, and enlarged, until the photos are finished
        c.apply(3-f); c.set('capture_area',7+f); c.call('test_gui'); assert mask(c,7+f)==none; c.live(3); assert mask(c,7+f)==none and c.kind()=='scaler'; c.set('capture_area',10-f); assert mask(c,10-f)==none; c.live(4); assert mask(c,10-f)==none and c.kind()=='scaler'
c=Cam(known=False); c.live(3); c.choose(2); c.live(7); assert mask(c,9)==none; c.live(3); assert none[0] not in mask(c,9); assert mask(c,1)!=none
for d in (0,1):  # xpan.c must not take the size of the crop for that of the screen
    c=start(d=d); g=c.geo[d]; b=c.banks[d]; [c.poke(b+o,v) for o,v in ((0x2110,1),(0x2200,6),(0x2204,(g['h']+g['y0']*2)<<16|g['w']),(0x132c,g['w']),(0x1328,g['h']+g['y0']*2))]; c.poke(b+0x1100,1 if d==0 else 3); assert c.call('test_scanout',4 if d else 1)==1
    for f in (1,2):
        c.choose(f); c.live(4); assert c.call('test_scanout',4 if d else 1)==0; real=c.program; seen=[]; c.program=lambda *a: (seen.append((c.reg(d,0x400),c.reg(d,0x204),c.call('test_scanout',4 if d else 1))),real(*a)); c.choose(0); c.message(d); c.program=real; assert seen==[(0,g['h']<<16|g['w'],1)],seen  # The whole frame, before native code runs.
        keep=c.reg(d,0x204); c.poke(b+0x204,c.trial(d,f)['shown'][0]); assert c.call('test_scanout',4 if d else 1)==0; c.poke(b+0x204,keep); c.live(3); assert c.call('test_scanout',4 if d else 1)==1
print('V no flash of the dark frame; it appears soon if live view cannot be enlarged')
