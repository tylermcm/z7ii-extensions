/* SPDX-License-Identifier: MIT */
#include "movie.h"
#include "photo_af.h"
#include "modules.h"
#include "../screenshots/screenshots.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define HALF(a) (*(volatile unsigned short *)(a))
#define CALL Z72_SWITCH_CALL

/* G2 has six stock controls. Keep shutter and lens ring on their own
 * pages. The eight rear controls share a list on the SDK child page. */
enum { ROOT=Z72_G2_ROOT, ROOT_ID=0x1ce, CONTROLS=Z72_G2_CONTROLS,
       FOCUS_ROW=2, DIRECTION_ROW=3, ROWS=20+DIRECTION_ROW+4+1,
       ROOT_ROWS=CONTROLS+Z72_F2_EXTRA_BUTTONS, FIRST=0x3940, STAY=0x430, BACK=0x431 };
static const struct {
    u32 id,header,callbacks,count,bindings,values;
} native_keys[G2_NATIVE]={
    {0x1cf,0xb18510a4,0x109692b4,20,0xb1825b44,18},
    {0x1d2,0xb18510ec,0x109692f0,20,0xb1825bd4,18},
    {0x1d5,0xb1851134,0x1096932c,11,0xb1825c64,10},
    {0x1d7,0xb1851164,0x10969354,13,0xb1825cb4,11}
};
struct list {
    u32 header[6],title[24],rows[ROWS][7],maps[ROWS],callbacks[5];
    u32 events[ROWS][ROTATION_EVENTS+1][4];
};
enum { GRID_EVENTS=16 };
static struct {
    u32 header[6],layout[4],widgets[9][8],rows[ROOT_ROWS][7],maps[ROOT_ROWS],callbacks[5];
    u32 events[ROOT_ROWS][GRID_EVENTS+2][4];
} root;
static u32 action_count,shot_row,cycle_title;
static struct list keys[G2_NATIVE],rear,areas,cycle;
static const struct z72_f2_extra_controls *extra;
static u32 editing,draft,cycle_kind,focus_title;

static const unsigned short *focus_label(u32 language,u32 offset)
{
    static const unsigned short *const titles[]={u"Cycle focus mode",u"循环切换对焦模式",u"循環切換對焦模式"};
    static const unsigned short *const modes[]={u"AF-S",u"AF-C",u"AF-F"};
    if (offset>G2_FOCUS_MODES) return z72_af_cycle_label(language,offset-G2_FOCUS_MODES-1);
    return offset ? modes[offset-1] : titles[language];
}

static void bind_focus(u32 label,u32 icon)
{
    (void)icon;
    focus_title=label;
    cycle_title=label+1+G2_FOCUS_MODES;
}

static const struct z72_menu_resources g2_resources={
    .labels=1+G2_FOCUS_MODES+2,.label=focus_label,.bind=bind_focus
};

static u32 page_id(u32 id) { return ROOT+(id-ROOT_ID)*44; }
static u32 focus(u32 page) { return HALF(page+0x16)+HALF(page+0x18); }
static u32 current_page(void) { return CALL(0x1063c2b3u,u32,void)(); }
static u32 button(u32 row) { return row<CONTROLS ? row : Z72_F2_NATIVE_BUTTONS+row-CONTROLS; }
static u32 area_icon(u32 id)
{
    return id<8 ? WORD(0x117699d8u+28*id+20) : z72_photo_af_icon(Z72_AF_C1+id-8);
}
static u32 area_label(u32 id)
{
    return id<8 ? WORD(0x117699d8u+28*id) : z72_photo_af_name(Z72_AF_C1+id-8);
}

static u32 icon(u32 value)
{
    if (value==G2_SCREENSHOT) return 0xd2;
    if ((value&G2_KIND)==G2_FIXED) return area_icon(value&G2_MASK);
    if ((value&G2_KIND)==G2_CYCLE || (value&G2_KIND)==G2_FOCUS) return 0xd5;
    if ((value&G2_KIND)==G2_DIRECTION) return extra->factory_icon[Z72_F2_LEGACY_EXTRA_BUTTONS+(value&3)];
    return 0xd7;
}

static u32 selected(u32 key)
{
    u32 value=g2_binding(key);
    if (value==G2_SCREENSHOT) return shot_row;
    if ((value&G2_KIND)==G2_FIXED) return 0;
    if ((value&G2_KIND)==G2_CYCLE) return 1;
    if ((value&G2_KIND)==G2_FOCUS) return FOCUS_ROW;
    if ((value&G2_KIND)==G2_DIRECTION) return DIRECTION_ROW+(value&3);
    if (key>=G2_NATIVE) return action_count;
    u32 table=native_keys[key].bindings;
    u32 assignment=g2_native_value(key);
    for (u32 i=0;i<native_keys[key].values;++i) {
        if (WORD(table+8*i)!=assignment) continue;
        u32 id=HALF(table+8*i+4);
        for (u32 r=action_count;r<action_count+native_keys[key].count;++r)
            if (keys[key].rows[r][6]==id) return r;
    }
    return action_count+native_keys[key].count-1;
}

static void refresh_key(u32 key,u32 page)
{
    struct list *list=key<G2_NATIVE ? &keys[key] : &rear;
    u32 chosen=selected(key);
    for (u32 i=0;i<action_count;++i) {
        u32 value=i==chosen ? icon(g2_binding(key)) : 0xd7;
        if (page) setup_set_row_status(page,&list->rows[i][5],i,value);
        else list->rows[i][5]=value;
    }
}

static int available(u32 r)
{
    return r<ROOT_ROWS && (r!=CONTROLS-1 || WORD(0xb182507cu)!=1);
}

/* Nikon selects a five- or six-key layout when it refreshes the lens
 * control ring. Restore the extended layout after each native call. */
static void restore_grid(void)
{
    root.header[1]=(u32)root.layout;
    root.header[5]=(ROOT_ROWS<<16)|ROOT_ROWS;
}

static void grid_focus(const u32 *page,u32 r)
{
    CALL(0x106c1f8du,void,const u32 *,u32)(page,r);
    if (r<CONTROLS) {
        CALL(0x106c54adu,void,const u32 *,int)(page,0);
        restore_grid();
    }
    u32 label=0;
    if (r<G2_NATIVE || r>=CONTROLS) {
        u32 value=g2_binding(button(r));
        if ((value&G2_KIND)==G2_FIXED) label=area_label(value&G2_MASK);
        else if ((value&G2_KIND)==G2_CYCLE) label=cycle_title;
        else if ((value&G2_KIND)==G2_FOCUS) label=focus_title;
        else if ((value&G2_KIND)==G2_DIRECTION) label=subject_boxes_directions[value&3].title;
        else if (value==G2_SCREENSHOT) label=screenshots_title();
        else if (r>=CONTROLS) label=extra->factory_label;
    }
    z72_control_grid_picture(page,r,label);
}

static void overview(const u32 *page)
{
    CALL(0x106c589bu,void,const u32 *)(page);
    for (u32 r=0;r<ROOT_ROWS;++r) {
        if (r>=G2_NATIVE && r<CONTROLS) continue;
        u32 value=g2_binding(button(r));
        if (value || r>=CONTROLS)
            setup_set_row_status(ROOT,&root.rows[r][5],r,value ? icon(value) : extra->factory_icon[r-CONTROLS]);
    }
}

static void grid_init(const u32 *page)
{
    u32 r=focus(ROOT);
    /* The stock initializer only knows the original button IDs. */
    HALF(ROOT+0x16)=HALF(ROOT+0x18)=0;
    CALL(0x106c566fu,void,const u32 *)(page);
    restore_grid();
    for (u32 i=0;i<G2_NATIVE;++i) if (g2_native_value(i)) g2_save(i,0);
    z72_control_grid_keys(page,CONTROLS);
    if (!available(CONTROLS-1)) {
        u32 ring=CALL(0x10634623u,u32,u32,u32,u32)(page[9],1,CONTROLS-1);
        u32 status=CALL(0x1063464fu,u32,u32,u32,u32)(page[9],CONTROLS-1,0) ?
            CALL(0x1063466du,u32,u32,u32,u32)(page[9],CONTROLS-1,0) : 0;
        if (status) CALL(0x106361b7u,void,u32,u32)(status,0);
        if (ring) CALL(0x106361b7u,void,u32,u32)(ring,0);
    }
    z72_g2_grid_text(page);
    grid_focus(page,available(r) ? r : 0);
    overview(page);
}

static u32 move(int step)
{
    if (current_page()!=ROOT || WORD(ROOT+0x28)!=(u32)root.header) return 1;
    u32 r=focus(ROOT);
    if (r>=ROOT_ROWS) r=0;
    if (step) {
        do r=(r+ROOT_ROWS+step)%ROOT_ROWS; while (!available(r));
    } else if (!available(r)) r=0;
    grid_focus((const u32 *)ROOT,r);
    CALL(0x1061db25u,void,u32)(ROOT);
    return CALL(0x10635a8bu,u32,u32,u32,u32)(0x106355a1u,3,7);
}

static u32 left(void) { return move(-1); }
static u32 right(void) { return move(1); }
static u32 up(void) { return move(-2); }
static u32 down(void) { return move(2); }
static u32 touch(void) { return move(0); }

static void init(const u32 *page)
{
    CALL(0x106230f7u,void,u32)(0x1063a359u);
    CALL(0x106230fdu,void,u32)(0x1063a1ebu);
    u32 id=0;
    for (u32 i=0;i<G2_NATIVE;++i)
        if ((u32)page==page_id(native_keys[i].id)) editing=i;
    if (page[10]==(u32)cycle.header) id=cycle.rows[0][6];
    else if (page[10]==(u32)areas.header) {
        u32 v=g2_binding(editing);
        id=areas.rows[(v&G2_KIND)==G2_FIXED ? v&G2_MASK : 0][6];
    } else {
        refresh_key(editing,(u32)page);
        struct list *list=editing<G2_NATIVE ? &keys[editing] : &rear;
        id=list->rows[selected(editing)][6];
    }
    CALL(0x10638983u,void,const u32 *,u32)(page,id);
    if (page[10]!=(u32)cycle.header) CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,id,1);
}

static void prepare(struct list *list,u32 title,u32 count)
{
    const u32 *stock=(const u32 *)Z72_SETUP_MENU;
    for (u32 i=0;i<6;++i) list->header[i]=stock[i];
    for (u32 i=0;i<24;++i) list->title[i]=WORD(WORD(0xb1854604u)+4*i);
    list->title[0]=title;
    list->title[1]=1;
    list->header[2]=(u32)list->title;
    list->header[3]=(u32)list->rows;
    list->header[4]=(u32)list->maps;
    list->header[5]=0x80000u|count;
    for (u32 i=0;i<5;++i) list->callbacks[i]=WORD(0x10969c14u+4*i);
    list->callbacks[0]=(u32)init;
}

static u32 back_to_rear(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return z72_setup_menu_show_child((const u32 *)WORD(ROTATION_PAGE+0x28),rear.header,rear.callbacks);
}

static void row(struct list *list,u32 r,u32 title,u32 image,u32 id,u32 callback,u32 destination)
{
    u32 *item=list->rows[r];
    item[0]=title;
    item[1]=item[2]=0xffff;
    item[3]=0;
    item[4]=image==0xffff ? 0x1000 : 0x1001;
    item[5]=image;
    item[6]=id;
    const u32 *source=(const u32 *)WORD(0x118111bcu);
    for (u32 i=0;i<ROTATION_EVENTS;++i) {
        u32 *e=list->events[r][i];
        for (u32 j=0;j<4;++j) e[j]=source[4*i+j];
        if (e[0]==0x257 || e[0]==0x25c || e[0]==0x27d) {
            e[1]=callback; e[2]=0; e[3]=destination;
        } else if (e[0]==0x252 || e[0]==0x27f) {
            e[1]=e[2]=0; e[3]=STAY;
        } else if ((list==&cycle || list==&areas) && editing>=G2_NATIVE &&
                   (e[0]==0x256 || e[0]==0x271 || e[0]==0x2cf)) {
            e[1]=(u32)back_to_rear; e[2]=0; e[3]=STAY;
        }
    }
    z72_f2_add_right(list->events[r],ROTATION_EVENTS,callback,destination);
    list->maps[r]=(u32)list->events[r];
}

static u32 pick(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    u32 r=focus(ROTATION_PAGE),header=WORD(ROTATION_PAGE+0x28);
    if (current_page()!=ROTATION_PAGE || editing>=Z72_F2_BUTTONS) return 1;
    u32 value;
    if (header==(u32)areas.header && r<g2_area_count()) value=G2_FIXED+r;
    else if (header==(u32)cycle.header && r<(cycle.header[5]&0xffffu)) {
        if (r) {
            u32 bit=1u<<(r-1);
            if (draft==bit) return 1;
            draft^=bit;
            setup_set_row_status(ROTATION_PAGE,&cycle.rows[r][5],r,draft&bit ? 0xd5 : 0xd6);
            u32 highlight=CALL(0x10634623u,u32,u32,u32,u32)(WORD(ROTATION_PAGE+0x24),1,r);
            if (highlight) {
                CALL(0x1063618bu,void,u32,u32)(highlight,1);
                CALL(0x1063ba3bu,void,u32,const u32 *,u32)(ROTATION_PAGE,cycle.rows[r],r);
            }
            CALL(0x1061db49u,void,u32)(ROTATION_PAGE);
            CALL(0x10635a8bu,void,u32,u32,u32)(0x106355a1u,3,7);
            return 0;
        }
        value=cycle_kind|draft;
    } else return 1;
    if (!g2_save(editing,value)) return 1;
    if (editing<G2_NATIVE) refresh_key(editing,0);
    return 0;
}

static u32 assign(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    u32 page=current_page();
    if (editing>=Z72_F2_BUTTONS || !page) return 1;
    if (page!=(editing<G2_NATIVE ? page_id(native_keys[editing].id) : ROTATION_PAGE)) return 1;
    u32 r=focus(page);
    if (r>action_count || (r==action_count && editing<G2_NATIVE)) return 1;
    if (r==shot_row && r<action_count) return !g2_save(editing,G2_SCREENSHOT);
    if (r>=DIRECTION_ROW) return !g2_save(editing,r==action_count ? 0 : G2_DIRECTION+r-DIRECTION_ROW);
    u32 multi=r!=0;
    struct list *list=multi ? &cycle : &areas;
    int modes=r==FOCUS_ROW;
    u32 value=g2_binding(editing),count=modes ? G2_FOCUS_MODES : g2_area_count();
    u32 mask=(1u<<count)-1;
    cycle_kind=modes ? G2_FOCUS : G2_CYCLE;
    draft=(value&G2_KIND)==cycle_kind ? value&mask : mask;
    prepare(list,modes ? focus_title : multi ? cycle_title : Z72_AF_AREA_LABEL,count+multi);
    if (multi) row(list,0,cycle_title+1,0xffff,FIRST+60,(u32)pick,BACK);
    for (u32 i=0;i<count;++i) {
        u32 label=modes ? focus_title+1+i : area_label(i);
        u32 image=multi ? (draft&(1u<<i) ? 0xd5 : 0xd6) : area_icon(i);
        row(list,i+multi,label,image,FIRST+61+i,(u32)pick,multi ? STAY : BACK);
    }
    if (page==ROTATION_PAGE) return z72_setup_menu_show_child(rear.header,list->header,list->callbacks);
    return z72_setup_menu_open(list->header,list->callbacks);
}

static u32 open_rear(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    u32 r=focus(ROOT);
    if (r<CONTROLS || r>=ROOT_ROWS) return 1;
    editing=button(r);
    rear.title[0]=root.rows[r][0];
    rear.rows[action_count][5]=extra->factory_icon[r-CONTROLS];
    refresh_key(editing,0);
    return z72_setup_menu_open(rear.header,rear.callbacks);
}

static u32 clear(u32 a,u32 b,u32 c,u32 d)
{
    if (editing>=G2_NATIVE || !g2_save(editing,0)) return 1;
    u32 map=WORD(native_keys[editing].header+16);
    u32 events=WORD(map+4*(native_keys[editing].count-1));
    for (u32 i=0;i<ROTATION_EVENTS && WORD(events)!=0x31a;++i,events+=16)
        if (WORD(events)==0x257) return ((z72_menu_callback)WORD(events+4))(a,b,c,d);
    return 1;
}

static void build_key(struct list *list,u32 key)
{
    int added=key==G2_NATIVE;
    u32 n=added ? 1 : native_keys[key].count;
    prepare(list,added ? 0 : root.rows[key][0],action_count+n);
    for (u32 i=0;i<action_count;++i) {
        u32 label=i==0 ? Z72_AF_AREA_LABEL : i==1 ? cycle_title :
            i==FOCUS_ROW ? focus_title : i==shot_row ? screenshots_title() : subject_boxes_directions[i-DIRECTION_ROW].title;
        row(list,i,label,0xd7,FIRST+20+i,(u32)assign,i<DIRECTION_ROW ? STAY : BACK);
    }
    if (added) {
        row(list,action_count,extra->factory_label,0xd7,FIRST+30,(u32)assign,BACK);
        return;
    }
    /* Follow the shortcut rows with the original grouped assignments,
     * including their confirmation, parameter and help routes. */
    const u32 *stock=(const u32 *)native_keys[key].header;
    for (u32 i=0;i<n;++i) {
        u32 r=action_count+i;
        const u32 *item=(const u32 *)stock[3]+7*i;
        const u32 *map=(const u32 *)WORD(stock[4]+4*i);
        /* Stock g2 skips headings and gives them empty maps. Like f2,
         * keep generic navigation even on headings, with no assignment. */
        row(list,r,item[0],item[5],item[6],0,STAY);
        for (u32 j=0;j<7;++j) list->rows[r][j]=item[j];
        for (u32 j=0;j<=ROTATION_EVENTS;++j) {
            u32 *event=list->events[r][j];
            u32 ev=event[0];
            if (ev!=0x257 && ev!=0x25c && ev!=0x270 && ev!=0x27d && ev!=0x252 && ev!=0x27f) continue;
            u32 match=ev==0x25c || ev==0x270 ? 0x257 : ev;
            for (u32 k=0;k<ROTATION_EVENTS && map[k*4]!=0x31a;++k) {
                if (map[k*4]!=match) continue;
                for (u32 l=1;l<4;++l) event[l]=map[k*4+l];
                if (i==n-1 && (match==0x257 || match==0x27d)) event[1]=(u32)clear;
                break;
            }
        }
    }
}

static void prepare_grid(void)
{
    const u32 *stock=(const u32 *)0xb185108cu;
    /* Use f2's two-column page flags, with the movie title, camera art
     * and all six native g2 destinations, including shutter and ring. */
    root.header[0]=WORD(0xb1850b4cu);
    z72_control_grid_layout(root.layout,root.widgets,stock[2],ROOT_ROWS);
    restore_grid();
    root.header[2]=(u32)root.widgets;
    root.header[3]=(u32)root.rows;
    root.header[4]=(u32)root.maps;
    for (u32 i=0;i<5;++i) root.callbacks[i]=WORD(0x109692a0u+4*i);
    root.callbacks[0]=(u32)grid_init;
    root.callbacks[4]=(u32)overview;
    for (u32 r=0;r<ROOT_ROWS;++r) {
        int added=r>=CONTROLS;
        u32 source=added ? 0 : r;
        const u32 *native=(const u32 *)WORD(stock[4]+source*4);
        u32 *item=root.rows[r];
        for (u32 i=0;i<7;++i) item[i]=WORD(stock[3]+source*28+i*4);
        item[5]=0xd7;
        if (added) {
            item[0]=extra->title[r-CONTROLS];
            item[5]=extra->factory_icon[r-CONTROLS];
            item[6]=FIRST+r-CONTROLS;
        }
        /* G2 has a 0x203 event in addition to f2's navigation events. */
        for (u32 i=0;i<GRID_EVENTS;++i) {
            u32 *e=root.events[r][i];
            for (u32 j=0;j<4;++j) e[j]=native[4*i+j];
            switch (e[0]) {
            case 0x254: case 0x26e: e[1]=(u32)up; break;
            case 0x255: case 0x26f: e[1]=(u32)down; break;
            case 0x256: case 0x271: e[1]=(u32)left; break;
            case 0x257: case 0x270: e[1]=(u32)right; break;
            case 0x2cc: e[1]=(u32)touch; break;
            case 0x27d:
                if (added) { e[1]=(u32)open_rear; e[3]=STAY; }
                root.events[r][GRID_EVENTS][0]=0x25c;
                for (u32 j=1;j<4;++j) root.events[r][GRID_EVENTS][j]=e[j];
                break;
            }
        }
        for (u32 j=0;j<4;++j) root.events[r][GRID_EVENTS+1][j]=native[4*GRID_EVENTS+j];
        root.maps[r]=(u32)root.events[r];
    }
}

int g2_install(void)
{
    shot_row=DIRECTION_ROW+(z72_feature_active(subject_boxes) ? 4 : 0);
    action_count=shot_row+z72_feature_active(screenshots);
    extra=z72_control_grid_buttons();
    if (!extra || WORD(0xb1850b4cu)!=0x2a210u || WORD(ROOT+0x28)!=0xb185108cu || WORD(ROOT+0x10)!=0x109692a0u ||
        WORD(0xb18510a0u)!=0x70006u || WORD(0xb1851094u)!=0x116db698u ||
        WORD(0xb1851098u)!=0x116e4df8u || WORD(0xb185109cu)!=0x1171efe0u) return 0;
    for (u32 i=0;i<CONTROLS;++i)
        if (WORD(WORD(0x1171efe0u+4*i)+16*GRID_EVENTS)!=0x31a) return 0;
    for (u32 i=0;i<G2_NATIVE;++i) {
        u32 page=page_id(native_keys[i].id);
        if (WORD(page+0x28)!=native_keys[i].header || WORD(page+0x10)!=native_keys[i].callbacks ||
            WORD(native_keys[i].header+20)!=(0x70000u|native_keys[i].count)) return 0;
    }
    prepare_grid();
    for (u32 i=0;i<G2_NATIVE;++i) build_key(&keys[i],i);
    build_key(&rear,G2_NATIVE);
    __asm__ volatile("dmb sy" ::: "memory");
    for (u32 i=0;i<G2_NATIVE;++i) {
        u32 page=page_id(native_keys[i].id);
        WORD(page+0x10)=(u32)keys[i].callbacks;
        WORD(page+0x28)=(u32)keys[i].header;
    }
    WORD(ROOT+0x10)=(u32)root.callbacks;
    WORD(ROOT+0x28)=(u32)root.header;
    return 1;
}

const struct z72_feature z72_g2_controls={.resources=&g2_resources};
