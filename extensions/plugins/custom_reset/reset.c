/* SPDX-License-Identifier: MIT. Independent owner fork, C 1.70.
 * Nikon's Custom Settings > Reset custom settings > Yes also resets the
 * module's Custom Settings items (owner decision 4; no separate reset rows).
 * The confirmation page header 0xB185054C (ROM init 0x123EA4E0) sits just
 * before the shared Custom list header that custom_menu.c guards. Only its map
 * pointer is redirected, to a copy whose Yes OK events run the module resets
 * first and then Nikon's unchanged Yes handler 0x106C690B with the same
 * arguments. No stock row, label or the No row changes. */
#include "features.h"
#include "f2_menu.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { HEADER=0xb185054cu, LAYOUT=0x1187c500u, TITLE=0x116dd898u, ROWS=0x116e00f8u,
       MAPS=0x1171e4e0u, YES_MAP=0x116e60d0u, NO_MAP=0x116e61c0u, YES=0x106c690bu };
static u32 maps[2],yes_events[ROTATION_EVENTS][4],ready;

/* Custom Settings f2: module roles go back to unassigned, as Nikon's own reset
 * returns the stock assignments to their defaults. */
static void reset_f2(void)
{
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i)
        for (const struct z72_f2_action *a=z72_feature_registry[i]->f2;a;a=a->next) {
            if (!a->target || !a->save) continue;
            for (u32 b=0;b<Z72_F2_BUTTONS;++b)
                if ((!a->buttons || (a->buttons&(1u<<b))) && a->target(b)) a->save(b,0);
        }
}

void z72_custom_reset_run(void)
{
    reset_f2();
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i)
        if (z72_feature_registry[i]->reset_custom) z72_feature_registry[i]->reset_custom();
}

static u32 reset_yes(u32 a,u32 b,u32 c,u32 d)
{
    z72_custom_reset_run();
    return Z72_SWITCH_CALL(YES,u32,u32,u32,u32,u32)(a,b,c,d);
}

static int prepare(void)
{
    const u32 *h=(const u32 *)HEADER,*m=(const u32 *)MAPS;
    const u32 (*events)[4]=(const u32 (*)[4])YES_MAP;
    ready=0;
    /* An unknown page keeps Nikon's reset unchanged; the module still loads. */
    if (h[0]!=0x1028 || h[1]!=LAYOUT || h[2]!=TITLE || h[3]!=ROWS || h[4]!=MAPS ||
        h[5]!=0x20002 || m[0]!=YES_MAP || m[1]!=NO_MAP) return 1;
    u32 hits=0,n=0;
    for (;n<ROTATION_EVENTS;++n) {
        for (u32 c=0;c<4;++c) yes_events[n][c]=events[n][c];
        if (events[n][0]==0x257 || events[n][0]==0x27d) {
            if (events[n][1]!=YES) return 1;
            yes_events[n][1]=(u32)reset_yes;
            ++hits;
        }
        if (events[n][0]==0x31a) break;
    }
    if (n==ROTATION_EVENTS || hits!=2) return 1;
    maps[0]=(u32)yes_events;
    maps[1]=NO_MAP;
    ready=1;
    return 1;
}

static void install(void)
{
    if (!ready) return;
    __asm__ volatile("dmb sy" ::: "memory");
    Z72_SWITCH_WORD(HEADER+16)=(u32)maps;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_custom_reset={
    .prepare_hooks=prepare,.install_hooks=install,
};
