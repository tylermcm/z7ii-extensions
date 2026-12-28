/* SPDX-License-Identifier: MIT */
#ifndef Z72_SCREENSHOTS_H
#define Z72_SCREENSHOTS_H
#include "z72.h"
#include "work_buffer.h"

struct z72_diagnostic_log;

enum {
    SHOT_WIDTH=720, SHOT_HEIGHT=480, SHOT_HEADER=122,
    SHOT_MAX_SOURCE_WIDTH=1280,
    SHOT_BITMAP_BYTES=SHOT_HEADER+SHOT_WIDTH*SHOT_HEIGHT*4,
    SHOT_LIVE_CAPACITY=2*1024*1024,
    SHOT_PLAYBACK_BYTES=SHOT_HEIGHT*SHOT_MAX_SOURCE_WIDTH*2,
    SHOT_OSD_BYTES=SHOT_HEIGHT*SHOT_MAX_SOURCE_WIDTH*3
};
enum shot_format { SHOT_FORMAT_JPEG=1u, SHOT_FORMAT_BMP=2u, SHOT_FORMAT_BOTH=3u };
enum shot_result { SHOT_NONE, SHOT_SAVED, SHOT_NO_FRAME, SHOT_FAILED,
                   SHOT_JPEG_UNCONFIRMED, SHOT_BMP_FAILED };
enum shot_screen { SCREEN_LIVE, SCREEN_MENU, SCREEN_PLAYBACK };
struct shot_frame {
    z72_u32 source,token,release,format,type,y,uv,pitch,rows,width,height,left,top;
    z72_u32 x,top_edge,right,bottom;
};
struct shot_layer {
    z72_u32 color,alpha_or_chroma,color_pitch,second_pitch,width,height,format;
    int left,top;
    z72_u32 first_x,first_y,x_num,x_den,y_num,y_den;
};
struct shot_viewport {
    z72_u32 bank,width,height;
    struct shot_layer background,overlays[2];
};
enum { SHOT_FOCUS_SLOTS=42 };
struct shot_focus_box {
    z72_u32 position,size,lines,color;
};
struct shot_display {
    struct shot_viewport viewport;
    z72_u32 movie,focus_count;
    struct shot_focus_box focus[SHOT_FOCUS_SLOTS+1]; /* Movie area plus hardware boxes. */
};
struct shot_buffers {
    struct z72_buffer bitmap,base,overlays[2];
};

enum { SHOT_WRITE_BYTES=65536, SHOT_CONTEXT_BYTES=0x2870 };
const void *screenshots_stage(const void *data,z72_u32 bytes);
unsigned char *screenshots_context(void);
z72_u32 screenshots_buttons(void);
z72_u32 screenshots_formats(void);
int screenshots_button_active(z72_u32 button);
void screenshots_input(z72_u32 packet);
z72_u32 screenshots_title(void);
void screenshots_set_movie_buttons(z72_u32 mask);
void screenshots_movie_press(void);
int screenshots_enabled(void);
void screenshots_frame(z72_u32 route,z72_u32 frame);
void screenshots_update(void);
int screenshots_can_write(int gui_only);
int screenshots_frame_info(z72_u32 route,z72_u32 frame,struct shot_frame *info);
int screenshots_snapshot(z72_u32 output,enum shot_screen screen,struct shot_display *display,
                         const struct shot_buffers *buffers);
int screenshots_compose(const struct shot_buffers *buffers,const struct shot_display *display,
                        const struct shot_frame *frame);
int screenshots_save(unsigned char *data,z72_u32 width,z72_u32 height,int gui_only);
int screenshots_save_jpeg(unsigned char *bitmap,z72_u32 width,z72_u32 height,int gui_only);
z72_u32 screenshots_file_status(const char *path);
int screenshots_defer_image(z72_u32 event,z72_u32 argument);
void screenshots_collect(struct z72_diagnostic_log *log);
void screenshots_storage_collect(struct z72_diagnostic_log *log);
void screenshots_jpeg_collect(struct z72_diagnostic_log *log);
void screenshots_notice(enum shot_result result);
#endif
