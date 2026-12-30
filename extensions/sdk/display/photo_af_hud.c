/* SPDX-License-Identifier: MIT */
#include "photo_af.h"
#include "display_state.h"
#include "live_draw.h"
#include "photo_af_badge.h"
#include "work_buffer.h"
#define WORD Z72_DISPLAY_WORD
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum { AF_ICON_PAINTER=0x10650bd1u };

enum { AF_HUD_AF=0xb181dedcu, AF_HUD_CONTROL=0xb181de7cu,
       AF_HUD_OUTPUT=0xb181d3a4u, AF_HUD_SNAPSHOT=0xb202be70u,
       AF_DIAL_MODE=0xb1811ee9u, AF_DIAL_AF_MODE=12, AF_HUD_DIAL_STATE=0xb };

int z72_photo_af_hud_ready(void)
{
    return WORD(0x1094aa30u)==AF_HUD_AF && WORD(0x10949b3cu)==0x10523a87u &&
        WORD(AF_HUD_AF+0x2c)==AF_HUD_CONTROL && Z72_DISPLAY_BYTE(AF_HUD_AF+0x28)==2;
}

static z72_u32 selected_icon,selected_outline,selected_badge,output_before,bank_before;

static z72_u32 af_hud_dial_held(void)
{
    return Z72_DISPLAY_BYTE(AF_HUD_SNAPSHOT)==AF_HUD_DIAL_STATE &&
        Z72_DISPLAY_BYTE(AF_DIAL_MODE)==AF_DIAL_AF_MODE &&
        !Z72_DISPLAY_BYTE(0xb1821b18u) && WORD(0xb202f728u)==0xb1821b1cu;
}

struct af_hud_icon { z72_u32 foreground,outline,badge; };

static struct af_hud_icon af_hud_dial_icon(void)
{
    if (!z72_af_available(bank_before)) return (struct af_hud_icon){0};
    if (selected_icon) return (struct af_hud_icon){selected_icon,selected_outline,selected_badge};

    /* Reuse the shared stock HUD masks; the highlighted widget normally
     * indexes these through the native dial's cached area selection. */
    z72_u32 area=z72_af_area(bank_before);
    z72_u32 index=area<=3 ? area : 0;
    if (area==4) {
        z72_u32 subject=z72_af_subject(bank_before,area);
        index=subject==1 || subject==2 ? 5+subject : 4;
    } else if (area==6) {
        z72_u32 subject=z72_af_subject(bank_before,area);
        index=subject==1 || subject==2 ? 7+subject : 5;
    }
    return (struct af_hud_icon){HALF(0x1094a438u+2*index),HALF(0x1094a44cu+2*index),selected_badge};
}

static struct af_hud_icon af_hud_selection(z72_u32 icon,z72_u32 outline,z72_u32 held)
{
    if (bank_before!=z72_af_bank() || !z72_live_display_state(bank_before)) return (struct af_hud_icon){0};
    if (held && z72_photo_af_available_targets(0)) return af_hud_dial_icon();
    if (selected_icon || selected_badge) {
        /* Only replace the native AF-area foreground and its matching outline. */
        for (z72_u32 row=0;row<Z72_AF_NATIVE;row++)
            if (WORD(icon+8)==HALF(0x1094a438u+2*row) &&
                WORD(outline+8)==HALF(0x1094a44cu+2*row))
                return (struct af_hud_icon){selected_icon,selected_outline,selected_badge};
    }
    return (struct af_hud_icon){0};
}

/* LCD and EVF retain separate canvases across eye-sensor switches. */
static z72_u32 painted_icon[2];

static z72_u32 af_hud_key(struct af_hud_icon selection)
{
    return selection.foreground|(selection.badge<<16);
}

static int af_hud_draw_badge(z72_u32 outline,z72_u32 badge)
{
    z72_u32 a=WORD(outline+0x10),b=WORD(outline+0x14);
    int x=(short)a,y=(short)(a>>16),width=(short)b-x,height=(short)(b>>16)-y;
    if (x<0 || y<0 || width<BADGE_W || height<BADGE_H) return 0;
    struct z72_buffer tile={0};
    unsigned bytes=BADGE_W*BADGE_H*sizeof(z72_u32);
    if (!z72_buffer_acquire_local(&tile,bytes,64,0)) return 0;
    af_badge_pixels((z72_u32 *)tile.data,badge);
    CALL(0x1034f9edu,void,const void *,z72_u32)(tile.data,bytes);
    /* Same synchronous texture command as the AF picker. Use the active
     * canvas and the original outline's centre, including EVF offsets. */
    z72_u32 image[23]={0};
    image[1]=1;
    image[2]=(z72_u32)tile.data;
    image[5]=BADGE_W|(BADGE_H<<16);
    image[6]=(x+(width-BADGE_W)/2)|((y+(height-BADGE_H)/2)<<16);
    image[7]=image[6]+image[5];
    image[16]=360;
    image[19]=BADGE_W;
    image[20]=BADGE_H;
    CALL(0x10739985u,void,void)();
    CALL(0x105aa2dbu,void,const z72_u32 *)(image);
    CALL(0x105a8b47u,void,void)();
    CALL(0x10739989u,void,void)();
    z72_buffer_release(&tile);
    return 1;
}

static void af_hud_erase(z72_u32 outline)
{
    /* The native outline rectangle contains both bitmaps in every layout.
     * Its owner supplies the active LCD/EVF buffer and clipping. */
    z72_u32 backdrop[24];
    for (z72_u32 i=0;i<24;++i) backdrop[i]=WORD(outline+4*i);
    backdrop[1]=6;
    backdrop[2]=0;
    backdrop[3]=6;
    backdrop[13]=2; /* Direct RGBA. Alpha zero clears without a fill. */
    backdrop[14]=0;
    backdrop[17]=1;
    CALL(0x106eefb3u,void,z72_u32 *)(backdrop);
}

static void af_hud_draw_layer(z72_u32 object,z72_u32 replacement)
{
    z72_u32 asset=WORD(object+8),alternate=WORD(object+0xe4);
    if (replacement) {
        WORD(object+8)=replacement;
        /* The native sprite renderer can otherwise select the alternate
         * resource at +0xe8 after our bitmap ID has been chosen. */
        WORD(object+0xe4)=0;
    }
    WORD(object+0x44)=1;
    CALL(AF_ICON_PAINTER,void,z72_u32)(object);
    if (replacement) {
        WORD(object+8)=asset;
        WORD(object+0xe4)=alternate;
    }
}

static void af_hud_paint(z72_u32 object)
{
    z72_u32 outline=WORD(AF_HUD_CONTROL+0x24),icon=WORD(AF_HUD_CONTROL+0x54);
    z72_u32 owner=WORD(object+0x48),painter=(z72_u32)af_hud_paint;
    if ((owner!=0xb202ce28u && owner!=0xb202cfb8u) || !outline || !icon ||
        (object!=outline && object!=icon) || !WORD(object+0x44) ||
        WORD(outline+0x48)!=owner || WORD(icon+0x48)!=owner ||
        WORD(outline+0x4c)!=painter || WORD(icon+0x4c)!=painter ||
        !WORD(icon+0x28) || WORD(icon+0xc) || WORD(outline+0xc)) {
        CALL(AF_ICON_PAINTER,void,z72_u32)(object);
        return;
    }

    struct af_hud_icon selection=af_hud_selection(icon,outline,af_hud_dial_held());

    /* Paint the overlapping layers together. A dirty callback for either
     * layer consumes the pair, even when the native list has only one dirty. */
    af_hud_erase(outline);
    if (!selection.badge || !af_hud_draw_badge(outline,selection.badge)) {
        if (WORD(outline+0x28)) af_hud_draw_layer(outline,selection.outline);
        af_hud_draw_layer(icon,selection.foreground);
        selection.badge=0;
    }
    WORD(outline+0x44)=0;
    WORD(icon+0x44)=0;
    painted_icon[owner==0xb202cfb8u]=af_hud_key(selection);
    if (!af_hud_key(selection)) {
        WORD(icon+0x4c)=AF_ICON_PAINTER;
        WORD(outline+0x4c)=AF_ICON_PAINTER;
    }
}

void z72_photo_af_hud_before(void)
{
    output_before=WORD(AF_HUD_OUTPUT)&7u;
    bank_before=z72_af_bank();
    z72_u32 target;
    selected_icon=z72_photo_af_sync_hud(bank_before,&target);
    selected_badge=af_badge_selection(bank_before,target);
    selected_outline=z72_photo_af_outline(selected_icon);
}

int z72_photo_af_hud_queue(void)
{
    z72_u32 output=WORD(AF_HUD_OUTPUT)&7u,scene=Z72_DISPLAY_BYTE(0xb181da91u);
    if (z72_photo_af_count()==Z72_AF_NATIVE) return 0;
    z72_u32 held=af_hud_dial_held();
    if (output!=output_before || !((output==1 && !scene) || (output==4 && scene==2)) ||
        !z72_live_display_state(bank_before) || Z72_DISPLAY_BYTE(0xb1821b18u) || WORD(0xb202f728u)!=0xb1821b1cu ||
        (!held && Z72_DISPLAY_BYTE(AF_HUD_SNAPSHOT)) || WORD(0xb181dabcu)) return 0;
    z72_u32 menu=Z72_DISPLAY_BYTE(0xb1824f0cu),playback=Z72_DISPLAY_BYTE(0xb1828174u);
    if ((menu>=1 && menu<=3) || (playback>=1 && playback<=3)) return 0;

    z72_u32 outline=WORD(AF_HUD_CONTROL+0x24),icon=WORD(AF_HUD_CONTROL+0x54);
    if (!outline || !icon) return 0;
    z72_u32 owner=output==1 ? 0xb202ce28u : 0xb202cfb8u;
    if (WORD(outline+0x48)!=owner || WORD(icon+0x48)!=owner) return 0;
    z72_u32 painter=(z72_u32)af_hud_paint;
    z72_u32 foreground_painter=WORD(icon+0x4c),outline_painter=WORD(outline+0x4c);
    if (!WORD(icon+0x28) || WORD(icon+0xc) || WORD(outline+0xc)) return 0;
    z72_u32 selection=af_hud_key(af_hud_selection(icon,outline,held));
    if (foreground_painter!=painter || outline_painter!=painter) {
        if (!selection ||
            (foreground_painter!=painter && foreground_painter!=AF_ICON_PAINTER) ||
            (outline_painter!=painter && outline_painter!=AF_ICON_PAINTER)) return 0;
    } else if (selection && painted_icon[output==4]==selection) return 0;

    WORD(icon+0x4c)=painter;
    WORD(outline+0x4c)=painter;
    WORD(icon+0x44)=1;
    WORD(outline+0x44)=1;
    WORD(owner+0x44)=1;
    return 1;
}

void z72_photo_af_hud_after(void)
{
    if (z72_photo_af_hud_queue() && !z72_display_work_pending() && CALL(0x1052336bu,z72_u32,void)() &&
        (WORD(AF_HUD_OUTPUT)&7u)==output_before && CALL(0x1052273fu,z72_u32,void)() &&
        !z72_display_work_pending())
        z72_overlay_present();
}
