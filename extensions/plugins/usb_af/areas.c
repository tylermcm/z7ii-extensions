/* SPDX-License-Identifier: MIT */
#include "usb_af.h"
#include "photo_af.h"
#include "subject_areas.h"
#include "../custom_wide_af/subject.h"
#include "icons.h"

typedef z72_u32 u32;
static int valid(u32 value);
static struct extension_settings_file cfg=Z72_EXTENSION_SETTINGS("USBAF",0x31414655u,valid);
static struct z72_subject_areas pair={
    .file=&cfg,.detector=&usb_detector,.prepare=z72_usb_af_prepare,.wide=6,.automatic=7,.legacy_mask=0x7ff8u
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
    {.target=Z72_AF_USB_WIDE,.base_row=5,.available=z72_af_available,.selected=wide_selected,.select=select_wide,.leave=leave},
    {.target=Z72_AF_USB_AUTO,.base_row=8,.available=z72_af_available,.selected=auto_selected,.select=select_auto,.leave=leave},
    {0}
};

static struct wide_subject_provider subject={
    .backing_subject=Z72_SUBJECT_AF_BACKING,.prepare=z72_usb_af_prepare,.detector=&usb_detector
};
static int register_subject(void) { return wide_register_subject(WIDE_SUBJECT_USB,&subject); }

static const unsigned short *label(u32 language,u32 offset)
{
    static const unsigned short *const labels[][3]={
        {u"Wide-area AF (external)",u"Auto-area AF (external)",u"External recognition"},
        {u"宽区域 AF（外接）",u"自动区域 AF（外接）",u"外接识别"},
        {u"寬區域 AF（外接）",u"自動區域 AF（外接）",u"外接識別"}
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
    IMAGE(usb_wide_foreground),IMAGE(usb_wide_outline),IMAGE(usb_auto_foreground),IMAGE(usb_auto_outline)
};
static const struct z72_menu_resources resources={.labels=3,.label=label,.icons=4,.images=images,.bind=bind};

__attribute__((visibility("hidden"))) const struct z72_feature z72_usb_af={
    .resources=&resources,.photo_af=areas,.prepare_hooks=register_subject,.settings_profiles=profiles,.update_live=update,
    .subject_af=&usb_detector,.install_hooks=z72_usb_af_install
};
