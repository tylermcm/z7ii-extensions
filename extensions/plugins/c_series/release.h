/* SPDX-License-Identifier: MIT */
/* C 1.70. The adjustment app and photo i-menu share the release value
 * table (0x2e), but use different scene IDs and display descriptors. */
#include "feature_labels.h"
#include "icons.h"
#include "live_draw.h"
#include "display_state.h"
#include "photo_menu.h"
#include "setup_switch.h"
enum {
    VALUES=0xb20327b4u, CURSOR=0xb1824564u, VIEW=0xb1824270u,
    RELEASE_PAGE=0x2e, DEDICATED=0x1e, PHOTO_I=0x4f,
    FIRST_C=4, TIMER=7, CHOICES=8
};
#define HALF(a) (*(volatile unsigned short *)(a))
static u32 release_ready;
static const struct z72_feature_setup photo_entry;
static u32 icon_base,page_label;
static u32 names[CHOICES]={0x460,0x463,0x462,0x742,0,0,0,0x23e};
static void bind_resources(u32 first,u32 icon)
{
    icon_base=icon;
    for (u32 i=0;i<3;++i) names[FIRST_C+i]=first+i;
}
static u32 current_choice(void)
{
    u32 choice=LOAD(enabled);
    if (choice) return FIRST_C+choice-1;
    u32 raw=CALL(0x10604e17u,u32,u32,u32,u32)(z72_photo_property(8),
                z72_photo_property(0x209),z72_photo_property(0x20a));
    return raw==4 ? TIMER : raw;
}

static u32 choice_icon(u32 index)
{
    static const u32 icons[]={0x11ed,0x1474,0x1465,0x1467};
    if (index<FIRST_C) return icons[index];
    if (index<TIMER) return icon_base+index-FIRST_C;
    u32 delay=z72_photo_property(0x111b);
    return 0xe87+(delay<4 ? delay : 2);
}

static u32 choice_value(void) { return choice_icon(current_choice()); }

static const unsigned short *burst_title(u32 lang,u32 index)
{
    static const unsigned short *const labels[]={u"C30",u"C60",u"C120"};
    (void)lang;
    return labels[index];
}

static const struct z72_icon_resource masks[]={
    {0x100,sizeof(c30_png),{0,0},c30_png},
    {0x100,sizeof(c60_png),{0,0},c60_png},
    {0x100,sizeof(c120_png),{0,0},c120_png}
};
static const struct z72_menu_resources resources={
    .labels=3,.icons=3,.label=burst_title,.images=masks,.bind=bind_resources
};

/* Widget 53 owns the two stock release sprites, including their LCD and
 * EVF rectangles. In the internal movie session Nikon hides both layers.
 * Use the movie information page mask there, retaining HDMI REC/STBY
 * priority when its first three LCD controls occupy the same position. */
enum { RELEASE_WIDGET=53, RELEASE_CONTROLS=0xb1820a14u, MOVIE_INFO=24 };
static u32 live_choice(void)
{
    u32 movie=BYTE(0xb202beb0u),scene=BYTE(0xb181da91u);
    if ((scene!=0 && scene!=2) || movie>1 || (movie && !owns())) return 0;
    return LOAD(enabled);
}

static int movie_release_visible(void)
{
    if (!z72_live_display_state(1)) return 0;
    if (!BYTE(0xb181da91u)) {
        for (u32 i=0;i<3;++i)
            if (BYTE(0xb18204d5u+48*i) || BYTE(0xb18206b5u+48*i)) return 0;
    }
    /* The native exclusion query checks the first control's dirty byte. */
    u32 control=WORD(WORD(0x1094aa24u+4*MOVIE_INFO)+0x2c);
    u32 dirty=BYTE(control);
    Z72_DISPLAY_BYTE(control)=1;
    u32 hidden=CALL(0x10522db1u,u32,u32)(MOVIE_INFO);
    Z72_DISPLAY_BYTE(control)=dirty;
    return !hidden;
}

static void layout_release_icon(u32 widget)
{
    static u32 last;
    u32 choice=live_choice(),movie=BYTE(0xb202beb0u);
    u32 scene=BYTE(0xb181da91u);
    if ((!choice && !last) || (scene!=0 && scene!=2) ||
        !WORD(RELEASE_CONTROLS+0x24) || !WORD(RELEASE_CONTROLS+0x54)) {
        CALL(0x10522ec9u,void,u32)(widget);
        return;
    }
    u32 show=choice && movie && movie_release_visible();
    u32 key=choice ? choice|(movie<<4)|(show<<5)|(scene<<8) : 0;
    int changed=key!=last;
    last=key;
    if (changed) {
        /* The factory release property need not change between C modes.
         * Dirty both layers so the normal clear pass removes the old pair. */
        for (u32 i=0;i<2;++i) {
            u32 c=RELEASE_CONTROLS+48*i;
            Z72_DISPLAY_BYTE(c)=1;
            Z72_DISPLAY_BYTE(c+1)=!movie;
        }
        if (!movie) CALL(0x1055503bu,u32,u32)(widget);
        CALL(0x10555007u,void,u32)(widget);
    }
    CALL(0x10522ec9u,void,u32)(widget);
    if (show) {
        Z72_DISPLAY_BYTE(RELEASE_CONTROLS+1)=1;
        Z72_DISPLAY_BYTE(RELEASE_CONTROLS+49)=1;
        CALL(0x10555007u,void,u32)(widget);
    }
}

/* Intercept the widget's visibility call, before the stock release index
 * check. A movie snapshot need not contain a valid photo release index. */
static u32 draw_release_icon(u32 widget)
{
    u32 visible=CALL(0x10523785u,u32,u32)(widget);
    u32 choice=live_choice();
    if (!visible || !choice) return visible;
    /* The H+ shadow is shaped like H+. Use Nikon's solid 68x36 backing. */
    CALL(0x105238fdu,void,u32,u32,u32,u32,u32)(widget,1,0,icon_base+choice-1,0x11a9);
    return 0;
}

/* Keep the stock title, footer, outline and hit-testing widgets. Layout
 * 9 indexes tiles at 3+cursor. The extra three slots use the same IDs in
 * both displays, with independent widget storage for each display. */
struct release_page {
    u32 header[3],entries[16][2],title[5],text[9],names[CHOICES][5],icons[CHOICES][5];
    u32 tiles[CHOICES][5],specs[CHOICES][9],rect[CHOICES][4][2],outline[CHOICES][6];
};
static struct release_page pages[2];

static void copy_words(u32 *dest,const u32 *source,u32 words)
{
    for (u32 i=0;i<words;++i) dest[i]=source[i];
}

static u32 build_page(struct release_page *page,u32 scene,u32 stock)
{
    const u32 (*entries)[2]=(const void *)stock;
    page->header[0]=scene|(9u<<8);
    page->header[1]=(u32)page->entries;
    page->header[2]=16;
    copy_words(page->entries[15],entries[15],2);
    const u32 *title=(const void *)entries[0][0];
    copy_words(page->text,(const void *)title[0],9);
    page->title[0]=(u32)page->text;
    page->entries[0][0]=(u32)page->title;
    page->entries[0][1]=1;
    const u32 *tile=(const void *)entries[3][0],*spec=(const void *)tile[1];
    for (u32 i=0;i<CHOICES;++i) {
        u32 original=i<FIRST_C ? i : i==TIMER ? 4 : 3;
        copy_words(page->names[i],(const u32 *)page->text[1]+original*5,5);
        copy_words(page->icons[i],(const u32 *)spec[1]+original*5,5);
        page->names[i][0]=page->icons[i][0]=i;
        if (i>=FIRST_C && i<TIMER) {
            page->names[i][2]=names[i];
            page->icons[i][2]=icon_base+i-FIRST_C;
        }
        if (i==TIMER) page->icons[i][2]=choice_icon(i);
        copy_words(page->tiles[i],tile,5);
        copy_words(page->specs[i],spec,9);
        copy_words(page->outline[i],(const void *)tile[4],6);
        page->tiles[i][1]=(u32)page->specs[i];
        page->tiles[i][4]=(u32)page->outline[i];
        page->specs[i][1]=(u32)page->icons;
        page->specs[i][2]=CHOICES;
        for (u32 rect=0;rect<4;++rect) {
            const u32 *base=(const void *)spec[4+(rect&2)];
            if (!base) continue;
            u32 x=(base[0]&65535u)-20+80*i,y=base[0]>>16;
            u32 inset=rect&1 ? 0 : 15;
            page->rect[i][rect][0]=x|((y+inset)<<16);
            page->rect[i][rect][1]=(x+74)|((y+66-inset)<<16);
            page->specs[i][3+rect]=(u32)page->rect[i][rect];
        }
        page->entries[3+i][0]=(u32)page->tiles[i];
        page->entries[3+i][1]=1;
    }
    page->text[1]=(u32)page->names;
    page->text[2]=CHOICES;
    return (u32)page->header;
}

u32 z72_c_release_count(void)
{
    return LOAD(series_on) && LOAD(release_ready) ? CHOICES : FIRST_C+1;
}

static int release_page(void)
{
    return z72_c_release_count()==CHOICES && BYTE(VALUES)==RELEASE_PAGE && !WORD(0xb25519b8u);
}

static void release_layout(u32 layout)
{
    u32 scene=BYTE(VIEW);
    if (!release_page() || (scene!=DEDICATED && scene!=PHOTO_I) || HALF(VALUES+2)!=CHOICES) {
        CALL(0x1060dfa5u,void,u32)(layout);
        return;
    }
    for (u32 i=0;i<2;++i) {
        u32 slot=VIEW+0x70+4*i,orig=WORD(slot);
        if (!orig) continue;
        u32 entries=WORD(orig+4);
        int finder=entries==0x116c7520u || entries==0x116c4328u ||
                   entries==0x116c8dd0u || entries==0x116c65c8u;
        u32 source=scene==DEDICATED ? (finder ? 0x116c65c8u : 0x116c63f0u) :
                                     (finder ? 0x116c8dd0u : 0x116c8a48u);
        WORD(slot)=build_page(&pages[i],scene,source);
    }
    WORD(VIEW+0x6c)=WORD(VIEW+0x70);
    CALL(0x1060dfa5u,void,u32)(9);
    WORD(VIEW+0x2c)=CHOICES;
}

/* The ROM tile builder overwrites slot four with the delay icon for
 * scenes 1e/4f. Hide just that special case during construction. */
static void release_tiles(void)
{
    u32 page=WORD(VIEW+0x6c);
    if (page!=(u32)pages[0].header && page!=(u32)pages[1].header) {
        CALL(0x10612d09u,void,void)();
        return;
    }
    u32 header=WORD(page);
    WORD(page)=0x91du;
    CALL(0x10612d09u,void,void)();
    WORD(page)=header;
}

static u32 current_marker(u32 table,u32 n,u32 key,u32 fallback)
{
    if (release_page() && n==CHOICES) return current_choice();
    return CALL(0x106ef27du,u32,u32,u32,u32,u32)(table,n,key,fallback);
}

/* The same layout count is recomputed for the hit-test path. ROM
 * normally pages release choices every five cells, even on an 8-cell page. */
static void release_hit_count(u32 layout)
{
    u32 page=WORD(VIEW+0x6c);
    if (page==(u32)pages[0].header || page==(u32)pages[1].header) WORD(VIEW+0x2c)=CHOICES;
    else CALL(0x1060dfa5u,void,u32)(layout);
}

__attribute__((naked)) static u32 native_columns(u32 row)
{
    __asm volatile("mov r1,r0\n ldr.w r0,1f\n ldr.w pc,2f\n .p2align 2\n"
                   "1: .word 0xb1824564\n2: .word 0x1060257b");
}

static u32 release_columns(u32 row)
{
    return release_page() && HALF(VALUES+2)==CHOICES ? CHOICES : native_columns(row);
}

__attribute__((naked)) static u32 native_marker_page(void)
{
    __asm volatile("push {r4,r5,r6,lr}\n movs r5,#1\n ldr.w pc,1f\n .p2align 2\n1: .word 0x10604967");
}

static u32 release_marker_page(void)
{
    return release_page() && HALF(VALUES+2)==CHOICES ? 1 : native_marker_page();
}

static u32 release_init(void)
{
    u32 result=CALL(0x10602f03u,u32,void)();
    if (!release_page() || HALF(VALUES+2)!=5) return result;
    u32 cursor=WORD(CURSOR+12);
    if (cursor>4) return result;
    for (u32 i=FIRST_C;i<CHOICES;++i) {
        WORD(VALUES+4+i*8)=WORD(VALUES+8+i*8)=i;
        WORD(VALUES+0x194+i*8)=WORD(VALUES+0x198+i*8)=0;
    }
    u32 choice=LOAD(enabled);
    if (choice) cursor=FIRST_C+choice-1;
    else if (cursor==4) cursor=TIMER;
    HALF(VALUES+2)=CHOICES;
    WORD(CURSOR+12)=WORD(CURSOR+0x1c)=WORD(VALUES+0x1f8)=cursor;
    return result;
}

/* The release choice outlives each burst, including playback and C-to-C changes. */
static u32 restore_silent;

static int choose_release(u32 index)
{
    if (index>=FIRST_C && index<TIMER) {
        const u32 silent=z72_photo_property(Z72_PHOTO_SILENT);
        if (silent>1 || !z72_photo_capture_idle() || z72_photo_powering_off()) return 0;
        if (!silent) {
            /* The native silent switch clears an active flash-only bracket. */
            if (z72_photo_property(Z72_PHOTO_BRACKETING_TYPE)==Z72_PHOTO_FLASH_BRACKETING &&
                (z72_photo_property(Z72_PHOTO_BRACKETING_COUNT) ||
                 z72_photo_property(Z72_PHOTO_BRACKETING_PROGRAM))) return 0;
            if (!z72_photo_set_property(Z72_PHOTO_SILENT,1)) {
                if (z72_photo_property(Z72_PHOTO_SILENT)==1)
                    z72_photo_set_property(Z72_PHOTO_SILENT,0);
                return 0;
            }
            restore_silent=1;
        }
        STORE(enabled,index-FIRST_C+1);
        STORE(selected,1);
    } else {
        if (restore_silent && z72_photo_property(Z72_PHOTO_SILENT)==1 &&
            !z72_photo_set_property(Z72_PHOTO_SILENT,0)) return 0;
        restore_silent=0;
        STORE(enabled,0);
        leave_mode();
    }
    return 1;
}

static int apply_release(u32 index)
{
    if (index>=CHOICES || LOAD(state)!=IDLE) return 0;
    if (index>=FIRST_C && index<TIMER && (z72_c_release_count()!=CHOICES || !free_camera())) return 0;
    if (index<FIRST_C || index==TIMER) {
        if (index==TIMER) {
            if (!z72_photo_set_property(8,1)) return 0;
        } else {
            u32 keys[]={8,0x209,0x20a},values[]={0,index!=0,index ? index-1 : 0};
            if (CALL(0x106342f1u,u32,const u32 *,const u32 *,u32)(keys,values,index ? 3 : 2)) return 0;
        }
    }
    if (!choose_release(index)) return 0;
    z72_photo_menu_refresh_status(&photo_entry);
    return current_choice()==index;
}

/* The factory OK dispatcher can open the old slot-four submenu
 * before it reaches the common property confirmation hook. */
int z72_c_confirm_ok(void)
{
    const u32 cursor=WORD(CURSOR+12);
    if (!release_page() || HALF(VALUES+2)!=CHOICES || cursor<FIRST_C || cursor>=TIMER)
        return 0;
    return apply_release(cursor) ? 1 : -1;
}

static u32 native_detail_index(u32 cursor)
{
    if (!release_page() || HALF(VALUES+2)!=CHOICES) return cursor;
    if (cursor==TIMER) return 4;
    return cursor>=FIRST_C && cursor<TIMER ? 3 : cursor;
}

/* The dedicated and i-menu details keys use the same native cursor getter. */
static u32 release_detail_cursor(void)
{
    return native_detail_index(CALL(0x10601e77u,u32,void)());
}

__attribute__((naked)) static void native_details_hint(u32 cursor,u32 visible)
{
    __asm volatile("push.w {r4-r10,lr}\n ldr.w pc,1f\n .p2align 2\n1: .word 0x1060df13");
}

static void release_details_hint(u32 cursor,u32 visible)
{
    native_details_hint(native_detail_index(cursor),visible);
}

int z72_c_confirm(void)
{
    u32 cursor=WORD(CURSOR+12);
    if (!release_page() || HALF(VALUES+2)!=CHOICES || cursor>=CHOICES) {
        return 0;
    }
    if (cursor<FIRST_C || cursor==TIMER) {
        if (cursor==TIMER) WORD(CURSOR+12)=4;
        CALL(0x10603c7fu,void,void)();
        WORD(CURSOR+12)=cursor;
    }
    if (cursor>=FIRST_C && cursor<TIMER && !free_camera()) return 1;
    if (!choose_release(cursor)) return 1;
    z72_photo_menu_refresh_status(&photo_entry);
    return cursor<FIRST_C || cursor==TIMER ? 2 : 1;
}

__attribute__((naked)) static u32 native_dial(u32 a,u32 key,u32 c,u32 d,u32 *steps)
{
    __asm volatile("push.w {r4-r11,lr}\n ldr.w pc,1f\n .p2align 2\n1: .word 0x10604e49");
}

/* Main command dial can bypass the cursor confirmation handler. */
static u32 release_dial(u32 a,u32 key,u32 c,u32 d,u32 *steps)
{
    if (z72_c_release_count()!=CHOICES || WORD(0xb25519b8u) || (key!=0x41 && key!=0x42))
        return native_dial(a,key,c,d,steps);
    u32 current=current_choice();
    u32 next=(current+(key==0x41 ? CHOICES-1 : 1))%CHOICES;
    if (!LOAD(enabled) && (next<FIRST_C || next==TIMER)) {
        u32 result=native_dial(a,key,c,d,steps);
        z72_photo_menu_refresh_status(&photo_entry);
        return result;
    }
    if (!apply_release(next)) return 0;
    if (steps) *steps=1;
    return 1;
}

/* Photo shooting menu, after Silent photography. Use the native
 * eight-choice page layout with the same resources as the release key. */
static struct {
    u32 header[6],title[24],rows[CHOICES][7],maps[CHOICES],events[CHOICES][ROTATION_EVENTS][4],callbacks[5];
} photo;
enum { FIRST_ITEM=0x2e90 };

static void page_init(const u32 *page)
{
    setup_switch_page_init(page,page_label,FIRST_ITEM+current_choice());
}

static u32 open_release(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    /* With C bursts off, the fifth row is the native self-timer.
     * Keep its ID and event map together, including in My Menu. */
    const u32 count=z72_c_release_count();
    const u32 fifth=count==CHOICES ? FIRST_C : TIMER;
    photo.header[5]=(photo.header[5]&0xffff0000u)|count;
    photo.rows[FIRST_C][0]=names[fifth];
    photo.rows[FIRST_C][6]=FIRST_ITEM+fifth;
    photo.maps[FIRST_C]=(u32)photo.events[fifth];
    return z72_setup_menu_open(photo.header,photo.callbacks);
}

#define PICK(n) static u32 pick_##n(u32 a,u32 b,u32 c,u32 d) \
    { (void)a;(void)b;(void)c;(void)d; return !apply_release(n); }
PICK(0) PICK(1) PICK(2) PICK(3) PICK(4) PICK(5) PICK(6) PICK(7)
#undef PICK

static void choice_events(u32 map[][4],z72_menu_callback pick)
{
    const u32 *events=(const void *)WORD(0x118111bcu);
    for (u32 j=0;j<ROTATION_EVENTS;++j) {
        u32 *e=map[j];
        copy_words(e,events+j*4,4);
        if (e[0]==0x257 || e[0]==0x25c || e[0]==0x27d) {
            e[1]=(u32)pick;e[2]=0;e[3]=0x430;
        }
        if (e[0]==0x252 || e[0]==0x27f) { e[1]=e[2]=0;e[3]=0x430; }
    }
}

static struct z72_menu_page bind_release(u32 first,z72_open_setup_choice open)
{
    (void)open;
    const z72_menu_callback picks[]={pick_0,pick_1,pick_2,pick_3,pick_4,pick_5,pick_6,pick_7};
    const u32 *stock=(const void *)0xb18512e4u;
    copy_words(photo.header,stock,6);
    copy_words(photo.title,(const void *)0x117ccfe8u,24);
    photo.title[0]=page_label=first;
    photo.header[2]=(u32)photo.title;
    photo.header[3]=(u32)photo.rows;
    photo.header[4]=(u32)photo.maps;
    for (u32 i=0;i<CHOICES;++i) {
        copy_words(photo.rows[i],(const u32 *)stock[3]+i*7,7);
        photo.rows[i][0]=names[i];
        photo.rows[i][6]=FIRST_ITEM+i;
        photo.maps[i]=(u32)photo.events[i];
        choice_events(photo.events[i],picks[i]);
    }
    copy_words(photo.callbacks,(const void *)0x10969c14u,5);
    photo.callbacks[0]=(u32)page_init;
    return (struct z72_menu_page){photo.header,photo.callbacks};
}

static const struct z72_feature_setup photo_entry={
    .group=Z72_PHOTO_GROUP,.labels={u"Release mode",u"释放模式",u"釋放模式"},
    .value=choice_value,.open=open_release,.bind_page=bind_release,
    .help_text={
        u"Choose how the shutter releases.\nTurn on C-series bursts to add\nC30, C60 and C120 to this list.",
        u"选择快门释放方式。启用 C 连拍\n后，列表会加入 C30、C60、C120。",
        u"選擇快門釋放方式。啟用 C 連拍\n後，清單會加入 C30、C60、C120。",
    }
};

static int install_release(void)
{
    static const struct z72_inline_site sites[]={
        {0x106138a0u,0xfb80f7fau,0x78406ee0u,0x100ffa20u},
        {0x10603712u,0xfbf6f7ffu,0xe075e0c3u,0x100ffa30u},
        {0x10604e44u,0x4ff0e92du,0x460db089u,0x100ffa38u},
        {0x10612faau,0xfeadf7ffu,0x46a06ee0u,0x100ffa40u},
        {0x10603ac0u,0xfbdcf0ebu,0x2300e02eu,0x100ffa48u},
        {0x1060e016u,0xffc5f7ffu,0xf96bf7ffu,0x100ffa50u},
        {0x10602576u,0x48c94601u,0x6c834ac8u,0x100ffa58u},
        {0x10604962u,0x2501b570u,0xf866f7ffu,0x100ffa60u},
        {0x10527c6eu,0xfd89f7fbu,0xd0162800u,0x100ffa68u},
        {0x10586f8au,0xff74f07au,0x2400495eu,0x100ffa70u},
        {0x105c2116u,0xfeaef03fu,0x2400494au,0x100ffa78u},
        {0x1060df0eu,0x47f0e92du,0x818cf8dfu,0x100ffa80u}
    };
    if (WORD(0x116ce35cu)!=0x10604e45u || WORD(0x116ce344u)!=5) return 0;
    if (WORD(0x1094aa24u+4*RELEASE_WIDGET)!=0xb1820a74u ||
        WORD(0xb1820a74u+0x2c)!=RELEASE_CONTROLS || BYTE(0xb1820a74u+0x28)!=2) return 0;
    if (z72_inline_call_install(sites+9,(u32)release_detail_cursor)!=Z72_INLINE_READY ||
        z72_inline_call_install(sites+10,(u32)release_detail_cursor)!=Z72_INLINE_READY ||
        z72_inline_entry_install(sites+11,(u32)release_details_hint)!=Z72_INLINE_READY ||
        z72_inline_call_install(sites+8,(u32)draw_release_icon)!=Z72_INLINE_READY ||
        z72_live_layout_install(RELEASE_WIDGET,layout_release_icon)!=Z72_INLINE_READY ||
        z72_inline_call_install(sites,(u32)release_layout)!=Z72_INLINE_READY ||
        z72_inline_call_install(sites+1,(u32)release_init)!=Z72_INLINE_READY ||
        z72_inline_call_install(sites+3,(u32)release_tiles)!=Z72_INLINE_READY ||
        z72_inline_call_install(sites+4,(u32)current_marker)!=Z72_INLINE_READY ||
        z72_inline_call_install(sites+5,(u32)release_hit_count)!=Z72_INLINE_READY ||
        z72_inline_replace_install(sites+6,(u32)release_columns)!=Z72_INLINE_READY ||
        z72_inline_replace_install(sites+7,(u32)release_marker_page)!=Z72_INLINE_READY ||
        z72_inline_entry_install(sites+2,(u32)release_dial)!=Z72_INLINE_READY) return 0;
    STORE(release_ready,1);
    return 1;
}
