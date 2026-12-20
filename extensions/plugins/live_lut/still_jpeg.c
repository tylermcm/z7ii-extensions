/* SPDX-License-Identifier: MIT */
#include "slave.h"
#include "slave_peer.h"
#include "full_pixels.h"
#include "direct64.h"
#include "../../sdk/core/subject_af_slave_task.h"
#include "full_copy.h"

typedef uint32_t u32;
#define WORD(a) (*(volatile u32 *)(a))
#define HALF(a) (*(const volatile unsigned short *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    NATIVE_JPEG=0x1012dacdu, STILL_TABLE=0xc18e4000u,
    MAX_WIDTH=8256u, MAX_HEIGHT=5504u, THUMBNAILS=3
};
static const u32 full_jpeg_method[]={0xc1931da0u,0xc1933f9cu};
struct lut_peer z72_jpeg_mailbox;
#define shared z72_jpeg_mailbox

struct jpeg_rows { _Alignas(64) unsigned char data[2*STRIP_ROWS*MAX_WIDTH]; };
static struct jpeg_rows capture_rows;
static u32 processing,table_ready;
/* Snapshotted by the JPEG caller and copied into each private tile job. */
static u32 capture_weight;
static u32 *jpeg_table;

struct surface {
    u32 y,uv,pitch_y,pitch_uv,width,height;
    int cached_y,cached_uv;
};

static u32 core_id(void)
{
    u32 value;
    __asm__ volatile("mrc p15,0,%0,c0,c0,5" : "=r"(value));
    return value&255u;
}

static void prepare_table(u32 core)
{
    u32 bit=1u<<(core&31u);
    /* The table was written through the other E6. Invalidate it locally
     * on each core before that core first reads it. */
    if (!(__atomic_load_n(&table_ready,__ATOMIC_ACQUIRE)&bit)) {
        z72_slave_peer_invalidate(jpeg_table,shared.control.bytes);
        __atomic_fetch_or(&table_ready,bit,__ATOMIC_RELEASE);
    }
}

static int ram(u32 address,u32 size)
{
    return !(address&3u) && address>=0xc1000000u && address<=0xc8200000u-size;
}

static int map_plane(u32 address,u32 size)
{
    if ((address&63u) || address<0xc8000000u || address>0xffffffffu-size) return -1;
    int cached=0,uncached=0;
    for (u32 page=address>>20;page<=(address+size-1u)>>20;++page) {
        u32 entry=WORD(STILL_TABLE+page*4u)^(page<<20);
        if (entry!=0x14422u && entry!=0x14426u) return -1;
        cached|=entry==0x14426u;
        uncached|=entry==0x14422u;
    }
    return cached && uncached ? 2 : cached;
}

static int overlap(u32 a,u32 size_a,u32 b,u32 size_b)
{
    return a<b+size_b && b<a+size_a;
}

static int decode(u32 descriptor,struct surface *surface)
{
    if (BYTE(descriptor)!=1 || HALF(descriptor+0xeu) || WORD(descriptor+0x10u)) return 0;
    u32 width=HALF(descriptor+0xau),height=HALF(descriptor+0xcu);
    u32 pitch_y=HALF(descriptor+2u),pitch_uv=HALF(descriptor+4u);
    u32 y=WORD(descriptor+0x14u),uv=WORD(descriptor+0x18u);
    if (!width || width>MAX_WIDTH || (width&1u) || !height || height>MAX_HEIGHT ||
        pitch_y<width || pitch_uv<width || pitch_y>MAX_WIDTH+64u || pitch_uv>MAX_WIDTH+64u)
        return 0;
    u32 y_size=pitch_y*height,uv_size=pitch_uv*height;
    int cached_y=map_plane(y,y_size),cached_uv=map_plane(uv,uv_size);
    /* Cached padding belongs to the same image but cache lines cannot
     * straddle this image and a different writer. */
    if (cached_y<0 || cached_uv<0 || overlap(y,y_size,uv,uv_size) ||
        (cached_y && (pitch_y&31u)) || (cached_uv && (pitch_uv&31u))) return 0;
    *surface=(struct surface){y,uv,pitch_y,pitch_uv,width,height,cached_y,cached_uv};
    return 1;
}

static int disjoint(const struct surface *a,const struct surface *b)
{
    u32 ay=a->pitch_y*a->height,auv=a->pitch_uv*a->height;
    u32 by=b->pitch_y*b->height,buv=b->pitch_uv*b->height;
    return !overlap(a->y,ay,b->y,by) && !overlap(a->y,ay,b->uv,buv) &&
           !overlap(a->uv,auv,b->y,by) && !overlap(a->uv,auv,b->uv,buv);
}

/* The master only touches a private tile. If the worker falls behind, leave
 * its tile alone until acknowledged and finish the actual surface locally. */
static int tile_idle(struct lut_lane *lane)
{
    z72_slave_peer_invalidate(&lane->completed,4);
    return *(volatile u32 *)&lane->completed==lane->job.serial;
}

static void copy_line(unsigned char *dst,const unsigned char *src,u32 bytes)
{
    if(!bytes) return;
    if((((u32)dst|(u32)src|bytes)&31u)==0) {
        full_copy_aligned(dst,src,bytes);
        return;
    }
    if(!(((u32)dst|(u32)src)&3u)) {
        CALL(0x101675b8u,void,void *,const void *,u32)(dst,src,bytes);
        return;
    }
    for(u32 i=0;i<bytes;++i) dst[i]=src[i];
}

#include "jpeg_dma.h"

static void check_lease_owner(void);
static void warm_worker(void);
static const struct z72_af_slave_task warm_task=Z72_AF_SLAVE_TASK(warm_worker,2);

/* Called on the existing slave service task, never on the JPEG path.
 * The master requests this only after verifying its first LUT. Allocate
 * once at maximum size so switches never need a second slave buffer. */
void z72_jpeg_reserve(void)
{
    if(!shared.ready) return;
    if(shared.allocation.address) {
        check_lease_owner();
        return;
    }
    z72_slave_peer_invalidate(&shared.reserve,4);
    u32 sequence=shared.reserve;
    if(!sequence || sequence==shared.allocation.sequence) return;
    for(u32 pool=0;pool<2;++pool) {
        if((int)WORD(0xc167b6b8u+20u*pool)<=0) continue;
        void *owner=CALL(0x10069db9u,void *,u32,u32)(WIDE_LIMIT+63u,pool);
        if(!owner) continue;
        u32 addr=((u32)owner+63u)&~63u;
        if(z72_slave_peer_alias(addr,WIDE_LIMIT) && dma_identity(addr,WIDE_LIMIT)) {
            z72_slave_peer_invalidate((void *)addr,WIDE_LIMIT);
            __atomic_store_n(&jpeg_table,(u32 *)addr,__ATOMIC_RELEASE);
            reserve_columns();
            shared.allocation.address=addr;
            int id=CALL(0x1003bc3cu,int,const void *)(&warm_task);
            if(id>0) CALL(0x1003c2f0u,int,int,u32)(id,0);
            break;
        }
        CALL(0x10069e07u,void,void *)(owner);
    }
    shared.allocation.sequence=sequence;
    z72_slave_peer_clean(&shared.allocation,sizeof(shared.allocation));
}

static u32 capture_direct;

/* Serialize the idle reaper and the JPEG owner, never lock out native
 * JPEG dispatch. A frame racing retirement can use the compressed path. */
/* The AF service sleeps 5 ms between checks. Measure loss of ownership
 * with consecutive polls, independent of the warm worker's CNTFRQ. */
enum { HEARTBEAT_MISSES=200 };
static u32 lease_guard,last_beat,missed_beats;
static void publish_lease(void)
{
    shared.resident.held=loan.lease!=0;
    z72_slave_peer_clean(&shared.resident,sizeof(shared.resident));
}

static void release_resident(u32 cause)
{
    if(!loan.lease || direct_state==10) return;
    direct_close();
    shared.resident.release_cause=cause;
    missed_beats=0;
}

/* Only the warm task consumes card blocks. The JPEG task cannot see
 * a raw table until all blocks and the pair checksum have matched. */
static u32 raw_ticket;

static int raw_live(void)
{
    z72_slave_peer_invalidate(&shared.stream,sizeof(shared.stream));
    return raw_ticket && shared.stream.ticket==raw_ticket;
}

static void raw_ack(u32 received,u32 ready)
{
    shared.ack.received=received;
    shared.ack.ready=ready;
    shared.ack.ticket=raw_ticket;
    z72_slave_peer_clean(&shared.ack,sizeof(shared.ack));
}

/* A cancelled ticket may have transferred only a prefix. Do not
 * report a complete table or a checksum failure for that case. */
static void raw_finish(int ok)
{
    u32 received=shared.ack.ticket==raw_ticket ? shared.ack.received : 0;
    raw_ack(received,!raw_live() ? 3u : ok ? 1u : 2u);
}

static int raw_expand(u32 *out)
{
    if(!raw_live()) return 0;
    u32 hash=shared.stream.seed,expected=shared.stream.checksum;
    raw_ack(0,0);
    for(u32 i=0;i<RAW_CHUNKS;++i) {
        for(u32 wait=0;;++wait) {
            if(!raw_live() || wait>=3000) return 0;
            if(shared.stream.sent>=i+1) break;
            CALL(0x10036009u,int,u32)(1);
        }
        unsigned char *packed=lut_packed_slot(&shared,i);
        z72_slave_peer_invalidate(packed,RAW_CHUNK);
        hash=unpack_raw(out+i*(RAW_CHUNK/3),packed,hash);
        raw_ack(i+1,0);
    }
    return hash==expected;
}

static void check_lease_owner(void)
{
    if(!__atomic_load_n(&direct_ready,__ATOMIC_ACQUIRE) ||
       __atomic_exchange_n(&lease_guard,1,__ATOMIC_ACQUIRE)) return;
    if(direct_state==9 && loan.lease) {
        z72_slave_peer_invalidate(&shared.heartbeat,4);
        u32 beat=shared.heartbeat;
        if(beat!=last_beat) missed_beats=0;
        else ++missed_beats;
        last_beat=beat;
        z72_slave_peer_invalidate(&shared.control,sizeof(shared.control));
        u32 cause=(raw_ticket ? !raw_live() : !shared.control.enabled) ? 1 : !beat ? 2 :
                  missed_beats>=HEARTBEAT_MISSES ? 3 : 0;
        if(cause) {
            release_resident(cause);
            publish_lease();
        }
    }
    __atomic_store_n(&lease_guard,0,__ATOMIC_RELEASE);
}

static int still_selected(void)
{
    z72_slave_peer_invalidate(&shared.control,sizeof(shared.control));
    return shared.control.enabled!=0;
}

/* This task has its own stack and never borrows the AF worker for
 * decoding. Announce ownership before rechecking the control line so
 * the master cannot upload another selection while this task reads. */
static void warm_worker(void)
{
    u32 generation=0,attempts=0,delay=0;
    for(;;) {
        CALL(0x10036009u,int,u32)(25);
        z72_slave_peer_invalidate(&shared.stream,sizeof(shared.stream));
        u32 ticket=shared.stream.ticket;
        if(ticket) {
            if(ticket==shared.ack.ticket || loan.lease ||
               __atomic_exchange_n(&lease_guard,1,__ATOMIC_ACQUIRE)) continue;
            raw_ticket=ticket;
            shared.resident.held=1;
            z72_slave_peer_clean(&shared.resident,sizeof(shared.resident));
            if(raw_live()) direct_begin(0,RAW_BYTES,raw_live);
            missed_beats=0;
            publish_lease();
            raw_finish(direct_state==9);
            __atomic_store_n(&lease_guard,0,__ATOMIC_RELEASE);
            continue;
        }
        if(!still_selected() || shared.control.bytes==RAW_BYTES) { generation=0; continue; }
        if(generation!=shared.control.generation) {
            generation=shared.control.generation;
            attempts=delay=0;
        }
        if(__atomic_load_n(&direct_ready,__ATOMIC_ACQUIRE)) {
            attempts=delay=0;
            continue;
        }
        if(delay) { --delay; continue; }
        if(attempts>=4 || __atomic_load_n(&processing,__ATOMIC_ACQUIRE)) continue;
        z72_slave_peer_invalidate(&shared.heartbeat,4);
        if(!shared.heartbeat || __atomic_exchange_n(&lease_guard,1,__ATOMIC_ACQUIRE)) continue;
        if(shared.resident.release_cause==3 && shared.heartbeat==last_beat) {
            __atomic_store_n(&lease_guard,0,__ATOMIC_RELEASE);
            continue;
        }
        shared.resident.held=1;
        z72_slave_peer_clean(&shared.resident,sizeof(shared.resident));
        if(still_selected() && shared.control.bytes!=RAW_BYTES && !loan.lease && !__atomic_load_n(&processing,__ATOMIC_ACQUIRE)) {
            /* A transient pool miss or cancelled build must not disable
             * warming for the rest of this selection. */
            ++attempts;
            delay=10u*attempts;
            z72_slave_peer_invalidate(jpeg_table,shared.control.bytes);
            raw_ticket=0;
            direct_begin(jpeg_table,shared.control.bytes,still_selected);
            missed_beats=0;
        }
        publish_lease();
        __atomic_store_n(&lease_guard,0,__ATOMIC_RELEASE);
    }
}

/* Private helper output is cleaned by its producer while the JPEG
 * caller continues scheduling the other three cores. */
enum { HELPER_ROWS=32, IDLE=0, QUEUED, WORKING };
struct helper_slot {
    u32 width,pinned,weight;
    _Alignas(64) unsigned char tile[2*HELPER_ROWS*FULL_WIDTH];
};
static struct helper_slot helpers[2];

#include "jpeg_wbwa.h"

static int dma_copy_tile(const struct surface *s,u32 first,int commit,unsigned char *tile,u32 rows,int remote,u32 *cursor)
{
    u32 bytes=rows*s->width;
    if(!dma_ready || dma_disabled || s->width<512 || s->cached_y || s->cached_uv ||
       s->pitch_y!=s->width || s->pitch_uv!=s->width || bytes<32768 || (bytes&63u))
        return 0;
    u32 y=s->y+first*s->width,uv=s->uv+first*s->width;
    if(!dma_identity(y,bytes) || !dma_identity(uv,bytes) ||
       !dma_identity((u32)tile,2*bytes)) return 0;
    u32 channels[2];
    int count=dma_acquire(channels);
    if(!count) return 0;
    u32 a=(u32)tile,b=a+bytes;
    struct helper_slot *slot=tile==helpers[0].tile ? &helpers[0] :
                             tile==helpers[1].tile ? &helpers[1] : 0;
    int clean_result=commit && (remote || slot);
    /* Once IDLE, a helper has cleaned its entire last output. No CPU
     * writes it again before refill. Keep the post-DMA invalidate. */
    int refill=!commit && slot && slot->width==s->width;
    /* Worker results are already clean. Local scratch still needs a clean. */
    /* Each plane spans whole cache lines. Prepare UV while Y is in
     * flight, then retire Y independently while the UV channel runs. */
    if(!clean_result && !refill) full_tile_sync(tile,bytes,commit);
    dma_start(channels[0],commit ? y : a,commit ? a : y,bytes);
    if(!clean_result && !refill) full_tile_sync(tile+bytes,bytes,commit);
    else if(clean_result && count==1) full_tile_sync(tile+bytes,bytes,0);
    if(count==2)
        dma_start(channels[1],commit ? uv : b,commit ? b : uv,bytes);
    else
        full_copy_aligned((void *)(commit ? uv : b),(const void *)(commit ? b : uv),bytes);

    /* Only the JPEG owner advances the unreserved front. The helper
     * transfer is at the far end. Never recurse into a scratch copy or
     * undo completed front rows if this transfer needs a CPU retry. */
    if(cursor && count==2 && s==mapped_surface && grade_alias_strip(s,*cursor,4)) {
        *cursor+=4;
    }
    int ok=dma_finish(channels[0]);
    if(!commit && !remote) full_tile_sync(tile,bytes,0);
    if(count==2) {
        /* Drain UV even after a Y error before the CPU retries the tile. */
        ok&=dma_finish(channels[1]);
        if(!commit && !remote) full_tile_sync(tile+bytes,bytes,0);
    }
    /* DMA writes are already visible to the master. With one channel
     * only the CPU-copied UV plane needs a clean before handoff. */
    if(!commit && remote && count==1) full_tile_sync(tile+bytes,bytes,1);
    if(!ok) {
        dma_disabled=1;
        return 0;
    }
    return 1;
}

static void transfer_tile(const struct surface *s,u32 first,int commit,unsigned char *tile,u32 rows,struct lut_lane *lane,u32 *cursor)
{
    u32 plane=rows*s->width;
    int moved=dma_copy_tile(s,first,commit,tile,rows,lane!=0,cursor);
    if(!moved) {
        if(commit && lane) full_tile_sync(tile,2*plane,0);
        for(u32 i=0;i<rows;++i) {
            unsigned char *row=tile+i*s->width;
            unsigned char *y=(void *)(s->y+(first+i)*s->pitch_y);
            unsigned char *uv=(void *)(s->uv+(first+i)*s->pitch_uv);
            if(s->cached_y) z72_slave_peer_invalidate(y,s->width);
            if(s->cached_uv) z72_slave_peer_invalidate(uv,s->width);
            if(commit) {
                copy_line(y,row,s->width);
                copy_line(uv,row+plane,s->width);
                if(s->cached_y) z72_slave_peer_clean(y,s->width);
                if(s->cached_uv) z72_slave_peer_clean(uv,s->width);
            } else {
                copy_line(row,y,s->width);
                copy_line(row+plane,uv,s->width);
            }
        }
    }
    if(!commit && lane) {
        if(!moved) full_tile_sync(tile,2*plane,1);
        lane->job.width=s->width;
        lane->job.rows=rows;
        lane->job.weight=capture_weight;
        ++lane->job.serial;
        z72_slave_peer_clean(&lane->job,sizeof(lane->job));
    }
}

/* The 4 MiB path leaves the static 32x32 fallback unused. Reuse those
 * rows for frequent chroma pairs outside the fixed central square.
 * Workers only read this directory. Never evict a row under a late helper. */
enum { EXTRA=CACHE_EDGE*CACHE_EDGE };
static unsigned short extra_keys[EXTRA];
static u32 extra_count;
static unsigned frequency[65536];
static unsigned short free_rows[EXTRA];

static void forget_extra(void)
{
    while(extra_count) fast_column[extra_keys[--extra_count]]=0;
}

static void adapt_columns(const struct surface *s)
{
    if(!wide_refs || cache_edge!=64 || !expanded || s->cached_uv ||
       s->width<4096 || s->height<256) return;
    for(unsigned i=0;i<2;++i)
        if(__atomic_load_n(&shared.helper[i].value,__ATOMIC_ACQUIRE)!=IDLE) return;
    for(unsigned i=0;i<65536;++i) ((volatile unsigned *)frequency)[i]=0;
    /* Stagger the horizontal phase between sampled lines. Read from
     * the untouched main UV plane, before any DMA or worker dispatch. */
    for(unsigned y=8;y<s->height;y+=16) {
        const full_pair *uv=(const void *)(s->uv+y*s->pitch_uv);
        for(unsigned x=(y>>4)&15;x<s->width/2;x+=16) {
            unsigned key=uv[x];
            ++frequency[key];
        }
    }
    /* Keep rows seen this frame. Vacate cold rows first, then promote
     * frequent misses in descending bands, bounded by the spare storage. */
    unsigned available=0;
    for(unsigned i=0;i<extra_count;++i) {
        if(!frequency[extra_keys[i]]) free_rows[available++]=i;
    }
    for(unsigned threshold=32;threshold>=2;threshold>>=2) {
        if(!available && extra_count==EXTRA) break;
        for(unsigned key=0;key<65536;++key) {
            if(frequency[key]<threshold || fast_column[key]) continue;
            unsigned slot;
            if(extra_count<EXTRA) slot=extra_count++;
            else if(available) {
                slot=free_rows[--available];
                fast_column[extra_keys[slot]]=0;
            } else break;
            uint32_t *row=neutral+slot*STRIDE;
            unpack_wide(row,full_column(jpeg_table,key));
            extra_keys[slot]=key;
            fast_column[key]=row;
        }
    }
}

static void grade_rows(const struct surface *s,struct jpeg_rows *scratch,u32 first,u32 count)
{
    /* Only the encoder task may write the actual JPEG surface. Keep
     * mixed mappings and partial cache lines on the scratch path. */
    if(s->cached_y==1 && s->cached_uv==1 && !((s->width|s->pitch_y|s->pitch_uv)&63u)) {
        for(u32 i=first;i<first+count;++i) {
            unsigned char *y=(void *)(s->y+i*s->pitch_y);
            unsigned char *uv=(void *)(s->uv+i*s->pitch_uv);
            z72_slave_peer_invalidate(y,s->width);
            z72_slave_peer_invalidate(uv,s->width);
            full_row(y,uv,s->width,jpeg_table,capture_weight);
            z72_slave_peer_clean(y,s->width);
            z72_slave_peer_clean(uv,s->width);
        }
        return;
    }
    while(count) {
        u32 rows=count<STRIP_ROWS ? count : STRIP_ROWS;
        if(s!=mapped_surface || !grade_alias_strip(s,first,rows)) {
            transfer_tile(s,first,0,scratch->data,rows,0,0);
            full_strip(scratch->data,s->width,rows,jpeg_table,capture_weight);
            transfer_tile(s,first,1,scratch->data,rows,0,0);
        }
        first+=rows;
        count-=rows;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

/* As in Bird AF, use the other A7 on the slave. Only the JPEG caller
 * writes camera memory. A late helper can finish on its own scratch copy. */
static u32 helper_core;
static int helper_id;

static void assist_rows(void)
{
    u32 next=0;
    for(;;) {
        if(CALL(0x1003edd0u,int,int)(-1)<0) {
            CALL(0x10036009u,int,u32)(5u);
            continue;
        }
        /* Consume one wake per tile. Prefer the other buffer so a freshly
         * refilled slot cannot starve the one already waiting. */
        for(u32 n=0;n<2;++n) {
            u32 index=next^n;
            struct helper_slot *slot=&helpers[index];
            u32 state=QUEUED;
            if(!__atomic_compare_exchange_n(&shared.helper[slot-helpers].value,&state,WORKING,0,
                                             __ATOMIC_ACQUIRE,__ATOMIC_RELAXED)) continue;
            if(!slot->pinned) prepare_table(core_id());
            full_strip_pinned(slot->tile,slot->width,HELPER_ROWS,jpeg_table,slot->pinned,slot->weight);
            unpin_lookup(slot->pinned);
            full_tile_sync(slot->tile,2*slot->width*HELPER_ROWS,1);
            __atomic_store_n(&shared.helper[slot-helpers].value,IDLE,__ATOMIC_RELEASE);
            z72_slave_peer_clean(&shared.helper[index],4);
            next=index^1u;
            break;
        }
    }
}

static void start_helper(u32 core)
{
    static const struct z72_af_slave_task tasks[]={
        Z72_AF_SLAVE_TASK(assist_rows,1),Z72_AF_SLAVE_TASK(assist_rows,2)
    };
    if(core>1) return;
    helper_core=core^1u;
    int id=CALL(0x1003bc3cu,int,const void *)(&tasks[helper_core]);
    if(id>0 && CALL(0x1003c2f0u,int,int,u32)(id,0)>=0) {
        helper_id=id;
    }
}

static int start_local_tile(const struct surface *s,u32 split,struct helper_slot *slot,u32 *cursor)
{
    if(!helper_id || core_id()==helper_core ||
       __atomic_load_n(&shared.helper[slot-helpers].value,__ATOMIC_ACQUIRE)!=IDLE) return 0;
    /* A late helper can outlive the capture's lease guard. Transfer a
     * reader reference with its job so it never needs an unbuilt cache. */
    slot->pinned=capture_direct ? pin_lookup() : 0;
    if(capture_direct && !slot->pinned) return 0;
    transfer_tile(s,split,0,slot->tile,HELPER_ROWS,0,cursor);
    slot->width=s->width;
    slot->weight=capture_weight;
    __atomic_store_n(&shared.helper[slot-helpers].value,QUEUED,__ATOMIC_RELEASE);
    if(CALL(0x1003f000u,int,int)(helper_id)<0) {
        u32 state=QUEUED;
        if(__atomic_compare_exchange_n(&shared.helper[slot-helpers].value,&state,IDLE,0,
                                       __ATOMIC_ACQ_REL,__ATOMIC_RELAXED))
            unpin_lookup(slot->pinned);
        helper_id=0;
        return 0;
    }
    return 1;
}

/* Reserve from the aligned start of each embedded surface. Leave the
 * remaining rows to the normal tail path. Workers see private tiles
 * only, so even a delayed result cannot write a later image. */
struct pending_tile {
    struct surface *image;
    u32 first,rows;
};

static int queue_preview(struct surface *main,u32 count,u32 *next,struct pending_tile *job)
{
    for(u32 i=1;i<count;++i) {
        struct surface *small=main+i;
        if(small->width&3u) continue;
        u32 rows=small->height>128 ? 128 : small->height&~15u;
        while(rows && !lut_job_valid(small->width,rows)) rows-=16;
        if(!rows) continue;
        small->height-=rows;
        *job=(struct pending_tile){small,next[i-1],rows};
        next[i-1]+=rows;
        return 1;
    }
    return 0;
}

static void commit_lane(struct pending_tile *job,u32 index)
{
    struct lut_lane *lane=&shared.lanes[index];
    if(lane->rejected) grade_rows(job->image,&capture_rows,job->first,job->rows);
    else transfer_tile(job->image,job->first,1,lane->tile,job->rows,lane,0);
    job->image=0;
}

static void grade_parallel(struct surface *s,u32 count)
{
    /* 16 pairs of planes keep each shared transfer a multiple of 32 bytes.
     * Individual rows only require word alignment, including 1620 px. */
    if((s->width&3u) || s->height<2*HELPER_ROWS) {
        grade_rows(s,&capture_rows,0,s->height);
        return;
    }
    /* Reserve copies from the bottom, consume local strips from the top.
     * Each worker gets another tile immediately on returning its last one. */
    u32 first=0,end=s->height;
    u32 next[THUMBNAILS]={0};
    struct pending_tile pending[2];
    pending[0].image=pending[1].image=0;
    u32 local[2]={0,0};
    for(;;) {
        int dispatched=0;
        for(u32 i=0;i<2;++i) {
            struct helper_slot *slot=&helpers[i];
            if(local[i] && __atomic_load_n(&shared.helper[slot-helpers].value,__ATOMIC_ACQUIRE)==IDLE) {
                transfer_tile(s,local[i],1,slot->tile,HELPER_ROWS,0,end-first>=4*HELPER_ROWS ? &first : 0);
                local[i]=0;
            }
            /* Leave more work in front of the queued second tile so the
             * worker can finish both before the encoder reaches the tail. */
            u32 reserve=local[i^1u] ? 4*HELPER_ROWS : 2*HELPER_ROWS;
            if(!local[i] && end-first>=reserve && start_local_tile(s,end-HELPER_ROWS,slot,local[i^1u] ? &first : 0)) {
                end-=HELPER_ROWS;
                local[i]=end;
                dispatched=1;
            }
        }
        for(u32 i=0;i<2;++i) {
            struct lut_lane *lane=&shared.lanes[i];
            if(!(shared.control.workers&(1u<<i)) || !tile_idle(lane)) continue;
            struct pending_tile *job=&pending[i];
            if(job->image) commit_lane(job,i);
            if(end-first>=3*FULL_ROWS) {
                /* Give large previews a head start while both slave cores
                 * process the main image. Bound work by pixels, not rows. */
                if(end-first<8*FULL_ROWS || !queue_preview(s,count,next,job)) {
                    end-=FULL_ROWS;
                    *job=(struct pending_tile){s,end,FULL_ROWS};
                }
                transfer_tile(job->image,job->first,0,lane->tile,job->rows,lane,0);
                dispatched=1;
            }
        }
        /* Every dispatch consumes at least one reserved tile. Recheck
         * completions after the copies, but never spin on a busy worker. */
        if(dispatched) continue;
        if(end-first<STRIP_ROWS) break;
        grade_rows(s,&capture_rows,first,STRIP_ROWS);
        first+=STRIP_ROWS;
    }
    for(u32 i=0;i<2;++i) {
        if(!local[i]) continue;
        struct helper_slot *slot=&helpers[i];
        if(__atomic_load_n(&shared.helper[slot-helpers].value,__ATOMIC_ACQUIRE)==IDLE) {
            transfer_tile(s,local[i],1,slot->tile,HELPER_ROWS,0,0);
        } else {
            grade_rows(s,&capture_rows,local[i],HELPER_ROWS);
        }
    }
    /* A late lane owns only its copy. Its original rows may be separated
     * by already committed tiles, so finish each interval independently. */
    for(u32 i=0;i<2;++i) {
        struct pending_tile *job=&pending[i];
        if(!job->image) continue;
        if(tile_idle(&shared.lanes[i])) commit_lane(job,i);
        else {
            grade_rows(job->image,&capture_rows,job->first,job->rows);
        }
    }
    grade_rows(s,&capture_rows,first,end-first);
    /* All commits still used the original bases. Advance the local
     * descriptors only after the last result or local retry. */
    for(u32 i=1;i<count;++i) {
        s[i].y+=next[i-1]*s[i].pitch_y;
        s[i].uv+=next[i-1]*s[i].pitch_uv;
    }
}

static enum lut_jpeg_gate grade_capture(u32 request)
{
    if (!ram(request,0x10)) return LUT_JPEG_CONTEXT;
    u32 context=WORD(request+0xcu);
    if (!ram(context,0x4f8)) return LUT_JPEG_CONTEXT;
    u32 output=WORD(context+0x41cu),settings=WORD(context+0x4f4u);
    if (!ram(output,0x48) || !ram(settings,0x2c08)) return LUT_JPEG_OUTPUT;
    if (WORD(output+8u)) return LUT_JPEG_ALREADY_SUBMITTED;
    if (!CALL(0x10135ac1u,int,u32)(settings+0x200u)) return LUT_JPEG_MODE;
    u32 image=WORD(context+0x408u),small=WORD(context+0x418u);
    struct surface surfaces[1u+THUMBNAILS];
    if (!ram(image,0x34) || !decode(image+0x18u,&surfaces[0])) {
        return LUT_JPEG_SURFACE;
    }
    u32 count=1;
    if (ram(small,0x68)) {
        static const unsigned char descriptions[]={0x14,0x30,0x4c};
        for (u32 index=0;index<THUMBNAILS;++index) {
            if (WORD(small+8u+4u*index)!=1 ||
                !decode(small+descriptions[index],&surfaces[count]) ||
                surfaces[count].width>1920u || surfaces[count].height>1280u) continue;
            u32 previous=0;
            while (previous<count && disjoint(&surfaces[previous],&surfaces[count])) ++previous;
            if (previous==count) ++count;
        }
    }
    static u32 sequence;
    if(!++sequence) ++sequence;
    shared.direct_request=sequence;
    capture_direct=0;
    shared.busy=LUT_GRADING;
    z72_slave_peer_clean(&shared.busy,8);
    int own=!__atomic_exchange_n(&lease_guard,1,__ATOMIC_ACQUIRE);
    /* Raw has no dictionary. Allow the short heartbeat check to finish. */
    if(shared.control.bytes==RAW_BYTES) {
        for(unsigned wait=0;!own && wait<5;++wait) {
            CALL(0x10036009u,int,u32)(1);
            own=!__atomic_exchange_n(&lease_guard,1,__ATOMIC_ACQUIRE);
        }
    }
    if(own) {
        if(direct_valid()) {
            capture_direct=1;
        } else {
            /* Never expand 64 MiB in the shutter path. Only packed
             * formats can continue without a validated direct table. */
            release_resident(4);
        }
        publish_lease();
    }
    if(shared.control.bytes==RAW_BYTES && (!capture_direct || !raw_live() ||
       raw_ticket!=shared.control.ticket)) {
        if(own) __atomic_store_n(&lease_guard,0,__ATOMIC_RELEASE);
        shared.direct_request=0;
        z72_slave_peer_clean(&shared.busy,8);
        return LUT_JPEG_SURFACE;
    }
    u32 core=core_id();
    static u32 generation,fallback_generation;
    if(generation!=shared.control.generation) {
        if(!generation) start_helper(core);
        generation=shared.control.generation;
    }
    /* With a validated lease the JPEG task holds lease_guard through the
     * last embedded row. Only initialize the fallback on actual demand. */
    if(!capture_direct) {
        if(fallback_generation!=generation) {
            table_ready=0;
            prepare_table(core);
            forget_extra();
            full_expand(jpeg_table,shared.control.bytes);
            fallback_generation=generation;
        } else prepare_table(core);
    }
    dma_check();
    if(!__atomic_load_n(&direct_ready,__ATOMIC_ACQUIRE)) adapt_columns(&surfaces[0]);
    wbwa_begin(&surfaces[0]);
    grade_parallel(&surfaces[0],count);
    wbwa_release();
    for (u32 index=1;index<count;++index) {
        if(surfaces[index].height) grade_parallel(&surfaces[index],1);
    }
    shared.direct_request=0;
    z72_slave_peer_clean(&shared.busy,8);
    if(own) {
        missed_beats=0;
        __atomic_store_n(&lease_guard,0,__ATOMIC_RELEASE);
    }
    return LUT_JPEG_GRADED;
}

static u32 jpeg(u32 request,u32 a,u32 b,u32 c)
{
    if(!__atomic_exchange_n(&processing,1,__ATOMIC_ACQUIRE)) {
        /* Announce before reading enabled. The master disables new work
         * and checks all consumers before replacing either table. */
        shared.busy=LUT_CHECKING;
        z72_slave_peer_clean(&shared.busy,4);
        z72_slave_peer_invalidate(&shared.control,sizeof(shared.control));
        capture_weight=shared.control.weight;
        if(shared.control.enabled && capture_weight && capture_weight<=LUT_WEIGHT_FULL &&
           __atomic_load_n(&jpeg_table,__ATOMIC_ACQUIRE) &&
           (shared.control.bytes<=WIDE_LIMIT || shared.control.bytes==RAW_BYTES)) grade_capture(request);
        z72_slave_peer_clean(shared.helper,sizeof(shared.helper));
        shared.busy=LUT_IDLE;
        z72_slave_peer_clean(&shared.busy,4);
        __atomic_store_n(&processing,0,__ATOMIC_RELEASE);
    }
    return CALL(NATIVE_JPEG,u32,u32,u32,u32,u32)(request,a,b,c);
}

void z72_jpeg_start(void)
{
    if(WORD(0x1012daccu)!=0x41f0e92du || WORD(0x1012dad0u)!=0x68c4b0b2u) return;
    for (u32 i=0;i<sizeof(full_jpeg_method)/sizeof(*full_jpeg_method);++i) {
        u32 slot=full_jpeg_method[i];
        if (WORD(slot-8u)!=1 || WORD(slot-4u) || WORD(slot)!=NATIVE_JPEG ||
            WORD(slot+12u)!=0x1012dc21u) return;
    }
    z72_slave_peer_clean(&shared,sizeof(shared));
    for (u32 i=0;i<sizeof(full_jpeg_method)/sizeof(*full_jpeg_method);++i) {
        u32 slot=full_jpeg_method[i];
        __atomic_store_n((u32 *)slot,(u32)jpeg,__ATOMIC_RELEASE);
        z72_slave_peer_clean((const void *)slot,4);
    }
    shared.ready=1;
    z72_slave_peer_clean(&shared.ready,4);
}
