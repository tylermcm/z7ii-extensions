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
    FN_MASK=0x4000, LANE_COUNT=2
};
static const struct z72_inline_site dial_site={
    .site=0x1029eee0u,.original=0xfca0f7ffu,.continuation=0x0f00f1b8u,.island=0x100fff10u
};
static const u32 dial_rows[LANE_COUNT]={0xb1817c24u,0xb1818000u};
static u32 property_installed,dial_installed,install_failed,installed;
static u32 claimed,nav_cancelled,source_keys[LANE_COUNT],projections[LANE_COUNT],borrowed;
static u32 dial_mapped,dial_restoring;

int z72_fn_ready(void)
{
    return __atomic_load_n(&installed,__ATOMIC_ACQUIRE)!=0;
}

u32 z72_fn_borrowed(void)
{
    return __atomic_load_n(&borrowed,__ATOMIC_ACQUIRE);
}

static int playback_context(void)
{
    u32 playback=BYTE(0xb1828174u);
    return playback>=1 && playback<=3;
}

static int photo_mode(void)
{
    u32 menu=BYTE(0xb1824f0cu);
    return !BYTE(0xb202be70u) && !WORD(0xb25519b8u) && !(menu>=1 && menu<=3);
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
    int photo=photo_mode(),playback=playback_context(),shooting=z72_f2_photo_context();
    for (u32 index=0;index<Z72_F2_EXTRA_BUTTONS;++index) {
        u32 button=Z72_F2_NATIVE_BUTTONS+index,bit=1u<<index;
        if (z72_f2_held(packet,button)) live|=bit;
        if (!(live&bit)) continue;
        u32 binding=z72_f2_active_target(&z72_fn_action,button);
        if (!binding) continue;
        u32 role=(binding&Z72_FN_ROLE_MASK)-1;
        int nav=button>=Z72_F2_UP_BUTTON;
        int image=!nav && photo && z72_fn_image_role(role) && (playback || WORD(0xb181dabcu));
        if ((shooting || image) && z72_f2_pressed(packet,button)) claimed|=bit;
        if (nav && !shooting) nav_cancelled|=claimed&bit;
        if (!((claimed&~nav_cancelled)&bit) || !photo || (playback && !image) || !role) continue;
        bindings[index]=binding;
        eligible|=bit;
    }

    /* Clear a physical source through its release, including across an app switch. */
    for (u32 index=0;index<Z72_F2_EXTRA_BUTTONS;++index)
        if (claimed&(1u<<index)) z72_f2_clear_key(out,Z72_F2_NATIVE_BUTTONS+index);
    claimed&=live;
    nav_cancelled&=live;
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

static void refresh_dial(u32 slot)
{
    u32 row=dial_rows[slot];
    /* The native incremental refresh clears unmatched modes before lookup. */
    BYTE(row+0x14)=0;
    BYTE(row+0x38)=0;
    ((void (*)(u32,u32,u32))0x1029ec47u)(row,1,2*slot);
}

static void restore_dial(u32 slots)
{
    __atomic_store_n(&dial_restoring,slots,__ATOMIC_RELEASE);
    for (u32 bits=slots;bits;bits&=bits-1) refresh_dial(__builtin_ctz(bits));
    __atomic_store_n(&dial_restoring,0,__ATOMIC_RELEASE);
}

static void dial_stage(u32 packet)
{
    u32 remapped=z72_fn_borrowed(),held=0,affected=0;
    for (u32 slot=0;slot<LANE_COUNT;++slot) {
        u32 bit=1u<<slot;
        if (!(remapped&bit)) continue;
        if (z72_f2_held(packet,slot)) held|=bit;
        if (z72_f2_was_held(packet,slot)) affected|=bit;
    }
    affected|=held;
    /* Native code maintains these cached selector rows in the dial task. */
    if (dial_mapped&~affected) restore_dial(dial_mapped&~affected);
    for (u32 bits=affected;bits;bits&=bits-1) refresh_dial(__builtin_ctz(bits));
    ((void (*)(u32))0x1029e825u)(packet);
    if (affected&~held) restore_dial(affected&~held);
    dial_mapped=held;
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
    if (id>=FN1_PROPERTY && id<FN2_PROPERTY+FN_PROPERTY_COUNT &&
        reader>=0x10020000u && reader<0x10900000u && photo_mode()) {
        u32 lane=id>=FN2_PROPERTY;
        if ((reader==0x1029ed11u || reader==0x1029ed67u) &&
            (__atomic_load_n(&dial_restoring,__ATOMIC_ACQUIRE)&(1u<<lane)))
            return real_property(id,value);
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
    enum z72_inline_result result=z72_raw_input_install();
    if (result==Z72_INLINE_READY) {
        __atomic_store_n(&installed,1,__ATOMIC_RELEASE);
        z72_raw_input_route(map_packet);
    }
    if (result==Z72_INLINE_MISMATCH) install_failed=1;
}
