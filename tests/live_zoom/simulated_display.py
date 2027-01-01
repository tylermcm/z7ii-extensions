# SPDX-License-Identifier: MIT
"""The enlarged live view of the teleconverter against a simulated display pipeline (no firmware bytes)."""
import sys,struct,ctypes,re,random
import arm_build as T
from unicorn import *; from unicorn.arm_const import *
import numpy as np
EX=T.ROOT/'extensions'
inline=(EX/'sdk/core/inline_call.c').read_text()
def body(src,head,new):
    a=src.index(head); b=src.index('\n}\n',a)+3; return src[:a]+new+src[b:]
inline=body(inline,'static int code_table(void)','static int code_table(void) { return 1; }\n')
inline=body(inline,'static int park(u32 token)','z72_u32 parked=1; static int park(u32 token) { peer_ready=(u32)active_pool(); if (parked) __atomic_store_n(&state,token|FINISHED,__ATOMIC_RELEASE); return (int)parked; }\n')
# The pool in the page table is the camera's own; here its slots are two fixed places of the old shared islands.
inline=body(inline,'static int resident(u32 base)','')
inline=body(inline,'static struct island_pool *active_pool(void)','static struct island_pool *active_pool(void) { static struct island_pool pool; (void)storage; return &pool; }\n')
inline=body(inline,'static struct island_pool *prepare_pool(int install)','static struct island_pool *prepare_pool(int install) { (void)install; return active_pool(); }\n')
inline=body(inline,'static u32 find_slot(struct island_pool *pool,u32 target,int install)','''static u32 find_slot(struct island_pool *pool,u32 target,int install)
{
    (void)pool;
    static const u32 at[]={0x100ffa18u,0x100fff40u};
    for (u32 i=0;i<2;++i) {
        if (!WORD(at[i]) && install) { WORD(alias(at[i])+4u)=target; WORD(alias(at[i]))=LOAD_PC; }
        if (WORD(at[i])==LOAD_PC && WORD(at[i]+4u)==target) return at[i];
    }
    return 0;
}
''')
inline=inline.replace('__atomic_store_n(&state,token|RELEASE,__ATOMIC_RELEASE);','').replace('__attribute__((unused))','')
inline=inline.replace('static u32 core_id(void)','__attribute__((unused)) static u32 core_id(void)').replace('static void park_peer(void *argument)','__attribute__((unused)) static void park_peer(void *argument)')
UNITS={
'inline':inline,
'zoom':'''#include "../plugins/digital_teleconverter/live_zoom.c"
void test_gui(void){tele_zoom_update();}
void test_before(u32 m){tele_zoom_before(Z72_DISPLAY_SECONDARY,(void *)m);} void test_after(u32 c,u32 r){tele_zoom_after(c,r);}
u32 test_scale(u32 o){const struct zoom_plan *p=tele_zoom_boxes(o); return p ? p->scale : 0;} u32 test_running(void){return tele_zoom_running();} u32 test_both(void){return forced[0].on+forced[1].on;}
u32 test_trial(u32 d,u32 i){return (u32)&state.trials[d][i];} u32 test_view(u32 d){return (u32)&state.views[d];} u32 test_words(void){return sizeof(struct zoom_trial)/4;} u32 test_view_words(void){return sizeof(struct zoom_view)/4;}
u32 test_calls(u32 s,u32 i){return state.calls[s][i];} u32 test_why(u32 s){return state.why[s];} u32 test_refused(u32 d){return refused[d];} u32 test_changing(u32 v){const u32 old=changing; changing=v; return old;}
''',
'live':'#include "../sdk/display/live_frame.c"\nu32 test_frame(u32 r,u32 *p,u32 f){return frame_ready(r,p,f);}\n',
'wide':'''#include "../plugins/custom_wide_af/display.c"
u32 test_draw(u32 r,u32 q,u32 c,u32 d){enum{X=WIDE_DISPLAY_RENDERER}; return wide_display_draw(X,(const struct z72_af_display_rect *)r,(unsigned char *)q,c,d);}
void test_bitmap_ready(u32 v){bitmap_hook=v;}
int wide_af_scaled_extent(int s,int n,int e){int v=s*n/10; return v>e?e:v;} int wide_af_fit_start(int s,int l,int h){return s>h?h:s<l?l:s;}
u32 wide_scale; u32 wide_af_live_scale(void){return wide_scale;}
u32 wide_area=4; u32 wide_af_area(void){return wide_area;} int wide_af_cropped_extent(int s,int t,u32 c){(void)t; return c==2 ? s/2 : c==1 ? s*5/7 : s;}
u32 small_known=1; int wide_small_display_size(int w,int h,short *a,short *b){*a=w*2/3; *b=h*2/3; return (int)small_known;}
/* Dynamic-area M spreads the dots and leaves out the last one. */
static u32 spread(const struct z72_af_display_rect *r,u32 n,const short *view,struct z72_af_display_rect *out)
{(void)view; out[0]=r[0]; for (u32 i=1;i<n-1;++i){out[i]=r[i]; out[i].x+=(r[i].x-r[0].x)/2; out[i].y+=(r[i].y-r[0].y)/2;} return n-1;}
static const struct z72_photo_af_area medium={.assist_points=spread};
u32 medium_on; const struct z72_photo_af_area *z72_photo_af_extension(u32 id){return medium_on && id==Z72_AF_DYNAMIC_M ? &medium : 0;}
u32 z72_photo_af_selected_target(void){return medium_on ? Z72_AF_DYNAMIC_M : 0;}
''',
'xpan':'''#include "../plugins/photo_xpan/xpan.c"
void test_update(void){update();}
u32 test_scanout(u32 o){struct viewport v; return (u32)scanout_view(o,&v);}
void test_mask(u32 w,u32 h,u32 area,struct rect *m){struct viewport v={0,packed(w,h),packed(w,h)}; frame(&v,packed(w,h),area,m);}
''',
'stubs':'''#include "features.h"
#include "extension_settings.h"
#include "graphics.h"
#include "live_draw.h"
#include "services.h"
#include "../plugins/digital_teleconverter/live_zoom.h"
z72_u32 choice,capture_area,live_source;
static const struct z72_services services={.zoom_boxes=tele_zoom_boxes,.zoom_crop=tele_zoom_crop,.zoom_cropped=tele_zoom_cropped,.zoom_running=tele_zoom_running};
const struct z72_services *const z72_services=&services;
void z72_diagnostics_text(struct z72_diagnostic_log *l,const char *k,const char *v){(void)l;(void)k;(void)v;}
void z72_diagnostics_u32(struct z72_diagnostic_log *l,const char *k,z72_u32 v){(void)l;(void)k;(void)v;}
int z72_live_photo_ready(void){return 1;} void z72_live_draw_background(z72_u32 o,z72_u32 p){(void)o;(void)p;}
z72_u32 tele_choice(void){return choice;} z72_u32 z72_xpan_capture_area(void){return capture_area;} z72_u32 z72_xpan_live_source(void){return live_source;}
void z72_xpan_jpeg_update(void){}
int extension_settings_select(struct extension_settings_file *s){(void)s;return -1;} int extension_settings_save(const struct extension_settings_file *s,z72_u32 v){(void)s;(void)v;return 1;}
void z72_photo_menu_refresh_status(const struct z72_feature_setup *s){(void)s;}
const struct z72_feature_setup z72_xpan_menu={0}; const struct z72_photo_capture_events;
void z72_xpan_nef_xmp_peer(z72_u32 e,z72_u32 p){(void)e;(void)p;}
void z72_graphics_defer_completion(z72_u32 e,z72_u32 r){(void)e;(void)r;}
int z72_graphics_draw_content_after(z72_u32 (*a)(volatile z72_u32*),volatile z72_u32 *m){(void)a;(void)m;return 0;}
static const struct z72_feature one={.after_live=tele_zoom_update},none={0};
const struct z72_feature *z72_feature_registry[]={&one,&none};
'''}
UNITS['stubs']='#include "photo_capture_hooks.h"\n#include "diagnostics.h"\n'+UNITS['stubs'].replace('const struct z72_photo_capture_events;','const struct z72_photo_capture_events z72_xpan_photo_events={0};')
EXPORTS=tuple(sorted(set(re.findall(r'\b(test_\w+)\(',''.join(UNITS.values())))))+('choice','capture_area','live_source','parked','wide_scale','small_known','medium_on')
T.Program.build(UNITS,EXPORTS,2)
SITES=(0x1026961e,0x10269666,0x10269b82,0x10269bd4,0x10269cdc,0x10269a1e); WORDS=(0xfe54f7ff,0xfe30f7ff,0xfba2f7ff,0xfb79f7ff,0xfaf5f7ff,0xfc54f7ff); AFTER=(0x68284606,0x68284606,0x98024606,0xe0004606,0x98024606,0xf8d44605); ISL=(0x100ffa18,)*6
CODE=0x10000000; CB=0x900000; ALIAS=0xbaa00000; TABLE=0xb2b74000
ROOT={0:0xb1d697dc,1:0xb1d6ad3c}; SPLIT='--split' in sys.argv  # Each display with its own registers. As logged, both used the same ones.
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
for s,w,n in zip(SITES,WORDS,AFTER): base[s-CODE:s-CODE+8]=struct.pack('<2I',w,n)
base[0x103e1dea-CODE:0x103e1dea-CODE+8]=struct.pack('<II',0xfbc0f0f5,0xf20d983d)
for st,n,h in ((0x10269566,0x124,0xe5acc702),(0x10269a6e,0x2c8,0xeab9dcd3)): base[st-CODE:st-CODE+n]=forge(bytes(base[st-CODE:st-CODE+n]),h)
LCD=dict(rows=704,pitch=1024,w=1024,h=682,l=0,t=0,x0=0,y0=0,x1=1024,y1=682)
EVF=dict(rows=896,pitch=1280,w=1280,h=852,l=0,t=0,x0=0,y0=54,x1=1280,y1=906)
FRAMES,SLOT,SLOTS=0xdc000000,0x1c4000,4; COLOR=0x12d400  # The second plane of a frame, as logged on both displays.
class Cam(T.Program):
    """The display as logged on the camera (model 'camera'): each refresh message sets the address of the next frame.
    Size and place are set only for a target that starts on an even line, and the scaler is never used.
    'width': only for a target of at least 640 pixels in the frame. 'never': size and place stay as they are.
    'resets': as 'camera', but the scaler is switched off with every size. 'late': registers change after
    the message, which the log contradicts: it shows a frame's address 4 ms after that frame arrived.
    'remembers': size and place are set only if they differ from those that native code set last, whatever the registers hold.
    'again': as 'camera', but a refresh without a new frame sets the address of the latest one again.
    On the camera, a normal frame did not replace one of ours while the scaler was on. How it is refused is not known:
    'fit': native code drops a picture that would be larger than the panel at the scale in use. 'any': drops every other size.
    'latch': the display keeps all its old settings until the new ones fit the panel; registers show the settings in use.
    'pending': the same, but registers show the new settings. 'submit': as 'fit', but already when the frame is handed over. 'retry': as 'fit', but the frame waits and is tried again.
    'last': as 'fit', but the scaler counts as it was at the last refresh. '': nothing is refused.
    In a later log, 26 other pictures replaced an enlarged one, and 15 times the scaler had to be off for good before that.
    That fits 'last' and 'submit' best: in the others, the picture after Off comes without it.
    The camera of the owner's photos cannot be 'pending' or '': the build before would not have got stuck.
    A display that is switched on has no picture yet. Not known: does it find the scaler as the other one left it?"""
    def __init__(s,model='camera',refuses='fit',known=True,split=SPLIT,keeps=True,gap=0):
        s.seen=[]; s.mixed=set(); s.inside=s.movies=False; s.gap=gap; s.split,s.keeps=split,keeps; s.banks={0:0x20144000,1:0x20140000 if split else 0x20144000}; s.driver={0:0xb180126c,1:0xb1801250 if split else 0xb180126c}
        s.uc=uc=Uc(UC_ARCH_ARM,UC_MODE_THUMB); uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        s.code=(ctypes.c_char*CB).from_buffer(bytearray(base));
        for a in (CODE,ALIAS): uc.mem_map_ptr(a,CB,UC_PROT_ALL,ctypes.addressof(s.code))
        if not known: s.code[0x10269570-CODE]=b'\x55'
        for a,l in ((T.BASE,0x140000),(T.STACK-0x100000,0x200000),(T.STOP,0x1000),(CODE+CB,0x700000),(0xb0000000,0x6000000),(FRAMES,SLOT*SLOTS)): uc.mem_map(a,l)
        s.regs=(ctypes.c_char*0x10000).from_buffer(bytearray(0x10000)); uc.mem_map_ptr(0x20140000,0x10000,UC_PROT_READ|UC_PROT_WRITE,ctypes.addressof(s.regs))
        for a,d in s.image: assert a+len(d)<T.BASE+0x140000; uc.mem_write(a,d)
        for p in range(0x100,0x109): s.poke(TABLE+4*p,((ALIAS>>20)+p-0x100)<<20|0xc426); s.poke(TABLE+4*((ALIAS>>20)+p-0x100),((ALIAS>>20)+p-0x100)<<20|0x14426)
        s.memory(0x14422)
        s.model,s.refuses=model,refuses; s.dropped=0; s.still_due={0:None,1:None}; s.old={}; s.still={}; s.number={0:0,1:0}; s.made={0:0,1:0}; s.us=5000000; s.idle=True; s.area=0; s.queue={0:[],1:[]}; s.n=0; s.calls=[]; s.drawn=[]; s.geo={0:dict(LCD),1:dict(EVF)}; s.shape={}; s.on=dict(s.geo); s.period=33333; s.writes=[]
        s.native={0x1062e59c:lambda r:(s.us//1000)&M,0x10100490:lambda r:s.area if r[0]==0x169e else 0,0x102692ca:s.submit,0x104d756e:lambda r:0x77,0x10767d10:s.draw,0x106332fe:lambda r:0,0x106316d4:lambda r:1,
            0x10360fac:s.copy,0x1034fa28:lambda r:0,0x1034f9ec:lambda r:0}
        uc.hook_add(UC_HOOK_CODE,s._native,begin=0x10000000,end=0x10ffffff)
        s.poke(0xb202f728,0xb1821b1c); s.byte(0xb23f6a80,2); s.names(0)
        for d in ROOT: s.poke(ROOT[d]+0xc,8)
        for d,b in list(s.banks.items())[:1+split]: g=s.geo[d]; s.poke(b+0x110,1); s.poke(b+0x204,g['h']<<16|g['w']); s.poke(b+0x600,g['y0']<<16|g['x0']); s.poke(b+0x404,0x101,0x101); s.poke(b+0x240,g['pitch']); s.poke(b+0x1100,3 if d else 1)
        s.poke(0xb1801250+4,0); s.poke(0xb180126c+4,0x4000); s.poke(0xb1808580,0xb1900000); s.start={0:None,1:None}; s.latest={d:(s.reg(d,0x204),s.reg(d,0x600)) for d in s.banks}; s.use={d:s.settings(d) for d in s.banks}; s.next={d:s.settings(d) for d in s.banks}; s.due={0:None,1:None}; s.lit={0:1,1:int(split)}
    def memory(s,kind):
        for p in range(FRAMES>>20,(FRAMES+SLOT*SLOTS>>20)+1): s.poke(TABLE+4*p,p<<20|kind)
    def copy(s,r): s.uc.mem_write(r[0],bytes(s.uc.mem_read(r[1],r[2]))); return 0
    def _native(s,uc,a,size,u):
        if a in SITES+(0x103e1dea,0x100ffa18,0x100ffa1c,0x100fff40,0x100fff44): return
        if a in [x+4 for x in SITES]+[0x103e1dee]: return
        super()._native(uc,a,size,u) if a in s.native else (_ for _ in ()).throw(SystemExit('unexpected native '+hex(a)))
    def peek(s,a,n=1):
        v=struct.unpack('<%dI'%n,s.uc.mem_read(a,4*n)); return v[0] if n==1 else v
    def poke(s,a,*v): s.uc.mem_write(a,struct.pack('<%dI'%len(v),*(x&M for x in v)))
    def display(s,d):
        if not s.split and not s.lit[d]: s.light(d)
        s.names(d)
    def names(s,d):
        s.d=d; o=4 if d else 1; s.poke(0xb181d3a4,o); s.poke(0xb181b484,o); s.byte(0xb181da91,2*d); s.byte(0xb180854c,d); s.poke(0xb180856c,s.driver[d])
    def light(s,d):
        """This display is switched on, and with shared registers they are now those of this one."""
        s.lit[d]=1
        if s.split: return s.protect()
        s.lit[1-d]=0; s.protect(); g,b=s.geo[d],s.banks[d]; s.due[d]=None; s.poke(b+0x1100,3 if d else 1); s.poke(b+0x240,g['pitch']); s.poke(b+0x210,0); s.poke(b+0x220,0); s.poke(b+0x204,g['h']<<16|g['w']); s.poke(b+0x600,g['y0']<<16|g['x0'])
        if not s.keeps: s.poke(b+0x400,0); [s.poke(b+o,s.peek(b+o)&~0x1f1f|0x101) for o in (0x404,0x408)]
        s.use[d]=s.settings(d); s.next[d]=s.settings(d); s.start[d]=None; s.latest[d]=(s.reg(d,0x204),s.reg(d,0x600))
    def reg(s,d,o): return s.peek(s.banks[d]+o)
    # size and place, address, scaler and ratio of a display
    NAMES=(0x204,0x600,0x210,0x220,0x400,0x404,0x408)
    def settings(s,d): return {o:s.reg(d,o) for o in s.NAMES}
    def fits(s,d,v):
        r=v[0x404] if v[0x400] else 0x101; g=s.geo[d]; return (v[0x204]&0xffff)*(r&31)//(r>>8&31)<=g['w'] and (v[0x204]>>16&0x3fff)*(r&31)//(r>>8&31)<=g['h']
    def hook(s,name,*args):
        """Our code. With 'latch' it reads the settings in use, and its writes wait with those of native code."""
        if s.refuses!='latch': return s.call(name,*args)
        s.protect(0); s.stored=None
        hooks=[s.uc.hook_add(UC_HOOK_MEM_WRITE_PROT,s._store),s.uc.hook_add(UC_HOOK_CODE,s._stored,begin=T.BASE,end=T.BASE+0x140000)]
        s.call(name,*args); [s.uc.hook_del(h) for h in hooks]; s._stored(s.uc,0,0,0); s.protect()
    def _store(s,uc,access,a,size,value,u):
        if s.whose(a) is None: return False
        s.protect(); s.stored=(a,value&M); assert size==4; return True
    def _stored(s,uc,pc,size,u):
        if s.stored is None: return
        a,v=s.stored; s.stored=None; d=s.whose(a); s.next[d][a-s.banks[d]]=v; s.poke(a,s.use[d][a-s.banks[d]]); s.protect(0); s.stores+=1
    stores=0
    def whose(s,a): return next((d for d,b in s.banks.items() if s.lit[d] and b<=a<b+0x4000),None)
    def write(s,d,o,v):
        if s.refuses=='latch': s.next[d][o]=v
        else: s.poke(s.banks[d]+o,v)
    def refresh(s,d):
        """The display starts its next picture."""
        if not s.lit[d]: return
        new=s.next[d] if s.refuses=='latch' else s.settings(d)
        if s.refuses in ('latch','pending') and not s.fits(d,new): s.dropped+=1; return
        s.use[d]=dict(new); s.refreshes+=1
        if s.due[d]: s.on[d],s.number[d]=s.due[d]
        if s.refuses=='latch': [s.poke(s.banks[d]+o,v) for o,v in new.items()]
        s.seen.append(s.kind(d))
    due={0:None,1:None}
    refreshes=0
    def protect(s,write=1):
        """Registers of a display that is off must not be touched."""
        for b in set(s.banks.values()): s.uc.mem_protect(b,0x4000,(UC_PROT_READ|UC_PROT_WRITE*write) if s.whose(b) is not None else UC_PROT_NONE)
    # native queue function
    def submit(s,r):
        sp=s.uc.reg_read(UC_ARM_REG_SP); owner,second=s.peek(sp,2); w=s.peek(r[3],7); t=s.peek(r[2]+0x18,2); d=0 if r[0]<=1 else 1
        s.calls.append((r[0],r[1],r[2],w,t,owner,second));
        if second or s.peek(0xb25519b8) and not s.movies: return 0x1234
        if s.refuses=='submit' and s.refused(d,w[2]>>16,w[3]&0xffff): s.made[d]+=1; s.n+=1; return 0x1234
        cell=ROOT[d]+0xf8+0x88*(s.n%8); s.n+=1; s.uc.mem_write(cell,bytes(0x88)); s.poke(cell,1,*w); s.poke(cell+0x70,*t); s.poke(cell+0x6c,s.n)
        s.made[d]+=1; s.number[cell]=s.made[d]; s.queue[d].append(cell); s.shape[cell]=s.geo[d]; return 0x1234
    def bl(s,site,r0,r1,r2,r3,*stack):
        sp=T.STACK-64; s.poke(sp,*stack)
        for i,v in enumerate((r0,r1,r2,r3)): s.uc.reg_write(UC_ARM_REG_R0+i,v)
        s.uc.reg_write(UC_ARM_REG_SP,sp); s.uc.emu_start(site|1,site+4,count=50000000); assert s.uc.reg_read(UC_ARM_REG_PC)==site+4 and s.uc.reg_read(UC_ARM_REG_SP)==sp; return s.uc.reg_read(UC_ARM_REG_R0)
    def surface(s,d,y):
        g=s.geo[d]; return (2|g['pitch']<<16,g['pitch']<<16|g['pitch'],g['rows']|g['w']<<16,g['h']|g['l']<<16,g['t']|0xabc0000,y,y+COLOR)
    def produce(s,d,site=None,route=None,secondary=0,again=False):
        site={0:0,1:1}[d] if site is None else site; route=(5 if d else 1) if route is None else route
        y=FRAMES+SLOT*((s.n-again)%SLOTS); g=s.geo[d]; w=s.surface(d,y); S0,R0=0xb0400000,0xb0400100; s.poke(S0,*w,0xdead,0xbeef); s.poke(R0,1,2,3,4,5,6,g['x0']|g['y0']<<16,g['x1']|g['y1']<<16)
        assert s.bl(SITES[site],route,7,R0,S0,9,secondary)==0x1234
        assert s.peek(S0,9)==w+(0xdead,0xbeef) and s.peek(R0,6)==(1,2,3,4,5,6)
    def refused(s,d,w,h):
        """Does native code drop a picture of this size?"""
        if s.refuses not in ('fit','any','submit','retry','last') or not s.lit[d] or not (s.use[d][0x400] if s.refuses=='last' else s.reg(d,0x400)): return False
        r=s.use[d][0x404] if s.refuses=='last' else s.reg(d,0x404); g=s.geo[d]; big=w*(r&31)//(r>>8&31)>g['w'] or h*(r&31)//(r>>8&31)>g['h']
        bad=s.reg(d,0x204)!=(h<<16|w) if s.refuses=='any' else big; s.dropped+=bad; return bad
    def planes(s,d,y,color): s.start[d]=(y,color); s.write(d,0x210,y); s.write(d,0x220,color)
    def program(s,d,cmd=0x1f):
        """The native handler: a still picture that was announced, or the next frame, if there is one."""
        if cmd not in (0x1e,0x1f) or not s.lit[d]: return
        if s.still_due[d] is not None:
            s.still_due[d]-=1
            if s.still_due[d]>=0: return
            g=s.geo[d]
            if s.refused(d,g['w'],g['h']):
                if s.refuses=='retry': s.still_due[d]=0
                else: s.still_due[d]=None
                return
            s.still_due[d]=None; s.queue[d].clear()
            s.due[d]=(g,s.made[d])
            s.planes(d,0xcbf33000,0xcbfdd800); s.write(d,0x204,g['h']<<16|g['w']); s.write(d,0x600,g['y0']<<16|g['x0']); s.latest[d]=(g['h']<<16|g['w'],g['y0']<<16|g['x0']); return
        if not s.queue[d]:
            if s.model=='again' and s.start[d]: s.planes(d,*s.start[d])
            return
        cell=s.queue[d].pop(0); c=s.peek(cell,0x88//4)
        w,h,l,t=c[3]>>16,c[4]&0xffff,c[4]>>16,c[5]&0xffff; x0,y0,x1,y1=c[0x70//4]&0xffff,c[0x70//4]>>16,c[0x74//4]&0xffff,c[0x74//4]>>16; pitch=c[1]>>16
        assert l+w<=pitch and t+h<=(c[3]&0xffff) and x1>x0 and y1>y0
        s.hook('test_frame',2 if d else 0,0xb0600000,cell)
        if s.refuses!='submit' and s.refused(d,w,h):
            if s.refuses=='retry': s.queue[d].insert(0,cell)
            return
        s.due[d]=(s.shape[cell],s.number[cell]); s.planes(d,c[6]+t*pitch+l,c[7]+t//2*pitch+l)
        takes={'width':w>=640,'never':False}.get(s.model,not y0&1); now=s.next[d] if s.refuses=='latch' else s.settings(d)
        if takes and (s.latest[d] if s.model=='remembers' else (now[0x204],now[0x600]))!=(h<<16|w,y0<<16|x0):
            s.latest[d]=(h<<16|w,y0<<16|x0); s.write(d,0x204,h<<16|w); s.write(d,0x600,y0<<16|x0)
            if s.model=='resets': [s.write(d,o,v) for o,v in ((0x400,0),(0x404,0x101),(0x408,0x101))]
    def message(s,d,cmd=0x1f,entries=()):
        """One message of the display task, and the picture that the display shows after it.
        `inside`: the display also starts a picture in the middle of a message that is no refresh. Those come at any time."""
        c=(0x42062000 if d else 0x42060000)|cmd; m=0xb0410000; s.poke(m,0,0,0,0,c,m+64,0); s.poke(m+64,len(entries),m+80); [s.poke(m+80+8*i,k,0xb0420000) for i,k in enumerate(entries)]
        s.hook('test_before',m)
        if s.model!='late': s.program(d,cmd)
        if s.inside and cmd not in (0x1e,0x1f): s.refresh(d)
        if cmd==5 and 0 in entries: s.still_due[d]=s.wait
        if cmd==2: s.lit[d]=0; s.protect()
        if cmd==9: s.light(d)
        s.after(d,cmd)
        if s.model=='late': s.program(d,cmd)
        s.refresh(d)
    wait=1
    def after(s,d,cmd): c=(0x42062000 if d else 0x42060000)|cmd; s.hook('test_after',c,1)
    def shown(s,d=None):
        """What the display reads: part of which frame memory, scale and place."""
        d=s.d if d is None else d; v=s.use[d]; a,size,place=v[0x210],v[0x204],v[0x600]; slot,off=divmod(a-FRAMES,SLOT); pitch=s.on[d]['pitch']
        r=v[0x404] if v[0x400] else 0x101; assert v[0x404]&0x1f1f==v[0x408]&0x1f1f or not v[0x400]
        # Both planes start at the same pixel: the second one has half as many lines.
        mixed=bool(a) and v[0x220]!=(0xcbfdd800 if a==0xcbf33000 else FRAMES+slot*SLOT+COLOR+off//pitch//2*pitch+off%pitch)
        # With 'latch', our code learns once from its first plane address that registers read back late. A frame that waited then may show for one refresh in the colors of another.
        if mixed: s.mixed.add(s.refreshes); assert s.refuses=='latch' and len(s.mixed)<=1,(hex(a),hex(v[0x220]))
        return dict(mixed=mixed,still=a==0xcbf33000,slot=slot,left=off%pitch,top=off//pitch,w=size&0xffff,h=size>>16&0x3fff,num=r&31,den=r>>8&31,x=place&0xffff,y=place>>16)
    def kind(s,d=None):
        """normal, empty, scaler (enlarged by the display), small (the middle, not enlarged), still or broken."""
        d=s.d if d is None else d; v=s.shown(d); g=s.on[d]
        if not s.use[d][0x210]: return 'empty'  # No frame yet.
        if v['mixed']: return 'broken'
        if v['still']: return 'still' if (v['w'],v['h'],v['num'],v['den'],v['x'],v['y'])==(g['w'],g['h'],1,1,g['x0'],g['y0']) else 'broken'
        if (v['left'],v['top'],v['w'],v['h'],v['num'],v['den'],v['x'],v['y'])==(g['l'],g['t'],g['w'],g['h'],1,1,g['x0'],g['y0']): return 'normal'
        inside=v['left']+v['w']<=g['l']+g['w'] and v['top']+v['h']<=g['t']+g['h'] and v['x']+v['w']*v['num']//v['den']<=g['x1'] and v['y']+v['h']*v['num']//v['den']<=g['y1']
        middle=abs(2*v['left']+v['w']-2*g['l']-g['w'])<=20 and abs(2*v['top']+v['h']-2*g['t']-g['h'])<=6; covers=v['w']*v['num']/v['den']>=.95*g['w'] and v['h']*v['num']/v['den']>=.95*g['h']
        if not inside or not middle or v['left']<=g['l']: return 'broken'
        return 'scaler' if covers and v['num']>v['den'] else 'small' if v['num']==v['den'] else 'broken'
    def behind(s,d=None):
        """How many frames the display is behind the camera."""
        d=s.d if d is None else d; return s.made[d]-s.number[d]
    def live(s,n,site=None,gui=True,frames=True,**k):
        """n frames at 30 per second; the display is refreshed twice as often. Returns what it showed."""
        out=[]; s.worst=0
        for i in range(n):
            start=s.us
            if frames and (s.refuses!='retry' or len(s.queue[s.d])<3): s.produce(s.d,site,**k)
            for _ in range(2):
                if s.d and s.both: s.message(0)  # In the log, messages for the rear screen seem to go on.
                s.message(s.d); out.append(s.kind()); s.worst=max(s.worst,s.behind()) if frames and not k.get('secondary') else s.worst
                if gui: s.gui()
            s.us=max(start+s.period,s.us)
        return out
    both=True
    gap=passed=0  # Milliseconds between GUI passes. In the log about 110 to 170 on average, up to 650.
    def gui(s):
        if s.us-s.passed>=1000*s.gap: s.passed=s.us; s.call('test_gui')
    def switch(s,d,order):
        """The eye sensor: the state words name the other display before, between or after the messages that switch them."""
        old=s.d; [q.clear() for q in s.queue.values()]
        for i in range(3):
            if i==order: s.names(d)
            if i==0: s.message(old); s.message(old,2)
            if i==1: [s.message(old) for _ in range(order<2)]; s.message(d,9)  # Late refresh of the display that is off now.
    def apply(s,f): s.set('choice',f); s.set('capture_area',{0:0,1:8,2:9}[f]); s.set('live_source',s.source() if f else 0)
    def source(s): return 8256|(5504 if s.geo[s.d]['h']!=576 else 4640)<<16
    def shape_to(s,**g):
        """Another image area: the frame and the size of the photo change together."""
        s.geo[s.d]=dict(EVF if s.d else LCD,**g)
        if s.get('choice'): s.set('live_source',s.source())
    def press(s):
        """The cycle button: off, 1.4x, 2.0x."""
        f=(s.get('choice')+1)%3; s.apply(f); s.call('test_gui'); return f
    def choose(s,f): s.apply(f); s.call('test_gui')
    def picture(s,wait=1): s.wait=wait; s.message(s.d,5,(1,0))
    def power(s,on,bits=None):
        s.lit={0:on,1:on} if s.split else {s.d:on,1-s.d:0}; s.protect(); s.poke(0xb181d3a4,(4 if s.d else 1) if (on if bits is None else bits) else 0)
    def draw(s,r):
        sp=s.uc.reg_read(UC_ARM_REG_SP); disp=s.peek(sp); n=r[3]; s.drawn.append((r[1],n,[struct.unpack('<4hI',s.uc.mem_read(r[1]+12*i,12)) for i in range(min(n,42))])); return 5
    fewer=0
    def boxes(s,rects,kind,d,view=(0,0,1024,682),canvas=(0,0,1024,682),fewer=0):
        R,Q=0xb1fa3bc0,0xb1fa3dc8; s.uc.mem_write(R,b''.join(struct.pack('<4hI',*b,7) for b in rects)); s.uc.mem_write(Q,bytes([kind,0])+struct.pack('<4h',*canvas)+struct.pack('<4h',*view)); s.drawn.clear()
        assert s.call('test_draw',R,Q,len(rects),4 if d else 1)==5; a,n,b=s.drawn[0]; assert fewer is None or n==len(rects)-s.fewer; return a==R,[x[:4] for x in b]
    def trial(s,d,step):
        v=list(s.peek(s.call('test_trial',d,step-1),s.call('test_words'))); r={}
        for name,n in (('tries',1),('ended',1),('asked',1),('first',1),('last',1),('native',4),('shown',4),('ratio',1),('scale',1),('x',1),('y',1),('zoomed',1),('plain',1),('gap',1),('boxes',1),('first_box',1),('kept',1),('written',1),('foreign',1),('before',5),('after',5)):
            r[name]=v.pop(0) if n==1 else [v.pop(0) for _ in range(n)]
        assert not v; return r
    def view(s,d):
        v=list(s.peek(s.call('test_view',d),s.call('test_view_words'))); r=dict(zip('frames outputs second zoomed confirmed paused left released stills'.split(),v)); r['surface']=v[9:16]; r['place']=v[16:18]; r.update(zip(('blind','unknown','bank'),v[18:])); assert len(v)==21; return r
