/* SPDX-License-Identifier: MIT */
#include "photo_af.h"
#include "setup_switch.h"

typedef z72_u32 u32;
#define CALL Z72_SWITCH_CALL
#define WORD Z72_SWITCH_WORD
#define PAGE ((volatile u32 *)0xb2bb8eecu)
#define HEADER ((const u32 *)0xb185600cu)
#define CALLBACKS ((const u32 *)0x10967c84u)
enum { EVENTS=16, FIRST_ID=0x3500, I_AREA_ICONS=0xb182a174u };
static const struct z72_photo_af_area *extra[Z72_AF_MAX+1];
static u32 count=Z72_AF_NATIVE,targets[Z72_AF_ROWS];
static const struct z72_photo_af_area *base_styles[Z72_AF_NATIVE];
static u32 page_targets[Z72_AF_ROWS];
static struct {
    u32 header[6],rows[Z72_AF_ROWS][7],maps[Z72_AF_ROWS],callbacks[5],events[Z72_AF_ROWS][EVENTS][4];
} page;

static const unsigned char native_areas[Z72_AF_NATIVE]={0,1,2,3,4,4,4,6,6,6};
static const unsigned char native_subjects[Z72_AF_NATIVE]={0,0,0,0,0,1,2,0,1,2};

static const z72_u32 stock_confirm[Z72_AF_NATIVE]={
    0x106a7b0d,0x106a7b17,0x106a7b21,0x106a7b2b,0x106a7b35,
    0x106a7b4f,0x106a7b69,0x106a7b83,0x106a7b9d,0x106a7bb7
};

int z72_photo_af_movie(void)
{
    /* The shooting mode and the native property bank can switch on different frames. */
    return WORD(0xb25519b8u) || CALL(0x1063c7d5u,u32,u32)(0x168c);
}

int z72_photo_af_live_ready(void)
{
    /* A temporary area can look like the one an extension waits for. */
    return !z72_photo_af_temporary() && WORD(0xb202f728u)==0xb1821b1cu && CALL(0x1052336bu,u32,void)();
}

int z72_photo_af_suspended(void) { return z72_photo_af_temporary() || z72_photo_af_movie(); }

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
        return style ? style->base_icon : WORD(0x11824624u+(id-1)*28+20);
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
        return style ? style->base_label : WORD(0x11824624u+(id-1)*28);
    }
    return id<=Z72_AF_MAX && extra[id] ? extra[id]->label : 0;
}

const struct z72_photo_af_area *z72_photo_af_base_style(u32 native_label)
{
    for (u32 r=0;r<Z72_AF_NATIVE;++r)
        if (base_styles[r] && native_label==WORD(0x11824624u+r*28)) return base_styles[r];
    return 0;
}

static int leave_others(u32 keep)
{
    for (u32 r=0;r<count;++r) {
        u32 id=targets[r];
        if (!extra[id]) continue;
        /* Presets sharing one leave callback own the same native AF banks.
         * Their select callback switches those banks as one operation. */
        if (keep && extra[id]->leave==extra[keep]->leave) continue;
        if (!extra[id]->leave()) return 0;
    }
    return 1;
}

u32 z72_photo_af_available_targets(u32 *ids)
{
    u32 n=0;
    for (u32 r=Z72_AF_NATIVE;r<count;++r) {
        u32 id=targets[r];
        if (extra[id]->available()) {
            if (ids) ids[n]=id;
            ++n;
        }
    }
    return n;
}

static int native_blocked(u32 id)
{
    return (id==1 && CALL(0x10580591u,u32,u32,u32)(0x45,0)) ||
        (id==3 && CALL(0x10580591u,u32,u32,u32)(0x46,0));
}

u32 z72_photo_af_cycle_targets(u32 *ids)
{
    if (z72_photo_af_movie()) return 0;
    u32 focus=CALL(0x1063c7d5u,u32,u32)(0x56b),n=0;
    if (focus!=1 && focus!=2) return 0;
    for (u32 id=1;id<=Z72_AF_NATIVE;++id)
        if ((id!=1 || focus==1) && (id!=3 || focus==2) && !native_blocked(id)) ids[n++]=id;
    return n+z72_photo_af_available_targets(ids+n);
}

u32 z72_photo_af_selected_target(void)
{
    for (u32 r=0;r<count;++r)
        if (extra[targets[r]] && extra[targets[r]]->selected()) return targets[r];
    return 0;
}

u32 z72_photo_af_current(void)
{
    u32 selected=z72_photo_af_selected_target();
    if (selected) return selected;
    u32 area=CALL(0x1063c7d5u,u32,u32)(0x56c),subject=0;
    if (area==4 || area==6)
        subject=CALL(0x1063c7d5u,u32,u32)(area==4 ? 0x58a : 0x58b);
    for (u32 r=0;r<Z72_AF_NATIVE;++r)
        if (native_areas[r]==area && native_subjects[r]==subject) return r+1;
    return 0;
}

/* The i-menu root tile uses one resource per native area row. Its picker
 * and dial have separate lists. Temporarily alias only the active backing
 * row, including its subject subtype, and return the displayed resource. */
u32 z72_photo_af_sync_icon(void)
{
    static volatile u32 *overridden;
    static u32 saved;
    u32 id=z72_photo_af_selected_target();
    u32 row=id ? extra[id]->backing_row() : Z72_AF_NATIVE;
    if (!id) {
        for (u32 r=0;r<Z72_AF_NATIVE;++r) {
            if (!base_styles[r] || !base_styles[r]->base_selected()) continue;
            id=r+1;
            row=r;
            break;
        }
    }
    u32 icon=extra[id] ? extra[id]->icon : id ? z72_photo_af_icon(id) : 0;
    volatile u32 *cell=row<Z72_AF_NATIVE ? (volatile u32 *)(I_AREA_ICONS+20*row+8) : 0;
    if (cell!=overridden) {
        if (overridden) *overridden=saved;
        if (cell) saved=*cell;
        overridden=cell;
    }
    if (cell && *cell!=icon) *cell=icon;
    return cell ? icon : 0;
}

int z72_photo_af_leave_extensions(void)
{
    int ok=leave_others(0);
    if (ok) z72_photo_af_borrow_keep();
    z72_photo_af_sync_icon();
    return ok;
}

static int set_native(u32 id)
{
    u32 area=native_areas[id-1];
    CALL(0x1063c7e1u,u32,u32,u32)(0x56c,area);
    if (CALL(0x1063c7d5u,u32,u32)(0x56c)!=area) return 0;
    if (area==4 || area==6) {
        u32 prop=area==4 ? 0x58a : 0x58b;
        CALL(0x1063c7e1u,u32,u32,u32)(prop,native_subjects[id-1]);
        return CALL(0x1063c7d5u,u32,u32)(prop)==native_subjects[id-1];
    }
    return 1;
}

int z72_photo_af_select_native(u32 id)
{
    return id && id<=Z72_AF_NATIVE && !native_blocked(id) && set_native(id);
}

const struct z72_photo_af_area *z72_photo_af_extension(u32 id)
{
    return id<=Z72_AF_MAX ? extra[id] : 0;
}

int z72_photo_af_select_subject(u32 id,u32 subject)
{
    if (!id || id>Z72_AF_MAX) return 0;
    if (id>Z72_AF_NATIVE || (id==Z72_AF_WIDE_S && subject && subject!=~0u)) {
        const struct z72_photo_af_area *area=extra[id];
        int ok=area && area->available() && leave_others(id) &&
            (subject!=~0u && area->select_subject ? area->select_subject(id,subject) : area->select());
        if (ok) z72_photo_af_borrow_keep();
        z72_photo_af_sync_icon();
        return ok;
    }
    return !native_blocked(id) && z72_photo_af_leave_extensions() && set_native(id);
}

int z72_photo_af_select(u32 id)
{
    return z72_photo_af_select_subject(id,~0u);
}

/* Bind confirmation to a row, including touch when the cursor has not moved. */
static u32 confirm(u32 row,u32 a,u32 b,u32 c,u32 d)
{
    u32 target=page_targets[row];
    if (target>Z72_AF_NATIVE) return !z72_photo_af_select(target);
    if (!z72_photo_af_leave_extensions()) return 1;
    return ((z72_menu_callback)stock_confirm[target-1])(a,b,c,d);
}
#define PICK(n) static u32 pick##n(u32 a,u32 b,u32 c,u32 d) { return confirm(n,a,b,c,d); }
PICK(0) PICK(1) PICK(2) PICK(3) PICK(4) PICK(5) PICK(6) PICK(7)
PICK(8) PICK(9) PICK(10) PICK(11) PICK(12) PICK(13) PICK(14)
PICK(15) PICK(16) PICK(17) PICK(18) PICK(19) PICK(20) PICK(21)
#undef PICK

static void page_init(const u32 *p)
{
    CALL(0x106a7a39u,void,const u32 *)(p);
    for (u32 r=0;r<count;++r) {
        const struct z72_photo_af_area *area=extra[page_targets[r]];
        if (!area) continue;
        u32 id=page.rows[r][6];
        if (area->target>Z72_AF_NATIVE)
            CALL(0x1063ad1bu,void,const u32 *,u32,u32)(p,id,!area->available());
        if (!area->selected()) continue;
        u32 native_id=WORD(0x11824624u+28*area->backing_row()+24);
        CALL(0x1063ac0du,void,const u32 *,u32,u32)(p,native_id,0);
        if (CALL(0x1063bf77u,u32,void)()!=1) CALL(0x10638983u,void,const u32 *,u32)(p,id);
        CALL(0x1063ac0du,void,const u32 *,u32,u32)(p,id,1);
    }
}

static int ready(void)
{
    if (PAGE[0]!=0x00a80002u || PAGE[1]!=0xb2bb7238u ||
        PAGE[4]!=(z72_u32)CALLBACKS || PAGE[9] ||
        PAGE[10]!=(z72_u32)HEADER ||
        CALLBACKS[0]!=0x106a7a39u ||
        HEADER[0]!=0x1000u || HEADER[1]!=0x1187c570u ||
        HEADER[2]!=0x1181c988u || HEADER[3]!=0x11824624u ||
        HEADER[4]!=0x11873198u || HEADER[5]!=0x8000au) return 0;
    const z72_u32 *maps=(const z72_u32 *)HEADER[4];
    for (z72_u32 row=0;row<Z72_AF_NATIVE;++row) {
        if (maps[row]!=0x1185f5d4u+row*0x100u) return 0;
        const z72_u32 (*events)[4]=(const z72_u32 (*)[4])maps[row];
        if (events[6][0]!=0x257 || events[11][0]!=0x27d ||
            events[6][1]!=stock_confirm[row] || events[11][1]!=stock_confirm[row] ||
            events[6][2] || events[11][2] || events[6][3]!=0x431 || events[11][3]!=0x431 ||
            events[EVENTS-1][0]!=0x31a) return 0;
    }
    return 1;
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
                count==Z72_AF_ROWS) return 0;
            if (area->base_label) {
                if (base_styles[area->base_row] || !area->base_icon || !area->base_selected) return 0;
                base_styles[area->base_row]=area;
            }
            extra[id]=area;
            targets[count++]=id;
        }
    }
    if (count==Z72_AF_NATIVE) return 1;
    if (!ready() || !z72_photo_af_hud_ready() ||
        WORD(0x116cb574u)!=I_AREA_ICONS || WORD(0x116cb578u)!=Z72_AF_NATIVE) return 0;
    static const z72_menu_callback actions[]={pick0,pick1,pick2,pick3,pick4,pick5,pick6,pick7,
                                               pick8,pick9,pick10,pick11,pick12,pick13,pick14,pick15,pick16,pick17,pick18,
                                               pick19,pick20,pick21};
    _Static_assert(sizeof(actions)/sizeof(*actions)==Z72_AF_ROWS,"One action per photo AF row");
    void *(*copy)(void *,const void *,u32)=(void *)0x10360facu;
    copy(page.header,HEADER,sizeof(page.header));
    copy(page.callbacks,CALLBACKS,sizeof(page.callbacks));
    page.callbacks[0]=(u32)page_init;
    u32 next=0;
    for (u32 r=0;r<Z72_AF_NATIVE;++r) {
        page_targets[next++]=r+1;
        if (base_styles[r]) page_targets[next++]=base_styles[r]->target;
    }
    for (u32 r=Z72_AF_NATIVE;r<count;++r) {
        const struct z72_photo_af_area *area=extra[targets[r]];
        if (!area->base_label) page_targets[next++]=area->target;
    }
    for (u32 r=0;r<count;++r) {
        u32 target=page_targets[r];
        const struct z72_photo_af_area *area=extra[target];
        u32 source=area ? area->base_row : target-1;
        copy(page.rows[r],(const u32 *)HEADER[3]+source*7,sizeof(page.rows[r]));
        copy(page.events[r],(const void *)WORD(HEADER[4]+4*source),sizeof(page.events[r]));
        page.rows[r][0]=z72_photo_af_name(target);
        page.rows[r][5]=z72_photo_af_icon(target);
        if (target>Z72_AF_NATIVE) page.rows[r][6]=FIRST_ID+target;
        page.events[r][6][1]=page.events[r][11][1]=(u32)actions[r];
        page.maps[r]=(u32)page.events[r];
    }
    page.header[3]=(u32)page.rows;
    page.header[4]=(u32)page.maps;
    page.header[5]=0x80000u|count;
    return 1;
}

void z72_photo_af_publish(void)
{
    if (count==Z72_AF_NATIVE) return;
    __asm__ volatile("dmb sy" ::: "memory");
    PAGE[4]=(u32)page.callbacks;
    PAGE[10]=(u32)page.header;
}
