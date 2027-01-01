/* SPDX-License-Identifier: MIT */
#include "preview.h"
#include "menu_input.h"
#include "../menu_scroll/motion.h"
#include "setup_switch.h"
#include "photo_grid_layout.h"
#include "menu_font.h"
#include "glyphs.h"

typedef z72_u32 u32;
#define CALL Z72_SWITCH_CALL
#define WORD Z72_SWITCH_WORD
#define HALF(a) (*(volatile unsigned short *)(a))
enum { TITLE=FIELD_COUNT, LCD, EVF, OVERVIEW_HINT, EDIT_HINT, SAVE_ERROR, LAST_PAGE, LABEL_COUNT };
enum { ROW_ID=0x36c0, CANVAS=0x36cc, CAPTION, HINT, X=72, Y=104, EDIT_NATIVE=DISP_LIVE_PAGES };
static struct setup_switch_menu home;
static struct {
    u32 header[6],title[6][8],map,callbacks[5];
} editor;
static z72_open_setup_choice opener;
static u32 first_label,titles[DISP_MODES],side;
static enum disp_mode mode;
static struct disp_screen screen;
static u32 disp_draft[DISP_WORDS],page_row,first_row,prior;
static int editing;
static struct {
    int held,tap,x,y,last;
    u32 start,clock,elapsed;
    struct scroll_drag drag;
    struct scroll_sweep sweep;
    struct scroll_glide glide;
} pan;
static void stop_scroll(void);

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const names[][LABEL_COUNT]={
        {u"Display 1",u"Display 2",u"Display 3",u"Display 4",u"Display 5",u"Information display",
         u"Custom pages",u"Native display options",u"Shutter speed",u"Aperture",u"ISO sensitivity",
         u"Shooting mode",u"Release mode",u"Movie information",u"Focus information",u"Other information",
         u"Focal length",u"Simple exposure comp display",u"Battery percentage",u"Virtual horizon",
         u"Exposure graph",u"Framing grid",u"Photo highlights",u"Audio levels",u"Reset preset",
         u"Custom photo DISP",u"Monitor (LCD)",u"Viewfinder (EVF)",u"OK: Select   >: Edit   MENU: Save",
         u"OK: Change    MENU: Done",u"Could not save",u"Keep one display enabled"},
        {u"显示 1",u"显示 2",u"显示 3",u"显示 4",u"显示 5",u"参数信息页",
         u"自定义页面",u"原厂页面设置",u"快门速度",u"光圈",u"ISO 感光度",
         u"拍摄模式",u"释放模式",u"视频信息",u"对焦信息",u"其他信息",u"焦距显示",
         u"简易曝光补偿显示",u"电池电量 (%)",u"水平仪",u"曝光图表",u"取景网格",u"照片加亮",u"音频电平",
         u"恢复预设",u"自定义照片 DISP",u"后屏 (LCD)",u"取景器 (EVF)",
         u"OK 选择    > 设定    MENU 保存",u"OK 更改    MENU 完成",u"无法保存",u"请至少启用一个显示页"},
        {u"顯示 1",u"顯示 2",u"顯示 3",u"顯示 4",u"顯示 5",u"參數資訊頁",
         u"自訂頁面",u"原廠頁面設定",u"快門速度",u"光圈",u"ISO 感光度",
         u"拍攝模式",u"釋放模式",u"短片資訊",u"對焦資訊",u"其他資訊",u"焦距顯示",
         u"簡易曝光補償顯示",u"電池電量 (%)",u"水平儀",u"曝光圖表",u"取景網格",u"相片加亮",u"音頻電平",
         u"恢復預設",u"自訂相片 DISP",u"螢幕 (LCD)",u"觀景器 (EVF)",
         u"OK 選擇    > 設定    MENU 儲存",u"OK 更改    MENU 完成",u"無法儲存",u"請至少啟用一個顯示頁"}
    };
    return names[language][offset ? offset-1 : TITLE];
}

static u32 text(u32 id) { return first_label+1+id; }
static u32 xy(u32 x,u32 y) { return x|(y<<16); }
static u32 widget(const u32 *page,u32 id)
{
    return page[3] ? CALL(0x10635cefu,u32,u32,u32)(id,page[3]) : 0;
}
static void touch_widget(u32 object,u32 state) { (void)object; (void)state; }

/* Same synchronous RGBA path as the card composition picker. One fixed
 * canvas owns both halves so that moving a check cannot leave old pixels. */
static void draw(u32 object)
{
    CALL(0x10739c3bu,void,u32)(object);
    if (!WORD(object+0x44)) return;
    static _Alignas(64) u32 pixels[DISP_W*DISP_H];
    disp_render(&screen,pixels);
    CALL(0x1034f9edu,void,const void *,u32)(pixels,sizeof(pixels));
    u32 image[23]={0};
    image[1]=1; image[2]=(u32)pixels;
    image[5]=xy(DISP_W,DISP_H);
    image[6]=xy(X,Y); image[7]=xy(X+DISP_W,Y+DISP_H);
    image[16]=360; image[19]=DISP_W; image[20]=DISP_H;
    CALL(0x10739985u,void,void)();
    CALL(0x105aa2dbu,void,const u32 *)(image);
    CALL(0x105a8b47u,void,void)();
    CALL(0x10739989u,void,void)();
}

static void init(const u32 *page)
{
    u32 canvas=widget(page,CANVAS);
    if (!canvas || HALF(canvas+4)!=6 || WORD(canvas+0x4c)!=0x106eefb3u) return;
    CALL(0x1062262fu,void,u32,void (*)(u32,u32))(canvas,touch_widget);
    CALL(0x106232efu,void,u32,u32,u32,u32)(canvas,0x05cb02cbu,0,0);
    WORD(canvas+0xcc)=0;
    WORD(canvas+0x4c)=(u32)draw;
}

static u32 field(void) { return screen.fields[screen.selected]; }

static void update(int paint)
{
    if (screen.selected<screen.top) screen.top=screen.selected;
    if (screen.selected>=screen.top+DISP_ROWS) {
        screen.top=screen.selected+1-DISP_ROWS;
        screen.offset=0;
    }
    if (!editing) screen.page=field()<DISP_LIVE_PAGES ? field() : EDIT_NATIVE;
    screen.layout=disp_draft[1+screen.page];
    screen.flags=disp_draft[0];
    editor.title[1][0]=text(screen.error ? screen.error : field());
    editor.title[3][0]=text(editing ? EDIT_HINT : OVERVIEW_HINT);
    if (!paint) return;
    const u32 *page=(const u32 *)ROTATION_PAGE;
    if (page[10]!=(u32)editor.header) return;
    u32 canvas=widget(page,CANVAS);
    if (!canvas || WORD(canvas+0x4c)!=(u32)draw) return;
    u32 caption=widget(page,CAPTION),hint=widget(page,HINT);
    if (caption) CALL(0x106361cdu,void,u32,u32)(caption,editor.title[1][0]);
    if (hint) CALL(0x106361cdu,void,u32,u32)(hint,editor.title[3][0]);
    CALL(0x1063618bu,void,u32,u32)(canvas,1);
    CALL(0x1063618bu,void,u32,u32)(WORD(canvas+0x48),1);
    CALL(0x1061db49u,void,const u32 *)(page);
    CALL(0x10635a8bu,void,u32,u32,u32)(0x106355a1u,3,7);
}

static void rows(void)
{
    screen.offset=0;
    u32 n=0;
    for (u32 f=0;f<FIELD_COUNT;++f) {
        if (!editing) {
            if (f>NATIVE || (f==INFO_APP && screen.target!=DISP_LCD)) continue;
        } else {
            if (f<=NATIVE || (f==BATTERY && side==DISP_EVF)) continue;
            if (screen.page==EDIT_NATIVE) {
                if (f!=FOCAL && f!=EV && f!=BATTERY && f!=LEVEL && f!=GRAPH) continue;
            } else if (mode==DISP_PHOTO ? (f==AUDIO || f==MOVIE_INFO) : (f==HIGHLIGHTS || f==RELEASE)) continue;
        }
        screen.fields[n++]=f;
    }
    screen.count=n;
}

static u32 move(int delta)
{
    stop_scroll();
    screen.offset=0;
    int next=(int)screen.selected+delta;
    screen.selected=next<0 ? screen.count-1 : (u32)next>=screen.count ? 0 : (u32)next;
    screen.error=0;
    update(1);
    return 0;
}
static u32 up(void) { return move(-1); }
static u32 down(void) { return move(1); }

static void enter(void)
{
    page_row=screen.selected; first_row=screen.top;
    prior=disp_draft[1+screen.page];
    editing=1;
    screen.selected=screen.top=0;
    rows();
}

static void change(void)
{
    u32 *word=&disp_draft[1+screen.page],f=field(),v=*word;
    int native=screen.page==EDIT_NATIVE;
    if (f==GRID) {
        /* Off, follow d12, 2x2, 3x3, 4x4, 6x6 and golden ratio. */
        static const unsigned char next[]={5,6,1,0,2,4,3,0};
        *word=(v&~DISP_GRID_MASK)|((u32)next[z72_lcd_grid_style(v)]<<Z72_LCD_GRID_SHIFT);
    } else if (f==LEVEL) {
        u32 style=(v&Z72_LCD_LEVEL_MASK)>>Z72_LCD_LEVEL_SHIFT;
        *word=v&~(DISP_HORIZON|Z72_LCD_LEVEL_MASK);
        if (!native && !(v&DISP_HORIZON)) *word|=DISP_HORIZON|(2u<<Z72_LCD_LEVEL_SHIFT);
        else if (style || native)
            *word|=(native ? 0 : DISP_HORIZON)|((style ? style-1 : 2)<<Z72_LCD_LEVEL_SHIFT);
    } else if (f==GRAPH) {
        if (native) *word^=Z72_LCD_WAVEFORM;
        else if (!(v&DISP_HISTOGRAM)) *word=(v&~Z72_LCD_WAVEFORM)|DISP_HISTOGRAM;
        else if (!(v&Z72_LCD_WAVEFORM)) *word|=Z72_LCD_WAVEFORM;
        else *word&=~(DISP_HISTOGRAM|Z72_LCD_WAVEFORM);
    } else if (f==RESET) *word=disp_default_layout(screen.target,screen.page);
    else *word^=disp_field_bit(f);
}

static u32 action(int right)
{
    stop_scroll();
    u32 f=field();
    screen.error=0;
    if (editing) change();
    else if (f==NATIVE || (right && f<DISP_LIVE_PAGES)) enter();
    else if (f==MASTER) disp_draft[0]^=DISP_MASTER;
    else {
        u32 flags=disp_draft[0]^disp_page_bit(f);
        if (flags&DISP_PAGES_MASK) disp_draft[0]=flags;
        else screen.error=LAST_PAGE;
    }
    update(1);
    return 0;
}

static u32 ok(void) { return action(0); }
static u32 right(void) { return action(1); }

static void home_status(void)
{
    for (u32 i=0;i<2;++i)
        home.rows[i][5]=(disp_settings(2*mode+i)&DISP_MASTER) ? 0xd2u : 0xd1u;
}

static u32 leave(int commit)
{
    stop_scroll();
    screen.error=0;
    if (editing) {
        if (!commit) disp_draft[1+screen.page]=prior;
        editing=0;
        screen.selected=page_row; screen.top=first_row;
        rows(); update(1);
        return 0;
    }
    if (commit && !disp_save_layout(screen.target,disp_draft)) {
        screen.error=SAVE_ERROR; update(1);
        return 1;
    }
    home_status();
    return z72_setup_menu_show_child(editor.header,home.header,home.callbacks);
}
static u32 done(void) { return leave(1); }
static u32 back(void) { return leave(0); }
static u32 touch(void)
{
    u32 input=0,object=0;
    CALL(0x10623521u,void,u32 *,u32 *)(&input,&object);
    if (!input || !object || *(volatile unsigned char *)(input+8)!=1 || object!=widget((const u32 *)ROTATION_PAGE,CANVAS)) return 0;
    int x=(int)HALF(input+0x12)-X,y=(int)HALF(input+0x14)-Y;
    if (y<0 || y>=DISP_H || x<0 || x>=DISP_RIGHT) return 0;
    if (!editing && y<40) { disp_draft[0]^=DISP_MASTER; update(1); return 0; }
    return editing ? done() : right();
}

static u32 ticks(void) { return CALL(0x1062e59du,u32,void)(); }
static int disp_active(void)
{
    return WORD(ROTATION_PAGE+0x28)==(u32)editor.header && CALL(0x1063c2b3u,u32,void)()==ROTATION_PAGE;
}

static int position(void) { return screen.top*DISP_PITCH+screen.offset; }
static int last_row(void) { return screen.count>DISP_ROWS ? screen.count-DISP_ROWS : 0; }

static void scroll_to(int pixels)
{
    int pos=scroll_clamp(pixels,0,last_row()*DISP_PITCH);
    if (pos==position()) return;
    int top=pos/DISP_PITCH;
    screen.selected=scroll_focus(screen.top,screen.selected,top,DISP_ROWS);
    screen.top=top;
    screen.offset=pos%DISP_PITCH;
    screen.error=0;
    update(1);
}

static void glide_frame(void)
{
    if (!pan.glide.duration) return;
    if (!disp_active()) { pan.glide.duration=0; return; }
    u32 now=ticks();
    pan.elapsed+=scroll_tick(now-pan.clock);
    pan.clock=now;
    int pos=scroll_position(&pan.glide,pan.elapsed);
    if (pos==pan.glide.end || !z72_menu_timer_schedule(16,glide_frame)) {
        pan.glide.duration=0;
        pos=pan.glide.end;
    }
    scroll_to(pos);
}

static void stop_scroll(void)
{
    pan.held=0;
    if (pan.glide.duration) z72_menu_timer_cancel(glide_frame);
    pan.glide.duration=0;
}

/* Keep the same contact disarmed even if it reverses, hits an end stop
 * or goes back to the original checkbox before lifting. */
static int row_at(int y)
{
    if (y<DISP_PAD) return -1;
    if (y>=DISP_PAD+DISP_SPAN) return screen.count;
    return (position()+y-DISP_PAD)/DISP_PITCH;
}

static void tap_row(int x,int y)
{
    int row=row_at(y);
    if (row!=row_at(pan.y) || (x<DISP_RIGHT+56)!=(pan.x<DISP_RIGHT+56)) return;
    if (y<DISP_PAD) { up(); return; }
    if (y>=DISP_PAD+DISP_SPAN) { down(); return; }
    if ((u32)row>=screen.count) return;
    int same=(u32)row==screen.selected;
    screen.selected=row; screen.error=0;
    update(0);
    if (x<DISP_RIGHT+56) ok();
    else if (same) right();
    else update(1);
}

enum { PRESS=1, DRAG=2, FLICK=3, SLOP=8 };

static void pan_input(int x,int y,u32 down,u32 kind,u32 direction,int inside)
{
    u32 now=ticks();
    if (kind==PRESS && down==1) {
        int brake=pan.held || pan.glide.duration;
        stop_scroll();
        pan.held=1; pan.tap=!brake;
        pan.x=x; pan.y=pan.last=y; pan.start=now;
        pan.drag=(struct scroll_drag){now,y,0};
        pan.sweep=(struct scroll_sweep){.moved=now,.y=y};
        return;
    }
    if (down>1 || (kind!=PRESS && kind!=DRAG && kind!=FLICK)) { stop_scroll(); return; }
    int dx=x-pan.x,dy=pan.y-y;
    int valid=x>=-X && x<720-X && y>=-Y && y<480-Y && (x!=-X || y!=-Y);
    if (kind!=PRESS || !inside || scroll_abs(dx)>=SLOP || scroll_abs(dy)>=SLOP) pan.tap=0;
    if (down) {
        if (!valid || (!pan.sweep.direction && (scroll_abs(dy)<SLOP || scroll_abs(dx)>=scroll_abs(dy)))) return;
        scroll_sample(&pan.drag,y,now);
        scroll_to(position()+pan.last-y);
        pan.last=y;
        if (scroll_moved(&pan.sweep,y,now)) {
            pan.sweep.moved=ticks();
            if (pan.sweep.count==1) pan.sweep.first_draw=pan.sweep.moved-now;
        }
        return;
    }
    pan.held=0;
    if (pan.tap) { tap_row(x,y); return; }
    int flick=kind==FLICK && valid && scroll_vertical(dy,direction) && scroll_abs(dx)<scroll_abs(dy);
    int carry=0,tail=0;
    if (!pan.sweep.direction) {
        if (!flick) return;
        carry=scroll_quick_flick(dx,dy,now-pan.start,direction,DISP_SPAN);
        tail=dy;
    } else {
        if (!flick) dy=pan.y-pan.last;
        carry=flick ? scroll_flick(&pan.drag,now,pan.start,dy,direction) : scroll_release(&pan.drag,now);
        if (flick && pan.sweep.direction!=2 && (now-pan.sweep.moved<88 || scroll_abs(pan.last-y)>=24))
            tail=pan.last-y;
        carry=scroll_swipe(&pan.sweep,carry,dx,dy,DISP_SPAN,now-pan.start,now,flick);
    }
    pan.glide=scroll_start(position(),last_row(),DISP_PITCH,carry,tail);
    pan.clock=now;
    pan.elapsed=0;
    glide_frame();
}

/* This canvas is a single picture, outside Nikon's list gesture path.
 * Capture only strokes starting in the right column. Use the stock menu
 * coordinate conversion on the peeked packet before testing the bounds. */
static int disp_consume(u32 event,u32 message)
{
    if (event!=3 || !message || WORD(message)) return 0;
    u32 packet[15];
    if (CALL(0x1053c3f3u,u32,u32,u32,u32 *)(0,0,packet)!=0x50) return 0;
    CALL(0x1053ce51u,void,u32 *)(packet);
    const unsigned char *p=(const unsigned char *)packet;
    u32 down=p[8],kind=p[9],direction=p[10];
    int x=(short)HALF((u32)p+0x12)-X,y=(short)HALF((u32)p+0x14)-Y;
    int inside=x>=DISP_RIGHT && x<DISP_W && y>=0 && y<DISP_H;
    if (kind==PRESS && down==1) {
        if (!inside) { stop_scroll(); return 0; }
    } else if (!pan.held) return 0;
    CALL(0x1053c285u,u32,u32,u32,u32 *)(message,0,packet);
    WORD(message)=0;
    pan_input(x,y,down,kind,direction,inside);
    return 1;
}

const struct z72_menu_input_client disp_input={.active=disp_active,.consume=disp_consume};

static u32 open_side(u32 which)
{
    stop_scroll();
    side=which;
    screen.target=2*mode+side;
    u32 language=CALL(0x1073b8a1u,u32,void)();
    screen.language=language==8 ? 1 : language==9 ? 2 : 0;
    screen.grid=z72_lcd_default_grid();
    editing=0;
    screen.selected=screen.top=screen.error=0;
    disp_draft[0]=disp_settings(screen.target);
    for (u32 i=0;i<DISP_LIVE_PAGES;++i) disp_draft[i+1]=disp_components(screen.target,i);
    disp_draft[DISP_NATIVE]=disp_native_options(screen.target);
    rows(); update(0);
    editor.title[0][0]=titles[mode];
    return z72_setup_menu_show_child(home.header,editor.header,editor.callbacks);
}
static u32 lcd(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return open_side(0); }
static u32 evf(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return open_side(1); }
static void home_init(const u32 *page)
{
    setup_switch_page_init(page,titles[mode],ROW_ID+side);
}

static u32 open_mode(enum disp_mode m)
{
    mode=m; side=0;
    home.title[0]=titles[mode];
    home_status();
    return opener(home.header,home.callbacks);
}
static u32 photo_open(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return open_mode(DISP_PHOTO); }
static u32 movie_open(u32 a,u32 b,u32 c,u32 d) { (void)a;(void)b;(void)c;(void)d;return open_mode(DISP_MOVIE); }
static u32 status(void) { return 0xd7u; }
/* The raised star of the Custom list while a display differs from the camera's own. */
static u32 photo_changed(void) { return disp_customized(DISP_PHOTO); }
static u32 movie_changed(void) { return disp_customized(DISP_MOVIE); }

static const struct setup_switch_menu *prepare(u32 title,u32 *parent,u32 row,z72_open_setup_choice entry)
{
    (void)parent; (void)row;
    first_label=titles[DISP_PHOTO]=title;
    opener=entry;
    const z72_menu_callback actions[]={lcd,evf};
    setup_switch_prepare(&home,ROW_ID,actions,home_init);
    /* The Setup layout puts the status picture to the right of the label. */
    const u32 *setup=(const u32 *)Z72_SETUP_MENU;
    home.header[0]=setup[0];
    home.header[1]=setup[1];
    home.title[1]=1;
    for (u32 r=0;r<2;++r) {
        for (u32 i=0;i<7;++i) home.rows[r][i]=((const u32 *)setup[3])[i];
        home.rows[r][0]=text(LCD+r);
        home.rows[r][1]=home.rows[r][2]=0xffffu;
        home.rows[r][6]=ROW_ID+r;
        home.rows[r][4]=0x1001;
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *e=home.events[r][i];
            if (e[0]==0x257 || e[0]==0x25c || e[0]==0x27d || e[0]==0x252) {
                e[1]=(u32)actions[r]; e[2]=0; e[3]=0x430;
            }
        }
    }
    static const u32 events[][4]={
        {0x24f,(u32)done,0,0x430}, {0x252,(u32)done,0,0x430},
        {0x254,(u32)up,0,0x430}, {0x255,(u32)down,0,0x430},
        {0x256,(u32)back,0,0x430}, {0x257,(u32)right,0,0x430},
        {0x25c,(u32)ok,0,0x430}, {0x26e,(u32)up,0,0x430}, {0x26f,(u32)down,0,0x430},
        {0x270,(u32)right,0,0x430}, {0x271,(u32)back,0,0x430},
        {0x27d,(u32)ok,0,0x430}, {0x27f,(u32)back,0,0x430},
        {0x2cb,(u32)touch,0,0x430}, {0x2cf,(u32)back,0,0x430}, {0x31a,0,0,0x430}
    };
    /* Stock single-event-row page, with a separate canvas and native labels. */
    const u32 *stock=(const u32 *)0xb1853fb4u;
    for (u32 i=0;i<6;++i) editor.header[i]=stock[i];
    const u32 *heading=(const u32 *)Z72_PHOTO_GRID_WIDGETS;
    const u32 *arrow=(const u32 *)Z72_PHOTO_PREVIEW_WIDGETS+6*8;
    for (u32 i=0;i<8;++i) {
        editor.title[0][i]=editor.title[1][i]=editor.title[3][i]=heading[i];
        editor.title[4][i]=arrow[i];
    }
    editor.title[1][4]=xy(76,55); editor.title[1][5]=xy(698,102);
    editor.title[1][7]=CAPTION<<16;
    u32 *canvas=editor.title[2];
    canvas[1]=6; canvas[4]=xy(X,Y); canvas[5]=xy(X+DISP_W,Y+DISP_H);
    canvas[6]=1; canvas[7]=(CANVAS<<16)|1u;
    editor.title[3][4]=xy(76,426); editor.title[3][5]=xy(700,478);
    editor.title[3][7]=HINT<<16;
    editor.title[5][6]=editor.title[5][7]=1;
    editor.map=(u32)events;
    editor.header[2]=(u32)editor.title;
    editor.header[4]=(u32)&editor.map;
    editor.callbacks[0]=(u32)init;
    for (u32 i=1;i<5;++i) editor.callbacks[i]=home.callbacks[i];
    return &home;
}

static const struct setup_switch_menu *prepare_movie(u32 title,u32 *parent,u32 row,z72_open_setup_choice entry)
{
    (void)entry; (void)parent; (void)row;
    titles[DISP_MOVIE]=title;
    return &home;
}

static const unsigned short font_labels[]={1+LEVEL};
static const struct z72_menu_font font={glyphs,sizeof(glyphs)/sizeof(*glyphs),font_labels,1};
const struct z72_feature_setup disp_menu={
    .group=Z72_SETUP_GROUP,.label_count=1+LABEL_COUNT,.label=label,.open=photo_open,.value=status,
    .prepare=prepare,.menu_font=&font,.changed=photo_changed,
    .help_text={
        u"Set up the photo DISP pages for\nthe monitor and viewfinder. Choose\nwhich pages to cycle through and\nwhich information each one shows.",
        u"设置后屏和取景器的照片 DISP 页面。\n可选择参与循环的页面，以及每页\n显示的信息。",
        u"設定背面螢幕與觀景器的相片 DISP\n頁面。可選擇參與循環的頁面，以及\n各頁顯示的資訊。",
    }
};
static const struct z72_feature_setup movie_menu={
    .group=Z72_SETUP_GROUP,.labels={u"Custom movie DISP",u"自定义视频 DISP",u"自訂短片 DISP"},
    .open=movie_open,.value=status,.prepare=prepare_movie,.changed=movie_changed,
    .help_text={
        u"Set up the movie DISP pages for\nthe monitor and viewfinder. Choose\nwhich pages to cycle through and\nwhich information each one shows.",
        u"设置后屏和取景器的视频 DISP 页面。\n可选择参与循环的页面，以及每页\n显示的信息。",
        u"設定背面螢幕與觀景器的短片 DISP\n頁面。可選擇參與循環的頁面，以及\n各頁顯示的資訊。",
    }
};
__attribute__((visibility("hidden"))) const struct z72_feature z72_custom_movie_disp={.setup=&movie_menu,.reset_custom=disp_reset_movie};
