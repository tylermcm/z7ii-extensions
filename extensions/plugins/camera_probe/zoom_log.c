/* SPDX-License-Identifier: MIT */
/* Test builds only. Notes how the camera shows its own pictures: normal, DX
 * and 16:9 live view, its magnifier, movies and playback, on both displays.
 * It only reads, and it takes one note of each state. */
#include "zoom_log.h"
#include "diagnostics.h"
#include "display_state.h"
#include "live_frame.h"
#include "photo_capture_state.h"
#include "../digital_teleconverter/live_zoom.h"

typedef z72_u32 u32;
typedef unsigned short u16;
#define WORD(a) (*(const volatile u32 *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define HALF(a) (*(const volatile u16 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    /* States with room for one note each. */
    FX, DX, WIDE, OTHER_AREA, MAGNIFIED, MAGNIFIED_MORE, MOVIE, PICTURE, PICTURE_ZOOMED,
    STEP_1, STEP_2, STEP_3, AFTER_TEST, STATES,
    STEADY_MS=500, STEP_MS=1500,
    CELL_WORDS=0x88/4, PACKET_WORDS=12, IMAGE_WORDS=0x34/4, CACHE_WORDS=(0x558-0x510)/4, REGISTERS=24,
    COMMANDS=32, LOOKS=12, LOOK_WORDS=6, TOUCHES=8, TOUCH_WORDS=15, CALLERS=24, PER_LINE=8
};
static const u16 offsets[REGISTERS]={
    0x110,0x200,0x204,0x210,0x214,0x218,0x21c,0x220,0x224,0x228,0x22c,0x240,0x250,0x260,
    0x400,0x404,0x408,0x600,0x1100,0x1328,0x132c,0x2204,0x2208,0x2810
};
struct note {
    u32 taken,key,frame_age,image_age;
    u32 cell[CELL_WORDS],packet[PACKET_WORDS],image[IMAGE_WORDS],cache[CACHE_WORDS],registers[REGISTERS];
};
static struct note notes[ZOOM_DISPLAYS][STATES];
/* Latest of each kind, copied into a note when the state has settled. */
static struct { u32 when,cell[CELL_WORDS],packet[PACKET_WORDS]; } last_frame[ZOOM_DISPLAYS];
static u32 last_image[ZOOM_DISPLAYS][IMAGE_WORDS],image_when[ZOOM_DISPLAYS];
/* Each new size, place or scale in playback. It may come with a single message. */
static u32 looks[LOOKS][LOOK_WORDS+IMAGE_WORDS],look_count,look_key;
static u32 commands[ZOOM_DISPLAYS][COMMANDS],other_commands;
static u32 image_area=~0u,state_key=~0u,state_since,tested,frame_hook;
static struct { u32 when,words[TOUCH_WORDS]; } touches[TOUCHES];
static u32 touch_count;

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
    const u32 d=route==2u ? ZOOM_EVF : ZOOM_LCD,packet=(u32)z72_live_frame_packet();
    if (!readable(frame,4u*CELL_WORDS)) return;
    last_frame[d].when=clock_ms();
    copy(last_frame[d].cell,frame,CELL_WORDS);
    if (readable(packet,4u*PACKET_WORDS)) copy(last_frame[d].packet,packet,PACKET_WORDS);
}

/* The image descriptor of a batch, before native code uses it. */
void probe_zoom_before(enum z72_display_channel channel,void *message)
{
    if (channel!=Z72_DISPLAY_SECONDARY || !readable((u32)message,24)) return;
    const u32 command=WORD((u32)message+16u),family=command&0xffffff00u,local=command&255u;
    if ((family!=0x42060000u && family!=0x42062000u) || local>=COMMANDS) {
        ++other_commands;
        return;
    }
    const u32 d=family==0x42062000u ? ZOOM_EVF : ZOOM_LCD;
    ++commands[d][local];
    if (local!=4u && local!=5u) return;
    const u32 batch=WORD((u32)message+20u);
    if (!readable(batch,8)) return;
    const u32 count=WORD(batch),entries=WORD(batch+4u);
    if (!count || count>5u || !readable(entries,8u*count)) return;
    for (u32 i=0;i<count;++i) {
        const u32 descriptor=WORD(entries+8u*i+4u);
        if (!(WORD(entries+8u*i)&255u) && readable(descriptor,4u*IMAGE_WORDS)) {
            copy(last_image[d],descriptor,IMAGE_WORDS);
            image_when[d]=clock_ms();
        }
    }
}

static u32 state_now(u32 bank,u32 *key)
{
    const u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u),zoom=HALF(0xb202c016u);
    const u32 step=tele_zoom_step();
    *key=0;
    if ((menu>=1u && menu<=3u) || z72_photo_powering_off()) return STATES;
    if ((playback>=1u && playback<=3u) || BYTE(0xb1821b18u)==2u) {
        /* The magnified picture has another size, place or scale. */
        *key=WORD(bank+0x204u)^(WORD(bank+0x600u)<<3)^(WORD(bank+0x404u)<<7)^WORD(bank+0x400u);
        return PICTURE;
    }
    if (WORD(0xb25519b8u)) return MOVIE;
    if (zoom) { *key=zoom; return MAGNIFIED; }
    if (WORD(0xb181dabcu)) return STATES;
    if (step) {
        tested=1;
        return tele_zoom_running() ? STEP_1+step-1u : STATES;
    }
    if (tested) return AFTER_TEST;
    if (image_area==~0u) return STATES;  /* No GUI pass yet. */
    return image_area==0u ? FX : image_area==1u ? DX : image_area==4u ? WIDE : OTHER_AREA;
}

/* Display task, after native code has set the registers. */
void probe_zoom_after(u32 command,u32 result)
{
    (void)result;
    if (!zoom_picture_command(command)) return;
    const u32 driver=WORD(0xb180856cu),output=z72_settled_output();
    if (!output || (driver!=0xb1801250u && driver!=0xb180126cu)) return;
    const u32 d=output==Z72_EVF_OUTPUT ? ZOOM_EVF : ZOOM_LCD,offset=WORD(driver+4u);
    if (offset!=(driver==0xb180126cu ? 0x4000u : 0u)) return;
    const u32 bank=0x20140000u+offset,now=clock_ms();
    u32 key,state=state_now(bank,&key);
    if (state==PICTURE && (!look_count || look_key!=key+d)) {
        u32 *look=looks[look_count++%LOOKS];
        look_key=key+d;
        look[0]=now;
        look[1]=d;
        look[2]=WORD(bank+0x204u);
        look[3]=WORD(bank+0x400u);
        look[4]=WORD(bank+0x404u);
        look[5]=WORD(bank+0x600u);
        for (u32 i=0;i<IMAGE_WORDS;++i) look[LOOK_WORDS+i]=last_image[d][i];
    }
    const u32 now_in=state|(d<<8)|(key<<9);
    if (now_in!=state_key) {
        state_key=now_in;
        state_since=now;
        return;
    }
    if (state==STATES || now-state_since<(state>=STEP_1 ? STEP_MS : STEADY_MS)) return;
    /* A second look at another magnification has its own place. */
    if ((state==MAGNIFIED || state==PICTURE) && notes[d][state].taken && notes[d][state].key!=key) ++state;
    struct note *note=&notes[d][state];
    if (note->taken) return;
    note->key=key;
    note->frame_age=now-last_frame[d].when;
    note->image_age=now-image_when[d];
    for (u32 i=0;i<CELL_WORDS;++i) note->cell[i]=last_frame[d].cell[i];
    for (u32 i=0;i<PACKET_WORDS;++i) note->packet[i]=last_frame[d].packet[i];
    for (u32 i=0;i<IMAGE_WORDS;++i) note->image[i]=last_image[d][i];
    const u32 cache=WORD(0xb1808580u);
    if (readable(cache,0x558u)) copy(note->cache,cache+0x510u,CACHE_WORDS);
    for (u32 i=0;i<REGISTERS;++i) note->registers[i]=WORD(bank+offsets[i]);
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

static char *hex(char *out,u32 value)
{
    for (u32 i=8;i;--i) *out++="0123456789abcdef"[(value>>(4*(i-1)))&15u];
    return out;
}

static void words(struct z72_diagnostic_log *log,const char *key,const u32 *list,u32 count)
{
    char line[PER_LINE*9+1];
    for (u32 at=0;at<count;at+=PER_LINE) {
        char *out=line;
        for (u32 i=at;i<at+PER_LINE && i<count;++i) {
            out=hex(out,list[i]);
            *out++=' ';
        }
        out[-1]=0;
        z72_diagnostics_text(log,key,line);
    }
}

/* Every call or jump to the function that queues a frame. */
static void callers(struct z72_diagnostic_log *log)
{
    enum { TARGET=0x102692ca, CODE=0x10000000, CODE_END=0x108ffffc };
    u32 found[CALLERS],count=0,high=HALF(CODE);
    for (u32 page=CODE>>20;page<=CODE_END>>20;++page)
        if ((WORD(0xb2b74000u+4u*page)&3u)!=2u) return;
    for (u32 at=CODE;at<CODE_END && count<CALLERS;at+=2u) {
        const u32 low=HALF(at+2u);
        if ((high&0xf800u)==0xf000u && (low&0x9000u)==0x9000u) {
            const u32 s=(high>>10)&1u,i1=1u^((low>>13)&1u)^s,i2=1u^((low>>11)&1u)^s;
            const u32 delta=(s ? 0xff000000u : 0)|(i1<<23)|(i2<<22)|((high&0x3ffu)<<12)|((low&0x7ffu)<<1);
            if (at+4u+delta==TARGET) found[count++]=at;
        }
        high=low;
    }
    words(log,"callers",found,count);
}

void probe_zoom_collect(struct z72_diagnostic_log *log)
{
    static const char *const names[STATES]={"fx","dx","16_9","other_area","magnified","magnified_more","movie","picture",
        "picture_zoomed","step_1","step_2","step_3","after_test"};
    const struct zoom_log *zoom=tele_zoom_log();
    words(log,"zoom_hooks",&zoom->step,3u+ZOOM_SITES);
    words(log,"calls",(const u32 *)&zoom->calls,3u*ZOOM_SITES);
    words(log,"pressed",zoom->pressed,2u*ZOOM_STEPS);
    for (u32 d=0;d<ZOOM_DISPLAYS;++d) {
        z72_diagnostics_text(log,"display",d ? "viewfinder" : "screen");
        words(log,"commands",commands[d],COMMANDS);
        words(log,"view",(const u32 *)&zoom->views[d],sizeof(zoom->views[d])/4u);
        for (u32 i=0;i<STATES;++i) {
            const struct note *note=&notes[d][i];
            if (!note->taken) continue;
            z72_diagnostics_text(log,"state",names[i]);
            words(log,"taken",&note->taken,4);
            words(log,"cell",note->cell,CELL_WORDS);
            words(log,"packet",note->packet,PACKET_WORDS);
            words(log,"image",note->image,IMAGE_WORDS);
            words(log,"cache",note->cache,CACHE_WORDS);
            words(log,"registers",note->registers,REGISTERS);
        }
        for (u32 i=0;i<ZOOM_STEPS-1u;++i) {
            if (!zoom->trials[d][i].tries && !zoom->trials[d][i].ended) continue;
            z72_diagnostics_u32(log,"trial",i+1u);
            words(log,"result",(const u32 *)&zoom->trials[d][i],sizeof(zoom->trials[d][i])/4u);
            words(log,"longest",zoom->longest[d][i],8);
        }
    }
    for (u32 i=look_count>LOOKS ? look_count-LOOKS : 0;i<look_count;++i)
        words(log,"look",looks[i%LOOKS],LOOK_WORDS+IMAGE_WORDS);
    z72_diagnostics_u32(log,"other_commands",other_commands);
    for (u32 i=0;i<touch_count && i<TOUCHES;++i) words(log,"touch",&touches[i].when,1u+TOUCH_WORDS);
    callers(log);
}
