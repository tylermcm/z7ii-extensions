/* SPDX-License-Identifier: MIT */
/* Hold a button for another AF area and AF-ON. The area changes first, then
 * focusing starts. On release focusing stops, then the photographer's own
 * area comes back. */
#include "shortcut.h"
#include "diagnostics.h"
#include "af_mode.h"
#include "photo_capture_state.h"
#include "photo_release.h"
#include "services.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(volatile unsigned char *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define STORE(v,x) __atomic_store_n(&(v),(x),__ATOMIC_RELEASE)
#define COUNT(v) __atomic_add_fetch(&(v),1u,__ATOMIC_RELAXED)

/* One word names one press: counter, button, and whether it is still down. A
 * new press gets a new word, so a late reply to an old one does nothing. */
enum { DOWN=1u, BUTTON_SHIFT=1, BUTTON_MASK=15u, PRESS_SHIFT=5, AF_ON_BUTTON=2 };
_Static_assert(Z72_F2_BUTTONS<=BUTTON_MASK,"Button number does not fit a press");
#define KEYS_KNOWN 0x80000000u
static u32 press,focusing; /* focusing is the press that may hold AF-ON. */
static u32 physical; /* Keys that are down, or zero before the first report. */
static u32 press_time,holds,refused,refused_reason,ended_by_key,focus_delay;
enum { REFUSED_UNASSIGNED=1, REFUSED_FOCUS_MODE, REFUSED_AREA_LOCKED, REFUSED_AF_ON_ROLE, REFUSED_BUSY, REFUSED_AREA };

static u32 clock_ms(void) { return CALL(0x1062e59du,u32,void)(); }
static u32 button_of(u32 word) { return (word>>BUTTON_SHIFT)&BUTTON_MASK; }
int af_hold_down(void) { return (LOAD(press)&DOWN)!=0; }

/* A press whose area and focusing are still to come. */
int af_hold_starting(void)
{
    const u32 word=LOAD(press);
    return (word&DOWN) && LOAD(focusing)!=word && !z72_photo_af_borrowed();
}

static void let_go(u32 word)
{
    __atomic_compare_exchange_n(&press,&word,word&~DOWN,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
    trap_button_focus();
}

/* The physical keys, before f2 roles and dials change the report. Every report
 * has all keys here, while the later one can leave a held button out. */
void af_hold_raw(u32 packet)
{
    u32 keys=KEYS_KNOWN;
    for (u32 button=0;button<Z72_F2_BUTTONS;++button)
        if (z72_f2_held(packet,button)) keys|=1u<<button;
    STORE(physical,keys);
}

void af_hold_input(u32 packet)
{
    if (!packet) return;
    u32 word=LOAD(press);
    if ((word&DOWN) && !z72_f2_held(packet,button_of(word)) &&
        (z72_f2_released(packet,button_of(word)) || z72_f2_was_held(packet,button_of(word)))) let_go(word);
    if (!z72_f2_photo_view_or_review()) return;
    for (u32 button=0;button<Z72_F2_BUTTONS;++button) {
        /* The newest press wins. A tap that is already over does nothing. */
        if (!z72_f2_pressed(packet,button) || !z72_f2_held(packet,button) ||
            !z72_f2_active_target(&af_hold_action,button)) continue;
        word=LOAD(press);
        /* After a dial role gives Fn1 or Fn2 back, a held key can look new. */
        if ((word&DOWN) && button_of(word)==button) continue;
        press_time=clock_ms();
        STORE(press,(((word>>PRESS_SHIFT)+1u)<<PRESS_SHIFT)|(button<<BUTTON_SHIFT)|DOWN);
        trap_button_focus();
        return;
    }
}

/* A release report can get lost. The key itself has the last word. It can also
 * be up just before its report arrives, so the count is not one of losses. */
static int still_held(u32 button)
{
    const u32 keys=LOAD(physical);
    if (!keys || (keys&(1u<<button))) return 1;
    COUNT(ended_by_key);
    return 0;
}

/* Pre-capture and Auto capture work the shutter and AF-ON themselves. */
static int capture_busy(void)
{
    return (z72_services->auto_armed && z72_services->auto_armed()) ||
           (z72_services->pre_capture_on && z72_services->pre_capture_on());
}

/* Input task, every 10 ms while a button is down. A menu or movie mode ends
 * the hold. Playback and image review only pause focusing. A C30, C60 or C120
 * burst uses movie mode too, but keeps the photo area and the hold. */
int af_hold_wants_focus(void)
{
    const u32 word=LOAD(press);
    if (!(word&DOWN)) return 0;
    const unsigned menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    if ((WORD(0xb25519b8u) && !z72_c_photo_settings()) || (menu>=1 && menu<=3) || capture_busy() || z72_photo_powering_off() ||
        !still_held(button_of(word))) {
        u32 expected=word;
        __atomic_compare_exchange_n(&press,&expected,word&~DOWN,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
        return 0;
    }
    return LOAD(focusing)==word && !(playback>=1 && playback<=3) && !BYTE(0xb1821b18u);
}

/* Phase 2 is idle and 4 is focusing. The area stays put during an exposure
 * and between the shots of a trap-focus burst. */
static int exposing(void)
{
    const unsigned phase=BYTE(0xb23f6a80u);
    return trap_burst_busy() || (phase!=2 && phase!=4) || BYTE(0xb1869364u) || BYTE(0xb1869365u) || BYTE(0xb186936bu) ||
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
    return capture_busy() || !trap_available() ? REFUSED_BUSY : 0;
}

/* While a picture is shown the area can go back at once, so that it is right
 * when the camera is turned off there. Magnified view waits. */
static int showing_picture(void)
{
    const unsigned playback=BYTE(0xb1828174u);
    return WORD(0xb181dabcu) || (playback>=1 && playback<=3);
}

void af_hold_update(void)
{
    const int live=z72_f2_photo_context();
    /* AF-ON from an earlier press must be up before the area changes. */
    const int idle=!CALL(0x106355a1u,u32,void)() && !exposing() && !trap_button_focus_down();
    z72_photo_af_borrow_update(live && idle);
    const u32 word=LOAD(press);
    if (!idle || (!(word&DOWN) && !z72_photo_af_borrowed())) return;
    if ((word&DOWN) && LOAD(focusing)==word) return;
    if (!(word&DOWN)) {
        if (live || showing_picture()) (void)z72_photo_af_give_back();
        return;
    }
    if (!live) return;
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
    z72_diagnostics_u32(log,"ended_by_key",LOAD(ended_by_key));
    z72_diagnostics_u32(log,"af_on_role",z72_f2_native_assignment(AF_ON_BUTTON));
    z72_diagnostics_u32(log,"borrowed",(u32)z72_photo_af_borrowed());
}
const struct z72_diagnostics_source af_hold_diagnostics={"af_area_hold",collect};
