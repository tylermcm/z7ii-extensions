/* SPDX-License-Identifier: MIT */
/* Hold a button for another AF area and AF-ON. The area changes first, then
 * focusing starts. On release focusing stops, then the photographer's own
 * area comes back. */
#include "shortcut.h"
#include "diagnostics.h"
#include "photo_capture_state.h"
#include "../auto_capture/auto_capture.h"
#include "../trap_focus/trap.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define STORE(v,x) __atomic_store_n(&(v),(x),__ATOMIC_RELEASE)
#define COUNT(v) __atomic_add_fetch(&(v),1u,__ATOMIC_RELAXED)

/* One word names one press: counter, button, and whether it is still down. A
 * new press gets a new word, so a late reply to an old one does nothing. */
enum { DOWN=1u, BUTTON_SHIFT=1, BUTTON_MASK=15u, PRESS_SHIFT=5, SILENT_MS=2000, AF_ON_BUTTON=2 };
_Static_assert(Z72_F2_BUTTONS<=BUTTON_MASK,"Button number does not fit a press");
static u32 press,focusing; /* focusing is the press that may hold AF-ON. */
static u32 silent_since; /* Input task only. */
static u32 press_time,holds,refused,refused_reason,silent_releases,focus_delay;
enum { REFUSED_UNASSIGNED=1, REFUSED_FOCUS_MODE, REFUSED_AREA_LOCKED, REFUSED_AF_ON_ROLE, REFUSED_BUSY, REFUSED_AREA };

static u32 clock_ms(void) { return CALL(0x1062e59du,u32,void)(); }
static u32 button_of(u32 word) { return (word>>BUTTON_SHIFT)&BUTTON_MASK; }
int af_hold_down(void) { return (LOAD(press)&DOWN)!=0; }

static void let_go(u32 word)
{
    __atomic_compare_exchange_n(&press,&word,word&~DOWN,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
    trap_button_focus();
}

/* Reports about other keys can leave a held button out. Only its release edge
 * ends the hold, unless reports keep leaving it out for a long time. */
static void watch_release(u32 packet,u32 word)
{
    const u32 button=button_of(word);
    if (z72_f2_held(packet,button)) silent_since=0;
    else if (z72_f2_released(packet,button) || z72_f2_was_held(packet,button)) let_go(word);
    else {
        const u32 now=clock_ms();
        if (!silent_since) silent_since=now ? now : 1u;
        else if (now-silent_since>=SILENT_MS) {
            COUNT(silent_releases);
            let_go(word);
        }
    }
}

void af_hold_input(u32 packet)
{
    if (!packet) return;
    u32 word=LOAD(press);
    if (word&DOWN) watch_release(packet,word);
    if (!z72_f2_photo_context()) return;
    for (u32 button=0;button<Z72_F2_BUTTONS;++button) {
        /* The newest press wins. A tap that is already over does nothing. */
        if (!af_hold_target(button) || !z72_f2_pressed(packet,button) || !z72_f2_held(packet,button)) continue;
        silent_since=0;
        press_time=clock_ms();
        word=LOAD(press);
        STORE(press,(((word>>PRESS_SHIFT)+1u)<<PRESS_SHIFT)|(button<<BUTTON_SHIFT)|DOWN);
        trap_button_focus();
        return;
    }
}

/* Input task, every 10 ms while a button is down. A menu or movie mode ends
 * the hold. Playback and image review only pause focusing. */
int af_hold_wants_focus(void)
{
    const u32 word=LOAD(press);
    if (!(word&DOWN)) return 0;
    const unsigned menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    if (WORD(0xb25519b8u) || (menu>=1 && menu<=3) || auto_armed() || z72_photo_powering_off()) {
        u32 expected=word;
        __atomic_compare_exchange_n(&press,&expected,word&~DOWN,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
        return 0;
    }
    return LOAD(focusing)==word && !(playback>=1 && playback<=3) && !BYTE(0xb1821b18u);
}

/* Phase 2 is idle and 4 is focusing. The area stays put during an exposure. */
static int exposing(void)
{
    const unsigned phase=BYTE(0xb23f6a80u);
    return (phase!=2 && phase!=4) || BYTE(0xb1869364u) || BYTE(0xb1869365u) || BYTE(0xb186936bu) ||
           WORD(0xb18693a8u) || WORD(0xb18693acu);
}

/* Software AF-ON does whatever the AF-ON button is set to. These are the
 * values with their own row in its f2 list; all others mean AF-ON. */
static int af_on_reassigned(void)
{
    const u32 role=z72_f2_native_assignment(AF_ON_BUTTON);
    return !role || (role>=4 && role<=8) || role==0x19 || role==0x2a || role==0x4e;
}

static u32 refusal(u32 button)
{
    if (!z72_f2_active_target(&af_hold_action,button)) return REFUSED_UNASSIGNED;
    const u32 focus=CALL(0x1063c7d5u,u32,u32)(0x56b);
    if (focus!=1 && focus!=2) return REFUSED_FOCUS_MODE;
    if (CALL(0x10580591u,u32,u32,u32)(0x44,0)) return REFUSED_AREA_LOCKED;
    if (af_on_reassigned()) return REFUSED_AF_ON_ROLE;
    return auto_armed() || !trap_available() ? REFUSED_BUSY : 0;
}

void af_hold_update(void)
{
    if (!z72_f2_photo_context()) return;
    z72_photo_af_borrow_update();
    const u32 word=LOAD(press);
    if (!(word&DOWN) && !z72_photo_af_borrowed()) return;
    if (CALL(0x106355a1u,u32,void)() || exposing()) return;
    if ((word&DOWN) && LOAD(focusing)==word) return;
    /* AF-ON from an earlier press must be up before the area changes. */
    if (trap_button_focus_down()) return;
    if (!(word&DOWN)) {
        (void)z72_photo_af_give_back();
        return;
    }
    u32 reason=refusal(button_of(word));
    if (!reason) {
        const enum z72_photo_af_borrow result=z72_photo_af_borrow(af_hold_target(button_of(word)));
        if (result==Z72_AF_BORROW_WAIT) return;
        if (result==Z72_AF_BORROW_READY) {
            STORE(focus_delay,clock_ms()-LOAD(press_time));
            COUNT(holds);
            STORE(focusing,word);
            trap_button_focus();
            return;
        }
        reason=REFUSED_AREA;
    }
    COUNT(refused);
    STORE(refused_reason,reason);
    let_go(word);
}

static void collect(struct z72_diagnostic_log *log)
{
    z72_diagnostics_u32(log,"holds",LOAD(holds));
    z72_diagnostics_u32(log,"refused",LOAD(refused));
    z72_diagnostics_u32(log,"refused_reason",LOAD(refused_reason));
    z72_diagnostics_u32(log,"press_to_focus_ms",LOAD(focus_delay));
    z72_diagnostics_u32(log,"released_without_edge",LOAD(silent_releases));
    z72_diagnostics_u32(log,"af_on_role",z72_f2_native_assignment(AF_ON_BUTTON));
    z72_diagnostics_u32(log,"borrowed",(u32)z72_photo_af_borrowed());
}
const struct z72_diagnostics_source af_hold_diagnostics={"af_area_hold",collect};
