/* SPDX-License-Identifier: MIT. Independent owner fork, not an upstream release. */
#include "menu_placement.h"
#include "modules.h"
#include "setup_switch.h"
#include "custom_menu.h"

/* The only placement policy. Zero means before the first stock row; END means
 * after the last. A missing/ambiguous label keeps that feature's upstream slot,
 * including its original host. Order breaks ties; registry order is stable last. */
#define P(name,host,anchor,order) {Z72_INDEX_##name,Z72_HOST_##host,anchor,order}
static const struct z72_placement placements[]={
    P(iso_double_click,F,Z72_ANCHOR_END,0),
    P(portrait_display,SETUP,0x724,0),
    P(custom_disp,D,Z72_ANCHOR_END,2), /* each opens monitor and viewfinder pages */
    P(custom_movie_disp,D,Z72_ANCHOR_END,3),
    P(wifi_settings,SETUP,0x75b,2),
    P(ftp_upload,SETUP,0x75b,0),
    P(browser_gallery,SETUP,0x75b,1),
    P(control_panel_battery,SETUP,0x3fe,1),
    P(firmware_info,SETUP,Z72_ANCHOR_END,0),
    P(diagnostics,SETUP,Z72_ANCHOR_END,1),
    P(pixel_shift,PHOTO,0x673,0),
    P(auto_capture,PHOTO,0x673,1), /* after Pixel shift shooting, last Photo item on the Z 8/Z 9 */
    P(pre_capture,D,0x26c,0), /* after d2 Max. continuous release (Nikon d3) */
    P(photo_highlights,D,Z72_ANCHOR_END,0),
    P(shutter_sound,SETUP,0x517,0),
    P(trap_focus,A,Z72_ANCHOR_END,0),
    P(composition_reference,D,Z72_ANCHOR_END,1),
    P(tracking_reacquire,A,Z72_ANCHOR_END,1),
    P(custom_wide_af,PHOTO,0x22a,0),
    P(people_af,PHOTO,0x22a,1), /* after AF-area mode (Nikon: AF subject detection options) */
    /* Starlight view: no entry, upstream's Photo menu slot (owner decision; Nikon
     * has it in Custom d on other bodies, nowhere in the Photo menu). */
    P(screenshots,SETUP,0x795,0), /* after Save/load menu settings (card file utility) */
    P(movie_raw,MOVIE,0x5f9,0),
    P(slow_shutter,MOVIE,0x5f9,1),
    P(movie_bitrate,MOVIE,0x3e1,0),
    P(filtered_playback,PLAYBACK,0x7b9,0),
    P(inverted_playback,PLAYBACK,0x178,0),
};
#undef P

struct native_host { z72_u32 header,rows,maps,count,page; };
static const struct native_host hosts[Z72_HOST_COUNT]={
    {Z72_SETUP_MENU,0x117d2e48,0x11810d08,42,SETUP_PAGE},
    {0xb18556dc,0x11820628,0x11872874,36,0xb2bb7e14},
    {0xb1852724,0x11766f68,0x1178a3ac,29,0xb2bb9d88},
    {0xb1853984,0x117bae48,0x117c3464,11,0xb2bb7524},
    {0xb1850564,0x116e0130,0x1171e4e8,61,0xb2bbad00},
    {0xb1850564,0x116e0130,0x1171e4e8,61,0xb2bbad00},
    {0xb1850564,0x116e0130,0x1171e4e8,61,0xb2bbad00},
    {0,0,0,5,ROTATION_PAGE}, /* DISP root: Display 1-5 (no master switch row). */
};
/* Stock rows of the logical Custom groups in the shared 61-row list:
 * a1..a12, d1..d14 and f1..f12 (guarded by z72_custom_menu_probe; confirmed by
 * the C 1.70 stock dump, docs/native-menu-placement.md stage 6). */
static const struct { z72_u32 first,end; } groups[3]={{0,12},{19,33},{40,52}};
static z72_u32 disp_header;
void z72_placement_submenu(const z72_u32 *header) { disp_header=(z72_u32)header; }

/* Each feature's own row, then the movie rows of photo features in the same order. */
enum { LOCATIONS=2*Z72_FEATURE_COUNT };
static struct location {
    z72_u32 host,boundary,order,row,id,*cell;
} locations[LOCATIONS];

static z72_u32 feature_of(z72_u32 i) { return i<Z72_FEATURE_COUNT ? i : i-Z72_FEATURE_COUNT; }
static const struct z72_feature_setup *row_setup(z72_u32 i)
{
    const struct z72_feature_setup *s=z72_feature_visible_menu(feature_of(i));
    if (i<Z72_FEATURE_COUNT) return s;
    return s && s->group==Z72_PHOTO_GROUP ? s->movie : 0;
}

static int in_group(z72_u32 i,enum z72_menu_group group)
{
    const struct z72_feature_setup *s=row_setup(i);
    return s && (i<Z72_FEATURE_COUNT ? s->group : Z72_MOVIE_AF_GROUP)==group;
}

static z72_u32 before_in_group(z72_u32 end,enum z72_menu_group group)
{
    z72_u32 n=0;
    for (z72_u32 i=0;i<end;++i) if (in_group(i,group)) ++n;
    return n;
}

/* The slot of a row's setup group. */
static void default_slot(z72_u32 i,enum z72_menu_group group)
{
    struct location *l=&locations[i];
    const z72_u32 ordinal=before_in_group(i,group);
    l->order=ordinal;
    switch (group) {
    case Z72_SETUP_GROUP: l->host=Z72_HOST_SETUP; l->boundary=0; l->id=0x2fff-ordinal; break;
    case Z72_SETUP_BOTTOM_GROUP: {
        const z72_u32 leading=before_in_group(LOCATIONS,Z72_SETUP_GROUP);
        l->host=Z72_HOST_SETUP; l->boundary=42; l->id=0x2fff-leading-ordinal; break;
    }
    case Z72_PHOTO_GROUP: l->host=Z72_HOST_PHOTO; l->boundary=36; l->id=0x3320+ordinal; break;
    case Z72_MOVIE_GROUP: l->host=Z72_HOST_MOVIE; l->boundary=7; l->id=0x3270+ordinal; break;
    case Z72_MOVIE_BOTTOM_GROUP: {
        const z72_u32 leading=before_in_group(LOCATIONS,Z72_MOVIE_GROUP);
        l->host=Z72_HOST_MOVIE; l->boundary=29; l->id=0x3270+leading+ordinal; break;
    }
    case Z72_MOVIE_AF_GROUP: {
        /* Below every other row at the end of the menu. */
        const z72_u32 leading=before_in_group(LOCATIONS,Z72_MOVIE_GROUP)+before_in_group(LOCATIONS,Z72_MOVIE_BOTTOM_GROUP);
        l->host=Z72_HOST_MOVIE; l->boundary=29; l->order=Z72_FEATURE_COUNT+ordinal; l->id=0x3270+leading+ordinal; break;
    }
    case Z72_PLAYBACK_TOP_GROUP: l->host=Z72_HOST_PLAYBACK; l->boundary=0; l->id=0x2e3f-ordinal; break;
    default: l->host=Z72_HOST_PLAYBACK; l->boundary=8; l->id=0x2e3c-ordinal; break;
    }
}

static int same_page(z72_u32 a,z72_u32 b)
{
    return a==b || (a>=Z72_HOST_A && a<=Z72_HOST_F && b>=Z72_HOST_A && b<=Z72_HOST_F);
}

static int before(z72_u32 a,z72_u32 b)
{
    const struct location *x=&locations[a],*y=&locations[b];
    return x->boundary<y->boundary || (x->boundary==y->boundary &&
        (x->order<y->order || (x->order==y->order && a<b)));
}

void z72_placement_init(void)
{
    for (z72_u32 i=0;i<LOCATIONS;++i) {
        struct location *l=&locations[i];
        l->host=Z72_HOST_COUNT; l->cell=0;
        const struct z72_feature_setup *s=row_setup(i);
        if (!s) continue; /* Hidden for this boot: no row, number or image. */
        default_slot(i,i<Z72_FEATURE_COUNT ? s->group : Z72_MOVIE_AF_GROUP);
        for (z72_u32 p=0;p<sizeof(placements)/sizeof(*placements);++p) {
            const struct z72_placement *target=&placements[p];
            if (target->feature!=i || target->host>=Z72_HOST_COUNT) continue;
            if (target->host==Z72_HOST_DISP) {
                /* The owned DISP root is prepared later by its feature. Its
                 * own rows retain their order; children are table-led. */
                if (target->anchor==Z72_ANCHOR_END || !target->anchor) {
                    l->host=target->host; l->boundary=target->anchor ? hosts[Z72_HOST_DISP].count : 0;
                    l->order=target->order;
                }
                continue;
            }
            const struct native_host *h=&hosts[target->host];
            if (!h->header || (target->host>=Z72_HOST_A && !z72_custom_menu_available())) continue;
            const z72_u32 *header=(const z72_u32 *)h->header;
            if (header[3]!=h->rows || header[4]!=h->maps || (header[5]&0xffff)!=h->count) continue;
            z72_u32 found=0,boundary=0;
            /* Custom hosts search and append only inside their own group, so a
             * label repeated in another group (f/g share several) cannot match. */
            const int custom=target->host>=Z72_HOST_A;
            const z72_u32 first=custom ? groups[target->host-Z72_HOST_A].first : 0;
            const z72_u32 end=custom ? groups[target->host-Z72_HOST_A].end : h->count;
            if (!target->anchor || target->anchor==Z72_ANCHOR_END) {
                found=1; boundary=target->anchor ? end : first;
            } else {
                const z72_u32 (*rows)[7]=(const z72_u32 (*)[7])h->rows;
                for (z72_u32 r=first;r<end;++r)
                    if (rows[r][0]==target->anchor) { ++found; boundary=r+1; }
            }
            if (found==1) { l->host=target->host; l->boundary=boundary; l->order=target->order; }
        }
    }
    for (z72_u32 i=0;i<LOCATIONS;++i) {
        struct location *l=&locations[i];
        l->row=l->boundary;
        for (z72_u32 j=0;j<LOCATIONS;++j)
            if (same_page(locations[j].host,l->host) && before(j,i)) ++l->row;
    }
}

z72_u32 z72_placement_planned(z72_u32 host)
{
    z72_u32 n=0;
    for (z72_u32 p=0;p<sizeof(placements)/sizeof(*placements);++p)
        if (placements[p].host==host && z72_feature_registered(placements[p].feature)) ++n;
    return n;
}

z72_u32 z72_placement_count(z72_u32 host)
{
    z72_u32 n=0;
    for (z72_u32 i=0;i<LOCATIONS;++i) if (locations[i].host==host) ++n;
    return n;
}

struct z72_placed_row z72_placement_row(z72_u32 host,z72_u32 ordinal)
{
    /* Ordinals retain registry order: event buffers and feature IDs are stable
     * even when the display order changes. */
    for (z72_u32 i=0;i<LOCATIONS;++i)
        if (locations[i].host==host && !ordinal--)
            return (struct z72_placed_row){feature_of(i),locations[i].row,locations[i].id,row_setup(i)};
    return (struct z72_placed_row){Z72_FEATURE_COUNT,0,0,0};
}

void z72_placement_copy_stock(z72_u32 host,z72_u32 dest[][7],z72_u32 *maps,
                             const z72_u32 source[][7],const z72_u32 *source_maps,z72_u32 count)
{
    for (z72_u32 r=0;r<count;++r) {
        z72_u32 at=r;
        for (z72_u32 i=0;i<LOCATIONS;++i)
            if (same_page(locations[i].host,host) && locations[i].boundary<=r) ++at;
        for (z72_u32 c=0;c<7;++c) dest[at][c]=source[r][c];
        maps[at]=source_maps[r];
    }
}

struct z72_menu_page z72_placement_bind(z72_u32 host,z72_u32 rows[][7],const z72_u32 *maps,
                                        z72_u32 events,z72_open_setup_choice open)
{
    struct z72_menu_page first={0};
    for (z72_u32 i=0;i<LOCATIONS;++i) if (locations[i].host==host) {
        struct location *l=&locations[i];
        l->cell=&rows[l->row][5];
        struct z72_menu_page p=z72_feature_menu_bind_one(feature_of(i),i>=Z72_FEATURE_COUNT,rows[l->row],
                                                         (z72_u32 (*)[4])maps[l->row],events,l->row,open);
        if (!first.header) first=p;
    }
    return first;
}

void z72_placement_status_parent(z72_u32 *cell,z72_u32 *parent,z72_u32 *row)
{
    for (z72_u32 i=0;i<LOCATIONS;++i) if (locations[i].cell==cell) {
        *parent=hosts[locations[i].host].page; *row=locations[i].row;
        if (locations[i].host==Z72_HOST_DISP && Z72_SWITCH_WORD(ROTATION_PAGE+0x28)!=disp_header) *parent=0;
        return;
    }
}

void z72_placement_refresh(const struct z72_feature_setup *setup)
{
    /* The feature's own row, and its movie row if it has one. */
    for (z72_u32 i=0;i<LOCATIONS;++i) if (z72_feature_registry[feature_of(i)]->setup==setup && locations[i].cell) {
        struct location *l=&locations[i];
        const struct z72_feature_setup *s=i<Z72_FEATURE_COUNT ? setup : setup->movie;
        z72_u32 value=s->value();
        if ((l->cell[-1]&8u) && s->value_text_slot) {
            value=s->value_text_slot(); if (!value) continue;
        }
        setup_set_row_status(hosts[l->host].page,l->cell,l->row,value);
    }
}

z72_u32 z72_placement_feature_host(z72_u32 feature)
{
    return locations[feature].host;
}

static int custom_host(z72_u32 host) { return host>=Z72_HOST_A && host<=Z72_HOST_F; }

z72_u32 z72_placement_code(z72_u32 host,z72_u32 ordinal)
{
    /* Nikon-style code: stock items before the slot, then added items above it.
     * Mid-group inserts take the next number and push later items down. */
    const struct z72_placed_row p=z72_placement_row(host,ordinal);
    if (!custom_host(host) || p.feature>=Z72_FEATURE_COUNT) return 0;
    const struct location *l=&locations[p.feature];
    z72_u32 number=l->boundary-groups[host-Z72_HOST_A].first+1;
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i)
        if (locations[i].host==host && locations[i].row<l->row) ++number;
    return number;
}

z72_u32 z72_placement_stock_code(z72_u32 host,z72_u32 stock_row)
{
    /* Displayed code of a stock Custom row after earlier mid-group inserts. */
    if (!custom_host(host)) return 0;
    const z72_u32 first=groups[host-Z72_HOST_A].first;
    if (stock_row<first || stock_row>=groups[host-Z72_HOST_A].end) return 0;
    z72_u32 number=stock_row-first+1;
    for (z72_u32 i=0;i<Z72_FEATURE_COUNT;++i)
        if (locations[i].host==host && locations[i].boundary<=stock_row) ++number;
    return number;
}

z72_u32 z72_placement_stock_row(z72_u32 host,z72_u32 stock_row)
{
    /* Display index of a stock row on the shared (or single) native page. */
    z72_u32 at=stock_row;
    for (z72_u32 i=0;i<LOCATIONS;++i)
        if (same_page(locations[i].host,host) && locations[i].boundary<=stock_row) ++at;
    return at;
}

z72_u32 z72_placement_group_first(z72_u32 host)
{
    return custom_host(host) ? groups[host-Z72_HOST_A].first : 0;
}

z72_u32 z72_placement_group_end(z72_u32 host)
{
    return custom_host(host) ? groups[host-Z72_HOST_A].end : 0;
}
