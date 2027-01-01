/* SPDX-License-Identifier: MIT */
#include "services.h"
#include "wide.h"
#include "movie.h"
#include "zoom_plan.h"
#include "photo_af.h"
#include "subject_af.h"
#include "extension_settings.h"
#include "icons.h"

enum { SMALL=3, WIDTH_BITS=6, SUBJECT_SHIFT=12, PRESET_BITS=14, SELECTION_SHIFT=28, SUBJECT_HIGH_SHIFT=30,
       PRESET_MASK=(1u<<PRESET_BITS)-1, SELECTION_MASK=3u<<SELECTION_SHIFT,
       DEFAULT_PRESETS=WIDE_STOCK|(WIDE_STOCK<<WIDTH_BITS)|(1u<<SUBJECT_SHIFT)|
           ((WIDE_STOCK|(WIDE_STOCK<<WIDTH_BITS)|(2u<<SUBJECT_SHIFT))<<PRESET_BITS) };
static u32 configuration[2]={DEFAULT_PRESETS,DEFAULT_PRESETS};
static u32 active,active_bank,active_subject,pending[2],live_size;
static u32 small_subject[2],applied_crop;
static int changing,geometry_pending;
static const struct wide_subject_provider *active_provider;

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

static void activate_subject(u32 bank,u32 subject)
{
    const struct wide_subject_provider *provider=wide_subject_provider(subject);
    if (active_provider && active_provider!=provider) z72_subject_af_set(active_provider->detector,0,active_bank);
    if (provider) z72_subject_af_set(provider->detector,Z72_SUBJECT_AF_WIDE,bank);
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

static void deactivate(void)
{
    active=0;
    active_subject=0;
    wide_geometry_cancel_focus_transfer();
    activate_subject(active_bank,0);
    __atomic_fetch_and(&live_size,~(u32)WIDE_SIZE_BITS,__ATOMIC_RELEASE);
    geometry_pending=1;
}

static void remember_active(void)
{
    pending[active_bank]=(active_bank==Z72_AF_PHOTO || active==SMALL) ? active : 0;
}

static void suspend(void)
{
    remember_active();
    deactivate();
}

static int restore(const u32 *words,u32 count)
{
    (void)count;
    if (changing) return 0;
    if (active && active_bank==Z72_AF_PHOTO) deactivate();
    configuration[Z72_AF_PHOTO]=words[0];
    pending[Z72_AF_PHOTO]=selected_preset(configuration[Z72_AF_PHOTO]);
    return 1;
}

/* MOVWIDE retains both presets. The active movie C1/C2 selection is transient. */
static int movie_valid(u32 word)
{
    return valid(word) && !selected_preset(word);
}
static struct extension_settings_file movie_file=Z72_EXTENSION_SETTINGS("MOVWIDE",0x3144574du,movie_valid);

static void movie_load(void)
{
    /* Bit 31 is the high subject bit of C2, not a signed read error. */
    u32 saved;
    if (extension_settings_load_record(&movie_file,&saved,1,0)==1) configuration[Z72_AF_MOVIE]=saved;
}

static int small_valid(u32 value) { return value<WIDE_SUBJECT_COUNT; }
static struct extension_settings_file small_file[]={
    Z72_EXTENSION_SETTINGS("WIDES",0x31534657u,small_valid),
    Z72_EXTENSION_SETTINGS("MOVWIDES",0x31534d57u,small_valid)
};

static int restore_small(u32 bank,u32 subject)
{
    if (changing) return 0;
    if (active==SMALL && active_bank==bank) deactivate();
    small_subject[bank]=subject;
    if (!selected_preset(configuration[bank])) pending[bank]=subject ? SMALL : 0;
    return 1;
}

static int restore_photo_small(const u32 *words,u32 count)
{
    (void)count;
    return restore_small(Z72_AF_PHOTO,words[0]);
}

static int restore_movie_small(const u32 *words,u32 count)
{
    (void)count;
    return restore_small(Z72_AF_MOVIE,words[0]);
}

static const u32 defaults[]={DEFAULT_PRESETS},empty[]={0};
static const struct extension_settings_profile profiles[]={
    {.file=&file,.defaults=defaults,.count=1,.restore=restore,.user_slot_selection_mask=SELECTION_MASK},
    {.file=&small_file[Z72_AF_PHOTO],.defaults=empty,.count=1,.restore=restore_photo_small,.user_slot_selection_mask=~0u},
    {.file=&small_file[Z72_AF_MOVIE],.defaults=empty,.count=1,.restore=restore_movie_small,.user_slot_selection_mask=~0u},
    {0},
};

static u32 preset_size(u32 bank,unsigned index)
{
    if (index==SMALL-1) return WIDE_SMALL_SIZE;
    u32 bits=configuration[bank]>>(index*PRESET_BITS);
    return (bits&63u)|(((bits>>WIDTH_BITS)&63u)<<8);
}

u32 wide_size(unsigned index) { return preset_size(Z72_AF_PHOTO,index); }
u32 wide_movie_size(unsigned index) { return preset_size(Z72_AF_MOVIE,index); }
u32 wide_subject(unsigned index) { return unpack_subject(configuration[Z72_AF_PHOTO],index); }
u32 wide_movie_subject(unsigned index) { return unpack_subject(configuration[Z72_AF_MOVIE],index); }
u32 wide_movie_active(void) { return active_bank==Z72_AF_MOVIE && active!=SMALL ? active : 0; }

/* A disabled detector must not prevent loading or resizing a saved area.
 * Use plain wide-area AF for this boot without rewriting the saved subject. */
static u32 available_subject(u32 bank,u32 subject)
{
    return wide_subject_available(subject,bank) ? subject : 0;
}

static u32 preset_subject(u32 bank,u32 preset)
{
    return available_subject(bank,preset==SMALL ? small_subject[bank] : unpack_subject(configuration[bank],preset-1));
}

static int matches(u32 bank)
{
    return z72_af_available(bank) && z72_af_area(bank)==Z72_SUBJECT_AF_WIDE &&
        z72_af_subject(bank,Z72_SUBJECT_AF_WIDE)==backing_subject(active_subject);
}

static int save(u32 bank,u32 value)
{
    if (value==configuration[bank]) return 1;
    if (!extension_settings_save(bank==Z72_AF_MOVIE ? &movie_file : &file,value)) return 0;
    configuration[bank]=value;
    return 1;
}

static int save_selection(u32 bank,u32 preset,u32 subject,u32 next)
{
    u32 previous=configuration[bank],small=preset==SMALL ? subject : 0;
    if (bank==Z72_AF_PHOTO)
        next=(next&~SELECTION_MASK)|((small ? 0 : preset)<<SELECTION_SHIFT);
    if (!save(bank,next)) return 0;
    if (small!=small_subject[bank] && !extension_settings_save(&small_file[bank],small)) {
        if (configuration[bank]!=previous) save(bank,previous);
        return 0;
    }
    small_subject[bank]=small;
    return 1;
}

/* The GUI owns the AF banks. The draw task only reads the size after the
 * corresponding banks have been published. A busy AF lock is retried on GUI. */
enum { WIDE_LIVE_BANK_SHIFT=19 };

static u32 crop_for_bank(u32 bank)
{
    return bank==Z72_AF_PHOTO && z72_af_selector()==Z72_AF_PHOTO && z72_services->zoom_crop ?
        z72_services->zoom_crop() : ZOOM_OFF;
}

static void publish_size(u32 bank,u32 size,u32 crop)
{
    applied_crop=crop;
    __atomic_store_n(&live_size,size|(crop<<WIDE_CROP_SHIFT)|
                     (wide_geometry_small_cropped() ? WIDE_CROP_SMALL : 0)|(bank<<WIDE_LIVE_BANK_SHIFT),
                     __ATOMIC_RELEASE);
}

static int apply_size(u32 bank,u32 size)
{
    const u32 crop=crop_for_bank(bank),shape=size ? size : WIDE_DEFAULT_SIZE;
    if (size || crop ? wide_geometry_set(shape&255u,shape>>8,crop) : wide_geometry_clear()) return 0;
    publish_size(bank,size,crop);
    return 1;
}

u32 wide_af_live_scale(void)
{
    const u32 value=__atomic_load_n(&live_size,__ATOMIC_ACQUIRE);
    return (value>>WIDE_LIVE_BANK_SHIFT)==z72_af_selector() ? value&((1u<<WIDE_LIVE_BANK_SHIFT)-1u) : 0;
}

enum { RESTORE,SELECT,EDIT };
static int activate(u32 bank,u32 preset,u32 size,u32 subject,u32 action,u32 next)
{
    if (changing || !z72_af_available(bank) || !prepare_subject(subject) || z72_af_bank()!=bank) return 0;
    u32 prop=z72_af_area_property(bank),sub=z72_af_subject_property(bank,Z72_SUBJECT_AF_WIDE);
    u32 old_area=z72_af_read(prop),old_subject=z72_af_read(sub);
    changing=1;
    int ok=apply_size(bank,size);
    if (ok) {
        ok=z72_af_write(prop,Z72_SUBJECT_AF_WIDE) && z72_af_write(sub,backing_subject(subject)) &&
            z72_af_bank()==bank && (action==EDIT ? save(bank,next) : action==RESTORE || save_selection(bank,preset,subject,next));
        if (ok) {
            if (active && active_bank!=bank) remember_active();
            activate_subject(bank,subject);
            active_bank=bank;
            active=preset;
            active_subject=subject;
            pending[bank]=0;
            geometry_pending=0;
        } else {
            z72_af_write(sub,old_subject);
            z72_af_write(prop,old_area);
            geometry_pending=!apply_size(active_bank,active ? preset_size(active_bank,active-1) : 0);
        }
    }
    changing=0;
    return ok;
}

static int select_preset(u32 bank,u32 preset)
{
    return activate(bank,preset,preset_size(bank,preset-1),preset_subject(bank,preset),SELECT,configuration[bank]);
}
static int select_c1(u32 bank) { return select_preset(bank,1); }
static int select_c2(u32 bank) { return select_preset(bank,2); }
static int selected_c1(u32 bank) { return active==1 && active_bank==bank && !changing && matches(bank); }
static int selected_c2(u32 bank) { return active==2 && active_bank==bank && !changing && matches(bank); }
static int selected_small(u32 bank) { return active==SMALL && active_bank==bank && !changing && matches(bank); }
static u32 backing_row(u32 bank) { return 4u+z72_af_subject(bank,Z72_SUBJECT_AF_WIDE); }

static int leave(u32 bank)
{
    if (changing) return 0;
    /* A dial detent can run before the first live update of the new bank.
     * Return the shared geometry to Nikon before choosing a normal area. */
    if (active && active_bank!=bank && z72_af_bank()==bank) suspend();
    if (active && active_bank!=bank) {
        if (!save_selection(bank,0,0,configuration[bank])) return 0;
        pending[bank]=0;
        return 1;
    }
    int owned=active && active_bank==bank;
    if ((owned || geometry_pending) && !apply_size(bank,0)) return 0;
    if (!save_selection(bank,0,0,configuration[bank])) {
        if (owned) geometry_pending=!apply_size(bank,preset_size(active_bank,active-1));
        return 0;
    }
    pending[bank]=0;
    if (owned) deactivate();
    geometry_pending=0;
    return 1;
}

static u32 with_preset(u32 bank,unsigned index,u32 size,u32 subject)
{
    u32 shift=index*PRESET_BITS;
    u32 high=SUBJECT_HIGH_SHIFT+index;
    return (configuration[bank]&~((PRESET_MASK<<shift)|(1u<<high)))|(pack(size,subject)<<shift)|((subject>>2)<<high);
}

static u32 read_subject(u32 target)
{
    u32 bank=z72_af_bank();
    if (bank==Z72_AF_SWITCHING) return 0;
    u32 preset=target==Z72_AF_WIDE_S ? SMALL : target-Z72_AF_C1+1;
    if (active==preset && active_bank==bank && !changing && matches(bank)) return available_subject(bank,active_subject);
    return preset==SMALL ? 0 : preset_subject(bank,preset);
}

static int select_subject(u32 bank,u32 target,u32 subject)
{
    if (subject>=WIDE_SUBJECT_COUNT) return 0;
    if (target==Z72_AF_WIDE_S) return activate(bank,SMALL,WIDE_SMALL_SIZE,subject,SELECT,configuration[bank]);
    u32 index=target-Z72_AF_C1;
    u32 size=preset_size(bank,index);
    return activate(bank,index+1,size,subject,SELECT,with_preset(bank,index,size,subject));
}

static int switch_subject(u32 target,u32 subject)
{
    const u32 bank=Z72_AF_PHOTO;
    u32 preset=target==Z72_AF_WIDE_S ? SMALL : target-Z72_AF_C1+1;
    int from_native_small=preset==SMALL && !active && z72_af_area(bank)==SMALL;
    if (changing || z72_af_bank()!=bank || !z72_af_available(bank) ||
        (!from_native_small && (active!=preset || active_bank!=bank || !matches(bank))) ||
        !prepare_subject(subject)) return 0;

    u32 prop=z72_af_subject_property(bank,Z72_SUBJECT_AF_WIDE),previous=z72_af_read(prop);
    changing=1;
    int ok=z72_af_write(prop,backing_subject(subject));
    if (ok && from_native_small) {
        const u32 crop=crop_for_bank(bank);
        ok=wide_geometry_transfer_small(crop) && z72_af_write(z72_af_area_property(bank),Z72_SUBJECT_AF_WIDE);
        if (ok) {
            active_bank=bank;
            active=SMALL;
            pending[bank]=0;
            geometry_pending=0;
            publish_size(bank,WIDE_SMALL_SIZE,crop);
        } else geometry_pending=!apply_size(bank,0);
    }
    if (ok) {
        active_subject=subject;
        activate_subject(bank,subject);
    } else z72_af_write(prop,previous);
    changing=0;
    return ok;
}

static int edit_preset(u32 bank,unsigned index,u32 size,u32 subject)
{
    if (index>=2) return 0;
    u32 effective=available_subject(bank,subject);
    if (effective!=subject && subject!=unpack_subject(configuration[bank],index)) return 0;
    u32 next=with_preset(bank,index,size,subject);
    if (!valid(next)) return 0;
    return active_bank==bank && active==index+1 ? activate(bank,active,size,effective,EDIT,next) : save(bank,next);
}

int wide_save_preset(unsigned index,u32 size,u32 subject)
{
    return edit_preset(Z72_AF_PHOTO,index,size,subject);
}

int wide_movie_save(unsigned index,u32 size,u32 subject)
{
    return edit_preset(Z72_AF_MOVIE,index,size,subject);
}

static void update_presets(void)
{
    if (changing) return;
    u32 bank=z72_photo_af_owner_bank();
    static int borrowed;
    if (borrowed) {
        if (bank==Z72_AF_MOVIE && z72_c_photo_settings() && matches(bank)) return;
        deactivate();
        borrowed=0;
    }
    if (active && bank!=active_bank) suspend();
    else if (active && !matches(bank) && bank==z72_af_bank()) {
        deactivate();
        save_selection(bank,0,0,configuration[bank]);
    }
    /* An area borrowed by a held button pauses the presets, not the crop. */
    const u32 live=z72_af_bank();
    if (geometry_pending || crop_for_bank(live)!=applied_crop) {
        const u32 size=active ? preset_size(active_bank,active-1) : 0;
        if (apply_size(live,size)) geometry_pending=0;
    }
    if (bank==Z72_AF_MOVIE && z72_c_photo_settings()) {
        /* The burst copied the area of a held button, not the preset. */
        const u32 preset=z72_photo_af_temporary() ? 0 : pending[Z72_AF_PHOTO],saved=pending[bank];
        if (!active && preset && z72_photo_af_live_ready() && !z72_photo_af_selected_target()) {
            borrowed=activate(bank,preset,preset_size(Z72_AF_PHOTO,preset-1),
                              preset_subject(Z72_AF_PHOTO,preset),RESTORE,0);
            pending[bank]=saved;
        }
        return;
    }
    if (bank==Z72_AF_SWITCHING || !pending[bank] || !z72_photo_af_live_ready() ||
        z72_photo_af_selected_target()) return;
    u32 preset=pending[bank];
    activate(bank,preset,preset_size(bank,preset-1),preset_subject(bank,preset),RESTORE,0);
}

static void update(void)
{
    wide_display_update();
    update_presets();
}

static void movie_idle(void)
{
    if (z72_af_selector()==Z72_AF_MOVIE || active_bank==Z72_AF_MOVIE) update_presets();
}

const struct z72_feature z72_movie_wide={
    .setup=&wide_movie_menu,.load_settings=movie_load,.before_live_idle=movie_idle
};

static struct z72_photo_af_area areas[]={
    {.target=Z72_AF_C1,.base_row=4,.available=z72_af_available,.selected=selected_c1,.select=select_c1,.leave=leave,.backing_row=backing_row},
    {.target=Z72_AF_C2,.base_row=4,.available=z72_af_available,.selected=selected_c2,.select=select_c2,.leave=leave,.backing_row=backing_row},
    {.target=Z72_AF_WIDE_S,.base_row=3,.available=z72_af_available,.selected=selected_small,.leave=leave,
     .backing_row=backing_row,.icon=0x10b9,.outline=0x10ba,.read_subject=read_subject,
     .select_subject=select_subject,.switch_subject=switch_subject},
    {0}
};
#define IMAGE(data) {0x100,sizeof(data),{0,0},data}
static const struct z72_icon_resource images[]={
    IMAGE(wide_c1_foreground),IMAGE(wide_c1_outline),IMAGE(wide_c2_foreground),IMAGE(wide_c2_outline)
};
static void bind(u32 after_labels,u32 icon)
{
    u32 first_label=after_labels-TEXT_COUNT;
    for (u32 i=0;i<2;i++) {
        areas[i].label=first_label+TEXT_C1+i;
        areas[i].read_subject=read_subject;
        areas[i].select_subject=select_subject;
        areas[i].switch_subject=switch_subject;
        areas[i].icon=icon+i*2;
        areas[i].outline=areas[i].icon+1;
    }
}
static const struct z72_menu_resources resources={.icons=4,.images=images,.bind=bind};
static int ready(void)
{
    return wide_geometry_ready() && wide_display_ready() && WORD(0x1187c510u)==3;
}
static void register_services(struct z72_services *services)
{
    services->movie_wide=wide_movie_active;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_custom_wide_af={
    .register_services=register_services,
    .setup=&wide_menu,.resources=&resources,.photo_af=areas,.settings_profiles=profiles,
    .prepare_hooks=ready,.install_hooks=wide_display_install,.update_live=update,
    .diagnostics=&wide_display_diagnostics
};
