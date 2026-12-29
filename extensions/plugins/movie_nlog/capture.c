/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "movie_options.h"
#include "movie_capture.h"
#include "photo_capture_state.h"
#include "value_images.h"
#include "value_pictures.h"
#include "raw_input.h"
#include "f2_menu.h"
#include "native_task.h"
#include "inline_call.h"
#include "completion.h"
#include "diagnostics.h"
#include "extension_settings.h"
#include "card_slots.h"
#include "movie_raster.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define HALF(a) (*(volatile unsigned short *)(a))
#define BYTE(a) (*(volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    GRAPH=0xb238ba40u, NODES=0xb2bdaaa0u, CONFIG=0xb2363634u,
    SIDE=CONFIG+0x3f8u, BODY=CONFIG+0x258u, OUTPUT=0xb2bda630u, WRITER=0xb2bda3f8u,
    BASE=0xdbb1d000u, HD_GAP=0x33b900u, UHD_GAP=0xc70e00u, MAX_SLOTS=6,
    HD_TASK=0x1du, UHD_TASK=0x1fu, HD_DONE_SLOT=0xb2bcf490u,
    WIDTH=1920, HEIGHT=1080, PITCH=2880, PLANE=PITCH*HEIGHT,
    JOBS=4, BUFFERS=4, FILE_MISSING=0x043a0084u
};
_Static_assert(PITCH*1088u<=HD_GAP && PITCH*1088u<=UHD_GAP,"Graph 6 side plane geometry");

/* The native menu decides the task. Keep its pool geometry fixed from
 * ISP setup through the final encoder read and the graph stop ack. */
struct capture_layout {
    u32 task,size,profile,source_base,gap,slots;
};
static const struct capture_layout hd={HD_TASK,1,4,0xdec7fc00u,HD_GAP,MAX_SLOTS};
static const struct capture_layout uhd={UHD_TASK,2,5,0xe3e95c00u,UHD_GAP,5};
static const struct capture_layout *layout=&uhd;

static const struct capture_layout *for_task(u32 task)
{
    if (task==HD_TASK) return &hd;
    if (task==UHD_TASK) return &uhd;
    return 0;
}

enum stage { IDLE, WARM, PACK, EXPOSE, DRAIN, RESTORE, READY };
enum session { OFF, OPENING, RUNNING, FLUSH };
enum reason { USER=1, MODE, LAYOUT, BANKS, PACKING, NO_WAIT, CHANGED, RESTART, RANGE,
              CURVES, BACKLOG, ENCODER, TIMEOUT, OVERSIZE, IO_ERROR, STALLED, DMA_BUSY, DMA_ERROR, OLD_PREVIEW };
struct sample { u32 request,tick,y,uv,luma,chroma; };
static u32 source_size;

static struct sample pending,jobs[JOBS];
static u32 baseline[MAX_SLOTS][2];
static u32 submitted[MAX_SLOTS],completed[MAX_SLOTS];
static u32 stage,updates,previous,active,installed,wait_count,seen_count;
static u32 range_active,source_pitch,stable,table_match;
static u32 session,stop_reason,issued,taken,produced,consumed,last_activity;

static u32 load(const u32 *p) { return __atomic_load_n(p,__ATOMIC_ACQUIRE); }
static void publish(u32 *p,u32 v) { __atomic_store_n(p,v,__ATOMIC_RELEASE); }

static int mapped(u32 addr,u32 bytes,int cached)
{
    if (!addr || addr>0xffffffffu-bytes) return 0;
    for (u32 section=addr>>20;section<=(addr+bytes-1u)>>20;++section) {
        const u32 attr=WORD(0xb2b74000u+4u*section)^(section<<20);
        if (attr!=0x14422u && (!cached || attr!=0x14426u)) return 0;
    }
    return 1;
}

static u32 tick(void) { return CALL(0x1062e59du,u32,void)(); }
static void sleep_ms(u32 ms) { CALL(0x103dc539u,void,u32)(ms); }

static void stop_stream(u32 reason)
{
    u32 empty=0;
    __atomic_compare_exchange_n(&stop_reason,&empty,reason,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}

static int metadata(u32 addr,u32 bytes)
{
    return !(addr&3u) && addr>=0xb0000000u && addr<=0xc0000000u-bytes && mapped(addr,bytes,1);
}

static u32 preview(u32 work)
{
    if (!metadata(work,0x148u) || WORD(0xb26b38c8u)) return 0;
    const struct capture_layout *mode=for_task(BYTE(work+0xdu));
    if (!mode || (load(&range_active) && mode!=layout)) return 0;
    const u32 c=WORD(work+0x144u);
    if (!metadata(c,0x2ce6u) || BYTE(c)!=1u || BYTE(c+1u) || WORD(c+0xacu)!=1u ||
        BYTE(c+0x4d5u)!=mode->size || BYTE(c+0x4d6u)!=5u || BYTE(c+0x2ce5u)!=1u ||
        BYTE(c+0x46cu)!=1u || BYTE(c+0x46eu) || BYTE(c+0x46fu) || BYTE(c+0x471u)) return 0;
    if (mode==&hd && (BYTE(c+0x4d4u)!=4u || BYTE(c+0x2795u))) return 0;
    return c;
}

/* Let the first native ISP build select the curves. Keep the same mode
 * until Graph 6 stops, including drain and idle preview after READY.
 * Do not switch an already running stock graph into N-Log. */
static void calibrate(const u32 *args,u32 *out)
{
    CALL(0x102741e1u,void,const u32 *,u32 *)(args,out);
    if (!load(&nlog_done_enabled)) return;
    if (!load(&range_active) && (load(&stage)!=WARM || WORD(GRAPH+4u))) return;
    if (out[0]==0xb273abb8u && !BYTE(out[0]+0x7au) && preview(args[0])) {
        BYTE(out[0]+0x7au)=1;
    }
}

/* Observe the actual arguments before the ISP service consumes the six
 * tables. Its parameter block can be reused before Graph 6 completes. */
static void upload(u32 engine,u32 table)
{
    if (load(&nlog_done_enabled) && for_task(BYTE(0xb1864834u)) && !BYTE(engine+4u)) {
        if (table) {
            u32 present=0,matched=0;
            for (u32 i=0;i<6u;++i) {
                const u32 src=0x11c05b5eu+i*410u, dst=WORD(table+i*4u);
                if (!dst) continue;
                present|=1u<<i;
                u32 j=0;
                while (j<205u && HALF(dst+j*2u)==HALF(src+j*2u)) ++j;
                if (j==205u) matched|=1u<<i;
            }
            publish(&table_match,(load(&table_match)&~present)|matched);
        }
    }
    CALL(0x102e572bu,void,u32,u32)(engine,table);
}

enum { ISP=0xb2363294u, READER=0xb2bd9c98u, SOURCE_SPAN=0x1a82a00u };

/* C 1.70 Graph 9 sets these fields at 102BBAE4 and 102BBC04..102BBD6C.
 * Graph 6 shares its parameter storage with photo preview. Save only the
 * owned fields and put them back after the stock stop acknowledgement. */
enum { INPUT=0xb2bd9e68u, TRANSFER=0xb2bd9ef0u, LINE_BUFFER=0xb2bd9f90u,
       SCALE=0xb2bda148u, BODY_WRITER=WRITER+0xa0u, AUX_WRITER=WRITER+0x140u };
static const u32 limits[]={
    INPUT,SCALE,SCALE+0xa0u,SCALE+0x140u
};
static const u32 writers[]={TRANSFER,WRITER,BODY_WRITER,AUX_WRITER};
static struct {
    unsigned short limit[4][4];
    u32 maximum[4][2],shift[2],writer[4];
    unsigned char packing;
} original;

/* 102B8774 computes the Graph 6 input ring depth and both plane heights.
 * Keep both planes within the first 92 rows in packed FX HD to avoid
 * losing chroma on alternate bands. */
enum { RING=READER+0x40u, HD_ROWS=92 };
static u32 saved_rows;

static void set_rows(u32 rows)
{
    BYTE(RING+0x160u)=rows;
    HALF(RING+0x16cu)=rows;
    HALF(RING+0x178u)=rows;
    CALL(0x1034f9edu,void,u32,u32)(RING+0x160u,0x1au);
}

static int ring_matches(u32 rows)
{
    return BYTE(RING+0x160u)==rows && HALF(RING+0x16cu)==rows && HALF(RING+0x178u)==rows;
}

static void set_range(int enable)
{
    for (u32 i=0;i<4u;++i) {
        /* Graph 6 keeps bits 1 and 2 set alongside the 255 limits
         * at +74/+7C. Use the Graph 10 setting for packed input. */
        const u32 control=writers[i]+0x4cu, value=WORD(control);
        if (enable) {
            original.writer[i]=value;
            WORD(control)=value&~6u;
        } else if (!(value&6u)) {
            WORD(control)=value|(original.writer[i]&6u);
        }
        for (u32 j=0;j<4u;++j) {
            const u32 addr=limits[i]+0x44u+j*4u;
            if (enable) original.limit[i][j]=HALF(addr);
            else if (HALF(addr)!=4095u) continue;
            HALF(addr)=enable ? 4095u : original.limit[i][j];
        }
        for (u32 j=0;j<2u;++j) {
            const u32 addr=writers[i]+0x58u+j*8u;
            if (enable) original.maximum[i][j]=WORD(addr);
            else if (WORD(addr)!=4095u) continue;
            WORD(addr)=enable ? 4095u : original.maximum[i][j];
        }
    }
    /* The side writer keeps the whole sample. LCD and auxiliary output
     * take the same four-bit reduction as the native packed video graph. */
    for (u32 i=0;i<2u;++i) {
        const u32 addr=writers[i+2u]+0x68u, value=WORD(addr);
        if (enable) original.shift[i]=value&0xf0u;
        else if ((value&0xf0u)!=0x40u) continue;
        WORD(addr)=(value&~0xf0u)|(enable ? 0x40u : original.shift[i]);
    }
    if (enable) {
        if (layout==&hd && WORD(NODES+0x1cu)==RING && ring_matches(2u*HD_ROWS) &&
            HALF(RING+0x16au)==1408u && HALF(RING+0x176u)==1408u) {
            saved_rows=BYTE(RING+0x160u);
            set_rows(HD_ROWS);
        }
    } else if (saved_rows) {
        if (ring_matches(HD_ROWS)) set_rows(saved_rows);
        saved_rows=0;
    }
    if (enable) original.packing=BYTE(LINE_BUFFER+0x29u);
    if (enable || BYTE(LINE_BUFFER+0x29u)==1u)
        BYTE(LINE_BUFFER+0x29u)=enable ? 1u : original.packing;
    CALL(0x1034f9edu,void,u32,u32)(INPUT,AUX_WRITER+0xa0u-INPUT);
    publish(&range_active,enable);
}

static int graph_nodes(void)
{
    if (WORD(NODES+12u)!=READER || WORD(NODES+0x5cu)!=LINE_BUFFER) return 0;
    for (u32 i=0;i<4u;++i) {
        const u32 index=i ? 5u+i : 2u;
        const u32 writer_index=i ? 9u+i : 4u;
        if (WORD(NODES+16u*index+12u)!=limits[i] ||
            WORD(NODES+16u*writer_index+12u)!=writers[i]) return 0;
    }
    return 1;
}

/* The pool and work items remain stock. Only the ISP and Graph 6 copies
 * made by 1026405A, 10263DBA and 10268F70 are modified for N-Log. */
static int source_arena(const struct capture_layout *mode)
{
    const u32 handle=WORD(0xb26b4cd0u),index=handle&0xffffu;
    if (handle>>16!=0x1au || index>=10u) return 0;
    const u32 arena=WORD(0xb1e93ffcu+0x38u*0x1au+4u*(index+1u));
    return metadata(arena,20u) && WORD(arena)==handle && WORD(arena+4u)==mode->source_base &&
        WORD(arena+8u)==2u*SOURCE_SPAN && WORD(arena+12u)==SOURCE_SPAN && WORD(arena+16u)==2u;
}

static int side_arena(const struct capture_layout *mode)
{
    const u32 arena=WORD(0xb1e93ffcu+0x38u*0x1cu+4u);
    const u32 span=2u*mode->gap;
    return WORD(0xb26b4cd8u)==0x1c0000u && WORD(0xb2362608u)==0x102cc685u &&
        metadata(arena,20u) && WORD(arena)==0x1c0000u && WORD(arena+4u)==BASE &&
        WORD(arena+8u)==mode->slots*span && WORD(arena+12u)==span && WORD(arena+16u)==mode->slots;
}

/* C 1.70 builds the body and side lists separately. For the unconnected
 * HD side only, 5 -> 6 peeks at the head on every 24th step instead of
 * rotating it. Use the native 5 -> 5 list without editing the template. */
static __attribute__((used,noinline)) void side_cadence(u32 source,u32 target,u32 count,
                                                       u32 pool,u32 work)
{
    if (load(&nlog_done_enabled) && pool==0xb2362600u) {
        const u32 c=preview(work);
        if (c && BYTE(work+0xdu)==HD_TASK && source==5u && target==6u &&
            BYTE(c+0xd4u)==target && count==hd.slots &&
            side_arena(&hd) && WORD(0xb2bc8358u)==24u && WORD(0xb2bc835cu)==0x7fffffu &&
            WORD(0xb2bc8350u)==1u && WORD(0xb2bc8354u)==1u)
            target=source;
    }
    CALL(0x10265355u,void,u32,u32,u32,u32)(source,target,count,pool);
}

/* Both side-list calls in 1026563E keep the current work item in r4. */
static __attribute__((naked)) void side_cadence_call(void)
{
    __asm__ volatile("push {r4,lr}\n bl side_cadence\n pop {r4,pc}\n");
}

static int source_bank(const struct capture_layout *mode,u32 d,u32 size)
{
    const u32 y=WORD(d+0x2cu),w=size&0xffffu,h=size>>16,stock=(w+15u)&~15u;
    return (y==mode->source_base || y==mode->source_base+SOURCE_SPAN) && HALF(d+0x18u)==2u &&
        HALF(d+0x1au)==stock && HALF(d+0x1cu)==stock && WORD(d+0x30u)==y+stock*h &&
        HALF(d+0x1eu)==w && HALF(d+0x20u)==h && HALF(d+0x22u)==w && HALF(d+0x24u)==h;
}

static void set_bank(u32 d,u32 type,u32 pitch)
{
    HALF(d+0x18u)=type;
    HALF(d+0x1au)=pitch;
    HALF(d+0x1cu)=pitch;
    WORD(d+0x30u)=WORD(d+0x2cu)+pitch*HALF(d+0x20u);
}

static int prepare_writer(const struct capture_layout *mode,u32 first,u32 *pitch)
{
    if (WORD(ISP+4u)!=4u || BYTE(ISP+0x378u)!=1u || BYTE(ISP+0x384u)) return 0;
    const u32 work=WORD(ISP+0x37cu),capture=preview(work);
    if (!capture || BYTE(work+0xdu)!=mode->task || BYTE(0xb26b4c9cu)!=mode->profile ||
        !source_arena(mode) || !side_arena(mode)) return 0;
    if (BYTE(capture+0x1508u)!=1u) return 0;
    if (WORD(GRAPH+4u) || !graph_nodes()) return 0;
    const u32 w=HALF(first+0x1eu),h=HALF(first+0x20u);
    source_size=w|(h<<16);
    if (mode==&hd) {
        if (w!=1372u || h!=770u || WORD(ISP+0x370u)!=1u) return 0;
    } else if (!((w==2064u && h==1160u) || (w==1352u && h==760u) || (w==3810u && h==2142u))) return 0;
    *pitch=(w*3u/2u+15u)&~15u;
    const u32 bytes=2u*(*pitch)*h;
    if (bytes>SOURCE_SPAN || !mapped(mode->source_base,bytes,0) ||
        !mapped(mode->source_base+SOURCE_SPAN,bytes,0)) return 0;
    for (u32 i=0;i<4u;++i) {
        if (!source_bank(mode,first+0x68u*i,source_size)) return 0;
    }
    return 1;
}

/* 102BE8A0 consumes the format, pitch and both addresses together.
 * Do not widen any bank until all four pass the same startup checks. */
static void configure_writer(u32 config,u32 params)
{
    const u32 first=ISP+0x1acu;
    const struct capture_layout *mode=for_task(BYTE(0xb1864834u));
    if (config==ISP) publish(&source_pitch,0);
    if (!load(&nlog_done_enabled) || load(&stage)!=WARM || config!=ISP || !mode) {
        CALL(0x102be8a1u,void,u32,u32)(config,params);
        return;
    }
    u32 pitch=0;
    const u32 old_pitch=HALF(first+0x1au);
    const int ready=prepare_writer(mode,first,&pitch);
    if (ready) {
        for (u32 i=0;i<4u;++i) set_bank(first+0x68u*i,0x0201u,pitch);
        BYTE(config+0x384u)=2;
    }
    CALL(0x102be8a1u,void,u32,u32)(config,params);
    if (!ready) return;
    const u32 writer=WORD(params+0x24u);
    BYTE(config+0x384u)=0;
    if (BYTE(writer+0xcu)!=1u || HALF(writer+0x98u)!=pitch) {
        for (u32 i=0;i<4u;++i) set_bank(first+0x68u*i,2u,old_pitch);
        CALL(0x102be8a1u,void,u32,u32)(config,params);
        return;
    }
    layout=mode;
    publish(&source_pitch,pitch);
}

/* 102C05EE refreshes both address tables without reprogramming pitch.
 * Keep the bank geometry through drain, up to the stop ack. */
static u32 refresh_writer(u32 work,u32 count,u32 config)
{
    const u32 ok=CALL(0x1026405bu,u32,u32,u32,u32)(work,count,config);
    const u32 pitch=load(&source_pitch);
    if (!ok || !pitch || config!=ISP+4u || count!=4u || WORD(config)!=count ||
        BYTE(work+0xdu)!=layout->task || !WORD(ISP+0x1b0u)) return ok;
    for (u32 i=0;i<count;++i) {
        if (!source_bank(layout,ISP+0x1acu+i*0x68u,source_size)) return 0;
    }
    for (u32 i=0;i<count;++i) set_bank(ISP+0x1acu+i*0x68u,0x0201u,pitch);
    return ok;
}

static void build_graph(u32 config)
{
    if (load(&range_active) && !WORD(GRAPH+4u)) set_range(0);
    const u32 pitch=load(&source_pitch);
    const int selected=load(&nlog_done_enabled) && config==CONFIG && BYTE(0xb1864834u)==layout->task;
    const int packed=selected && pitch && !WORD(GRAPH+4u) &&
        WORD(GRAPH+0x88u)==NODES && BYTE(GRAPH+0x8cu)==18u &&
        source_bank(layout,config+0x18u,source_size);
    if (packed) set_bank(config+0x18u,0x0201u,pitch);
    CALL(0x102bbd8du,void,u32)(config);
    if (!packed) return;
    if (BYTE(READER+0x22u)==1u && WORD(READER)==pitch &&
        WORD(READER+0x14u)==pitch*(source_size>>16)) set_range(1);
}

static u32 wait_stop(u32 event,u32 mask,u32 result,u32 timeout)
{
    const int stopping=event==0xb1864850u && mask==0x1000u && load(&range_active);
    if (stopping && load(&session)!=OFF) stop_stream(USER);
    const u32 ok=CALL(0x10361193u,u32,u32,u32,u32,u32)(event,mask,result,timeout);
    if (ok==1u && event==0xb1864850u && mask==0x1000u && !WORD(GRAPH+4u)) {
        /* The native pool is reclaimed after this acknowledgement. Let
         * the encoder finish its last read, never wait for file I/O. */
        if (stopping) {
            const u32 start=tick();
            while (load(&session)==RUNNING && tick()-start<3300u) sleep_ms(1);
            updates=previous=stable=0;
            publish(&stage,WARM);
            publish(&table_match,0);
            publish(&wait_count,0);
        }
        publish(&source_pitch,0);
        if (load(&range_active)) set_range(0);
    }
    return ok;
}

static u32 slot(u32 y)
{
    for (u32 i=0;i<layout->slots;++i)
        if (y==BASE+i*2u*layout->gap) return i;
    return layout->slots;
}

static int descriptor(u32 d,u32 width,u32 height)
{
    return metadata(d,0x34u) && HALF(d+0x18u)==2u && HALF(d+0x1au)==width &&
        HALF(d+0x1cu)==width && HALF(d+0x22u)==width && HALF(d+0x24u)==height;
}

static int side_descriptor(u32 d)
{
    return descriptor(d,WIDTH,HEIGHT) && slot(WORD(d+0x2cu))<layout->slots &&
        WORD(d+0x30u)==WORD(d+0x2cu)+layout->gap;
}

static int bound(void)
{
    return BYTE(0xb1864834u)==layout->task && WORD(GRAPH+4u) &&
        WORD(GRAPH+0x88u)==NODES && BYTE(GRAPH+0x8cu)==18u &&
        BYTE(NODES+0xe2u)==0x14u && WORD(NODES+0xecu)==OUTPUT &&
        BYTE(NODES+0xa2u)==0x10u && BYTE(NODES+0xa7u)==0x14u && WORD(NODES+0xacu)==WRITER;
}

static u32 check_output(int high,int enabled)
{
    if (!bound() || BYTE(0xb26b4c9cu)!=layout->profile || !side_arena(layout) ||
        !side_descriptor(SIDE) || !descriptor(BODY,1024u,576u) ||
        WORD(CONFIG+4u)!=1u || WORD(CONFIG+0x7f0u)!=1u || WORD(CONFIG+0x7f4u) ||
        WORD(0xb23ccd94u)!=1u) return LAYOUT;
    const u32 port=BYTE(NODES+0xe1u), writer=BYTE(NODES+0xa1u);
    if (port>=16u || writer<0x31u || writer>0x38u || (WORD(WRITER+12u)&15u)!=port ||
        WORD(WRITER+0x90u)!=1u || WORD(WORD(0x1078a2a0u+8u*writer)+0x10u)!=WRITER) return LAYOUT;
    const u32 regs=0x20100400u+port*64u, table=GRAPH+0x94u+4u*port;
    const u32 flags=WORD(WRITER+0x1cu);
    const u32 pitch=high ? PITCH : WIDTH;
    if ((flags&0x300u)!=(enabled ? 0u : 0x200u) || BYTE(OUTPUT+0x22u)!=(u32)high ||
        (WORD(regs)&0x70f00u)!=(high ? 0x10000u : 0x200u) ||
        (WORD(regs+0x10u)&0x1ffffu)!=pitch || (WORD(regs+0x14u)&0x1ffffu)!=pitch ||
        WORD(regs+0x20u)!=(WIDTH|(HEIGHT<<16)) || WORD(regs+0x24u) ||
        WORD(regs+0x28u)!=layout->gap || WORD(OUTPUT+0x14u)!=layout->gap) return PACKING;
    if (!WORD(table+0x100u)) return BANKS;
    for (u32 i=0;i<4u;++i) {
        const u32 offset=i*64u+port*4u;
        if (slot(WORD(table+i*64u))>=layout->slots || slot(WORD(0x20102200u+offset))>=layout->slots ||
            slot(WORD(0x20102300u+offset))>=layout->slots) return BANKS;
    }
    return 0;
}

static u32 row_signature(u32 p)
{
    return (WORD(p)*16777619u^WORD(p+PITCH/2u))*16777619u^WORD(p+PITCH-4u);
}

static u32 signature(u32 p)
{
    u32 hash=2166136261u;
    for (u32 i=0;i<HEIGHT;i+=31u) hash=(hash^row_signature(p+i*PITCH))*16777619u;
    return hash^row_signature(p+PLANE-PITCH);
}

/* The completion worker is the only publisher. A successful wait alone
 * does not prove that the address bank has already switched. */
static void observe(u32 work,u32 observed,u32 expected,u32 result)
{
    if (result!=1u || (observed&0x80000000u) || !(expected&1u) ||
        (observed&expected)!=expected || !bound()) return;
    const u32 c=preview(work);
    if (!c) return;
    __atomic_add_fetch(&wait_count,1u,__ATOMIC_RELEASE);
    if (load(&stage)!=EXPOSE || load(&session)!=RUNNING || load(&stop_reason) ||
        (WORD(WRITER+0x1cu)&0x300u) || BYTE(OUTPUT+0x22u)!=1u || WORD(WRITER+0x90u)!=1u) return;
    const u32 d=WORD(work+0xa0u);
    if (!side_descriptor(d)) return;
    const u32 y=WORD(d+0x2cu),uv=WORD(d+0x30u),index=slot(y),now=tick();
    if (index>=layout->slots || uv!=y+layout->gap) { stop_stream(CHANGED); return; }
    publish(&last_activity,now);
    /* The first reported slot still contains the previous preview. */
    if (seen_count++<2u) return;
    if (BYTE(c+0x1508u)!=1u || load(&table_match)!=63u) { stop_stream(CURVES); return; }
    const u32 seq=WORD(work+8u);
    /* Keep the physical slot and timestamp of N until N+1 has completed
     * on a different slot. Never keep a pointer to the native work item. */
    publish(&completed[index],seq);
    if (seen_count>3u) {
        if (seq!=pending.request+1u) { stop_stream(RESTART); return; }
        if (y==pending.y) {
            stop_stream(CHANGED);
            return;
        }
        const u32 n=load(&issued);
        if (n-load(&taken)>=JOBS) { stop_stream(BACKLOG); return; }
        jobs[n%JOBS]=pending;
        publish(&issued,n+1u);
    }
    pending=(struct sample){seq,now,y,uv,signature(y),signature(uv)};
}

static void on_wait(u32 work,u32 observed,u32 expected,u32 result)
{
    __atomic_fetch_add(&active,1u,__ATOMIC_ACQ_REL);
    if (load(&nlog_done_enabled)) observe(work,observed,expected,result);
    __atomic_fetch_sub(&active,1u,__ATOMIC_RELEASE);
}

static void next_stage(u32 value)
{
    updates=0;
    publish(&stage,value);
}

static void native_update(u32 graph,u32 config)
{
    CALL(0x102bdc21u,void,u32,u32)(graph,config);
}

static void high_update(int enable)
{
    HALF(SIDE+0x18u)=0x0201u;
    HALF(SIDE+0x1au)=PITCH;
    HALF(SIDE+0x1cu)=PITCH;
    BYTE(OUTPUT+0x22u)=1;
    WORD(CONFIG+0x7f4u)=enable;
    native_update(6u,CONFIG);
    WORD(CONFIG+0x7f4u)=0;
    HALF(SIDE+0x18u)=2;
    HALF(SIDE+0x1au)=WIDTH;
    HALF(SIDE+0x1cu)=WIDTH;
}

/* The submit worker owns phase changes. Gate and format transitions are
 * separated by native updates, including on the way back to normal. */
static void process(u32 work)
{
    const u32 phase=load(&stage);
    ++updates;
    const int high=phase==PACK || phase==EXPOSE || phase==DRAIN;
    u32 reason=preview(work) ? 0u : MODE;
    if (!reason) {
        if (WORD(work+8u)!=previous+1u) {
            if (phase!=WARM) reason=RESTART;
            stable=0;
        }
        previous=WORD(work+8u);
    }
    if (!reason) reason=check_output(high,phase==EXPOSE);
    if (!reason && !load(&range_active)) reason=RANGE;
    if (phase==WARM) {
        if (reason) stable=0;
        if (load(&session)!=RUNNING) {
            updates=0;
            if (!reason && stable<24u) ++stable;
            native_update(6u,CONFIG);
            return;
        }
        if (load(&stop_reason) || reason || ++stable<24u || load(&wait_count)<8u) {
            if (load(&stop_reason)) next_stage(READY);
            else if (updates>=100u) stop_stream(reason ? reason : NO_WAIT);
            native_update(6u,CONFIG);
            return;
        }
        for (u32 i=0;i<layout->slots;++i) {
            const u32 y=BASE+i*2u*layout->gap;
            if (!mapped(y,PLANE,0) || !mapped(y+layout->gap,PLANE,0)) {
                stop_stream(LAYOUT);
                next_stage(READY);
                native_update(6u,CONFIG);
                return;
            }
        }
        next_stage(PACK);
        high_update(0);
        return;
    }
    if (reason) {
        stop_stream(reason);
        if (high && bound() && BYTE(OUTPUT+0x22u)==1u) {
            if (phase==EXPOSE && !WORD(CONFIG+0x7f4u) && side_descriptor(SIDE)) {
                high_update(0);
                next_stage(DRAIN);
                return;
            }
            BYTE(OUTPUT+0x22u)=0;
        }
        next_stage(READY);
        native_update(6u,CONFIG);
        return;
    }
    if (phase==PACK) {
        const u32 i=updates-1u,y=BASE+i*2u*layout->gap;
        baseline[i][0]=signature(y);
        baseline[i][1]=signature(y+layout->gap);
        if (load(&stop_reason)) next_stage(DRAIN);
        else if (updates==layout->slots) {
            publish(&last_activity,tick());
            next_stage(EXPOSE);
        }
        high_update(load(&stage)==EXPOSE);
    } else if (phase==EXPOSE) {
        if (load(&stop_reason)) next_stage(DRAIN);
        high_update(load(&stage)==EXPOSE);
    } else if (phase==DRAIN && updates<layout->slots) {
        high_update(0);
    } else {
        if (phase==DRAIN) {
            BYTE(OUTPUT+0x22u)=0;
            next_stage(RESTORE);
        } else next_stage(READY);
        native_update(6u,CONFIG);
    }
}

static __attribute__((used,noinline)) void submit(u32 graph,u32 config,u32 work)
{
    if (graph!=6u || config!=CONFIG || !load(&nlog_done_enabled)) {
        native_update(graph,config);
        return;
    }
    __atomic_fetch_add(&active,1u,__ATOMIC_ACQ_REL);
    const u32 phase=load(&stage),pitch=load(&source_pitch);
    /* 10268F70 copies work+0xA0 into SIDE. This submission can lead or
     * lag the completion worker and is not a hardware frame counter. */
    if (phase==EXPOSE && metadata(work,12u)) {
        const u32 index=slot(WORD(SIDE+0x2cu));
        if (index<layout->slots) publish(&submitted[index],WORD(work+8u));
    }
    if (pitch && load(&range_active) && source_bank(layout,config+0x18u,source_size))
        set_bank(config+0x18u,0x0201u,pitch);
    if (phase==READY && load(&session)==OFF) next_stage(WARM);
    if (load(&nlog_done_enabled) && load(&stage)>=WARM && load(&stage)<=RESTORE) process(work);
    else native_update(graph,config);
    __atomic_fetch_sub(&active,1u,__ATOMIC_RELEASE);
}

static __attribute__((naked)) void update_call(void)
{
    __asm__ volatile("mov r2, r6\n b submit\n");
}

static int recording_live(void)
{
    return load(&session)==RUNNING && !load(&stop_reason) && load(&consumed);
}

/* Both C 1.70 snapshot decisions use 1055DAD8. Substitute only the
 * recording test, leaving the native red REC setting and exclusions intact.
 * The GUI still selects, paints and retires its own frame on each output. */
static u32 red_rec_frame(void)
{
    const u32 view=0xb202be70u;
    if (!recording_live() || WORD(0xb25519b8u)!=1u || z72_photo_powering_off())
        return CALL(0x1055dad9u,u32,void)();
    return BYTE(view+0x31au)==1u && BYTE(view+0x19du)==1u && !WORD(view+0x1a8u);
}

static const struct {
    struct z72_inline_site site;
    u32 target;
} hooks[]={
    {{0x10274550u,0xfe46f7ffu,0x46294632u,0x100ff810u},(u32)calibrate},
    {{0x1026916au,0xfd59f054u,0xb1206d68u,0x100ff818u},(u32)update_call},
    {{0x102e4cb0u,0xfd3bf000u,0xb18e6e2eu,0x100ff820u},(u32)upload},
    {{0x102c0b3au,0xfeb1f7fdu,0x46284621u,0x100ff828u},(u32)configure_writer},
    {{0x1026506eu,0xf890f0fcu,0x48f74606u,0x100ff830u},(u32)wait_stop},
    {{0x102bc24cu,0xfd9ef7ffu,0x221449d3u,0x100ff838u},(u32)build_graph},
    {{0x10268d1cu,0xf99df7fbu,0xf898b1e8u,0x100ff840u},(u32)refresh_writer},
    {{0x10265768u,0xfdf4f7ffu,0x30504854u,0x100ff848u},(u32)side_cadence_call},
    {{0x1026592cu,0xfd12f7ffu,0xf0fb48f2u,0x100ff850u},(u32)side_cadence_call},
    {{0x105534eau,0xfaf5f00au,0x2401b900u,0x100ff858u},(u32)red_rec_frame},
    {{0x105534feu,0xfaebf00au,0x031bf886u,0x100ff860u},(u32)red_rec_frame}
};

static int uninstall(void)
{
    if (load(&source_pitch) || load(&range_active)) {
        if (WORD(GRAPH+4u) || WORD(0xb26b38c8u) || for_task(BYTE(0xb1864834u))) return 0;
        publish(&source_pitch,0);
        if (load(&range_active)) set_range(0);
    }
    publish(&nlog_done_enabled,0);
    z72_movie_hook_replace(HD_DONE_SLOT,(u32)nlog_done_dispatch,NLOG_DONE_NATIVE);
    z72_movie_hook_replace(NLOG_DONE_SLOT,(u32)nlog_done_dispatch,NLOG_DONE_NATIVE);
    while (installed) {
        const u32 i=installed-1u;
        if (z72_inline_call_restore(&hooks[i].site,hooks[i].target)!=Z72_INLINE_READY) break;
        --installed;
    }
    return !installed && !load(&active);
}

static int install(void)
{
    if (!nlog_completion_watch_prepare(on_wait) ||
        !z72_movie_hook_replace(NLOG_DONE_SLOT,NLOG_DONE_NATIVE,(u32)nlog_done_dispatch)) return 0;
    if (!z72_movie_hook_replace(HD_DONE_SLOT,NLOG_DONE_NATIVE,(u32)nlog_done_dispatch)) {
        z72_movie_hook_replace(NLOG_DONE_SLOT,(u32)nlog_done_dispatch,NLOG_DONE_NATIVE);
        return 0;
    }
    for (u32 i=0;i<sizeof(hooks)/sizeof(*hooks);++i) {
        if (z72_inline_call_install(&hooks[i].site,hooks[i].target)!=Z72_INLINE_READY) {
            uninstall();
            return 0;
        }
        ++installed;
    }
    return 1;
}

static u32 file_status(const char *name)
{
    u32 file[10]={0};
    CALL(0x104d3c01u,void,u32 *,const char *)(file,name);
    const u32 result=CALL(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
    if (result==Z72_STORAGE_OK && CALL(0x104d3c91u,u32,u32 *)(file)!=Z72_STORAGE_OK) return 1;
    return result;
}

#include "lossless.h"
#include "record.h"
#include "controls.h"
