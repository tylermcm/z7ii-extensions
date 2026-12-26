/* SPDX-License-Identifier: MIT */
#ifndef Z72_CAMERA_PROBE_ZOOM_LOG_H
#define Z72_CAMERA_PROBE_ZOOM_LOG_H
#include "display_packets.h"

struct z72_diagnostic_log;

void probe_zoom_live(void);                         /* GUI task */
void probe_zoom_frame(z72_u32 route,z72_u32 frame);
void probe_zoom_before(enum z72_display_channel channel,void *message);
void probe_zoom_after(z72_u32 command,z72_u32 result);
void probe_touch(const z72_u32 *event);
void probe_boxes(const z72_u32 *rect,const z72_u32 *request,z72_u32 count,z72_u32 display); /* Display task */
void probe_zoom_collect(struct z72_diagnostic_log *log);
#endif
