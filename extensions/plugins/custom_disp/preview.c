/* SPDX-License-Identifier: MIT */
#include "preview.h"
#include "../menu_scroll/motion.h"
#include "menu_placement.h"

typedef z72_u32 u32;
#define RGB(n) (0xff000000u | (((n)&255u)<<16) | ((n)&0xff00u) | ((n)>>16))
enum { BLACK=RGB(0x0c1218u), WHITE=RGB(0xf2f7fbu), DIM=RGB(0xacc2d1u),
       YELLOW=RGB(0xffdc28u), GRAY=RGB(0x637580u), RED=RGB(0xff4b51u),
       PANEL=RGB(0x32414du), AQUA=RGB(0x63e8e2u) };

#include "preview_font.h"

static void rect(u32 *p,int x,int y,int w,int h,u32 ink)
{
    if (x<0 || x+w>DISP_W) return;
    if (y<0) { h+=y; y=0; }
    if (y+h>DISP_H) h=DISP_H-y;
    for (int j=0;j<h;++j) {
        u32 *row=p+(y+j)*DISP_W+x;
        for (int i=0;i<w;++i) row[i]=ink;
    }
}

static void box(u32 *p,int x,int y,int w,int h,u32 ink)
{
    rect(p,x,y,w,2,ink); rect(p,x,y+h-2,w,2,ink);
    rect(p,x,y,2,h,ink); rect(p,x+w-2,y,2,h,ink);
}

/* Blend the compact coverage masks over the simulated finder or menu row. */
static void mark(u32 *p,int x,int y,const char *s,int scale,u32 ink)
{
    static const int baseline[]={0,8,14,22};
    while (*s) {
        unsigned c=(unsigned char)*s++;
        if (c<32 || c>126) continue;
        const struct glyph *g=&letters[scale-1][c-32];
        int left=x+g->left,top=y+baseline[scale]+g->top;
        x+=g->advance;
        if (left<0 || left+g->w>DISP_W) continue;
        const unsigned char *src=coverage+g->offset;
        for (int j=0;j<g->h;++j) {
            if ((u32)(top+j)>=DISP_H) continue;
            u32 *pixel=p+(top+j)*DISP_W+left;
            for (int i=0;i<g->w;++i) {
                int k=j*g->w+i;
                u32 alpha=(src[k/2]>>(4*(k&1)))&15u;
                if (!alpha) continue;
                if (alpha==15) { pixel[i]=ink; continue; }
                u32 a=alpha*17,old=pixel[i],rb=0xff00ffu;
                pixel[i]=0xff000000u|((((ink&rb)*a+(old&rb)*(256-a))>>8)&rb)|
                    ((((ink&0xff00)*a+(old&0xff00)*(256-a))>>8)&0xff00);
            }
        }
    }
}

u32 disp_field_bit(enum disp_field f)
{
    static const u32 bits[FIELD_COUNT]={
        [SHUTTER]=DISP_SHUTTER,[APERTURE]=DISP_APERTURE,[ISO]=DISP_ISO,[MODE]=DISP_MODE,
        [RELEASE]=DISP_RELEASE,[MOVIE_INFO]=DISP_RELEASE,[FOCUS]=DISP_FOCUS,[OTHER]=DISP_STATUS,
        [FOCAL]=DISP_FOCAL,[EV]=DISP_EV,[BATTERY]=Z72_LCD_BATTERY,[LEVEL]=DISP_HORIZON,
        [GRAPH]=DISP_HISTOGRAM,[GRID]=DISP_GRID_MASK,[HIGHLIGHTS]=DISP_HIGHLIGHTS,[AUDIO]=DISP_AUDIO
    };
    return bits[f];
}

static void graph(u32 *p,int wave)
{
    rect(p,254,188,98,53,BLACK);
    box(p,254,188,98,53,WHITE);
    for (int i=1;i<4;++i) rect(p,254+i*24,190,1,49,GRAY);
    for (int x=0;x<92;++x) {
        int a=x-32,b=x-67;
        int height=40-a*a/14;
        if (height<20-b*b/12) height=20-b*b/12;
        if (height<3) height=3;
        height+=x*17%7;
        rect(p,257+x,238-height,1,wave ? 3 : height,wave ? AQUA : WHITE);
        if (wave) rect(p,257+x,229-(x*11%15),1,2,WHITE);
    }
}

static void finder(u32 *p,u32 layout,int movie)
{
    enum { X=6,Y=40,W=360,H=240,CX=X+W/2,CY=Y+H/2 };
    rect(p,X,Y,W,H,GRAY);
    if (movie) {
        rect(p,X,Y,W,24,BLACK); rect(p,X,Y+H-24,W,24,BLACK);
        rect(p,14,72,9,9,RED); mark(p,29,73,"REC",1,WHITE);
        mark(p,301,73,"29-59",1,WHITE);
    }
    int grid=z72_lcd_grid_style(layout);
    int n=grid==Z72_LCD_GRID_TWO ? 2 : grid==Z72_LCD_GRID_THIRDS ? 3 : grid==Z72_LCD_GRID_FOUR ? 4 : 0;
    int grid_top=movie ? Y+24 : Y, grid_h=movie ? H-48 : H;
    if (grid==Z72_LCD_GRID_GOLDEN) {
        for (int i=-1;i<=1;i+=2) {
            rect(p,CX+42*i,grid_top,1,grid_h,DIM); rect(p,X,CY+(movie ? 23 : 28)*i,W,1,DIM);
        }
    } else if (n) {
        int sx=n==2 ? 180 : n==3 ? 120 : 90,sy=n==2 ? grid_h/2 : n==3 ? (movie ? 64 : 80) : grid_h/4;
        for (int i=1;i<n;++i) {
            rect(p,X+i*sx,grid_top,1,grid_h,DIM); rect(p,X,grid_top+i*sy,W,1,DIM);
        }
    }
    if (layout&DISP_HIGHLIGHTS) {
        for (int j=0;j<31;++j)
            for (int i=0;i<54-j;++i)
                if (((i+j)&7)<4) rect(p,14+i,90+j,1,1,WHITE);
    }
    if (layout&DISP_HORIZON) {
        int type=(layout&Z72_LCD_LEVEL_MASK)>>Z72_LCD_LEVEL_SHIFT;
        if (type==1) {
            for (int i=-5;i<=5;++i) {
                rect(p,CX+i*8,235,2,8,WHITE); rect(p,340,CY+i*8,8,2,WHITE);
            }
            rect(p,CX-3,231,6,16,AQUA); rect(p,336,CY-3,16,6,AQUA);
        } else {
            for (int x=-176;x<=176;++x)
                if (x<-22 || x>22) rect(p,CX+x,CY-x/5,1,2,WHITE);
            rect(p,CX-58,CY,32,2,WHITE); rect(p,CX+26,CY,32,2,WHITE);
            if (!type) {
                for (int j=-56;j<=56;++j)
                    for (int i=-56;i<=56;++i) {
                        int r=i*i+j*j;
                        if (r>=54*54 && r<=56*56) rect(p,CX+i,CY+j,1,1,WHITE);
                    }
            }
        }
    }
    box(p,CX-20,CY-15,40,30,RED);
    if (layout&DISP_MODE) mark(p,13,46,"P",2,WHITE);
    if (layout&DISP_RELEASE) mark(p,58,46,movie ? "4K" : "CH",2,WHITE);
    if (layout&DISP_FOCUS) { mark(p,108,46,"AF-S",2,WHITE); box(p,165,46,21,14,WHITE); }
    if (layout&DISP_STATUS) {
        mark(p,235,46,"WB A1  FX",2,WHITE);
        mark(p,17,257,"M",2,WHITE); mark(p,308,257,"1.0K",2,WHITE);
        for (int j=-7;j<=7;++j) rect(p,355-(j%3==0 ? 4 : 0),151+j*5,5+(j%3==0 ? 4 : 0),2,WHITE);
    }
    if (layout&DISP_SHUTTER) mark(p,48,257,"1/125",2,WHITE);
    if (layout&DISP_APERTURE) mark(p,122,257,"F5.6",2,WHITE);
    if (layout&DISP_EV) {
        mark(p,166,257,"+0.3",2,WHITE);
        box(p,208,254,19,19,WHITE);
        for (int i=0;i<14;++i) rect(p,210+i,269-i,2,2,WHITE);
        rect(p,211,260,6,1,WHITE); rect(p,214,257,1,6,WHITE); rect(p,219,267,5,1,WHITE);
    }
    if (layout&DISP_ISO) { box(p,233,253,68,22,WHITE); mark(p,238,261,"ISO",1,WHITE); mark(p,259,257,"100",2,WHITE); }
    if (layout&DISP_FOCAL) mark(p,15,133,"35mm",2,WHITE);
    box(p,15,231,32,15,WHITE); rect(p,47,235,3,7,WHITE);
    if (layout&Z72_LCD_BATTERY) mark(p,22,235,"87%",1,WHITE);
    else rect(p,19,235,20,7,WHITE);
    if (layout&DISP_HISTOGRAM) graph(p,layout&Z72_LCD_WAVEFORM);
    if (layout&DISP_AUDIO)
        for (int r=0;r<2;++r) {
            mark(p,16,195+r*12,r ? "R" : "L",1,WHITE);
            for (int i=0;i<14-r*3;++i) rect(p,26+i*5,195+r*12,4,7,i>11 ? YELLOW : AQUA);
        }
}

__attribute__((target("hwdiv")))
static const char *name(u32 f,u32 value,u32 language)
{
    static const char *const labels[FIELD_COUNT]={
        "DISP 1","DISP 2","DISP 3","DISP 4","DISP 5","INFO","CUSTOM","NATIVE",
        "1/125","F5.6","ISO","P A S M","CH","4K","AF-S","DETAIL","35mm","+0.3",
        "87%","LEVEL","HIST","GRID","ZEBRA","L / R","RESET"
    };
    /* Framing grid display is stock d12 (shared-list row 30). A row added
     * above it renumbers it, so show the code the list really has. */
    static char follow[]="D12";
    const u32 code=z72_placement_stock_code(Z72_HOST_D,30);
    if (code>=10 && code<=99) { follow[1]=(char)('0'+code/10); follow[2]=(char)('0'+code%10); }
    const char *const grids[]={"GRID","4X4","3X3","GOLD","2X2",follow};
    static const char *const levels[]={"LEVEL C","LEVEL B","LEVEL A"};
    if (language && f<=NATIVE) {
        /* Substitute glyph slots shared with the preview font generator. */
        static const char *const titles[][8]={
            {"ab 1","ab 2","ab 3","ab 4","ab 5","cd","efg","hi"},
            {"jb 1","jb 2","jb 3","jb 4","jb 5","kl","eo","hn"}
        };
        return titles[language-1][f];
    }
    if (f==GRID) return grids[z72_lcd_grid_style(value)];
    if (f==LEVEL) return levels[(value&Z72_LCD_LEVEL_MASK)>>Z72_LCD_LEVEL_SHIFT];
    if (f==GRAPH && (value&Z72_LCD_WAVEFORM)) return "WAVE";
    return labels[f];
}

__attribute__((target("hwdiv")))
void disp_render(const struct disp_screen *s,u32 *p)
{
    u32 v=s->layout,chosen=s->fields[s->selected];
    int native=s->page==DISP_LIVE_PAGES;
    rect(p,0,0,DISP_W,DISP_H,BLACK);
    mark(p,6,10,s->target&1 ? "EVF" : "LCD",2,DIM);
    mark(p,64,10,s->target>=DISP_MOVIE_LCD ? "MOVIE" : "PHOTO",2,DIM);
    mark(p,208,10,(s->flags&DISP_MASTER) ? "CUSTOM ON" : "CUSTOM OFF",2,(s->flags&DISP_MASTER) ? AQUA : YELLOW);
    if (chosen==INFO_APP) {
        rect(p,6,40,360,240,PANEL);
        mark(p,26,65,"P   1/125   F5.6",3,WHITE);
        mark(p,26,116,"ISO 100    +0.3",3,WHITE);
        static const char *const values[]={"AF-S","CH","FX","AWB","RAW","FINE","SD","ADL"};
        for (int i=0;i<8;++i) {
            int x=27+i%4*81,y=170+i/4*42;
            box(p,x,y,72,34,DIM); mark(p,x+12,y+9,values[i],2,WHITE);
        }
    } else {
        u32 shown=v;
        if (z72_lcd_grid_style(v)==Z72_LCD_GRID_FOLLOW)
            shown=(shown&~DISP_GRID_MASK)|(s->grid<<Z72_LCD_GRID_SHIFT);
        if (native) {
            shown|=DISP_INFO_MASK&~DISP_FOCAL;
            if (chosen==LEVEL) shown|=DISP_HORIZON;
            if (chosen==GRAPH) shown|=DISP_HISTOGRAM;
        }
        finder(p,shown,s->target>=DISP_MOVIE_LCD);
    }
    if (s->error) mark(p,10,294,"!",2,RED);
    else if (chosen==INFO_APP) mark(p,10,294,"INFO",2,WHITE);
    else if (native) mark(p,10,294,"NATIVE",2,DIM);
    else mark(p,10,294,name(s->page,v,0),2,WHITE);
    if (!native && !(s->flags&disp_page_bit(s->page))) mark(p,120,294,"OFF",2,YELLOW);
    for (u32 r=0;r<DISP_ROWS+(s->offset!=0) && r+s->top<s->count;++r) {
        u32 f=s->fields[r+s->top];
        int selected=r+s->top==s->selected;
        u32 ink=selected ? BLACK : WHITE;
        int y=DISP_PAD+(int)r*DISP_PITCH-(int)s->offset;
        rect(p,DISP_RIGHT,y,230,58,selected ? YELLOW : PANEL);
        if (f!=NATIVE && f!=RESET) {
            int on=f<=INFO_APP ? !!(s->flags&disp_page_bit(f)) : f==MASTER ? !!(s->flags&DISP_MASTER) :
                (native && (f==LEVEL || f==GRAPH)) || (v&disp_field_bit(f));
            box(p,DISP_RIGHT+12,y+14,30,30,ink);
            if (on) {
                for (int j=0;j<8;++j) rect(p,DISP_RIGHT+16+j,y+27+j,3,4,ink);
                for (int j=0;j<13;++j) rect(p,DISP_RIGHT+23+j,y+34-j,3,4,ink);
            }
        }
        mark(p,DISP_RIGHT+62,y+19,name(f,v,s->language),3,ink);
    }
    if (s->count>DISP_ROWS) {
        if (s->offset) {
            rect(p,DISP_RIGHT,0,DISP_W-DISP_RIGHT,DISP_PAD,BLACK);
            rect(p,DISP_RIGHT,DISP_H-DISP_PAD,DISP_W-DISP_RIGHT,DISP_PAD,BLACK);
        }
        int last=s->count-DISP_ROWS;
        int height=scroll_thumb(DISP_SPAN,last,10,DISP_ROWS);
        int pos=scroll_thumb_top(s->top,DISP_SPAN+s->offset,DISP_SPAN,DISP_ROWS,last,DISP_SPAN-height);
        rect(p,616,DISP_PAD,5,DISP_SPAN,PANEL); rect(p,616,DISP_PAD+pos,5,height,DIM);
    }
}
