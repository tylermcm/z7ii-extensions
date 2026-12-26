/* SPDX-License-Identifier: MIT */
enum {
    NEFX_PREVIEW_W=640, NEFX_PREVIEW_H=424, NEFX_PREVIEW_HEADER=16,
    NEFX_PREVIEW_BYTES=NEFX_PREVIEW_HEADER+NEFX_PREVIEW_W*NEFX_PREVIEW_H*6,
    NEFX_RESULT_BYTES=16, NEFX_NOTE_GROWTH=2*NX_ENTRY
};
struct merge_nefx {
    unsigned char *preview;
    unsigned preview_offset,raw_offset,rows,next_preview_row;
};

static unsigned nefx_linear_sample(const unsigned short *samples,unsigned i,unsigned repeated)
{
    return samples[i]>>(repeated+(i==1));
}

static void nefx_preview_band(struct merge_nefx *nefx,const unsigned short *band,unsigned rows,
                              unsigned scale,unsigned repeated)
{
    /* Sample the corrected linear image at the center of each preview cell. */
    unsigned width=MERGE_WIDTH*scale,height=MERGE_HEIGHT*scale;
    while (nefx->next_preview_row<NEFX_PREVIEW_H) {
        unsigned y=(2*nefx->next_preview_row+1)*height/(2*NEFX_PREVIEW_H);
        if (y>=nefx->rows+rows) break;
        const unsigned short *row=band+(y-nefx->rows)*width*3;
        unsigned char *dest=nefx->preview+NEFX_PREVIEW_HEADER+6*NEFX_PREVIEW_W*nefx->next_preview_row++;
        for (unsigned x=0;x<NEFX_PREVIEW_W;++x) {
            const unsigned short *pixel=row+3*((2*x+1)*width/(2*NEFX_PREVIEW_W));
            for (unsigned c=0;c<3;++c) nx_put(dest+6*x+2*c,nefx_linear_sample(pixel,c,repeated),2);
        }
    }
    nefx->rows+=rows;
}

static unsigned nefx_pack_band(unsigned short *band,unsigned pixels,unsigned repeated)
{
    /* Preserve the RAW black level and white balance stored in the MakerNote. */
    for (unsigned i=0;i<pixels;++i)
        for (unsigned c=0;c<3;++c) band[3*i+c]=(unsigned short)nefx_linear_sample(band+3*i,c,repeated);
    unsigned char *dest=(unsigned char *)band;
    /* Compact forward in the same buffer after loading all four input samples. */
    for (unsigned i=0;i<pixels*3;i+=4,dest+=7) {
        unsigned a=band[i],b=band[i+1],c=band[i+2],d=band[i+3];
        nx_put(dest,a|(b<<14)|(c<<28),4);
        nx_put(dest+4,(c>>4)|(d<<10),3);
    }
    return pixels*21/4;
}
