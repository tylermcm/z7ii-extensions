/* SPDX-License-Identifier: MIT */
#include "pixel_merge.h"
#include "post_peer.h"
#include "slave_peer.h"
#include "pixels.h"
#include "placement.h"
#include "ca_rows.h"
#include "nefx_pixels.h"
#include "dng_pixels.h"
#include "core/ps_fixed.h"
#include "nef_unpack.h"
#include "lossless.h"

/* The slave worker owns this state for the lifetime of the current job.
 * The JPEG sink appends to a bounded shared buffer for the master to write. */
static struct {
    struct merge_ca ca;
    struct merge_nefx nefx;
    struct merge_jpeg *jpeg;
    struct merge_post_buffer *buffer;
    unsigned encoded;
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
        ((int (*)(unsigned))0x10036009u)(1);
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

static int post_continue(void) { return 0; }

static unsigned post_init(struct merge_post_buffer *buffer)
{
    const struct merge_post_config *c=&buffer->config;
    ps_zero(&post,sizeof(post));
    merge_huffman(&post_codes);
    post.buffer=buffer;
    if (c->correct) {
        unsigned width=MERGE_WIDTH*c->scale;
        unsigned stride=width*3u,capacity=2u*c->margin+1u;
        if (c->margin>MERGE_CA_MAX_MARGIN*c->scale ||
            c->lookup_bytes!=MERGE_CA_RADIUS_SIZE*sizeof(struct merge_ca_factors)+width*2u ||
            c->ring_bytes!=capacity*stride*2u) return 0;
        struct merge_ca_factors *factors=(void *)merge_post_lookup(buffer);
        post.ca=(struct merge_ca){.width=width,.height=MERGE_HEIGHT*c->scale,.stride=stride,
            .margin=c->margin,.capacity=capacity,.scale=c->scale,.center_x=c->center_x,
            .center_y=c->center_y,.factors=factors,.radius_x=(void *)(factors+MERGE_CA_RADIUS_SIZE),
            .rows=(void *)(merge_post_lookup(buffer)+c->lookup_bytes)};
        z72_slave_peer_invalidate(factors,c->lookup_bytes);
    }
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
    }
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
    buffer->reply.bytes=buffer->reply.rows=0;
    if (action==MERGE_POST_INPUT) {
        unsigned bank=buffer->request.bank,count=buffer->request.count;
        if (bank>1 || !count || count>MERGE_POST_INPUTS) return 0;
        struct merge_post_batch *batch=&buffer->batch[bank];
        z72_slave_peer_invalidate(batch,offsetof(struct merge_post_batch,frame));
        if (buffer->request.reset) ps_zero(buffer->data,c->band_bytes);
        for (unsigned i=0;i<count;++i) {
            const struct merge_alignment *plan=&batch->alignment[i];
            if (plan->x< -NX_IMAGE_LEFT || plan->x>NX_RAW_WIDTH-NX_IMAGE_WIDTH-NX_IMAGE_LEFT ||
                plan->subx>=c->scale || plan->suby>=c->scale) return 0;
            const unsigned char *in=batch->frame[i];
            int packed=batch->packed[i]!=0;
            if (packed) {
                z72_slave_peer_invalidate(in,MERGE_ROWS*NX_ROW_BYTES);
                nx_unpack_packed_rows(buffer->decoded,in,MERGE_ROWS);
            } else {
                struct post_decoder_file file={buffer,batch->index[i]};
                struct merge_byte_source source={&file,post_read_bytes};
                struct merge_reader reader={buffer->compressed,0,0};
                if (merge_decode_lossless(&reader,&batch->state[i],&post_codes,buffer->decoded,
                                          batch->row[i],MERGE_ROWS,source)) return 0;
            }
            merge_accumulate_rows((void *)buffer->data,buffer->decoded,plan,c->scale,MERGE_ROWS);
        }
        z72_slave_peer_clean(batch,offsetof(struct merge_post_batch,frame));
        if (!buffer->request.last) {
            z72_slave_peer_clean(&buffer->reply,sizeof(buffer->reply));
            return 1;
        }
        rows=MERGE_ROWS*c->scale;
    }
    if (action==MERGE_POST_BAND || action==MERGE_POST_INPUT) {
        if (rows>MERGE_ROWS*c->scale) return 0;
        unsigned width=MERGE_WIDTH*c->scale;
        unsigned short *band=(void *)buffer->data;
        if (rows && action==MERGE_POST_BAND) z72_slave_peer_invalidate(band,rows*width*6u);
        if (post.ca.rows) rows=merge_ca_band(&post.ca,band,rows);
        unsigned samples=rows*width,n=samples*6u;
        if (c->format==MERGE_NEFX) {
            nefx_preview_band(&post.nefx,band,rows,c->scale,c->repeated);
            n=nefx_pack_band(band,samples,c->repeated);
        } else if (c->format==MERGE_DNG) merge_dng_band(band,samples,c->repeated);
        else merge_render(band,samples,c->repeated,c->black,c->gain);
        if (post.jpeg) {
            if (merge_jpeg_band(0,post.jpeg,band,rows,post_continue,0) ||
                !merge_jpeg_flush(0,post.jpeg)) return 0;
            n=post.encoded;
            if (n) z72_slave_peer_clean(merge_post_encoded(buffer),n);
        } else if (n) z72_slave_peer_clean(band,n);
        buffer->reply.bytes=n;
        buffer->reply.rows=rows;
    } else if (action==MERGE_POST_FINISH) {
        if (post.ca.rows && post.ca.output_rows!=post.ca.height) return 0;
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
