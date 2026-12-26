"""Write the display log in every state on both displays. Optional argument: file for a sample log."""
import sys; sys.dont_write_bytecode=True
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'live_zoom'))
from simulated_display import *
c=Cam()
for d in (0,1):
    c.display(d)
    for a in (0,1,4,7): c.area=a; c.live(25)
    c.area=0
for d in (0,1):
    c.display(d); [(c.press(),c.live(60)) for _ in range(3)]
for i in range(9): c.poke(0xb0900000,*range(i,i+15)); c.call('test_touch',0xb0900000)
c.choose(2); c.live(6); c.message(c.d,3); c.live(2); c.byte(0xb1828174,2); c.us+=120000; c.message(c.d); c.picture(0); c.message(c.d); c.message(c.d); c.byte(0xb1828174,0); c.live(6)
c.set('used',0); c.call('test_collect'); t=bytes(c.uc.mem_read(c.symbols['text'],c.get('used'))).decode()
st=re.findall('state=(.*)\r',t); one=['fx','dx','16_9','other_area','enlarged_1_4','enlarged_2_0','after_test']; assert st==one*2,st
ev=[[int(x,16) for x in l.split()] for l in re.findall('event=(.*)\r',t)]; last=ev[-5:]; assert [e[1] for e in ev if e[1]][-2:]==[0x42062003,0x43062005] and any(e[1]==0 and e[2]&15==2 for e in ev),last
print('Full display log',len(t),'bytes,',t.count('\n'),'lines, messages around changes',t.count('trace='))
[open(x,'w').write(t) for x in sys.argv[1:] if x[0]!='-']
