/* SPDX-License-Identifier: MIT */
#include "work_buffer.h"

/* The native dispatcher writes three counters starting at descriptor +0x60. */
#define Z72_NEF_DESCRIPTOR(capacity) { \
    [0]=0x20001, [1]=WIDTH, [2]=HEIGHT, [4]=0x11, [5]=0x200, \
    [6]=0x119b59ac, [7]=0x119b5a9c, [8]=(capacity), \
    [13]=10, [14]=0xab, [17]=PITCH, [19]=PITCH, [20]=0x05040017 \
}

struct z72_nef_request {
    u32 links[3];
    void (*callback)(u32,u32);
    u32 opcode,*desc,context;
};

/* C 1.70 RAW recorder queue and lock. Both streams have their own hardware
 * limit. UV begins on a fresh cache line after the Y payload. */
enum {
    NEF_LOCK=0xb1809648u, NEF_QUEUE=0xb1d52d34u, NEF_DONE=0x42192c02u,
    NEF_ERROR=0x42192c12u, GUARD=256, PIXELS=WIDTH*HEIGHT,
    LIMIT=3u<<20, ALIGNMENT=4096, SPACE=2u*LIMIT+ALIGNMENT, SOURCE_MS=100, NLC_FPS=25
};
struct packet {
    u32 magic,span,sequence,time,width,height,fps_num,fps_den;
    u32 y_bytes,uv_bytes,uv_offset,y_ms,uv_ms,age,luma,chroma;
};
_Static_assert(sizeof(struct packet)==64,"NLC8 packet header");
_Static_assert(2u*PLANE<=SPACE && !(PLANE&63u),"aligned private frame");
/* The card task owns a separate aligned page after both DMA input planes. */
enum { PCM_OFFSET=(2u*PLANE+ALIGNMENT-1u)&~(ALIGNMENT-1u), PCM_PAGE=24u*ALIGNMENT };
static struct z72_buffer frame,packets[BUFFERS];
static u32 nef_desc[27]=Z72_NEF_DESCRIPTOR(LIMIT);
static u32 encoder_pending,terminal,finished;

static void encoded(u32 code,u32 context)
{
    (void)context;
    if (code==NEF_DONE || code==NEF_ERROR) {
        finished=tick();
        publish(&terminal,code);
    }
}

static struct z72_nef_request request={{0},encoded,0x42192c42u,nef_desc,0};

static void cache_blocks(u32 address,u32 size,int clean)
{
    while (size) {
        const u32 block=size<0x20000u ? size : 0x20000u;
        CALL(clean ? 0x1034f9edu : 0x1034fa29u,void,u32,u32)(address,block);
        size-=block;
        address+=block;
    }
}

static void release_buffers(void)
{
    if (encoder_pending) return;
    z72_buffer_release(&frame);
    for (u32 i=0;i<BUFFERS;++i) z72_buffer_release(&packets[i]);
}

/* Each block stays contiguous, but the queue may span all three pools. */
static int acquire_block(struct z72_buffer *block,u32 bytes)
{
    if (!z72_buffer_acquire_local(block,bytes,ALIGNMENT,0)) {
        for (u32 pool=0;pool<2u;++pool) {
            if (!z72_buffer_acquire_native(block,bytes,ALIGNMENT,pool,2u<<20)) continue;
            if (mapped((u32)block->data,bytes,1)) break;
            z72_buffer_release(block);
        }
        if (!block->data) return 0;
    }
    cache_blocks((u32)block->data,bytes,1);
    cache_blocks((u32)block->data,bytes,0);
    return 1;
}

static u32 allocate_buffers(void)
{
    if (!acquire_block(&frame,PCM_OFFSET+PCM_PAGE)) return 0;
    u32 count=0;
    while (count<BUFFERS && acquire_block(&packets[count],SPACE)) ++count;
    return count;
}

/* The two C 1.70 raster queues used by Open Gate have distinct locks
 * and terminal codes. Both messages and the event belong to this recorder. */
enum { SECOND_QUEUE=0xb1d53284u, SECOND_LOCK=RASTER_MODE+0x14u };
static __typeof__(raster) second;

static void second_complete(u32 code,u32 context)
{
    (void)context;
    if (code==0x42190c01u || code==0x42190c08u)
        CALL(0x103610cdu,void,u32 *,u32)(&raster_event,code==0x42190c01u ? 4u : 8u);
}

static __typeof__(raster_message) second_message={{0},second_complete,0x42190c01u,&second,0};

static void start_plane(int alternate,u32 src,u32 dst)
{
    __typeof__(raster) *rect=alternate ? &second : &raster;
    rect->format=1;
    rect->src_pitch=rect->dst_pitch=rect->width=PITCH;
    rect->rows=HEIGHT;
    rect->source=src;
    rect->dest=dst;
    CALL(0x103610d3u,void,u32 *,u32)(&raster_event,alternate ? 12u : 3u);
    if (alternate) CALL(0x10389f75u,void,void *)(&second_message);
    else CALL(0x10389f7du,void,void *)(&raster_message);
}

static u32 wait_planes(u32 pending,u32 start)
{
    u32 result=0;
    /* Either queue can finish first. Retire both even on a failed plane. */
    while (pending) {
        const u32 elapsed=tick()-start,timeout=elapsed<3000u ? 3000u-elapsed : 0;
        u32 events=0;
        if (pending==3u) events=raster_wait(timeout);
        else if (!CALL(0x10361117u,int,u32 *,u32,u32 *,u32)(&raster_event,pending,&events,timeout))
            events=0;
        events&=pending;
        if (!events) {
            encoder_pending=1; /* Keep descriptors and DMA destination until power-off. */
            return TIMEOUT;
        }
        if (events&10u) result=DMA_ERROR;
        if (events&3u) pending&=~3u;
        if (events&12u) pending&=~12u;
    }
    return result;
}

static u32 copy_planes(const struct sample *s,u32 dst,u32 start)
{
    if (!raster_ready()) return DMA_BUSY;
    if (BYTE(RASTER_MODE)==1u) {
        if ((int)WORD(RASTER_GATE)<=0 || !CALL(0x10360f2fu,int,u32,u32)(RASTER_GATE,1u))
            return DMA_BUSY;
        CALL(0x10360f13u,void,u32)(RASTER_GATE);
    }
    const int primary=CALL(0x10360f2fu,int,u32,u32)(RASTER_LOCK,1u);
    const int alternate=(int)WORD(SECOND_QUEUE+0x20u)>0 && WORD(RASTER_MODE+8u) &&
        (int)WORD(SECOND_LOCK)>0 && CALL(0x10360f2fu,int,u32,u32)(SECOND_LOCK,0u);
    if (!primary && !alternate) return DMA_BUSY;
    start_plane(!primary,s->y,dst);
    u32 result;
    if (primary && alternate) {
        start_plane(1,s->uv,dst+PLANE);
        result=wait_planes(15u,start);
    } else {
        const u32 mask=primary ? 3u : 12u;
        result=wait_planes(mask,start);
        if (!result) result=load(&stop_reason);
        if (!result) {
            start_plane(!primary,s->uv,dst+PLANE);
            result=wait_planes(mask,start);
        }
    }
    if (alternate) CALL(0x10360f13u,void,u32)(SECOND_LOCK);
    if (primary) CALL(0x10360f13u,void,u32)(RASTER_LOCK);
    return result;
}

static u32 copy_frame(struct sample *s)
{
    const u32 start=tick(),dst=(u32)frame.data;
    const u32 index=slot(s->y);
    if (!load(&range_active) || !bound() || start-s->tick>=SOURCE_MS ||
        index>=layout->slots || s->uv!=s->y+layout->gap) {
        return CHANGED;
    }
    /* The first wait can precede the final pixels. Establish the copy
     * reference only after a distinct successor, then never rebase it. */
    const u32 submitted_before=load(&submitted[index]);
    if (load(&completed[index])!=s->request) return CHANGED;
    const u32 y=signature(s->y),uv=signature(s->uv);
    if (y==uv) return CHANGED;
    if (y==baseline[index][0] && uv==baseline[index][1]) return OLD_PREVIEW;
    if (y!=s->luma || uv!=s->chroma) {
        /* A newer submission and changed pixels together are ambiguous. */
        if ((int)(submitted_before-s->request)>0) {
            return CHANGED;
        }
        s->luma=y;
        s->chroma=uv;
    }
    const u32 result=copy_planes(s,dst,start);
    if (result) return result;
    const u32 after_y=signature(s->y),after_uv=signature(s->uv);
    const u32 submitted_after=load(&submitted[index]);
    if (load(&completed[index])!=s->request || submitted_after!=submitted_before ||
        tick()-s->tick>=SOURCE_MS || after_y!=y || after_uv!=uv) return CHANGED;
    /* Invalidate only CPU sample lines. Both DMA engines use physical memory. */
    for (u32 i=0;i<2u;++i) {
        const u32 base=dst+i*PLANE;
        for (u32 j=0;j<HEIGHT;j+=31u)
            CALL(0x1034fa29u,void,u32,u32)(base+j*PITCH,PITCH);
        CALL(0x1034fa29u,void,u32,u32)(base+PLANE-PITCH,PITCH);
        if (signature(base)!=(i ? s->chroma : s->luma)) {
            return CHANGED;
        }
    }
    return 0;
}

static u32 encode_plane(u32 plane,u32 dst,u32 *bytes,u32 *ms)
{
    if ((int)WORD(NEF_QUEUE+0x20u)<=0 || (int)WORD(NEF_LOCK)<=0 || !WORD(0xb1809638u))
        return ENCODER;
    for (u32 i=0;i<GUARD;i+=4) WORD(dst+LIMIT+i)=0x5ac39867u;
    cache_blocks(dst+LIMIT,GUARD,1);
    if (!CALL(0x10360f2fu,int,u32,u32)(NEF_LOCK,1u)) return ENCODER;
    nef_desc[16]=(u32)frame.data+plane*PLANE;
    nef_desc[18]=dst;
    for (u32 i=22;i<27;++i) nef_desc[i]=0;
    publish(&terminal,0);
    const u32 start=tick();
    CALL(0x103b57bdu,void,void *)(&request);
    u32 result;
    while (!(result=load(&terminal)) && tick()-start<3200u) sleep_ms(1);
    CALL(0x10360f13u,void,u32)(NEF_LOCK);
    if (!result) {
        encoder_pending=1;
        return TIMEOUT;
    }
    *ms=finished-start;
    const u32 status=nef_desc[23];
    cache_blocks(dst+LIMIT,GUARD,0);
    for (u32 i=0;i<GUARD;i+=4)
        if (WORD(dst+LIMIT+i)!=0x5ac39867u) return OVERSIZE;
    if (result==NEF_ERROR && status==1u) return OVERSIZE;
    if (result!=NEF_DONE || status || nef_desc[26]!=PIXELS ||
        nef_desc[25]<PIXELS/4u || nef_desc[25]>LIMIT) return ENCODER;
    *bytes=nef_desc[25];
    return 0;
}

/* Avoid writing a stale cache line over the tail of the preceding DMA. */
static void pad(u32 start,u32 end)
{
    if (start==end) return;
    const u32 line=start&~63u;
    cache_blocks(line,end-line,0);
    for (u32 p=start;p<end;++p) BYTE(p)=0;
    cache_blocks(line,end-line,1);
    cache_blocks(line,end-line,0);
}

static u32 encode_frame(struct sample *s,struct packet *p)
{
    const u32 base=(u32)p;
    u32 error=copy_frame(s);
    if (error || load(&stop_reason)) return error ? error : load(&stop_reason);
    error=encode_plane(0,base+64u,&p->y_bytes,&p->y_ms);
    if (error) return error;
    p->uv_offset=(64u+p->y_bytes+63u)&~63u;
    pad(base+64u+p->y_bytes,base+p->uv_offset);
    error=encode_plane(1,base+p->uv_offset,&p->uv_bytes,&p->uv_ms);
    if (error) return error;
    const u32 used=p->uv_offset+p->uv_bytes;
    p->span=(used+ALIGNMENT-1u)&~(ALIGNMENT-1u);
    pad(base+used,base+p->span);
    p->magic=0x38434c4eu; /* NLC8 */
    p->sequence=s->request;
    p->time=s->tick;
    p->width=WIDTH;
    p->height=HEIGHT;
    p->fps_num=NLC_FPS;
    p->fps_den=1;
    p->luma=s->luma;
    p->chroma=s->chroma;
    const u32 now=tick();
    p->age=now-s->tick;
    cache_blocks(base,64u,1);
    return 0;
}
