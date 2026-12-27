/* SPDX-License-Identifier: MIT */
#include "disp.h"
#include "lcd_presets.h"
#include "extension_settings.h"

typedef z72_u32 u32;
enum { WORDS=1+DISP_LIVE_PAGES, FOLLOW=Z72_LCD_GRID_FOLLOW<<Z72_LCD_GRID_SHIFT };
static const u32 defaults[DISP_LIVE_PAGES]={DISP_INFO_MASK|FOLLOW,DISP_BASIC,FOLLOW|DISP_HORIZON,
                                             DISP_INFO_MASK|DISP_HISTOGRAM|DISP_HIGHLIGHTS};
_Static_assert(WORDS<=Z72_RESET_WORDS,"reset snapshot must hold every page");
static u32 settings[DISP_TARGETS][WORDS];
/* Keep the native viewfinder cycle until explicitly enabled. */
static u32 default_flags(enum disp_target target) { return 15u | (target==DISP_LCD ? DISP_MASTER : 0u); }
static u32 default_word(enum disp_target target,u32 index) { return index ? defaults[index-1] : default_flags(target); }

static int lcd_page(u32 page) { return page<DISP_CHOICES; }
static int evf_page(u32 page) { return page<DISP_LIVE_PAGES; }

static int valid(const u32 *words,u32 count)
{
    /* R2 stored only the LCD page and master switches. */
    if ((count!=1 && count!=WORDS) || words[0]>=64 || !(words[0]&DISP_PAGES_MASK)) return 0;
    for (u32 i=1;i<count;++i)
        if (words[i]>=1u<<14 || z72_lcd_grid_style(words[i])>Z72_LCD_GRID_FOLLOW) return 0;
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

int disp_load(enum disp_target target)
{
    u32 words[WORDS];
    for (u32 i=0;i<WORDS;++i) words[i]=default_word(target,i);
    extension_settings_load_record(&files[target].layout,words,WORDS,files[target].validate);
    for (u32 i=0;i<WORDS;++i) __atomic_store_n(&settings[target][i],words[i],__ATOMIC_RELEASE);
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
int disp_reset_components(enum disp_target target,u32 page)
{
    return page<DISP_LIVE_PAGES && save(target,1+page,defaults[page]);
}

/* Nikon's Reset custom settings returns every page and switch of one output to its default. */
static int reset(enum disp_target target,enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    u32 *current=settings[target];
    if (phase==Z72_RESET_SNAPSHOT) {
        for (u32 i=0;i<WORDS;++i) state[i]=__atomic_load_n(&current[i],__ATOMIC_ACQUIRE);
        return 1;
    }
    if (phase==Z72_RESET_APPLY && !disp_customized(target)) return 1;
    u32 next[WORDS];
    for (u32 i=0;i<WORDS;++i) next[i]=phase==Z72_RESET_RESTORE ? state[i] : default_word(target,i);
    if (!extension_settings_save_record(&files[target].layout,next,WORDS,files[target].validate)) return 0;
    for (u32 i=0;i<WORDS;++i) __atomic_store_n(&current[i],next[i],__ATOMIC_RELEASE);
    disp_settings_changed();
    return 1;
}

int disp_reset_monitor(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS]) { return reset(DISP_LCD,phase,state); }
int disp_reset_viewfinder(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS]) { return reset(DISP_EVF,phase,state); }

u32 disp_customized(enum disp_target target)
{
    for (u32 i=0;i<WORDS;++i)
        if (__atomic_load_n(&settings[target][i],__ATOMIC_ACQUIRE)!=default_word(target,i)) return 1;
    return 0;
}
