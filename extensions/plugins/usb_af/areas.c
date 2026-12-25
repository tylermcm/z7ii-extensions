/* SPDX-License-Identifier: MIT */
#include "usb_af.h"
#include "photo_af.h"
#include "extension_settings.h"
#include "../custom_wide_af/subject.h"
#include "display_state.h"
#include "icons.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum { USB_SAVED_WIDE=6, USB_SAVED_AUTO=7, USB_MODE_MASK=7 };
static u32 saved,pending,active;
static int changing;

static int valid(u32 value)
{
    /* Earlier USBAF files also stored C1/C2 and five two-bit f2 assignments. */
    u32 mode=value&USB_MODE_MASK;
    return !(value>>15) && (!mode || mode==USB_SAVED_WIDE || mode==USB_SAVED_AUTO);
}
static struct extension_settings_file cfg=Z72_EXTENSION_SETTINGS("USBAF",0x31414655u,valid);

static int restore(const u32 *words,u32 count)
{
    (void)count;
    if (changing) return 0;
    if (active) z72_subject_af_set(&usb_detector,0);
    active=0;
    saved=words[0];
    u32 mode=saved&USB_MODE_MASK;
    pending=mode==USB_SAVED_WIDE ? Z72_SUBJECT_AF_WIDE : mode==USB_SAVED_AUTO ? Z72_SUBJECT_AF_AUTO : 0;
    return 1;
}

static const u32 defaults[]={0};
static const struct extension_settings_profile profiles[]={
    {.file=&cfg,.defaults=defaults,.count=1,.restore=restore,.user_slot_selection_mask=USB_MODE_MASK},
    {0},
};

static int save(u32 area)
{
    u32 mode=area==Z72_SUBJECT_AF_WIDE ? USB_SAVED_WIDE : area==Z72_SUBJECT_AF_AUTO ? USB_SAVED_AUTO : 0;
    u32 value=(saved&~USB_MODE_MASK)|mode;
    if (value!=saved && !extension_settings_save(&cfg,value)) return 0;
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

static u32 subject_property(u32 area)
{
    return area==Z72_SUBJECT_AF_WIDE ? Z72_SUBJECT_AF_WIDE_SUBJECT : Z72_SUBJECT_AF_AUTO_SUBJECT;
}

static int matches(u32 area)
{
    return available() && property(Z72_SUBJECT_AF_AREA)==area &&
        property(subject_property(area))==Z72_SUBJECT_AF_BACKING;
}

static int select_area(u32 area)
{
    if (changing || !available() || !z72_usb_af_prepare()) return 0;
    u32 old_area=property(Z72_SUBJECT_AF_AREA),subject=subject_property(area),old_subject=property(subject);
    changing=1;
    int ok=set_property(Z72_SUBJECT_AF_AREA,area) && set_property(subject,Z72_SUBJECT_AF_BACKING) && save(area);
    if (ok) {
        pending=0;
        active=area;
        z72_subject_af_set(&usb_detector,area);
    } else {
        set_property(subject,old_subject);
        set_property(Z72_SUBJECT_AF_AREA,old_area);
    }
    changing=0;
    return ok;
}

static int leave(void)
{
    if (changing || !save(0)) return 0;
    if (active) z72_subject_af_set(&usb_detector,0);
    active=pending=0;
    return 1;
}

static int selected(u32 area)
{
    return !changing && active==area && matches(area) && z72_subject_af_active(&usb_detector);
}

static void update(void)
{
    if (changing) return;
    int movie=(active || pending) && z72_photo_af_suspended();
    if (active && (movie || !matches(active))) {
        z72_subject_af_set(&usb_detector,0);
        if (movie) pending=active;
        active=0;
        if (!movie) save(0);
    }
    if (!pending || movie || !z72_photo_af_live_ready() ||
        !matches(pending) || z72_photo_af_selected_target()) return;
    if (z72_usb_af_prepare()) {
        active=pending;
        pending=0;
        z72_subject_af_set(&usb_detector,active);
    }
}

static int select_wide(void) { return select_area(Z72_SUBJECT_AF_WIDE); }
static int select_auto(void) { return select_area(Z72_SUBJECT_AF_AUTO); }
static int wide_selected(void) { return selected(Z72_SUBJECT_AF_WIDE); }
static int auto_selected(void) { return selected(Z72_SUBJECT_AF_AUTO); }
static u32 wide_row(void) { return 5; }
static u32 auto_row(void) { return 8; }
static struct z72_photo_af_area areas[]={
    {.target=Z72_AF_USB_WIDE,.base_row=5,.available=available,.selected=wide_selected,.select=select_wide,
     .leave=leave,.backing_row=wide_row},
    {.target=Z72_AF_USB_AUTO,.base_row=8,.available=available,.selected=auto_selected,.select=select_auto,
     .leave=leave,.backing_row=auto_row},
    {0}
};

static void preset_active(int enabled)
{
    z72_subject_af_set(&usb_detector,enabled ? Z72_SUBJECT_AF_WIDE : 0);
}

static struct wide_subject_provider subject={
    .backing_subject=Z72_SUBJECT_AF_BACKING,.prepare=z72_usb_af_prepare,.set_active=preset_active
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
    .subject_af=&usb_detector
};
