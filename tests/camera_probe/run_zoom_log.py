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
c.set('used',0); c.call('test_collect'); t=bytes(c.uc.mem_read(c.symbols['text'],c.get('used'))).decode()
st=re.findall('state=(.*)\r',t); one=['fx','dx','16_9','other_area','enlarged_1_4','enlarged_2_0','after_test']; assert st==one*2,st
print('Full display log',len(t),'bytes,',t.count('\n'),'lines, messages around changes',t.count('trace='))
[open(x,'w').write(t) for x in sys.argv[1:] if x[0]!='-']
