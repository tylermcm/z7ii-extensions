/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_AF_H
#define Z72_PHOTO_AF_H
#include "features.h"
#include "af_mode.h"
enum { Z72_AF_NATIVE=10, Z72_AF_MOVIE_NATIVE=8, Z72_AF_ROWS=25, Z72_AF_AIRCRAFT=16, Z72_AF_VEHICLE_AUTO=17,
       Z72_AF_VEHICLE_WIDE=18, Z72_AF_AIRCRAFT_WIDE=19, Z72_AF_USB_WIDE=20, Z72_AF_USB_AUTO=21,
       Z72_AF_DYNAMIC_M=22, Z72_AF_DYNAMIC_L=23, Z72_AF_UNIFIED_WIDE=24, Z72_AF_UNIFIED_AUTO=25,
       Z72_AF_MAX=Z72_AF_UNIFIED_AUTO };
enum { Z72_AF_WIDE_S=4, Z72_AF_C1=11, Z72_AF_C2=12, Z72_AF_TRACKING=13, Z72_AF_BIRD_WIDE=14, Z72_AF_BIRD_AUTO=15 };
enum { Z72_AF_SUBJECT_COUNT=8 };
struct z72_photo_af_subject {
    unsigned char subject,wide,automatic;
};
extern __attribute__((visibility("hidden"))) const struct z72_photo_af_subject
    z72_photo_af_subjects[Z72_AF_SUBJECT_COUNT];
struct z72_af_display_rect {
    short x,y,width,height;
    z72_u32 attributes;
};
struct z72_photo_af_area {
    z72_u32 target,base_row,label,icon; /* Stable target ID; base_row is a native menu row. */
    int (*available)(z72_u32 bank);
    int (*selected)(z72_u32 bank);
    int (*select)(z72_u32 bank);
    /* Also cancels a pending restore. Presets sharing this callback switch
     * within their family via select(), which owns the whole transition. */
    int (*leave)(z72_u32 bank);
    z72_u32 (*backing_row)(z72_u32 bank); /* Actual checked native row, including subject subtype. */
    z72_u32 outline; /* Optional second mask for the live HUD. */
    z72_u32 base_label; /* Optional alternate label for the native base row. */
    z72_u32 base_icon,base_outline;
    int (*base_selected)(void);
    /* A preset can commit a new subject and the area in one settings write. */
    z72_u32 (*read_subject)(z72_u32 target);
    int (*select_subject)(z72_u32 bank,z72_u32 target,z72_u32 subject);
    int (*switch_subject)(z72_u32 target,z72_u32 subject); /* Live photo override. */
    /* Type 6 contains the primary rectangle followed by up to eight dots. */
    z72_u32 (*assist_points)(const struct z72_af_display_rect *rect,z72_u32 count,
                             const short *viewport,struct z72_af_display_rect *out);
};
const struct z72_photo_af_area *z72_photo_af_extension(z72_u32 id);
int z72_photo_af_select_subject(z72_u32 bank,z72_u32 id,z72_u32 subject);
int z72_photo_af_prepare(void);
void z72_photo_af_publish(void);
int z72_photo_af_live_ready(void);
z72_u32 z72_photo_af_count(void);
z72_u32 z72_photo_af_target(z72_u32 row);
z72_u32 z72_photo_af_source_row(z72_u32 row);
z72_u32 z72_photo_af_name(z72_u32 target);
const struct z72_photo_af_area *z72_photo_af_base_style(z72_u32 native_label);
z72_u32 z72_photo_af_icon(z72_u32 target);
z72_u32 z72_photo_af_outline(z72_u32 foreground);
/* The i menu filters the added targets for the current focus mode. */
z72_u32 z72_photo_af_available_targets(z72_u32 *ids);
void z72_photo_af_dial_order(unsigned char *order,z72_u32 stock,const z72_u32 *ids,
                             z72_u32 extras,z72_u32 after_dynamic);
/* Full list for f2 cycling, including each available native subject variant. */
z72_u32 z72_photo_af_cycle_targets(z72_u32 *ids);
z72_u32 z72_photo_af_current(void);
z72_u32 z72_photo_af_subject_label(z72_u32 subject);
const z72_u32 *z72_photo_af_subject_mask(z72_u32 subject);
void z72_photo_af_cycle_subject(z72_u32 mask);
z72_u32 z72_photo_af_selected_target(void);
z72_u32 z72_photo_af_sync_icon(void);
z72_u32 z72_photo_af_sync_hud(z72_u32 bank,z72_u32 *target);
int z72_photo_af_hud_ready(void);
void z72_photo_af_hud_before(void);
int z72_photo_af_hud_queue(void);
void z72_photo_af_hud_after(void);
void z72_photo_af_dial_update(void);
int z72_photo_af_leave_extensions(z72_u32 bank);
int z72_photo_af_select(z72_u32 bank,z72_u32 target);
#endif
