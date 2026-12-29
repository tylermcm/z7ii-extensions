/* SPDX-License-Identifier: MIT */
#include "vehicle_af.h"
#include "photo_af.h"
#include "subject_areas.h"
#include "../custom_wide_af/subject.h"
#include "menu_font.h"
#include "glyphs.h"
#include "icons.h"

typedef z72_u32 u32;
static int valid(u32 value);
static struct extension_settings_file cfg=Z72_EXTENSION_SETTINGS("CARAF",0x31464143u,valid);
static struct z72_subject_areas pair={
    .file=&cfg,.detector=&vehicle_detector,.prepare=z72_subject_af_prepare,.wide=2,.automatic=1
};
static int valid(u32 value) { return z72_subject_areas_valid(&pair,value); }
static int restore(const u32 *words,u32 count)
{
    (void)count;
    return z72_subject_areas_restore(&pair,words[0]);
}

static const u32 defaults[]={0};
static const struct extension_settings_profile profiles[]={
    {.file=&cfg,.defaults=defaults,.count=1,.restore=restore,.user_slot_selection_mask=Z72_AF_SELECTION_MASK},
    {0},
};

static void update(void) { z72_subject_areas_update(&pair); }
static int leave(u32 bank) { return z72_subject_areas_leave(&pair,bank); }
static int select_wide(u32 bank) { return z72_subject_areas_select(&pair,bank,Z72_SUBJECT_AF_WIDE); }
static int select_auto(u32 bank) { return z72_subject_areas_select(&pair,bank,Z72_SUBJECT_AF_AUTO); }
static int wide_selected(u32 bank) { return z72_subject_areas_selected(&pair,bank,Z72_SUBJECT_AF_WIDE); }
static int auto_selected(u32 bank) { return z72_subject_areas_selected(&pair,bank,Z72_SUBJECT_AF_AUTO); }
static struct z72_photo_af_area areas[]={
    {.target=Z72_AF_VEHICLE_WIDE,.base_row=5,.available=z72_af_available,.selected=wide_selected,.select=select_wide,.leave=leave},
    {.target=Z72_AF_VEHICLE_AUTO,.base_row=8,.available=z72_af_available,.selected=auto_selected,.select=select_auto,.leave=leave},
    {0}
};

static struct wide_subject_provider subject={
    .backing_subject=Z72_SUBJECT_AF_BACKING,.prepare=z72_subject_af_prepare,.detector=&vehicle_detector
};
static int register_subject(void) { return wide_register_subject(WIDE_SUBJECT_VEHICLE,&subject); }

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][3]={
        {u"Wide-area AF (cars)",u"Auto-area AF (cars)",u"Vehicles"},
        {u"宽区域 AF（车辆）",u"自动区域 AF（车辆）",u"车辆"},
        {u"寬區域 AF（車輛）",u"自動區域 AF（車輛）",u"車輛"}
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
    IMAGE(vehicle_wide_foreground),IMAGE(vehicle_wide_outline),IMAGE(vehicle_foreground),IMAGE(vehicle_outline)
};
static const unsigned short font_labels[]={0,1,2};
static const struct z72_menu_font font={glyphs,sizeof(glyphs)/sizeof(*glyphs),font_labels,3};
static const struct z72_menu_resources resources={
    .labels=3,.label=label,.icons=4,.images=images,.bind=bind,.menu_font=&font
};

extern const struct z72_diagnostics_source z72_vehicle_timing;
__attribute__((visibility("hidden"))) const struct z72_feature z72_vehicle_af={
    .diagnostics=&z72_vehicle_timing,
    .resources=&resources,.photo_af=areas,.prepare_hooks=register_subject,.settings_profiles=profiles,.update_live=update,
    .subject_af=&vehicle_detector
};
