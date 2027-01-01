/* SPDX-License-Identifier: MIT */
#include "pixel_merge.h"
#include "post_peer.h"
#include "post_window.h"
#include "slave_peer.h"
#include "pixels.h"
#include "motion.h"
#include "placement.h"
#include "ca_rows.h"
#include "nefx_pixels.h"
#include "dng_pixels.h"
#include "core/ps_fixed.h"
#include "lossless.h"
#include "post_parallel.h"

/* The same slave worker handles standard strips and advanced bands.
 * Share its existing helper tasks. One invocation per lane is enough
 * because the advanced kernel takes rows from its own per-frame queue. */
static struct {
    void (*run)(void *,unsigned,unsigned);
    void *ctx;
    unsigned frame;
} advanced_rows;

int merge_post_has_helper(void)
{
    post_helpers_start();
    return post_helper[0] || post_helper[1];
}

static void post_advanced_rows(unsigned item,unsigned lane)
{
    (void)item;
    advanced_rows.run(advanced_rows.ctx,advanced_rows.frame,lane);
}

void merge_post_parallel_rows(void (*run)(void *,unsigned,unsigned),void *ctx,unsigned frame)
{
    advanced_rows.run=run;
    advanced_rows.ctx=ctx;
    advanced_rows.frame=frame;
    post_parallel(post_advanced_rows,POST_CORES);
}

/* The slave worker owns this state for the lifetime of the current job.
 * The JPEG sink appends to a bounded shared buffer for the master to write. */
static struct {
    struct merge_ca ca;
    struct merge_motion *motion;
    struct merge_nefx nefx;
    struct merge_jpeg *jpeg;
    struct merge_post_buffer *buffer;
    unsigned encoded;
    int quad;                /* This strip is accumulated four frames at a time. */
    unsigned frames,failed;
    unsigned rows;           /* output rows delivered so far */
} post;
static struct merge_codes post_codes;

struct post_decoder_file { struct merge_post_buffer *buffer; unsigned frame; };

static int post_read_bytes(void *opaque,unsigned offset,void *data,unsigned bytes)
{
    struct post_decoder_file *file=opaque;
    struct merge_post_buffer *buffer=file->buffer;
    uint32_t sequence=buffer->read.sequence+1u;
    buffer->read.frame=file->frame;
    buffer->read.offset=offset;
    buffer->read.bytes=bytes;
    buffer->read.sequence=sequence;
    z72_slave_peer_clean(&buffer->read,sizeof(buffer->read));
    for (unsigned i=0;i<3000;++i) {
        z72_slave_peer_invalidate(&buffer->read_ack,sizeof(buffer->read_ack));
        if (buffer->read_ack.abort) return 0;
        if (buffer->read_ack.sequence==sequence) {
            if (!buffer->read_ack.ok) return 0;
            z72_slave_peer_invalidate(data,bytes);
            return 1;
        }
        post_sleep();
    }
    return 0;
}

static int merge_write(int file,const void *data,unsigned bytes)
{
    (void)file;
    struct merge_post_buffer *buffer=post.buffer;
    if (bytes>buffer->config.encoded_bytes-post.encoded) return 0;
    ps_copy(merge_post_encoded(buffer)+post.encoded,data,bytes);
    post.encoded+=bytes;
    return 1;
}

#define merge_tick() 0u
#include "jpeg.h"
#undef merge_tick

static int post_seal(volatile struct merge_post_tail *tail,uint32_t nonce,unsigned bytes)
{
    post_barrier();
    tail->bytes=bytes;
    tail->check=nonce^bytes^MERGE_POST_CHECK;
    post_barrier();
    tail->nonce=nonce;
    post_barrier();
    /* A read cannot overtake the writes queued before it on the link. */
    return tail->nonce==nonce && tail->bytes==bytes;
}

/* The master left this job's nonce in the buffer. Read it through the window before the
 * first write, so that a wrong mapping can never be written to. */
static int post_link(const struct merge_post_buffer *buffer)
{
    unsigned bytes=buffer->config.band_bytes;
    uint32_t nonce=buffer->request.nonce;
    unsigned char *to=merge_window_map(buffer->request.inbox,bytes+MERGE_POST_TAIL_BYTES);
    if (!to || !nonce) return 0;
    volatile struct merge_post_tail *tail=(void *)(to+bytes);
    if (*(const volatile uint32_t *)to!=nonce || tail->nonce!=~nonce || tail->bytes!=bytes) return 0;
    return post_seal(tail,nonce,0);
}

/* The strip that both cores are working on. Written by the caller between parallel steps. */
static struct {
    const struct merge_post_config *config;
    unsigned short *band;
    unsigned width,stride;               /* pixels and samples per output row */
    unsigned first;                      /* output row at the start of the band */
    unsigned rows,row_bytes;
    unsigned char *to;                   /* inbox in the master's memory, or 0 */
    const struct merge_post_batch *batch;
    const unsigned short *decoded;       /* one decoded frame, or 0 for packed frames */
    unsigned slot,done;                  /* input slot; JPEG rows already sampled */
} strip;

/* Write one finished row through the window. The read comes back after the writes that this
 * core queued before it, so the caller can seal the strip once all rows are done. */
static void post_push_row(unsigned row,const void *data)
{
    unsigned bytes=strip.row_bytes;
    unsigned char *to=strip.to+row*bytes;
    __aeabi_memcpy4(to,data,bytes);
    post_barrier();
    (void)*(const volatile uint32_t *)(to+bytes-4);
}

/* Four consecutive frames of a packed set cover the colour filter as merge_quad_row expects. */
static int post_batch_quad(const struct merge_post_batch *batch,unsigned count)
{
    static const signed char x[4]={0,-1,-1,0};
    const struct merge_alignment *plan=batch->alignment;
    if (count!=4) return 0;
    for (unsigned i=0;i<4;++i)
        if (!batch->packed[i] || plan[i].x!=x[i] || plan[i].subx!=plan[0].subx ||
            plan[i].suby!=plan[0].suby || (((unsigned)plan[i].y^plan[0].suby)&1u)!=(i>>1)) return 0;
    return 1;
}

static void post_quad_row(unsigned y,unsigned lane)
{
    if (!post.frames)
        nx_unpack_packed_rows(merge_motion_reference(post.motion)+y*MERGE_RAW_WIDTH,
                              strip.batch->frame[0]+y*MERGE_ROW_BYTES,1);
    const struct merge_post_config *c=strip.config;
    const struct merge_alignment *plan=strip.batch->alignment;
    unsigned offset=y*MERGE_ROW_BYTES;
    unsigned short *out=strip.band+(y*c->scale+plan->suby)*strip.stride+3*plan->subx;
    merge_quad_row(out,strip.batch->frame[0]+offset,strip.batch->frame[1]+offset,
                   strip.batch->frame[2]+offset,strip.batch->frame[3]+offset,
                   c->scale,(y+plan->suby)&1u,post.frames>=4*c->scale*c->scale,&post.motion->lane[lane],y);
}

static void post_frame_row(unsigned y,unsigned lane)
{
    unsigned scale=strip.config->scale;
    struct merge_alignment plan=strip.batch->alignment[strip.slot];
    const unsigned short *row=strip.decoded+y*MERGE_RAW_WIDTH;
    if (strip.batch->packed[strip.slot]) {
        unsigned short *raw=post.buffer->decoded+lane*MERGE_RAW_WIDTH;
        nx_unpack_packed_rows(raw,strip.batch->frame[strip.slot]+y*MERGE_ROW_BYTES,1);
        row=raw;
    }
    plan.y+=(int)y;
    if (!strip.batch->index[strip.slot])
        __aeabi_memcpy4(merge_motion_reference(post.motion)+y*MERGE_RAW_WIDTH,row,MERGE_RAW_WIDTH*2u);
    if (merge_motion_second(strip.batch->index[strip.slot]))
        merge_motion_frame(&post.motion->lane[lane],strip.band+y*scale*strip.stride,row,&plan,scale,y,1,
                           merge_motion_cycle(strip.batch->index[strip.slot],scale));
    merge_accumulate_rows(strip.band+y*scale*strip.stride,row,&plan,scale,1);
}

static void post_clear_row(unsigned row,unsigned lane)
{
    (void)lane;
    ps_zero(strip.band+row*strip.stride,strip.stride*2u);
}

/* The cores take short runs of blocks, because the blocks with movement take longer. */
enum { POST_MOTION_RUN=12 };
_Static_assert(NX_IMAGE_WIDTH/MERGE_MOTION_BLOCK%6==0,"The runs cover the strip at both scales");

static void post_motion_run(unsigned run,unsigned lane)
{
    (void)lane;
    unsigned end=(run+1)*POST_MOTION_RUN,blocks=merge_motion_blocks(post.motion);
    for (unsigned b=run*POST_MOTION_RUN;b<end && b<blocks;++b) merge_motion_weigh(post.motion,strip.band,b);
}

static void post_motion_carry(unsigned row,unsigned lane)
{
    (void)lane;
    merge_motion_keep(post.motion,strip.band,row);
}

static void post_motion_keep(unsigned row,unsigned lane)
{
    (void)lane;
    merge_motion_keep(post.motion,strip.band,merge_motion_carried(post.motion->scale)+row);
}

/* The first frame of a strip that the master accumulated. */
static void post_reference_row(unsigned y,unsigned lane)
{
    (void)lane;
    __aeabi_memcpy4(merge_motion_reference(post.motion)+y*MERGE_RAW_WIDTH,post.buffer->decoded+y*MERGE_RAW_WIDTH,
                    MERGE_RAW_WIDTH*2u);
}

/* The finished rows go to the ring of the lens correction. Without a correction the ring only
 * separates them from the rows that are still read. */
static unsigned short *post_ring[MERGE_MOTION_ROWS];

static void post_motion_apply(unsigned run,unsigned lane)
{
    unsigned end=(run+1)*POST_MOTION_RUN,blocks=merge_motion_blocks(post.motion);
    merge_motion_apply(post.motion,strip.band,run*POST_MOTION_RUN,end<blocks ? end : blocks,lane,post_ring);
}

static void post_finish_row(unsigned row,unsigned lane)
{
    (void)lane;
    const struct merge_post_config *c=strip.config;
    unsigned short *out=strip.band+row*strip.stride;
    if (c->correct) merge_ca_row(&post.ca,strip.first+row,out);
    else __aeabi_memcpy4(out,merge_ca_source(&post.ca,strip.first+row),strip.stride*2u);
    if (c->format==MERGE_NEFX) {
        for (unsigned i=post.nefx.next_preview_row;i<NEFX_PREVIEW_H;++i) {
            unsigned y=nefx_preview_source(i,c->scale);
            if (y>strip.first+row) break;
            if (y==strip.first+row) nefx_preview_row(post.nefx.preview,i,out,c->scale,c->repeated);
        }
        nefx_pack_band(out,strip.width,c->repeated);
    } else if (c->format==MERGE_DNG) merge_dng_band(out,strip.width,c->repeated);
    else merge_render(out,strip.width,c->repeated,c->black,c->gain);
    if (strip.to) post_push_row(row,out);
}

/* JPEG: the caller encodes the left half of a row of MCUs and the other core the right half,
 * as raw bits that are then appended at the right position. The result is the same stream. */
static struct merge_jpeg post_jpeg_right;
static unsigned post_right_bytes;

static unsigned char *post_right_data(void)
{
    /* At the end of the encoded area. The left half and the joined stream stay below. */
    unsigned worst=((strip.width>>5)*MERGE_JPEG_RAW_MCU_MAX+63u)&~63u;
    return merge_post_encoded(post.buffer)+strip.config->encoded_bytes-worst;
}

static void post_right_flush(void)
{
    ps_copy(post_right_data()+post_right_bytes,post_jpeg_right.buffer,post_jpeg_right.used);
    post_right_bytes+=post_jpeg_right.used;
    post_jpeg_right.used=0;
}

static void post_jpeg_samples(unsigned row,unsigned lane)
{
    (void)lane;
    const unsigned short *from=strip.band+(strip.done+row)*strip.stride;
    unsigned char *to=post.jpeg->rgb+(post.jpeg->rows+row)*strip.stride;
    for (unsigned i=0;i<strip.stride;++i) to[i]=(unsigned char)(from[i]>>8);
}

static __attribute__((noinline)) void post_jpeg_left(void)
{
    struct merge_jpeg *jpeg=post.jpeg;
    for (unsigned x=0;x<strip.stride/2;x+=16*3) {
        merge_jpeg_mcu(jpeg,jpeg->rgb+x,strip.stride);
        if (jpeg->used>MERGE_JPEG_BUFFER-MERGE_JPEG_MCU_MAX && !merge_jpeg_flush(0,jpeg)) post.failed=1;
    }
}

static __attribute__((noinline)) void post_jpeg_right_half(void)
{
    struct merge_jpeg *jpeg=&post_jpeg_right;
    const unsigned char *rgb=post.jpeg->rgb;
    jpeg->used=jpeg->bits=jpeg->available=post_right_bytes=0;
    merge_jpeg_predict(jpeg,rgb+strip.stride/2-16*3,strip.stride);
    for (unsigned x=strip.stride/2;x<strip.stride;x+=16*3) {
        merge_jpeg_raw_mcu(jpeg,rgb+x,strip.stride);
        if (jpeg->used>MERGE_JPEG_BUFFER-MERGE_JPEG_MCU_MAX) post_right_flush();
    }
    post_right_flush();
}

static void post_jpeg_half(unsigned right,unsigned lane)
{
    (void)lane;
    if (right) post_jpeg_right_half();
    else post_jpeg_left();
}

static int post_jpeg_join(void)
{
    struct merge_jpeg *jpeg=post.jpeg;
    const unsigned char *raw=post_right_data();
    unsigned i=0;
    for (;i+2<=post_right_bytes;i+=2) {
        merge_jpeg_bits(jpeg,((unsigned)raw[i]<<8)|raw[i+1],16);
        if (jpeg->used>MERGE_JPEG_BUFFER-MERGE_JPEG_MCU_MAX && !merge_jpeg_flush(0,jpeg)) return 0;
    }
    if (i<post_right_bytes) merge_jpeg_bits(jpeg,raw[i],8);
    unsigned left=post_jpeg_right.available;
    if (left) merge_jpeg_bits(jpeg,post_jpeg_right.bits&((1u<<left)-1u),left);
    for (unsigned c=0;c<3;++c) jpeg->dc[c]=post_jpeg_right.dc[c];
    return 1;
}

static int post_jpeg_strip(void)
{
    struct merge_jpeg *jpeg=post.jpeg;
    _Static_assert(MERGE_WIDTH%32==0,"Both halves hold whole MCUs");
    for (strip.done=0;strip.done<strip.rows;) {
        unsigned take=MERGE_JPEG_ROWS-jpeg->rows;
        if (take>strip.rows-strip.done) take=strip.rows-strip.done;
        post_parallel(post_jpeg_samples,take);
        strip.done+=take;
        jpeg->rows+=take;
        if (jpeg->rows<MERGE_JPEG_ROWS) break;
        post_parallel(post_jpeg_half,2);
        if (post.failed || !post_jpeg_join()) return 0;
        jpeg->rows=0;
    }
    return merge_jpeg_flush(0,jpeg);
}

static unsigned post_init(struct merge_post_buffer *buffer)
{
    const struct merge_post_config *c=&buffer->config;
    ps_zero(&post,sizeof(post));
    post_helpers_start();
    merge_huffman(&post_codes);
    merge_render_prepare();
    post.buffer=buffer;
    unsigned width=MERGE_WIDTH*c->scale;
    unsigned stride=width*3u,capacity=c->ring_bytes/(stride*2u);
    /* One strip more than the correction needs: its rows are kept before any is corrected. */
    unsigned needed=2u*c->margin+MERGE_ROWS*c->scale;
    if (c->margin>(c->correct ? MERGE_CA_MAX_MARGIN*c->scale : 0u) ||
        c->lookup_bytes!=(c->correct ? MERGE_CA_RADIUS_SIZE*sizeof(struct merge_ca_factors)+width*2u : 0u) ||
        c->ring_bytes!=capacity*stride*2u || capacity<needed ||
        c->motion_bytes!=merge_motion_size(c->scale,0)) return 0;
    struct merge_ca_factors *factors=(void *)merge_post_lookup(buffer);
    post.ca=(struct merge_ca){.width=width,.height=MERGE_HEIGHT*c->scale,.stride=stride,
        .margin=c->margin,.capacity=capacity,.scale=c->scale,.center_x=c->center_x,
        .center_y=c->center_y,.factors=factors,.radius_x=(void *)(factors+MERGE_CA_RADIUS_SIZE),
        .rows=(void *)(merge_post_lookup(buffer)+c->lookup_bytes)};
    if (c->correct) {
        z72_slave_peer_invalidate(factors,c->lookup_bytes);
        merge_ca_prepare(&post.ca);
    }
    post.motion=merge_post_motion(buffer);
    merge_motion_start(post.motion,c->scale,c->repeated,c->black[1],c->iso);
    /* The master writes the sums of the first core to DRAM. */
    ps_zero(post.motion->lane,sizeof(post.motion->lane));
    z72_slave_peer_clean(post.motion->lane,sizeof(post.motion->lane));
    if (c->format==MERGE_NEFX) {
        if (c->format_bytes<NEFX_PREVIEW_BYTES) return 0;
        post.nefx.preview=merge_post_format(buffer);
    }
    if (c->format==MERGE_JPEG) {
        if (c->format_bytes<sizeof(struct merge_jpeg)+MERGE_WIDTH*c->scale*MERGE_JPEG_ROWS*3u)
            return 0;
        post.jpeg=(void *)merge_post_format(buffer);
        z72_slave_peer_invalidate(post.jpeg,sizeof(*post.jpeg));
        if (post.jpeg->width!=MERGE_WIDTH*c->scale || post.jpeg->rows || post.jpeg->used)
            return 0;
        /* The right half needs its worst case beside the worst case of the left half. */
        if (c->encoded_bytes<(MERGE_WIDTH*c->scale>>4)*MERGE_JPEG_MCU_MAX+MERGE_JPEG_BUFFER) return 0;
        ps_copy(&post_jpeg_right,post.jpeg,offsetof(struct merge_jpeg,buffer));
    }
    return 1;
}

static void post_strip(const struct merge_post_config *c)
{
    strip.config=c;
    strip.band=(void *)post.buffer->data;
    strip.width=MERGE_WIDTH*c->scale;
    strip.stride=3u*strip.width;
}

static int post_input(struct merge_post_buffer *buffer,const struct merge_post_config *c)
{
    unsigned bank=buffer->request.bank,count=buffer->request.count;
    if (bank>1 || !count || count>MERGE_POST_INPUTS) return 0;
    struct merge_post_batch *batch=&buffer->batch[bank];
    z72_slave_peer_invalidate(batch,offsetof(struct merge_post_batch,frame));
    for (unsigned i=0;i<count;++i) {
        const struct merge_alignment *plan=&batch->alignment[i];
        if (plan->x< -NX_IMAGE_LEFT || plan->x>NX_RAW_WIDTH-NX_IMAGE_WIDTH-NX_IMAGE_LEFT ||
            plan->subx>=c->scale || plan->suby>=c->scale) return 0;
        if (batch->packed[i]) z72_slave_peer_invalidate(batch->frame[i],MERGE_ROWS*NX_ROW_BYTES);
    }
    strip.batch=batch;
    int quad=post_batch_quad(batch,count);
    if (buffer->request.reset) {
        post.quad=quad;
        post.frames=0;
        if (!quad) post_parallel(post_clear_row,MERGE_ROWS*c->scale);
    }
    /* The first frames of a quad strip overwrite it, so a mixed set could not follow them. */
    if (post.quad!=quad) return 0;
    if (quad) post_parallel(post_quad_row,MERGE_ROWS);
    else for (unsigned i=0;i<count;++i) {
        strip.slot=i;
        if (!batch->packed[i]) {
            struct post_decoder_file file={buffer,batch->index[i]};
            struct merge_byte_source source={&file,post_read_bytes};
            struct merge_reader reader={buffer->compressed,0,0};
            if (merge_decode_lossless(&reader,&batch->state[i],&post_codes,buffer->decoded,
                                      batch->row[i],MERGE_ROWS,source)) return 0;
            strip.decoded=buffer->decoded;
        }
        post_parallel(post_frame_row,MERGE_ROWS);
    }
    post.frames+=count;
    /* Only the non-quad path may have advanced lossless decoder state. */
    if (!quad) z72_slave_peer_clean(batch,offsetof(struct merge_post_batch,frame));
    return 1;
}

/* Correct, convert and deliver the strip in the band buffer. */
static int post_finish_strip(struct merge_post_buffer *buffer,const struct merge_post_config *c,unsigned rows)
{
    struct merge_ca *ca=&post.ca;
    strip.first=post.rows;
    struct merge_motion *motion=post.motion;
    const int drain=!rows;
    const unsigned runs=(merge_motion_blocks(motion)+POST_MOTION_RUN-1)/POST_MOTION_RUN;
    if (!drain) post_parallel(post_motion_run,runs);
    merge_motion_join(motion,drain);
    unsigned input=merge_motion_count(motion);
    if (input>ca->height-ca->input_rows) return 0;
    for (unsigned i=0;i<input;++i) {
        unsigned slot=ca->head+i;
        if (slot>=ca->capacity) slot-=ca->capacity;
        post_ring[i]=ca->rows+slot*ca->stride;
    }
    if (input) post_parallel(post_motion_apply,runs);
    if (!drain) {
        const unsigned carried=merge_motion_carried(c->scale);
        post_parallel(post_motion_carry,carried);
        post_parallel(post_motion_keep,merge_motion_kept_rows(c->scale)-carried);
    }
    merge_motion_next(motion);
    ca->head+=input;
    if (ca->head>=ca->capacity) ca->head-=ca->capacity;
    ca->input_rows+=input;
    /* A row needs the rows below it within the margin, up to the end of the picture. */
    unsigned ready=ca->input_rows>ca->margin ? ca->input_rows-ca->margin : 0;
    if (ca->input_rows==ca->height) ready=ca->height;
    rows=ready>ca->output_rows ? ready-ca->output_rows : 0;
    if (rows>MERGE_ROWS*c->scale) rows=MERGE_ROWS*c->scale;
    unsigned row_bytes=c->format==MERGE_NEFX ? strip.width*21/4 : strip.width*6u,n=rows*row_bytes;
    strip.rows=rows;
    strip.row_bytes=row_bytes;
    strip.to=0;
    if (!post.jpeg && n && buffer->request.inbox)
        strip.to=merge_window_map(buffer->request.inbox,c->band_bytes+MERGE_POST_TAIL_BYTES);
    post_parallel(post_finish_row,rows);
    ca->output_rows+=rows;
    post.rows+=rows;
    if (c->format==MERGE_NEFX) {
        while (post.nefx.next_preview_row<NEFX_PREVIEW_H &&
               nefx_preview_source(post.nefx.next_preview_row,c->scale)<post.rows) ++post.nefx.next_preview_row;
        post.nefx.rows=post.rows;
    }
    if (post.jpeg) {
        if (!post_jpeg_strip()) return 0;
        n=post.encoded;
        if (n) z72_slave_peer_clean(merge_post_encoded(buffer),n);
    } else if (strip.to) {
        buffer->reply.pushed=post_seal((void *)(strip.to+c->band_bytes),buffer->request.nonce,n);
    }
    if (c->format==MERGE_NEFX && !buffer->reply.pushed) {
        /* The rows were packed one by one. The master reads them as one piece. */
        for (unsigned i=1;i<rows;++i)
            ps_copy((unsigned char *)strip.band+i*row_bytes,strip.band+i*strip.stride,row_bytes);
    }
    /* The master writes the next strip straight to this buffer's DRAM. Leave no dirty line
     * behind, or its write-back could land on top of that strip. */
    z72_slave_peer_clean(strip.band,c->band_bytes);
    if (!drain && !post.quad) z72_slave_peer_clean(buffer->decoded,sizeof(buffer->decoded));
    if (!drain) {
        /* Ready for the next strip, on either processor. */
        ps_zero(motion->lane,sizeof(motion->lane));
        z72_slave_peer_clean(motion->lane,sizeof(motion->lane[0]));
    }
    buffer->reply.bytes=n;
    buffer->reply.rows=rows;
    return 1;
}

unsigned merge_post_slave_work(struct merge_post_buffer *buffer,unsigned bytes)
{
    z72_slave_peer_invalidate(&buffer->config,sizeof(buffer->config));
    z72_slave_peer_invalidate(&buffer->request,sizeof(buffer->request));
    const struct merge_post_config *c=&buffer->config;
    if ((c->scale!=1 && c->scale!=2) || c->format<MERGE_TIFF || c->format>MERGE_DNG ||
        c->repeated>1 || c->band_bytes!=MERGE_ROWS*MERGE_WIDTH*c->scale*c->scale*6u ||
        merge_post_size(c)!=bytes) return 0;
    unsigned action=buffer->request.action;
    unsigned rows=buffer->request.rows;
    if (action==MERGE_POST_PROBE) {
        _Static_assert(sizeof(buffer->reference)==MERGE_PLACE_BAND*sizeof(int),"Reference band size");
        _Static_assert(sizeof(buffer->places)==sizeof(merge_places),"Placement result size");
        struct merge_offset shift={buffer->request.x,buffer->request.y};
        if (shift.x< -24 || shift.x>0 || shift.y<0 || shift.y>24 ||
            (shift.x&7) || (shift.y&7)) return 0;
        if (buffer->request.reset) ps_zero(merge_places,sizeof(merge_places));
        z72_slave_peer_invalidate(buffer->data,MERGE_ROWS*MERGE_RAW_WIDTH*2u);
        z72_slave_peer_invalidate(buffer->reference,sizeof(buffer->reference));
        merge_place_band((const void *)buffer->data,buffer->reference,&shift);
        ps_copy(buffer->places,merge_places,sizeof(merge_places));
        z72_slave_peer_clean(buffer->places,sizeof(buffer->places));
        return 1;
    }
    if (action==MERGE_POST_INIT) return post_init(buffer);
    if (post.buffer!=buffer) return 0;
    post.encoded=0;
    buffer->reply.bytes=buffer->reply.rows=buffer->reply.pushed=0;
    if (action==MERGE_POST_LINK) {
        buffer->reply.pushed=post_link(buffer);
        z72_slave_peer_clean(&buffer->reply,sizeof(buffer->reply));
        return 1;
    }
    post_strip(c);
    post_job.helped=0;
    if (action==MERGE_POST_INPUT) {
        if (!post_input(buffer,c)) return 0;
        rows=MERGE_ROWS*c->scale;
    } else if (action==MERGE_POST_BAND) {
        if (rows && rows!=MERGE_ROWS*c->scale) return 0;
        if (rows) {
            z72_slave_peer_invalidate(strip.band,rows*strip.stride*2u);
            z72_slave_peer_invalidate(&post.motion->lane[0],sizeof(post.motion->lane[0]));
            z72_slave_peer_invalidate(buffer->decoded,sizeof(buffer->decoded));
            post_parallel(post_reference_row,MERGE_ROWS);
        }
    }
    if (action==MERGE_POST_BAND || (action==MERGE_POST_INPUT && buffer->request.last)) {
        if (!post_finish_strip(buffer,c,rows)) return 0;
        buffer->reply.helped=post_job.helped;
    } else if (action==MERGE_POST_INPUT) {
        /* More frames of this strip follow. */
        buffer->reply.helped=post_job.helped;
    } else if (action==MERGE_POST_FINISH) {
        if (post.ca.output_rows!=post.ca.height) return 0;
        if (post.jpeg) {
            if (!merge_jpeg_finish(0,post.jpeg)) return 0;
            buffer->reply.bytes=post.encoded;
            z72_slave_peer_clean(merge_post_encoded(buffer),post.encoded);
        }
        if (post.nefx.preview) {
            buffer->reply.preview_rows=post.nefx.next_preview_row;
            z72_slave_peer_clean(post.nefx.preview,NEFX_PREVIEW_BYTES);
        }
    } else return 0;
    z72_slave_peer_clean(&buffer->reply,sizeof(buffer->reply));
    return 1;
}
