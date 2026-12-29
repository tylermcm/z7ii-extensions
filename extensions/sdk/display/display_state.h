/* SPDX-License-Identifier: MIT */
#ifndef Z72_DISPLAY_STATE_H
#define Z72_DISPLAY_STATE_H
#include "z72.h"

#define Z72_DISPLAY_WORD(a) (*(volatile z72_u32 *)(a))
#define Z72_DISPLAY_BYTE(a) (*(volatile unsigned char *)(a))
#define Z72_ACTIVE_OUTPUT_BITS 0xb181d3a4u
enum { Z72_LCD_OUTPUT=1, Z72_EVF_OUTPUT=4 };
enum { Z72_PHOTO_LCD_PAGE=0x3b15u, Z72_PHOTO_EVF_PAGE=0x3b16u };
enum { Z72_LIVE_AF_ADJUST=0x0bu, Z72_LIVE_METERING_ADJUST=0x0cu };

/* The GUI adopts the new scene in its next draw. The physical target
 * and native page selector can already agree before that pass. */
static inline z72_u32 z72_routed_output(void)
{
    z72_u32 output=Z72_DISPLAY_WORD(Z72_ACTIVE_OUTPUT_BITS)&7u;
    if (output!=Z72_LCD_OUTPUT && output!=Z72_EVF_OUTPUT) return 0;
    if (Z72_DISPLAY_WORD(0xb1d17df0u) || Z72_DISPLAY_WORD(0xb181b484u)!=output ||
        Z72_DISPLAY_BYTE(0xb180854cu)!=(output==Z72_EVF_OUTPUT)) return 0;
    return output;
}

static inline z72_u32 z72_settled_output(void)
{
    z72_u32 output=z72_routed_output();
    return output && Z72_DISPLAY_BYTE(0xb181da91u)==2u*(output==Z72_EVF_OUTPUT) ? output : 0;
}

static inline int z72_output_switching(void)
{
    z72_u32 output=Z72_DISPLAY_WORD(Z72_ACTIVE_OUTPUT_BITS)&7u;
    z72_u32 scene=Z72_DISPLAY_BYTE(0xb181da91u);
    /* The GUI can still be on the old scene after the display task has
     * released its completion callback. */
    return Z72_DISPLAY_WORD(0xb1d17df0u) ||
        ((output==Z72_LCD_OUTPUT || output==Z72_EVF_OUTPUT) &&
         (scene==0 || scene==2) && !z72_settled_output());
}

static inline z72_u32 z72_active_live_output(void)
{
    z72_u32 scene=Z72_DISPLAY_BYTE(0xb181da91u);
    z72_u32 outputs=Z72_DISPLAY_WORD(Z72_ACTIVE_OUTPUT_BITS)&7u;
    if (scene==0u && (outputs&Z72_LCD_OUTPUT)) return Z72_LCD_OUTPUT;
    /* The live GUI selects scene 2 for the EVF. Require that
     * scene to be active and leave secondary output routing to firmware. */
    if (scene==2u && outputs==Z72_EVF_OUTPUT &&
        ((z72_u32 (*)(void))0x10631947u)()==Z72_EVF_OUTPUT) return Z72_EVF_OUTPUT;
    return 0;
}

static inline int z72_live_display_state(z72_u32 mode)
{
    z72_u32 state=*(const volatile unsigned short *)0xb202c016u;
    /* Movie live view uses display states 0 through 3, including recording. */
    return mode==1u ? !(state&0xffu) && (state>>8)<4u : !mode && !state;
}

/* Focus controls operate only in the live app, outside review and overlays. */
static inline int z72_focus_live_view(z72_u32 bank)
{
    z72_u32 menu=Z72_DISPLAY_BYTE(0xb1824f0cu),playback=Z72_DISPLAY_BYTE(0xb1828174u);
    return !Z72_DISPLAY_BYTE(0xb1821b18u) && Z72_DISPLAY_WORD(0xb202f728u)==0xb1821b1cu &&
        !Z72_DISPLAY_BYTE(0xb202be70u) && !Z72_DISPLAY_WORD(0xb181dabcu) &&
        z72_live_display_state(bank) && !(menu>=1 && menu<=3) && !(playback>=1 && playback<=3);
}

static inline z72_u32 z72_active_photo_output(void)
{
    return Z72_DISPLAY_WORD(0xb25519b8u) ? 0u : z72_active_live_output();
}

static inline z72_u32 z72_display_work_pending(void)
{
    /* Only photo handoffs wait for the secondary completion callback.
     * Movie widgets use the release renderer's own busy checks below. */
    if (!Z72_DISPLAY_WORD(0xb25519b8u) && !Z72_DISPLAY_BYTE(0xb202beb0u) &&
        Z72_DISPLAY_WORD(0xb1d17df0u)) return 1;
    /* The stock abort callback polls queued display events and the requested
     * output without consuming those events. Check before its render waits. */
    if (((z72_u32 (*)(void))0x106355a1u)()) return 1;
    /* Match the busy conditions in the native render wait. This optional
     * pass can yield to the next GUI update instead of entering that wait. */
    return Z72_DISPLAY_WORD(0xb181d3b0) &&
           (Z72_DISPLAY_WORD(0xb181d3b4) || ((z72_u32 (*)(void))0x1062e289u)());
}

#endif
