/* SPDX-License-Identifier: MIT */
#include "flexible.h"
#include "feature_labels.h"

enum {
    PC_PAGE_ID=0x7au, PC_HEADER=0xb1855bbcu, PC_CALLBACKS=0x109678d8u,
    PC_ROWS=0x11822ae8u, PC_MAPS=0x11872db4u, PC_ROW_COUNT=38,
    PC_STANDARD_ROW=1, PC_EVENTS=18, PC_STOCK_SETUP=0x106a22b9u, PC_STOCK_REFRESH=0x106a2465u,
    PC_FIRST_PROFILE_ID=0x3500u, PC_VISIBLE_ROWS=0x70000u, PC_SYMBOL=0x6b7u
};

struct pc_event { u32 id, callback, predicate, destination; };

struct z72_menu_dynamic_text cloud_shooting_labels={.rows=CLOUD_PROFILE_CAPACITY,.units=26};
static u32 pc_rows[PC_ROW_COUNT+CLOUD_PROFILE_CAPACITY][7];
static u32 pc_maps[PC_ROW_COUNT+CLOUD_PROFILE_CAPACITY],pc_callbacks[5];
static u32 pc_native_confirm[PC_ROW_COUNT];
static struct pc_event pc_events[PC_ROW_COUNT][PC_EVENTS],profile_events[PC_EVENTS];

static u32 pc_current_page(void)
{
    u32 page=FN(0x1063c2b3u,u32,void)();
    return page && WORD(page)==(PC_PAGE_ID<<16|2u) && WORD(page+0x28)==PC_HEADER ? page : 0;
}

static u32 pc_focused_row(u32 page)
{
    return CLOUD_HALF(page+0x16)+CLOUD_HALF(page+0x18);
}

static void pc_select_profile(void)
{
    u32 page=pc_current_page();
    if(!page || !cloud_photo_mode()) return;
    u32 row=pc_focused_row(page);
    if(row<PC_ROW_COUNT || row>=PC_ROW_COUNT+cloud_profile_count) return;
    u32 index=row-PC_ROW_COUNT+1;
    if(cloud_prepare_style(index) || !cloud_save_selection(index)) return;
    cloud_confirmed=index;
    cloud_restore_pending=CLOUD_RESTORE_NEW;
    FN(0x1063837du,void,u32)(0x431u);
}

static u32 pc_select_native(u32 a,u32 b,u32 c,u32 d)
{
    u32 page=pc_current_page();
    if(!page) return 0;
    u32 row=pc_focused_row(page);
    if(row>=PC_ROW_COUNT || !pc_native_confirm[row]) return 0;
    if(cloud_confirmed && cloud_save_selection(0)) {
        cloud_confirmed=0;
        cloud_restore_pending=CLOUD_RESTORE_DONE;
    }
    return FN(pc_native_confirm[row],u32,u32,u32,u32,u32)(a,b,c,d);
}

/* This shared help-widget painter uses a fixed table indexed by native row.
 * Extension profiles use the Standard layout for those widgets. */
static __attribute__((naked,noinline)) void pc_paint_native(u32 view,u32 row,u32 mode)
{
    __asm__ volatile(".short 0xe92d, 0x5ff0\n"
                     "ldr r3, =0x1070a7f5\n"
                     "bx r3\n");
}

static void pc_paint(u32 view,u32 row,u32 mode)
{
    if(row>=PC_ROW_COUNT) {
        u32 page=pc_current_page();
        if(page && WORD(page+0xc)==view && WORD(PC_HEADER+12)==(u32)pc_rows)
            row=PC_STANDARD_ROW;
    }
    pc_paint_native(view,row,mode);
}

static void pc_update_labels(void)
{
    struct z72_menu_text_edit edit;
    z72_menu_text_begin(&edit,&cloud_shooting_labels);
    for(u32 i=0;i<cloud_profile_count;++i) {
        u32 index=i+1;
        char prefix[5];
        unsigned short label[27];
        cloud_slot_label(prefix,index);
        u32 n=0;
        while(prefix[n]) { label[n]=(unsigned char)prefix[n]; ++n; }
        label[n++]=' ';
        const char *name=cloud_catalog->profiles[i].profile.name;
        while(*name && n<26) label[n++]=(unsigned char)*name++;
        label[n]=0;
        pc_rows[PC_ROW_COUNT+i][0]=z72_menu_text_put(&edit,label);
    }
    z72_menu_text_end(&edit);
}

static void pc_setup(u32 page)
{
    pc_update_labels();
    /* The stock setup walks its fixed table when enabling the nine C slots.
     * The widget manager already has space for the published row count. */
    WORD(PC_HEADER+20)=PC_VISIBLE_ROWS+PC_ROW_COUNT;
    FN(PC_STOCK_SETUP,void,u32)(page);
    WORD(PC_HEADER+20)=PC_VISIBLE_ROWS+PC_ROW_COUNT+cloud_profile_count;

    /* Stock setup selects the underlying Picture Control. Replace that
     * focus before the shared menu code lays out the visible rows. */
    u32 index=cloud_shooting_profile();
    if(!index || FN(0x1063bf77u,u32,void)()==1) return;
    u32 previous=pc_focused_row(page);
    u32 selected=PC_ROW_COUNT+index-1u;
    if(previous==selected) return;
    if(previous<PC_ROW_COUNT+cloud_profile_count)
        FN(0x1063ac0du,void,u32,u32,u32)(page,pc_rows[previous][6],0);
    FN(0x10638983u,void,u32,u32)(page,pc_rows[selected][6]);
    FN(0x1063ac0du,void,u32,u32,u32)(page,pc_rows[selected][6],1);
}

static void pc_refresh(u32 page)
{
    /* The native icon refresh is also indexed by the stock row count. */
    WORD(PC_HEADER+20)=PC_VISIBLE_ROWS+PC_ROW_COUNT;
    FN(PC_STOCK_REFRESH,void,u32)(page);
    WORD(PC_HEADER+20)=PC_VISIBLE_ROWS+PC_ROW_COUNT+cloud_profile_count;
}

void cloud_install_shooting_menu(void)
{
    static const struct z72_inline_site paint_site={
        .site=0x1070a7f0u,.original=0x5ff0e92du,.continuation=0x4617468bu,.island=0x100ffe38u
    };
    static int attempted;
    if(attempted || !cloud_picker_ready() || !cloud_photo_mode()) return;
    attempted=1;
    cloud_ensure_catalog();
    if(cloud_catalog_pending || !cloud_profile_count) return;

    const u32 *header=(const void *)PC_HEADER;
    u32 page=FN(0x1061daafu,u32,u32,u32)(2,PC_PAGE_ID);
    if(!cloud_shooting_labels.storage || !page || WORD(page)!=(PC_PAGE_ID<<16|2u) ||
       WORD(page+0xc) || WORD(page+0x10)!=PC_CALLBACKS || WORD(page+0x28)!=PC_HEADER ||
       header[0]!=0x1008u || header[3]!=PC_ROWS || header[4]!=PC_MAPS ||
       header[5]!=PC_VISIBLE_ROWS+PC_ROW_COUNT || ((const u32 *)PC_CALLBACKS)[0]!=PC_STOCK_SETUP ||
       ((const u32 *)PC_CALLBACKS)[4]!=PC_STOCK_REFRESH)
        return;

    z72_style_copy(pc_rows,(const void *)PC_ROWS,PC_ROW_COUNT*sizeof(pc_rows[0]));
    for(u32 i=0;i<PC_ROW_COUNT;++i) {
        const struct pc_event *stock=(const void *)((const u32 *)PC_MAPS)[i];
        pc_maps[i]=(u32)pc_events[i];
        for(u32 j=0;j<PC_EVENTS;++j) {
            struct pc_event event=stock[j];
            if(event.id==0x27du) pc_native_confirm[i]=event.callback;
            if(event.id==0x25cu || event.id==0x27du) event.callback=(u32)pc_select_native;
            pc_events[i][j]=event;
            if(event.id==0x31au) break;
            if(j==PC_EVENTS-1) return;
        }
    }
    const struct pc_event *standard=(const void *)((const u32 *)PC_MAPS)[PC_STANDARD_ROW];
    z72_style_copy(profile_events,standard,sizeof(profile_events));
    for(u32 i=0;i<PC_EVENTS;++i) {
        struct pc_event *event=&profile_events[i];
        if(event->id==0x257u || event->id==0x25cu || event->id==0x27du) {
            event->callback=(u32)pc_select_profile;
            event->destination=0x430u;
        }
    }
    enum z72_inline_result hook=z72_inline_entry_install(&paint_site,(u32)pc_paint);
    if(hook==Z72_INLINE_BUSY) attempted=0;
    if(hook!=Z72_INLINE_READY) return;

    for(u32 i=0;i<cloud_profile_count;++i) {
        u32 *row=pc_rows[PC_ROW_COUNT+i];
        z72_style_copy(row,pc_rows[PC_STANDARD_ROW],sizeof(pc_rows[0]));
        row[1]=row[2]=0xffffu;
        row[5]=PC_SYMBOL;
        row[6]=PC_FIRST_PROFILE_ID+i;
        pc_maps[PC_ROW_COUNT+i]=(u32)profile_events;
    }
    pc_update_labels();
    z72_style_copy(pc_callbacks,(const void *)PC_CALLBACKS,sizeof(pc_callbacks));
    pc_callbacks[0]=(u32)pc_setup;
    pc_callbacks[4]=(u32)pc_refresh;
    WORD(page+0x10)=(u32)pc_callbacks;
    WORD(PC_HEADER+12)=(u32)pc_rows;
    WORD(PC_HEADER+16)=(u32)pc_maps;
    WORD(PC_HEADER+20)=PC_VISIBLE_ROWS+PC_ROW_COUNT+cloud_profile_count;
}
