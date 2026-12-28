/* SPDX-License-Identifier: MIT */
#include "screenshots.h"
#include "slave_peer.h"
#include "display_state.h"
#include "diagnostics.h"
#include "f2_menu.h"
#include "features.h"
#include "live_frame.h"
#include "movie_raw_source.h"
#include "photo_capture_state.h"
#include "raw_input.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum { SHOT_IDLE, SHOT_COPYING, SHOT_QUEUED };
enum { FRAME_NONE, FRAME_WAIT, FRAME_COPY, FRAME_READY };
enum { WORKER_NOT_STARTED, WORKER_READY, WORKER_UNAVAILABLE, WORKER_STARTING };
enum { SNAPSHOT_MS=300, SAVE_MS=5000, WORKER_RETRY_MS=250 };

static struct shot_buffers buffers;
static u32 job,worker_state,worker_retry_at;
static u32 frame_hook,frame_state,movie_buttons;
static enum shot_result last_result;
static struct {
    u32 started,frame_started,output,formats;
    enum shot_screen kind;
    int ready;
    struct shot_display display;
    struct shot_frame frame;
} pending;
static u32 now(void) { return CALL(0x1062e59du,u32,void)(); }

/* The existing single screenshot job owns the work buffers until finish.
 * Even the card transfer chunk and JPEG record stay in the main window. */
static struct z72_buffer transfer;
static int acquire(struct z72_buffer *buffer,u32 size)
{
    return z72_buffer_acquire(buffer,size,Z72_LOCAL_ONLY);
}

static int allocate_buffers(enum shot_screen kind,u32 movie)
{
    if (!acquire(&buffers.bitmap,SHOT_BITMAP_BYTES)) return 0;
    if (kind!=SCREEN_MENU &&
        !acquire(&buffers.base,kind==SCREEN_LIVE ? SHOT_LIVE_CAPACITY : SHOT_PLAYBACK_BYTES))
        return 0;
    if (!acquire(&buffers.overlays[0],SHOT_OSD_BYTES)) return 0;
    return kind!=SCREEN_LIVE || movie || acquire(&buffers.overlays[1],SHOT_OSD_BYTES);
}

const void *screenshots_stage(const void *data,u32 bytes)
{
    CALL(0x10360facu,void,void *,const void *,u32)(transfer.data,data,bytes);
    /* Clean the aligned block directly. The native helper classifies
     * addresses using the factory memory map, outside our control. */
    z72_slave_peer_clean(transfer.data,bytes);
    return transfer.data;
}

unsigned char *screenshots_context(void)
{
    return transfer.data+SHOT_WRITE_BYTES;
}

static void release_planes(void)
{
    z72_buffer_release(&buffers.overlays[1]);
    z72_buffer_release(&buffers.overlays[0]);
    z72_buffer_release(&buffers.base);
}

static void finish(enum shot_result result)
{
    release_planes();
    z72_buffer_release(&transfer);
    z72_buffer_release(&buffers.bitmap);
    if (result!=SHOT_NONE) {
        __atomic_store_n(&last_result,result,__ATOMIC_RELAXED);
        screenshots_notice(result);
    }
    __atomic_store_n(&frame_state,FRAME_NONE,__ATOMIC_RELEASE);
    __atomic_store_n(&job,SHOT_IDLE,__ATOMIC_RELEASE);
}

static enum shot_screen screen_kind(void)
{
    u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    if (menu>=1 && menu<=3) return SCREEN_MENU;
    return (playback>=1 && playback<=3) || BYTE(0xb1821b18u)==2 ? SCREEN_PLAYBACK : SCREEN_LIVE;
}

static u32 screen_output(u32 kind)
{
    return kind==SCREEN_LIVE ? WORD(Z72_ACTIVE_OUTPUT_BITS)&7u : CALL(0x10631947u,u32,void)();
}

int screenshots_enabled(void)
{
    return WORD(RAW_SHOOTING_MODE) ? __atomic_load_n(&movie_buttons,__ATOMIC_ACQUIRE)!=0 :
        screenshots_buttons()!=0;
}

void screenshots_set_movie_buttons(u32 mask)
{
    __atomic_store_n(&movie_buttons,mask,__ATOMIC_RELEASE);
    if (mask) screenshots_update();
}

static int movie_busy(void)
{
    /* The REC request precedes encoder start. Both phases have to drain
     * before the screenshot worker can use the card again. */
    u32 rec=BYTE(0xb1868b02u);
    return (rec>=1 && rec<=5) || BYTE(RAW_MOVIE_PHASE) || BYTE(RAW_ENCODER_PHASE) || WORD(PENDING_STOP);
}

static u32 capture_guard(u32 movie)
{
    return (WORD(RAW_SHOOTING_MODE)!=movie || (movie && movie_busy()) ? 1u : 0u) |
        (WORD(0xb18698e8u) || z72_photo_powering_off() ? 2u : 0u) |
        (!movie && BYTE(0xb23f6a80u)!=2 ? 4u : 0u) | (BYTE(0xb23f6a81u) ? 8u : 0u) |
        (z72_photo_capture_owned(0) ? 16u : 0u);
}

static int exposure_active(void)
{
    return BYTE(0xb1869364u) || BYTE(0xb1869365u) || BYTE(0xb186936bu) ||
           WORD(0xb18693a8u) || WORD(0xb18693acu);
}

int screenshots_can_write(int gui_only)
{
    u32 guard=capture_guard(pending.display.movie);
    if (gui_only && BYTE(0xb23f6a80u)==4 && screen_kind()!=SCREEN_LIVE)
        guard&=~4u;
    return screenshots_enabled() && !guard && !exposure_active();
}

static int live_copy_allowed(void)
{
    u32 guard=capture_guard(pending.display.movie),phase=BYTE(0xb23f6a80u);
    u32 af=WORD(0xb23f7edcu) || WORD(0xb18698f4u);
    return !(guard&(1u|2u|16u)) && (!(guard&8u) || af) &&
           (pending.display.movie || phase==2 || (phase==4 && af)) &&
           !exposure_active() && screen_kind()==SCREEN_LIVE &&
           (WORD(Z72_ACTIVE_OUTPUT_BITS)&7u)==pending.output;
}

static void freeze_display(void)
{
    enum shot_screen kind=pending.kind;
    if (screen_output(kind)!=pending.output || screen_kind()!=kind ||
        !(kind==SCREEN_LIVE ? live_copy_allowed() : screenshots_can_write(1))) return;
    if (!screenshots_snapshot(pending.output,kind,&pending.display,&buffers) ||
        screen_kind()!=kind || screen_output(kind)!=pending.output) return;
    pending.ready=1;
    if (kind==SCREEN_LIVE && frame_hook) {
        pending.frame_started=now();
        __atomic_store_n(&frame_state,FRAME_WAIT,__ATOMIC_RELEASE);
    }
}

static void request(u32 movie);

void screenshots_input(u32 packet)
{
    if (!packet || WORD(RAW_SHOOTING_MODE)) return;
    u32 bits=screenshots_buttons();
    for (;bits;bits&=bits-1) {
        u32 button=__builtin_ctz(bits);
        if (z72_f2_pressed(packet,button) && screenshots_button_active(button) &&
            (button<Z72_F2_UP_BUTTON || z72_f2_photo_context())) break;
    }
    if (bits) request(0);
}

void screenshots_movie_press(void)
{
    if (screenshots_enabled() && screen_kind()!=SCREEN_PLAYBACK) request(1);
}

static void request(u32 movie)
{
    if ((capture_guard(movie)&(1u|2u|16u)) || exposure_active()) return;
    if (__atomic_load_n(&worker_state,__ATOMIC_ACQUIRE)==WORKER_NOT_STARTED) screenshots_update();
    if (__atomic_load_n(&worker_state,__ATOMIC_ACQUIRE)!=WORKER_READY) return;
    enum shot_screen kind=screen_kind();
    u32 output=screen_output(kind);
    if (!output && kind==SCREEN_LIVE) output=CALL(0x10631947u,u32,void)();
    if (output!=Z72_LCD_OUTPUT && output!=Z72_EVF_OUTPUT) return;
    u32 state=SHOT_IDLE;
    if (!__atomic_compare_exchange_n(&job,&state,SHOT_COPYING,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return;
    if (!allocate_buffers(kind,movie)) { finish(SHOT_FAILED);return; }
    pending.started=now();
    pending.ready=0;
    pending.kind=kind;
    pending.display.movie=movie;
    pending.output=output;
    pending.formats=screenshots_formats();
    freeze_display();
    __atomic_store_n(&job,SHOT_QUEUED,__ATOMIC_RELEASE);
}

void screenshots_frame(u32 route,u32 frame)
{
    if (__atomic_load_n(&job,__ATOMIC_ACQUIRE)!=SHOT_QUEUED ||
        __atomic_load_n(&frame_state,__ATOMIC_ACQUIRE)!=FRAME_WAIT) return;
    u32 expected=FRAME_WAIT;
    if (!__atomic_compare_exchange_n(&frame_state,&expected,FRAME_COPY,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
        return;
    u32 next=FRAME_WAIT,output=route==0 ? Z72_LCD_OUTPUT : Z72_EVF_OUTPUT;
    if (__atomic_load_n(&job,__ATOMIC_ACQUIRE)==SHOT_QUEUED &&
        output==pending.output && (u32)(now()-pending.frame_started)<=SNAPSHOT_MS &&
        screenshots_enabled() && live_copy_allowed()) {
        struct shot_frame before,after;
        if (screenshots_frame_info(route,frame,&before)) {
            unsigned char *planes=buffers.base.data;
            void (*copy)(void *,const void *,u32)=CALL(0x10360facu,void,void *,const void *,u32);
            u32 bytes=before.pitch*before.rows;
            copy(planes,(const void *)before.y,bytes);
            copy(planes+bytes,(const void *)before.uv,bytes/2);
            if (live_copy_allowed() && screenshots_frame_info(route,frame,&after)) {
                const unsigned char *a=(const unsigned char *)&before,*b=(const unsigned char *)&after;
                u32 i=0;
                while (i<sizeof(before) && a[i]==b[i]) ++i;
                if (i==sizeof(before)) {
                    pending.frame=before;
                    next=FRAME_READY;
                }
            }
        }
    }
    __atomic_store_n(&frame_state,next,__ATOMIC_RELEASE);
}

static void step(void)
{
    if (__atomic_load_n(&job,__ATOMIC_ACQUIRE)!=SHOT_QUEUED) return;
    u32 time=now();
    u32 frame=__atomic_load_n(&frame_state,__ATOMIC_ACQUIRE);
    if (frame==FRAME_COPY) return;
    int assigned=screenshots_enabled() && WORD(RAW_SHOOTING_MODE)==pending.display.movie &&
        (!pending.display.movie || !movie_busy());
    if (frame==FRAME_WAIT) {
        if (assigned && (u32)(time-pending.frame_started)<=SNAPSHOT_MS) return;
        if (!__atomic_compare_exchange_n(&frame_state,&frame,FRAME_NONE,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return;
        frame=FRAME_NONE;
    }
    if (!assigned) { finish(SHOT_NONE);return; }
    if (!pending.ready) {
        if (screen_kind()!=pending.kind) finish(SHOT_NONE);
        else if ((u32)(time-pending.started)>SNAPSHOT_MS)
            finish(pending.kind==SCREEN_LIVE ? SHOT_NO_FRAME : SHOT_FAILED);
        else freeze_display();
        return;
    }

    int gui_only=pending.kind!=SCREEN_LIVE;
    if (!gui_only && frame!=FRAME_READY) { finish(SHOT_NO_FRAME);return; }
    if (!screenshots_can_write(gui_only)) {
        if ((u32)(time-pending.started)>SAVE_MS) finish(SHOT_FAILED);
        return;
    }
    if (!screenshots_compose(&buffers,&pending.display,gui_only ? 0 : &pending.frame)) {
        finish(SHOT_FAILED);
        return;
    }
    release_planes();
    unsigned char *bitmap=buffers.bitmap.data;
    u32 formats=pending.formats;
    u32 size=SHOT_WRITE_BYTES+((formats&SHOT_FORMAT_JPEG) ? SHOT_CONTEXT_BYTES : 0u);
    if (!acquire(&transfer,size)) { finish(SHOT_FAILED);return; }
    int bmp_ok=!(formats&SHOT_FORMAT_BMP) || screenshots_save(bitmap,SHOT_WIDTH,SHOT_HEIGHT,gui_only);
    int jpeg_ok=!(formats&SHOT_FORMAT_JPEG) || screenshots_save_jpeg(bitmap,SHOT_WIDTH,SHOT_HEIGHT,gui_only);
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
        CALL(0x103dc539u,void,u32)(screenshots_enabled() ? 25u : 250u);
    }
}

static u32 start_worker(void)
{
    static u32 task[8],descriptor[7];
    const u32 *original=CALL(0x103d3dffu,const u32 *,u32)(0x10005);
    u32 address=(u32)original;
    if ((address&3u) || !((address>=0x10020000u && address<=0x12497b78u-sizeof(descriptor)) ||
        (address>=0xb1800000u && address<=0xb5f00000u-sizeof(descriptor)))) return WORKER_NOT_STARTED;
    for (u32 i=0;i<7;++i) descriptor[i]=original[i];
    descriptor[0]=1;descriptor[2]=8192u;descriptor[6]&=0xffffu;

    CALL(0x103dc46bu,int,void *,void (*)(void *),void *)(task,worker,descriptor);
    if ((int)task[0]>0) {
        if (!CALL(0x103606dfu,int,void *)(task)) return WORKER_READY;
    }
    return WORKER_UNAVAILABLE;
}

void screenshots_update(void)
{
    if ((!screenshots_buttons() && !__atomic_load_n(&movie_buttons,__ATOMIC_ACQUIRE)) ||
        __atomic_load_n(&worker_state,__ATOMIC_ACQUIRE)!=WORKER_NOT_STARTED)
        return;
    u32 state=WORKER_NOT_STARTED;
    if (!__atomic_compare_exchange_n(&worker_state,&state,WORKER_STARTING,0,
                                     __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return;
    u32 time=now();
    if (!worker_retry_at || (int)(time-worker_retry_at)>=0) {
        enum z72_inline_result input=z72_raw_input_install();
        if (input==Z72_INLINE_MISMATCH) state=WORKER_UNAVAILABLE;
        else if (input==Z72_INLINE_READY) {
            enum z72_inline_result frame=z72_live_frame_install();
            if (frame!=Z72_INLINE_BUSY) {
                __atomic_store_n(&frame_hook,frame==Z72_INLINE_READY,__ATOMIC_RELAXED);
                state=start_worker();
            }
        }
        if (state==WORKER_NOT_STARTED) worker_retry_at=time+WORKER_RETRY_MS;
    }
    __atomic_store_n(&worker_state,state,__ATOMIC_RELEASE);
}

void screenshots_collect(struct z72_diagnostic_log *log)
{
    u32 state=__atomic_load_n(&worker_state,__ATOMIC_ACQUIRE);
    z72_diagnostics_u32(log,"buttons",screenshots_buttons());
    z72_diagnostics_u32(log,"movie_buttons",__atomic_load_n(&movie_buttons,__ATOMIC_ACQUIRE));
    z72_diagnostics_u32(log,"formats",screenshots_formats());
    z72_diagnostics_u32(log,"worker",state);
    z72_diagnostics_u32(log,"result",__atomic_load_n(&last_result,__ATOMIC_RELAXED));
    screenshots_storage_collect(log);
    screenshots_jpeg_collect(log);
}
