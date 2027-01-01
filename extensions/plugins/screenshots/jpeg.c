/* SPDX-License-Identifier: MIT */
#include "screenshots.h"
#include "dcf_jpeg.h"
#include "diagnostics.h"
#include "exif_ifd.h"
#include "extension_settings.h"
#include "photo_capture_hooks.h"

typedef z72_u32 u32;
_Static_assert((unsigned)SHOT_WRITE_BYTES==(unsigned)DCF_JPEG_CHUNK &&
               (unsigned)SHOT_CONTEXT_BYTES==(unsigned)DCF_JPEG_CONTEXT,"Shared card buffers");
enum { MAIN_LIMIT=2*1024*1024, PREVIEW_LIMIT=524288 };
static struct dcf_jpeg_state jpeg_state;

static unsigned exif_ascii(struct merge_tiff_ifd *ifd,const char *text)
{
    unsigned bytes=1;while (text[bytes-1]) ++bytes;
    return merge_tiff_data(ifd,(const unsigned char *)text,bytes);
}
static void shot_timestamp(char out[20],const unsigned char shot_date[12])
{
    u32 parts[]={shot_date[0]|((u32)shot_date[1]<<8),shot_date[2],shot_date[3],
                 shot_date[4],shot_date[5],shot_date[6]};
    const unsigned char positions[]={0,5,8,11,14,17};
    const char format[]="0000:00:00 00:00:00";
    for (u32 i=0;i<20;++i) out[i]=format[i];
    for (u32 n=0;n<6;++n) {
        unsigned digits=n ? 2 : 4,value=parts[n];
        for (unsigned d=digits;d;--d) { out[positions[n]+d-1]=(char)('0'+value%10);value/=10; }
    }
}
static void shot_exif(const struct dcf_jpeg *job,unsigned char *header,u32 width,u32 height,
                      const unsigned char shot_date[12],u32 thumbnail_bytes)
{
    (void)job;
    for (unsigned i=0;i<DCF_JPEG_HEADER;++i) header[i]=0;
    z72_exif_put(header,0x002a4949u,4);z72_exif_put(header+4,8,4);
    unsigned values=640;
    struct merge_tiff_ifd image={header,8,10,&values},exif={header,224,226,&values};
    struct merge_tiff_ifd interop={header,384,386,&values},thumb={header,480,482,&values};
    char date[20];shot_timestamp(date,shot_date);
    unsigned stamp=merge_tiff_data(&image,(const unsigned char *)date,sizeof(date));
    static const unsigned char resolution[]={72,0,0,0,1,0,0,0};
    unsigned dpi=merge_tiff_data(&image,resolution,sizeof(resolution));
    merge_tiff_tag(&image,0x10f,2,6,exif_ascii(&image,"NIKON"));
    merge_tiff_tag(&image,0x110,2,12,exif_ascii(&image,"NIKON Z 7_2"));
    merge_tiff_tag(&image,0x112,3,1,1);
    merge_tiff_tag(&image,0x11a,5,1,dpi);merge_tiff_tag(&image,0x11b,5,1,dpi);
    merge_tiff_tag(&image,0x128,3,1,2);
    merge_tiff_tag(&image,0x131,2,27,exif_ascii(&image,"z7ii-extensions screenshot"));
    merge_tiff_tag(&image,0x132,2,20,stamp);merge_tiff_tag(&image,0x213,3,1,1);
    merge_tiff_tag(&image,0x8769,4,1,exif.start);merge_tiff_finish(&image);
    merge_tiff_tag(&exif,0x9000,7,4,0x31333230u);
    merge_tiff_tag(&exif,0x9003,2,20,stamp);
    merge_tiff_tag(&exif,0x9101,7,4,0x00030201u);
    merge_tiff_tag(&exif,0xa000,7,4,0x30303130u);
    merge_tiff_tag(&exif,0xa001,3,1,1);
    merge_tiff_tag(&exif,0xa002,4,1,width);merge_tiff_tag(&exif,0xa003,4,1,height);
    merge_tiff_tag(&exif,0xa005,4,1,interop.start);merge_tiff_finish(&exif);
    merge_tiff_tag(&interop,1,2,4,0x00383952u);
    merge_tiff_tag(&interop,2,7,4,0x30303130u);merge_tiff_finish(&interop);
    if (thumbnail_bytes) {
        z72_exif_put(header+image.next,thumb.start,4);
        merge_tiff_tag(&thumb,0x103,3,1,6);merge_tiff_tag(&thumb,0x112,3,1,1);
        merge_tiff_tag(&thumb,0x11a,5,1,dpi);merge_tiff_tag(&thumb,0x11b,5,1,dpi);
        merge_tiff_tag(&thumb,0x128,3,1,2);
        merge_tiff_tag(&thumb,0x201,4,1,DCF_JPEG_HEADER);
        merge_tiff_tag(&thumb,0x202,4,1,thumbnail_bytes);merge_tiff_finish(&thumb);
    }
}
static int shot_allowed(const struct dcf_jpeg *job,int opening)
{
    int gui_only=*(const int *)job->arg;
    return screenshots_can_write(gui_only) && (!opening || extension_settings_module_drive()==job->drive);
}

/* A local function: the address of an external one would need a GOT entry. */
static const void *shot_stage(const void *data,u32 bytes) { return screenshots_stage(data,bytes); }

int screenshots_defer_image(u32 event,u32 argument)
{
    return dcf_jpeg_defer_image(event,argument);
}

int screenshots_save_jpeg(unsigned char *bitmap,u32 width,u32 height,int gui_only)
{
    u32 scale=width==SHOT_WIDTH ? 3 : 2;
    const struct dcf_jpeg job={
        .pixels=bitmap+SHOT_HEADER,.width=width,.height=height,.step=4,
        .main_width=width*scale,.main_height=height*scale,
        .main_limit=MAIN_LIMIT,.preview_limit=PREVIEW_LIMIT,
        .drive=extension_settings_module_drive(),.allowed=shot_allowed,.exif=shot_exif,
        .stage=shot_stage,.context=screenshots_context(),.arg=&gui_only,.state=&jpeg_state,
    };
    int saved=dcf_jpeg_save(&job);
    if (jpeg_state.noticed) z72_photo_publish_image(DCF_JPEG_EVENT,(u32)jpeg_state.notice);
    return saved;
}

void screenshots_jpeg_collect(struct z72_diagnostic_log *log)
{
    static const char *const stages[]={"none","guard","date","workspace","encode","reserve",
        "identity","object","destination","open","write","finalize","metadata","registered"};
    z72_diagnostics_text(log,"jpeg",stages[__atomic_load_n(&jpeg_state.stage,__ATOMIC_RELAXED)]);
    z72_diagnostics_u32(log,"jpeg_status",__atomic_load_n(&jpeg_state.status,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"jpeg_id",__atomic_load_n(&jpeg_state.id,__ATOMIC_RELAXED));
}
