/* SPDX-License-Identifier: MIT */
#include "photo_af.h"
#include "wide_subject.h"
#include "photo_af_subject_icons.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define CALL Z72_SWITCH_CALL
#define WORD Z72_SWITCH_WORD
enum { EVENTS=16, FIRST_ID=0x3500 };
static const struct z72_photo_af_area *extra[Z72_AF_MAX+1];
static const struct z72_photo_af_area *base_styles[Z72_AF_NATIVE];
static u32 count=Z72_AF_NATIVE,targets[Z72_AF_ROWS];
static struct af_page {
    u32 ids[Z72_AF_ROWS],size;
    u32 header[6],rows[Z72_AF_ROWS][7],maps[Z72_AF_ROWS],callbacks[5],events[Z72_AF_ROWS][EVENTS][4];
} pages[2];

static const unsigned char native_areas[Z72_AF_NATIVE]={0,1,2,3,4,4,4,6,6,6};
static const unsigned char native_subjects[Z72_AF_NATIVE]={0,0,0,0,0,1,2,0,1,2};
const struct z72_photo_af_subject z72_photo_af_subjects[Z72_AF_SUBJECT_COUNT]={
    {1,6,9},{2,7,10},{3,Z72_AF_BIRD_WIDE,Z72_AF_BIRD_AUTO},
    {5,Z72_AF_VEHICLE_WIDE,Z72_AF_VEHICLE_AUTO},
    {4,Z72_AF_AIRCRAFT_WIDE,Z72_AF_AIRCRAFT},
    {6,Z72_AF_USB_WIDE,Z72_AF_USB_AUTO},{7,Z72_AF_UNIFIED_WIDE,Z72_AF_UNIFIED_AUTO},{0,5,8}
};

/* Movie AF has its own native callbacks, eight rows, and one fewer event
 * per row. Keep the ten photo IDs stable for f2 and existing CFG files. */
static const struct af_native {
    volatile u32 *page;
    const u32 *header,*callbacks;
    u32 page_id,title,rows,maps,first_map,events,stock,icons,icon_ref,init;
    u32 confirm[Z72_AF_NATIVE];
} native[]={
    {(volatile u32 *)0xb2bb8eecu,(const u32 *)0xb185600cu,(const u32 *)0x10967c84u,
     0x00a80002u,0x1181c988u,0x11824624u,0x11873198u,0x1185f5d4u,16,Z72_AF_NATIVE,
     0xb182a174u,0x116cb574u,0x106a7a39u,
     {0x106a7b0d,0x106a7b17,0x106a7b21,0x106a7b2b,0x106a7b35,
      0x106a7b4f,0x106a7b69,0x106a7b83,0x106a7b9d,0x106a7bb7}},
    {(volatile u32 *)0xb2bba8b4u,(const u32 *)0xb1852d3cu,(const u32 *)0x109687ecu,
     0x013e0002u,0x11765808u,0x117699d8u,0x1178a9bcu,0x11785cbcu,15,Z72_AF_MOVIE_NATIVE,
     0xb18477d8u,0x116cb70cu,0x10599cc1u,
     {0x10599d65,0x10599d6f,0x10599d79,0x10599d93,0x10599dad,0x10599dc7,0x10599de1,0x10599dfb}}
};

int z72_photo_af_live_ready(void)
{
    /* A temporary area can look like the one an extension waits for. */
    if (z72_af_selector()==Z72_AF_PHOTO && z72_photo_af_temporary()) return 0;
    return WORD(0xb202f728u)==0xb1821b1cu && CALL(0x1052336bu,u32,void)();
}

u32 z72_photo_af_count(void) { return count; }
u32 z72_photo_af_target(u32 row) { return row<count ? targets[row] : 0; }

u32 z72_photo_af_source_row(u32 row)
{
    return row<Z72_AF_NATIVE ? row : extra[targets[row]]->base_row;
}

u32 z72_photo_af_icon(u32 id)
{
    if (id && id<=Z72_AF_NATIVE) {
        const struct z72_photo_af_area *style=base_styles[id-1];
        return style ? style->base_icon : WORD(native[Z72_AF_PHOTO].rows+(id-1)*28+20);
    }
    return id<=Z72_AF_MAX && extra[id] ? extra[id]->icon : 0xd7u;
}
u32 z72_photo_af_outline(u32 foreground)
{
    if (extra[Z72_AF_WIDE_S] && foreground==extra[Z72_AF_WIDE_S]->icon)
        return extra[Z72_AF_WIDE_S]->outline;
    for (u32 r=Z72_AF_NATIVE;foreground && r<count;++r) {
        const struct z72_photo_af_area *area=extra[targets[r]];
        if (area->icon==foreground && area->outline) return area->outline;
        if (area->base_icon==foreground && area->base_outline) return area->base_outline;
    }
    return foreground;
}
u32 z72_photo_af_name(u32 id)
{
    if (id && id<=Z72_AF_NATIVE) {
        const struct z72_photo_af_area *style=base_styles[id-1];
        return style ? style->base_label : WORD(native[Z72_AF_PHOTO].rows+(id-1)*28);
    }
    return id<=Z72_AF_MAX && extra[id] ? extra[id]->label : 0;
}

const struct z72_photo_af_area *z72_photo_af_base_style(u32 native_label)
{
    for (u32 r=0;r<Z72_AF_NATIVE;++r)
        if (base_styles[r] && native_label==WORD(native[Z72_AF_PHOTO].rows+r*28)) return base_styles[r];
    return 0;
}

static int leave_others(u32 bank,u32 keep)
{
    /* Wide S and C1/C2 share their leave callback, as do each detector's
     * Wide and Auto entries. Invoke each owner only once. */
    for (u32 r=0;r<count;++r) {
        const struct z72_photo_af_area *area=extra[targets[r]];
        if (!area || (keep && area->leave==extra[keep]->leave)) continue;
        u32 first=0;
        while (first<r && (!extra[targets[first]] || extra[targets[first]]->leave!=area->leave)) ++first;
        if (first==r && !area->leave(bank)) return 0;
    }
    return 1;
}

u32 z72_photo_af_available_targets(u32 *ids)
{
    u32 n=0,bank=z72_af_bank();
    if (bank==Z72_AF_SWITCHING) return 0;
    for (u32 r=Z72_AF_NATIVE;r<count;++r) {
        u32 id=targets[r];
        if (extra[id]->available(bank)) {
            if (ids) ids[n]=id;
            ++n;
        }
    }
    return n;
}

void z72_photo_af_dial_order(unsigned char *order,u32 stock,const u32 *ids,u32 extras,u32 after_dynamic)
{
    for (u32 row=0;row<stock;++row) order[row]=row;
    for (u32 i=0;i<extras;++i) {
        u32 row=stock+i;
        order[row]=row;
        if (!after_dynamic || (ids[i]!=Z72_AF_DYNAMIC_M && ids[i]!=Z72_AF_DYNAMIC_L)) continue;
        for (u32 j=row;j>after_dynamic;--j) order[j]=order[j-1];
        order[after_dynamic++]=row;
    }
}

static int native_blocked(u32 bank,u32 id)
{
    return (id==1 && (bank || CALL(0x10580591u,u32,u32,u32)(0x45,0))) ||
           (id==3 && (bank || CALL(0x10580591u,u32,u32,u32)(0x46,0)));
}

u32 z72_photo_af_cycle_targets(u32 *ids)
{
    if (z72_af_bank()!=Z72_AF_PHOTO) return 0;
    u32 focus=z72_af_focus(Z72_AF_PHOTO),n=0;
    if (!z72_af_supported(Z72_AF_PHOTO,focus)) return 0;
    for (u32 id=1;id<=Z72_AF_NATIVE;++id)
        if ((id!=1 || focus==Z72_AF_SINGLE) && (id!=3 || focus==Z72_AF_CONTINUOUS) &&
            !native_blocked(Z72_AF_PHOTO,id)) ids[n++]=id;
    return n+z72_photo_af_available_targets(ids+n);
}

static u32 selected_target(u32 bank)
{
    if (bank!=Z72_AF_SWITCHING)
        for (u32 r=0;r<count;++r)
            if (extra[targets[r]] && extra[targets[r]]->selected(bank)) return targets[r];
    return 0;
}

u32 z72_photo_af_selected_target(void) { return selected_target(z72_af_bank()); }

u32 z72_photo_af_current(void)
{
    if (z72_af_bank()!=Z72_AF_PHOTO) return 0;
    u32 selected=selected_target(Z72_AF_PHOTO);
    if (selected) return selected;
    u32 area=z72_af_area(Z72_AF_PHOTO),subject=0;
    if (area==4 || area==6) subject=z72_af_subject(Z72_AF_PHOTO,area);
    for (u32 r=0;r<Z72_AF_NATIVE;++r)
        if (native_areas[r]==area && native_subjects[r]==subject) return r+1;
    return 0;
}

const u32 *z72_photo_af_subject_mask(u32 subject)
{
    return subject && subject<Z72_AF_SUBJECT_COUNT ? af_i_subject_masks[subject-1] : 0;
}

/* The i menu and f2 both need subject names without C1/C2 presets. */
static u32 subject_first;
static const unsigned short *subject_text(u32 language,u32 offset)
{
    static const unsigned short *const labels[][4]={
        {u"Off",u"People",u"Animals",u"Subject detection"},
        {u"关闭",u"人物",u"动物",u"主体识别"},
        {u"關閉",u"人物",u"動物",u"主體偵測"}
    };
    return labels[language][offset];
}

static void bind_subjects(u32 first,u32 icon)
{
    (void)icon;
    subject_first=first;
}

static const struct z72_menu_resources subject_resources={
    .labels=4,.label=subject_text,.bind=bind_subjects
};
const struct z72_feature z72_af_subject_labels={.resources=&subject_resources};

u32 z72_photo_af_subject_label(u32 subject)
{
    if (subject<WIDE_SUBJECT_BIRDS) return subject_first+subject;
    if (subject==~0u) return subject_first+3;
    const struct wide_subject_provider *provider=wide_subject_provider(subject);
    return provider ? provider->label : 0;
}

static u32 subject_target(const struct z72_photo_af_subject *subject,u32 native_area)
{
    return native_area==Z72_SUBJECT_AF_AUTO ? subject->automatic : subject->wide;
}

void z72_photo_af_cycle_subject(u32 mask)
{
    const u32 bank=Z72_AF_PHOTO;
    if (z72_af_bank()!=bank || !z72_af_available(bank)) return;
    u32 native_area=z72_af_area(bank);
    u32 current=z72_photo_af_current();
    const struct z72_photo_af_area *preset=extra[current];
    int custom=preset && preset->switch_subject;
    if (!custom && (current==Z72_AF_TRACKING ||
        (native_area!=Z72_SUBJECT_AF_WIDE && native_area!=Z72_SUBJECT_AF_AUTO))) return;

    u32 active_subject=custom ? preset->read_subject(current) : 0;
    u32 index=0;
    for (;index<Z72_AF_SUBJECT_COUNT;++index) {
        const struct z72_photo_af_subject *entry=&z72_photo_af_subjects[index];
        if (custom ? entry->subject==active_subject : subject_target(entry,native_area)==current) break;
    }
    if (index==Z72_AF_SUBJECT_COUNT) return;
    for (u32 step=1;step<Z72_AF_SUBJECT_COUNT;++step) {
        if (++index==Z72_AF_SUBJECT_COUNT) index=0;
        const struct z72_photo_af_subject *entry=&z72_photo_af_subjects[index];
        u32 target=subject_target(entry,custom ? Z72_SUBJECT_AF_WIDE : native_area);
        if (!(mask&(1u<<entry->subject)) ||
            (target>Z72_AF_NATIVE && (!extra[target] || !extra[target]->available(bank)))) continue;
        /* The photographer changes the temporary area, so it stays. */
        if (z72_photo_af_temporary() && !z72_photo_af_leave_extensions(bank)) return;
        if (custom) {
            if (preset->switch_subject(current,entry->subject)) z72_photo_af_sync_icon();
        } else if (target<=Z72_AF_NATIVE) {
            if (!leave_others(bank,0)) return;
            z72_af_write(z72_af_subject_property(bank,native_area),entry->subject);
            z72_photo_af_sync_icon();
        } else {
            z72_photo_af_select(bank,target);
        }
        return;
    }
}

/* The movie table has no Pinpoint or Dynamic row. The shared extension
 * entries all use native backing rows after both omissions. */
static u32 backing_row(const struct z72_photo_af_area *area,u32 bank)
{
    u32 row=area->backing_row ? area->backing_row(bank) : area->base_row;
    return row-(Z72_AF_NATIVE-native[bank].stock);
}

u32 z72_photo_af_sync_hud(u32 bank,u32 *target)
{
    static volatile u32 *overridden;
    static u32 saved;
    u32 id=selected_target(bank);
    *target=id;
    volatile u32 *cell=0;
    if (id) {
        u32 row=backing_row(extra[id],bank);
        if (row<native[bank].stock) cell=(volatile u32 *)(native[bank].icons+20*row+8);
    }
    u32 icon=id ? extra[id]->icon : 0;
    if (!id && bank==Z72_AF_PHOTO) {
        for (u32 r=0;r<Z72_AF_NATIVE;++r) {
            if (!base_styles[r] || !base_styles[r]->base_selected()) continue;
            cell=(volatile u32 *)(native[bank].icons+20*r+8);
            icon=base_styles[r]->base_icon;
            break;
        }
    }
    if (cell!=overridden) {
        if (overridden) *overridden=saved;
        if (cell) saved=*cell;
        overridden=cell;
    }
    if (cell && *cell!=icon) *cell=icon;
    return cell ? icon : 0;
}

u32 z72_photo_af_sync_icon(void)
{
    u32 target;
    return z72_photo_af_sync_hud(z72_af_bank(),&target);
}

int z72_photo_af_leave_extensions(u32 bank)
{
    if (bank>Z72_AF_MOVIE) return 0;
    int ok=leave_others(bank,0);
    if (ok && bank==Z72_AF_PHOTO) z72_photo_af_borrow_keep();
    z72_photo_af_sync_icon();
    return ok;
}

static int set_native(u32 bank,u32 id)
{
    u32 area=native_areas[id-1];
    if (!z72_af_write(z72_af_area_property(bank),area)) return 0;
    return (area!=4 && area!=6) || z72_af_write(z72_af_subject_property(bank,area),native_subjects[id-1]);
}

int z72_photo_af_select_native(u32 id)
{
    return id && id<=Z72_AF_NATIVE && z72_af_bank()==Z72_AF_PHOTO &&
        !native_blocked(Z72_AF_PHOTO,id) && set_native(Z72_AF_PHOTO,id);
}

const struct z72_photo_af_area *z72_photo_af_extension(u32 id)
{
    return id<=Z72_AF_MAX ? extra[id] : 0;
}

int z72_photo_af_select_subject(u32 bank,u32 id,u32 subject)
{
    if (!id || id>Z72_AF_MAX || bank>Z72_AF_MOVIE || z72_af_bank()!=bank) return 0;
    if (id>Z72_AF_NATIVE || (id==Z72_AF_WIDE_S && subject && subject!=~0u)) {
        const struct z72_photo_af_area *area=extra[id];
        int ok=area && area->available(bank) && leave_others(bank,id) &&
            (subject!=~0u && area->select_subject ? area->select_subject(bank,id,subject) : area->select(bank));
        if (ok && bank==Z72_AF_PHOTO) z72_photo_af_borrow_keep();
        z72_photo_af_sync_icon();
        return ok;
    }
    return !native_blocked(bank,id) && z72_photo_af_leave_extensions(bank) && set_native(bank,id);
}

int z72_photo_af_select(u32 bank,u32 id)
{
    return z72_photo_af_select_subject(bank,id,~0u);
}

/* Movie lacks photo IDs 1 and 3. All other native IDs are stable. */
static u32 native_row(u32 bank,u32 id)
{
    if (bank==Z72_AF_PHOTO) return id-1;
    return id==2 ? 0 : id-3;
}

/* Bind both OK and touch to a specific page and row. A native area can
 * be edited from the inactive shooting menu without leaving the live bank. */
static u32 confirm(u32 bank,u32 row,u32 a,u32 b,u32 c,u32 d)
{
    const struct af_native *n=&native[bank];
    u32 target=pages[bank].ids[row];
    if (target>Z72_AF_NATIVE) return !z72_photo_af_select(bank,target);
    if (!z72_photo_af_leave_extensions(bank)) return 1;
    u32 source=native_row(bank,target);
    return ((z72_menu_callback)n->confirm[source])(a,b,c,d);
}
#define PICK(n) static u32 pick##n(u32 a,u32 b,u32 c,u32 d) { return confirm(0,n,a,b,c,d); } \
                static u32 movie##n(u32 a,u32 b,u32 c,u32 d) { return confirm(1,n,a,b,c,d); }
PICK(0) PICK(1) PICK(2) PICK(3) PICK(4) PICK(5) PICK(6) PICK(7)
PICK(8) PICK(9) PICK(10) PICK(11) PICK(12) PICK(13) PICK(14)
PICK(15) PICK(16) PICK(17) PICK(18) PICK(19) PICK(20) PICK(21) PICK(22) PICK(23) PICK(24)
#undef PICK

static void page_init(const u32 *p,u32 bank)
{
    const struct af_native *n=&native[bank];
    struct af_page *page=&pages[bank];
    CALL(n->init,void,const u32 *)(p);
    int live=z72_af_bank()==bank;
    for (u32 r=0;r<page->size;++r) {
        const struct z72_photo_af_area *area=extra[page->ids[r]];
        if (!area) continue;
        u32 id=page->rows[r][6];
        if (area->target>Z72_AF_NATIVE)
            CALL(0x1063ad1bu,void,const u32 *,u32,u32)(p,id,!live || !area->available(bank));
        if (!live || !area->selected(bank)) continue;
        u32 row=backing_row(area,bank);
        if (row>=n->stock) continue;
        CALL(0x1063ac0du,void,const u32 *,u32,u32)(p,WORD(n->rows+28*row+24),0);
        if (CALL(0x1063bf77u,u32,void)()!=1) CALL(0x10638983u,void,const u32 *,u32)(p,id);
        CALL(0x1063ac0du,void,const u32 *,u32,u32)(p,id,1);
    }
}
static void photo_init(const u32 *p) { page_init(p,Z72_AF_PHOTO); }
static void movie_init(const u32 *p) { page_init(p,Z72_AF_MOVIE); }

static int ready(const struct af_native *n)
{
    const volatile u32 *p=n->page;
    const u32 *h=n->header;
    if (p[0]!=n->page_id || p[1]!=0xb2bb7238u || p[4]!=(u32)n->callbacks || p[9] ||
        p[10]!=(u32)h || n->callbacks[0]!=n->init || h[0]!=0x1000u || h[1]!=0x1187c570u ||
        h[2]!=n->title || h[3]!=n->rows || h[4]!=n->maps || h[5]!=(0x80000u|n->stock) ||
        WORD(n->icon_ref)!=n->icons || WORD(n->icon_ref+4)!=n->stock) return 0;
    const u32 *maps=(const u32 *)h[4];
    for (u32 row=0;row<n->stock;++row) {
        if (maps[row]!=n->first_map+row*n->events*16u) return 0;
        const u32 (*events)[4]=(const u32 (*)[4])maps[row];
        if (events[6][0]!=0x257 || events[11][0]!=0x27d ||
            events[6][1]!=n->confirm[row] || events[11][1]!=n->confirm[row] ||
            events[6][2] || events[11][2] || events[6][3]!=0x431 || events[11][3]!=0x431 ||
            events[n->events-1][0]!=0x31a) return 0;
    }
    return 1;
}

static void build_page(u32 bank)
{
    static const z72_menu_callback actions[][Z72_AF_MAX]={
        {pick0,pick1,pick2,pick3,pick4,pick5,pick6,pick7,pick8,pick9,pick10,pick11,pick12,
         pick13,pick14,pick15,pick16,pick17,pick18,pick19,pick20,pick21,pick22,pick23,pick24},
        {movie0,movie1,movie2,movie3,movie4,movie5,movie6,movie7,movie8,movie9,movie10,movie11,
         movie12,movie13,movie14,movie15,movie16,movie17,movie18,movie19,movie20,movie21,movie22,movie23,movie24}
    };
    const struct af_native *n=&native[bank];
    struct af_page *page=&pages[bank];
    void *(*copy)(void *,const void *,u32)=(void *)0x10360facu;
    copy(page->header,n->header,sizeof(page->header));
    copy(page->callbacks,n->callbacks,sizeof(page->callbacks));
    page->callbacks[0]=bank ? (u32)movie_init : (u32)photo_init;
    /* Keep photo S/M/L together. Movie native IDs
     * skip photo IDs 1 and 3, without changing the IDs stored by f2. */
    page->size=0;
    for (u32 id=1;id<=Z72_AF_NATIVE;++id) {
        if (bank && (id==1 || id==3)) continue;
        page->ids[page->size++]=id;
        if (!base_styles[id-1]) continue;
        for (u32 r=Z72_AF_NATIVE;r<count;++r)
            if (extra[targets[r]]->base_row==id-1) page->ids[page->size++]=targets[r];
    }
    for (u32 r=Z72_AF_NATIVE;r<count;++r)
        if (!base_styles[extra[targets[r]]->base_row]) page->ids[page->size++]=targets[r];
    for (u32 r=0;r<page->size;++r) {
        u32 id=page->ids[r];
        const struct z72_photo_af_area *area=id>Z72_AF_NATIVE ? extra[id] : 0;
        u32 source=native_row(bank,area ? area->base_row+1 : id);
        copy(page->rows[r],(const u32 *)n->rows+source*7,sizeof(page->rows[r]));
        copy(page->events[r],(const void *)WORD(n->maps+4*source),n->events*sizeof(page->events[r][0]));
        if (area || base_styles[id-1]) {
            page->rows[r][0]=z72_photo_af_name(id);
            page->rows[r][5]=z72_photo_af_icon(id);
            if (area) page->rows[r][6]=FIRST_ID+id;
        }
        page->events[r][6][1]=page->events[r][11][1]=(u32)actions[bank][r];
        page->maps[r]=(u32)page->events[r];
    }
    page->header[3]=(u32)page->rows;
    page->header[4]=(u32)page->maps;
    page->header[5]=0x80000u|page->size;
}

int z72_photo_af_prepare(void)
{
    for (u32 r=0;r<Z72_AF_NATIVE;++r) targets[r]=r+1;
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_photo_af_area *area=z72_feature_registry[i]->photo_af;
        for (;area && area->target;++area) {
            u32 id=area->target;
            /* Subject-enabled S reuses the native S row and dial position. */
            if (id==Z72_AF_WIDE_S) {
                if (extra[id] || area->base_row!=id-1 || !area->select_subject || !area->read_subject) return 0;
                extra[id]=area;
                continue;
            }
            if (id<=Z72_AF_NATIVE || id>Z72_AF_MAX || extra[id] || area->base_row>=Z72_AF_NATIVE ||
                (area->base_row<4 && id!=Z72_AF_DYNAMIC_M && id!=Z72_AF_DYNAMIC_L) || count==Z72_AF_ROWS) return 0;
            if (area->base_label) {
                if (base_styles[area->base_row] || !area->base_icon || !area->base_selected) return 0;
                base_styles[area->base_row]=area;
            }
            extra[id]=area;
            targets[count++]=id;
        }
    }
    if (count==Z72_AF_NATIVE) return 1;
    if (!ready(&native[0]) || !ready(&native[1]) || !z72_photo_af_hud_ready()) return 0;
    build_page(Z72_AF_PHOTO);
    build_page(Z72_AF_MOVIE);
    return 1;
}

void z72_photo_af_publish(void)
{
    if (count==Z72_AF_NATIVE) return;
    __asm__ volatile("dmb sy" ::: "memory");
    for (u32 bank=0;bank<2;++bank) {
        native[bank].page[4]=(u32)pages[bank].callbacks;
        native[bank].page[10]=(u32)pages[bank].header;
    }
}
