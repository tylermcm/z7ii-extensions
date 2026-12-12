/* SPDX-License-Identifier: MIT */
#ifndef Z72_SCREENSHOTS_H
#define Z72_SCREENSHOTS_H
#include "z72.h"

struct z72_diagnostic_log;

enum {
    SHOT_WIDTH=720, SHOT_HEIGHT=480, SHOT_HEADER=122,
    SHOT_BMP_CAPACITY=SHOT_HEADER+1280*960*4, SHOT_FRAME_CAPACITY=2*1024*1024
};
enum shot_format { SHOT_FORMAT_JPEG=1u, SHOT_FORMAT_BMP=2u, SHOT_FORMAT_BOTH=3u };
enum shot_result { SHOT_NONE, SHOT_SAVED, SHOT_NO_FRAME, SHOT_FAILED,
                   SHOT_JPEG_UNCONFIRMED, SHOT_BMP_FAILED };
struct shot_frame {
    z72_u32 source,token,release,format,type,y,uv,pitch,rows,width,height,left,top;
    z72_u32 x,top_edge,right,bottom;
};

z72_u32 screenshots_buttons(void);
z72_u32 screenshots_formats(void);
int screenshots_button_active(z72_u32 button);
void screenshots_input(z72_u32 packet);
void screenshots_frame(z72_u32 route,z72_u32 frame);
void screenshots_update(void);
int screenshots_can_write(int gui_only);
int screenshots_frame_info(z72_u32 route,z72_u32 frame,struct shot_frame *info);
int screenshots_compose(unsigned char *gui,z72_u32 width,z72_u32 height,
                        const struct shot_frame *info,const unsigned char *planes);
int screenshots_save(unsigned char *data,z72_u32 width,z72_u32 height,int gui_only);
int screenshots_save_jpeg(unsigned char *bitmap,z72_u32 width,z72_u32 height,int gui_only);
z72_u32 screenshots_file_status(const char *path);
int screenshots_defer_image(z72_u32 event,z72_u32 argument);
void screenshots_collect(struct z72_diagnostic_log *log);
void screenshots_storage_collect(struct z72_diagnostic_log *log);
void screenshots_jpeg_collect(struct z72_diagnostic_log *log);
void screenshots_notice(enum shot_result result);
#endif
