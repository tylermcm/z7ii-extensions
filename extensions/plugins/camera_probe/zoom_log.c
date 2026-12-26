/* SPDX-License-Identifier: MIT */
/* Test builds only. Notes the frame and the display registers in normal live
 * view and in each step of the enlarged one, on both displays, and prints what
 * the enlarger measured. It only reads, and it takes one note of each state. */
#include "zoom_log.h"
#include "diagnostics.h"
#include "display_state.h"
#include "live_frame.h"
#include "photo_capture_state.h"
#include "../digital_teleconverter/live_zoom.h"
#include "../photo_xpan/xpan.h"

typedef z72_u32 u32;
typedef unsigned short u16;
#define WORD(a) (*(const volatile u32 *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    /* States with room for one note each. */
    FX, DX, WIDE, OTHER_AREA, STEP_1, AFTER_TEST=STEP_1+ZOOM_STEPS-1, STATES,
    STEADY_MS=500, STEP_MS=1500,
    CELL_WORDS=0x88/4, REGISTERS=24, TOUCHES=8, TOUCH_WORDS=15, PER_LINE=8, TRACES=128, TRACE_WORDS=10, EVENTS=96, BOXES=4
};
static const u16 offsets[REGISTERS]={
    0x110,0x200,0x204,0x210,0x214,0x218,0x21c,0x220,0x224,0x228,0x22c,0x240,0x250,0x260,
    0x400,0x404,0x408,0x600,0x1100,0x1328,0x132c,0x2204,0x2208,0x2810
};
struct note { u32 taken,frame_age,grid[2],cell[CELL_WORDS],registers[REGISTERS]; };
static struct note notes[ZOOM_DISPLAYS][STATES];
/* The latest frame, copied into a note when the state has settled. */
static struct { u32 when,cell[CELL_WORDS]; } last_frame[ZOOM_DISPLAYS];
static u32 image_area=~0u,state_key=~0u,state_since,tested,frame_hook;
static struct { u32 when,words[TOUCH_WORDS]; } touches[TOUCHES];
static u32 touch_count;
/* Focus boxes as native code hands them over, for each display and factor on
 * it: do they count from the corner of the display or of the picture? */
static u32 boxes[ZOOM_DISPLAYS][ZOOM_STEPS][BOXES][PER_LINE],box_count[ZOOM_DISPLAYS][ZOOM_STEPS];
/* The display after each message around a change, latest ones. */
static struct { u32 when,command,address,size,scaler,x,place,frames,color,plane; } traces[TRACES];
static u32 trace_count;
/* While a factor is on: messages that are no picture, announced photos (0x1000000),
 * and changes between live view, playback, menus and exposures (command 0). */
static struct { u32 when,command,scene,driver,outputs,frames[2],scaler_off; } events[EVENTS];
static u32 event_count,last_scene,last_stills;

static u32 clock_ms(void) { return CALL(0x1062e59du,u32,void)(); }

static int readable(u32 address,u32 bytes)
{
    if ((address&3u) || address<0xb0000000u || address>0xc0000000u-bytes) return 0;
    if (address>=0xb1800000u && address+bytes<=0xb5f00000u) return 1;
    for (u32 page=address>>20;page<=(address+bytes-1u)>>20;++page) {
        const u32 entry=WORD(0xb2b74000u+4u*page)^(page<<20);
        if (entry!=0x14422u && entry!=0x14426u) return 0;
    }
    return 1;
}

static u32 scene_now(void)
{
    return BYTE(0xb1828174u)|((u32)BYTE(0xb1824f0cu)<<4)|((u32)!!WORD(0xb181dabcu)<<8)|((u32)!!WORD(0xb25519b8u)<<9)|
        ((u32)BYTE(0xb1821b18u)<<12)|((u32)BYTE(0xb23f6a80u)<<16)|((u32)!!BYTE(0xb1869364u)<<24)|((u32)!!BYTE(0xb1869365u)<<25)|
        ((u32)!!BYTE(0xb186936bu)<<26)|((u32)!!WORD(0xb18693a8u)<<27)|((u32)!!WORD(0xb18693acu)<<28);
}

/* Reads memory only: the registers of a display that is going off must not be touched. */
static void note_event(u32 command)
{
    const struct zoom_log *zoom=tele_zoom_log();
    const u32 i=event_count++%EVENTS;
    events[i].when=clock_ms();
    events[i].command=command;
    events[i].scene=last_scene=scene_now();
    events[i].driver=WORD(0xb180856cu);
    events[i].outputs=WORD(0xb181d3a4u)|((u32)BYTE(0xb180854cu)<<16);
    for (u32 d=0;d<ZOOM_DISPLAYS;++d) events[i].frames[d]=zoom->views[d].frames;
    events[i].scaler_off=(zoom->views[ZOOM_LCD].paused+zoom->views[ZOOM_EVF].paused)|((zoom->views[ZOOM_LCD].left+zoom->views[ZOOM_EVF].left)<<16);
}

/* Display task, after the enlarger and before native code. */
void probe_zoom_before(enum z72_display_channel channel,void *message)
{
    const struct zoom_log *zoom=tele_zoom_log();
    /* The enlarger reads the same words under the same condition. */
    if (!zoom->step || channel!=Z72_DISPLAY_SECONDARY || ((u32)message&3u) || (u32)message<0xb0000000u || (u32)message>0xc0000000u-24u) return;
    const u32 command=((const volatile u32 *)message)[4],local=command&255u;
    const u32 stills=zoom->views[ZOOM_LCD].stills+zoom->views[ZOOM_EVF].stills;
    if (stills!=last_stills) note_event(command|0x1000000u);
    else if (!zoom_picture_command(command) && local!=6u && local!=7u) note_event(command);
    last_stills=stills;
}

static void copy(u32 *to,u32 from,u32 words)
{
    for (u32 i=0;i<words;++i) to[i]=WORD(from+4u*i);
}

/* GUI task: the property getter must not run on the display task. */
void probe_zoom_live(void)
{
    image_area=z72_photo_property(0x169eu);
    if (frame_hook==Z72_INLINE_BUSY) frame_hook=z72_live_frame_install();
}

void probe_zoom_frame(u32 route,u32 frame)
{
    const u32 d=route==2u ? ZOOM_EVF : ZOOM_LCD;
    if (!readable(frame,4u*CELL_WORDS)) return;
    last_frame[d].when=clock_ms();
    copy(last_frame[d].cell,frame,CELL_WORDS);
}

static u32 state_now(void)
{
    const u32 step=tele_zoom_step();
    if (!z72_xpan_photo_live()) return STATES;
    if (step) {
        tested=1;
        return tele_zoom_running() ? STEP_1+step-1u : STATES;
    }
    if (tested) return AFTER_TEST;
    if (image_area==~0u) return STATES;  /* No GUI pass yet. */
    return image_area==0u ? FX : image_area==1u ? DX : image_area==4u ? WIDE : OTHER_AREA;
}

/* Display task, after native code and the enlarger have set the registers. */
void probe_zoom_after(u32 command,u32 result)
{
    (void)result;
    /* Only a display that is on is refreshed. */
    if (!zoom_picture_command(command) || (command&255u)<0x1eu) return;
    const u32 driver=WORD(0xb180856cu),output=z72_settled_output();
    if (!output || (driver!=0xb1801250u && driver!=0xb180126cu)) return;
    const u32 d=output==Z72_EVF_OUTPUT ? ZOOM_EVF : ZOOM_LCD,offset=WORD(driver+4u);
    /* A message for the other display: this one may be off. */
    if (d!=((command&0xffffff00u)==0x42062000u ? ZOOM_EVF : ZOOM_LCD)) return;
    if (offset!=(driver==0xb180126cu ? 0x4000u : 0u)) return;
    const u32 bank=0x20140000u+offset,now=clock_ms(),state=state_now(),now_in=state|(d<<8);
    const struct zoom_log *zoom=tele_zoom_log();
    if (zoom->step && (scene_now()&0x1f00ffffu)!=(last_scene&0x1f00ffffu)) note_event(0);
    if (zoom->trace) {
        const u32 i=trace_count++%TRACES;
        traces[i].when=now;
        traces[i].command=command;
        traces[i].address=WORD(bank+0x210u);
        traces[i].size=WORD(bank+0x204u);
        traces[i].scaler=WORD(bank+0x400u);
        traces[i].x=WORD(bank+0x404u);
        traces[i].place=WORD(bank+0x600u);
        traces[i].frames=zoom->views[d].frames|(zoom->step<<28)|(zoom->views[d].zoomed<<24);
        traces[i].color=WORD(bank+0x220u);
        traces[i].plane=WORD(bank+0x260u);
    }
    if (now_in!=state_key) {
        state_key=now_in;
        state_since=now;
        return;
    }
    if (state==STATES || now-state_since<(state>=STEP_1 ? STEP_MS : STEADY_MS)) return;
    struct note *note=&notes[d][state];
    if (note->taken) return;
    note->frame_age=now-last_frame[d].when;
    for (u32 i=0;i<CELL_WORDS;++i) note->cell[i]=last_frame[d].cell[i];
    for (u32 i=0;i<REGISTERS;++i) note->registers[i]=WORD(bank+offsets[i]);
    /* The picture inside the frame, for image areas of another shape. */
    note->grid[0]=WORD(0xb23cd1d0u);
    note->grid[1]=WORD(0xb23cd1d4u);
    note->taken=now ? now : 1u;
}

/* Which event is a touch on the picture? Unrotated live view, first ones only. */
void probe_touch(const u32 *event)
{
    if (!event || touch_count>=TOUCHES || BYTE(0xb1824f0cu) || BYTE(0xb1828174u) || WORD(0xb181dabcu)) return;
    touches[touch_count].when=clock_ms();
    for (u32 i=0;i<TOUCH_WORDS;++i) touches[touch_count].words[i]=event[i];
    ++touch_count;
}

/* Display task. Only another place takes another line. */
void probe_boxes(const u32 *rect,const u32 *request,u32 count,u32 display)
{
    const u32 d=display==Z72_EVF_OUTPUT ? ZOOM_EVF : ZOOM_LCD,step=tele_zoom_log()->views[d].confirmed;
    if (!count || step>=ZOOM_STEPS) return;
    u32 *n=&box_count[d][step];
    const u32 (*last)[PER_LINE]=(const u32 (*)[PER_LINE])boxes[d][step];
    if (*n>=BOXES || (*n && last[*n-1u][6]==rect[0] && last[*n-1u][7]==rect[1])) return;
    u32 *out=boxes[d][step][*n];
    /* Top of the picture in the request of the AF task, then the draw request
     * with its kind, the canvas and the picture, then the first box. */
    out[0]=d|(step<<4)|((count&255u)<<8)|(WORD(0xb1fa3734u)&0xffff0000u);
    for (u32 i=0;i<5u;++i) out[1u+i]=request[i];
    out[6]=rect[0];
    out[7]=rect[1];
    ++*n;
}

static char *hex(char *out,u32 value)
{
    for (u32 i=8;i;--i) *out++="0123456789abcdef"[(value>>(4*(i-1)))&15u];
    return out;
}

static void lines(struct z72_diagnostic_log *log,const char *key,const u32 *list,u32 count,u32 per_line)
{
    char line[TRACE_WORDS*9+1];
    for (u32 at=0;at<count;at+=per_line) {
        char *out=line;
        for (u32 i=at;i<at+per_line && i<count;++i) {
            out=hex(out,list[i]);
            *out++=' ';
        }
        out[-1]=0;
        z72_diagnostics_text(log,key,line);
    }
}

static void words(struct z72_diagnostic_log *log,const char *key,const u32 *list,u32 count) { lines(log,key,list,count,PER_LINE); }

void probe_zoom_collect(struct z72_diagnostic_log *log)
{
    static const char *const names[STATES]={"fx","dx","16_9","other_area","enlarged_1_4","enlarged_2_0","after_test"};
    const struct zoom_log *zoom=tele_zoom_log();
    words(log,"scaler_hooks",&zoom->step,2u+ZOOM_SITES);
    words(log,"calls",(const u32 *)&zoom->calls,3u*ZOOM_SITES);
    words(log,"pressed",zoom->pressed,2u*ZOOM_STEPS);
    for (u32 d=0;d<ZOOM_DISPLAYS;++d) {
        z72_diagnostics_text(log,"display",d ? "viewfinder" : "screen");
        words(log,"view",(const u32 *)&zoom->views[d],sizeof(zoom->views[d])/4u);
        for (u32 i=0;i<STATES;++i) {
            const struct note *note=&notes[d][i];
            if (!note->taken) continue;
            z72_diagnostics_text(log,"state",names[i]);
            words(log,"taken",&note->taken,4);
            words(log,"cell",note->cell,CELL_WORDS);
            words(log,"registers",note->registers,REGISTERS);
        }
        for (u32 i=0;i<ZOOM_STEPS-1u;++i) {
            if (!zoom->trials[d][i].tries) continue;
            z72_diagnostics_u32(log,"trial",i+1u);
            words(log,"result",(const u32 *)&zoom->trials[d][i],sizeof(zoom->trials[d][i])/4u);
            if (zoom->longest[d][i].zoomed)
                words(log,"longest",(const u32 *)&zoom->longest[d][i],sizeof(zoom->longest[d][i])/4u);
        }
    }
    for (u32 i=trace_count>TRACES ? trace_count-TRACES : 0;i<trace_count;++i)
        lines(log,"trace",&traces[i%TRACES].when,TRACE_WORDS,TRACE_WORDS);
    for (u32 i=event_count>EVENTS ? event_count-EVENTS : 0;i<event_count;++i)
        words(log,"event",&events[i%EVENTS].when,PER_LINE);
    for (u32 d=0;d<ZOOM_DISPLAYS;++d)
        for (u32 s=0;s<ZOOM_STEPS;++s)
            for (u32 i=0;i<box_count[d][s];++i) words(log,"box",boxes[d][s][i],PER_LINE);
    for (u32 i=0;i<touch_count && i<TOUCHES;++i) words(log,"touch",&touches[i].when,1u+TOUCH_WORDS);
}
_Static_assert(ZOOM_STEPS==3,"Names of the steps");
_Static_assert(sizeof(*traces)==4*TRACE_WORDS && sizeof(*events)==4*PER_LINE,"One line each");
