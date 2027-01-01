/* SPDX-License-Identifier: MIT */
#include "lens_data.h"
#include "extension_settings.h"
#include "inline_call.h"
#include "photo_capture_state.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum { NATIVE_ONLY=0xffffffffu, FOCAL_RECEIVER=0x10731045u,
       SLOT_RECEIVER=0xb187ad08u, FIRST_FOCAL_RECEIVER=0xb1881abcu, RECEIVER_STRIDE=0x44,
       LIVE_FOCAL_PROPERTY=0x1848, QUICK_UNSET_TEXT=0x120a54a4u };

static const struct z72_inline_site quick_focal_site={
    .site=0x104e5a92u,.original=0xffb8f150u,.continuation=0xf7fc4640u,.island=0x100ff868u
};
static enum z72_inline_result quick_focal_hook;

static struct extension_settings_file file=Z72_EXTENSION_SETTINGS("LENSES",0x314c434eu,0);
static u32 saved[Z72_LENS_SLOTS];
static int resume_pending;

static int valid(const u32 *values,u32 count)
{
    if (count!=Z72_LENS_SLOTS) return 0;
    for (u32 i=0;i<count;++i)
        if (values[i]!=NATIVE_ONLY && values[i]>Z72_LENS_FOCAL_LIMIT) return 0;
    return 1;
}

static u32 property(u32 id)
{
    return CALL(0x1063c7d5u,u32,u32)(id);
}

z72_u32 z72_lens_focal(u32 slot)
{
    return slot<Z72_LENS_SLOTS ? property(Z72_LENS_FOCAL_PROPERTY+slot) : 0;
}

/* The quick selector turns any value outside its preset lookup into "--mm".
 * Fill just that focal-length field from the same live property the lookup used. */
static void submit_quick_focal(const char *text,u32 slot,u32 style)
{
    char custom[10];
    if (text==(const char *)QUICK_UNSET_TEXT) {
        u32 focal=CALL(0x10551b7fu,u32,u32)(LIVE_FOCAL_PROPERTY);
        if (!focal || focal>Z72_LENS_FOCAL_LIMIT)
            focal=z72_lens_focal(property(Z72_LENS_NUMBER_PROPERTY));
        if (focal && focal<=Z72_LENS_FOCAL_LIMIT) {
            u32 (*format)(char *,u32,const char *,...)=(void *)0x103fd621u;
            if (focal%10) format(custom,sizeof(custom),"%u.%umm",focal/10,focal%10);
            else format(custom,sizeof(custom),"%umm",focal/10);
            text=custom;
        }
    }
    CALL(0x10636a07u,void,const char *,u32,u32)(text,slot,style);
}

/* The stock receiver uses a preset switch before updating the lens data.
 * Handle values owned by this module at the same point in its notification. */
static u32 focal_receiver(u32 value,u32 *notification)
{
    const u32 id=notification[0];
    const u32 slot=id==Z72_LENS_NUMBER_PROPERTY ? value : property(Z72_LENS_NUMBER_PROPERTY);
    if (slot<Z72_LENS_SLOTS && (id==Z72_LENS_NUMBER_PROPERTY || id==Z72_LENS_FOCAL_PROPERTY+slot)) {
        const u32 custom=__atomic_load_n(&saved[slot],__ATOMIC_ACQUIRE);
        const u32 focal=id==Z72_LENS_NUMBER_PROPERTY ? z72_lens_focal(slot) : value;
        if (custom<=Z72_LENS_FOCAL_LIMIT && focal==custom) {
            u32 *output=(u32 *)notification[0x30/4];
            if (*output==focal) return 0;
            *output=focal;
            notification[0x38/4]=1;
            return 1;
        }
    }
    return CALL(FOCAL_RECEIVER,u32,u32,u32 *)(value,notification);
}

int z72_lens_profiles_prepare(void)
{
    if (WORD(SLOT_RECEIVER)!=FOCAL_RECEIVER || WORD(SLOT_RECEIVER-0x20)!=Z72_LENS_NUMBER_PROPERTY)
        return 0;
    for (u32 i=0;i<Z72_LENS_SLOTS;++i) {
        const u32 receiver=FIRST_FOCAL_RECEIVER+i*RECEIVER_STRIDE;
        if (WORD(receiver)!=FOCAL_RECEIVER || WORD(receiver-0x20)!=Z72_LENS_FOCAL_PROPERTY+i)
            return 0;
    }
    return 1;
}

void z72_lens_profiles_install(void)
{
    __atomic_store_n(&WORD(SLOT_RECEIVER),(u32)focal_receiver,__ATOMIC_RELEASE);
    for (u32 i=0;i<Z72_LENS_SLOTS;++i)
        __atomic_store_n(&WORD(FIRST_FOCAL_RECEIVER+i*RECEIVER_STRIDE),(u32)focal_receiver,__ATOMIC_RELEASE);
}

void z72_lens_profiles_load(void)
{
    for (u32 i=0;i<Z72_LENS_SLOTS;++i) saved[i]=NATIVE_ONLY;
    resume_pending=!!extension_settings_load_record(&file,saved,Z72_LENS_SLOTS,valid);
}

void z72_lens_profiles_update(void)
{
    if (quick_focal_hook==Z72_INLINE_BUSY)
        quick_focal_hook=z72_inline_call_install(&quick_focal_site,(u32)submit_quick_focal);
    if (!resume_pending || z72_photo_powering_off() || !z72_photo_capture_idle()) return;
    u32 ids[Z72_LENS_SLOTS],values[Z72_LENS_SLOTS],count=0;
    for (u32 i=0;i<Z72_LENS_SLOTS;++i) {
        if (saved[i]==NATIVE_ONLY || saved[i]==z72_lens_focal(i)) continue;
        ids[count]=Z72_LENS_FOCAL_PROPERTY+i;
        values[count++]=saved[i];
    }
    resume_pending=0;
    if (count) CALL(0x1063c7e9u,int,const u32 *,const u32 *,u32)(ids,values,count);
}

int z72_lens_save_focal(u32 slot,u32 focal)
{
    if (slot>=Z72_LENS_SLOTS || focal>Z72_LENS_FOCAL_LIMIT) return 0;
    if (saved[slot]!=focal) {
        u32 draft[Z72_LENS_SLOTS];
        for (u32 i=0;i<Z72_LENS_SLOTS;++i) draft[i]=saved[i];
        draft[slot]=focal;
        if (!extension_settings_save_record(&file,draft,Z72_LENS_SLOTS,valid)) return 0;
        __atomic_store_n(&saved[slot],focal,__ATOMIC_RELEASE);
    }
    const u32 id=Z72_LENS_FOCAL_PROPERTY+slot;
    if (property(id)!=focal)
        CALL(0x1063c7e9u,int,const u32 *,const u32 *,u32)(&id,&focal,1);
    return property(id)==focal;
}
