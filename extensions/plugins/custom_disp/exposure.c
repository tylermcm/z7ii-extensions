/* SPDX-License-Identifier: MIT */
#include "disp.h"
#include "display_state.h"
#include "live_draw.h"
#include "inline_call.h"
#include "lcd_orientation.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    SNAPSHOT=0xb202be70u, EV_DESCRIPTOR=0xb181e7dcu, EV_CONTROLS=0xb181e74cu,
    ADJACENT_WIDGET=13, CONTROL_SIZE=48, EV_TEXT=EV_CONTROLS+2*CONTROL_SIZE,
    ADJUST_EV=2, ZERO_EV=20, COMPACT_FONT=19,
    DISPLAY_SCENE=0xb181da91u, LCD_SCENE=0, EVF_SCENE=2, TEXT_BUFFERS=0xb20287b8u
};

/* C 1.70 first clears dirty widgets, then submits their visible contents.
 * Keep both passes in the native draw batch, including during AF. */
static const struct z72_inline_site layout_site={
    .site=0x105232a2u,.original=0xfe11f7ffu,.continuation=0x2c401c64u,.island=0x100ffd00u
};
static const struct z72_inline_site text_site={
    .site=0x105291a4u,.original=0xfcf2f7fau,.continuation=0xf892bd38u,.island=0x100ffcf8u
};
static enum z72_inline_result layout_hook,text_hook;
static enum disp_mode active_mode=DISP_MODES;
struct readout_box { unsigned short icon_x,text_x,text_right,y,h; };
/* The LCD aperture ends at 370 and ISO starts at 436. Widget 13 can
 * occupy 374..406, in which case reuse the original upper position. */
static const struct readout_box bottom_lcd={410,370,410,442,28};
static const struct readout_box upper_lcd[DISP_MODES]={
    {Z72_LCD_EV_X,Z72_LCD_EV_X+30,Z72_LCD_EV_X+Z72_LCD_EV_W,Z72_LCD_EV_Y,Z72_LCD_EV_H},
    {Z72_LCD_EV_X,Z72_LCD_EV_X+30,Z72_LCD_EV_X+Z72_LCD_EV_W,Z72_LCD_MOVIE_EV_Y,Z72_LCD_EV_H}
};
/* In the full EVF the bottom row clears both widget 13 and movie widget 59. */
static const struct readout_box evf={855,791,851,934,26};
static const struct readout_box evf_reduced={855,791,851,848,26};
static const struct readout_box *painted[DISP_EVF+1];

static const struct readout_box *lcd_readout(void)
{
    if (!CALL(0x10523785u,u32,u32)(ADJACENT_WIDGET)) return &bottom_lcd;
    return &upper_lcd[active_mode];
}

/* Only change the queued rectangles. The shared controls retain their
 * original positions for external output and other display pages.
 * The stock adjustment text would otherwise occupy the ISO field. */
static void position_readout(const struct readout_box *box)
{
    u32 x=box->icon_x,y=box->y;
    for (u32 i=0;i<3;++i) {
        u32 object=WORD(EV_CONTROLS+CONTROL_SIZE*i+0x24);
        if (object<0xb1800000u || object>0xc0000000u-0x140u || (object&3u)) continue;
        /* The first two layers are the 26 px outline and foreground. */
        WORD(object+0x10)=(i==2 ? box->text_x : x)|(y<<16);
        WORD(object+0x14)=(i==2 ? box->text_right : x+26)|((y+box->h)<<16);
    }
}

static int readout_available(void)
{
    if (active_mode==DISP_MODES) return 0;
    /* At rest +0x3a indexes the 41 signed strings. While adjusting, the
     * native formatter uses the pending dial value and the selected step. */
    if (BYTE(SNAPSHOT)!=ADJUST_EV && BYTE(SNAPSHOT+0x3a)>40) return 0;
    if (!WORD(EV_TEXT+0x24) || !WORD(TEXT_BUFFERS+12*BYTE(EV_TEXT+0x2c))) return 0;
    return disp_exposure_page(active_mode);
}

static int readout_visible(void)
{
    return BYTE(EV_CONTROLS+1) && BYTE(EV_CONTROLS+CONTROL_SIZE+1) && readout_available();
}

static void layout_widget(u32 widget)
{
    /* Widget 13 is laid out first and may change without a dial event. */
    if (widget==DISP_EV_WIDGET && active_mode!=DISP_MODES && BYTE(DISPLAY_SCENE)==LCD_SCENE &&
        painted[DISP_LCD] && painted[DISP_LCD]!=lcd_readout() && readout_available()) {
        BYTE(EV_DESCRIPTOR)=1;
        for (u32 i=0;i<3;++i) BYTE(EV_CONTROLS+CONTROL_SIZE*i)=1;
    }
    /* C 1.70 hides both icon layers at index 20 when the button is up.
     * Restore just that case before layout applies the page and AF masks.
     * Keep the producer's separate flag 8 and widget exclusions intact. */
    if (widget==DISP_EV_WIDGET && BYTE(EV_TEXT) && BYTE(SNAPSHOT)!=ADJUST_EV &&
        BYTE(SNAPSHOT+0x3a)==ZERO_EV && readout_available() &&
        !CALL(0x1061dd6du,u32,u32)(8) && !CALL(0x1055503bu,u32,u32)(widget)) {
        BYTE(EV_CONTROLS+1)=1;
        BYTE(EV_CONTROLS+CONTROL_SIZE+1)=1;
    }
    CALL(0x10522ec9u,void,u32)(widget);
    if (widget==DISP_EV_WIDGET) {
        /* Nikon reuses the same objects for both outputs. Clear the last
         * position on this surface even when the new page hides the icon. */
        u32 scene=BYTE(DISPLAY_SCENE);
        if (scene!=LCD_SCENE && scene!=EVF_SCENE) return;
        enum disp_target target=scene==EVF_SCENE ? DISP_EVF : DISP_LCD;
        if (painted[target] && BYTE(EV_TEXT)) {
            position_readout(painted[target]);
            painted[target]=0;
        }
        if (BYTE(SNAPSHOT)!=ADJUST_EV && readout_visible()) BYTE(EV_TEXT+1)=1;
    }
}

static void submit_ev(u32 kind,u32 widget,u32 item,const char *text,u32 style)
{
    if (active_mode==DISP_MODES || kind!=13 || widget!=DISP_EV_WIDGET || item!=2) {
        CALL(0x10523b8du,void,u32,u32,u32,const char *,u32)(kind,widget,item,text,style);
        return;
    }
    /* Only the adjustment screen requests text itself. Undo our visibility
     * change before a later partial redraw can reuse the ordinary ISO area. */
    int adjusting=BYTE(SNAPSHOT)==ADJUST_EV;
    if (!adjusting) BYTE(EV_TEXT+1)=0;
    if (!readout_visible()) {
        if (adjusting) CALL(0x10523b8du,void,u32,u32,u32,const char *,u32)(kind,widget,item,text,style);
        return;
    }
    u32 layout=CALL(0x10620b9du,u32,void)();
    const struct readout_box *box=layout==0 ? lcd_readout() : layout==2 ? &evf : &evf_reduced;
    CALL(0x10523b8du,void,u32,u32,u32,const char *,u32)(COMPACT_FONT,widget,item,text,style);
    position_readout(box);
    painted[layout==0 ? DISP_LCD : DISP_EVF]=box;
}

static void install(void)
{
    if (text_hook==Z72_INLINE_MISMATCH) return;
    if (WORD(0x10949b30u+4*DISP_EV_WIDGET)!=0x105243cdu || WORD(0x10949b30u+4*ADJACENT_WIDGET)!=0x105243adu ||
        WORD(0x1094aa24u+4*DISP_EV_WIDGET)!=EV_DESCRIPTOR || WORD(EV_DESCRIPTOR+0x2c)!=EV_CONTROLS ||
        BYTE(EV_DESCRIPTOR+0x28)!=3) return;
    if (text_hook==Z72_INLINE_BUSY) text_hook=z72_inline_call_install(&text_site,(u32)submit_ev);
    if (text_hook==Z72_INLINE_READY)
        layout_hook=z72_inline_call_install(&layout_site,(u32)layout_widget);
}

void disp_exposure_update(void)
{
    enum disp_mode mode=WORD(0xb25519b8u);
    u32 output=z72_settled_output();
    /* Between photo scenes there is no settled output to query. Do not
     * turn that gap into an OFF/ON toggle and two full invalidations.
     * readout_available still checks the current page before painting. */
    if (!output && mode==DISP_PHOTO && active_mode==DISP_PHOTO &&
        z72_live_photo_ready() && z72_output_switching()) return;
    if (mode>=DISP_MODES || !output || !disp_exposure_active(disp_target_for(mode,output))) mode=DISP_MODES;
    if (mode!=DISP_MODES && layout_hook==Z72_INLINE_BUSY) install();
    if (layout_hook!=Z72_INLINE_READY || mode==active_mode) return;
    /* Rebuild the readout on a toggle even if the dial hasn't moved.
     * Keep the clear pass installed to erase the last painted position. */
    active_mode=mode;
    CALL(0x10554cf9u,void,void)();
}
