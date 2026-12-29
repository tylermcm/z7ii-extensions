/* SPDX-License-Identifier: MIT */
#include "focus_feedback.h"
#include "af_mode.h"

typedef z72_u32 u32;
#define WORD(a) (*(const volatile u32 *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    OVERLAY_STATE=0xb181a544u, DISPLAY_PACKET=0xb1fa375cu, DISPLAY_PACKET_COPY=0xb1fa4464u,
    FRAME_ACTIVE=1, FRAME_FOCUSED=2, MF_UNCONFIRMED=5
};

static const struct z72_focus_feedback *clients[Z72_FOCUS_FEEDBACK_MODES];
static enum z72_inline_result overlay_hook,confirmation_hook;
static const struct z72_inline_site overlay_site={0x1057ff0eu,0xfc16f7ffu,0xf1386e60u,0x100fff28u};
static const struct z72_inline_site confirmation_site={0x1022245eu,0xfe55f7fdu,0x6ba060b0u,0x100fff20u};

static int confirmed(enum z72_focus_feedback_mode mode)
{
    const struct z72_focus_feedback *client=__atomic_load_n(&clients[mode],__ATOMIC_ACQUIRE);
    return client && client->confirmed();
}

static u32 observe_confirmation(u32 work)
{
    u32 result=CALL(0x1022010du,u32,u32)(work);
    for (u32 i=0;i<Z72_FOCUS_FEEDBACK_MODES;++i) {
        const struct z72_focus_feedback *client=__atomic_load_n(&clients[i],__ATOMIC_ACQUIRE);
        if (client) client->observe(work,result);
    }
    return result;
}

static u32 focus_overlay(unsigned char *frame)
{
    volatile unsigned char *mf_style=(void *)(OVERLAY_STATE+4u);
    u32 packet=WORD(OVERLAY_STATE+0x78u);
    int mf_green=frame[4]==1 && !BYTE(OVERLAY_STATE+1u) && *mf_style==MF_UNCONFIRMED &&
        (packet==DISPLAY_PACKET || packet==DISPLAY_PACKET_COPY) &&
        BYTE(packet+0x44u)==1 && !BYTE(packet+0x45u) && BYTE(packet+0x50u)==2 &&
        BYTE(packet+0x58u)==MF_UNCONFIRMED && confirmed(Z72_FOCUS_FEEDBACK_MF);

    /* The display task holds the stock lock. The palette selector consumes
     * this local input without modifying the published focus packet. */
    if (mf_green) *mf_style=0;
    u32 result=CALL(0x1057f73fu,u32,unsigned char *)(frame);
    if (mf_green) *mf_style=MF_UNCONFIRMED;

    u32 focus=BYTE(OVERLAY_STATE+1u);
    if (z72_af_continuous(z72_af_selector(),focus) && confirmed(Z72_FOCUS_FEEDBACK_AFC)) {
        if (frame[0xb] && frame[0xa]<=FRAME_ACTIVE) frame[0xa]=FRAME_FOCUSED;
        if ((frame[4]==5 || frame[4]==6) && frame[0xd] && frame[0xc]<=FRAME_ACTIVE)
            frame[0xc]=FRAME_FOCUSED;
    }
    return result;
}

enum z72_inline_result z72_focus_feedback_install(enum z72_focus_feedback_mode mode,
                                                  const struct z72_focus_feedback *client)
{
    const struct z72_focus_feedback *prior=__atomic_load_n(&clients[mode],__ATOMIC_ACQUIRE);
    if (prior && prior!=client) return Z72_INLINE_MISMATCH;
    __atomic_store_n(&clients[mode],client,__ATOMIC_RELEASE);
    if (overlay_hook==Z72_INLINE_BUSY)
        overlay_hook=z72_inline_call_install(&overlay_site,(u32)focus_overlay);
    if (overlay_hook!=Z72_INLINE_READY) return overlay_hook;
    if (confirmation_hook==Z72_INLINE_BUSY)
        confirmation_hook=z72_inline_call_install(&confirmation_site,(u32)observe_confirmation);
    return confirmation_hook;
}
