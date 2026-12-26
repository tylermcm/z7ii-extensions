/* SPDX-License-Identifier: MIT */
#include "photo_af.h"
#include "display_state.h"
#include "inline_call.h"
#define WORD Z72_DISPLAY_WORD
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))


enum {
    AF_DIAL_MODE=0xb1811ee9u, AF_DIAL_AF_MODE=12,
    AF_DIAL_TASK=0xb1f7cf00u, AF_DIAL_TASK_NATIVE=0x1029ee75u,
    AF_DIAL_ROWS=0xb1816c9cu, AF_DIAL_STOCK=14,
    AF_DIAL_OVERLAY=0xb182389cu, AF_DIAL_OVERLAY_ALT=0xb18238c0u,
    AF_DIAL_OVERLAY_NATIVE=0x104ec0a3u, AF_DIAL_OVERLAY_ALT_NATIVE=0x104ec125u,
    AF_DIAL_UPDATE_OFFSET=0x1c, AF_DIAL_UNUSED=0x7fffffffu
};

/* Patch only the packet handler's AF-mode call. Its return instructions
 * also serve the empty packet and the other dial route. The island uses
 * the last aligned block of the zero padding before the service image. */
static const struct z72_inline_site af_dial_call={
    .site=0x102a5a40u,.original=0xfb0bf7f7u,.continuation=0xbd7c4628u,.island=0x100fffc0u
};

static int af_dial_pending;
static z72_u32 af_dial_waiting=1;

static z72_u32 af_dial_photo(void)
{
    z72_u32 app=*(volatile unsigned char *)0xb1821b18u;
    if (app && app!=0x18 && app!=0x1a) return 0;
    z72_u32 active=WORD(0xb202f728u+4*app);
    return !WORD(0xb25519b8u) && !CALL(0x1063c7d5u,z72_u32,z72_u32)(0x168c) &&
        active==(!app ? 0xb1821b1cu : app==0x18 ? AF_DIAL_OVERLAY : AF_DIAL_OVERLAY_ALT);
}

static void af_dial_dispatch(int main,int sub)
{
    if (*(volatile unsigned char *)AF_DIAL_MODE==AF_DIAL_AF_MODE && af_dial_photo()) {
        if (z72_photo_af_available_targets(0)) {
            z72_u32 swapped=CALL(0x10360bcfu,z72_u32,z72_u32)(0x1169)==1;
            int steps=swapped ? main : sub;
            if (steps) {
                /* The property worker keeps the focus-mode dial. The GUI task
                 * owns the AF area selection and SD configuration. */
                CALL(0x1029c951u,void,int,int)(swapped ? 0 : main,swapped ? sub : 0);
                __atomic_fetch_add(&af_dial_pending,steps,__ATOMIC_RELEASE);
                return;
            }
        }
    }
    CALL(0x1029d05bu,void,int,int)(main,sub);
}

static void af_dial_update(void)
{
    int steps=__atomic_exchange_n(&af_dial_pending,0,__ATOMIC_ACQ_REL);
    if (!steps || !af_dial_photo()) return;
    z72_u32 ids[Z72_AF_MAX-Z72_AF_NATIVE];
    z72_u32 extras=z72_photo_af_available_targets(ids);
    if (!extras) return;
    const volatile z72_u32 (*rows)[4]=(const volatile z72_u32 (*)[4])AF_DIAL_ROWS;
    z72_u32 area=CALL(0x1063c7d5u,z72_u32,z72_u32)(0x56c);
    z72_u32 selected=z72_photo_af_selected_target();
    if (selected==Z72_AF_WIDE_S) area=3;
    z72_u32 wide=CALL(0x1063c7d5u,z72_u32,z72_u32)(0x58a);
    z72_u32 automatic=CALL(0x1063c7d5u,z72_u32,z72_u32)(0x58b);
    z72_u32 count=AF_DIAL_STOCK+extras, choices=extras;
    z72_u32 enabled=((1u<<extras)-1u)<<AF_DIAL_STOCK;
    z72_u32 current=count;
    for (z72_u32 row=0;row<AF_DIAL_STOCK;++row) {
        if (rows[row][3]) {
            enabled|=1u<<row;
            ++choices;
        }
        if (rows[row][0]==area && (rows[row][1]==AF_DIAL_UNUSED || rows[row][1]==wide) &&
            (rows[row][2]==AF_DIAL_UNUSED || rows[row][2]==automatic)) current=row;
    }
    for (z72_u32 i=0;i<extras;++i)
        if (selected==ids[i]) current=AF_DIAL_STOCK+i;
    if (current==count) return;
    z72_u32 next=current;
    z72_u32 stride=steps<0 ? count-1 : 1;
    z72_u32 moves=steps<0 ? 0u-(z72_u32)steps : (z72_u32)steps;
    /* A disabled current row still needs one detent to reach the ring. */
    z72_u32 first=!(enabled&(1u<<current)),rounds;
    moves-=first;
    __asm__ (".arch_extension idiv\n\tudiv %0,%1,%2" : "=r"(rounds) : "r"(moves),"r"(choices));
    moves-=rounds*choices;
    moves+=first;
    for (z72_u32 move=0;move<moves;++move) {
        do {
            next+=stride;
            if (next>=count) next-=count;
        } while (!(enabled&(1u<<next)));
    }
    if (next==current) return;
    if (next>=AF_DIAL_STOCK) {
        z72_photo_af_select(ids[next-AF_DIAL_STOCK]);
    } else if (z72_photo_af_leave_extensions()) {
        z72_u32 target=rows[next][0];
        z72_u32 subject=target==4 ? rows[next][1] : target==6 ? rows[next][2] : 0;
        CALL(0x10601c37u,void,z72_u32)(100*target+subject);
    }
}

static void af_dial_overlay_update(void)
{
    af_dial_update();
    CALL(AF_DIAL_OVERLAY_NATIVE,void,void)();
}

static void af_dial_overlay_alt_update(void)
{
    af_dial_update();
    CALL(AF_DIAL_OVERLAY_ALT_NATIVE,void,void)();
}

static void af_dial_install(void)
{
    z72_u32 task=WORD(AF_DIAL_TASK);
    if (!task || !WORD(AF_DIAL_OVERLAY+AF_DIAL_UPDATE_OFFSET) ||
        !WORD(AF_DIAL_OVERLAY_ALT+AF_DIAL_UPDATE_OFFSET)) return;
    if (task!=AF_DIAL_TASK_NATIVE ||
        WORD(AF_DIAL_OVERLAY+AF_DIAL_UPDATE_OFFSET)!=AF_DIAL_OVERLAY_NATIVE ||
        WORD(AF_DIAL_OVERLAY_ALT+AF_DIAL_UPDATE_OFFSET)!=AF_DIAL_OVERLAY_ALT_NATIVE) {
        af_dial_waiting=0;
        return;
    }
    enum z72_inline_result result=z72_inline_call_install(&af_dial_call,(z72_u32)af_dial_dispatch);
    if (result==Z72_INLINE_BUSY) return;
    af_dial_waiting=0;
    if (result==Z72_INLINE_READY) {
        WORD(AF_DIAL_OVERLAY+AF_DIAL_UPDATE_OFFSET)=(z72_u32)af_dial_overlay_update;
        WORD(AF_DIAL_OVERLAY_ALT+AF_DIAL_UPDATE_OFFSET)=(z72_u32)af_dial_overlay_alt_update;
    }
}

void z72_photo_af_dial_update(void)
{
    if (z72_photo_af_count()==Z72_AF_NATIVE) return;
    if (af_dial_waiting) af_dial_install();
    af_dial_update();
}
