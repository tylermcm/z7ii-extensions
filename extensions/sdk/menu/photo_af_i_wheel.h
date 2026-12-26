/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_AF_I_WHEEL_H
#define Z72_PHOTO_AF_I_WHEEL_H
enum {
    AF_I_WHEEL_EVENTS=30, AF_I_WHEEL_STATE=2,
    AF_I_WHEEL_OPTIONS=0xb1824b80u, AF_I_WHEEL_ICONS=0xb2098464u,
    AF_I_WHEEL_TITLES=0xb2098478u, AF_I_WHEEL_SCENE=0xb202f644u,
    AF_I_WHEEL_MODEL=0xb202ee24u, AF_I_WHEEL_FIRST_KEY=0x41, AF_I_WHEEL_LAST_KEY=0x44
};

static unsigned short af_i_wheel_icons[AF_I_CHOICES];
static z72_u32 af_i_wheel_titles[AF_I_CHOICES];
static z72_u32 af_i_wheel_stock,af_i_wheel_count,af_i_wheel_index;
static z72_u32 wheel_ids[Z72_AF_MAX-Z72_AF_NATIVE];

static z72_u32 af_i_wheel_active(void)
{
    return !WORD(0xb25519b8u) && AF_I_BYTE(AF_I_APP_STATE)==AF_I_WHEEL_STATE &&
        WORD(AF_I_WHEEL_MODEL+0x14)==(z72_u32)af_i_wheel_icons &&
        WORD(0xb1823aacu)==AF_I_WHEEL_SCENE;
}

static z72_u32 af_i_wheel_available(void)
{
    if (AF_I_BYTE(AF_I_APP_STATE) ||
        !af_i_photo_af_tile(CALL(0x10601e77u,z72_u32,void)()) ||
        CALL(0x1063c7d5u,z72_u32,z72_u32)(0x168c)) return 0;
    return z72_photo_af_available_targets(0)!=0;
}

static z72_u32 af_i_wheel_gap(z72_u32 index)
{
    return index<af_i_wheel_stock && CALL(0x106075b1u,z72_u32,z72_u32)(index);
}

static z72_u32 af_i_wheel_step(z72_u32 key,z72_u32 steps)
{
    z72_u32 count=af_i_wheel_count,next=af_i_wheel_index,moves=0;
    z72_u32 stride=key==0x41 || key==0x44 ? count-1 : 1;
    for (z72_u32 step=0;step<steps;++step) {
        do {
            next+=stride;
            if (next>=count) next-=count;
            ++moves;
        } while (af_i_wheel_gap(next));
    }
    if (!moves) return 0;
    z72_u32 refresh_tile=next!=af_i_wheel_index &&
        (next>=af_i_wheel_stock || af_i_wheel_index>=af_i_wheel_stock);
    if (next!=af_i_wheel_index) {
        z72_u32 preset=next<af_i_wheel_stock ? 0 :
            wheel_ids[next-af_i_wheel_stock];
        if (preset ? !z72_photo_af_select(preset) : !z72_photo_af_leave_extensions()) return 0;
        if (!preset)
            CALL(0x10601c37u,void,z72_u32)(WORD(AF_I_WHEEL_OPTIONS+next*8));
        af_i_wheel_index=next;
    }
    for (z72_u32 move=0;move<moves;++move)
        CALL(0x1058be99u,void,z72_u32)(key);
    CALL(0x1058b30bu,void,void)();
    /* Changing between an extension and its backing row may produce no
     * property event. Rebuild the visible tile under the open wheel. */
    if (refresh_tile) Z72_I_NATIVE_EVENT(2);
    CALL(0x105c2ad1u,void,z72_u32)(0);
    return 1;
}

static void af_i_wheel_open(z72_u32 key)
{
    /* Stock photo AF wheel data builder. Keep its filtered options and put the
     * registered icon/title records in private arrays, beyond the stock count. */
    z72_u32 focus=CALL(0x1063c7d5u,z72_u32,z72_u32)(0x56b),index=0;
    unsigned char count=0;
    CALL(0x10607509u,void,z72_u32,unsigned char *)(focus,&count);
    if (!count || count>AF_I_STOCK ||
        !CALL(0x10606fc7u,z72_u32,z72_u32,z72_u32 *)(focus,&index) || index>=count) {
        CALL(0x105c44b7u,void,z72_u32)(key);
        return;
    }
    af_i_wheel_stock=count;
    z72_u32 selected=z72_photo_af_selected_target();
    for (z72_u32 i=0;i<count;++i) {
        af_i_wheel_icons[i]=HALF(AF_I_WHEEL_ICONS+2*i);
        af_i_wheel_titles[i]=WORD(AF_I_WHEEL_TITLES+4*i);
        if (selected==Z72_AF_WIDE_S && af_i_wheel_titles[i]==z72_photo_af_name(selected)) index=i;
        const struct z72_photo_af_area *style=z72_photo_af_base_style(af_i_wheel_titles[i]);
        if (!style) continue;
        af_i_wheel_titles[i]=style->base_label;
        af_i_wheel_icons[i]=(unsigned short)style->base_icon;
    }
    af_i_wheel_count=count+z72_photo_af_available_targets(wheel_ids);
    for (z72_u32 i=count;i<af_i_wheel_count;++i) {
        z72_u32 id=wheel_ids[i-count];
        if (id==selected) index=i;
        af_i_wheel_icons[i]=(unsigned short)z72_photo_af_icon(id);
        af_i_wheel_titles[i]=z72_photo_af_name(id);
    }
    af_i_wheel_index=index;
    WORD(AF_I_APP_STATE+0x80)=af_i_wheel_index;
    CALL(0x105c2a01u,void,z72_u32)(4);
    CALL(0x105c73d3u,void,z72_u32,z72_u32,z72_u32,z72_u32,z72_u32)(
        0x105c73f7u,0,0,(z72_u32)af_i_wheel_gap,0);
    WORD(AF_I_APP_STATE+0x84)=1;
    CALL(0x105c2a5du,void,z72_u32,const unsigned short *,z72_u32,z72_u32)(
        af_i_wheel_count,af_i_wheel_icons,0,0);
    CALL(0x1058b8c7u,void,z72_u32)(AF_I_WHEEL_SCENE);
    CALL(0x105c2c37u,void,const z72_u32 *)(af_i_wheel_titles);
    if (key) af_i_wheel_step(key,1);
    else CALL(0x105c2ad1u,void,z72_u32)(0);
}

static z72_u32 af_i_wheel_input(z72_u32 key)
{
    if (af_i_wheel_active())
        return af_i_wheel_step(key,CALL(0x10542629u,z72_u32,void)());
    if (!CALL(0x10604b0du,z72_u32,void)()) return 0;

    /* Enter the same native dial state as the root key handler. The regular
     * i-menu close, display updates, and dial animation still own the scene. */
    WORD(AF_I_APP_STATE+0x38)=key;
    CALL(0x105c0245u,void,void)();
    AF_I_BYTE(AF_I_APP_STATE)=AF_I_WHEEL_STATE;
    CALL(0x106b91a1u,void,z72_u32)(0x5f);
    CALL(0x1053ca5du,void,z72_u32,z72_u32)(0,0x100);
    for (z72_u32 display=0;display<2;++display) {
        CALL(0x1060d03fu,void,z72_u32)(display);
        CALL(0x105c07a3u,void,void)();
    }
    CALL(0x1060d03fu,void,z72_u32)(0);
    CALL(0x105c72ddu,void,void)();
    if (CALL(0x104a96ffu,z72_u32,void)()) WORD(AF_I_APP_STATE+0x38)=0;
    af_i_wheel_open(WORD(AF_I_APP_STATE+0x38));
    if (CALL(0x104a96ffu,z72_u32,void)()) {
        const void *model=CALL(0x104a9721u,const void *,z72_u32)(3);
        af_i_copy((void *)0xb12b6880u,model,0x50);
        WORD(AF_I_APP_STATE+0x8c)=CALL(0x104a9721u,z72_u32,z72_u32)(4);
    }
    CALL(0x1060d03fu,void,z72_u32)(0);
    return 0;
}

#define AF_I_WHEEL_KEY(key) \
    static z72_u32 af_i_wheel_##key(void) { return af_i_wheel_input(0x##key); }
AF_I_WHEEL_KEY(41)
AF_I_WHEEL_KEY(42)
AF_I_WHEEL_KEY(43)
AF_I_WHEEL_KEY(44)
#undef AF_I_WHEEL_KEY

#endif
