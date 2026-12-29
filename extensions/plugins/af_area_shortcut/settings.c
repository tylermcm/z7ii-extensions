/* SPDX-License-Identifier: MIT */
#include "shortcut.h"
#include "extension_settings.h"

static z72_u32 assignments,extra_assignments[2];
enum { EXTRA_BIT=4*Z72_F2_NATIVE_BUTTONS };
static int valid(z72_u32 word)
{
    /* Keep the original nibbles in place so existing button assignments load unchanged. */
    return (word>>(EXTRA_BIT+Z72_F2_NATIVE_BUTTONS))==0;
}
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("AFAREA",0x31414641u,valid);
static int extra_valid(z72_u32 word) { return word<1u<<(5*Z72_F2_LEGACY_EXTRA_BUTTONS); }
static int nav_valid(z72_u32 word) { return word<1u<<(5*Z72_F2_NAV_BUTTONS); }
static struct extension_settings_file extra_configs[]={
    Z72_EXTENSION_SETTINGS("AFKEYS",0x314b4641u,extra_valid),
    Z72_EXTENSION_SETTINGS("AFNAV",0x314e4641u,nav_valid)
};

/* One word per f2 button. A zero mask is the unassigned state used by
 * the f2 dispatcher when replacing a binding or rolling back a failed save. */
static z72_u32 cycles[Z72_F2_BUTTONS];
static z72_u32 subject_cycles[Z72_F2_BUTTONS];
static struct extension_settings_file cycle_config=Z72_EXTENSION_SETTINGS("AFCYCLE",0x31434641u,0);
static struct extension_settings_file subject_cycle_config=Z72_EXTENSION_SETTINGS("AFSUBJ",0x31424653u,0);

static int valid_cycle_masks(const z72_u32 *words,z72_u32 count,z72_u32 valid_mask)
{
    if (count!=Z72_F2_BUTTONS) return 0;
    for (z72_u32 i=0;i<count;++i)
        if (words[i]&~valid_mask) return 0;
    return 1;
}

static int valid_cycles(const z72_u32 *words,z72_u32 count)
{
    return valid_cycle_masks(words,count,(1u<<Z72_AF_MAX)-1u);
}

static int valid_subject_cycles(const z72_u32 *words,z72_u32 count)
{
    return valid_cycle_masks(words,count,(1u<<Z72_AF_SUBJECT_COUNT)-1u);
}

z72_u32 af_cycle_mask(z72_u32 button)
{
    return button<Z72_F2_BUTTONS ? __atomic_load_n(&cycles[button],__ATOMIC_ACQUIRE) : 0;
}

z72_u32 af_subject_cycle_mask(z72_u32 button)
{
    return button<Z72_F2_BUTTONS ? __atomic_load_n(&subject_cycles[button],__ATOMIC_ACQUIRE) : 0;
}

static int save_cycle(struct extension_settings_file *file,z72_u32 *values,z72_u32 button,z72_u32 mask,
                      int (*valid_mask)(const z72_u32 *,z72_u32))
{
    if (button>=Z72_F2_BUTTONS) return 0;
    if (__atomic_load_n(&values[button],__ATOMIC_ACQUIRE)==mask) return 1;
    z72_u32 next[Z72_F2_BUTTONS];
    for (z72_u32 i=0;i<Z72_F2_BUTTONS;++i) next[i]=__atomic_load_n(&values[i],__ATOMIC_ACQUIRE);
    next[button]=mask;
    if (!extension_settings_save_record(file,next,Z72_F2_BUTTONS,valid_mask)) return 0;
    __atomic_store_n(&values[button],mask,__ATOMIC_RELEASE);
    return 1;
}

int af_cycle_save(z72_u32 button,z72_u32 mask)
{
    return save_cycle(&cycle_config,cycles,button,mask,valid_cycles);
}

int af_subject_cycle_save(z72_u32 button,z72_u32 mask)
{
    return save_cycle(&subject_cycle_config,subject_cycles,button,mask&~1u,valid_subject_cycles);
}

void af_shortcut_load(void)
{
    z72_u32 saved[Z72_F2_BUTTONS];
    af_hold_load();
    if (extension_settings_load_record(&cycle_config,saved,Z72_F2_BUTTONS,valid_cycles))
        for (z72_u32 i=0;i<Z72_F2_BUTTONS;++i) cycles[i]=saved[i];
    if (extension_settings_load_record(&subject_cycle_config,saved,Z72_F2_BUTTONS,valid_subject_cycles))
        /* The first test pack stored Off in bit zero. Retain the checked subjects. */
        for (z72_u32 i=0;i<Z72_F2_BUTTONS;++i) subject_cycles[i]=saved[i]&~1u;
    int word=extension_settings_select(&config);
    __atomic_store_n(&assignments,word<0 ? 0u : (z72_u32)word,__ATOMIC_RELEASE);
    for (unsigned slot=0;slot<2;++slot) {
        word=extension_settings_select(&extra_configs[slot]);
        __atomic_store_n(&extra_assignments[slot],word<0 ? 0u : (z72_u32)word,__ATOMIC_RELEASE);
    }
}

z72_u32 af_shortcut_target(z72_u32 button)
{
    if (button>=Z72_F2_BUTTONS) return 0;
    if (button>=Z72_F2_NATIVE_BUTTONS) {
        unsigned slot=button>=Z72_F2_UP_BUTTON;
        unsigned shift=5*(button-(slot ? Z72_F2_UP_BUTTON : Z72_F2_NATIVE_BUTTONS));
        z72_u32 word=__atomic_load_n(&extra_assignments[slot],__ATOMIC_ACQUIRE);
        z72_u32 target=(word>>shift)&31u;
        return z72_photo_af_name(target) ? target : 0;
    }
    z72_u32 word=__atomic_load_n(&assignments,__ATOMIC_ACQUIRE);
    z72_u32 target=((word>>(4*button))&15u)|(((word>>(EXTRA_BIT+button))&1u)<<4);
    return z72_photo_af_name(target) ? target : 0;
}

int af_shortcut_save(z72_u32 button,z72_u32 target)
{
    if (button>=Z72_F2_BUTTONS || (target && !z72_photo_af_name(target))) return 0;
    if (button>=Z72_F2_NATIVE_BUTTONS) {
        unsigned slot=button>=Z72_F2_UP_BUTTON;
        unsigned shift=5*(button-(slot ? Z72_F2_UP_BUTTON : Z72_F2_NATIVE_BUTTONS));
        z72_u32 previous=__atomic_load_n(&extra_assignments[slot],__ATOMIC_ACQUIRE);
        z72_u32 updated=(previous&~(31u<<shift))|(target<<shift);
        if (previous==updated) return 1;
        if (!extension_settings_save(&extra_configs[slot],updated)) return 0;
        __atomic_store_n(&extra_assignments[slot],updated,__ATOMIC_RELEASE);
        return 1;
    }
    unsigned shift=4*button;
    unsigned high=EXTRA_BIT+button;
    z72_u32 previous=__atomic_load_n(&assignments,__ATOMIC_ACQUIRE);
    z72_u32 updated=(previous&~((15u<<shift)|(1u<<high)))|((target&15u)<<shift)|((target>>4)<<high);
    if (previous==updated) return 1;
    if (!extension_settings_save(&config,updated)) return 0;
    __atomic_store_n(&assignments,updated,__ATOMIC_RELEASE);
    return 1;
}

/* Five buttons per word, five bits each, with room for the extension areas. */
enum { HOLD_WORDS=3, HOLD_PER_WORD=5, HOLD_BITS=5 };
_Static_assert(Z72_F2_BUTTONS<=HOLD_WORDS*HOLD_PER_WORD,"Hold assignments do not fit");
static z72_u32 hold_assignments[HOLD_WORDS];
static struct extension_settings_file hold_config=Z72_EXTENSION_SETTINGS("AFHOLD",0x31424641u,0);
static int hold_valid(const z72_u32 *words,z72_u32 count)
{
    if (count!=HOLD_WORDS) return 0;
    for (z72_u32 i=0;i<HOLD_WORDS*HOLD_PER_WORD;++i) {
        z72_u32 target=(words[i/HOLD_PER_WORD]>>(HOLD_BITS*(i%HOLD_PER_WORD)))&31u;
        if (target>Z72_AF_NATIVE || (target && i>=Z72_F2_BUTTONS)) return 0;
    }
    return !((words[0]|words[1]|words[2])>>(HOLD_BITS*HOLD_PER_WORD));
}

void af_hold_load(void)
{
    z72_u32 words[HOLD_WORDS]={0};
    if (extension_settings_load_record(&hold_config,words,HOLD_WORDS,hold_valid)!=HOLD_WORDS) return;
    for (z72_u32 i=0;i<HOLD_WORDS;++i) __atomic_store_n(&hold_assignments[i],words[i],__ATOMIC_RELEASE);
}

z72_u32 af_hold_target(z72_u32 button)
{
    if (button>=Z72_F2_BUTTONS) return 0;
    z72_u32 word=__atomic_load_n(&hold_assignments[button/HOLD_PER_WORD],__ATOMIC_ACQUIRE);
    return (word>>(HOLD_BITS*(button%HOLD_PER_WORD)))&31u;
}

int af_hold_save(z72_u32 button,z72_u32 target)
{
    if (button>=Z72_F2_BUTTONS || target>Z72_AF_NATIVE) return 0;
    if (af_hold_target(button)==target) return 1;
    z72_u32 words[HOLD_WORDS],slot=button/HOLD_PER_WORD,shift=HOLD_BITS*(button%HOLD_PER_WORD);
    for (z72_u32 i=0;i<HOLD_WORDS;++i) words[i]=__atomic_load_n(&hold_assignments[i],__ATOMIC_ACQUIRE);
    words[slot]=(words[slot]&~(31u<<shift))|(target<<shift);
    if (!extension_settings_save_record(&hold_config,words,HOLD_WORDS,hold_valid)) return 0;
    __atomic_store_n(&hold_assignments[slot],words[slot],__ATOMIC_RELEASE);
    return 1;
}
