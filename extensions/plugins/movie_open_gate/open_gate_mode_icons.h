/* SPDX-License-Identifier: MIT */

#include "open_gate_icon_assets.h"
#include "open_gate_1372p_icon.h"
#include "open_gate_1372p_high_icons.h"

enum {
    OG_MOVIE_PAGE=0xb2bb9d88u, OG_MOVIE_CALLBACKS=0x1096824cu,
    OG_SIZE_CALLBACKS=0x10968288u,
    OG_I_APP=0xb1821964u, OG_I_MODEL=0xb20327b4u, OG_I_SIZE_SCENE=0x3fu,
    OG_I_FHD_HIGH=0xb1846fd4u, OG_I_FHD_NORMAL=0xb1846fe8u,
    OG_HUD=0xb181f3acu, OG_HUD_SIZE_CONTROL=0x18u
};

static u32 og_menu_icon(u32 choice)
{
    return og_icon_base+3u*(choice-1u);
}

static u32 og_i_badge(u32 choice)
{
    return og_menu_icon(choice)+1u;
}

static u32 og_movie_callbacks[5],og_size_callbacks[5];

static int og_fx_selected(void)
{
    return CALL(0x1063c7d5u,u32,u32)(0xc3du)==4u;
}

static int og_mode_selected(void)
{
    const u32 stage=load(&state);
    return load(&og_active_choice)<=OG_CHOICES && og_selected_stage(stage) && (!load(&og_i_requested) || stage==WIDE || stage==SUSPENDED) &&
        !load(&og_stock_requested) &&
        og_fx_selected() && og_size_preset()==og_active_rate()->preset;
}

static void og_size_page_init(const u32 *page)
{
    CALL(0x10592a49u,void,const u32 *)(page);
    if (!og_mode_selected()) return;
    const u32 item=OG_SIZE_ITEM+load(&og_active_choice)-1u;
    CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,0x1961u+og_active_rate()->preset,0);
    if (CALL(0x1063bf77u,u32,void)()!=1u)
        CALL(0x10638983u,void,const u32 *,u32)(page,item);
    CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,item,1);
}

static void og_movie_value(const u32 *page)
{
    CALL(0x10595c61u,void,const u32 *)(page);
    if (!og_mode_selected() || !page[9]) return;
    const int row=CALL(0x10638957u,int,const u32 *,u32)(page,0x1967u);
    if (row<0) return;
    const u32 widget=CALL(0x1063466du,u32,u32,u32,u32)(page[9],(u32)row,0);
    CALL(0x106361cdu,void,u32,u32)(widget,og_menu_icon(load(&og_active_choice)));
}

static u32 og_i_display_choice(void)
{
    const u32 wanted=load(&og_preference), stage=load(&state);
    const int arming=(stage==PRIME || stage==STARTING) && load(&og_i_requested) &&
        !load(&og_stock_requested) && load(&og_active_choice)==wanted;
    /* OK redraws the i root while the capture task can still be changing modes. */
    if (wanted && (load(&og_menu_pending)==wanted || arming) &&
        og_fx_selected() && og_size_preset()==og_rates[wanted].preset) return wanted;
    return og_mode_selected() ? load(&og_active_choice) : 0u;
}

static void og_i_icons(void)
{
    const u32 selected=og_i_display_choice();
    /* Native pairs are stored in descending rate order, in 20-byte records. */
    for (u32 choice=OG_25;choice<=OG_CHOICES;++choice) {
        const u32 high_slot=OG_I_FHD_HIGH-40u*(choice-1u), normal_slot=high_slot+20u;
        const u32 stock=0xccbu+4u*(choice-1u), image=og_i_badge(choice);
        const u32 high=WORD(high_slot), normal=WORD(normal_slot);
        if ((high==stock || high==image) && (normal==stock+2u || normal==image)) {
            const u32 wanted_high=choice==selected ? image : stock;
            const u32 wanted_normal=choice==selected ? image : stock+2u;
            if (high!=wanted_high) WORD(high_slot)=wanted_high;
            if (normal!=wanted_normal) WORD(normal_slot)=wanted_normal;
        }
    }
}

#include "open_gate_i_picker.h"

static u32 og_hud_choice(void)
{
    return WORD(OG_SHOOTING_MODE)==1u && load(&state)==WIDE && load(&wide_input) &&
        og_mode_selected() ? load(&og_active_choice) : 0u;
}

/* The native size producer resolves the foreground and outline together.
 * Replace only the stock icon pair for the active OG capture rate. */
static void og_hud_badge(u32 control,u32 foreground,u32 outline,u32 image,u32 shadow)
{
    const u32 choice=control==OG_HUD_SIZE_CONTROL ? og_hud_choice() : 0u;
    const u32 stock=0xcc7u+4u*choice;
    if (choice && (image==stock || image==stock+2u) && shadow==image+1u) {
        image=og_i_badge(choice);
        shadow=image+1u;
    }
    CALL(0x105238fdu,void,u32,u32,u32,u32,u32)(control,foreground,outline,image,shadow);
}

static const struct z72_inline_site og_hud_site={
    .site=0x105255fau,.original=0xf97ff7feu,.continuation=0xb57cbd08u,.island=0x100ffe30u
};
static enum z72_inline_result og_hud_hook;
static u32 og_hud_refresh_choice;

static void og_refresh_hud(void)
{
    if (WORD(OG_SHOOTING_MODE)!=1u || WORD(0xb202f728u)!=0xb1821b1cu) {
        og_hud_refresh_choice=0;
        return;
    }
    if (og_hud_hook==Z72_INLINE_BUSY)
        og_hud_hook=z72_inline_call_install(&og_hud_site,(u32)og_hud_badge);
    const u32 choice=og_hud_choice();
    if (og_hud_hook==Z72_INLINE_READY && choice!=og_hud_refresh_choice) {
        og_hud_refresh_choice=choice;
        CALL(0x1052556bu,void,void)();
    }
}

/* The SDK calls both sides on the same GUI task. */
int z72_c_photo_settings(void);
static void og_before_live(void)
{
    if (z72_c_photo_settings()) return;
    if (!WORD(OG_SHOOTING_MODE)) og_resume_after_photo=load(&og_preference)!=0;
    else if (og_resume_after_photo) {
        const u32 wanted=load(&og_preference);
        if (!wanted || og_restore_choice(&wanted,1)) og_resume_after_photo=0;
    }
    const u32 pending=load(&og_menu_pending);
    if (pending && pending==load(&og_preference) && og_start_live_choice(pending))
        store(&og_menu_pending,0u);
    og_i_icons();
}

static void og_after_live(void)
{
    const u32 stage=load(&state);
    if (WORD(0xb202f728u)==0xb1821b1cu && !load(&deadline)) {
        if (stage==PRIME && BYTE(MENU_RASTER)!=MENU_CLASS)
            store(&deadline,clock_us()+SWITCH_WINDOW_US);
        else if (stage==SUSPENDED) {
            if (!og_mode_selected() && !og_burst(load(&og_active_choice))) store(&og_stock_requested,1u);
            else if (profile() && geometry()==STOCK_VIEW && !BYTE(RAW_MOVIE_PHASE) && !BYTE(RAW_ENCODER_PHASE) &&
                     !WORD(PENDING_STOP) && four_slots()) {
                store(&deadline,clock_us()+SWITCH_WINDOW_US);
                og_i_request_reapply();
            }
        }
    }
    og_refresh_hud();
}

static const struct z72_icon_resource og_masks[]={
    {0x100,sizeof(og_icon_menu),{0,0},og_icon_menu},
    {0x100,sizeof(og_icon_foreground),{0,0},og_icon_foreground},
    {0x100,sizeof(og_icon_outline),{0,0},og_icon_outline},
    {0x100,sizeof(og_icon_menu30),{0,0},og_icon_menu30},
    {0x100,sizeof(og_icon_foreground30),{0,0},og_icon_foreground30},
    {0x100,sizeof(og_icon_outline30),{0,0},og_icon_outline30},
    {0x100,sizeof(og_icon_menu50),{0,0},og_icon_menu50},
    {0x100,sizeof(og_icon_foreground50),{0,0},og_icon_foreground50},
    {0x100,sizeof(og_icon_outline50),{0,0},og_icon_outline50},
};

static int og_icons_prepare(void)
{
    if (WORD(OG_SIZE_PAGE+0x10u)!=OG_SIZE_CALLBACKS || WORD(OG_SIZE_CALLBACKS)!=0x10592a49u ||
        WORD(OG_MOVIE_PAGE)!=0xfd0002u || WORD(OG_MOVIE_PAGE+0x10u)!=OG_MOVIE_CALLBACKS ||
        WORD(OG_MOVIE_CALLBACKS+16u)!=0x10595c61u || WORD(0x116cb6a0u)!=0xb1846ec8u ||
        WORD(OG_I_FHD_HIGH)!=0xccbu || WORD(OG_I_FHD_NORMAL)!=0xccdu ||
        WORD(0x10949b30u+4*OG_HUD_SIZE_CONTROL)!=0x1052556bu ||
        WORD(0x1094aa24u+4*OG_HUD_SIZE_CONTROL)!=OG_HUD ||
        WORD(OG_HUD+0x2cu)!=0xb181f34cu) return 0;

    if (!og_i_prepare()) return 0;
    void (*const copy)(void *,const void *,u32)=CALL(0x10360facu,void,void *,const void *,u32);
    copy(og_movie_callbacks,(const void *)OG_MOVIE_CALLBACKS,sizeof(og_movie_callbacks));
    copy(og_size_callbacks,(const void *)OG_SIZE_CALLBACKS,sizeof(og_size_callbacks));
    og_movie_callbacks[4]=(u32)og_movie_value;
    og_size_callbacks[0]=(u32)og_size_page_init;
    return 1;
}

static void og_icons_install(void)
{
    WORD(OG_MOVIE_PAGE+0x10u)=(u32)og_movie_callbacks;
    WORD(OG_SIZE_PAGE+0x10u)=(u32)og_size_callbacks;
    og_hud_hook=z72_inline_call_install(&og_hud_site,(u32)og_hud_badge);
}
