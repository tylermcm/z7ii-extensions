/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_AF_I_WHEEL_H
#define Z72_PHOTO_AF_I_WHEEL_H
enum {
    AF_I_WHEEL_EVENTS=30, AF_I_WHEEL_STATE=2,
    AF_I_WHEEL_OPTIONS=0xb1824b80u, AF_I_WHEEL_ICONS=0xb2098464u,
    AF_I_WHEEL_TITLES=0xb2098478u, AF_I_WHEEL_SCENE=0xb202f644u,
    AF_I_MOVIE_OPTIONS=0xb1824bc8u, AF_I_MOVIE_ICONS=0xb209849cu, AF_I_MOVIE_TITLES=0xb20984acu,
    AF_I_WHEEL_MODEL=0xb202ee24u, AF_I_WHEEL_FIRST_KEY=0x41, AF_I_WHEEL_LAST_KEY=0x44
};

static unsigned short af_i_wheel_icons[AF_I_CHOICES];
static z72_u32 af_i_wheel_titles[AF_I_CHOICES];
static unsigned char af_i_wheel_order[AF_I_CHOICES];
static z72_u32 af_i_wheel_stock,af_i_wheel_count,af_i_wheel_index,wheel_bank;
static z72_u32 wheel_ids[Z72_AF_MAX-Z72_AF_NATIVE];

static z72_u32 af_i_wheel_active(void)
{
    return AF_I_BYTE(AF_I_APP_STATE)==AF_I_WHEEL_STATE && wheel_bank==z72_af_bank() &&
        WORD(AF_I_WHEEL_MODEL+0x14)==(z72_u32)af_i_wheel_icons &&
        WORD(0xb1823aacu)==AF_I_WHEEL_SCENE;
}

static z72_u32 af_i_wheel_available(void)
{
    if (AF_I_BYTE(AF_I_APP_STATE) ||
        !af_i_tile(CALL(0x10601e77u,z72_u32,void)())) return 0;
    return z72_photo_af_available_targets(0)!=0;
}

static z72_u32 af_i_wheel_gap(z72_u32 index)
{
    if (index>=af_i_wheel_count) return 0;
    z72_u32 row=af_i_wheel_order[index];
    return row<af_i_wheel_stock && CALL(wheel_bank ? 0x10607905u : 0x106075b1u,z72_u32,z72_u32)(row);
}

static z72_u32 af_i_wheel_step(z72_u32 key,z72_u32 steps)
{
    if (wheel_bank!=z72_af_bank()) return 0;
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
    z72_u32 row=af_i_wheel_order[next];
    z72_u32 refresh_tile=next!=af_i_wheel_index &&
        (row>=af_i_wheel_stock || af_i_wheel_order[af_i_wheel_index]>=af_i_wheel_stock);
    if (next!=af_i_wheel_index) {
        z72_u32 preset=row<af_i_wheel_stock ? 0 : wheel_ids[row-af_i_wheel_stock];
        if (preset ? !z72_photo_af_select(wheel_bank,preset) : !z72_photo_af_leave_extensions(wheel_bank)) return 0;
        if (!preset)
            z72_af_set_native(wheel_bank,WORD((wheel_bank ? AF_I_MOVIE_OPTIONS : AF_I_WHEEL_OPTIONS)+row*8));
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
    /* Keep each native wheel's filtered options and group the photo dynamic sizes. */
    z72_u32 bank=z72_af_bank(),index=0;
    if (bank==Z72_AF_SWITCHING) return;
    unsigned char count=0;
    int found;
    if (bank==Z72_AF_MOVIE) {
        CALL(0x10607895u,void,unsigned char *)(&count);
        found=count && count<=AF_I_MOVIE_STOCK && CALL(0x106075c1u,z72_u32,z72_u32 *)(&index);
    } else {
        z72_u32 focus=z72_af_focus(bank);
        CALL(0x10607509u,void,z72_u32,unsigned char *)(focus,&count);
        found=count && count<=AF_I_STOCK && CALL(0x10606fc7u,z72_u32,z72_u32,z72_u32 *)(focus,&index);
    }
    if (!found || index>=count) {
        CALL(bank ? 0x105c6827u : 0x105c44b7u,void,z72_u32)(key);
        return;
    }
    wheel_bank=bank;
    af_i_wheel_stock=count;
    z72_u32 selected=z72_photo_af_selected_target(),after_dynamic=0;
    z72_u32 title_table=bank ? AF_I_MOVIE_TITLES : AF_I_WHEEL_TITLES;
    z72_u32 icon_table=bank ? AF_I_MOVIE_ICONS : AF_I_WHEEL_ICONS;
    for (z72_u32 i=0;i<count;++i) {
        z72_u32 title=WORD(title_table+4*i);
        if (selected==Z72_AF_WIDE_S && title==z72_photo_af_name(selected)) index=i;
        if (bank==Z72_AF_MOVIE) continue;
        const struct z72_photo_af_area *style=z72_photo_af_base_style(title);
        if (style && style->target==Z72_AF_DYNAMIC_M) after_dynamic=i+1;
    }
    z72_u32 extras=z72_photo_af_available_targets(wheel_ids);
    af_i_wheel_count=count+extras;
    for (z72_u32 i=0;i<extras;++i)
        if (wheel_ids[i]==selected) index=count+i;
    z72_photo_af_dial_order(af_i_wheel_order,count,wheel_ids,extras,after_dynamic);
    for (z72_u32 i=0;i<af_i_wheel_count;++i) {
        z72_u32 row=af_i_wheel_order[i];
        if (row==index) af_i_wheel_index=i;
        if (row<count) {
            z72_u32 title=WORD(title_table+4*row);
            const struct z72_photo_af_area *style=bank==Z72_AF_PHOTO ? z72_photo_af_base_style(title) : 0;
            af_i_wheel_titles[i]=style ? style->base_label : title;
            af_i_wheel_icons[i]=style ? (unsigned short)style->base_icon : HALF(icon_table+2*row);
        } else {
            z72_u32 id=wheel_ids[row-count];
            af_i_wheel_titles[i]=z72_photo_af_name(id);
            af_i_wheel_icons[i]=(unsigned short)z72_photo_af_icon(id);
        }
    }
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
