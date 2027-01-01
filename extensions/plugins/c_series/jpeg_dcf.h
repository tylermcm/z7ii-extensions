/* SPDX-License-Identifier: MIT */
enum { THUMB_W=160, THUMB_H=90 };
static void put16(unsigned char *p,u32 n) { p[0]=n;p[1]=n>>8; }
static void put32(unsigned char *p,u32 n) { put16(p,n);put16(p+2,n>>16); }

static void tag(unsigned char *dir,u32 id,u32 type,u32 count,u32 value)
{
    u32 n=dir[0];
    unsigned char *p=dir+2+12*n;
    put16(p,id);put16(p+2,type);put32(p+4,count);put32(p+8,value);
    dir[0]=n+1;
}

/* C 1.70 effective movie values used by the native exposure display
 * (1074a40a, 1074a4a6, 1074a5c6). Keep them with the frame: the video
 * selector has already been restored when the card worker builds Exif. */
static void sample_exposure(struct exposure *e)
{
    CALL(0x101004cfu,int,u32,void *,u32)(0x1615,&e->tv,sizeof(e->tv));
    CALL(0x101004cfu,int,u32,void *,u32)(0x1604,&e->av,sizeof(e->av));
    CALL(0x101004cfu,int,u32,void *,u32)(0x160d,&e->sv,sizeof(e->sv));
    u32 type=z72_photo_property(0x2014);
    if (type==1 || type==3) {
        u32 focal=z72_photo_property(0x2001);
        if (focal && focal!=0xffffffffu) e->focal_tenths=focal;
    }
}

/* Convert to Nikon's displayed sixth-stop values before consulting the
 * native exposure time, f-number and ISO tables. Reject missing and
 * sentinel readings instead of substituting photo-mode settings. */
static int sixths(struct apex_value *v,int lo,int hi)
{
    int scale=v->scale;
    if (scale<=0 || scale>1024 || v->value<lo*scale || v->value>hi*scale) return 0;
    return CALL(0x103a288du,int,u32,struct apex_value *)(6,v);
}

struct rational { u32 num,den; };
static void rational_tag(unsigned char *t,unsigned char *dir,u32 id,u32 offset,struct rational r)
{
    if (!r.num || !r.den) return;
    put32(t+offset,r.num);
    put32(t+offset+4,r.den);
    tag(dir,id,5,1,offset);
}

static void exposure_tags(unsigned char *t,unsigned char *dir,struct exposure e)
{
    if (sixths(&e.tv,-5,14)) {
        struct rational time={0};
        CALL(0x103a2f6bu,void,const struct apex_value *,struct rational *)(&e.tv,&time);
        rational_tag(t,dir,0x829a,592,time);
    }
    if (sixths(&e.av,-2,14)) {
        struct rational aperture={0};
        CALL(0x103a2edfu,void,const struct apex_value *,struct rational *)(&e.av,&aperture);
        rational_tag(t,dir,0x829d,600,aperture);
    }
    if (sixths(&e.sv,3,16)) {
        u32 iso=CALL(0x103a2e8bu,u32,const struct apex_value *)(&e.sv);
        if (iso) {
            tag(dir,0x8827,3,1,iso<65535 ? iso : 65535);
            tag(dir,0x8830,3,1,2);
            tag(dir,0x8832,4,1,iso);
        }
    }
}

#include "jpeg_dc.h"

enum { THUMB_START=1024,DC_STORAGE=((FX_CODE_WIDTH/8)*(FX_CODE_HEIGHT/16)*3+63u)&~63u };
_Static_assert(THUMB_W*THUMB_H*3/2<=THUMB_SLOT,"NV12 thumbnail too large");
static u32 jpeg_budget(void) { return arena_bytes-THUMB_SLOT-DC_STORAGE; }

static void sample_thumb(const unsigned char *y_plane,const unsigned char *uv_plane,
                         u32 width,u32 height,unsigned char *dst,int fx)
{
    const u32 active_w=fx ? 132 : THUMB_W, active_h=fx ? 88 : THUMB_H;
    const u32 left=(THUMB_W-active_w)/2;
    for (u32 plane=0;plane<2;++plane) {
        const u32 step=1u<<plane;
        for (u32 y=0;y<THUMB_H/step;++y) {
            const u32 row=(2*y+1)*height/(2*active_h);
            const unsigned char *p=(plane ? uv_plane : y_plane)+row*width;
            for (u32 x=0;x<THUMB_W;x+=step) {
                const int active=y<active_h/step && x>=left && x<left+active_w;
                const u32 at=active ? (((2*(x-left)+step)*width/(2*active_w))&~(step-1)) : 0;
                *dst++=active ? p[at] : plane ? 128u : 0u;
                if (plane) *dst++=active ? p[at+1] : 128u;
            }
        }
    }
}

/* Use the pixel merge encoder's 4:2:2 blocks directly for IFD1. */
enum { MERGE_WIDTH=160,MERGE_HEIGHT=128,MERGE_HEADER_BYTES=0,
       MERGE_CANCELLED=2,MERGE_OUTPUT_ERROR=1 };
static _Alignas(64) unsigned char app[65536];
static u32 app_used;
struct merge_metadata;
static void merge_jpeg_exif(unsigned char *p,unsigned w,unsigned h,unsigned orientation,
                            const struct merge_metadata *m)
{
    (void)p;(void)w;(void)h;(void)orientation;(void)m;
}
static unsigned merge_abs(int n) { return n<0 ? (unsigned)-n : (unsigned)n; }
static unsigned merge_ratio(unsigned n,unsigned d) { return n/d; }
static inline u32 merge_tick(void) { return now()/1000; }
static int merge_write(int file,const unsigned char *p,unsigned n)
{
    (void)file;
    if (n>sizeof(app)-app_used) return 0;
    for (u32 i=0;i<n;++i) app[app_used++]=p[i];
    return 1;
}
#include "../pixel_merge/jpeg.h"

static int thumbnail(const unsigned char *src)
{
    static struct merge_jpeg encoder;
    merge_jpeg_header_sampling(&encoder,160,120,1,0,1);
    /* Omit the empty Exif segment of the nested JPEG. */
    for (u32 i=12;i<encoder.used;++i) encoder.buffer[i-10]=encoder.buffer[i];
    encoder.used-=10;
    app_used=THUMB_START;
    for (u32 y=0;y<120;y+=8) for (u32 x=0;x<160;x+=16) {
        short block[4][64];
        for (u32 i=0;i<64;++i) {
            u32 row=y+i/8-15,col=x+i%8;
            int active=row<THUMB_H;
            block[0][i]=active ? src[row*160+col]-128 : -128;
            block[1][i]=active ? src[row*160+col+8]-128 : -128;
            u32 uv=(THUMB_H+row/2)*160+x+2*(i%8);
            block[2][i]=active ? src[uv]-128 : 0;
            block[3][i]=active ? src[uv+1]-128 : 0;
        }
        for (u32 i=0;i<4;++i) merge_jpeg_block(&encoder,block[i],i ? i-1 : 0);
        if (encoder.used>MERGE_JPEG_BUFFER-MERGE_JPEG_MCU_MAX &&
            !merge_jpeg_flush(0,&encoder)) return 0;
    }
    return merge_jpeg_finish(0,&encoder);
}

static int jpeg_file(struct dcf_file *file,unsigned char *a,u32 n,u32 width,u32 height,
                     const unsigned char *thumb,const struct exposure *exposure)
{
    static const unsigned char prefix[]={255,216,255,225,0,0,'E','x','i','f',0,0};
    static const char make[]="NIKON",model[]="NIKON Z 7_2";
    if (!thumbnail(thumb)) return 0;
    u32 bytes=(app_used+62+63u)&~63u;
    if (bytes>sizeof(app)) return 0;
    for (u32 i=0;i<THUMB_START;++i) app[i]=0;
    for (u32 i=0;i<sizeof(prefix);++i) app[i]=prefix[i];
    unsigned char *t=app+12,*root=t+8,*exif=t+200,*small=t+416;
    put32(t,0x002a4949);put32(t+4,8);
    for (u32 i=0;i<sizeof(make);++i) t[512+i]=make[i];
    for (u32 i=0;i<sizeof(model);++i) t[528+i]=model[i];
    exif_date(t+560,t+584);
    tag(root,256,4,1,width);tag(root,257,4,1,height);
    tag(root,271,2,sizeof(make),512);tag(root,272,2,sizeof(model),528);
    tag(root,274,3,1,1);tag(root,306,2,20,560);tag(root,34665,4,1,200);
    put32(root+2+12*root[0],416);
    exposure_tags(t,exif,*exposure);
    tag(exif,0x9000,7,4,0x31333230);tag(exif,0x9003,2,20,560);
    tag(exif,0x9101,7,4,0x00030201);
    rational_tag(t,exif,0x920a,608,(struct rational){exposure->focal_tenths,10});
    tag(exif,0x9291,2,4,*(u32 *)(t+584));
    tag(exif,0xa000,7,4,0x30303130);tag(exif,0xa001,3,1,1);
    tag(exif,0xa002,4,1,width);tag(exif,0xa003,4,1,height);
    tag(small,259,3,1,6);tag(small,274,3,1,1);
    tag(small,513,4,1,THUMB_START-12);tag(small,514,4,1,app_used-THUMB_START);
    u32 end=bytes-62;
    app[4]=(end-4)>>8;app[5]=end-4;
    for (u32 i=app_used;i<end;++i) app[i]=0;
    for (u32 i=2;i<64;++i) app[bytes-64+i]=a[i];
    *file=(struct dcf_file){.parts={{app,bytes},{a+64,n-64}},
                            .width=width,.height=height,.bytes=bytes+n-64};
    return 1;
}

static u32 save_jpeg(char card,const struct frame *frame)
{
    unsigned char *a=arena.data+frame->offset+64;
    u32 n=frame->bytes;
    invalidate(a,(n+63u)&~63u);
    const int fx=LOAD(fx_scaled);
    u32 width=fx ? FX_CODE_WIDTH : 1920;
    u32 height=fx ? FX_CODE_HEIGHT : 1080;
    unsigned char *y=arena.data+jpeg_budget(),*uv=y+width/8*((height+15)/16)*2;
    unsigned char *thumb=arena.data+arena_bytes-THUMB_SLOT;
    if (!dc_slice(a,n,y,uv,width,height)) {
        error=41;return 0;
    }
    sample_thumb(y,uv,width/8,height/8,thumb,fx);
    if (fx) {
        if (a[557]!=0xc0 || a[561]*256u+a[562]!=FX_CODE_HEIGHT ||
            a[563]*256u+a[564]!=FX_CODE_WIDTH || a[567]!=0x22) return 0;
        width=FX_WIDTH;height=FX_HEIGHT;
        a[561]=height>>8;a[562]=height&255u;
        a[563]=width>>8;a[564]=width&255u;
        publish(a+512,64);
    }
    struct dcf_file jpg;
    if (!jpeg_file(&jpg,a,n,width,height,thumb,&frame->exposure)) return 0;
    return dcf_save(card,&jpg);
}
