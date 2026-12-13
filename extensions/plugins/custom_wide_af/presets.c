/* SPDX-License-Identifier: MIT */
#include "wide.h"
#include "photo_af.h"
#include "extension_settings.h"
#include "icons.h"

enum { WIDTH_BITS=6, SUBJECT_SHIFT=12, PRESET_BITS=14, SELECTION_SHIFT=28, SUBJECT_HIGH_SHIFT=30,
       PRESET_MASK=(1u<<PRESET_BITS)-1, SELECTION_MASK=3u<<SELECTION_SHIFT,
       AREA_PROP=0x56c, SUBJECT_PROP=0x58a, WIDE_L=4,
       DEFAULT_PRESETS=WIDE_STOCK|(WIDE_STOCK<<WIDTH_BITS)|(1u<<SUBJECT_SHIFT)|
           ((WIDE_STOCK|(WIDE_STOCK<<WIDTH_BITS)|(2u<<SUBJECT_SHIFT))<<PRESET_BITS) };
static u32 configuration=DEFAULT_PRESETS,active,pending_boot,live_size;
static int changing,geometry_pending;
static const struct wide_subject_provider *providers[WIDE_SUBJECT_COUNT-WIDE_SUBJECT_BIRDS];
static const struct wide_subject_provider *active_provider;

int wide_register_subject(unsigned id,const struct wide_subject_provider *provider)
{
    if (id<WIDE_SUBJECT_BIRDS || id>=WIDE_SUBJECT_COUNT || wide_subject_provider(id)) return 0;
    providers[id-WIDE_SUBJECT_BIRDS]=provider;
    return 1;
}

const struct wide_subject_provider *wide_subject_provider(unsigned id)
{
    return id>=WIDE_SUBJECT_BIRDS && id<WIDE_SUBJECT_COUNT ? providers[id-WIDE_SUBJECT_BIRDS] : 0;
}

static u32 backing_subject(u32 subject)
{
    const struct wide_subject_provider *provider=wide_subject_provider(subject);
    return provider ? provider->backing_subject : subject;
}

static int prepare_subject(u32 subject)
{
    const struct wide_subject_provider *provider=wide_subject_provider(subject);
    return subject<WIDE_SUBJECT_BIRDS || (provider && provider->prepare());
}

static void activate_subject(u32 subject)
{
    const struct wide_subject_provider *provider=wide_subject_provider(subject);
    if (active_provider && active_provider!=provider) active_provider->set_active(0);
    if (provider) provider->set_active(1);
    active_provider=provider;
}

static u32 pack(u32 size,u32 subject)
{
    return (size&255u)|((size>>8)<<WIDTH_BITS)|((subject&3u)<<SUBJECT_SHIFT);
}

static u32 selected_preset(u32 word) { return (word&SELECTION_MASK)>>SELECTION_SHIFT; }
static u32 unpack_subject(u32 word,unsigned index)
{
    return ((word>>(index*PRESET_BITS+SUBJECT_SHIFT))&3u)|
           (((word>>(SUBJECT_HIGH_SHIFT+index))&1u)<<2);
}

static int valid(u32 value)
{
    if (selected_preset(value)>2) return 0;
    for (unsigned i=0;i<2;i++) {
        u32 size=value>>(i*PRESET_BITS);
        u32 width=size&63u,height=(size>>WIDTH_BITS)&63u;
        if (width<WIDE_MIN || width>WIDE_MAX || height<WIDE_MIN || height>WIDE_MAX ||
            unpack_subject(value,i)>=WIDE_SUBJECT_COUNT) return 0;
    }
    return 1;
}
static struct extension_settings_file file=Z72_EXTENSION_SETTINGS("WIDEAF",0x31464157u,valid);

static int restore(const u32 *words,u32 count)
{
    (void)count;
    if (changing) return 0;
    if (words[0]==configuration && !active && !pending_boot) return 1;
    if (active) {
        active=0;
        activate_subject(0);
        __atomic_store_n(&live_size,0,__ATOMIC_RELEASE);
        geometry_pending=1;
    }
    configuration=words[0];
    pending_boot=selected_preset(configuration);
    return 1;
}

static const u32 defaults[]={DEFAULT_PRESETS};
static const struct extension_settings_profile profiles[]={
    {.file=&file,.defaults=defaults,.count=1,.restore=restore},
    {0},
};

u32 wide_size(unsigned index)
{
    u32 bits=configuration>>(index*PRESET_BITS);
    return (bits&63u)|(((bits>>WIDTH_BITS)&63u)<<8);
}
u32 wide_subject(unsigned index) { return unpack_subject(configuration,index); }

static u32 property(u32 id) { return CALL(0x1063c7d5u,u32,u32)(id); }
static int set_property(u32 id,u32 value)
{
    if (property(id)==value) return 1;
    CALL(0x1063c7e1u,void,u32,u32)(id,value);
    return property(id)==value;
}
static int available(void)
{
    if (WORD(0xb25519b8u)) return 0;
    u32 focus=property(0x56b);
    return focus==1 || focus==2;
}
static int matches(u32 preset)
{
    return available() && property(AREA_PROP)==WIDE_L && property(SUBJECT_PROP)==backing_subject(wide_subject(preset-1));
}

static int save(u32 value)
{
    if (!extension_settings_save(&file,value)) return 0;
    configuration=value;
    return 1;
}

/* The GUI owns the AF banks. The draw task only reads the size after the
 * corresponding banks have been published. A busy AF lock is retried on GUI. */
static int apply_size(u32 size)
{
    int failed=size ? wide_geometry_set(size&255u,size>>8) : wide_geometry_clear();
    if (!failed) __atomic_store_n(&live_size,size,__ATOMIC_RELEASE);
    return !failed;
}

u32 wide_af_live_scale(void)
{
    return WORD(0xb25519b8u) ? 0 : __atomic_load_n(&live_size,__ATOMIC_ACQUIRE);
}

static int activate(u32 preset,u32 size,u32 subject,u32 next,int persist)
{
    if (changing || !available() || !prepare_subject(subject)) return 0;
    u32 old_area=property(AREA_PROP),old_subject=property(SUBJECT_PROP);
    changing=1;
    int ok=apply_size(size);
    if (ok) {
        ok=set_property(AREA_PROP,WIDE_L) && set_property(SUBJECT_PROP,backing_subject(subject)) &&
            (!persist || save(next));
        if (ok) {
            active=preset;
            pending_boot=0;
            geometry_pending=0;
            activate_subject(subject);
        } else {
            set_property(SUBJECT_PROP,old_subject);
            set_property(AREA_PROP,old_area);
            geometry_pending=!apply_size(active ? wide_size(active-1) : 0);
        }
    }
    changing=0;
    return ok;
}

static int select_preset(u32 preset)
{
    return activate(preset,wide_size(preset-1),wide_subject(preset-1),
        (configuration&~SELECTION_MASK)|(preset<<SELECTION_SHIFT),1);
}
static int select_c1(void) { return select_preset(1); }
static int select_c2(void) { return select_preset(2); }
static int selected_c1(void) { return active==1 && !changing && matches(1); }
static int selected_c2(void) { return active==2 && !changing && matches(2); }
static u32 backing_row(void) { return 4u+property(SUBJECT_PROP); }

static int leave(void)
{
    if (!active && !pending_boot && !geometry_pending && !selected_preset(configuration)) return 1;
    if (changing || !apply_size(0)) return 0;
    if (!save(configuration&~SELECTION_MASK)) {
        geometry_pending=active && !apply_size(wide_size(active-1));
        return 0;
    }
    active=pending_boot=0;
    activate_subject(0);
    geometry_pending=0;
    return 1;
}

int wide_save_preset(unsigned index,u32 size,u32 subject)
{
    if (index>=2 || (subject>=WIDE_SUBJECT_BIRDS && !wide_subject_provider(subject))) return 0;
    u32 shift=index*PRESET_BITS;
    u32 high=SUBJECT_HIGH_SHIFT+index;
    u32 next=(configuration&~((PRESET_MASK<<shift)|(1u<<high)))|(pack(size,subject)<<shift)|((subject>>2)<<high);
    return active==index+1 ? activate(active,size,subject,next,1) : save(next);
}

static void update(void)
{
    wide_display_update();
    if (changing) return;
    if (active && !matches(active)) {
        /* External changes already own the camera. Drop the overlay even
         * if the card was removed; restore the AF banks as soon as possible. */
        active=0;
        activate_subject(0);
        __atomic_store_n(&live_size,0,__ATOMIC_RELEASE);
        geometry_pending=1;
        save(configuration&~SELECTION_MASK);
    }
    if (geometry_pending) geometry_pending=!apply_size(active ? wide_size(active-1) : 0);
    if (!pending_boot || WORD(0xb25519b8u) || WORD(0xb202f728u)!=0xb1821b1cu ||
        !CALL(0x1052336bu,u32,void)()) return;
    if (z72_photo_af_selected_target()) return;
    activate(pending_boot,wide_size(pending_boot-1),wide_subject(pending_boot-1),configuration,0);
}

static struct z72_photo_af_area areas[]={
    {.target=11,.base_row=4,.available=available,.selected=selected_c1,.select=select_c1,.leave=leave,.backing_row=backing_row},
    {.target=12,.base_row=4,.available=available,.selected=selected_c2,.select=select_c2,.leave=leave,.backing_row=backing_row},
    {0}
};
#define IMAGE(data) {0x100,sizeof(data),{0,0},data}
static const struct z72_icon_resource images[]={
    IMAGE(wide_c1_foreground),IMAGE(wide_c1_outline),IMAGE(wide_c2_foreground),IMAGE(wide_c2_outline)
};
static void bind(u32 after_labels,u32 icon)
{
    for (u32 i=0;i<2;i++) {
        areas[i].label=after_labels-TEXT_COUNT+TEXT_C1+i;
        areas[i].icon=icon+i*2;
        areas[i].outline=areas[i].icon+1;
    }
}
static const struct z72_menu_resources resources={.icons=4,.images=images,.bind=bind};
static int ready(void)
{
    return wide_geometry_ready() && wide_display_ready() && WORD(0x1187c510u)==3;
}
__attribute__((visibility("hidden"))) const struct z72_feature z72_custom_wide_af={
    .setup=&wide_menu,.resources=&resources,.photo_af=areas,.settings_profiles=profiles,
    .prepare_hooks=ready,.install_hooks=wide_display_install,.update_live=update,
    .diagnostics=&wide_display_diagnostics
};
