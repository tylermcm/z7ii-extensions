/* SPDX-License-Identifier: MIT */
#ifndef Z72_LIVE_ZOOM_H
#define Z72_LIVE_ZOOM_H
#include "display_packets.h"

/* Test version of the enlarged live view. The cycle button walks through the
 * steps below. Nothing here is saved, and photos are cropped as before. */
enum { ZOOM_OFF, ZOOM_2_0, ZOOM_1_4, ZOOM_2_0_SCALER, ZOOM_STEPS };
enum { ZOOM_LCD, ZOOM_EVF, ZOOM_DISPLAYS, ZOOM_SITES=5, ZOOM_UNIT=4096 };

/* Part of a frame and where it goes, as two halves per word (low, high):
 * width and height, left and top, then the target's first and last corner. */
struct zoom_picture { z72_u32 size,corner,start,end; };
struct zoom_plan {
    struct zoom_picture native,shown;
    z72_u32 ratio;  /* Frame to target, numerator | denominator<<8, as in the display registers. */
    z72_u32 scale;  /* Enlargement compared with normal live view, in 1/ZOOM_UNIT. */
    int x,y;        /* First corner of the whole enlarged picture, in 1/ZOOM_UNIT of the target's sides. */
};
/* Why a trial was stopped. */
enum { ZOOM_RUNNING, ZOOM_NO_FRAMES, ZOOM_NO_RATIO };
enum { ZOOM_NO_OUTPUT=1, ZOOM_NO_SOURCE=2, ZOOM_NOT_CROPPED=4, ZOOM_NOT_LIVE=8, ZOOM_NO_HOOKS=16, ZOOM_REFUSED=32 };

/* All words, so that the log can print it as a list. The latest try is kept. */
struct zoom_trial {
    z72_u32 tries,ended,asked,begun,first,last;  /* Clock in ms: button, crop ready, enlarged frames. */
    struct zoom_plan plan;
    z72_u32 zoomed,plain,gap;           /* Frames with our crop and without, longest pause in ms. */
    z72_u32 submits[ZOOM_SITES],edits,answer;
    z72_u32 scaled,unscaled,other;      /* How often the scaler was on, off, or the size was not ours. */
    z72_u32 registers[5];               /* +0x204, +0x400, +0x404, +0x408, +0x600 */
    z72_u32 forced,pending;             /* Scaler switched on by us, release that had to wait. */
    z72_u32 boxes,first_box;
};
struct zoom_view {
    z72_u32 frames,last,sequence,steady,since,method,confirmed,zoomed;
    struct zoom_picture native;
    z72_u32 matched[ZOOM_SITES],wrong[ZOOM_SITES],route[ZOOM_SITES],unknown;
    struct { z72_u32 submitted[11],shown[11]; } difference; /* The first frame that did not match. */
};
struct zoom_log {
    z72_u32 step,code_check,frame_hook,hooks[ZOOM_SITES];
    z72_u32 calls[2][ZOOM_SITES],routes[ZOOM_SITES]; /* Submit calls while a step is on: first and second use. */
    z72_u32 pressed[ZOOM_STEPS],why[ZOOM_STEPS];     /* Why a step has not started, as ZOOM_NOT_* bits. */
    /* The longest run of each step: zoomed, plain, gap, scaled, unscaled, other, first and first_box after the button. */
    z72_u32 longest[ZOOM_DISPLAYS][ZOOM_STEPS-1][8];
    struct zoom_view views[ZOOM_DISPLAYS];
    struct zoom_trial trials[ZOOM_DISPLAYS][ZOOM_STEPS-1];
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
void tele_zoom_stop(void);                   /* Another control sets the factor. */
z72_u32 tele_zoom_step(void);
int tele_zoom_running(void);                 /* The current display shows the crop itself. */
const struct zoom_plan *tele_zoom_boxes(z72_u32 output); /* For focus boxes. Null while not enlarged. */

void tele_zoom_update(void);                 /* GUI task. */
void tele_zoom_frame(z72_u32 route,z72_u32 frame);
void tele_zoom_before(enum z72_display_channel channel,void *message);
void tele_zoom_after(z72_u32 command,z72_u32 result);
#endif
