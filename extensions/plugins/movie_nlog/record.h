/* SPDX-License-Identifier: MIT */
/* Same task affinities and locked filesystem path as movie_raw/record.c.
 * Only the card task owns the file and reclaims completed output buffers. */
static char directory[]="A:\\NLOG";
static char clip_path[]="A:\\NLOG\\Z72NL000.NLC";
enum { DIGITS=sizeof("A:\\NLOG\\Z72NL")-1u };
static struct part { int fd; u32 first; unsigned long long bytes; } current={-1,0,0},tail={-1,0,0};
static u32 split_choice,next_file,failed;
static struct {
    u32 capacity,frames,first_tick,io_error,elapsed_ms,timer_shown;
} clip;
static unsigned long long file_cap;
static struct task { u32 control[8],descriptor[7],started; } producer,writer;

/* Graph 6 stays in standby. Reuse its visible time field for the clip clock. */
static void show_time(u32 ms)
{
    CALL(0x106cfc45u,void,u32,const u32 *)(0x04180200u,&ms);
}

static void update_timer(void)
{
    const u32 frames=clip.frames;
    if ((frames!=1u && frames%NLC_FPS) || load(&stop_reason) || BYTE(0xb188abd1u)) return;
    const u32 seconds=frames/NLC_FPS;
    clip.elapsed_ms=seconds>359999u ? 359999000u : seconds*1000u;
    show_time(clip.elapsed_ms);
    clip.timer_shown=1;
}

static void restore_timer(void)
{
    if (!clip.timer_shown || BYTE(0xb188abd1u) || WORD(0xb188577cu)!=clip.elapsed_ms) return;
    u32 ms=0;
    CALL(0x1065fa07u,void,u32 *)(&ms);
    show_time(ms);
}

static int ensure_directory(void)
{
    if (CALL(0x104d3ef1u,u32,const char *)(directory)) return 1;
    return CALL(0x104d3ea5u,u32,const char *,u32)(directory,0x10u)==Z72_STORAGE_OK ||
           CALL(0x104d3ef1u,u32,const char *)(directory);
}

static int open_part(void)
{
    while (next_file<1000u) {
        u32 n=next_file++;
        for (u32 i=DIGITS+2u;i>=DIGITS;--i) {
            clip_path[i]='0'+n%10u;
            n/=10u;
        }
        const u32 a=file_status(clip_path);
        if (a==Z72_STORAGE_OK) continue;
        if (a!=FILE_MISSING) return 0;
        current.fd=CALL(0x105beb2bu,int,const char *,u32)(clip_path,0x20u);
        if (current.fd<0) return 0;
        current.first=clip.frames;
        current.bytes=0;
        return 1;
    }
    return 0;
}

static int close_part(struct part *part)
{
    if (part->fd<0) return 1;
    const u32 sized=part->bytes ? CALL(0x1047102fu,u32,int,u32,u32,u32)(
        part->fd,0,(u32)part->bytes,(u32)(part->bytes>>32)) : 0;
    const u32 closed=CALL(0x105be9ddu,u32,int)(part->fd);
    part->fd=-1;
    return !sized && !closed;
}

static int append_block(struct part *part,const void *data,u32 span)
{
    u32 actual=0;
    const u32 status=CALL(0x1047109du,u32,int,const void *,u32,u32 *)(part->fd,data,span,&actual);
    if (actual<=span) part->bytes+=actual;
    return !status && actual==span;
}

#include "pcm.h"

static int write_packet(const struct packet *p)
{
    const u32 span=p->span;
    if (span>SPACE || !span || (span&(ALIGNMENT-1u))) return 0;
    /* Reserve room for delayed audio without waiting on a live split. */
    if (file_cap && current.bytes+span+4u*PCM_PAGE>=file_cap) {
        if (!close_part(&tail)) return 0;
        tail=current;
        current.fd=-1;
        if (!open_part()) return 0;
    }
    if (!append_block(&current,p,span)) return 0;
    if (!clip.frames) clip.first_tick=p->time;
    ++clip.frames;
    return 1;
}

static void begin_recording(void)
{
    issued=taken=produced=consumed=seen_count=0;
    clip.frames=clip.io_error=clip.timer_shown=0;
    const u32 primary=BYTE(0xb189dab8u)==Z72_CARD_SD ? Z72_CARD_SD : Z72_CARD_CFB;
    char drive=z72_ready_drive(primary);
    if (!drive) drive=z72_ready_drive(primary^1u);
    directory[0]=clip_path[0]=drive;
    reset_pcm();
    const u32 split=load(&split_choice);
    file_cap=split ? 1ull<<(31u+split) : 0;
    next_file=0;
    clip.capacity=allocate_buffers();
    if (clip.capacity<2u) stop_stream(BACKLOG);
    if (!drive || (!load(&stop_reason) && (!ensure_directory() || !open_part()))) stop_stream(IO_ERROR);
    if (load(&stop_reason)) {
        publish(&session,FLUSH);
        return;
    }
    publish(&last_activity,tick());
    publish(&session,RUNNING);
}

/* The release build has no variable-divisor runtime. Valid capacities
 * are 2, 3 and 4 after reserving the private input frame. */
static struct packet *packet_at(u32 n)
{
    const u32 index=clip.capacity==3u ? n%3u : n&(clip.capacity-1u);
    return (struct packet *)packets[index].data;
}

static void capture_step(void)
{
    if (load(&stop_reason)) {
        publish(&session,FLUSH);
        return;
    }
    if (!load(&range_active) || WORD(0xb25519b8u)!=1u || WORD(0xb26b38c8u) ||
        BYTE(0xb1811788u) || BYTE(0xb181176cu)) { stop_stream(MODE); return; }
    const u32 next=load(&taken);
    if (next==load(&issued)) {
        /* A completion can advance last_activity while tick() is running.
         * Sample it first and confirm that neither the clock nor queue moved. */
        const u32 last=load(&last_activity);
        if (tick()-last>2500u && last==load(&last_activity) && next==load(&issued))
            stop_stream(STALLED);
        return;
    }
    const u32 n=load(&produced),queued=n-load(&consumed);
    if (queued>=clip.capacity) {
        if (tick()-jobs[next%JOBS].tick>=SOURCE_MS) stop_stream(BACKLOG);
        return;
    }
    struct sample s=jobs[next%JOBS];
    publish(&taken,next+1u);
    const u32 error=encode_frame(&s,packet_at(n));
    /* A slot can still contain its pre-gate preview. Wait at most one
     * rotation for the first fresh frame. Never skip inside a clip. */
    if (error==OLD_PREVIEW && !n && next<layout->slots) return;
    if (error) { stop_stream(error); return; }
    publish(&produced,n+1u);
}

static void finish_recording(void)
{
    if (!clip.io_error && clip.frames && !finish_pcm()) clip.io_error=1;
    if (!close_part(&tail)) clip.io_error=1;
    if (!close_part(&current)) clip.io_error=1;
    restore_timer();
    release_buffers();
    publish(&failed,clip.io_error || load(&stop_reason)!=USER || !clip.frames);
    publish(&session,OFF);
}

static void card_step(void)
{
    const u32 state=load(&session);
    if (state==OPENING) { begin_recording(); return; }
    if (state!=RUNNING && state!=FLUSH) return;
    const u32 n=load(&consumed);
    if (!clip.io_error && n<load(&produced)) {
        if (!write_packet(packet_at(n))) {
            clip.io_error=1;
            stop_stream(IO_ERROR);
            return;
        }
        publish(&consumed,n+1u);
        update_timer();
        if (!service_pcm(0)) {
            clip.io_error=1;
            stop_stream(IO_ERROR);
        }
    } else if (state==FLUSH) finish_recording();
}

static void capture_worker(void *unused)
{
    (void)unused;
    /* Keep refreshing during open and card drain, even when the writer
     * blocks. These native calls refresh activity without changing settings. */
    static u32 awake,refreshed;
    for (;;) {
        const u32 state=load(&session);
        if (state==OFF || z72_photo_powering_off()) awake=0;
        else {
            const u32 now=tick();
            if (!awake || now-refreshed>=500u) {
                CALL(0x106533d5u,void,u32)(3u);
                CALL(0x103db2c1u,void,void)();
                refreshed=now;
                awake=1;
            }
        }
        if (state==RUNNING) capture_step();
        sleep_ms(load(&session)==RUNNING ? 1u : 10u);
    }
}

static void card_worker(void *unused)
{
    (void)unused;
    for (;;) {
        const u32 before=load(&consumed);
        card_step();
        if (load(&consumed)==before) sleep_ms(load(&session)==OFF ? 10u : 1u);
    }
}

static int start_worker(struct task *task,void (*entry)(void *),u32 core)
{
    if (task->started) return 1;
    const unsigned char *stock=z72_native_task_template();
    if (!stock) return 0;
    if (!task->control[0]) {
        for (u32 i=0;i<7u;++i) task->descriptor[i]=((const u32 *)stock)[i];
        task->descriptor[0]=(task->descriptor[0]&~255u)|core;
        if (task==&producer) task->descriptor[1]=30u;
        task->descriptor[2]=8192;
        task->descriptor[6]&=0xffffu;
        CALL(0x103dc46bu,int,void *,void (*)(void *),void *)(task->control,entry,task->descriptor);
    }
    task->started=(int)task->control[0]>0 && !CALL(0x103606dfu,int,void *)(task->control);
    return task->started;
}
