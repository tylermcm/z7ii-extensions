/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "services.h"
#include "modules.h"
#include "photo_capture_state.h"
#include "color_publisher.h"
#include "jpeg_pipeline.h"

typedef z72_u32 u32;
#define FN(a,result,...) ((result (*)(__VA_ARGS__))(a))
#define WORD(a) (*(volatile u32 *)(a))
#define CLOUD_BYTE(a) (*(volatile unsigned char *)(a))

/* Same non-modal display service as screenshots. Only the GUI task may
 * post or dismiss a panel. A native warning always takes precedence. */
static void jpeg_notice(void)
{
    static u32 panel[8],posted;
    if(z72_photo_powering_off()) return;
    static u32 last_error;
    u32 lut_label=z72_services->lut_label ? z72_services->lut_label() : 0;
    u32 status=full_raw_status();
    u32 now=FN(0x1062e59du,u32,void)();
    if(status!=2) last_error=0;
    enum full_jpeg_activity activity=full_jpeg_activity();
    u32 label=0;
    if(z72_services->film_label && (activity==FULL_JPEG_FILM || activity==FULL_JPEG_COMBINED))
        label=z72_services->film_label(activity==FULL_JPEG_COMBINED);
    else if(z72_services->glow_label && (activity==FULL_JPEG_GLOW || activity==FULL_JPEG_GLOW_COMBINED))
        label=z72_services->glow_label(activity==FULL_JPEG_GLOW_COMBINED);
    else if(lut_label && (activity==FULL_JPEG_LUT || status==1 || (status==2 && (!last_error || now-last_error<2000))))
        label=lut_label+status;
    if(!label && !posted) return;
    int master_notice=(activity==FULL_JPEG_FILM || activity==FULL_JPEG_GLOW) && full_master_grain_busy();
    u32 menu=CLOUD_BYTE(0xb1824f0cu),playback=CLOUD_BYTE(0xb1828174u);
    int show=label && z72_color_photo_mode() && !(menu>=1 && menu<=3) &&
             !(playback>=1 && playback<=3) && (!z72_services->picker_active || !z72_services->picker_active());
    int visible=FN(0x10712c25u,u32,void)()!=0;
    if(posted) {
        int own=visible && FN(0x1071259fu,u32,void)()==posted;
        if(own) {
            if(!show || posted!=label) {
                FN(0x107125a5u,void,void)();
                posted=0;
            } else if(master_notice) full_master_grain_notice_visible();
        } else posted=0;
        return;
    }
    if(!show || visible || FN(0x106355a1u,u32,void)()) return;
    for(u32 i=0;i<8;++i) panel[i]=WORD(0x1094104cu+4*i);
    if(label==lut_label+2 && !last_error) last_error=now;
    panel[0]=posted=label;
    FN(0x10711badu,void,u32,u32,const void *,u32,u32)(1,posted,panel,1,0);
    if(master_notice && FN(0x10712c25u,u32,void)() && FN(0x1071259fu,u32,void)()==posted)
        full_master_grain_notice_visible();
}

static void before_live(void)
{
    if(full_master_grain_busy()) jpeg_notice();
}

static void after_live(void)
{
    if(z72_feature_active(film_simulation) || z72_feature_active(soft_glow)) full_update_grain();
    jpeg_notice();
}

const struct z72_feature z72_jpeg_pipeline={
    .consume_shutter=full_guard_shutter,
    .update_live=before_live,.before_live_idle=before_live,.after_live=after_live,.after_live_idle=after_live
};
