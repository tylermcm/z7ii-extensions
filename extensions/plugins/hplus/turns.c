/* SPDX-License-Identifier: MIT */
/* Which processor takes each boosted picture, for every shutter type.
 * The stock order of seven sometimes gives the second processor two pictures in
 * a row. At a boosted pace it may not have finished the first one: the next
 * readout then stalls and can damage the picture. Take turns instead. */
#include "hplus.h"
#include "inline_call.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
#define STORE(x,v) __atomic_store_n(&(x),(v),__ATOMIC_RELEASE)

enum {
    SAME_BURST_US=250000, /* a 14-bit H+ frame can itself take over 125 ms */
    SECOND=0, MAIN=1, MAIN_BUFFERS=0, SECOND_BUFFERS=0x50,
    ROOM=1, ON_SECOND=2, FLAGS=3
};

/* boosted: when a boosted picture was last asked for, or 0. dealt: when a
 * picture got its processor, with the flags above in its low bits. */
static u32 boosted,dealt;

void hplus_new_press(void)
{
    STORE(boosted,0);
    STORE(dealt,0);
}

void hplus_turns(u32 on)
{
    STORE(boosted,on ? micros()|1u : 0);
}

int hplus_boosted(void)
{
    u32 start=LOAD(boosted);
    /* Use the same nonzero tick representation as the writer, including
     * when both release queries happen in the same microsecond. */
    return start && (micros()|1u)-start<SAME_BURST_US;
}

static u32 previous(void)
{
    u32 last=LOAD(dealt);
    return micros()-(last&~(u32)FLAGS)<SAME_BURST_US ? last&FLAGS : 0;
}

int hplus_room(void) { return previous()&ROOM; }

/* The caller still picks the other side if this one has fewer than two free
 * buffers. That could again make it two in a row, so both boosts go back to the
 * stock interval while there is still room on both sides. */
__attribute__((used,noinline)) static u32 take_turns(u32 counter,u32 bytes)
{
    u32 last=previous(),boost=(u32)hplus_boosted();
    u32 side=boost ? !(counter&1u) : CALL(0x103aea0fu,u32,u32)(counter);
    if (last&ON_SECOND) side=MAIN;      /* also when the boost ends within a burst */
    if (!boost) {
        STORE(dealt,0);
        return side;
    }
    u32 main=CALL(0x1030daf5u,u32,u32,u32)(MAIN_BUFFERS,bytes);
    u32 second=CALL(0x1030daf5u,u32,u32,u32)(SECOND_BUFFERS,bytes);
    u32 flags=main>=4 && second>=3 ? ROOM : 0;
    if (side==SECOND || main<2) flags|=ON_SECOND;
    STORE(dealt,(micros()&~(u32)FLAGS)|flags);
    return side;
}

/* r0 is the picture counter, r6 the size of one RAW buffer. */
__attribute__((naked)) static u32 take_turns_entry(void)
{
    __asm__ volatile("mov r1,r6\n b.w take_turns");
}

static const struct z72_inline_site order={
    .site=0x103d1eccu,.original=0xfd9ff7dcu,.continuation=0x46310004u,.island=0
};

int hplus_turns_install(void)
{
    static u32 installed;
    if (!installed && z72_inline_call_install(&order,(u32)take_turns_entry)!=Z72_INLINE_READY) return 0;
    installed=1;
    return 1;
}
