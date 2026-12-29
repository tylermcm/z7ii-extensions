/* SPDX-License-Identifier: MIT */
#ifndef Z72_LCD_HOLD_H
#define Z72_LCD_HOLD_H

#include "display_state.h"

/* LCDHOLD.CFG bits 0 and 1 retain their original meanings. */
enum { LCD_PLAYBACK, LCD_MENUS, EVF_KEEP_ON, LCD_OPTIONS };
enum { LCD_HOLD_MASK=(1u<<LCD_PLAYBACK)|(1u<<LCD_MENUS), EVF_HOLD_MASK=1u<<EVF_KEEP_ON };
enum { LCD_AUTOMATIC=0, LCD_VIEWFINDER_ONLY=1, LCD_MONITOR_ONLY=2, LCD_IMAGE_REVIEW=1 };

/* The menu takes precedence when opened over playback. The i menu runs
 * in the live-view app and never owns the full menu task. */
static inline unsigned lcd_hold_mode(unsigned flags,unsigned mode,unsigned configured,unsigned output,
                                    unsigned menu,unsigned playback,unsigned source)
{
    if (mode!=LCD_AUTOMATIC || configured!=LCD_AUTOMATIC || output!=Z72_LCD_OUTPUT) return mode;
    if (menu>=1 && menu<=3) return flags&(1u<<LCD_MENUS) ? LCD_MONITOR_ONLY : mode;
    if (playback>=1 && playback<=3 && source!=LCD_IMAGE_REVIEW && (flags&(1u<<LCD_PLAYBACK)))
        return LCD_MONITOR_ONLY;
    return mode;
}

unsigned lcd_hold_settings(void);
void lcd_hold_restore(void);
void lcd_hold_install_saved(void);
int lcd_hold_save(unsigned option,unsigned value);

#endif
