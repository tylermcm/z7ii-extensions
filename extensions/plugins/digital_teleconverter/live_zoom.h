/* SPDX-License-Identifier: MIT */
#ifndef Z72_LIVE_ZOOM_H
#define Z72_LIVE_ZOOM_H
#include "display_packets.h"

/* Enlarged live view. The first two steps enlarge each frame in its memory.
 * The other two are a test: they let the display do it. The cycle button of
 * this test version walks through all of them. The other buttons use the
 * first two. Nothing here is saved, and photos are cropped as before. */
enum { ZOOM_OFF, ZOOM_2_0, ZOOM_1_4, ZOOM_2_0_SCALER, ZOOM_1_4_SCALER, ZOOM_STEPS };
enum { ZOOM_LCD, ZOOM_EVF, ZOOM_DISPLAYS, ZOOM_SITES=5, ZOOM_UNIT=4096 };
enum { ZOOM_PLAIN, ZOOM_SMOOTH, ZOOM_QUALITIES };

/* Part of a frame and where it goes, as two halves per word (low, high):
 * width and height, left and top, then the target's first and last corner. */
struct zoom_picture { z72_u32 size,corner,start,end; };
struct zoom_plan {
    struct zoom_picture native,shown;
    z72_u32 ratio;  /* Numerator | denominator<<8, as in the display registers. Zero: not possible. */
    z72_u32 scale;  /* Enlargement compared with normal live view, in 1/ZOOM_UNIT. */
    int x,y;        /* First corner of the whole enlarged picture, in 1/ZOOM_UNIT of the target's sides. */
};
/* Why a step was stopped. */
enum { ZOOM_RUNNING, ZOOM_NO_FRAMES, ZOOM_NO_RATIO, ZOOM_TOO_SLOW };
enum { ZOOM_NO_OUTPUT=1, ZOOM_NO_SOURCE=2, ZOOM_NOT_CROPPED=4, ZOOM_NOT_LIVE=8, ZOOM_NO_HOOKS=16, ZOOM_REFUSED=32 };

/* All words, so that the log can print them as a list. */
struct zoom_trial {
    z72_u32 tries,ended,asked,first,last;   /* Clock in ms: button, enlarged frames. */
    struct zoom_plan plan;
    z72_u32 zoomed,plain,gap;               /* Enlarged frames and others, longest pause in ms. */
    z72_u32 boxes,first_box;
    /* In memory: frames, time in us, longest, time from one such frame to the next. */
    struct { z72_u32 frames,total,most,between; } work[ZOOM_QUALITIES];
    z72_u32 again,unsuitable,busy;          /* Shown twice, in memory of an unknown kind, or two at once. */
    /* When the display takes a frame: both ends as we left them, first or last row lost, both lost. */
    z72_u32 shown,lost_first,lost_last,lost;
    /* By the display: registers as wanted, written by us, and as they were before that. */
    z72_u32 kept,written,foreign,before[5],after[5]; /* +0x204, +0x400, +0x404, +0x408, +0x600 */
};
struct zoom_view {
    z72_u32 frames,last;                    /* Clock in us. */
    z72_u32 interval,measured;              /* Time between frames that were left alone, in us. */
    z72_u32 quality,over,memory;            /* Section bits of the Y plane. */
    z72_u32 outputs,second;                 /* Displays in use, Y plane of a second submission (HDMI?). */
    z72_u32 zoomed,confirmed;               /* Step of the latest frame, and if focus boxes may follow it. */
    z72_u32 surface[7],place[2];
};
struct zoom_log {
    z72_u32 step,code_check,hooks[ZOOM_SITES];
    z72_u32 calls[2][ZOOM_SITES],routes[ZOOM_SITES]; /* Submit calls while a step is on: first and second use. */
    z72_u32 pressed[ZOOM_STEPS],why[ZOOM_STEPS];     /* Why a step does not run, as ZOOM_NOT_* bits. */
    struct zoom_view views[ZOOM_DISPLAYS];
    /* The latest try, and of those before it the one with the most enlarged frames. */
    struct zoom_trial trials[ZOOM_DISPLAYS][ZOOM_STEPS-1],longest[ZOOM_DISPLAYS][ZOOM_STEPS-1];
};
const struct zoom_log *tele_zoom_log(void);

/* Display messages with a picture. Only then are the display registers read. */
static inline int zoom_picture_command(z72_u32 command)
{
    const z72_u32 family=command&0xffffff00u,local=command&255u;
    return (family==0x42060000u || family==0x42062000u) &&
           (local==4u || local==5u || local==0x1eu || local==0x1fu);
}

z72_u32 tele_zoom_next(z72_u32 factor);      /* Cycle button: next step, returns its TELE_* factor. */
void tele_zoom_choose(z72_u32 factor);       /* The other buttons. */
z72_u32 tele_zoom_step(void);
z72_u32 tele_zoom_squares(void);             /* Step number to show, only for the cycle button. */
int tele_zoom_running(void);                 /* The current display shows the crop itself. */
const struct zoom_plan *tele_zoom_boxes(z72_u32 output); /* For focus boxes. Null while not enlarged. */

void tele_zoom_update(void);                 /* GUI task. */
void tele_zoom_shown(z72_u32 route,z72_u32 frame); /* The display takes this frame from the queue. For the log. */
void tele_zoom_after(z72_u32 command,z72_u32 result);
#endif
