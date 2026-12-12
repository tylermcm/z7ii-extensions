/* SPDX-License-Identifier: MIT
 * Independent Z 7II port of tylermcm's original-Z7 lv_boost.h shoulder
 * transform. No Z7 firmware addresses or worker relocation are reused. */
#include "starlight.h"
#include "color_publisher.h"
#include "diagnostics.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
static _Alignas(64) u32 copy_root[53],copy_pointers[6];
static _Alignas(64) unsigned short copy_rgb[6][66];
enum { IDLE, WAITING, ACTIVE, REFUSED, DETACHED };
enum { NO_UPLOAD, OTHER_UPLOAD, NO_RGB, UNKNOWN_RGB, INVALID_RGB, FILTERED_65, FILTERED_129 };
static u32 phase;
static int refresh_pending;
static u32 refresh_attempts,refresh_tick,filtered_at_transition;
static u32 generator=Z72_INLINE_BUSY;
static u32 refresh_requests,filtered_65,filtered_129,last_upload,last_rgb_mask;
enum { REFRESH_LIMIT=4, REFRESH_INTERVAL_MS=250 };

int starlight_available(void)
{
    return __atomic_load_n(&phase,__ATOMIC_ACQUIRE)!=REFUSED;
}

static int ram(u32 p,u32 bytes)
{
    return !(p&3u) && p>=0xb0000000u && p<0xc0000000u && bytes<=0xc0000000u-p;
}
/* +2 EV at the dark end, rolling off to 4095. Original MIT Z7 curve. */
static const unsigned short curve[65]={
    0,245,468,673,862,1037,1199,1349,1489,1620,1743,1858,1966,2068,2164,2254,
    2340,2422,2499,2572,2642,2709,2772,2833,2891,2946,2999,3050,3099,3146,3191,3235,
    3276,3317,3355,3393,3429,3464,3497,3530,3561,3592,3621,3650,3677,3704,3730,3756,
    3780,3804,3827,3850,3872,3893,3914,3934,3954,3973,3992,4010,4028,4046,4062,4079,4095
};
static unsigned short boost(u32 value)
{
    u32 i=value>>6,f=value&63u;
    return i>=64 ? curve[64] : curve[i]+(((curve[i+1]-curve[i])*f+32u)>>6);
}

static const u32 *forward_unchanged(const u32 *root,u32 reason)
{
    __atomic_store_n(&last_upload,reason,__ATOMIC_RELAXED);
    return root;
}

static const u32 *starlight_filter(u32 handle,const u32 *root)
{
    if (!starlight_enabled() || !z72_color_live_target(handle)) return root;
    __atomic_store_n(&last_rgb_mask,0,__ATOMIC_RELAXED);
    if (!ram(handle,8) || *(const volatile unsigned char *)(handle+4) ||
        !ram((u32)root,sizeof(copy_root)))
        return forward_unchanged(root,OTHER_UPLOAD);
    u32 table=root[25];
    if (!table) return forward_unchanged(root,NO_RGB);
    if (!ram(table,sizeof(copy_pointers))) return forward_unchanged(root,INVALID_RGB);
    const u32 *pointers=(const u32 *)table;
    u32 mask=0;
    for (u32 i=0;i<6;++i) if (pointers[i]) mask|=1u<<i;
    __atomic_store_n(&last_rgb_mask,mask,__ATOMIC_RELAXED);
    if (!mask) return forward_unchanged(root,NO_RGB);

    /* Match the C 1.70 layouts supported by flexible_style_tables.h.
     * Split tables have 66 + 63 nodes per channel. Alternating tables have
     * 65 nodes per channel and the matrix selects the active bank. */
    int split=mask==0x3fu;
    if (!split) {
        u32 matrix=root[21];
        if (!ram(matrix,176)) return forward_unchanged(root,UNKNOWN_RGB);
        u32 bank=*(const volatile unsigned char *)(matrix+0x3a);
        if (bank>1 || mask!=(bank ? 0x2au : 0x15u))
            return forward_unchanged(root,UNKNOWN_RGB);
    }

    unsigned counts[6]={0};
    for (u32 i=0;i<6;++i) {
        if (!(mask&(1u<<i))) continue;
        if (!ram(pointers[i],sizeof(copy_rgb[i]))) return forward_unchanged(root,INVALID_RGB);
        counts[i]=split ? (i&1u ? 63u : 66u) : 65u;
        const unsigned short *nodes=(const void *)pointers[i];
        for (u32 j=0;j<counts[i];++j)
            if (nodes[j]>4095u) return forward_unchanged(root,INVALID_RGB);
    }

    for (u32 i=0;i<53;++i) copy_root[i]=root[i];
    for (u32 i=0;i<6;++i) {
        copy_pointers[i]=0;
        if (!counts[i]) continue;
        const unsigned short *nodes=(const void *)pointers[i];
        for (u32 j=0;j<66;++j) copy_rgb[i][j]=j<counts[i] ? boost(nodes[j]) : nodes[j];
        copy_pointers[i]=(u32)copy_rgb[i];
    }
    copy_root[25]=(u32)copy_pointers;
    /* The synchronous native publisher owns consumption and cache maintenance,
     * exactly as for Flexible Color's private transaction tables. */
    if (!starlight_enabled() || !z72_color_live_target(handle)) return root;
    __atomic_add_fetch(split ? &filtered_129 : &filtered_65,1,__ATOMIC_RELAXED);
    __atomic_store_n(&last_upload,split ? FILTERED_129 : FILTERED_65,__ATOMIC_RELAXED);
    return copy_root;
}

static u32 filtered_tables(void)
{
    return __atomic_load_n(&filtered_65,__ATOMIC_RELAXED)+__atomic_load_n(&filtered_129,__ATOMIC_RELAXED);
}

void starlight_update(void)
{
    u32 enabled=starlight_enabled();
    u32 state=__atomic_load_n(&phase,__ATOMIC_ACQUIRE);
    if ((!enabled && state!=ACTIVE && !refresh_pending) || (enabled && state==REFUSED))
        return;
    if (!z72_color_photo_ready()) return;

    if (enabled && state!=ACTIVE) {
        filtered_at_transition=filtered_tables();
        enum z72_inline_result result=z72_color_publisher_install(starlight_filter);
        if (result!=Z72_INLINE_READY) {
            __atomic_store_n(&phase,result==Z72_INLINE_BUSY ? WAITING : REFUSED,__ATOMIC_RELEASE);
            if (result==Z72_INLINE_MISMATCH) starlight_activation_refused();
            return;
        }
        __atomic_store_n(&phase,ACTIVE,__ATOMIC_RELEASE);
        refresh_pending=1;
        refresh_attempts=0;
    } else if (!enabled && state==ACTIVE) {
        z72_color_publisher_clear_filter();
        __atomic_store_n(&phase,DETACHED,__ATOMIC_RELEASE);
        refresh_pending=1;
        refresh_attempts=0;
    }

    if (!refresh_pending) return;
    u32 generation=__atomic_load_n(&generator,__ATOMIC_RELAXED);
    if ((enabled && filtered_tables()!=filtered_at_transition) ||
        (!enabled && refresh_attempts && generation==Z72_INLINE_READY && !z72_color_full_pending())) {
        refresh_pending=0;
        z72_color_request_full(0);
        return;
    }
    u32 now=CALL(0x1062e59du,u32,void)();
    if (refresh_attempts && now-refresh_tick<REFRESH_INTERVAL_MS) return;
    if (refresh_attempts==REFRESH_LIMIT) {
        refresh_pending=0;
        z72_color_request_full(0);
        return;
    }
    if (generation==Z72_INLINE_BUSY) {
        generation=z72_color_generator_install(0,0);
        if (generation==Z72_INLINE_BUSY) return;
        __atomic_store_n(&generator,generation,__ATOMIC_RELAXED);
    }

    /* Re-notify the current Picture Control. A partial update with these
     * same values can omit RGB, so request a full native generation. */
    u32 event=CALL(0x101010dfu,u32,u32)(1);
    if (!event) return;
    refresh_tick=now;
    ++refresh_attempts;
    if (generation==Z72_INLINE_READY) z72_color_request_full(1);
    CALL(0x10101001u,void,u32,u32,u32)(event,0x1677u,WORD(0xb2551958u));
    CALL(0x10101001u,void,u32,u32,u32)(event,0x1684u,CALL(0x1061d413u,u32,u32)(0x1684u));
    CALL(0x10100ee1u,u32,u32)(event);
    __atomic_add_fetch(&refresh_requests,1,__ATOMIC_RELAXED);
}

void starlight_diagnostics(struct z72_diagnostic_log *log)
{
    static const char *const phases[]={"idle","waiting","active","refused","detached"};
    static const char *const uploads[]={"unseen","other","no_rgb","unknown_rgb","invalid_rgb","filtered_65","filtered_129"};
    z72_diagnostics_u32(log,"enabled",starlight_enabled());
    z72_diagnostics_text(log,"activation",phases[__atomic_load_n(&phase,__ATOMIC_ACQUIRE)]);
    z72_diagnostics_u32(log,"full_generator",__atomic_load_n(&generator,__ATOMIC_RELAXED)==Z72_INLINE_READY);
    z72_diagnostics_u32(log,"refresh_requests",__atomic_load_n(&refresh_requests,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"filtered_65",__atomic_load_n(&filtered_65,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"filtered_129",__atomic_load_n(&filtered_129,__ATOMIC_RELAXED));
    z72_diagnostics_text(log,"last_upload",uploads[__atomic_load_n(&last_upload,__ATOMIC_RELAXED)]);
    z72_diagnostics_u32(log,"last_rgb_mask",__atomic_load_n(&last_rgb_mask,__ATOMIC_RELAXED));
}
