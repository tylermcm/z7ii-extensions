/* SPDX-License-Identifier: MIT */
#include "lcd_hold.h"
#include "features.h"
#include "extension_settings.h"
#include "inline_call.h"

typedef z72_u32 u32;
enum { MENU_STATE=0xb1824f0cu, PLAYBACK_STATE=0xb1828174u };
static u32 enabled,pending;
static int valid(u32 value) { return value<(1u<<LCD_OPTIONS); }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("LCDHOLD",0x3144434cu,valid);

u32 lcd_hold_settings(void) { return __atomic_load_n(&enabled,__ATOMIC_ACQUIRE); }

static u32 lcd_monitor_mode(void)
{
    u32 mode=((u32 (*)(void))0x10631501u)();
    u32 flags=lcd_hold_settings();
    if (!(flags&LCD_HOLD_MASK) || mode!=LCD_AUTOMATIC) return mode;
    /* The live-view output mask can be stale in menus and playback.
     * Use the GUI's selected panel and check for native mode overrides. */
    u32 configured=((u32 (*)(void))0x10631927u)();
    u32 output=((u32 (*)(void))0x10631947u)();
    u32 source=((u32 (*)(void))0x10615d17u)();
    return lcd_hold_mode(flags,mode,configured,output,Z72_DISPLAY_BYTE(MENU_STATE),
                         Z72_DISPLAY_BYTE(PLAYBACK_STATE),source);
}

/* Only these C 1.70 decisions see Monitor only. Leave the actual monitor
 * setting, sensor, live view and manual monitor-mode button untouched. */
static enum z72_inline_result install_lcd(void)
{
    static const struct z72_inline_site sites[]={
        /* Requested output, also queried by the render abort check. */
        {.site=0x106316d8u,.original=0xff12f7ffu,.continuation=0xf0644605u,.island=0x100ffc30u},
        /* Playback's separate display table, including movie playback. */
        {.site=0x1074dc96u,.original=0xfc33f6e3u,.continuation=0x46022305u,.island=0x100ffc28u},
        /* Full menu entry and its independent LCD touch enable check. */
        {.site=0x1044ecccu,.original=0xfc18f1e2u,.continuation=0x2803b118u,.island=0x100ffc20u},
        {.site=0x1061c972u,.original=0xfdc5f014u,.continuation=0x2801b128u,.island=0x100ffc18u}
    };
    static u32 installed;
    while (installed<sizeof(sites)/sizeof(*sites)) {
        enum z72_inline_result result=z72_inline_call_install(&sites[installed],(u32)lcd_monitor_mode);
        if (result!=Z72_INLINE_READY) return result;
        ++installed;
    }
    return Z72_INLINE_READY;
}

/* C 1.70 chooses the EVF even when the eye is away in Viewfinder only,
 * then blanks it separately. Supply a near sample to the GUI after its
 * forced-output checks. Do not synthesize activity or wake a sleeping panel. */
static u32 gui_eye_sample(void)
{
    if ((lcd_hold_settings()&EVF_HOLD_MASK) &&
        ((u32 (*)(void))0x10631927u)()==LCD_VIEWFINDER_ONLY &&
        ((u32 (*)(void))0x10631501u)()==LCD_VIEWFINDER_ONLY) return 1;
    return ((u32 (*)(void))0x103c4917u)();
}

static enum z72_inline_result install_evf(void)
{
    static const struct z72_inline_site sample={
        .site=0x1069579eu,.original=0xf8baf52fu,.continuation=0x48124604u,.island=0x100ffb20u
    };
    static enum z72_inline_result result;
    if (result==Z72_INLINE_BUSY) result=z72_inline_call_install(&sample,(u32)gui_eye_sample);
    return result;
}

void lcd_hold_restore(void)
{
    int value=extension_settings_select(&config);
    pending=value<0 ? 0u : (u32)value;
}

/* Retry busy hooks on the GUI task. A mismatch in one group must not
 * disable the independent display preference in the other. */
static void restore_group(u32 mask,enum z72_inline_result result)
{
    if (result==Z72_INLINE_READY)
        __atomic_store_n(&enabled,lcd_hold_settings()|(pending&mask),__ATOMIC_RELEASE);
    if (result!=Z72_INLINE_BUSY) pending&=~mask;
}

void lcd_hold_install_saved(void)
{
    if (pending&LCD_HOLD_MASK) restore_group(LCD_HOLD_MASK,install_lcd());
    if (pending&EVF_HOLD_MASK) restore_group(EVF_HOLD_MASK,install_evf());
}

int lcd_hold_save(u32 option,u32 value)
{
    if (option>=LCD_OPTIONS || value>1) return 0;
    u32 flags=lcd_hold_settings()|pending;
    u32 next=(flags&~(1u<<option))|(value<<option);
    if (!(pending&(1u<<option)) && next==flags) return 1;
    if (value && (option==EVF_KEEP_ON ? install_evf() : install_lcd())!=Z72_INLINE_READY) return 0;
    if (!extension_settings_save(&config,next)) return 0;
    pending&=~(1u<<option);
    __atomic_store_n(&enabled,next&~pending,__ATOMIC_RELEASE);
    return 1;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_lcd_hold={
    .load_settings=lcd_hold_restore,.install_hooks=lcd_hold_install_saved,.update_live=lcd_hold_install_saved
};
