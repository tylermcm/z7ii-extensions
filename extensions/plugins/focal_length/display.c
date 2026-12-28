/* SPDX-License-Identifier: MIT */
#include "focal.h"
#include "display_state.h"
#include "live_draw.h"
#include "inline_call.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define DISPLAY_SNAPSHOT 0xb202be70u
#define FOCAL_DESCRIPTOR 0xb18213d4u
#define FOCAL_CONTROL 0xb18213a4u
#define FOCAL_WIDGET 60u

static const struct z72_inline_site focal_submit_site={
    .site=0x10528242u,.original=0xfca3f7fbu,.continuation=0xf240bd7fu,.island=0x100ffe50u
};
static const struct z72_inline_site focal_visibility_site={
    .site=0x1055d244u,.original=0xfef9f7f7u,.continuation=0x41f0e8bdu,.island=0x100ffcf0u
};
static enum z72_inline_result focal_submit_hook,focal_visibility_hook;

/* Track the widget and text we last submitted so the native GUI can retain
 * its layout and disabling the extension can clear the supplemental text. */
static u32 focal_value,focal_object,focal_output,focal_layout;
static char focal_text[16];
static u32 gui_depth,output_before,mode_before;

/* Some adapters report focal length only while the zoom ring is moving.
 * This sample belongs to the observed lens connection, not to a HUD widget. */
static u32 sampled_type,sampled_focal;

static u32 sample_lens(int enabled)
{
    if (!enabled) {
        sampled_type=sampled_focal=0;
        return 0;
    }
    u32 type=CALL(0x10634177u,u32,u32)(0x2014);
    if (type!=sampled_type) {
        sampled_type=type;
        sampled_focal=0;
    }
    if (type==1 || type==3) {
        u32 sample=CALL(0x10634177u,u32,u32)(0x2001);
        if (sample) sampled_focal=sample==0xffffffffu ? 0 : sample;
    }
    return sampled_focal;
}

int focal_ready(void)
{
    return WORD(0x1094aa24u+4*FOCAL_WIDGET)==FOCAL_DESCRIPTOR &&
        WORD(0x10949b30u+4*FOCAL_WIDGET)==0x1052819bu &&
        WORD(FOCAL_DESCRIPTOR+0x2c)==FOCAL_CONTROL && BYTE(FOCAL_DESCRIPTOR+0x28)==1;
}

static int focal_text_current(u32 output)
{
    /* Kind 19 selects the font. The text slot is the last byte field in
     * widget 60's control, also stored as the text object's resource ID. */
    u32 slot=BYTE(FOCAL_CONTROL+0x2c);
    u32 font=BYTE(0xb181dc1cu+19u*2u+(output==Z72_EVF_OUTPUT));
    if (WORD(focal_object+8)!=slot || WORD(focal_object+0xc)!=2 ||
        WORD(0xb20287b4u+slot*12u+8u)!=font) return 0;
    u32 address=WORD(0xb20287b4u+slot*12u+4u);
    if (address<0xb1800000u || address>0xc0000000u-sizeof(focal_text)) return 0;
    const volatile char *current=(const volatile char *)address;
    for (u32 i=0; i<sizeof(focal_text); ++i) {
        if (current[i]!=focal_text[i]) return 0;
        if (!focal_text[i]) return 1;
    }
    return 0;
}

static int native_power_zoom(void)
{
    return WORD(DISPLAY_SNAPSHOT+0x31c) && WORD(DISPLAY_SNAPSHOT+0x370);
}

static int focal_live_context(u32 mode,u32 state)
{
    u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u),op=BYTE(DISPLAY_SNAPSHOT);
    return mode<=1 && !BYTE(0xb1821b18u) && WORD(0xb202f728u)==0xb1821b1cu &&
        (op==0 || op==2 || op==5) && !BYTE(DISPLAY_SNAPSHOT+0x1a6) &&
        (mode==0 ? state==0 : state<=3) && !WORD(0xb181dabcu) &&
        (menu<1 || menu>3) && (playback<1 || playback>3);
}

/* Keep the non-PZ readout in the stock visibility pass. Otherwise the
 * power-zoom check can erase it before the supplemental pass restores it.
 * The native force-hidden and DISP exclusions still run after this step. */
static u32 focal_visibility(u32 widget)
{
    if (widget==FOCAL_WIDGET && BYTE(FOCAL_CONTROL) && !BYTE(FOCAL_CONTROL+1) &&
        !native_power_zoom() && focal_enabled() && z72_active_live_output() &&
        focal_live_context(WORD(0xb25519b8u),BYTE(DISPLAY_SNAPSHOT+0x1a7)) && sample_lens(1))
        BYTE(FOCAL_CONTROL+1)=1;
    return CALL(0x1055503bu,u32,u32)(widget);
}

static int focal_current(u32 value,u32 object,u32 output,u32 layout)
{
    if (!value || value!=focal_value || !object || object!=focal_object ||
        output!=focal_output || layout!=focal_layout || !BYTE(FOCAL_CONTROL+1) ||
        !WORD(object+0x28)) return 0;
    u32 box=FOCAL_CONTROL+4u+8u*CALL(0x10620b9du,u32,void)();
    return WORD(object+0x10)==WORD(box) && WORD(object+0x14)==WORD(box+4) &&
        focal_text_current(output);
}

static void submit_focal(u32 value,u32 object,u32 output,u32 layout,u32 style)
{
    u32 whole=value/10u,part=value%10u;
    if (part) CALL(0x103fa101u,u32,char *,const char *,u32,u32)(focal_text,"%d.%dmm",whole,part);
    else CALL(0x103fa101u,u32,char *,const char *,u32)(focal_text,"%dmm",whole);
    CALL(0x10523b8du,void,u32,u32,u32,const char *,u32)(19,FOCAL_WIDGET,0,focal_text,style);
    focal_value=value;
    focal_object=object;
    focal_output=output;
    focal_layout=layout;
}

/* The native renderer has already checked visibility and prepared the widget.
 * Substitute the text before it can be submitted from the PZ snapshot. */
static void submit_native_focal(u32 kind,u32 widget,u32 item,const char *text,u32 style)
{
    if (kind==19 && widget==FOCAL_WIDGET && item==0 && !native_power_zoom() && focal_enabled()) {
        u32 mode=WORD(0xb25519b8u),state=BYTE(DISPLAY_SNAPSHOT+0x1a7);
        if (focal_live_context(mode,state)) {
            u32 output=z72_active_live_output();
            if (output && style==(output==Z72_EVF_OUTPUT ? 0x2f8u : 1u)) {
                u32 value=sample_lens(1);
                if (value) {
                    u32 object=WORD(FOCAL_CONTROL+0x24);
                    /* A native refresh can clear the entire canvas. Reuse
                     * the text but include its pixels in that same batch. */
                    if (focal_current(value,object,output,mode*4+state))
                        WORD(object+0x44)=1;
                    else
                        submit_focal(value,object,output,mode*4+state,style);
                    return;
                }
                text="";
            }
        }
    }
    CALL(0x10523b8du,void,u32,u32,u32,const char *,u32)(kind,widget,item,text,style);
}

/* Extend only the native focal-length text. The W/T bar and power-zoom
 * capability flags remain under the stock lens controller. Prepare the same
 * object in the native draw or in the fallback after-live pass. */
__attribute__((noinline)) static int focal_update(u32 output_before)
{
    /* A power-zoom lens owns the native text, even when the page is hidden. */
    if (native_power_zoom()) {
        sampled_type=sampled_focal=0;
        focal_object=focal_value=0;
        return 0;
    }
    const u32 mode=WORD(0xb25519b8u);
    u32 value=sample_lens(mode<=1 && focal_enabled());
    if (!value && !focal_object) return 0;
    u32 object=WORD(FOCAL_CONTROL+0x24);
    if (object!=focal_object) focal_object=focal_value=0;
    if (object<0xb1800000u || object>0xc0000000u-0x44u || (object&3u)) {
        focal_value=0;
        return 0;
    }
    u32 output=z72_active_live_output();
    u32 state=BYTE(DISPLAY_SNAPSHOT+0x1a7);
    if (!output || output!=output_before || mode!=mode_before || !focal_live_context(mode,state)) {
        focal_value=0;
        return 0;
    }
    if (z72_display_work_pending() || !CALL(0x1052336bu,u32,void)()) return 0;
    /* This native query returns 1 when the selected page/bank excludes the
     * widget. Its query is conditional on the record's dirty byte. */
    u32 dirty=BYTE(FOCAL_CONTROL);
    BYTE(FOCAL_CONTROL)=1;
    u32 excluded=CALL(0x10522db1u,u32,u32)(FOCAL_WIDGET);
    BYTE(FOCAL_CONTROL)=dirty;
    if (excluded) {
        focal_value=0;
        return 0;
    }
    /* Recording may change the native layout without changing the text object. */
    u32 layout=mode*4+state;
    if ((!value && !focal_object) || focal_current(value,object,output,layout)) return 0;

    BYTE(FOCAL_CONTROL)=1;
    BYTE(FOCAL_CONTROL+1)=!!value;
    /* Preserve the native force-hidden contexts and page/output masks. */
    if (CALL(0x1055503bu,u32,u32)(FOCAL_WIDGET)) {
        focal_value=0;
        return 0;
    }
    CALL(0x10555007u,void,u32)(FOCAL_WIDGET);
    CALL(0x10522ec9u,void,u32)(FOCAL_WIDGET);
    if (WORD(FOCAL_CONTROL+0x24)!=object) {
        focal_object=focal_value=0;
        return 0;
    }
    if (value && BYTE(FOCAL_CONTROL+1)) {
        WORD(object+0x40)=0x2ed;
        CALL(0x10523373u,void,u32,u32)(FOCAL_WIDGET,0);
        submit_focal(value,object,output,layout,output==Z72_EVF_OUTPUT ? 0x2f8 : 1);
    } else {
        focal_object=focal_value=0;
    }
    return 1;
}

int focal_queue_live_draw(void)
{
    return gui_depth==1 && focal_update(output_before);
}

void focal_before_live(void)
{
    if (++gui_depth==1) {
        if (focal_submit_hook==Z72_INLINE_BUSY)
            focal_submit_hook=z72_inline_call_install(&focal_submit_site,(u32)submit_native_focal);
        if (focal_submit_hook==Z72_INLINE_READY && focal_visibility_hook==Z72_INLINE_BUSY)
            focal_visibility_hook=z72_inline_call_install(&focal_visibility_site,(u32)focal_visibility);
        output_before=WORD(Z72_ACTIVE_OUTPUT_BITS)&7u;
        mode_before=WORD(0xb25519b8u);
    }
}

void focal_after_live(void)
{
    if (focal_queue_live_draw() && CALL(0x1052273fu,u32,void)() && !z72_display_work_pending() &&
        z72_active_live_output()==output_before && WORD(0xb25519b8u)==mode_before)
        z72_overlay_present();
    --gui_depth;
}
