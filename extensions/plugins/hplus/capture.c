/* SPDX-License-Identifier: MIT */
/* Install the H+ hooks and schedule silent bursts on C 1.70-r5. */
#include "hplus.h"
#include "features.h"
#include "subject_af_peer.h"
#include "inline_call.h"
#include "photo_capture_state.h"
#include "shutter_input.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
#define STORE(x,v) __atomic_store_n(&(x),(v),__ATOMIC_RELEASE)

enum {
    DRIVE=0xb23f7e64u, RAW12=2, RAW14=6, FLAGS=0xb1868ca0u,
    RETIRED=0xb1868c90u, DEFERRED=0xb1868c94u,
    SHOT=0xb23efce8u, OWNER=0xb23f0468u, COMPLETION=0xb23f6344u, RELEASE=0xb23f6848u,
    FULL_DOWN=0x1022aa5du, FULL_UP=0x1022aa25u
};

static u32 held,fresh,active,offered,profile;
static u32 requests,candidate,selected,last_owner,last_seq,confirmed;
#include "timing.h"

static int ram(u32 address,u32 bytes)
{
    return !(address&3u) && address>=0xb1800000u && address<=0xb5f00000u-bytes;
}

#include "burst_log.h"

/* Only a physical press can arm a new burst. An up edge cancels future
 * handoffs, never the timing or receiver callbacks of an exposure in flight. */
void hplus_shutter(u32 event)
{
    if (event==FULL_UP) {
        STORE(held,0);
        STORE(candidate,0);
        STORE(offered,0);
    } else if (event==FULL_DOWN && !LOAD(held) && !z72_photo_capture_owned(0)) {
        hplus_new_press();
        start_log();
        if (hplus_enabled(HPLUS_SILENT) && CALL(0x1022cfa7u,u32,u32)(0x59)==1) {
            STORE(fresh,1);
            STORE(held,1);
        }
    }
}

/* Ordinary photo H+ only. Leave flash, timed sequences and composite
 * captures under the control of their native owners. */
int hplus_burst(void)
{
    return !LOAD(burst.stop) && BYTE(DRIVE+0x22)==1 && BYTE(DRIVE+0x25)==2 &&
        !WORD(0xb25519b8u) && !z72_photo_powering_off() && !z72_photo_capture_owned(0) &&
        !CALL(0x1034ffbfu,u32,u32)(0x1e01) && !BYTE(0xb23f7e84u) &&
        !CALL(0x10350d87u,u32,u32)(0xe2a0);
}

static u32 release_profile(u32 rate,u32 depth,u32 silent,u32 stock)
{
    if (silent!=1 || !hplus_burst()) return 0;
    if (rate==7 && stock==125 && depth==0) return RAW12;
    if (rate==6 && stock==154 && depth==1) return RAW14;
    return 0;
}

/* 1/250 s or faster. */
static int fast_shutter(void)
{
    struct { short steps,unused; int value; } speed={0,0,0}; /* EV above 1 s, times steps */
    CALL(0x101004cfu,u32,u32,void *,u32)(0x1608,&speed,sizeof(speed));
    return speed.steps>0 && speed.value>0 && speed.value<0x10000 && speed.value*4>=speed.steps*31;
}

/* The interval for picture n. In 12-bit, 66 ms can plan picture 3 too late at the
 * fastest shutter speeds, and less than that is too early at 1/30 s. The first
 * three pictures get a little more than the others: if picture 2 cannot be
 * shortened, picture 3 still has time for its settings. */
static u32 target_ms(u32 format,u32 n)
{
    if (format==RAW14) return 82;
    return !fast_shutter() ? 66 : n<=3 ? 65 : 62;
}

/* Both interval helpers tail-branch here. Keep the rate enum, native zero
 * result, and all non-release consumers (including metadata) intact. */
__attribute__((naked,aligned(4)))
static u32 native_interval(u32 rate,u32 depth,u32 silent)
{
    __asm__ volatile(".inst.w 0xe92d41f0\n ldr.w pc,[pc,#0]\n .word 0x1035a7d7");
}

static u32 interval(u32 rate,u32 depth,u32 silent)
{
    u32 caller=(u32)__builtin_return_address(0)&~1u;
    u32 stock=native_interval(rate,depth,silent);
    if (!silent) return mechanical_hplus_interval(caller,rate,depth,stock);
    if (caller!=0x1022b576u && caller!=0x1022b59cu &&
        caller!=0x1022cd58u && caller!=0x1022cd88u) return stock;
    u32 begins=LOAD(fresh),format=0;
    if (LOAD(held) && hplus_enabled(HPLUS_SILENT) && (begins || (LOAD(active) && LOAD(trim_rows))))
        format=release_profile(rate,depth,silent,stock);
    if (!format || !LOAD(held)) {
        STORE(offered,0);
        hplus_turns(0);
        return stock;
    }
    /* FX JPEG uses the same 12-bit sensor input as RAW + JPEG. The
     * timing hooks still check the first full or split DMA and sensor mode
     * before advancing a later frame. Leave other layouts on native timing. */
    int ready=z72_subject_af_reserve_for_burst();
    u32 quality=CALL(0x1034ffbfu,u32,u32)(0x161a);
    int jpeg12=quality==3 && format==RAW12;
    if ((quality>1 && !jpeg12) || z72_photo_property(0x169e)!=0) {
        STORE(offered,0);
        u32 target=ready && LOAD(held) && hplus_room() ? (format==RAW12 ? 66u : 82u) : stock;
        hplus_turns(LOAD(held));
        hplus_record(HPLUS_SILENT,stock,target);
        return target;
    }
    /* With few free buffers the camera can give the second processor two
     * pictures in a row. Before that happens, go back to the stock pace
     * until the next press. */
    /* A stock first interval can still seed the timing history. If the peer
     * is busy on a later frame, stop shortening for this press. */
    if (!begins && (!ready || !hplus_room())) format=0;
    u32 target=ready && format ? target_ms(format,begins ? 1u : LOAD(requests)+1u) : stock;
    STORE(offered,format ? format|target<<8 : 0);
    hplus_turns(format);
    hplus_record(HPLUS_SILENT,stock,target);
    return target;
}

/* The normal and alternate still request builders both supply this layout. */
__attribute__((naked,aligned(4)))
static u32 native_request(u32 packet,u32 callback)
{
    __asm__ volatile(".inst.w 0xe92d43fe\n ldr.w pc,[pc,#0]\n .word 0x10328d3b");
}

static u32 request(u32 packet,u32 callback)
{
    u32 caller=(u32)__builtin_return_address(0)&~1u;
    if (caller==0x103eb408u || caller==0x103f10e0u) {
        u32 n=WORD(packet+8);
        u32 offer=__atomic_exchange_n(&offered,0,__ATOMIC_ACQ_REL),format=offer&255u,target=offer>>8;
        int eligible=format && LOAD(held) && hplus_enabled(HPLUS_SILENT) && n &&
            caller==0x103eb408u && callback==0x103e9d25u &&
            WORD(packet+0x34)==target && WORD(packet+0x38)==target &&
            BYTE(packet+0x2c)==1 && BYTE(packet+0x2d)==2;
        STORE(candidate,0);
        if (n==1) {
            STORE(active,0);
            if (eligible && __atomic_exchange_n(&fresh,0,__ATOMIC_ACQ_REL)) {
                reset_timing(format);
                STORE(profile,format);
                STORE(confirmed,0);
                STORE(selected,0);
                STORE(requests,1);
                STORE(active,1);
            }
        } else if (eligible && LOAD(active) && format==LOAD(profile) && LOAD(requests)==n-1) {
            CALL(0x10361035u,void,void *,u32)(&FRAME(n),sizeof(FRAME(n)));
            STORE(requests,n);
            if (n>=3) prepare_next(n);
            STORE(candidate,1);
        } else {
            STORE(active,0);
        }
    }
    return native_request(packet,callback);
}

/* Keep the native flag lock, bit consumption and queue dispatch. */
__attribute__((naked,aligned(4)))
static u32 native_arrival(u32 bits)
{
    __asm__ volatile(".inst.w 0xe92d43f8\n ldr.w pc,[pc,#0]\n .word 0x1031eac3");
}

static u32 arrival(u32 bits)
{
    u32 token=LOAD(active),caller=(u32)__builtin_return_address(0)&~1u;
    u32 shot=WORD(SHOT);
    if (token && caller==0x10326eeau && shot>=2 && LOAD(held)) {
        u32 expected=token;
        /* A request can precede the previous RAW tail. Check the tail here,
         * after native deferral, before selecting the next callback condition. */
        if (__atomic_compare_exchange_n(&candidate,&expected,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE) &&
            LOAD(requests)==shot && LOAD(confirmed)==shot-1 && LOAD(trim_rows) &&
            LOAD(FRAME(shot-1).timing.dma) && ordinary(&FRAME(shot-1).timing) &&
            bits==0x114400u && !WORD(FLAGS) && !WORD(RETIRED) && !WORD(DEFERRED) &&
            WORD(OWNER) && WORD(OWNER)!=LOAD(last_owner) && WORD(COMPLETION)==0x103e9d25u &&
            WORD(RELEASE+8)==0x20000u && !WORD(RELEASE+0x2c) &&
            !WORD(0xb25519b8u) && !z72_photo_powering_off() && LOAD(active)==token) {
            STORE(selected,shot);
            bits=0x118400u;
        }
    }
    return native_arrival(bits);
}

/* Native 0x10230030 finalizes the owner's metadata immediately before
 * the RAW notice. Leave its callback slot and LR intact for shutter sound. */
static u32 photo_tail(u32 work,u32 owner)
{
    u32 result=CALL(0x1023c315u,u32,u32,u32)(work,owner);
    if (ram(owner,0x470)) log_tail(owner);
    u32 n=LOAD(confirmed)+1;
    if (!LOAD(active) || !ram(owner,0x470) || WORD(OWNER)!=owner)
        return result;
    u32 seq=WORD(owner);
    u32 desc=WORD(owner+(WORD(owner+0x30c) ? 0x310u : 0x46cu));
    if (!seq || !ram(desc,0x38) || WORD(desc+0x28)!=0x15902060u ||
        WORD(desc+0x24)>>16!=(LOAD(profile)==RAW14 ? 14512u : 12432u)) return result;
    int matched=n==1 ? LOAD(requests)==1 && WORD(SHOT)==1 && WORD(FLAGS)==0x11439eu :
        LOAD(selected)==n && LOAD(requests)==n+1 && WORD(SHOT)==n+1 &&
        seq==LOAD(last_seq)+1 && WORD(FLAGS)==0x11039eu && !WORD(RETIRED) && WORD(DEFERRED)==1;
    if (matched && LOAD(FRAME(n).timing.dma)) {
        FRAME(n).timing.tail=micros();
        STORE(last_owner,owner);
        STORE(last_seq,seq);
        STORE(confirmed,n);
    }
    return result;
}

static const struct {
    struct z72_inline_site site;
    u32 target;
} calls[]={
    {{0x10230030u,0xf970f00cu,0xfc5ff005u,0x100ff900u},(u32)photo_tail},
    {{0x1020a9bau,0xfb3bf156u,0xa8082120u,0x100ff908u},(u32)dma_irq},
    {{0x102d7ab2u,0xff60f002u,0x0405ea40u,0x100ff910u},(u32)program},
    {{0x1026cb86u,0xfaa1f06cu,0xfb23f7ffu,0x100ff918u},(u32)drive},
    {{0x102d863eu,0xf861f099u,0xf1092101u,0x100ff920u},(u32)timer_setup},
    {{0x102d87b0u,0xf9c7f002u,0x0506ea40u,0x100ff928u},(u32)receiver},
    {{0x10395f58u,0xf9d7f003u,0x0302e9ddu,0x100ff930u},(u32)receiver_time},
    {{0x1023c90eu,0xfc95f7cfu,0xe7c94620u,0x100ff938u},(u32)dma_start},
    {{0x1039a31cu,0xfff5f7feu,0x0208e9ddu,0x100ff940u},(u32)initial_time},
    {{0x102d91a0u,0xf9bff026u,0xbdfe4320u,0x100ff948u},(u32)sensor_stop}
};
static const struct {
    struct z72_inline_site site;
    u32 target;
} entries[]={
    {{0x10328d36u,0x43fee92du,0x46892600u,0x100ff950u},(u32)request},
    {{0x1031eabeu,0x43f8e92du,0x48904605u,0x100ff958u},(u32)arrival}
};
static const struct z72_inline_site interval_entry={0x1035a7d2u,0x41f0e92du,0x46162400u,0x100ff960u};

/* Install once, publishing the interval entry last. Partial installs and
 * disabled settings leave all wrappers on the unmodified native path. */
int hplus_install(void)
{
    static u32 installed_calls,installed_entries;
    if (!z72_shutter_input_ready() || !z72_shutter_input_install()) return 0;
    while (installed_calls<sizeof(calls)/sizeof(calls[0])) {
        u32 i=installed_calls;
        if (z72_inline_call_install(&calls[i].site,calls[i].target)!=Z72_INLINE_READY) return 0;
        ++installed_calls;
    }
    while (installed_entries<sizeof(entries)/sizeof(entries[0])) {
        u32 i=installed_entries;
        if (z72_inline_entry_install(&entries[i].site,entries[i].target)!=Z72_INLINE_READY) return 0;
        ++installed_entries;
    }
    static u32 installed_interval;
    if (!hplus_turns_install()) return 0;
    if (!installed_interval && z72_inline_entry_install(&interval_entry,(u32)interval)!=Z72_INLINE_READY) return 0;
    installed_interval=1;
    return 1;
}
