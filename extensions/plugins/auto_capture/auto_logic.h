/* SPDX-License-Identifier: MIT */
#ifndef Z72_AUTO_LOGIC_H
#define Z72_AUTO_LOGIC_H
/* Auto capture decisions, free of camera addresses so the host tests can run them.
 *
 * Input is the camera's own recognition frame: a 384 x 256 gray plane plus the
 * subject candidates (center x/y, width, height in that plane) that Nikon's
 * detector or a module detector published for it. */
#include <stdint.h>
#include "subject_af_types.h"

enum {
    AC_WIDTH=Z72_SUBJECT_AF_WIDTH, AC_HEIGHT=Z72_SUBJECT_AF_HEIGHT,
    AC_CELL=16, AC_COLS=AC_WIDTH/AC_CELL, AC_ROWS=AC_HEIGHT/AC_CELL, AC_CELLS=AC_COLS*AC_ROWS,
    AC_SAMPLE_STEP=4, AC_SAMPLES=(AC_CELL/AC_SAMPLE_STEP)*(AC_CELL/AC_SAMPLE_STEP),
    AC_CHANGE_LEVEL=12,      /* Mean gray change of a cell, after the global change. */
    AC_MOTION_MIN_CELLS=3,   /* About the Z 9's motion subject size 2. */
    AC_GLOBAL_PERCENT=50,    /* More than this much of the target changing: camera moved or exposure jumped. */
    AC_HISTORY=16, AC_WINDOW_MIN_MS=150, AC_WINDOW_MAX_MS=600,
    AC_FRAME_GAP_MS=400,     /* A longer gap (burst, menu) restarts motion and confirmation. */
    AC_CONFIRM=2,            /* Consecutive frames that must meet the criteria. */
    AC_REQUEST_MS=1000,      /* A burst that never started is given up after this. */
    AC_MAX_BOXES=4
};

enum ac_motion_dir { AC_MOTION_OFF, AC_MOTION_ANY, AC_MOTION_LEFT, AC_MOTION_RIGHT,
                     AC_MOTION_UP, AC_MOTION_DOWN, AC_MOTION_CHOICES };
enum ac_target { AC_TARGET_FULL, AC_TARGET_HALF, AC_TARGET_THIRD, AC_TARGET_CHOICES };

/* Settings word, saved as is in EXTENSIONS/AUTOCAP.CFG. Armed is never saved. */
enum {
    AC_SUBJECT_SHIFT=0, AC_SUBJECT_MASK=7,  /* 0 off, 1-5 minimum subject size */
    AC_MOTION_SHIFT=3, AC_MOTION_MASK=7,    /* enum ac_motion_dir */
    AC_SPEED_SHIFT=6, AC_SPEED_MASK=7,      /* 0-4 = speed 1-5 */
    AC_TARGET_SHIFT=9, AC_TARGET_MASK=3,    /* enum ac_target */
    AC_SHOTS_SHIFT=11, AC_SHOTS_MASK=7,     /* index into ac_shot_counts */
    AC_WAIT_SHIFT=14, AC_WAIT_MASK=7,       /* index into ac_wait_ms */
    AC_UNFOCUSED_SHIFT=17, AC_UNFOCUSED_MASK=1, /* not in focus: 0 skip, 1 fire */
    AC_SETTINGS_BITS=18,
    AC_SIZE_CHOICES=6, AC_SPEED_CHOICES=5, AC_SHOT_CHOICES=7, AC_WAIT_CHOICES=7,
    AC_DEFAULT=(1u<<AC_SUBJECT_SHIFT)|(2u<<AC_SPEED_SHIFT)|(2u<<AC_SHOTS_SHIFT)|(2u<<AC_WAIT_SHIFT)
};

static const unsigned char ac_shot_counts[AC_SHOT_CHOICES]={1,2,3,4,5,10,20};
static const uint32_t ac_wait_ms[AC_WAIT_CHOICES]={0,2000,5000,10000,30000,60000,300000};
/* Z 9 subject sizes 1-5: 2.5, 5, 10, 15 and 20 percent of the frame. */
static const uint32_t ac_subject_area[AC_SIZE_CHOICES]={
    0,AC_WIDTH*AC_HEIGHT/40,AC_WIDTH*AC_HEIGHT/20,AC_WIDTH*AC_HEIGHT/10,
    AC_WIDTH*AC_HEIGHT*3/20,AC_WIDTH*AC_HEIGHT/5
};

static inline unsigned ac_field(uint32_t value,unsigned shift,unsigned mask) { return (value>>shift)&mask; }
static inline unsigned ac_subject_size(uint32_t v) { return ac_field(v,AC_SUBJECT_SHIFT,AC_SUBJECT_MASK); }
static inline unsigned ac_motion(uint32_t v) { return ac_field(v,AC_MOTION_SHIFT,AC_MOTION_MASK); }
static inline unsigned ac_speed(uint32_t v) { return ac_field(v,AC_SPEED_SHIFT,AC_SPEED_MASK)+1u; }
static inline unsigned ac_target(uint32_t v) { return ac_field(v,AC_TARGET_SHIFT,AC_TARGET_MASK); }
static inline unsigned ac_shots(uint32_t v) { return ac_shot_counts[ac_field(v,AC_SHOTS_SHIFT,AC_SHOTS_MASK)]; }
static inline uint32_t ac_wait(uint32_t v) { return ac_wait_ms[ac_field(v,AC_WAIT_SHIFT,AC_WAIT_MASK)]; }
static inline int ac_fire_unfocused(uint32_t v) { return ac_field(v,AC_UNFOCUSED_SHIFT,AC_UNFOCUSED_MASK); }

static inline int ac_settings_valid(uint32_t v)
{
    return !(v>>AC_SETTINGS_BITS) && ac_subject_size(v)<AC_SIZE_CHOICES && ac_motion(v)<AC_MOTION_CHOICES &&
        ac_speed(v)<=AC_SPEED_CHOICES && ac_target(v)<AC_TARGET_CHOICES &&
        ac_field(v,AC_SHOTS_SHIFT,AC_SHOTS_MASK)<AC_SHOT_CHOICES && ac_field(v,AC_WAIT_SHIFT,AC_WAIT_MASK)<AC_WAIT_CHOICES;
}

/* At least one criterion must be on before Auto capture can be armed. */
static inline int ac_has_criteria(uint32_t v) { return ac_subject_size(v) || ac_motion(v); }

struct ac_box { uint16_t x,y,width,height; };
struct ac_rect { unsigned left,top,right,bottom; };

static inline struct ac_rect ac_target_rect(unsigned target)
{
    if (target==AC_TARGET_HALF) return (struct ac_rect){AC_WIDTH/4,AC_HEIGHT/4,AC_WIDTH*3/4,AC_HEIGHT*3/4};
    if (target==AC_TARGET_THIRD) return (struct ac_rect){AC_WIDTH/3,AC_HEIGHT/3,AC_WIDTH*2/3,AC_HEIGHT*2/3};
    return (struct ac_rect){0,0,AC_WIDTH,AC_HEIGHT};
}

static inline int ac_in_rect(const struct ac_rect *r,unsigned x,unsigned y)
{
    return x>=r->left && x<r->right && y>=r->top && y<r->bottom;
}

/* A subject counts when its center is in the target area and it is at least the chosen size. */
static inline int ac_subject_hit(const struct ac_box *boxes,unsigned count,unsigned size,unsigned target)
{
    if (!size || size>=AC_SIZE_CHOICES) return 0;
    struct ac_rect area=ac_target_rect(target);
    if (count>AC_MAX_BOXES) count=AC_MAX_BOXES;
    for (unsigned i=0;i<count;++i) {
        const struct ac_box *b=&boxes[i];
        if (b->width<2 || b->height<2 || b->width>AC_WIDTH || b->height>AC_HEIGHT) continue;
        if (!ac_in_rect(&area,b->x,b->y)) continue;
        if ((uint32_t)b->width*b->height>=ac_subject_area[size]) return 1;
    }
    return 0;
}

/* Sum of a sparse 4 x 4 sample in each 16 x 16 cell. */
static inline void ac_grid(const uint8_t *image,unsigned stride,uint16_t grid[AC_CELLS])
{
    for (unsigned row=0;row<AC_ROWS;++row)
        for (unsigned col=0;col<AC_COLS;++col) {
            const uint8_t *cell=image+(row*AC_CELL+AC_SAMPLE_STEP/2)*stride+col*AC_CELL+AC_SAMPLE_STEP/2;
            unsigned sum=0;
            for (unsigned y=0;y<AC_CELL;y+=AC_SAMPLE_STEP)
                for (unsigned x=0;x<AC_CELL;x+=AC_SAMPLE_STEP) sum+=cell[y*stride+x];
            grid[row*AC_COLS+col]=(uint16_t)sum;
        }
}

struct ac_motion_point { uint32_t tick; int32_t x,y; };
struct ac_motion_state {
    uint16_t previous[AC_CELLS];
    uint32_t previous_tick,have_previous,count;
    struct ac_motion_point history[AC_HISTORY];
};
/* Centroid of the changed cells, in 1/16 pixel. */
struct ac_motion_sample { unsigned valid,cells,global; int32_t x,y; };

static inline void ac_motion_reset(struct ac_motion_state *s) { s->have_previous=0; s->count=0; }

static inline struct ac_motion_sample ac_motion_measure(struct ac_motion_state *s,const uint16_t grid[AC_CELLS],
                                                        uint32_t tick,unsigned target)
{
    struct ac_motion_sample m={0,0,0,0,0};
    int fresh=s->have_previous && tick-s->previous_tick<=AC_FRAME_GAP_MS;
    int32_t shift=0;
    if (fresh) {
        int32_t total=0;
        for (unsigned i=0;i<AC_CELLS;++i) total+=(int32_t)grid[i]-(int32_t)s->previous[i];
        shift=total/(int32_t)AC_CELLS;
    }
    struct ac_rect area=ac_target_rect(target);
    unsigned cells=0,changed=0;
    uint32_t sum_x=0,sum_y=0;
    for (unsigned i=0;i<AC_CELLS;++i) {
        unsigned col=i%AC_COLS,row=i/AC_COLS;
        unsigned cx=col*AC_CELL+AC_CELL/2,cy=row*AC_CELL+AC_CELL/2;
        int32_t d=(int32_t)grid[i]-(int32_t)s->previous[i]-shift;
        s->previous[i]=grid[i];
        if (!fresh || !ac_in_rect(&area,cx,cy)) continue;
        ++cells;
        if (d<0) d=-d;
        if (d<=AC_CHANGE_LEVEL*AC_SAMPLES) continue;
        ++changed;
        sum_x+=cx;
        sum_y+=cy;
    }
    s->have_previous=1;
    s->previous_tick=tick;
    if (!fresh) { s->count=0; return m; }
    m.cells=changed;
    if (changed*100u>cells*AC_GLOBAL_PERCENT) { m.global=1; return m; }
    if (changed<AC_MOTION_MIN_CELLS) return m;
    m.valid=1;
    m.x=(int32_t)z72_subject_af_div(sum_x*16u,changed);
    m.y=(int32_t)z72_subject_af_div(sum_y*16u,changed);
    return m;
}

static inline int32_t ac_abs(int32_t v) { return v<0 ? -v : v; }

/* Speed 1-5 follows the Z 9: the subject crosses the frame in about 5 s at 1, 1 s at 5. */
static inline int ac_motion_update(struct ac_motion_state *s,const struct ac_motion_sample *m,uint32_t tick,
                                   unsigned direction,unsigned speed)
{
    if (!m->valid) { s->count=0; return 0; }
    if (s->count==AC_HISTORY) {
        for (unsigned i=1;i<AC_HISTORY;++i) s->history[i-1]=s->history[i];
        --s->count;
    }
    s->history[s->count++]=(struct ac_motion_point){tick,m->x,m->y};
    if (!direction || direction>=AC_MOTION_CHOICES || !speed || speed>AC_SPEED_CHOICES) return 0;
    const struct ac_motion_point *old=0;
    for (unsigned i=0;i+1<s->count;++i) {
        uint32_t age=tick-s->history[i].tick;
        if (age<=AC_WINDOW_MAX_MS && age>=AC_WINDOW_MIN_MS) { old=&s->history[i]; break; }
    }
    if (!old) return 0;
    uint32_t dt=tick-old->tick,seconds=6u-speed;
    int32_t dx=m->x-old->x,dy=m->y-old->y;
    uint32_t ax=(uint32_t)ac_abs(dx),ay=(uint32_t)ac_abs(dy);
    /* |dx| / dt >= 16 * width / (seconds * 1000), without division. */
    int horizontal=ax*1000u*seconds>=16u*AC_WIDTH*dt;
    int vertical=ay*1000u*seconds>=16u*AC_HEIGHT*dt;
    switch (direction) {
    case AC_MOTION_ANY: return horizontal || vertical;
    case AC_MOTION_LEFT: return dx<0 && ax>=ay && horizontal;
    case AC_MOTION_RIGHT: return dx>0 && ax>=ay && horizontal;
    case AC_MOTION_UP: return dy<0 && ay>=ax && vertical;
    default: return dy>0 && ay>=ax && vertical;
    }
}

/* Focus first, like the Z 9: the first frame that meets the criteria takes the
 * half-press so the camera focuses on the subject; the burst starts once the
 * criteria have held for AC_CONFIRM frames and the camera reports focus. */
enum { AC_WATCH, AC_FOCUS, AC_BUSY, AC_WAIT };
enum { AC_ACT_NONE, AC_ACT_FOCUS, AC_ACT_RELEASE, AC_ACT_FIRE, AC_ACT_FIRE_UNFOCUSED, AC_ACT_SKIP };
enum { AC_FOCUS_MS=500, AC_SKIP_MS=1000, AC_FOCUS_TICK_MASK=0x3fffffff };
struct ac_trigger { uint32_t phase,confirm,last_tick,phase_tick,seen_busy,wait; };
/* An in-focus report: its tick (ms, modulo 2^30) and whether one exists. */
struct ac_focus { uint32_t ready,tick; };

static inline void ac_trigger_reset(struct ac_trigger *t) { *t=(struct ac_trigger){AC_WATCH,0,0,0,0,0}; }

static inline int ac_focus_since(const struct ac_focus *f,uint32_t start)
{
    return f->ready && ((f->tick-(start&AC_FOCUS_TICK_MASK))&AC_FOCUS_TICK_MASK)<AC_FOCUS_TICK_MASK/2u;
}

static inline unsigned ac_fire(struct ac_trigger *t,uint32_t tick,unsigned action)
{
    t->confirm=0;
    t->phase=AC_BUSY;
    t->phase_tick=tick;
    t->seen_busy=0;
    return action;
}

/* One call per recognition frame; returns what the caller does with the
 * half-press and the release. After a burst: release, wait, watch again. */
static inline unsigned ac_trigger_step(struct ac_trigger *t,int met,uint32_t tick,int burst_busy,uint32_t wait_ms,
                                       const struct ac_focus *focus,int fire_unfocused)
{
    if (t->phase==AC_BUSY) {
        if (burst_busy) { t->seen_busy=1; return AC_ACT_NONE; }
        if (!t->seen_busy && tick-t->phase_tick<AC_REQUEST_MS) return AC_ACT_NONE;
        t->phase=AC_WAIT;
        t->phase_tick=tick;
        t->wait=wait_ms;
        t->confirm=0;
        return AC_ACT_RELEASE;
    }
    if (t->phase==AC_WAIT) {
        if (tick-t->phase_tick<t->wait) return AC_ACT_NONE;
        t->phase=AC_WATCH;
        t->confirm=0;
    }
    if (t->phase==AC_FOCUS) {
        if (!met || tick-t->last_tick>AC_FRAME_GAP_MS) {
            t->phase=AC_WATCH;
            t->confirm=0;
            return AC_ACT_RELEASE;
        }
        ++t->confirm;
        t->last_tick=tick;
        if (t->confirm>=AC_CONFIRM && ac_focus_since(focus,t->phase_tick)) return ac_fire(t,tick,AC_ACT_FIRE);
        if (tick-t->phase_tick<AC_FOCUS_MS) return AC_ACT_NONE;
        if (fire_unfocused && t->confirm>=AC_CONFIRM) return ac_fire(t,tick,AC_ACT_FIRE_UNFOCUSED);
        t->phase=AC_WAIT;
        t->phase_tick=tick;
        t->wait=AC_SKIP_MS;
        t->confirm=0;
        return AC_ACT_SKIP;
    }
    if (!met) { t->confirm=0; return AC_ACT_NONE; }
    t->confirm=1;
    t->last_tick=tick;
    t->phase=AC_FOCUS;
    t->phase_tick=tick;
    return AC_ACT_FOCUS;
}

/* A pause while focusing gives the half-press back and starts over. A burst
 * or wait keeps its timing. Returns nonzero when the half-press must go. */
static inline int ac_trigger_pause(struct ac_trigger *t)
{
    t->confirm=0;
    if (t->phase!=AC_FOCUS) return 0;
    t->phase=AC_WATCH;
    return 1;
}

/* A new start after a pause: the confirmation count restarts, but a burst or
 * wait in progress keeps its timing. */
static inline void ac_trigger_rearm(struct ac_trigger *t) { t->confirm=0; }

/* Armed stays armed; watching pauses. A blocker (menu, playback, review, a held
 * shutter button or AF-ON, a capture in progress) or a gap between recognition
 * frames pauses it. Watching resumes after AC_RESUME_MS without a blocker. */
enum { AC_PAUSE_NONE, AC_PAUSE_VIEW, AC_PAUSE_HOLD, AC_PAUSE_CAPTURE, AC_PAUSE_GAP, AC_PAUSE_REASONS };
enum { AC_RESUME_MS=1000 };
enum { AC_WATCHING, AC_PAUSED, AC_PAUSE_STARTED, AC_RESUMED };
struct ac_pause { uint32_t paused,reason,ready,ready_since,seen,last; };

static inline void ac_pause_reset(struct ac_pause *p)
{
    /* A fresh arm starts paused, so live view must be idle for AC_RESUME_MS first. */
    *p=(struct ac_pause){1,AC_PAUSE_VIEW,0,0,0,0};
}

static inline unsigned ac_pause_step(struct ac_pause *p,unsigned blocker,uint32_t tick)
{
    if (!blocker && p->seen && tick-p->last>AC_FRAME_GAP_MS) blocker=AC_PAUSE_GAP;
    p->seen=1;
    p->last=tick;
    if (blocker) {
        unsigned started=!p->paused;
        p->paused=1;
        p->reason=blocker;
        p->ready=0;
        return started ? AC_PAUSE_STARTED : AC_PAUSED;
    }
    if (!p->paused) return AC_WATCHING;
    if (!p->ready) { p->ready=1; p->ready_since=tick; return AC_PAUSED; }
    if (tick-p->ready_since<AC_RESUME_MS) return AC_PAUSED;
    p->paused=0;
    p->reason=AC_PAUSE_NONE;
    return AC_RESUMED;
}

enum { AC_FRAME_SEEN=1, AC_FRAME_SUBJECT=2, AC_FRAME_MOTION=4, AC_FRAME_REPEAT=8 };
struct ac_frame { uint32_t sequence; unsigned hits; };

/* Jobs 200 and 203 may publish separate boxes for one frame. Close that frame
 * only when a new sequence arrives, so each criterion belongs to that frame. */
static inline unsigned ac_frame_begin(struct ac_frame *f,uint32_t sequence)
{
    if (f->hits && f->sequence==sequence) return AC_FRAME_REPEAT;
    unsigned complete=f->hits;
    *f=(struct ac_frame){sequence,AC_FRAME_SEEN};
    return complete;
}

static inline int ac_criteria_met(uint32_t settings,unsigned hits)
{
    if (!ac_has_criteria(settings)) return 0;
    if (ac_subject_size(settings) && !(hits&AC_FRAME_SUBJECT)) return 0;
    if (ac_motion(settings) && !(hits&AC_FRAME_MOTION)) return 0;
    return 1;
}
#endif
