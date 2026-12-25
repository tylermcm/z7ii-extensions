/* SPDX-License-Identifier: MIT */
#include "bird_af.h"
#include "photo_af.h"
#include "extension_settings.h"
#include "../custom_wide_af/subject.h"
#include "display_state.h"
#include "icons.h"
#include "menu_font.h"
#include "glyphs.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
enum { AREA_PROP=0x56c, WIDE_SUBJECT=0x58a, AUTO_SUBJECT=0x58b };
static u32 active,saved,pending;
static int changing;

static int valid(u32 area) { return !area || area==BIRD_AF_WIDE || area==BIRD_AF_AUTO; }
static struct extension_settings_file cfg=Z72_EXTENSION_SETTINGS("BIRDDEV",0x31445242u,valid);
static int restore(const u32 *words,u32 count)
{
    (void)count;
    if (changing) return 0;
    if (active) bird_af_set_area(0);
    active=0;
    pending=saved=words[0];
    return 1;
}

static const u32 defaults[]={0};
static const struct extension_settings_profile profiles[]={
    {.file=&cfg,.defaults=defaults,.count=1,.restore=restore,.user_slot_selection_mask=~0u},
    {0},
};
static int remember(u32 area)
{
    if (area!=saved && !extension_settings_save(&cfg,area)) return 0;
    saved=area;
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
    return !Z72_DISPLAY_WORD(0xb25519b8u) && bird_af_focus_supported(property(BIRD_AF_FOCUS));
}
static u32 subject_property(u32 area) { return area==BIRD_AF_WIDE ? WIDE_SUBJECT : AUTO_SUBJECT; }
static int matches(u32 area)
{
    return available() && property(AREA_PROP)==area && property(subject_property(area))==BIRD_AF_NATIVE_SUBJECT;
}

static int select_area(u32 area)
{
    if (changing || !available() || !bird_af_prepare()) return 0;
    u32 previous=property(AREA_PROP),subject=subject_property(area),previous_subject=property(subject);
    changing=1;
    int ok=set_property(AREA_PROP,area) && set_property(subject,BIRD_AF_NATIVE_SUBJECT) && remember(area);
    if (ok) {
        pending=0;
        active=area;
        bird_af_set_area(area);
    } else {
        set_property(subject,previous_subject);
        set_property(AREA_PROP,previous);
    }
    changing=0;
    return ok;
}
static int leave(void)
{
    if (changing || !remember(0)) return 0;
    if (active) bird_af_set_area(0);
    active=pending=0;
    return 1;
}

static void update(void)
{
    if (changing) return;
    int movie=(active || pending) && z72_photo_af_suspended();
    if (active && (movie || !matches(active))) {
        bird_af_set_area(0);
        if (movie) pending=active;
        active=0;
        if (!movie) remember(0);
    }
    if (!pending || movie || !z72_photo_af_live_ready() ||
        !matches(pending) || z72_photo_af_selected_target()) return;
    if (bird_af_prepare()) {
        active=pending;
        pending=0;
        bird_af_set_area(active);
    }
}
static int wide_select(void) { return select_area(BIRD_AF_WIDE); }
static int auto_select(void) { return select_area(BIRD_AF_AUTO); }
static int wide_selected(void) { return !changing && active==BIRD_AF_WIDE && matches(active); }
static int auto_selected(void) { return !changing && active==BIRD_AF_AUTO && matches(active); }
static u32 wide_row(void) { return 5; }
static u32 auto_row(void) { return 8; }
static struct z72_photo_af_area areas[]={
    {.target=14,.base_row=5,.available=available,.selected=wide_selected,.select=wide_select,.leave=leave,.backing_row=wide_row},
    {.target=15,.base_row=8,.available=available,.selected=auto_selected,.select=auto_select,.leave=leave,.backing_row=auto_row},
    {0}
};

static void preset_active(int enabled) { bird_af_set_area(enabled ? BIRD_AF_WIDE : 0); }
static struct wide_subject_provider subject={
    .backing_subject=BIRD_AF_NATIVE_SUBJECT,.prepare=bird_af_prepare,.set_active=preset_active
};
static int register_subject(void) { return wide_register_subject(WIDE_SUBJECT_BIRDS,&subject); }
static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][3]={
        {u"Wide-area AF (birds)",u"Auto-area AF (birds)",u"Birds"},
        {u"宽区域 AF（鸟）",u"自动区域 AF（鸟）",u"鸟类"},
        {u"寬區域 AF（鳥）",u"自動區域 AF（鳥）",u"鳥類"}
    };
    return labels[language][offset];
}
static void bind(u32 first,u32 icon)
{
    for (u32 i=0;i<2;i++) {
        areas[i].label=first+i;
        areas[i].icon=icon+i*2;
        areas[i].outline=areas[i].icon+1;
    }
    subject.label=first+2;
    subject.icon=icon;
}
#define IMAGE(data) {0x100,sizeof(data),{0,0},data}
static const struct z72_icon_resource images[]={
    IMAGE(bird_wide_foreground),IMAGE(bird_wide_outline),IMAGE(bird_auto_foreground),IMAGE(bird_auto_outline)
};
static const unsigned short font_labels[]={0,1,2};
static const struct z72_menu_font font={glyphs,sizeof(glyphs)/sizeof(*glyphs),font_labels,3};
static const struct z72_menu_resources resources={
    .labels=3,.label=label,.icons=4,.images=images,.bind=bind,.menu_font=&font
};
__attribute__((visibility("hidden"))) const struct z72_feature z72_bird_af={
    .resources=&resources,.photo_af=areas,.subject_af=&bird_detector,.prepare_hooks=register_subject,
#if defined(Z72_BIRD_S4)
    .diagnostics=&bird_timing_diagnostics,
#endif
    .settings_profiles=profiles,.update_live=update
};
