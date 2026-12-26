/* SPDX-License-Identifier: MIT */
#include "native.h"
#include "display_state.h"
#include "inline_call.h"
#include "raw_input.h"

typedef z72_u32 u32;
#define WORD Z72_DISPLAY_WORD
#define BYTE Z72_DISPLAY_BYTE

enum {
    FN1_PROPERTY=0x1145, FN2_PROPERTY=0x114a, FN_PROPERTY_COUNT=5,
    FN_MASK=0x4000, LANE_COUNT=2, INPUT_PACKET=0xb1f7a5acu
};
static const struct z72_inline_site dial_site={
    .site=0x1029eee0u,.original=0xfca0f7ffu,.continuation=0x0f00f1b8u,.island=0x100fff10u
};
static const struct z72_inline_site my_menu_site={
    .site=0x1065434eu,.original=0x41f0e92du,.continuation=0x4604b086u,.island=0x100ffcd8u
};
static const u32 dial_rows[LANE_COUNT]={0xb1817c24u,0xb1818000u};
static u32 property_installed,dial_installed,my_menu_installed,my_menu_failed,install_failed,installed;
static u32 claimed,cancelled,source_keys[LANE_COUNT],projections[LANE_COUNT],borrowed;
static u32 dial_bindings[LANE_COUNT],dial_refresh;
static u32 menu_button,menu_action,menu_switches,menu_pending;

int z72_fn_ready(void)
{
    return __atomic_load_n(&installed,__ATOMIC_ACQUIRE)!=0;
}

u32 z72_fn_borrowed(void)
{
    return __atomic_load_n(&borrowed,__ATOMIC_ACQUIRE);
}

static int dial_role(u32 role)
{
    return role>=0x1a && role<=0x29;
}

u32 z72_fn_dial_borrowed(u32 borrowed_slots)
{
    u32 buttons=0;
    for (u32 slot=0;slot<LANE_COUNT;++slot) {
        u32 bit=1u<<slot;
        if (!(borrowed_slots&bit)) continue;
        u32 binding=__atomic_load_n(&projections[slot],__ATOMIC_ACQUIRE);
        u32 role=(binding&Z72_FN_ROLE_MASK)-1;
        if (dial_role(role)) buttons|=bit;
    }
    return buttons;
}

static int playback_context(void)
{
    u32 playback=BYTE(0xb1828174u);
    return playback>=1 && playback<=3;
}

static int photo_without_menu(void)
{
    u32 menu=BYTE(0xb1824f0cu);
    return !WORD(0xb25519b8u) && !(menu>=1 && menu<=3);
}

static int photo_mode(void)
{
    return photo_without_menu() && !BYTE(0xb202be70u);
}

static u32 menu_action_for(u32 binding)
{
    if (binding==Z72_FN_MY_MENU+1) return 1;
    return binding==Z72_FN_MY_MENU_TOP+1 ? 2 : 0;
}

z72_u32 z72_fn_menu_switches(u32 packet)
{
    if (packet!=INPUT_PACKET) return 0;
    if (menu_switches==1)
        __atomic_store_n(&menu_pending,menu_action,__ATOMIC_RELEASE);
    return menu_switches;
}

static void capture_menu_button(u32 packet,int shooting)
{
    menu_switches=0;
    if (!shooting || z72_f2_pressed(packet,Z72_F2_DELETE_BUTTON))
        __atomic_store_n(&menu_pending,0,__ATOMIC_RELEASE);
    if (!menu_button && shooting) {
        for (u32 button=Z72_F2_NATIVE_BUTTONS;button<Z72_F2_BUTTONS;++button) {
            if (!z72_f2_pressed(packet,button)) continue;
            u32 action=menu_action_for(z72_f2_active_target(&z72_fn_action,button));
            if (action) {
                menu_button=button;
                menu_action=action;
                break;
            }
        }
    }
    if (!menu_button) return;
    u32 held=z72_f2_held(packet,menu_button);
    /* The APPLV copy uses Delete as the menu request's input edge. Keep the
     * source switch out of all native packets through its release. */
    if (shooting)
        menu_switches=held|(z72_f2_was_held(packet,menu_button)<<1);
    z72_f2_clear_key((u32 *)packet,menu_button);
    if (!held) menu_button=0;
}

__attribute__((naked)) static int native_my_menu(u32 packet __attribute__((unused)))
{
    __asm volatile("push.w {r4-r8,lr}\n ldr.w pc, 1f\n .p2align 2\n"
                   "1: .word 0x10654353");
}

static int my_menu_stage(u32 packet)
{
    int handled=native_my_menu(packet);
    if (!z72_f2_pressed(packet,Z72_F2_DELETE_BUTTON)) return handled;
    u32 action=__atomic_exchange_n(&menu_pending,0,__ATOMIC_ACQ_REL);
    if (handled || !action || !z72_f2_photo_context())
        return handled;
    /* APPLV carries the current input at +0 and the preceding input at
     * +0x174. Use the same conflicts and transition checks as stock Fn. */
    if ((WORD(packet+0x178)&0xfff3fcffu) || WORD(packet+0x18c) || WORD(packet+0x1a0) ||
        BYTE(packet+0x4a4)==1) return 0;
    if (!((int (*)(u32))0x10698197u)(action) ||
        !((int (*)(u32))0x10620aebu)(action)) return 0;
    ((void (*)(u32))0x1062e601u)(action);
    return 1;
}

static void set_fn_state(u32 *packet,u32 slot,int now,int before)
{
    u32 *group=packet+(slot ? 0x2c : 4)/4;
    z72_f2_clear_key(packet,slot);
    if (now) group[0]|=FN_MASK;
    if (before) group[1]|=FN_MASK;
    if (now!=before) {
        group[2]|=FN_MASK;
        group[now ? 3 : 4]|=FN_MASK;
    }
}

static void map_packet(u32 packet)
{
    u32 *out=(u32 *)packet;
    u32 eligible=0,live=0,bindings[Z72_F2_EXTRA_BUTTONS]={0};
    u32 available=0,occupied=0;
    u32 last=z72_fn_borrowed();
    int photo_session=photo_without_menu(),playback=playback_context();
    int review=WORD(0xb181dabcu)!=0,shooting=z72_f2_photo_context();
    int photo=photo_session && !BYTE(0xb202be70u);
    int dial_context=photo_session && !playback && !review;
    if (my_menu_installed) capture_menu_button(packet,shooting);
    for (u32 index=0;index<Z72_F2_EXTRA_BUTTONS;++index) {
        u32 button=Z72_F2_NATIVE_BUTTONS+index,bit=1u<<index;
        if (z72_f2_held(packet,button)) live|=bit;
        if (!(live&bit)) continue;
        u32 binding=z72_f2_active_target(&z72_fn_action,button);
        if (!binding) continue;
        if (my_menu_installed && menu_action_for(binding)) continue;
        u32 role=(binding&Z72_FN_ROLE_MASK)-1;
        int nav=button>=Z72_F2_UP_BUTTON;
        /* These playback assignments are forwarded as APPLV playback-button events. */
        if (role==Z72_FN_PLAYBACK && (nav || button==Z72_F2_PLAY_BUTTON ||
                                          button==Z72_F2_RELEASE_BUTTON)) continue;
        int dial=dial_role(role);
        int image=!nav && photo && z72_fn_image_role(role) && (playback || review);
        if ((shooting || image) && z72_f2_pressed(packet,button)) claimed|=bit;
        /* The adjustment overlay can change the live-view flags while held. */
        if (dial ? !dial_context : (nav && !shooting)) cancelled|=claimed&bit;
        if (!((claimed&~cancelled)&bit) || !role) continue;
        if (!dial && (!photo || (playback && !image))) continue;
        bindings[index]=binding;
        eligible|=bit;
    }

    /* Clear a physical source through its release, including across an app switch. */
    for (u32 index=0;index<Z72_F2_EXTRA_BUTTONS;++index)
        if (claimed&(1u<<index)) z72_f2_clear_key(out,Z72_F2_NATIVE_BUTTONS+index);
    claimed&=live;
    cancelled&=live;
    for (u32 slot=0;slot<LANE_COUNT;++slot) {
        u32 slot_bit=1u<<slot,old=source_keys[slot];
        if (old) {
            u32 bit=1u<<(old-1);
            int remains=!!(eligible&bit);
            if (!remains) source_keys[slot]=0;
            set_fn_state(out,slot,remains,1);
            occupied|=slot_bit;
            eligible&=~bit;
        } else {
            __atomic_store_n(&projections[slot],0,__ATOMIC_RELEASE);
            /* A physical press deferred behind the release still gets an edge. */
            if (last&slot_bit) set_fn_state(out,slot,z72_f2_held(packet,slot),0);
            if (!z72_f2_held(packet,slot) && !z72_f2_was_held(packet,slot))
                available|=slot_bit;
        }
    }
    for (u32 index=0;index<Z72_F2_EXTRA_BUTTONS && available;++index) {
        if (!(eligible&(1u<<index))) continue;
        u32 slot=__builtin_ctz(available),slot_bit=1u<<slot;
        available&=~slot_bit;
        occupied|=slot_bit;
        source_keys[slot]=index+1;
        __atomic_store_n(&projections[slot],bindings[index],__ATOMIC_RELEASE);
        set_fn_state(out,slot,1,0);
    }
    __atomic_store_n(&borrowed,occupied,__ATOMIC_RELEASE);
}

static void refresh_dial(u32 slot,u32 binding)
{
    u32 row=dial_rows[slot];
    /* The native incremental refresh clears unmatched modes before lookup. */
    BYTE(row+0x14)=0;
    BYTE(row+0x38)=0;
    __atomic_store_n(&dial_refresh,(binding<<2)|(slot+1),__ATOMIC_RELEASE);
    ((void (*)(u32,u32,u32))0x1029ec47u)(row,1,2*slot);
    __atomic_store_n(&dial_refresh,0,__ATOMIC_RELEASE);
}

static void dial_stage(u32 packet)
{
    u32 remapped=z72_fn_borrowed(),released=0;
    for (u32 slot=0;slot<LANE_COUNT;++slot) {
        u32 bit=1u<<slot,previous=dial_bindings[slot];
        int held=z72_f2_held(packet,slot),was_held=z72_f2_was_held(packet,slot);
        u32 release_edge=WORD(packet+(slot ? 0x3cu : 0x14u))&FN_MASK;
        /* Reports from other input groups can omit both Fn states. */
        if (previous && !held && !was_held && !release_edge) continue;
        /* Only a press can acquire a projection. A queued release uses its
         * press's binding even if the native queue merged the edge bits. */
        u32 binding=(was_held || release_edge) ? previous : 0;
        if (held && !was_held && !binding && (remapped&bit)) {
            u32 chosen=__atomic_load_n(&projections[slot],__ATOMIC_ACQUIRE);
            u32 role=(chosen&Z72_FN_ROLE_MASK)-1;
            /* The producer already approved this dial press in photo view. */
            if (chosen && (dial_role(role) ||
                           (photo_mode() && (!playback_context() || z72_fn_image_role(role)))))
                binding=chosen;
        }
        if (binding || previous) refresh_dial(slot,binding);
        dial_bindings[slot]=held ? binding : 0;
        if (!held && binding) released|=bit;
    }
    ((void (*)(u32))0x1029e825u)(packet);
    for (u32 bits=released;bits;bits&=bits-1) refresh_dial(__builtin_ctz(bits),0);
}

/* Replay the displaced Thumb-1 prologue before the native table lookup. */
__attribute__((naked)) static int real_property(u32 id __attribute__((unused)),
                                               u32 *value __attribute__((unused)))
{
    __asm volatile("push {r3,r4,r5,lr}\n mov r4,r1\n ldr.w pc, 1f\n .p2align 2\n"
                   "1: .word 0x101017dd");
}

__attribute__((used,noinline)) static int read_property(u32 id,u32 *value,u32 reader)
{
    if ((reader==0x1029ed11u || reader==0x1029ed67u) &&
        (id==FN1_PROPERTY || id==FN2_PROPERTY)) {
        u32 refresh=__atomic_load_n(&dial_refresh,__ATOMIC_ACQUIRE);
        u32 lane=id==FN2_PROPERTY;
        if ((refresh&3u)==lane+1) {
            u32 binding=refresh>>2;
            if (!binding) return real_property(id,value);
            *value=(binding&Z72_FN_ROLE_MASK)-1;
            return 1;
        }
    }
    if (id>=FN1_PROPERTY && id<FN2_PROPERTY+FN_PROPERTY_COUNT &&
        reader>=0x10020000u && reader<0x10900000u && photo_mode()) {
        u32 lane=id>=FN2_PROPERTY;
        u32 chosen=__atomic_load_n(&projections[lane],__ATOMIC_ACQUIRE);
        if (chosen) {
            u32 role=(chosen&Z72_FN_ROLE_MASK)-1,aux=chosen>>Z72_FN_ARGUMENT_SHIFT;
            u32 field=id-(lane ? FN2_PROPERTY : FN1_PROPERTY);
            if (!playback_context() || z72_fn_image_role(role)) {
                if (!field) *value=role;
                else if (role==Z72_FN_SYNC && field==1) *value=aux==1;
                else if ((role==Z72_FN_SYNC && field==2) ||
                         (role==Z72_FN_ZOOM && field==3) ||
                         (role==Z72_FN_RATING && field==4)) *value=aux;
                else return real_property(id,value);
                return 1;
            }
        }
    }
    return real_property(id,value);
}

__attribute__((naked)) static void property_stage(void)
{
    /* Recover the caller above the scalar and bulk getter wrappers. */
    __asm volatile("mov r2,lr\n ldr r3,=0x10100aeb\n cmp r2,r3\n"
                   "it eq\n ldreq r2,[sp,#4]\n beq 1f\n"
                   "ldr r3,=0x101004bd\n cmp r2,r3\n it eq\n ldreq r2,[sp,#20]\n"
                   "1: b.w read_property");
}

void z72_fn_update(void)
{
    if (installed || install_failed) return;
    if (WORD(dial_rows[0])!=FN_MASK || WORD(dial_rows[1])!=FN_MASK ||
        WORD(dial_rows[0]+8)!=FN1_PROPERTY || WORD(dial_rows[1]+8)!=FN2_PROPERTY) {
        install_failed=1;
        return;
    }
    if (!property_installed) {
        enum z72_inline_result result=z72_property_reader_hook_install((u32)property_stage);
        if (result==Z72_INLINE_BUSY) return;
        if (result==Z72_INLINE_MISMATCH) {
            install_failed=1;
            return;
        }
        property_installed=1;
    }
    if (!dial_installed) {
        enum z72_inline_result result=z72_inline_call_install(&dial_site,(u32)dial_stage);
        if (result==Z72_INLINE_BUSY) return;
        if (result==Z72_INLINE_MISMATCH) {
            install_failed=1;
            return;
        }
        dial_installed=1;
    }
    if (!my_menu_installed && !my_menu_failed) {
        enum z72_inline_result result=z72_inline_entry_install(&my_menu_site,(u32)my_menu_stage);
        if (result==Z72_INLINE_BUSY) return;
        my_menu_installed=result==Z72_INLINE_READY;
        my_menu_failed=result==Z72_INLINE_MISMATCH;
    }
    enum z72_inline_result result=z72_raw_input_install();
    if (result==Z72_INLINE_READY) {
        __atomic_store_n(&installed,1,__ATOMIC_RELEASE);
        z72_raw_input_route(map_packet);
    }
    if (result==Z72_INLINE_MISMATCH) install_failed=1;
}
