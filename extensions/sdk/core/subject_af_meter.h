/* SPDX-License-Identifier: MIT */
/* C 1.70 primary phase selection shared by subject detectors.
 * The recognition task publishes FD records. Only the AF worker selects
 * measurements, after Nikon succeeds and before 0x1025ee04 consumes them. */
enum {
    WORK=0xb21ade80u, FRAME=WORK+0x2b8u, MEAS=WORK+0xfb90u,
    CONTEXT=0xb1862da8u, FRAME_OWNERS=0xb21c3f00u, AF_GLOBAL=0xb18636a4u,
    GRID_ORIGIN=0xb21d922cu, GRID_PITCH=0xb21d921cu, GRID_LIMIT=0xb21d926cu,
    CANDIDATE_A=0xb21d8bdcu, CANDIDATE_B=0xb21d8efcu, LENS_POSITION=0xb18629ecu, MAX_CELLS=50
};

struct meter_target { u32 epoch,tick,center,size,eye,session; };
static struct meter_target meter_offer;
static u32 meter_lock;

/* FX and the 384 x 256 recognition image have the same 43/2 scale. */
static u32 meter_fx(u32 pair)
{
    return (HALF(pair)*43u/2u)|((HALF(pair+2u)*43u/2u)<<16);
}

static void subject_meter_offer(u32 epoch,u32 tick,u32 job,const struct z72_subject_af_eye *eye)
{
    u32 session=LOAD(meter_session);
    if (!(session&1u)) return;
    struct meter_target p={0};
    if (WORD(job+0x1c4u)==1 && eye->target!=Z72_BIRD_BODY_FOLLOW) {
        u32 fd=job+0x1c8u;
        p=(struct meter_target){epoch,tick,meter_fx(fd),meter_fx(fd+4u),0,session};
        /* Read only the slot actually submitted, including the stage/ROI checks. */
        u32 slot=fd+0x24u+(eye->dx>0 ? 10u : 0u);
        if (HALF(slot+8u)) p.eye=meter_fx(slot);
    }
    if (__atomic_exchange_n(&meter_lock,1,__ATOMIC_ACQUIRE)) return;
    meter_offer=p;
    STORE(meter_lock,0);
}

static int meter_inside(u32 point,u32 lo,u32 hi)
{
    return (point&65535u)>=(lo&65535u) && (point&65535u)<(hi&65535u) &&
        (point>>16)>=(lo>>16) && (point>>16)<(hi>>16);
}

/* Unsigned subtraction also handles opposite signed defocus values. */
static u32 meter_delta(u32 a,u32 b)
{
    return (int)a>(int)b ? a-b : b-a;
}

#include "subject_af_visual.h"

struct meter_cell { u32 rank,distance,defocus; };
struct meter_window { u32 center,size,lo,hi,parent; };

/* At most a 3x3 neighborhood. A small eye or head may fit entirely in one
 * phase cell. Other samples need centers inside the parent box. A small
 * margin at the edge rejects partial coverage by a branch or background. */
static unsigned meter_cells(u32 table,u32 count,u32 grid,struct meter_window w,
                            int eye,struct meter_cell *cells,struct meter_stages *stage)
{
    u32 x=w.center&65535u,y=w.center>>16,width=w.size&65535u,height=w.size>>16;
    if (!width || !height || width>FULL_WIDTH || height>FULL_HEIGHT ||
        !meter_inside(w.center,w.lo,w.hi)) return 0;
    u32 origin=GRID_ORIGIN+grid*8u,pitch=GRID_PITCH+grid*4u,limit=GRID_LIMIT+grid*4u;
    u32 dx=HALF(pitch),dy=HALF(pitch+2u),ox=HALF(origin),oy=HALF(origin+2u);
    if (!dx || !dy || dx>FULL_WIDTH || dy>FULL_HEIGHT || x<ox || y<oy) return 0;
    u32 col=z72_subject_af_div(x-ox,dx),row=z72_subject_af_div(y-oy,dy);
    u32 columns=HALF(limit),rows=HALF(limit+2u);
    if (col>=columns || row>=rows ||
        ox+dx*columns>FULL_WIDTH || oy+dy*rows>FULL_HEIGHT) return 0;
    u32 seen=0,n=0;
    u32 ax=w.parent&65535u,ay=w.parent>>16;
    int valid_parent=meter_inside(w.parent,w.lo,w.hi) &&
        meter_delta(x,ax)*2u<width && meter_delta(y,ay)*2u<height;
    for (u32 i=0;i<count;++i) {
        u32 entry=CANDIDATE_A+i*16u,xy=WORD(entry),cx=xy&65535u,cy=xy>>16;
        if (cx+1u-col>2u || cy+1u-row>2u || cx>=columns || cy>=rows) continue;
        stage->nearby=1;
        if (WORD(entry+8u)) continue;
        u32 defocus=WORD(entry+4u);
        if (defocus==0x7fffffffu || WORD(table+0x1f4u+i*0x254u)!=xy) continue;
        stage->reliable=1;
        u32 bit=1u<<((cy+1u-row)*3u+cx+1u-col);
        if (seen&bit) continue;
        seen|=bit;
        u32 px=ox+cx*dx+dx/2u,py=oy+cy*dy+dy/2u;
        u32 ex=meter_delta(px,x),ey=meter_delta(py,y);
        if (cx!=col || cy!=row) {
            if (!valid_parent || !meter_inside(px|(py<<16),w.lo,w.hi)) continue;
            u32 hx=meter_delta(px,ax),hy=meter_delta(py,ay);
            if (hx*3u>=width || hy*3u>=height) continue;
            if (eye && (hx*2u+dx/2u>=width || hy*2u+dy/2u>=height)) continue;
        }
        cells[n++]=(struct meter_cell){i,cx==col && cy==row ? 0u : ex*ex+ey*ey,defocus};
    }
    /* Do not substitute a lone off-center sample for an invalid center. */
    return n==1u && !(seen&(1u<<4)) ? 0u : n;
}

/* A coarse second-stream sample can veto a disputed switch, never win
 * one. Only use grid 3, observed on C 1.70, with its own raw table. */
static int meter_veto(u32 table,u32 aim,u32 current,u32 proposed,u32 band)
{
    u32 n=HALF(table+0x7474u);
    if (!n || n>25u || WORD(WORK+0x1b0u)!=3u ||
        WORD(GRID_ORIGIN+24u)!=(1584u|(312u<<16)) ||
        WORD(GRID_PITCH+12u)!=(1024u|(288u<<16)) ||
        WORD(GRID_LIMIT+12u)!=(5u|(17u<<16))) return 0;
    u32 x=((aim&65535u)-1584u)/1024u,y=z72_subject_af_div((aim>>16)-312u,288u);
    if (x>=5 || y>=17) return 0;
    u32 xy=x|(y<<16);
    for (u32 i=0;i<n;++i) {
        u32 b=CANDIDATE_B+i*16u;
        if (WORD(b)!=xy || WORD(b+8u) || WORD(table+0x7664u+i*0x254u)!=xy) continue;
        u32 d=WORD(b+4u);
        return d!=0x7fffffffu && meter_delta(d,current)<=band && meter_delta(d,proposed)>band;
    }
    return 0;
}

struct meter_history {
    struct meter_key key;
    u32 defocus,predicted;
};
static struct meter_history meter_last;
/* Only independent center + neighbor agreement can establish a reference.
 * Forecast one AF cycle in native signed defocus units, at fixed lens position.
 * Use less extrapolation for single AF. Never write a prediction to MEAS. */
static u32 meter_choose(u32 table,const struct meter_cell *cells,u32 n,u32 old,u32 band,
                        const struct meter_key *key,int visual,u32 occluded_frames)
{
    unsigned best=0;
    for (unsigned i=1;i<n;++i)
        if (cells[i].distance<cells[best].distance) best=i;
    u32 choice=(key->mode>>4)&15u,merged=WORD(MEAS+0x54u);
    int continuous=(key->mode>>12)==2u;
    int center=cells[best].distance==0;
    u32 d=center ? cells[best].defocus : merged;
    struct meter_history prev=meter_last;
    meter_last.key.frame=0;
    int recent=prev.key.frame && key->frame-prev.key.frame==1u && key->tick-prev.key.tick<=CAPTURE_INTERVAL_MS &&
        key->lens==prev.key.lens && meter_same(key,&prev.key);
    int supported=0;
    for (unsigned i=0;i<n;++i)
        if (i!=best && meter_delta(cells[i].defocus,d)<=band) supported=1;
    if (center && supported && choice) {
        u32 predicted=d;
        if (recent && meter_delta(d,prev.defocus)<=band) {
            int step=(int)(d-prev.defocus);
            int trend=(int)((u32)__builtin_abs(step)>>(continuous ? 1u : 2u));
            if (step<0) trend=-trend;
            if (!__builtin_add_overflow((int)d,trend,&step)) predicted=(u32)step;
        }
        meter_last=(struct meter_history){*key,d,predicted};
    }
    /* A split inside the parent box may be a branch crossing the eye.
     * Exploit independent inner samples only with temporal or image evidence.
     * A correction cannot refresh the history it used. */
    int jump=recent && meter_delta(d,prev.predicted)>band;
    int allow_switch=jump || (!recent && visual);
    unsigned need=jump || choice>=2 || visual==2 ? 2u : 3u;
    if (jump && continuous && center && choice==1 && n==2) need=1;
    /* Allow a slow occluder to lose the center vote after two distinct
     * recognition frames, even if the defocus did not jump. */
    if (occluded_frames>=2u && (!center || !supported)) {
        if (recent && !jump) allow_switch=1;
        if (need>2u) need=2u;
    }
    if (choice && (!center || !supported) && allow_switch) {
        unsigned winner=n,votes=0;
        for (unsigned i=0;i<n;++i) {
            u32 candidate=cells[i].defocus;
            if (!cells[i].distance || meter_delta(candidate,d)<=band ||
                (jump && meter_delta(candidate,prev.predicted)>band)) continue;
            unsigned agree=1;
            for (unsigned j=0;j<n;++j)
                if (i!=j && cells[j].distance && meter_delta(cells[j].defocus,d)>band &&
                    meter_delta(candidate,cells[j].defocus)<=band) ++agree;
            if (winner==n || agree>votes || (agree==votes && cells[i].distance<cells[winner].distance)) {
                votes=agree;
                winner=i;
            }
        }
        /* Without a previous plane, require a strict majority among the
         * alternatives. For broad subject boxes also require detail loss
         * or a third vote so a fuselage edge cannot redirect AF alone. */
        if (votes>=need && votes*2u>n-(unsigned)center) {
            u32 candidate=cells[winner].defocus;
            if (meter_delta(merged,candidate)<=band || meter_veto(table,key->aim,d,candidate,band))
                return old;
            return cells[winner].rank;
        }
    }
    /* Never fall through to an arbitrary neighbor with an invalid center. */
    if (!center) return old;
    if (choice && ((!supported && n>1u) || meter_delta(d,merged)<=band)) return old;
    return cells[best].rank;
}

static void meter_select(u32 table,u32 frame,u32 session,u32 *timed_focus,struct meter_stages *stage)
{
    u32 recipe=WORD(WORK+0x14u),kind=WORD(WORK+0x84u);
    if ((recipe!=3u && recipe!=4u) || kind>1u || WORD(CONTEXT+0x1cu)!=WORK ||
        WORD(AF_GLOBAL+0x14u)!=WORK+4u || WORD(MEAS+0x64u)!=1u || WORD(MEAS+0xa4u)!=CANDIDATE_A ||
        WORD(MEAS+0x54u)==0x7fffffffu) return;
    u32 grid=WORD(WORK+0x1acu),count=HALF(table+4u),old=HALF(MEAS+0x60u);
    if (grid>1u || count>MAX_CELLS || old>=count ||
        WORD(MEAS+0x50u)!=WORD(CANDIDATE_A+16u*old) ||
        WORD(MEAS+0x50u)!=WORD(table+0x1f4u+old*0x254u)) return;
    u32 area=recipe==3u ? Z72_SUBJECT_AF_WIDE : Z72_SUBJECT_AF_AUTO;
    u32 epoch=LOAD(generation);
    if (!kind && (epoch&AREA_MASK)!=area) return;
    u32 bank=z72_af_bank(),focus=z72_af_focus(bank);
    if (!subject_live(bank,area,focus) || (!kind && epoch_bank(epoch)!=bank)) return;
    /* Half-press locks movie AF-F. Leave Nikon's phase choice alone while locked. */
    if (focus==Z72_AF_FULL_TIME) {
        if (NATIVE(0x1022cfa7u,u32,u32)(0x58u)) return;
    } else if (!(focus==Z72_AF_CONTINUOUS && WORD(WIDE_SHUTTER_FULL)) && !trap_button_focus_down() &&
               !NATIVE(0x1022cfa7u,u32,u32)(0x5au) && !NATIVE(0x1022cfa7u,u32,u32)(0x58u)) return;
    u32 subject=z72_af_subject(bank,area);
    if (subject!=Z72_SUBJECT_AF_BACKING && subject!=2u) return;
    u32 tick=z72_subject_af_tick(),choice=0,eye=0;
    struct meter_window w={.hi=FULL_WIDTH|(FULL_HEIGHT<<16)};
    if (area==Z72_SUBJECT_AF_WIDE) {
        w.lo=WORD(WIDE_RECT);
        w.hi=WORD(WIDE_RECT+4u);
        if ((w.hi&65535u)>FULL_WIDTH || (w.hi>>16)>FULL_HEIGHT) return;
    }
    if (kind) {
        /* 0x1025f31c already resolved face/head vs eye A/B. Do not
         * replace this decision with our preview or another detection. */
        u32 state=WORD(AF_GLOBAL-0x20u);
        if (!state || !WORD(WORK+0x8cu) || BYTE(state+0x3cu)!=4u) return;
        choice=BYTE(state+9u);
        if (choice<1u || choice>3u) return;
        w.center=WORD(MEAS+0xa8u);
        w.parent=WORD(WORK+0x98u);
        w.size=WORD(WORK+0x9cu);
        u32 prepared=WORD(MEAS+0xacu);
        if (!(prepared&65535u) || !(prepared>>16) || !w.parent ||
            !meter_inside(w.center,w.lo,w.hi) || !meter_inside(w.parent,w.lo,w.hi) ||
            meter_delta(w.center&65535u,w.parent&65535u)*2u>=(w.size&65535u) ||
            meter_delta(w.center>>16,w.parent>>16)*2u>=(w.size>>16) ||
            (choice==1u && w.center!=w.parent)) return;
    } else {
        /* Only a current custom FD submission can bridge association lag. */
        if (subject!=Z72_SUBJECT_AF_BACKING ||
            __atomic_exchange_n(&meter_lock,1,__ATOMIC_ACQUIRE)) return;
        struct meter_target p=meter_offer;
        STORE(meter_lock,0);
        if (p.session!=session || p.epoch!=epoch || tick-p.tick>CAPTURE_INTERVAL_MS || !p.center) return;
        u32 lo=WORD(MEAS+0x6cu),hi=WORD(MEAS+0x70u);
        if (area==Z72_SUBJECT_AF_WIDE && (w.lo!=lo || w.hi!=hi)) return;
        if ((hi&65535u)>FULL_WIDTH || (hi>>16)>FULL_HEIGHT) return;
        w=(struct meter_window){p.center,p.size,lo,hi,p.center};
        eye=p.eye;
    }
    /* The two timing buckets and motion models are single vs continuous.
     * Keep full-time and movie observations distinct in the lower key bits. */
    *timed_focus=focus==Z72_AF_SINGLE ? 1u : 2u;
    u32 mode=(*timed_focus<<12)|((focus==Z72_AF_FULL_TIME)<<11)|(subject<<8)|(choice<<4)|(bank<<3)|area;
    struct meter_key key={epoch,mode,
                          w.parent,w.size,w.center,tick,WORD(LENS_POSITION),frame,session};
    u32 occluded_frames=0;
    int visual=kind ? meter_visual(&key,&occluded_frames) : 0;
    stage->ready=meter_us();
    struct meter_cell cells[9];
    unsigned n=0;
    if (eye) {
        struct meter_window point={eye,w.size,w.lo,w.hi,w.parent};
        n=meter_cells(table,count,grid,point,1,cells,stage);
        int exact=0;
        for (unsigned i=0;i<n;++i) if (!cells[i].distance) exact=1;
        if (!exact) n=0;
    }
    if (!n) n=meter_cells(table,count,grid,w,choice>=2u,cells,stage);
    stage->scanned=meter_us();
    stage->count=n;
    if (!n) return;
    /* No alternative and no pair to seed a prediction. Keep Nikon's
     * already selected sample, including its merged defocus. */
    if (n==1u && cells[0].rank==old) {
        meter_last.key.frame=0;
        return;
    }
    /* Use the same signed defocus tolerance as Nikon's 0x1025a71e. */
    u32 params=WORD(AF_GLOBAL+0x24u);
    u32 band=params ? WORD(params+0x28u) : 0;
    if ((int)band<=0) return;
    u32 rank=meter_choose(table,cells,n,old,band,&key,visual,occluded_frames);
    if (rank==old || session!=LOAD(meter_session) || frame!=WORD(FRAME) ||
        epoch!=LOAD(generation) || bank!=z72_af_bank() || key.lens!=WORD(LENS_POSITION) ||
        (area==Z72_SUBJECT_AF_WIDE && (w.lo!=WORD(WIDE_RECT) || w.hi!=WORD(WIDE_RECT+4u)))) return;
    /* Same fields as 0x1025a898. Keep the sample, signed defocus and
     * downstream raw-table index together. Never change stream or driver. */
    u32 cell=CANDIDATE_A+16u*rank;
    WORD(MEAS+0x50u)=WORD(cell);
    WORD(MEAS+0x54u)=WORD(cell+4u);
    HALF(MEAS+0x60u)=(uint16_t)rank;
}

__attribute__((naked,aligned(4)))
static u32 meter_select_native(u32 block,u32 extra,u32 measurement)
{
    __asm__ volatile(".inst.w 0xe92d4ff0\n ldr.w pc,[pc,#0]\n .word 0x1025ebe1");
}

static u32 meter_select_hook(u32 block,u32 extra,u32 measurement)
{
    u32 session=LOAD(meter_session);
    if (!(session&1u) || measurement!=MEAS)
        return meter_select_native(block,extra,measurement);
    u32 owner=WORD(FRAME_OWNERS),frame=WORD(FRAME);
    u32 start=meter_us();
    u32 result=meter_select_native(block,extra,measurement);
    u32 selected=meter_us();
    if (!result && owner && owner==WORD(FRAME_OWNERS) && frame==WORD(FRAME) && WORD(owner)==frame) {
        u32 table=WORD(block+8u),focus=0;
        struct meter_stages stage={0};
        if (table && table==WORD(AF_GLOBAL+0x10u)) meter_select(table,frame,session,&focus,&stage);
        if (focus) {
            u32 stop=meter_us();
            meter_phase_time(focus,start,selected,stop,&stage);
        }
    }
    return result;
}

/* All native face and animal association jobs reach this call. The packet
 * carries job+0x1c4 only when the native job has a face candidate table. */
static void meter_associate(u32 packet)
{
    u32 candidates=WORD(packet+0x24u);
    if (candidates && z72_subject_af_meter_enabled()) meter_capture(candidates-0x1c4u);
    NATIVE(0x102ece73u,void,u32)(packet);
}

void z72_subject_af_meter_install(void)
{
    static const struct z72_inline_site association={
        .site=0x10271e96u,.original=0xffecf07au,.continuation=0xe92de7aeu,.island=0x100ffa10u
    };
    static const struct z72_inline_site phase={
        .site=0x1025ebdcu,.original=0x4ff0e92du,.continuation=0x4979460du,.island=0x100ffe58u
    };
    static enum z72_inline_result association_status,phase_status;
    if (z72_host_detect()!=Z72_HOST_R5) return;
    if (association_status==Z72_INLINE_BUSY)
        association_status=z72_inline_call_install(&association,(u32)meter_associate);
    if (association_status==Z72_INLINE_READY && phase_status==Z72_INLINE_BUSY)
        phase_status=z72_inline_entry_install(&phase,(u32)meter_select_hook);
}
