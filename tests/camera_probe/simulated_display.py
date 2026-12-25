"""Live view zoom test build against a simulated display pipeline (no firmware bytes)."""
import sys,struct,ctypes,re,random
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1])); sys.dont_write_bytecode=True
import test_af_area_hold as T
from unicorn import *; from unicorn.arm_const import *
import numpy as np
EX=T.ROOT/'extensions'
inline=(EX/'sdk/core/inline_call.c').read_text()
def body(src,head,new):
    a=src.index(head); b=src.index('\n}\n',a)+3; return src[:a]+new+src[b:]
inline=body(inline,'static int code_table(void)','static int code_table(void) { return 1; }\n')
inline=body(inline,'static int park(u32 token)','z72_u32 parked=1; static int park(u32 token) { (void)token; if (parked) __atomic_store_n(&state,token|FINISHED,__ATOMIC_RELEASE); return (int)parked; }\n')
inline=inline.replace('__atomic_store_n(&state,token|RELEASE,__ATOMIC_RELEASE);','').replace('__attribute__((unused))','')
inline=inline.replace('static u32 core_id(void)','__attribute__((unused)) static u32 core_id(void)').replace('static void park_peer(void *argument)','__attribute__((unused)) static void park_peer(void *argument)')
T.UNITS.clear()
T.UNITS.update({
'inline':inline,
'zoom':'''#include "../plugins/digital_teleconverter/live_zoom.c"
u32 test_plan(const struct zoom_picture *n,u32 area,u32 source,struct zoom_plan *o){return make_plan(n,area,source,o);}
u32 test_press(u32 c){return tele_zoom_next(c);} void test_stop(void){tele_zoom_stop();} void test_gui(void){tele_zoom_update();}
void test_before(u32 c,u32 m){tele_zoom_before(c,(void*)m);} void test_after(u32 c,u32 r){tele_zoom_after(c,r);}
u32 test_scale(u32 o){const struct zoom_plan *p=tele_zoom_boxes(o); return p ? p->scale : 0;} u32 test_running(void){return tele_zoom_running();} u32 test_forced(void){return forced[1].on ? BANK+0x4000u : forced[0].on ? BANK : 0;} u32 test_both(void){return forced[0].on+forced[1].on;} u32 test_log_at(u32 i){return ((const u32 *)&state)[i];} u32 test_why(u32 i){return state.why[i];} u32 test_longest(u32 d,u32 s,u32 i){return state.longest[d][s][i];} u32 test_calls(u32 a,u32 b){return state.calls[a][b];}
u32 test_state(u32 d,u32 i){return (u32)&state.trials[d][i];} u32 test_view(u32 d){return (u32)&state.views[d];} u32 test_words(void){return sizeof(struct zoom_trial)/4;}
''',
'live':'#include "../sdk/display/live_frame.c"\nu32 test_frame(u32 r,const void *p,u32 f){return frame_ready(r,p,f);}\n',
'log':'''#include "../plugins/camera_probe/zoom_log.c"
void test_collect(void){probe_zoom_collect(0);} void test_sample(void){probe_zoom_live();} void test_touch(u32 e){probe_touch((const u32*)e);}
void test_pbefore(u32 c,u32 m){probe_zoom_before(c,(void*)m);} void test_pafter(u32 c){probe_zoom_after(c,1);}
''',
'wide':'''#include "../plugins/custom_wide_af/display.c"
u32 test_draw(u32 r,u32 q,u32 c,u32 d){enum{X=WIDE_DISPLAY_RENDERER}; return wide_display_draw(X,(const struct wide_display_rect *)r,(unsigned char *)q,c,d);}
void test_bitmap_ready(u32 v){bitmap_hook=v;}
int wide_af_scaled_extent(int s,int n,int e){int v=s*n/10; return v>e?e:v;} int wide_af_fit_start(int s,int l,int h){return s>h?h:s<l?l:s;}
u32 wide_scale; u32 wide_af_live_scale(void){return wide_scale;}
''',
'xpan':'''#include "../plugins/photo_xpan/xpan.c"
void test_update(void){update();}
void test_mask(u32 w,u32 h,u32 area,struct rect *m){struct viewport v={0,packed(w,h),packed(w,h)}; frame(&v,packed(w,h),area,m);}
''',
'stubs':'''#include "features.h"
#include "extension_settings.h"
#include "graphics.h"
#include "../plugins/digital_teleconverter/live_zoom.h"
char text[262144]; z72_u32 used,choice,capture_area,live_source;
void z72_diagnostics_text(struct z72_diagnostic_log *l,const char *k,const char *v){(void)l; while(*k) text[used++]=*k++; text[used++]='='; while(*v) text[used++]=*v++; text[used++]='\\r'; text[used++]='\\n';}
void z72_diagnostics_u32(struct z72_diagnostic_log *l,const char *k,z72_u32 v){(void)l; char b[12],*d=b+11; *d=0; do *--d='0'+v%10; while(v/=10); z72_diagnostics_text(l,k,d);}
z72_u32 tele_choice(void){return choice;} z72_u32 z72_xpan_capture_area(void){return capture_area;} z72_u32 z72_xpan_live_source(void){return live_source;}
int z72_xpan_jpeg_update(void){return 0;}
int extension_settings_select(struct extension_settings_file *s){(void)s;return -1;} int extension_settings_save(const struct extension_settings_file *s,z72_u32 v){(void)s;(void)v;return 1;}
void z72_photo_menu_refresh_status(const struct z72_feature_setup *s){(void)s;}
const struct z72_feature_setup z72_xpan_menu={0}; const struct z72_photo_capture_events;
void z72_xpan_nef_xmp_peer(z72_u32 e,z72_u32 p){(void)e;(void)p;}
void z72_graphics_defer_completion(z72_u32 e,z72_u32 r){(void)e;(void)r;}
int z72_graphics_draw_content_after(z72_u32 (*a)(volatile z72_u32*),volatile z72_u32 *m){(void)a;(void)m;return 0;}
void probe_zoom_frame(z72_u32,z72_u32);
static const struct z72_feature one={.observe_display_frame=tele_zoom_frame},two={.observe_display_frame=probe_zoom_frame},none={0};
const struct z72_feature *const z72_feature_registry[]={&one,&two,&none,&none,&none};
'''})
T.UNITS['stubs']='#include "photo_capture_hooks.h"\n#include "diagnostics.h"\n'+T.UNITS['stubs'].replace('const struct z72_photo_capture_events;','const struct z72_photo_capture_events z72_xpan_photo_events={0};')
T.EXPORTS=tuple(sorted(set(re.findall(r'\b(test_\w+)\(',''.join(T.UNITS.values())))))+('text','used','choice','capture_area','live_source','parked','wide_scale')
ENTRY='test_gui'
T.Camera.build()
SITES=(0x1026961e,0x10269666,0x10269b82,0x10269bd4,0x10269cdc); WORDS=(0xfe54f7ff,0xfe30f7ff,0xfba2f7ff,0xfb79f7ff,0xfaf5f7ff); ISL=(0x100ffcf0,0x100ffcf8,0x100ffd00,0x100ffea8,0x100ffed0)
CODE=0x10000000; CB=0x900000; ALIAS=0xbaa00000; TABLE=0xb2b74000
ROOT={0:0xb1d697dc,1:0xb1d6ad3c}; BANKS={0:0x20144000,1:0x20140000}; DRV={0:0xb180126c,1:0xb1801250}
P=16777619; PI=pow(P,-1,1<<32); M=0xffffffff
def forge(data,target):
    """Change the last six bytes so that the data has the native hash."""
    h=2166136261
    for b in data[:-6]: h=((h^b)*P)&M
    f=np.array([h],dtype=np.uint64); a=np.arange(256,dtype=np.uint64)
    for _ in range(3): f=((f[:,None]^a[None,:])*P&M).ravel()
    g=np.array([target],dtype=np.uint64)
    for _ in range(3): g=((g*PI&M)[:,None]^a[None,:]).ravel()
    common,i,j=np.intersect1d(f,g,return_indices=True); i,j=int(i[0]),int(j[0])
    return data[:-6]+bytes([i>>16,i>>8&255,i&255,j&255,j>>8&255,j>>16])
base=bytearray(CB)
for s,w in zip(SITES,WORDS): base[s-CODE:s-CODE+4]=struct.pack('<I',w)
base[0x103e1dea-CODE:0x103e1dea-CODE+8]=struct.pack('<II',0xfbc0f0f5,0xf20d983d)
for st,n,h in ((0x10269566,0x124,0xe5acc702),(0x10269a6e,0x2c8,0xeab9dcd3)): base[st-CODE:st-CODE+n]=forge(bytes(base[st-CODE:st-CODE+n]),h)
LCD=dict(rows=704,pitch=1024,w=1024,h=682,l=0,t=0,x0=0,y0=0,x1=1024,y1=682)
class Cam(T.Camera):
    def __init__(s,model='scales',route=(0,2),known=True):
        s.uc=uc=Uc(UC_ARCH_ARM,UC_MODE_THUMB); uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        s.code=(ctypes.c_char*CB).from_buffer(bytearray(base));
        for a in (CODE,ALIAS): uc.mem_map_ptr(a,CB,UC_PROT_ALL,ctypes.addressof(s.code))
        if not known: s.code[0x10269570-CODE]=b'\x55'
        for a,l in ((T.BASE,0x200000),(T.STACK-0x100000,0x200000),(T.STOP,0x1000),(CODE+CB,0x700000),(0xb0000000,0x6000000),(0x20140000+0x100000000*0,0x10000) if 0 else (0x31100000,0x1000),(0xc0000000,0x100000)): uc.mem_map(a,l)
        s.regs=(ctypes.c_char*0x10000).from_buffer(bytearray(0x10000))
        uc.mem_unmap(T.BASE,0x200000); uc.mem_map(T.BASE,0x140000); uc.mem_map_ptr(0x20140000,0x10000,UC_PROT_READ|UC_PROT_WRITE,ctypes.addressof(s.regs))
        for a,d in s.image: assert a+len(d)<0x20140000; uc.mem_write(a,d)
        for p in range(0x100,0x109): s.poke(TABLE+4*p,((ALIAS>>20)+p-0x100)<<20|0xc426); s.poke(TABLE+4*((ALIAS>>20)+p-0x100),((ALIAS>>20)+p-0x100)<<20|0x14426)
        s.model,s.route=model,route; s.clock=5000; s.idle=True; s.area=0; s.queue={0:[],1:[]}; s.n=0; s.calls=[]; s.shown={0:None,1:None}; s.drawn=[]; s.geo={0:dict(LCD),1:dict(LCD)}; s.native_ratio={0:0x101,1:0x101}; s.dead=False; s.cmd=0
        s.native={0x1062e59c:lambda r:s.clock,0x10100490:lambda r:s.area if r[0]==0x169e else 0,0x102692ca:s.submit,0x104d756e:lambda r:0x77,0x10767d10:s.draw,0x106332fe:lambda r:0,0x106316d4:lambda r:1}
        uc.hook_add(UC_HOOK_CODE,s._native,begin=0x10000000,end=0x10ffffff)
        s.poke(0xb202f728,0xb1821b1c); s.byte(0xb23f6a80,2); s.display(0)
        for d in ROOT: s.poke(ROOT[d]+0xc,8)
        for b in BANKS.values(): s.poke(b+0x110,1); s.poke(b+0x404,0x101,0x101)
        s.poke(0x20144000+0x1100,1); s.poke(0x20140000+0x1100,3); s.poke(0xb1801250+4,0); s.poke(0xb180126c+4,0x4000); s.poke(0xb1808580,0xb1900000)
    def _native(s,uc,a,size,u):
        if any(a in (x,i,i+4) for x,i in zip(SITES+(0x103e1dea,),ISL+(0x100fff40,))): return
        if a in [x+4 for x in SITES]+[0x103e1dee]: return
        super()._native(uc,a,size,u) if a in s.native else (_ for _ in ()).throw(SystemExit('unexpected native '+hex(a)))
    def peek(s,a,n=1):
        v=struct.unpack('<%dI'%n,s.uc.mem_read(a,4*n)); return v[0] if n==1 else v
    def poke(s,a,*v): s.uc.mem_write(a,struct.pack('<%dI'%len(v),*(x&M for x in v)))
    def display(s,d):
        s.d=d; o=4 if d else 1; s.poke(0xb181d3a4,o); s.poke(0xb181b484,o); s.byte(0xb181da91,2*d); s.byte(0xb180854c,d); s.poke(0xb180856c,DRV[d])
    def reg(s,d,o): return s.peek(BANKS[d]+o)
    # native queue function
    def submit(s,r):
        sp=s.uc.reg_read(UC_ARM_REG_SP); owner,second=s.peek(sp,2); w=s.peek(r[3],7); t=s.peek(r[2]+0x18,2); d=0 if r[0]==s.route[0] else 1
        s.calls.append((r[0],r[1],r[2],w,t,owner,second));
        if second or s.peek(0xb25519b8): return 0x1234
        cell=ROOT[d]+0xf8+0x88*(s.n%8); s.n+=1; s.uc.mem_write(cell,bytes(0x88)); s.poke(cell,1,*w); s.poke(cell+0x70,*t); s.poke(cell+0x6c,s.n)
        s.queue[d].append(cell); s.pointers(d); return 0x1234
    def pointers(s,d):
        q=s.queue[d]; s.poke(ROOT[d]+0x10,*(q+[0]*8)[:8])
    def bl(s,site,r0,r1,r2,r3,*stack):
        sp=T.STACK-64; s.poke(sp,*stack)
        for i,v in enumerate((r0,r1,r2,r3)): s.uc.reg_write(UC_ARM_REG_R0+i,v)
        s.uc.reg_write(UC_ARM_REG_SP,sp); s.uc.emu_start(site|1,site+4,count=100000); assert s.uc.reg_read(UC_ARM_REG_PC)==site+4 and s.uc.reg_read(UC_ARM_REG_SP)==sp; return s.uc.reg_read(UC_ARM_REG_R0)
    def surface(s,d,y):
        g=s.geo[d]; return (2|g['pitch']<<16,0x55|g['w']<<16 if 0 else g['w']<<16|g['w'],g['rows']|g['w']<<16,g['h']|g['l']<<16,g['t']|0xabc0000,y,y+g['pitch']*g['rows'])
    def produce(s,d,site=0,bypass=False,secondary=0):
        y=0xb4000000+0x1c4000*(s.n%4); g=s.geo[d]; w=s.surface(d,y); S0,R0=0xb0400000,0xb0400100; s.poke(S0,*w,0xdead,0xbeef); s.poke(R0,1,2,3,4,5,6,g['x0']|g['y0']<<16,g['x1']|g['y1']<<16)
        if bypass:
            s.poke(T.STACK-8,9,secondary); s.uc.reg_write(UC_ARM_REG_SP,T.STACK-8); s.submit([s.route[d],7,R0,S0]); return
        assert s.bl(SITES[site],s.route[d],7,R0,S0,9,secondary)==0x1234
        assert s.peek(S0,9)==w+(0xdead,0xbeef) and s.peek(R0,6)==(1,2,3,4,5,6)
    def message(s,d,cmd,payload=0):
        m=0xb0500000; s.poke(m,0,0,0,0,(0x42062000 if d else 0x42060000)|cmd,payload)
        s.cmd=(0x42062000 if d else 0x42060000)|cmd; s.call('test_before',1,m); s.call('test_pbefore',1,m); return m
    def after(s): s.call('test_after',s.cmd,1); s.call('test_pafter',s.cmd)
    def consume(s,d,late=False):
        """One vertical blank: a refresh message, the next frame, its registers."""
        if not late: s.message(d,0x1e); s.after()
        if not s.queue[d]: return
        cell=s.queue[d].pop(0); c=s.peek(cell,0x88//4)
        s.pointers(d) if not late else None
        s.poke(0xb0600000,*range(12)); s.call('test_frame',s.route[d] if s.route[d]!=3 else 2,0xb0600000,cell)
        c=s.peek(cell,0x88//4); w,h,l,t=c[3]>>16,c[4]&0xffff,c[4]>>16,c[5]&0xffff; x0,y0,x1,y1=c[0x70//4]&0xffff,c[0x70//4]>>16,c[0x74//4]&0xffff,c[0x74//4]>>16
        assert l+w<=(c[1]>>16) and t+h<=(c[3]&0xffff) and x1>x0 and y1>y0
        s.shown[d]=(w,h,l,t,x0,y0,x1,y1)
        if s.model=='stops' and (w,h)!=(s.geo[d]['w'],s.geo[d]['h']): s.dead=True
        s.poke(0xb0700000,1,0xb0700010); s.poke(0xb0700010,0x100,0xb0700020); s.poke(0xb0700020,*range(13))
        m=s.message(d,4,0xb0700000); b=BANKS[d]
        if s.dead: return
        g=s.geo[d]
        if s.model=='ignores': w,h,x0,y0=g['w'],g['h'],g['x0'],g['y0']
        s.poke(b+0x204,h<<16|w); s.poke(b+0x600,y0<<16|x0)
        if s.model=='scales' or s.native_ratio[d]!=0x101:
            n=(x1-x0)/w; best=min(((abs(a/q-n),q<<8|a) for q in range(1,32) for a in range(1,32)))[1]
            s.poke(b+0x400,int(best!=0x101),best,best)
        elif s.model=='enable_only': s.poke(b+0x400,0)
        elif s.model=='ratio_only': s.poke(b+0x404,0x101,0x101)
        elif s.model=='resets': s.poke(b+0x400,0,0x101,0x101)
        s.after()
    def live(s,n,site=0,gui=True,**k):
        for i in range(n):
            s.clock+=16
            if not s.dead: s.produce(s.d,site,**k)
            s.consume(s.d)
            if gui: s.call('test_sample'); s.call('test_gui')
    def power(s,on):
        """Registers of a display that is off must not be touched."""
        s.poke(0xb181d3a4,(4 if s.d else 1) if on else 0); s.uc.mem_protect(0x20140000,0x10000,UC_PROT_READ|UC_PROT_WRITE if on else UC_PROT_NONE)
    def press(s,factor=None):
        f=s.call('test_press',s.get('choice')); s.set('choice',f); s.set('capture_area',{0:0,1:8,2:9}[f]); s.set('live_source',8256|5504<<16 if f else 0); return f
    def draw(s,r):
        sp=s.uc.reg_read(UC_ARM_REG_SP); disp=s.peek(sp); n=r[3]; s.drawn.append((r[1],n,[struct.unpack('<4hI',s.uc.mem_read(r[1]+12*i,12)) for i in range(min(n,42))])); return 5
    def boxes(s,rects,kind,d,view=(0,0,1024,682),canvas=(0,0,1024,682)):
        R,Q=0xb1fa3bc0,0xb1fa3dc8; s.uc.mem_write(R,b''.join(struct.pack('<4hI',*b,7) for b in rects)); s.uc.mem_write(Q,bytes([kind,0])+struct.pack('<4h',*canvas)+struct.pack('<4h',*view)); s.drawn.clear()
        assert s.call('test_draw',R,Q,len(rects),4 if d else 1)==5; a,n,b=s.drawn[0]; assert n==len(rects); return a==R,[x[:4] for x in b]
    def log(s):
        s.set('used',0); s.uc.reg_write(UC_ARM_REG_SP,T.STACK); s.uc.reg_write(UC_ARM_REG_LR,T.STOP|1); s.uc.emu_start(s.symbols['test_collect']|1,T.STOP); return bytes(s.uc.mem_read(s.symbols['text'],s.get('used'))).decode()
    def trial(s,d,step):
        v=s.peek(s.call('test_state',d,step-1),s.call('test_words')); names='tries ended asked begun first last'.split(); r=dict(zip(names,v)); r['native']=v[6:10]; r['shown']=v[10:14]; r['ratio'],r['scale']=v[14:16]; r['x'],r['y']=[x-(x>>31<<32) for x in v[16:18]]; v=v[:16]+v[18:]
        r.update(zip('zoomed plain gap'.split(),v[16:19])); r['submits']=v[19:24]; r.update(zip('edits answer scaled unscaled other'.split(),v[24:29])); r['registers']=v[29:34]; r.update(zip('forced pending boxes first_box'.split(),v[34:38])); assert len(v)==38; return r
T.Camera.get=lambda s,n:s.peek(s.symbols[n]); T.Camera.set=lambda s,n,v:s.poke(s.symbols[n],v)
