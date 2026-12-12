/* SPDX-License-Identifier: MIT */
#include "disp.h"
#include "lcd_presets.h"
#include "extension_settings.h"

typedef z72_u32 u32;
enum { WORDS=1+DISP_LIVE_PAGES, FOLLOW=Z72_LCD_GRID_FOLLOW<<Z72_LCD_GRID_SHIFT };
/* Displays 1-4 default to the camera's four live-view screens (indicators on,
 * simplified, histogram, virtual horizon), Display 5 to the information display,
 * all in the DISP cycle. Words that still equal these are drawn by Nikon. */
static const u32 defaults[WORDS]={DISP_MASTER|DISP_INFO_PAGE|15u,DISP_DETAILS|FOLLOW,7,
                                  DISP_DETAILS|FOLLOW|DISP_HISTOGRAM,DISP_DETAILS|FOLLOW|DISP_HORIZON};
_Static_assert(WORDS<=Z72_RESET_WORDS,"reset snapshot must hold every Display");
static u32 settings[WORDS];
static struct extension_settings_file file=Z72_EXTENSION_SETTINGS("DISPDEV",0x31505344u,0);
static int valid_page(u32 page) { return page<DISP_CHOICES; }
static struct extension_settings_file page_file=Z72_EXTENSION_SETTINGS("DISPPAGE",0x31475044u,valid_page);

static int valid(const u32 *words,u32 count)
{
    /* R2 stored only the page and master switches. */
    if ((count!=1 && count!=WORDS) || words[0]>=64 || !(words[0]&DISP_PAGES_MASK)) return 0;
    for (u32 i=1;i<count;++i)
        if (words[i]>=1u<<14 || z72_lcd_grid_style(words[i])>Z72_LCD_GRID_SIX) return 0;
    return 1;
}

int disp_load(void)
{
    u32 words[WORDS];
    for (u32 i=0;i<WORDS;++i) words[i]=defaults[i];
    const u32 count=extension_settings_load_record(&file,words,WORDS,valid);
    /* A record saved with the old master switch off meant the camera's own
     * screens; one with it on keeps its four pages as Display 1-4. */
    if (!count || !(words[0]&DISP_MASTER)) {
        for (u32 i=0;i<WORDS;++i) words[i]=defaults[i];
    } else if (count==1) {
        /* R2 has no page words: its implicit presets precede the new native
         * defaults. Preserve those pages when upgrading the record on edit. */
        static const u32 legacy[]={1535u,7u,5376u,10495u};
        for (u32 i=1;i<WORDS;++i) words[i]=legacy[i-1];
    }
    for (u32 i=0;i<WORDS;++i) __atomic_store_n(&settings[i],words[i],__ATOMIC_RELEASE);
    return extension_settings_select(&page_file);
}

int disp_save_page(u32 page) { return extension_settings_save(&page_file,page); }

u32 disp_settings(void) { return __atomic_load_n(&settings[0],__ATOMIC_ACQUIRE); }
u32 disp_components(u32 page) { return __atomic_load_n(&settings[1+page],__ATOMIC_ACQUIRE); }

/* Menu edits are serialized by the camera UI. Publish only after verified save. */
static int save(u32 index,u32 value)
{
    if (settings[index]==value) return 1;
    u32 next[WORDS];
    for (u32 i=0;i<WORDS;++i) next[i]=settings[i];
    next[index]=value;
    if (!extension_settings_save_record(&file,next,WORDS,valid)) return 0;
    __atomic_store_n(&settings[index],value,__ATOMIC_RELEASE);
    disp_settings_changed();
    return 1;
}

int disp_save_flags(u32 value) { return save(0,value); }
int disp_save_components(u32 page,u32 value) { return save(1+page,value); }
/* Nikon's Reset custom settings resets every Display (no per-page reset row). */
int disp_reset_custom(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    if (phase==Z72_RESET_SNAPSHOT) {
        for (u32 i=0;i<WORDS;++i) state[i]=__atomic_load_n(&settings[i],__ATOMIC_ACQUIRE);
        return 1;
    }
    const u32 *next=phase==Z72_RESET_RESTORE ? state : defaults;
    if (phase==Z72_RESET_APPLY && !disp_customized()) return 1;
    if (!extension_settings_save_record(&file,next,WORDS,valid)) return 0;
    for (u32 i=0;i<WORDS;++i) __atomic_store_n(&settings[i],next[i],__ATOMIC_RELEASE);
    disp_settings_changed();
    return 1;
}

u32 disp_stock(u32 page)
{
    return page<DISP_LIVE_PAGES && disp_components(page)==defaults[1+page];
}

u32 disp_customized(void)
{
    for (u32 i=0;i<WORDS;++i)
        if (__atomic_load_n(&settings[i],__ATOMIC_ACQUIRE)!=defaults[i]) return 1;
    return 0;
}
