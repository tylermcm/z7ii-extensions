/* SPDX-License-Identifier: MIT */

enum {
    OG_I_WHEEL_MODEL=0xb202ee24u, OG_I_WHEEL_SCENE=0xb202f644u,
    OG_I_WHEEL_CURRENT=0xb1823aacu, OG_I_WHEEL_STOCK_ICONS=0xb184fe8cu,
    OG_I_WHEEL_STOCK_TITLES=0xb184ff2cu, OG_I_WHEEL_STOCK_HINTS=0xb184fef0u,
    OG_I_WHEEL_STOCK_QUALITY=0xb202ee40u, OG_I_WHEEL_COUNT=OG_SIZE_ROWS+1u
};

static unsigned short og_i_wheel_icons[OG_I_WHEEL_COUNT];
static u32 og_i_wheel_titles[OG_I_WHEEL_COUNT],og_i_wheel_hints[OG_I_WHEEL_COUNT];
static u32 og_i_wheel_quality[OG_I_WHEEL_COUNT][5];
static u32 og_i_wheel_new_quality;

static int og_i_wheel_ready(void)
{
    return WORD(0x116d1600u)==0x105c5db3u &&
        WORD(OG_I_WHEEL_STOCK_TITLES+4u*OG_SIZE_FHD25)==0x6e8u &&
        WORD(0x1178a43cu+4u*OG_SIZE_FHD25)==0x1176d96cu;
}

static int og_i_stock_wheel(void)
{
    return BYTE(OG_I_APP)==2u && WORD(OG_I_WHEEL_CURRENT)==OG_I_WHEEL_SCENE &&
        BYTE(OG_I_WHEEL_SCENE)==3u && WORD(OG_I_WHEEL_SCENE+0x10u)==OG_I_WHEEL_MODEL &&
        CALL(0x106020edu,u32,void)()==OG_I_SIZE_SCENE;
}

static int og_i_wheel_active(void)
{
    return og_i_stock_wheel() && WORD(OG_I_WHEEL_MODEL+0x14u)==(u32)og_i_wheel_icons;
}

static void og_i_wheel_draw(void)
{
    const u32 index=WORD(OG_I_WHEEL_MODEL+8u);
    CALL(0x1058b30bu,void,void)();
    CALL(0x105c2c9bu,void,u32)(og_i_wheel_titles[index]);
}

static int og_i_wheel_extend(void)
{
    if (og_i_wheel_active()) return 1;
    if (!og_i_stock_wheel() || WORD(OG_I_WHEEL_MODEL)!=OG_SIZE_ROWS ||
        WORD(OG_I_WHEEL_MODEL+0x14u)!=OG_I_WHEEL_STOCK_ICONS ||
        WORD(OG_I_WHEEL_MODEL+0x18u)!=OG_I_WHEEL_STOCK_QUALITY ||
        WORD(OG_I_WHEEL_MODEL+8u)>=OG_SIZE_ROWS) return 0;

    void (*const copy)(void *,const void *,u32)=CALL(0x10360facu,void,void *,const void *,u32);
    copy(og_i_wheel_icons,(const void *)OG_I_WHEEL_STOCK_ICONS,OG_SIZE_ROWS*sizeof(og_i_wheel_icons[0]));
    copy(og_i_wheel_titles,(const void *)OG_I_WHEEL_STOCK_TITLES,OG_SIZE_ROWS*sizeof(og_i_wheel_titles[0]));
    copy(og_i_wheel_hints,(const void *)OG_I_WHEEL_STOCK_HINTS,OG_SIZE_ROWS*sizeof(og_i_wheel_hints[0]));
    copy(og_i_wheel_quality,(const void *)OG_I_WHEEL_STOCK_QUALITY,OG_SIZE_ROWS*sizeof(og_i_wheel_quality[0]));
    og_i_wheel_icons[OG_SIZE_ROWS]=OG_ICON_FOREGROUND;
    og_i_wheel_titles[OG_SIZE_ROWS]=og_wheel_title;
    og_i_wheel_hints[OG_SIZE_ROWS]=og_i_wheel_hints[OG_SIZE_FHD25];
    og_i_wheel_new_quality=!!CALL(0x1063c7d5u,u32,u32)(0xc04u);

    /* Scene, pools and widgets already exist. Only extend the data arrays. */
    WORD(OG_I_APP+0x1cu)=(u32)og_i_wheel_titles;
    WORD(OG_I_WHEEL_MODEL+0x10u)=(u32)og_i_wheel_hints;
    WORD(OG_I_WHEEL_MODEL+0x14u)=(u32)og_i_wheel_icons;
    WORD(OG_I_WHEEL_MODEL+0x18u)=(u32)og_i_wheel_quality;
    WORD(OG_I_WHEEL_MODEL)=OG_I_WHEEL_COUNT;
    if (og_mode_selected()) WORD(OG_I_WHEEL_MODEL+8u)=OG_SIZE_ROWS;
    return 1;
}

static int og_i_wheel_gap(u32 index)
{
    return index<OG_SIZE_ROWS && CALL(0x105c5d43u,u32,u32)(index);
}

static void og_i_wheel_move(u32 key,u32 count)
{
    u32 index=WORD(OG_I_WHEEL_MODEL+8u);
    if (key==0x41u || key==0x42u) {
        const u32 stride=key==0x41u ? OG_I_WHEEL_COUNT-1u : 1u;
        if (count>OG_I_WHEEL_COUNT) count=OG_I_WHEEL_COUNT;
        for (u32 step=0;step<count;++step) {
            do {
                index=(index+stride)%OG_I_WHEEL_COUNT;
            } while (og_i_wheel_gap(index));
        }
        WORD(OG_I_WHEEL_MODEL+8u)=index;
    } else if (index>=7u && index<=11u && (count&1u)) {
        og_i_wheel_new_quality^=1u;
        for (u32 i=7u;i<=11u;++i) {
            og_i_wheel_icons[i]=HALF(0xb184feaau+4u*i+2u*og_i_wheel_new_quality);
            og_i_wheel_quality[i][2]=og_i_wheel_new_quality;
        }
    }
    og_i_wheel_draw();
}

static void og_i_wheel_step(u32 key)
{
    og_i_wheel_move(key,CALL(0x10542629u,u32,void)());
}

static int og_i_wheel_input(u32 key,int root)
{
    if (root) {
        if (!CALL(0x10604b0du,u32,void)()) return 0;
        WORD(OG_I_APP+0x38u)=0;
        CALL(0x105c0263u,void,u32)(2);
    }
    if (!og_i_wheel_extend()) return 0;
    og_i_wheel_move(key,root ? 1u : CALL(0x10542629u,u32,void)());
    return 1;
}

static u32 og_i_wheel_confirm(void)
{
    const u32 index=WORD(OG_I_WHEEL_MODEL+8u);
    if (index>=OG_I_WHEEL_COUNT || og_i_wheel_gap(index)) return 0;
    if (index==OG_SIZE_ROWS) {
        const u32 preset=og_size_preset();
        const int reapply=load(&state)==IDLE && preset==OG_SIZE_FHD25;
        if (og_i_wheel_gap(OG_SIZE_FHD25) || !og_i_arm() || !og_confirm_choice()) return 0;
        WORD(OG_I_WHEEL_MODEL+8u)=OG_SIZE_FHD25;
        const u32 result=Z72_I_NATIVE_INPUT(0x1bu);
        /* Use the same stock picker as selecting 1080/25p from this dial. */
        if (preset!=OG_SIZE_FHD25)
            CALL(OG_SIZE_FHD25_PICK,u32,u32,u32,u32,u32)(0,0,0,0);
        store(&og_i_refresh_pending,1u);
        if (reapply) og_i_request_reapply();
        return result;
    }
    const u32 stage=load(&state);
    if (load(&og_preference) && !og_save_choice(0)) return 0;
    if (og_selected_stage(stage)) store(&og_stock_requested,1u);
    CALL(0x105c0263u,void,u32)(0);
    const u32 table=WORD(0x1178a43cu+4u*index);
    CALL(WORD(table+6u*16u+4u),u32,u32,u32,u32,u32)(0,0,0,0);
    if (index>=7u && index<=11u && og_i_wheel_new_quality!=!!CALL(0x1063c7d5u,u32,u32)(0xc04u))
        CALL(0x1063c7e1u,void,u32,u32)(0xc04u,og_i_wheel_new_quality);
    if (stage==WIDE && index==OG_SIZE_FHD25) og_i_request_reapply();
    return 0;
}
