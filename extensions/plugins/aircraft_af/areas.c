/* SPDX-License-Identifier: MIT */
#include "aircraft_af.h"
#include "photo_af.h"
#include "extension_settings.h"
#include "../custom_wide_af/subject.h"
#include "display_state.h"
#include "menu_font.h"
#include "glyphs.h"
#include "icons.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
enum { AIRCRAFT_AUTO=1, AIRCRAFT_WIDE=2 }; /* Keep 1 for earlier AIRDEV.CFG files. */
static u32 saved,pending,active;
static int changing;

static int valid(u32 value) { return value<=AIRCRAFT_WIDE; }
static struct extension_settings_file file=Z72_EXTENSION_SETTINGS("AIRDEV",0x31524941u,valid);

static int restore(const u32 *words,u32 count)
{
    (void)count;
    if (changing) return 0;
    if (active) z72_subject_af_set(&aircraft_detector,0);
    active=0;
    pending=saved=words[0];
    return 1;
}

static const u32 defaults[]={0};
static const struct extension_settings_profile profiles[]={
    {.file=&file,.defaults=defaults,.count=1,.restore=restore,.user_slot_selection_mask=~0u},
    {0},
};

static int remember(u32 value)
{
    if (saved!=value && !extension_settings_save(&file,value)) return 0;
    saved=value;
    return 1;
}

static u32 property(u32 id) { return CALL(0x1063c7d5u,u32,u32)(id); }
static int set_property(u32 id,u32 value)
{
    if (property(id)!=value) CALL(0x1063c7e1u,void,u32,u32)(id,value);
    return property(id)==value;
}

static int available(void)
{
    return !Z72_DISPLAY_WORD(0xb25519b8u) && z72_subject_af_focus_supported(property(Z72_SUBJECT_AF_FOCUS));
}

static u32 native_area(u32 mode) { return mode==AIRCRAFT_WIDE ? Z72_SUBJECT_AF_WIDE : Z72_SUBJECT_AF_AUTO; }
static u32 subject_property(u32 area)
{
    return area==Z72_SUBJECT_AF_WIDE ? Z72_SUBJECT_AF_WIDE_SUBJECT : Z72_SUBJECT_AF_AUTO_SUBJECT;
}

static int matches(u32 mode)
{
    u32 area=native_area(mode);
    return available() && property(Z72_SUBJECT_AF_AREA)==area && property(subject_property(area))==Z72_SUBJECT_AF_BACKING;
}

static int select_aircraft(u32 mode)
{
    if (changing || !available() || !z72_subject_af_prepare()) return 0;
    u32 area=native_area(mode),prop=subject_property(area);
    u32 old_area=property(Z72_SUBJECT_AF_AREA),old_subject=property(prop);
    changing=1;
    int ok=set_property(Z72_SUBJECT_AF_AREA,area) && set_property(prop,Z72_SUBJECT_AF_BACKING) && remember(mode);
    if (ok) {
        pending=0;
        active=mode;
        z72_subject_af_set(&aircraft_detector,area);
    } else {
        set_property(prop,old_subject);
        set_property(Z72_SUBJECT_AF_AREA,old_area);
    }
    changing=0;
    return ok;
}

static int leave(void)
{
    if (changing || !remember(0)) return 0;
    if (active) z72_subject_af_set(&aircraft_detector,0);
    active=pending=0;
    return 1;
}

static void update(void)
{
    if (changing) return;
    int movie=(active || pending) && z72_photo_af_suspended();
    if (active && (movie || !matches(active))) {
        z72_subject_af_set(&aircraft_detector,0);
        if (movie) pending=active;
        active=0;
        if (!movie) remember(0);
    }
    if (!pending || movie || !z72_photo_af_live_ready() ||
        !matches(pending) || z72_photo_af_selected_target()) return;
    if (z72_subject_af_prepare()) {
        active=pending;
        pending=0;
        z72_subject_af_set(&aircraft_detector,native_area(active));
    }
}

static int wide_select(void) { return select_aircraft(AIRCRAFT_WIDE); }
static int auto_select(void) { return select_aircraft(AIRCRAFT_AUTO); }
static int wide_selected(void) { return !changing && active==AIRCRAFT_WIDE && matches(active); }
static int auto_selected(void) { return !changing && active==AIRCRAFT_AUTO && matches(active); }
static u32 wide_row(void) { return 5; }
static u32 auto_row(void) { return 8; }
static struct z72_photo_af_area areas[]={
    {.target=Z72_AF_AIRCRAFT_WIDE,.base_row=5,.available=available,.selected=wide_selected,
     .select=wide_select,.leave=leave,.backing_row=wide_row},
    {.target=Z72_AF_AIRCRAFT,.base_row=8,.available=available,.selected=auto_selected,
     .select=auto_select,.leave=leave,.backing_row=auto_row},
    {0}
};

static void preset_active(int enabled)
{
    z72_subject_af_set(&aircraft_detector,enabled ? Z72_SUBJECT_AF_WIDE : 0);
}
static struct wide_subject_provider subject={
    .backing_subject=Z72_SUBJECT_AF_BACKING,.prepare=z72_subject_af_prepare,.set_active=preset_active
};
static int register_subject(void) { return wide_register_subject(WIDE_SUBJECT_AIRCRAFT,&subject); }

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][3]={
        {u"Wide-area AF (airplanes)",u"Auto-area AF (airplanes)",u"Airplanes"},
        {u"宽区域 AF（飞机）",u"自动区域 AF（飞机）",u"飞机"},
        {u"寬區域 AF（飛機）",u"自動區域 AF（飛機）",u"飛機"}
    };
    return labels[language][offset];
}

static void bind(u32 first,u32 icon)
{
    for (u32 i=0;i<2;++i) {
        areas[i].label=first+i;
        areas[i].icon=icon+2*i;
        areas[i].outline=areas[i].icon+1;
    }
    subject.label=first+2;
    subject.icon=icon;
}

#define IMAGE(data) {0x100,sizeof(data),{0,0},data}
static const struct z72_icon_resource images[]={
    IMAGE(aircraft_wide_foreground),IMAGE(aircraft_wide_outline),IMAGE(aircraft_foreground),IMAGE(aircraft_outline)
};
static const unsigned short font_labels[]={0,1,2};
static const struct z72_menu_font font={glyphs,sizeof(glyphs)/sizeof(*glyphs),font_labels,3};
static const struct z72_menu_resources resources={
    .labels=3,.label=label,.icons=4,.images=images,.bind=bind,.menu_font=&font
};
extern const struct z72_diagnostics_source z72_aircraft_timing;
__attribute__((visibility("hidden"))) const struct z72_feature z72_aircraft_af={
    .diagnostics=&z72_aircraft_timing,
    .resources=&resources,.photo_af=areas,.subject_af=&aircraft_detector,.prepare_hooks=register_subject,
    .settings_profiles=profiles,.update_live=update
};
