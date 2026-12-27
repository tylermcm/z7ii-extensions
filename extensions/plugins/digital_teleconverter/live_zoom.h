/* SPDX-License-Identifier: MIT */
#ifndef Z72_LIVE_ZOOM_H
#define Z72_LIVE_ZOOM_H
#include "display_packets.h"

/* Enlarged live view: the display shows the area that a photo keeps. It
 * follows the factor in use and changes only the display, never the photo. */
enum { ZOOM_OFF, ZOOM_1_4, ZOOM_2_0, ZOOM_STEPS }; /* As TELE_*. */
enum { ZOOM_LCD, ZOOM_EVF, ZOOM_DISPLAYS, ZOOM_SITES=6, ZOOM_UNIT=4096 };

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
enum { ZOOM_RUNNING, ZOOM_NO_FRAMES, ZOOM_NO_RATIO, ZOOM_NOT_SHOWN };
enum { ZOOM_NO_OUTPUT=1, ZOOM_NO_SOURCE=2, ZOOM_NOT_CROPPED=4, ZOOM_NOT_LIVE=8, ZOOM_NO_HOOKS=16, ZOOM_REFUSED=32 };

/* All words, so that the log can print them as a list. */
struct zoom_trial {
    z72_u32 tries,ended,asked,first,last;   /* Clock in ms: button, enlarged frames. */
    struct zoom_plan plan;
    z72_u32 zoomed,plain,gap;               /* Enlarged frames and others, longest pause in ms. */
    z72_u32 boxes,first_box;
    /* Registers as wanted, written by us, and as they were before that. */
    z72_u32 kept,written,foreign,before[5],after[5]; /* +0x204, +0x400, +0x404, +0x408, +0x600 */
};
struct zoom_view {
    z72_u32 frames;
    z72_u32 outputs,second;                 /* Displays in use, Y plane of a second submission (HDMI?). */
    z72_u32 zoomed,confirmed;               /* Step of the latest frame, and of the one seen on the display. */
    /* Scaler: off for a message, off for good while our frame stayed, off for another picture, still pictures. */
    z72_u32 paused,left,released,stills;
    z72_u32 surface[7],place[2];
    /* Refreshes without readable registers, or with a picture that is not a known frame; registers in use. */
    z72_u32 blind,unknown,bank;
};
struct zoom_log {
    z72_u32 step,code_check,hooks[ZOOM_SITES];
    z72_u32 calls[2][ZOOM_SITES],routes[ZOOM_SITES]; /* Submit calls: first and second use. */
    z72_u32 pressed[ZOOM_STEPS],why[ZOOM_STEPS];     /* Why a step does not run, as ZOOM_NOT_* bits. */
    struct zoom_view views[ZOOM_DISPLAYS];
    /* The latest try, and of those before it the one with the most enlarged frames. */
    struct zoom_trial trials[ZOOM_DISPLAYS][ZOOM_STEPS-1],longest[ZOOM_DISPLAYS][ZOOM_STEPS-1];
    z72_u32 trace;                          /* The next messages are worth a line in the log. */
};
const struct zoom_log *tele_zoom_log(void);

/* Display messages with a picture. Only then are the display registers read. */
static inline int zoom_picture_command(z72_u32 command)
{
    const z72_u32 family=command&0xffffff00u,local=command&255u;
    return (family==0x42060000u || family==0x42062000u) &&
           (local==4u || local==5u || local==0x1eu || local==0x1fu);
}

z72_u32 tele_zoom_step(void);
z72_u32 tele_zoom_crop(void);                /* ZOOM_*: what the next photo keeps. Off in movie mode. */
int tele_zoom_running(void);                 /* The current display shows the crop itself, or is about to. */
int tele_zoom_cropped(z72_u32 size);          /* A display register holds the size of an enlarged frame. */
const struct zoom_plan *tele_zoom_boxes(z72_u32 output); /* For focus boxes. Null while not enlarged. */

void tele_zoom_update(void);                 /* GUI task. */
/* Display task, before and after the native handler. */
void tele_zoom_before(enum z72_display_channel channel,void *message);
void tele_zoom_after(z72_u32 command,z72_u32 result);
#endif
