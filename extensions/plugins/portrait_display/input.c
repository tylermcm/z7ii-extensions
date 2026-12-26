/* SPDX-License-Identifier: MIT */
#include "portrait.h"
#include "i_menu.h"
#include "../camera_probe/zoom_log.h"
#include "menu_scroll_trace.h"

enum {
    APP_SWITCH_STOCK=0x1053cf67u,
    COLOR_KEY=0x105b5807u, COLOR_DETAIL_KEY=0x10658f75u,
    TOUCH_SLOT=0xb181da00u, TOUCH_STOCK=0x1053d635u,
    NAV_MODE=0xb18241dcu, NAV_SLOT=0xb18241e4u, NAV_TABLE=0x123be178u,
    NAV_MODES=18u, NAV_COUNT=0xb203250cu, NAV_INDEX=0xb2032510u
};

static void menu_switch(u32 kind,u32 event)
{
    if (kind==4) {
        u32 child=0;
        enum page page=current_page();
        if ((WORD(DISPLAY_OUTPUTS)&7u)==1 && (grid_page(page) || page==SETTING) &&
            is_rotated(menu_orientation())) {
            switch (event) {
            case 0x00100002u: child=1; break;
            case 0x00100012u: child=10; break;
            case 0x0010001bu: child=14; break;
            }
        }
        set_external_app(child);
    }
    CALL(APP_SWITCH_STOCK,void,u32,u32)(kind,event);
}

static u32 external_key(u32 app,u32 key)
{
    if (key<2 || key>5 || BYTE(APP_CURRENT)!=app || (WORD(DISPLAY_OUTPUTS)&7u)!=1 ||
        current_page()!=EXTERNAL_SETTING) return key;
    u32 layout=menu_orientation();
    if (layout==UPSIDE_DOWN) return key^1u;
    static const unsigned char rotated[2][4]={{4,5,3,2},{5,4,2,3}};
    return is_portrait(layout) ? rotated[layout-1][key-2] : key;
}

static u32 picture_key(u32 key)
{
    return external_key(1,key);
}

static u32 rotate_setting_direction(u32 direction,u32 layout)
{
    if (layout==UPSIDE_DOWN) return direction^1u;
    static const unsigned char rotated[2][4]={{3,2,0,1},{2,3,1,0}};
    return rotated[layout-1][direction];
}

static u32 photo_setting_direction(u32 direction)
{
    u32 layout=menu_orientation();
    if (is_rotated(layout) && (WORD(DISPLAY_OUTPUTS)&7u)==1 && current_page()==SETTING)
        return rotate_setting_direction(direction,layout);
    return direction;
}

const struct z72_photo_i_client portrait_photo_i={
    .map_picture_key=picture_key,.map_setting_direction=photo_setting_direction
};

static void color_key(u32 key) { CALL(COLOR_KEY,void,u32)(external_key(10,key)); }
static void color_detail_key(u32 key) { CALL(COLOR_DETAIL_KEY,void,u32)(external_key(14,key)); }

enum { TOUCH_W=1024, TOUCH_H=682, TOUCH_BYTES=0x3c };

/* Match scale_box's floor-rounded edges when converting a touched pixel back. */
__attribute__((target("hwdiv")))
static int unscale_pixel(int pixel,int scale)
{
    return ((pixel+1)*UNIT_SCALE-1)/scale;
}

static void menu_touch_point(short *point,enum page page,u32 orientation)
{
    if (orientation==UPSIDE_DOWN) {
        if (point[0]>=0 && point[0]<TOUCH_W && point[1]>=0 && point[1]<TOUCH_H) {
            point[0]=(short)(TOUCH_W-1-point[0]);
            point[1]=(short)(TOUCH_H-1-point[1]);
        }
        return;
    }
    int x=(point[0]*LCD_W+TOUCH_W/2)/TOUCH_W;
    int y=(point[1]*LCD_H+TOUCH_H/2)/TOUCH_H;
    int u=orientation==2 ? LCD_H-1-y : y;
    int v=orientation==2 ? x : LCD_W-1-x;
    int stock_x=-1, stock_y=-1;

    if (u>=0 && u<LCD_H && v>=0 && v<LCD_W) {
        if (grid_page(page)) {
            if (v>=GRID_TOP && v<GRID_TOP+3*CELL_H) {
                int row=(v-GRID_TOP)/CELL_H, col=u/CELL_W;
                int cell=row*4+col;
                stock_x=(cell%6)*CELL_W+u%CELL_W;
                stock_y=OLD_TOP+(cell/6)*CELL_H+(v-GRID_TOP)%CELL_H;
            } else if (v>=FOOTER_Y && v<FOOTER_DY+fixed_product(LCD_H,FOOTER_SCALE)) {
                stock_x=unscale_pixel(u-FOOTER_DX,FOOTER_SCALE);
                stock_y=unscale_pixel(v-FOOTER_DY,FOOTER_SCALE);
            } else if (page==DIAL && v>=DIAL_TOP && v<GRID_TOP) {
                stock_x=unscale_pixel(u,WIDTH_SCALE);
                stock_y=unscale_pixel(v-DIAL_SHIFT,WIDTH_SCALE);
            }
        } else if (page==LIVE_ADJUST) {
            if (v>=ADJUST_DY+fixed_product(ADJUST_TOP,ADJUST_SCALE) &&
                v<=ADJUST_DY+fixed_product(ADJUST_BOTTOM,ADJUST_SCALE)) {
                stock_x=unscale_pixel(u-ADJUST_DX,ADJUST_SCALE);
                stock_y=unscale_pixel(v-ADJUST_DY,ADJUST_SCALE);
            } else if (u>=HUD_DX && v>=HUD_DY && v<HUD_DY+fixed_product(HUD_STOCK_BOTTOM,HUD_SCALE)) {
                stock_x=unscale_pixel(u-HUD_DX,HUD_SCALE);
                stock_y=unscale_pixel(v-HUD_DY,HUD_SCALE);
            }
        } else {
            int shift=page==SETTING ? SETTING_SHIFT : EXTERNAL_SHIFT;
            int sy=page==SETTING ? UNIT_SCALE : WIDTH_SCALE;
            if (v>=shift && v<shift+fixed_product(LCD_H,sy)) {
                stock_x=unscale_pixel(u,WIDTH_SCALE);
                stock_y=unscale_pixel(v-shift,sy);
            }
        }
    }

    /* Outside the visible controls, send a no-hit point and retain the release event. */
    if (stock_x<0 || stock_x>=LCD_W || stock_y<0 || stock_y>=LCD_H) {
        point[0]=point[1]=-4;
        return;
    }
    point[0]=(short)((stock_x*TOUCH_W+LCD_W/2)/LCD_W);
    point[1]=(short)((stock_y*TOUCH_H+LCD_H/2)/LCD_H);
}

static void portrait_touch(const u32 *event)
{
#if Z72_MENU_SCROLL_TRACE
    z72_scroll_trace_input(event);
#endif
    void (*stock)(const u32 *)=CALL(TOUCH_STOCK,void,const u32 *);
    probe_touch(event);
    if (!event || (WORD(DISPLAY_OUTPUTS)&7u)!=1 || !rotation_enabled()) {
        stock(event);
        return;
    }
    enum page page=current_page();
    u32 orientation=page==LIVE_ADJUST ? adjustment_orientation() : menu_orientation();
    u32 kind=((const unsigned char *)event)[9];
    if (!is_rotated(orientation) || (!grid_page(page) && !setting_page(page) && page!=LIVE_ADJUST) ||
        !kind || kind>=9) {
        stock(event);
        return;
    }

    /* The native callback copies this event into the queue synchronously. */
    union { u32 words[TOUCH_BYTES/4]; short points[TOUCH_BYTES/2]; } local;
    for (u32 i=0;i<TOUCH_BYTES/4;++i) local.words[i]=event[i];
    static const unsigned char point_offsets[]={0x12,0x1a,0x28,0x2c,0x30,0x34};
    for (u32 i=0;i<sizeof(point_offsets);++i) {
        short *point=local.points+point_offsets[i]/2;
        if (i==0 || point[0] || point[1]) menu_touch_point(point,page,orientation);
    }
    stock(local.words);
}

static u32 portrait_nav(u32 direction)
{
    u32 mode=BYTE(NAV_MODE);
    if (mode>=NAV_MODES) return 0;
    u32 (*stock)(u32)=CALL(WORD(NAV_TABLE+8*mode),u32,u32);
    enum page page=current_page();
    u32 layout=menu_orientation();
    if (!is_rotated(layout) || direction>=4 || (WORD(DISPLAY_OUTPUTS)&7u)!=1)
        return stock(direction);
    if (page==SETTING) return stock(rotate_setting_direction(direction,layout));
    if (layout==UPSIDE_DOWN && grid_page(page)) return stock(direction^1u);
    if (page!=GRID || BYTE(I_MENU_STATE)!=0 || mode!=0 || WORD(NAV_COUNT)!=12)
        return stock(direction);
    u32 current=CALL(0x10601e77,u32,void)();
    if (current>=12) return stock(direction);

    /* Stock direction order is up, down, right, left. In portrait,
     * horizontal movement follows item order across row boundaries. */
    int sign=layout==2 ? 1 : -1;
    int step=(direction<2 ? 1 : 4)*sign;
    if (direction&1u) step=-step;
    u32 target=current;
    for (;;) {
        target=(u32)(((int)target+step+12)%12);
        if (target==current) break;
        u32 item[2];
        CALL(0x1060262b,void,u32 *,u32)(item,target);
        if (!item[0]) break;
    }
    WORD(NAV_INDEX)=target;
    CALL(0x1060263b,void,u32)(target);
    return 0;
}


/* C 1.70 uses +0x70 as the touch-only rectangle for these live LCD
 * buttons. The native hit test adds the margins at +0x78 to that rectangle. */
void portrait_live_touch(u32 orientation)
{
    /* Shutter speed, aperture, ISO, touch AF mode, and i. */
    static const struct { u32 record,action; } controls[]={
        {0xb181e2ccu,0x10523f79u}, {0xb181e4acu,0x105240d5u}, {0xb181e89cu,0x1052445fu},
        {0xb1820054u,0x10527795u}, {0xb1821404u,0x10527853u}
    };
    static struct { u32 object,left_top,right_bottom; } saved[sizeof(controls)/sizeof(controls[0])];
    const u32 lcd_root=0xb202ce28u;
    if (BYTE(0xb181da91u) || WORD(0xb202ce08u)!=lcd_root ||
        (WORD(DISPLAY_OUTPUTS)&7u)!=1 || !rotation_enabled()) orientation=0;

    for (u32 i=0;i<sizeof(controls)/sizeof(controls[0]);++i) {
        u32 record=controls[i].record, object=WORD(record+0x24);
        if (!ram_words(object,0x90/4)) {
            saved[i].object=0;
            continue;
        }
        u32 left_top=WORD(object+0x70), right_bottom=WORD(object+0x74);
        u32 owned=object==saved[i].object && left_top==saved[i].left_top &&
                  right_bottom==saved[i].right_bottom;
        if (orientation && WORD(object+0x48)==lcd_root && WORD(object+0x8c)==controls[i].action &&
            WORD(object+0x80) && (owned || !(left_top|right_bottom))) {
            const volatile short *rect=(const volatile short *)(record+4);
            struct z72_lcd_box box={rect[0],rect[1],rect[2]-rect[0],rect[3]-rect[1]};
            if (orientation==UPSIDE_DOWN || relocate_live(&box)) {
                box=z72_lcd_rotate_box(box,orientation);
                const volatile short *pad=(const volatile short *)(object+0x78);
                /* Rotate the touch margins with the visible button. */
                static const unsigned char margins[3][4]={{3,0,1,2},{1,2,3,0},{2,3,0,1}};
                const unsigned char *rotated=margins[orientation-1];
                int x=box.x+pad[0]-pad[rotated[0]];
                int y=box.y+pad[1]-pad[rotated[1]];
                int right=box.x+box.w-pad[2]+pad[rotated[2]];
                int bottom=box.y+box.h-pad[3]+pad[rotated[3]];
                u32 start=(u32)(unsigned short)x|((u32)(unsigned short)y<<16);
                u32 end=(u32)(unsigned short)right|((u32)(unsigned short)bottom<<16);
                if (start!=left_top) WORD(object+0x70)=start;
                if (end!=right_bottom) WORD(object+0x74)=end;
                saved[i].object=object;
                saved[i].left_top=start;
                saved[i].right_bottom=end;
                continue;
            }
        }
        if (owned) WORD(object+0x70)=WORD(object+0x74)=0;
        saved[i].object=0;
    }
}


int portrait_input_ready(void)
{
    if (WORD(0x11901f2cu)!=SHOOTING_MODE || WORD(APP_ROOTS)!=LIVE_APP ||
        WORD(TOUCH_SLOT)!=TOUCH_STOCK || WORD(I_MENU_APP)!=APP_SWITCH_STOCK ||
        WORD(COLOR_APP+0x14)!=COLOR_KEY ||
        WORD(COLOR_DETAIL_APP+0x14)!=COLOR_DETAIL_KEY) return 0;
    for (u32 mode=0;mode<NAV_MODES;++mode)
        if (WORD(NAV_SLOT+8*mode)!=WORD(NAV_TABLE+8*mode)) return 0;
    return 1;
}

void portrait_input_install(void)
{
    for (u32 mode=0;mode<NAV_MODES;++mode) WORD(NAV_SLOT+8*mode)=(u32)portrait_nav;
    WORD(TOUCH_SLOT)=(u32)portrait_touch;
    WORD(COLOR_APP+0x14)=(u32)color_key;
    WORD(COLOR_DETAIL_APP+0x14)=(u32)color_detail_key;
    __atomic_store_n(&WORD(I_MENU_APP),(u32)menu_switch,__ATOMIC_RELEASE);
}
