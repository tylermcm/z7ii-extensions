/* SPDX-License-Identifier: MIT */
#include "horizon.h"
#include "extension_settings.h"
#include "features.h"
#include "menu_font.h"
#include "setup_switch.h"
#include "title_glyphs.h"

typedef z72_u32 u32;
enum { TITLE, TYPE_A, TYPE_B, TYPE_C, LABEL_COUNT };
enum { CHOICES=3, FIRST_ROW=0x2fe4u, STATUS_SLOT=299u };
static struct {
    u32 header[6],title[24],rows[CHOICES][7],maps[CHOICES];
    u32 events[CHOICES][ROTATION_EVENTS][4],callbacks[5];
} choice;
static u32 first_label;
static z72_open_setup_choice open_choice;
static const struct z72_feature_setup setup;

static int valid(u32 value) { return value<=HORIZON_TYPE_A; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("HORIZON",0x31525a48u,valid);

static void restore(void)
{
    int value=extension_settings_select(&config);
    horizon_set_style(value>HORIZON_TYPE_C && horizon_install() ? (u32)value : HORIZON_TYPE_C);
}

static u32 selected_row(void)
{
    u32 style=horizon_style();
    if (style==HORIZON_TYPE_A) return 0;
    return style==HORIZON_TYPE_B ? 1u : 2u;
}

static u32 changed(void) { return horizon_style()!=HORIZON_TYPE_C; }

/* Reset custom settings: the camera's own horizon. The Custom list repaints
 * its value and code from the predicates when it is shown again. */
static int reset(enum z72_reset_phase phase,u32 state[Z72_RESET_WORDS])
{
    if (phase==Z72_RESET_COMMIT) return 1;
    if (phase==Z72_RESET_SNAPSHOT) { state[0]=horizon_style(); return 1; }
    const u32 next=phase==Z72_RESET_RESTORE ? state[0] : HORIZON_TYPE_C;
    if (phase==Z72_RESET_APPLY && horizon_style()==next) return 1;
    if (!extension_settings_save(&config,next)) return 0;
    horizon_set_style(next);
    return 1;
}

static u32 status(void) { return 0xd7u; }

static u32 status_text_slot(void)
{
    static const char *const letters[]={"A","B","C"};
    if (!Z72_SWITCH_WORD(0xb20287b8u+12u*STATUS_SLOT)) return 0;
    Z72_SWITCH_CALL(0x10636a07u,void,const char *,u32,u32)(letters[selected_row()],STATUS_SLOT,2);
    return STATUS_SLOT;
}

static void init(const u32 *page)
{
    setup_switch_page_init(page,first_label,FIRST_ROW+selected_row());
}

static u32 open(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return open_choice(choice.header,choice.callbacks);
}

static u32 save(u32 value)
{
    if (value==horizon_style()) return 0;
    if ((value!=HORIZON_TYPE_C && !horizon_install()) || !extension_settings_save(&config,value))
        return 1;
    horizon_set_style(value);
    z72_setup_menu_refresh_status(&setup);
    return 0;
}

static u32 pick_a(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save(HORIZON_TYPE_A);
}

static u32 pick_b(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save(HORIZON_TYPE_B);
}

static u32 pick_c(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return save(HORIZON_TYPE_C);
}

static struct z72_menu_page bind_page(u32 text,z72_open_setup_choice opener)
{
    const z72_u32 *stock=(const z72_u32 *)0xb18545fcu;
    const z72_u32 *events=(const z72_u32 *)Z72_SWITCH_WORD(stock[4]);
    const z72_menu_callback actions[]={pick_a,pick_b,pick_c};
    void (*copy)(void *,const void *,u32)=Z72_SWITCH_CALL(0x10360facu,void,void *,const void *,u32);
    first_label=text;
    open_choice=opener;
    copy(choice.header,stock,sizeof(choice.header));
    copy(choice.title,(const void *)stock[2],sizeof(choice.title));
    copy(choice.callbacks,(const void *)0x10969c14u,sizeof(choice.callbacks));
    choice.title[0]=text;
    choice.title[1]=1;
    choice.header[1]=0x1187c510u; /* Native three-row layout. */
    choice.header[2]=(u32)choice.title;
    choice.header[3]=(u32)choice.rows;
    choice.header[4]=(u32)choice.maps;
    choice.header[5]=(CHOICES<<16)|CHOICES;
    choice.callbacks[0]=(u32)init;
    for (u32 row=0;row<CHOICES;++row) {
        u32 *item=choice.rows[row];
        copy(item,(const void *)stock[3],sizeof(choice.rows[row]));
        item[0]=text+TYPE_A+row;
        item[1]=item[2]=0xffff;
        item[6]=FIRST_ROW+row;
        choice.maps[row]=(u32)choice.events[row];
        copy(choice.events[row],events,sizeof(choice.events[row]));
        for (u32 i=0;i<ROTATION_EVENTS;++i) {
            u32 *entry=choice.events[row][i];
            if (entry[0]==0x257 || entry[0]==0x25c || entry[0]==0x27d)
                entry[1]=(u32)actions[row];
            if (entry[0]==0x252 || entry[0]==0x27f) {
                entry[1]=entry[2]=0;
                entry[3]=0x430;
            }
        }
    }
    return (struct z72_menu_page){choice.header,choice.callbacks};
}

static const unsigned short *label(u32 language,u32 offset)
{
    /* Nikon's Z8/Z9 name. Type A is the Z8 look, Type C the camera's own. */
    static const unsigned short *const title[]={u"Virtual horizon type",u"水平仪类型",u"水平儀類型"};
    static const unsigned short *const labels[]={u"Type A",u"Type B",u"Type C"};
    return offset==TITLE ? title[language] : labels[offset-TYPE_A];
}

static const unsigned short font_labels[]={TITLE};
static const struct z72_menu_font font={title_glyphs,sizeof(title_glyphs)/sizeof(*title_glyphs),font_labels,1};

static const struct z72_feature_setup setup={
    .group=Z72_SETUP_GROUP,.label_count=LABEL_COUNT,.label=label,.menu_font=&font,
    .open=open,.value=status,.bind_page=bind_page,.value_text_slot=status_text_slot,.changed=changed,
};

__attribute__((visibility("hidden"))) const struct z72_feature z72_new_horizon={
    .setup=&setup,.load_settings=restore,.reset_custom=reset,
};
