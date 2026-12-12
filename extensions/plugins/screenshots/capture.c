/* SPDX-License-Identifier: MIT
 * C 1.70 surface bindings adapted from tylermcm's Z 7 II screenshot PR. */
#include "screenshots.h"
#include "display_state.h"
#include "diagnostics.h"
#include "extension_settings.h"
#include "f2_menu.h"
#include "features.h"
#include "graphics.h"
#include "live_frame.h"
#include "raw_input.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum { SHOT_IDLE, SHOT_COPY_GUI, SHOT_QUEUED };
enum { FRAME_NONE, FRAME_WAIT, FRAME_COPY, FRAME_READY };
enum { WORKER_NOT_STARTED, WORKER_READY, WORKER_UNAVAILABLE };
enum { FRAME_MS=300, SAVE_MS=5000 };

struct shot_buffers {
    _Alignas(64) unsigned char bmp[SHOT_BMP_CAPACITY];
    _Alignas(64) unsigned char planes[SHOT_FRAME_CAPACITY];
};

static struct shot_buffers *buffers;
static u32 job,frame_state,worker_state,frame_hook;
static u32 held_buttons; /* Raw input task only. */
static enum shot_result last_result;
static struct {
    u32 started,width,height,output,kind,formats;
} pending;
static struct shot_frame display_frame;
static u32 now(void) { return CALL(0x1062e59du,u32,void)(); }

static int ui_screen_active(void)
{
    u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    return (menu>=1 && menu<=3) || (playback>=1 && playback<=3);
}

static u32 capture_guard(void)
{
    return (WORD(0xb25519b8u) ? 1u : 0u) | (WORD(0xb18698e8u) ? 2u : 0u) |
        (BYTE(0xb23f6a80u)!=2 ? 4u : 0u) | (BYTE(0xb23f6a81u) ? 8u : 0u) |
        (z72_photo_capture_owned(0) ? 16u : 0u);
}

static int exposure_active(void)
{
    return BYTE(0xb1869364u) || BYTE(0xb1869365u) || BYTE(0xb186936bu) ||
           WORD(0xb18693a8u) || WORD(0xb18693acu);
}

int screenshots_can_write(int gui_only)
{
    u32 guard=capture_guard();
    if (gui_only && BYTE(0xb23f6a80u)==4 && ui_screen_active() && !exposure_active())
        guard&=~4u;
    return screenshots_buttons() && !guard;
}

static u32 snapshot_guard(void)
{
    u32 guard=capture_guard();
    if (BYTE(0xb23f6a80u)==4 && ui_screen_active()) guard&=~4u;
    return guard;
}

static int live_copy_allowed(void)
{
    u32 guard=capture_guard(),phase=BYTE(0xb23f6a80u);
    u32 af=WORD(0xb23f7edcu) || WORD(0xb18698f4u);
    return !(guard&(1u|2u|16u)) && (!(guard&8u) || af) &&
           (phase==2 || (phase==4 && af)) &&
           !exposure_active() && !ui_screen_active() &&
           (WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)==pending.output;
}

static int registry_readable(u32 p)
{
    enum { CANVAS_BYTES=33*24 };
    return !(p&3u) && ((p>=0x16000000u && p<=0x16da0000u-CANVAS_BYTES) ||
                       (p>=0x10020000u && p<=0x12497b78u-CANVAS_BYTES) ||
                       (p>=0xb0000000u && p<=0xc0000000u-CANVAS_BYTES));
}

struct surface { u32 raw,pixels,width,height,index,output,kind; };
static int readable(u32 p,u32 size)
{
    return !(p&1u) && ((p>=0x10020000u && p<=0x12497b78u-size) ||
                      (p>=0xb0000000u && p<=0xc0000000u-size));
}
static int surface(struct surface *out,u32 wanted)
{
    u32 output=WORD(Z72_ACTIVE_OUTPUT_BITS)&7u,scene=BYTE(0xb181da91u);
    if (output!=wanted || !((output==Z72_LCD_OUTPUT && scene==0) ||
                           (output==Z72_EVF_OUTPUT && scene==2))) return 0;
    u32 menu=BYTE(0xb1824f0cu),play=BYTE(0xb1828174u);
    u32 kind=(menu>=1 && menu<=3) ? 1u : (play>=1 && play<=3) ? 2u : 0u;
    u32 width,height,raw,index=0;
    if (kind) {
        /* Original-Z7 selected-layer idea, using the C 1.70 24-byte records
         * established by portrait_display and the native 1056a090/1056a0da.
         * B181D384 is the live canvas, not the menu canvas. */
        u32 table=WORD(Z72_GRAPHICS_TARGET+4);
        if (!registry_readable(table)) return 0;
        index=CALL(0x1056a0dbu,u32,void)();
        if (index>=33) return 0;
        u32 record=table+24*index;
        if (BYTE(record+8)!=BYTE(Z72_GRAPHICS_TARGET) || WORD(record+16)) return 0;
        raw=WORD(record);
        width=*(volatile unsigned short *)(record+10);height=*(volatile unsigned short *)(record+12);
    } else {
        const unsigned short *size=CALL(0x10635147u,const unsigned short *,u32)(0);
        if (!readable((u32)size,4)) return 0;
        width=size[0];height=size[1];raw=WORD(0xb181d384u);
    }
    if (!((width==720 && height==480) || (output==Z72_EVF_OUTPUT &&
          ((width==1024 && height==768) || (width==1280 && height==960))))) return 0;
    u32 bytes=width*height*4u,found=0;
    if ((raw&3u) || raw<0xbd200000u || raw>0xd0000000u-bytes ||
        !CALL(0x1056a091u,u32,u32,u32,u32,u32 *)(raw,width|(height<<16),0,&found) ||
        (kind && found!=index)) return 0;
    if (!kind) index=found; /* Live canvas need not be the last graphics target. */
    u32 pixels=CALL(0x103c5a7bu,u32,u32)(raw);
    if (!pixels || (pixels&3u) || pixels>0xffffffffu-bytes) return 0;
    *out=(struct surface){raw,pixels,width,height,index,output,kind};
    return 1;
}
static int same_bytes(const void *left,const void *right,u32 size)
{
    const unsigned char *a=left,*b=right;
    for (u32 i=0;i<size;++i) if (a[i]!=b[i]) return 0;
    return 1;
}

static void copy_pixels(void *dst,u32 src,u32 size)
{
    CALL(0x10360facu,void,void *,const void *,u32)(dst,(const void *)src,size);
}

static void freeze_gui(void)
{
    struct surface before,after;
    u32 output=WORD(Z72_ACTIVE_OUTPUT_BITS)&7u;
    if (snapshot_guard() || !surface(&before,output)) return;
    /* Only the GUI copy has to precede native delivery of the key. The display
     * consumer owns its Y/UV planes independently of this input packet. */
    copy_pixels(buffers->bmp+SHOT_HEADER,before.pixels,before.width*before.height*4u);
    if (snapshot_guard() || !surface(&after,output) || !same_bytes(&before,&after,sizeof(before))) return;
    pending.width=before.width;pending.height=before.height;
    pending.output=output;pending.kind=before.kind;
}

void screenshots_input(u32 packet)
{
    if (!packet) return;
    u32 assigned=screenshots_buttons(),down=0;
    for (u32 bits=assigned;bits;bits&=bits-1) {
        u32 button=__builtin_ctz(bits);
        if (z72_f2_held(packet,button) || z72_f2_pressed(packet,button)) down|=1u<<button;
    }
    u32 pressed=down&~held_buttons;
    held_buttons=down;
    if (!pressed) return;
    u32 button=__builtin_ctz(pressed);
    if (!screenshots_button_active(button)) return;
    if (__atomic_load_n(&worker_state,__ATOMIC_ACQUIRE)!=WORKER_READY) return;
    u32 state=SHOT_IDLE;
    if (!__atomic_compare_exchange_n(&job,&state,SHOT_COPY_GUI,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return;
    pending.started=now();
    pending.width=0;
    pending.formats=screenshots_formats();
    freeze_gui();
    u32 frame=pending.width && !pending.kind && frame_hook ? FRAME_WAIT : FRAME_NONE;
    __atomic_store_n(&frame_state,frame,__ATOMIC_RELEASE);
    __atomic_store_n(&job,SHOT_QUEUED,__ATOMIC_RELEASE);
}

void screenshots_frame(u32 route,u32 frame)
{
    if (__atomic_load_n(&job,__ATOMIC_ACQUIRE)!=SHOT_QUEUED ||
        __atomic_load_n(&frame_state,__ATOMIC_ACQUIRE)!=FRAME_WAIT) return;
    u32 output=route==0 ? Z72_LCD_OUTPUT : Z72_EVF_OUTPUT;
    u32 expected=FRAME_WAIT;
    if (!__atomic_compare_exchange_n(&frame_state,&expected,FRAME_COPY,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
        return;

    u32 state=__atomic_load_n(&job,__ATOMIC_ACQUIRE);
    u32 next=FRAME_WAIT;
    if (state==SHOT_QUEUED && screenshots_buttons() && output==pending.output &&
        (u32)(now()-pending.started)<=FRAME_MS && live_copy_allowed()) {
        struct shot_frame before,after;
        if (screenshots_frame_info(route,frame,&before)) {
            u32 size=before.pitch*before.rows;
            copy_pixels(buffers->planes,before.y,size);
            copy_pixels(buffers->planes+size,before.uv,size/2);
            if (live_copy_allowed() && screenshots_frame_info(route,frame,&after) &&
                same_bytes(&before,&after,sizeof(before))) {
                display_frame=before;
                next=FRAME_READY;
            }
        }
    }
    __atomic_store_n(&frame_state,next,__ATOMIC_RELEASE);
}

static void finish(enum shot_result result)
{
    if (result!=SHOT_NONE) {
        __atomic_store_n(&last_result,result,__ATOMIC_RELAXED);
        screenshots_notice(result);
    }
    __atomic_store_n(&frame_state,FRAME_NONE,__ATOMIC_RELEASE);
    __atomic_store_n(&job,SHOT_IDLE,__ATOMIC_RELEASE);
}

static void flip_rows(unsigned char *gui,u32 width,u32 height)
{
    u32 stride=width*4;
    for (u32 y=0;y<height/2;++y) {
        unsigned char *top=gui+y*stride,*bottom=gui+(height-1-y)*stride;
        for (u32 x=0;x<stride;++x) {
            unsigned char pixel=top[x];
            top[x]=bottom[x];bottom[x]=pixel;
        }
    }
}

static void step(void)
{
    if (__atomic_load_n(&job,__ATOMIC_ACQUIRE)!=SHOT_QUEUED) return;
    u32 time=now();
    u32 frame=__atomic_load_n(&frame_state,__ATOMIC_ACQUIRE);
    if (frame==FRAME_COPY) return; /* The consumer still owns the write buffer. */
    int assigned=screenshots_buttons()!=0;
    if (frame==FRAME_WAIT) {
        if (assigned && (u32)(time-pending.started)<=FRAME_MS) return;
        if (!__atomic_compare_exchange_n(&frame_state,&frame,FRAME_NONE,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return;
        frame=FRAME_NONE;
    }
    if (!assigned) { finish(SHOT_NONE);return; }
    if (!pending.width) { finish(SHOT_FAILED);return; }
    if (!pending.kind && frame!=FRAME_READY) { finish(SHOT_NO_FRAME);return; }

    if (!screenshots_can_write(pending.kind!=0)) {
        if ((u32)(time-pending.started)>SAVE_MS) finish(SHOT_FAILED);
        return;
    }
    unsigned char *gui=buffers->bmp+SHOT_HEADER;
    if (pending.kind && pending.output==Z72_EVF_OUTPUT) flip_rows(gui,pending.width,pending.height);
    const struct shot_frame *info=pending.kind ? 0 : &display_frame;
    u32 width=info ? SHOT_WIDTH : pending.width,height=info ? SHOT_HEIGHT : pending.height;
    if (!screenshots_compose(gui,pending.width,pending.height,info,buffers->planes)) {
        finish(SHOT_FAILED);
        return;
    }
    u32 formats=pending.formats;
    int bmp_ok=!(formats&SHOT_FORMAT_BMP) || screenshots_save(buffers->bmp,width,height,!info);
    int jpeg_ok=!(formats&SHOT_FORMAT_JPEG) || screenshots_save_jpeg(buffers->bmp,width,height,!info);
    enum shot_result result=SHOT_SAVED;
    if (!bmp_ok) result=jpeg_ok && (formats&SHOT_FORMAT_JPEG) ? SHOT_BMP_FAILED : SHOT_FAILED;
    else if (!jpeg_ok) result=SHOT_JPEG_UNCONFIRMED;
    finish(result);
}

static void worker(void *unused)
{
    (void)unused;
    for (;;) {
        step();
        CALL(0x103dc539u,void,u32)(screenshots_buttons() ? 25u : 250u);
    }
}

static int start_worker(void)
{
    static u32 task[8],descriptor[7];
    const u32 *original=CALL(0x103d3dffu,const u32 *,u32)(0x10005);
    u32 address=(u32)original;
    if ((address&3u) || !((address>=0x10020000u && address<=0x12497b78u-sizeof(descriptor)) ||
        (address>=0xb1800000u && address<=0xb5f00000u-sizeof(descriptor)))) return 0;
    for (u32 i=0;i<7;++i) descriptor[i]=original[i];
    descriptor[0]=1;descriptor[2]=8192u;descriptor[6]&=0xffffu;

    void *allocation=CALL(0x1034fe31u,void *,u32,u32)(sizeof(*buffers)+63u,0);
    if (!allocation) return 0;
    buffers=(void *)(((u32)allocation+63u)&~63u);
    CALL(0x103dc46bu,int,void *,void (*)(void *),void *)(task,worker,descriptor);
    if ((int)task[0]>0) {
        if (!CALL(0x103606dfu,int,void *)(task)) return 1;
    }
    CALL(0x1034fe7fu,void,void *)(allocation);
    buffers=0;
    return 0;
}

void screenshots_update(void)
{
    u32 state=__atomic_load_n(&worker_state,__ATOMIC_ACQUIRE);
    if (!screenshots_buttons()) {
        if (state==WORKER_UNAVAILABLE) __atomic_store_n(&worker_state,WORKER_NOT_STARTED,__ATOMIC_RELEASE);
        return;
    }
    if (state!=WORKER_NOT_STARTED) return;
    enum z72_inline_result input=z72_raw_input_install();
    if (input==Z72_INLINE_BUSY) return;
    if (input==Z72_INLINE_READY) {
        enum z72_inline_result frame=z72_live_frame_install();
        if (frame==Z72_INLINE_BUSY) return;
        frame_hook=frame==Z72_INLINE_READY;
        if (start_worker()) {
            __atomic_store_n(&worker_state,WORKER_READY,__ATOMIC_RELEASE);
            return;
        }
    }
    __atomic_store_n(&worker_state,WORKER_UNAVAILABLE,__ATOMIC_RELEASE);
    screenshots_notice(SHOT_FAILED);
}

void screenshots_collect(struct z72_diagnostic_log *log)
{
    u32 state=__atomic_load_n(&worker_state,__ATOMIC_ACQUIRE);
    z72_diagnostics_u32(log,"buttons",screenshots_buttons());
    z72_diagnostics_u32(log,"formats",screenshots_formats());
    z72_diagnostics_u32(log,"worker",state);
    z72_diagnostics_u32(log,"result",__atomic_load_n(&last_result,__ATOMIC_RELAXED));
    screenshots_storage_collect(log);
    screenshots_jpeg_collect(log);
}
