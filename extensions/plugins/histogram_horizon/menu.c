/* SPDX-License-Identifier: MIT */
#include "histogram.h"
#include "extension_settings.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { TITLE, HISTOGRAM, WAVEFORM, LABEL_COUNT };
enum { FIRST_ROW=0x3750u };

static struct setup_switch_menu choice;
static u32 first_label,mode;
static z72_open_setup_choice open_choice;

static int valid(u32 value) { return value<=EXPOSURE_WAVEFORM; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("EXPOSURE",0x31505845u,valid);

static const unsigned short *const labels[][LABEL_COUNT]={
    {u"Exposure graph",u"Histogram",u"Waveform"},
    {u"曝光图表",u"直方图",u"波形图"},
    {u"曝光圖表",u"直方圖",u"波形圖"},
};

static const unsigned short *label(u32 language,u32 offset) { return labels[language][offset]; }

u32 histogram_mode(void) { return __atomic_load_n(&mode,__ATOMIC_ACQUIRE); }

void histogram_load_settings(void)
{
    if (extension_settings_select(&config)==EXPOSURE_WAVEFORM && waveform_install())
        __atomic_store_n(&mode,EXPOSURE_WAVEFORM,__ATOMIC_RELEASE);
}

static u32 status(void) { return 0xd7u; }

int histogram_reset_custom(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=histogram_mode(); return 1; }
    const u32 next=phase==Z72_RESET_RESTORE ? state[0] : EXPOSURE_HISTOGRAM;
    if (phase==Z72_RESET_APPLY && histogram_mode()==next) return 1;
    if (!extension_settings_save(&config,next)) return 0;
    __atomic_store_n(&mode,next,__ATOMIC_RELEASE);
    return 1;
}

static void init(const u32 *page)
{
    setup_switch_page_init(page,first_label,FIRST_ROW+histogram_mode());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_choice(choice.header,choice.callbacks);
}

static u32 save(u32 value)
{
    if (value==histogram_mode()) return 0;
    if ((value==EXPOSURE_WAVEFORM && !waveform_install()) || !extension_settings_save(&config,value))
        return 1;
    __atomic_store_n(&mode,value,__ATOMIC_RELEASE);
    return 0;
}

static u32 pick_histogram(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save(EXPOSURE_HISTOGRAM);
}

static u32 pick_waveform(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save(EXPOSURE_WAVEFORM);
}

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    const z72_menu_callback actions[]={pick_histogram,pick_waveform};
    first_label=text;
    open_choice=opener;
    setup_switch_prepare(&choice,FIRST_ROW,actions,init);
    choice.title[0]=text;
    choice.title[1]=1;
    choice.rows[0][0]=text+HISTOGRAM;
    choice.rows[1][0]=text+WAVEFORM;
    return (struct z72_menu_page){choice.header,choice.callbacks};
}

const struct z72_feature_setup histogram_menu={
    .group=Z72_SETUP_GROUP,.label_count=LABEL_COUNT,.label=label,
    .open=open,.value=status,.bind_page=bind_page,
};
