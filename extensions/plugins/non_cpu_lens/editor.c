/* SPDX-License-Identifier: MIT */
#include "features.h"
#include "feature_labels.h"
#include "lens_data.h"
#include "photo_grid_layout.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define WORD Z72_SWITCH_WORD
#define CALL Z72_SWITCH_CALL
#define BYTE(a) (*(volatile unsigned char *)(a))
#define HALF(a) (*(volatile unsigned short *)(a))

enum {
    LENS_PAGE=0x213, PAGE_HEADER=0xb18541f4u, NATIVE_MAP=0x117e7748u,
    NATIVE_CALLBACKS=0x10969958u, NATIVE_INIT=0x106ff951u, EVENTS=23,
    NATIVE_DRAFT_SLOT=0xb18269ecu, NATIVE_FOCAL_VALUES=0xb18268acu,
    NATIVE_APERTURES=0xb182694cu, NATIVE_FIELD=0xb182670au,
    FOCAL_FIELD=1, NUMBER_VALUE=0xafau, FOCAL_VALUE=0xafbu,
    NATIVE_PRESETS=0x109602fcu, PRESET_COUNT=41,
    DIGITS=5, DIGIT_Y=156, DIGIT_W=66, DIGIT_H=91,
    BUTTON_Y=284, BUTTON_W=108, BUTTON_H=55, MINUS_X=237, PLUS_X=430,
    CANVAS=0x3880, LENS_NUMBER, UNIT, STATUS, FOOTER
};

enum { TITLE_TEXT, NUMBER_TEXT, UNIT_TEXT, CONTROLS_TEXT, FOOTER_TEXT,
       SAVE_ERROR_TEXT, RANGE_ERROR_TEXT, TEXT_COUNT };
enum { HEADING_WIDGET, NUMBER_WIDGET, CANVAS_WIDGET, UNIT_WIDGET,
       STATUS_WIDGET, FOOTER_WIDGET, BACK_WIDGET, END_WIDGET };

static const u32 steps[DIGITS]={10000,1000,100,10,1};
static const u32 digit_x[DIGITS]={141,219,297,375,477};
static u32 native_callbacks[5],native_events[EVENTS][4],native_map,*parent;
static int ready;
static struct {
    u32 header[6],widgets[END_WIDGET+1][8],map,callbacks[5];
    u32 slot,digit,draft,apertures[Z72_LENS_SLOTS],label,status;
    int returning;
} editor;
static struct z72_menu_dynamic_text number_text={.rows=1,.units=20,.latin_style=4};

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const texts[TEXT_COUNT][3]={
        {u"Focal length",u"焦距",u"焦距"},
        {u"Lens No. ",u"镜头编号 ",u"鏡頭編號 "},
        {u"mm",u"mm",u"mm"},
        {u"L/R selects digit   U/D changes value",u"左右选位   上下改值",u"左右選位   上下改值"},
        {u"OK Save   MENU Cancel",u"OK 保存   MENU 取消",u"OK 儲存   MENU 取消"},
        {u"Could not save focal length",u"无法保存焦距",u"無法儲存焦距"},
        {u"Maximum focal length is 4000 mm",u"焦距上限为 4000 mm",u"焦距上限為 4000 mm"}
    };
    return texts[offset][language<3 ? language : 0];
}

static void bind(u32 first,u32 icon)
{
    (void)icon;
    editor.label=first;
}

static const struct z72_menu_resources resources={
    .labels=TEXT_COUNT,.label=label,.bind=bind,.dynamic=&number_text
};

static u32 widget(const u32 *page,u32 id)
{
    return page[3] ? CALL(0x10635cefu,u32,u32,u32)(id,page[3]) : 0;
}

static void set_text(const u32 *page,u32 id,u32 text)
{
    const u32 item=widget(page,id);
    if (item) CALL(0x106361c9u,void,u32,u32,u32)(item,text,1);
}

static void redraw(const u32 *page)
{
    if (!page[3] || !CALL(0x10635d05u,u32,u32)(page[3])) return;
    CALL(0x1061db49u,void,const u32 *)(page);
    CALL(0x10635a8bu,void,u32,u32,u32)(0x106355a1u,3,7);
}

__attribute__((target("hwdiv"))) static void show_focal(const u32 *page,u32 focal)
{
    const u32 value=widget(page,FOCAL_VALUE);
    if (!value) return;
    char text[8],*out=text;
    if (!focal || focal>Z72_LENS_FOCAL_LIMIT) {
        *out++='-';
        *out++='-';
    } else {
        for (u32 i=0;i<DIGITS;++i) {
            const u32 digit=focal/steps[i];
            focal%=steps[i];
            if (i==DIGITS-1 && !digit) break;
            if (i<3 && !digit && out==text) continue;
            if (i==DIGITS-1) *out++='.';
            *out++=(char)('0'+digit);
        }
    }
    *out=0;
    CALL(0x10636a07u,void,const char *,u32,u32)(text,1,0x2a);
    CALL(0x106361cdu,void,u32,u32)(value,1);
}

static void restore_focal(const u32 *page,int paint)
{
    const u32 selected=WORD(NATIVE_DRAFT_SLOT);
    if (selected>=Z72_LENS_SLOTS) return;
    const u32 focal=z72_lens_focal(selected);
    /* Stock focus changes substitute the placeholder for unlisted values. */
    WORD(NATIVE_FOCAL_VALUES+selected*8+4)=focal;
    const u32 *presets=(const u32 *)NATIVE_PRESETS;
    for (u32 i=0;i<PRESET_COUNT;++i)
        if (presets[i*2]==focal) return;
    show_focal(page,focal);
    if (paint) redraw(page);
}

static void restore_parent(const u32 *page)
{
    editor.returning=0;
    BYTE(NATIVE_FIELD)=FOCAL_FIELD;
    WORD(NATIVE_DRAFT_SLOT)=editor.slot;
    for (u32 i=0;i<Z72_LENS_SLOTS;++i)
        WORD(NATIVE_APERTURES+i*8+4)=editor.apertures[i];
    const u32 number=widget(page,NUMBER_VALUE);
    if (number) {
        /* Redraw the native number and its dependent values from the staged slot. */
        CALL(0x106ffb3du,void,u32,u32)(number,0);
        CALL(0x106ff885u,void,const u32 *)(page);
        CALL(0x106ff7d9u,void,const u32 *)(page);
    }
    restore_focal(page,0);
}

static void parent_init(const u32 *page)
{
    CALL(NATIVE_INIT,void,const u32 *)(page);
    if (editor.returning) restore_parent(page);
    else restore_focal(page,0);
}

static u32 xy(u32 x,u32 y) { return x|(y<<16); }

static void fill(u32 origin,u32 x,u32 y,u32 w,u32 h,u32 rgba)
{
    const u32 rect[]={xy(x,y),xy(x+w,y+h)},paint[]={2,rgba};
    CALL(0x1074c3cdu,void,const u32 *,const u32 *,const u32 *,u32)(rect,&origin,paint,0);
}

__attribute__((target("hwdiv"))) static void draw(u32 item)
{
    static const unsigned char segments[10]={
        0x77,0x24,0x5d,0x6d,0x2e,0x6b,0x7b,0x25,0x7f,0x6f
    };
    static const unsigned char bounds[7][4]={
        {6,0,27,5},{0,5,5,23},{34,5,5,23},{6,28,27,5},
        {0,33,5,23},{34,33,5,23},{6,56,27,5}
    };
    CALL(0x10739c3bu,void,u32)(item);
    if (!WORD(item+0x44)) return;
    const u32 origin=CALL(0x10739c47u,u32,u32)(item);
    const u32 light=0xf4f6fcffu, panel=0x36404cffu;
    u32 focal=editor.draft;
    for (u32 i=0;i<DIGITS;++i) {
        const u32 value=focal/steps[i],x=digit_x[i];
        focal%=steps[i];
        const int selected=i==editor.digit;
        fill(origin,x,DIGIT_Y,DIGIT_W,DIGIT_H,selected ? 0xf4c95affu : panel);
        const unsigned char mask=segments[value];
        for (u32 s=0;s<7;++s) {
            const unsigned char *r=bounds[s];
            if (mask&(1u<<s))
                fill(origin,x+14+r[0],DIGIT_Y+15+r[1],r[2],r[3],selected ? 0x1e2530ffu : light);
        }
    }
    fill(origin,454,229,8,8,light);
    fill(origin,MINUS_X,BUTTON_Y,BUTTON_W,BUTTON_H,panel);
    fill(origin,PLUS_X,BUTTON_Y,BUTTON_W,BUTTON_H,panel);
    fill(origin,MINUS_X+40,BUTTON_Y+25,28,5,light);
    fill(origin,PLUS_X+40,BUTTON_Y+25,28,5,light);
    fill(origin,PLUS_X+52,BUTTON_Y+14,5,27,light);
}

static void touch_widget(u32 object,u32 state) { (void)object; (void)state; }

static void editor_init(const u32 *page)
{
    const u32 canvas=widget(page,CANVAS);
    if (canvas && HALF(canvas+4)==6 && WORD(canvas+0x4c)==0x106eefb3u) {
        CALL(0x1062262fu,void,u32,void (*)(u32,u32))(canvas,touch_widget);
        CALL(0x106232efu,void,u32,u32,u32,u32)(canvas,0x05cb02cbu,0,0);
        WORD(canvas+0xcc)=0;
        WORD(canvas+0x4c)=(u32)draw;
    }
    struct z72_menu_text_edit edit;
    z72_menu_text_begin(&edit,&number_text);
    const unsigned short *prefix=label(edit.language==8 ? 1 : edit.language==9 ? 2 : 0,NUMBER_TEXT);
    unsigned short text[20];
    u32 length=0,number=editor.slot+1;
    while (*prefix) text[length++]=*prefix++;
    text[length++]=(unsigned short)(u'0'+number/10);
    text[length++]=(unsigned short)(u'0'+number%10);
    text[length]=0;
    const u32 resource=z72_menu_text_put(&edit,text);
    z72_menu_text_end(&edit);
    set_text(page,LENS_NUMBER,resource);
    set_text(page,STATUS,editor.label+editor.status);
}

static void update(u32 status)
{
    const u32 *page=(const u32 *)ROTATION_PAGE;
    if (editor.status!=status) {
        editor.status=status;
        set_text(page,STATUS,editor.label+status);
    }
    redraw(page);
}

__attribute__((target("hwdiv"))) static void change(int up)
{
    const u32 step=steps[editor.digit],old=(editor.draft/step)%10u;
    const u32 next=(old+(up ? 1u : 9u))%10u;
    editor.draft=editor.draft-old*step+next*step;
    update(CONTROLS_TEXT);
}

static void select_digit(u32 digit)
{
    editor.digit=digit;
    update(CONTROLS_TEXT);
}

static void digit_left(void) { select_digit((editor.digit+DIGITS-1)%DIGITS); }
static void digit_right(void) { select_digit((editor.digit+1)%DIGITS); }
static void increase(void) { change(1); }
static void decrease(void) { change(0); }

static void back(void)
{
    editor.returning=1;
    if (!CALL(0x1063a7a7u,u32,u32,u32)(2,LENS_PAGE)) {
        editor.returning=0;
        return;
    }
    if (editor.returning) restore_parent(parent);
    CALL(0x10635a8bu,void,u32,u32,u32)(0x106355a1u,3,7);
}

static void save(void)
{
    if (editor.draft>Z72_LENS_FOCAL_LIMIT) {
        update(RANGE_ERROR_TEXT);
        return;
    }
    if (!z72_lens_save_focal(editor.slot,editor.draft)) {
        update(SAVE_ERROR_TEXT);
        return;
    }
    back();
}

static int pointer(u32 *input,u32 *object)
{
    CALL(0x10623521u,void,u32 *,u32 *)(input,object);
    return *input && *object && BYTE(*input+8)==1;
}

static void edit_touch(void)
{
    u32 input=0,object=0;
    if (!pointer(&input,&object) || object!=widget((const u32 *)ROTATION_PAGE,CANVAS)) return;
    const u32 x=HALF(input+0x12),y=HALF(input+0x14);
    if (y>=DIGIT_Y && y<DIGIT_Y+DIGIT_H) {
        for (u32 i=0;i<DIGITS;++i) {
            if (x>=digit_x[i] && x<digit_x[i]+DIGIT_W) {
                select_digit(i);
                return;
            }
        }
    }
    if (y>=BUTTON_Y && y<BUTTON_Y+BUTTON_H) {
        if (x>=MINUS_X && x<MINUS_X+BUTTON_W) decrease();
        if (x>=PLUS_X && x<PLUS_X+BUTTON_W) increase();
    }
}

static void text_widget(u32 *row,u32 resource,u32 id,u32 x,u32 y,u32 width)
{
    const u32 *heading=(const u32 *)Z72_PHOTO_GRID_WIDGETS;
    for (u32 i=0;i<8;++i) row[i]=heading[i];
    row[0]=resource;
    row[4]=xy(x,y);
    row[5]=xy(x+width,y+40);
    row[7]=id<<16;
}

static void prepare_page(void)
{
    static const u32 events[][4]={
        {0x24f,(u32)back,0,0x430}, {0x252,(u32)back,0,0x430},
        {0x254,(u32)increase,0,0x430}, {0x255,(u32)decrease,0,0x430},
        {0x256,(u32)digit_left,0,0x430}, {0x257,(u32)digit_right,0,0x430},
        {0x25c,(u32)save,0,0x430}, {0x26e,(u32)increase,0,0x430},
        {0x26f,(u32)decrease,0,0x430}, {0x270,(u32)digit_right,0,0x430},
        {0x271,(u32)digit_left,0,0x430}, {0x27d,(u32)save,0,0x430},
        {0x27f,(u32)back,0,0x430}, {0x2cb,(u32)edit_touch,0,0x430},
        {0x2cf,(u32)back,0,0x430}, {0x31a,0,0,0x430}
    };
    const u32 *stock=(const u32 *)0xb1853fb4u;
    for (u32 i=0;i<6;++i) editor.header[i]=stock[i];
    for (u32 i=0;i<8;++i) {
        editor.widgets[HEADING_WIDGET][i]=((const u32 *)Z72_PHOTO_GRID_WIDGETS)[i];
        editor.widgets[BACK_WIDGET][i]=((const u32 *)Z72_PHOTO_PREVIEW_WIDGETS)[6*8+i];
    }
    editor.widgets[HEADING_WIDGET][0]=editor.label+TITLE_TEXT;
    text_widget(editor.widgets[NUMBER_WIDGET],editor.label+NUMBER_TEXT,LENS_NUMBER,88,83,580);
    u32 *canvas=editor.widgets[CANVAS_WIDGET];
    canvas[1]=6;
    canvas[4]=xy(76,132);
    canvas[5]=xy(689,369);
    canvas[6]=1;
    canvas[7]=(CANVAS<<16)|1u;
    text_widget(editor.widgets[UNIT_WIDGET],editor.label+UNIT_TEXT,UNIT,560,188,78);
    text_widget(editor.widgets[STATUS_WIDGET],editor.label+CONTROLS_TEXT,STATUS,88,384,585);
    text_widget(editor.widgets[FOOTER_WIDGET],editor.label+FOOTER_TEXT,FOOTER,88,435,585);
    editor.widgets[END_WIDGET][6]=editor.widgets[END_WIDGET][7]=1;
    editor.map=(u32)events;
    editor.header[2]=(u32)editor.widgets;
    editor.header[4]=(u32)&editor.map;
    editor.callbacks[0]=(u32)editor_init;
    for (u32 i=1;i<5;++i) editor.callbacks[i]=WORD(0x10969c14u+4*i);
}

static void open_editor(void)
{
    const u32 slot=WORD(NATIVE_DRAFT_SLOT);
    if (slot>=Z72_LENS_SLOTS || !z72_setup_menu_can_open()) return;
    editor.returning=0;
    editor.slot=slot;
    editor.draft=z72_lens_focal(slot);
    if (editor.draft>Z72_LENS_FOCAL_LIMIT) editor.draft=0;
    editor.digit=3;
    editor.status=CONTROLS_TEXT;
    for (u32 i=0;i<Z72_LENS_SLOTS;++i)
        editor.apertures[i]=WORD(NATIVE_APERTURES+i*8+4);
    (void)z72_setup_menu_open(editor.header,editor.callbacks);
}

static void right(void)
{
    if (BYTE(NATIVE_FIELD)==FOCAL_FIELD) {
        open_editor();
        return;
    }
    CALL(0x106ffd77u,void,void)();
    restore_focal(parent,1);
}

static void left(void)
{
    if (BYTE(NATIVE_FIELD)==FOCAL_FIELD) return;
    CALL(0x106ffd71u,void,void)();
    restore_focal(parent,1);
}

static void up(void)
{
    CALL(0x106ffc57u,void,void)();
    restore_focal(parent,1);
}

static void down(void)
{
    CALL(0x106ffc69u,void,void)();
    restore_focal(parent,1);
}

static void touch_focus(void)
{
    u32 input=0,object=0;
    const int focal=pointer(&input,&object) && object==widget(parent,FOCAL_VALUE);
    CALL(0x106fff11u,void,void)();
    restore_focal(parent,1);
    if (focal && BYTE(NATIVE_FIELD)==FOCAL_FIELD) open_editor();
}

static int prepare(void)
{
    parent=(u32 *)CALL(0x1061daafu,u32,u32,u32)(2,LENS_PAGE);
    if (!parent || parent[0]!=0x02130002u || parent[4]!=NATIVE_CALLBACKS || parent[10]!=PAGE_HEADER ||
        WORD(PAGE_HEADER+0x10)!=0x11810fdcu || WORD(0x11810fdcu)!=NATIVE_MAP ||
        WORD(NATIVE_CALLBACKS)!=NATIVE_INIT || WORD(NATIVE_MAP+16u*(EVENTS-1))!=0x31au ||
        !z72_lens_profiles_prepare()) return 1;
    const u32 *stock=(const u32 *)NATIVE_MAP;
    for (u32 i=0;i<EVENTS;++i) {
        u32 *event=native_events[i];
        for (u32 j=0;j<4;++j) event[j]=stock[4*i+j];
        switch (event[0]) {
        case 0x254: case 0x26e: event[1]=(u32)up; break;
        case 0x255: case 0x26f: event[1]=(u32)down; break;
        case 0x256: case 0x271: event[1]=(u32)left; break;
        case 0x257: case 0x270: event[1]=(u32)right; break;
        case 0x2cb: event[1]=(u32)touch_focus; break;
        default: break;
        }
    }
    for (u32 i=0;i<5;++i) native_callbacks[i]=((const u32 *)NATIVE_CALLBACKS)[i];
    native_callbacks[0]=(u32)parent_init;
    native_map=(u32)native_events;
    prepare_page();
    ready=1;
    return 1;
}

static void install(void)
{
    if (!ready) return;
    z72_lens_profiles_install();
    __atomic_store_n(&WORD(PAGE_HEADER+0x10),(u32)&native_map,__ATOMIC_RELEASE);
    __atomic_store_n(parent+4,(u32)native_callbacks,__ATOMIC_RELEASE);
}

static void load(void) { if (ready) z72_lens_profiles_load(); }
static void update_profiles(void) { if (ready) z72_lens_profiles_update(); }

__attribute__((visibility("hidden"))) const struct z72_feature z72_non_cpu_lens={
    .prepare_hooks=prepare,.install_hooks=install,.resources=&resources,
    .load_settings=load,.after_live=update_profiles
};
