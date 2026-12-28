/* SPDX-License-Identifier: MIT */
#include "disp.h"
#include "extension_settings.h"

typedef z72_u32 u32;
enum { OLD_PAGE_EV=1u<<16, FOLLOW=Z72_LCD_GRID_FOLLOW<<Z72_LCD_GRID_SHIFT,
       OPTIONS=DISP_FOCAL|DISP_EV|Z72_LCD_BATTERY|Z72_LCD_LEVEL_MASK|Z72_LCD_WAVEFORM };
static u32 settings[DISP_TARGETS][DISP_WORDS],legacy;

static int boolean(u32 value) { return value<=1; }
static int level(u32 value) { return value<=2; }
static int lcd_page(u32 page) { return page<DISP_CHOICES; }
static int live_page(u32 page) { return page<DISP_LIVE_PAGES; }

void disp_load_defaults(void)
{
    /* Read-only migration. The display profile becomes the sole writer. */
    static struct extension_settings_file focal=Z72_EXTENSION_SETTINGS("FOCALDEV",0x31434f46u,boolean);
    static struct extension_settings_file battery=Z72_EXTENSION_SETTINGS("BATTDEV",0x31544142u,boolean);
    static struct extension_settings_file graph=Z72_EXTENSION_SETTINGS("EXPOSURE",0x31505845u,boolean);
    static struct extension_settings_file horizon=Z72_EXTENSION_SETTINGS("HORIZON",0x31525a48u,level);
    disp_restore_ev();
    legacy=extension_settings_select(&focal)==0 ? 0 : DISP_FOCAL;
    if (extension_settings_select(&battery)==1) legacy|=Z72_LCD_BATTERY;
    if (extension_settings_select(&graph)==1) legacy|=Z72_LCD_WAVEFORM;
    int style=extension_settings_select(&horizon);
    if (style>0) legacy|=(u32)style<<Z72_LCD_LEVEL_SHIFT;
}

u32 disp_default_layout(enum disp_target target,u32 page)
{
    const u32 exposure=DISP_SHUTTER|DISP_APERTURE|DISP_ISO;
    const u32 defaults[]={DISP_INFO_MASK|FOLLOW,exposure,exposure|DISP_MODE|DISP_HORIZON|DISP_HISTOGRAM,
                          DISP_INFO_MASK|DISP_HISTOGRAM|DISP_HIGHLIGHTS,0};
    u32 value=defaults[page];
    if (disp_mode_for(target)==DISP_MOVIE) value=(value&~DISP_HIGHLIGHTS)|(page==4 ? 0 : DISP_AUDIO);
    return value;
}

static int validate(const u32 *words,u32 count,int lcd,int movie)
{
    if (count!=DISP_WORDS && count!=5 && !(lcd && count==1)) return 0;
    u32 pages=15u|(lcd ? DISP_INFO_PAGE : 0u)|(count==DISP_WORDS ? DISP_FIFTH : 0u);
    if (!(words[0]&pages) || (words[0]&~(pages|DISP_MASTER))) return 0;
    u32 allowed=(DISP_HIGHLIGHTS-1u)|(movie ? DISP_AUDIO : DISP_HIGHLIGHTS);
    for (u32 i=1;i<count;++i) {
        u32 word=words[i];
        if (count==DISP_WORDS) {
            if (word&~(i==DISP_NATIVE ? OPTIONS : allowed|OPTIONS)) return 0;
            if ((word&Z72_LCD_LEVEL_MASK)==Z72_LCD_LEVEL_MASK) return 0;
        } else if (word&~(allowed|((word&OLD_PAGE_EV) ? OLD_PAGE_EV|DISP_EV : 0u))) return 0;
        if (z72_lcd_grid_style(word)>Z72_LCD_GRID_SIX) return 0;
    }
    return 1;
}

static int valid(const u32 *w,u32 n) { return validate(w,n,1,0); }
static int valid_evf(const u32 *w,u32 n) { return validate(w,n,0,0); }
static int valid_movie(const u32 *w,u32 n) { return validate(w,n,0,1); }

/* The camera's own screens, until Custom pages is switched on. */
static void default_words(enum disp_target target,u32 words[DISP_WORDS])
{
    words[0]=15u|DISP_FIFTH;
    for (u32 i=0;i<DISP_LIVE_PAGES;++i) words[i+1]=disp_default_layout(target,i);
    words[DISP_NATIVE]=DISP_FOCAL;
}

/* Up to v0.45.0-fork.6 the fork had no Custom pages switch: a record with
 * these pages meant the camera's own screens. */
static int fork_stock(enum disp_target target,const u32 *words)
{
    const u32 pages[]={DISP_INFO_MASK|FOLLOW,15u,DISP_INFO_MASK|FOLLOW|DISP_HISTOGRAM,DISP_INFO_MASK|FOLLOW|DISP_HORIZON};
    if (words[0]!=(15u|DISP_MASTER|(target==DISP_LCD ? DISP_INFO_PAGE : 0u))) return 0;
    for (u32 i=0;i<4;++i) if (words[i+1]!=pages[i]) return 0;
    return 1;
}

static struct {
    struct extension_settings_file layout,page;
    extension_record_valid validate;
} files[DISP_TARGETS]={
    [DISP_LCD]={Z72_EXTENSION_SETTINGS("DISPDEV",0x31505344u,0),
                Z72_EXTENSION_SETTINGS("DISPPAGE",0x31475044u,lcd_page),valid},
    [DISP_EVF]={Z72_EXTENSION_SETTINGS("EVFDISP",0x31445645u,0),
                Z72_EXTENSION_SETTINGS("EVFPAGE",0x31505645u,live_page),valid_evf},
    [DISP_MOVIE_LCD]={Z72_EXTENSION_SETTINGS("VDISP",0x31534456u,0),
                      Z72_EXTENSION_SETTINGS("VDPAGE",0x31475056u,live_page),valid_movie},
    [DISP_MOVIE_EVF]={Z72_EXTENSION_SETTINGS("VEVFDISP",0x31445656u,0),
                      Z72_EXTENSION_SETTINGS("VEVFPAGE",0x31505656u,live_page),valid_movie}
};

/* Photo LCD stored the information app as 4. Keep that on-disk value. */
static int page_number(enum disp_target target,int page)
{
    return target==DISP_LCD && page>=4 ? 9-page : page;
}

static void publish(enum disp_target target,const u32 *words)
{
    for (int i=DISP_WORDS-1;i>=0;--i)
        __atomic_store_n(&settings[target][i],words[i],__ATOMIC_RELEASE);
}

int disp_load(enum disp_target target)
{
    u32 words[DISP_WORDS];
    default_words(target,words);
    u32 count=extension_settings_load_record(&files[target].layout,words,DISP_WORDS,files[target].validate);
    if (count==5 && fork_stock(target,words)) default_words(target,words);
    if (count!=DISP_WORDS) {
        u32 options=legacy|(disp_exposure_enabled(target) ? DISP_EV : 0u);
        if (target&1u) options&=~Z72_LCD_BATTERY;
        words[DISP_NATIVE]=options;
        /* Old four-page profiles keep their original cycle. Display 5
         * starts disabled until explicitly included by the photographer. */
        for (u32 i=1;i<=4;++i) {
            if (!(words[i]&OLD_PAGE_EV) && (words[i]&15u)) words[i]|=options&DISP_EV;
            words[i]&=~OLD_PAGE_EV;
            if (!(options&DISP_FOCAL)) words[i]&=~DISP_FOCAL;
            words[i]|=options&(Z72_LCD_BATTERY|Z72_LCD_LEVEL_MASK|Z72_LCD_WAVEFORM);
        }
    }
    u32 requested=0;
    for (u32 i=1;i<DISP_WORDS;++i) requested|=words[i];
    if (!z72_lcd_prepare_options(requested))
        for (u32 i=1;i<DISP_WORDS;++i) words[i]&=~(Z72_LCD_LEVEL_MASK|Z72_LCD_WAVEFORM);
    publish(target,words);
    return page_number(target,extension_settings_select(&files[target].page));
}

int disp_save_page(enum disp_target target,u32 page)
{
    return page<disp_choices(target) && extension_settings_save(&files[target].page,page_number(target,page));
}

u32 disp_settings(enum disp_target target)
{
    return __atomic_load_n(&settings[target][0],__ATOMIC_ACQUIRE);
}

u32 disp_components(enum disp_target target,u32 page)
{
    return page<DISP_LIVE_PAGES ? __atomic_load_n(&settings[target][1+page],__ATOMIC_ACQUIRE) : 0;
}

u32 disp_native_options(enum disp_target target)
{
    return __atomic_load_n(&settings[target][DISP_NATIVE],__ATOMIC_ACQUIRE);
}

int disp_save_layout(enum disp_target target,const u32 *words)
{
    u32 requested=0,changed=0;
    for (u32 i=0;i<DISP_WORDS;++i) {
        changed|=settings[target][i]^words[i];
        if (i) requested|=words[i];
    }
    if (!changed) return 1;
    if (!z72_lcd_prepare_options(requested) ||
        !extension_settings_save_record(&files[target].layout,words,DISP_WORDS,files[target].validate)) return 0;
    publish(target,words);
    disp_settings_changed(target);
    return 1;
}

u32 disp_customized(enum disp_mode mode)
{
    for (enum disp_target t=2*mode;t<2*mode+2;++t) {
        u32 words[DISP_WORDS];
        default_words(t,words);
        for (u32 i=0;i<DISP_WORDS;++i)
            if (__atomic_load_n(&settings[t][i],__ATOMIC_ACQUIRE)!=words[i]) return 1;
    }
    return 0;
}

/* Nikon's Reset custom settings: both displays of a mode. */
_Static_assert(2*DISP_WORDS<=Z72_RESET_WORDS,"reset snapshot must hold both displays");
static int reset(enum disp_mode mode,enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    int saved=1;
    for (u32 i=0;i<2;++i) {
        enum disp_target t=2*mode+i;
        u32 *kept=state+i*DISP_WORDS,words[DISP_WORDS];
        if (phase==Z72_RESET_SNAPSHOT) {
            for (u32 j=0;j<DISP_WORDS;++j) kept[j]=__atomic_load_n(&settings[t][j],__ATOMIC_ACQUIRE);
            continue;
        }
        default_words(t,words);
        if (!disp_save_layout(t,phase==Z72_RESET_RESTORE ? kept : words)) saved=0;
    }
    return saved;
}
int disp_reset_photo(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS]) { return reset(DISP_PHOTO,phase,state); }
int disp_reset_movie(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS]) { return reset(DISP_MOVIE,phase,state); }
