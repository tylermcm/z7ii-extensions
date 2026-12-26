/* SPDX-License-Identifier: MIT */
#include "disp.h"
#include "lcd_presets.h"
#include "extension_settings.h"

typedef z72_u32 u32;
enum { WORDS=1+DISP_LIVE_PAGES, FOLLOW=Z72_LCD_GRID_FOLLOW<<Z72_LCD_GRID_SHIFT };
/* Displays 1-4 default to the camera's four live-view screens (indicators on,
 * simplified, histogram, virtual horizon) on both outputs, monitor Display 5 to
 * the information display, all in the DISP cycle. Words that still equal these
 * are drawn by Nikon. */
static const u32 defaults[DISP_TARGETS][WORDS]={
    [DISP_LCD]={DISP_MASTER|DISP_INFO_PAGE|15u,DISP_INFO_MASK|FOLLOW,DISP_BASIC,
                DISP_INFO_MASK|FOLLOW|DISP_HISTOGRAM,DISP_INFO_MASK|FOLLOW|DISP_HORIZON},
    [DISP_EVF]={DISP_MASTER|15u,DISP_INFO_MASK|FOLLOW,DISP_BASIC,
                DISP_INFO_MASK|FOLLOW|DISP_HISTOGRAM,DISP_INFO_MASK|FOLLOW|DISP_HORIZON}
};
_Static_assert(WORDS<=Z72_RESET_WORDS,"reset snapshot must hold every Display");
static u32 settings[DISP_TARGETS][WORDS];

static int lcd_page(u32 page) { return page<DISP_CHOICES; }
static int evf_page(u32 page) { return page<DISP_LIVE_PAGES; }

static int valid(const u32 *words,u32 count)
{
    /* R2 stored only the LCD page and master switches. */
    if ((count!=1 && count!=WORDS) || words[0]>=64 || !(words[0]&DISP_PAGES_MASK)) return 0;
    for (u32 i=1;i<count;++i)
        if (words[i]>=1u<<14 || z72_lcd_grid_style(words[i])>Z72_LCD_GRID_SIX) return 0;
    return 1;
}

static int valid_evf(const u32 *words,u32 count)
{
    return count==WORDS && !(words[0]&DISP_INFO_PAGE) && valid(words,count);
}

static struct {
    struct extension_settings_file layout,page;
    extension_record_valid validate;
} files[DISP_TARGETS]={
    [DISP_LCD]={Z72_EXTENSION_SETTINGS("DISPDEV",0x31505344u,0),
                Z72_EXTENSION_SETTINGS("DISPPAGE",0x31475044u,lcd_page),valid},
    [DISP_EVF]={Z72_EXTENSION_SETTINGS("EVFDISP",0x31445645u,0),
                Z72_EXTENSION_SETTINGS("EVFPAGE",0x31505645u,evf_page),valid_evf}
};

/* Records from before the two groups held one switch per information item:
 * any of them on shows its group, so a page equals its default again. */
static u32 whole_groups(u32 word)
{
    if (word&DISP_BASIC) word|=DISP_BASIC;
    if (word&DISP_DETAILED) word|=DISP_DETAILED;
    return word;
}

int disp_load(enum disp_target target)
{
    u32 words[WORDS];
    const u32 count=extension_settings_load_record(&files[target].layout,words,WORDS,files[target].validate);
    /* A record saved with the old master switch off meant the camera's own
     * screens; one with it on keeps its four pages as Display 1-4. */
    if (!count || !(words[0]&DISP_MASTER)) {
        for (u32 i=0;i<WORDS;++i) words[i]=defaults[target][i];
    } else if (count==1) {
        /* R2 has no page words: its implicit presets precede the new native
         * defaults. Preserve those pages when upgrading the record on edit. */
        static const u32 legacy[]={DISP_INFO_MASK|FOLLOW,DISP_BASIC,FOLLOW|DISP_HORIZON,
                                   DISP_INFO_MASK|DISP_HISTOGRAM|DISP_HIGHLIGHTS};
        for (u32 i=1;i<WORDS;++i) words[i]=legacy[i-1];
    }
    for (u32 i=0;i<WORDS;++i)
        __atomic_store_n(&settings[target][i],i ? whole_groups(words[i]) : words[i],__ATOMIC_RELEASE);
    return extension_settings_select(&files[target].page);
}

int disp_save_page(enum disp_target target,u32 page)
{
    return page<disp_choices(target) && extension_settings_save(&files[target].page,page);
}

u32 disp_settings(enum disp_target target)
{
    return __atomic_load_n(&settings[target][0],__ATOMIC_ACQUIRE);
}

u32 disp_components(enum disp_target target,u32 page)
{
    return page<DISP_LIVE_PAGES ? __atomic_load_n(&settings[target][1+page],__ATOMIC_ACQUIRE) : 0;
}

/* Menu edits are serialized by the camera UI. Publish only after verified save. */
static int save(enum disp_target target,u32 index,u32 value)
{
    u32 *current=settings[target];
    if (current[index]==value) return 1;
    u32 next[WORDS];
    for (u32 i=0;i<WORDS;++i) next[i]=current[i];
    next[index]=value;
    if (!extension_settings_save_record(&files[target].layout,next,WORDS,files[target].validate)) return 0;
    __atomic_store_n(&current[index],value,__ATOMIC_RELEASE);
    disp_settings_changed();
    return 1;
}

int disp_save_flags(enum disp_target target,u32 value) { return save(target,0,value); }
int disp_save_components(enum disp_target target,u32 page,u32 value)
{
    return page<DISP_LIVE_PAGES && save(target,1+page,value);
}
/* Nikon's Reset custom settings resets every Display (no per-page reset row). */
static int reset(enum disp_target target,enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    u32 *current=settings[target];
    if (phase==Z72_RESET_SNAPSHOT) {
        for (u32 i=0;i<WORDS;++i) state[i]=__atomic_load_n(&current[i],__ATOMIC_ACQUIRE);
        return 1;
    }
    const u32 *next=phase==Z72_RESET_RESTORE ? state : defaults[target];
    if (phase==Z72_RESET_APPLY && !disp_customized(target)) return 1;
    if (!extension_settings_save_record(&files[target].layout,next,WORDS,files[target].validate)) return 0;
    for (u32 i=0;i<WORDS;++i) __atomic_store_n(&current[i],next[i],__ATOMIC_RELEASE);
    disp_settings_changed();
    return 1;
}

int disp_reset_monitor(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS]) { return reset(DISP_LCD,phase,state); }
int disp_reset_viewfinder(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS]) { return reset(DISP_EVF,phase,state); }

u32 disp_stock(enum disp_target target,u32 page)
{
    return page<DISP_LIVE_PAGES && disp_components(target,page)==defaults[target][1+page];
}

u32 disp_customized(enum disp_target target)
{
    for (u32 i=0;i<WORDS;++i)
        if (__atomic_load_n(&settings[target][i],__ATOMIC_ACQUIRE)!=defaults[target][i]) return 1;
    return 0;
}
