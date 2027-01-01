/* SPDX-License-Identifier: MIT. Independent owner-fork C 1.70 binding.
 * All a..g entries share one native list; a/d/f are logical hosts. Stock
 * controls keep their IDs/maps. Added controls have unique existing module IDs
 * so Nikon's pressed look never lands on the last stock item of a group. */
#include "custom_menu.h"
#include "menu_placement.h"
#include "modules.h"
#include "native_code_images.h"
#include "setup_switch.h"
#include "menu_child.h"
#include "menu_title.h"
#include "stock_value.h"
typedef z72_u32 u32;
enum { HEADER=0xb1850564u, PAGE=0xb2bbad00u, MOVIE_PAGE=0xb2bb9d88u, STOCK=61, CALLBACKS=0x10968954u };
static struct {
    u32 rows[STOCK+Z72_FEATURE_COUNT][7],maps[STOCK+Z72_FEATURE_COUNT];
    u32 events[Z72_FEATURE_COUNT][Z72_MENU_EVENTS+Z72_HELP_EXTRA_EVENTS][4],stock_events[STOCK][34][4],callbacks[5],added,ready;
} custom;

/* Page titles. Nikon's Custom child pages draw their item code from the code
 * image in their ROM title layout (header word 2), e.g. Focus peaking's page
 * names 0xece (d13). Renumbered stock items get a RAM copy of that layout with
 * only the image swapped, exactly like the list. Module child pages get
 * Nikon's code entry added to their Setup-style title when they open. */
enum { HEADER_SCAN=200, TEMPLATES=0x116d8978u, TEMPLATES_END=0x116e0130u, STOCK_TITLES=24, MODULE_TITLES=16 };
static struct { u32 header,entries[Z72_TITLE_ENTRIES][8]; } stock_titles[STOCK_TITLES];
static u32 stock_title_count;
/* Titles whose code has only one picture. The list decides which one (plain or
 * with asterisk) when it is first drawn; until then the title keeps Nikon's. */
static struct { u32 *image,host,code; } late_titles[4];
static u32 late_title_count;
static struct { const u32 *header; u32 original,entries[Z72_TITLE_ENTRIES+1][8]; } module_titles[MODULE_TITLES];

int z72_custom_menu_available(void) { return custom.ready; }

void z72_custom_menu_probe(void)
{
    const u32 *h=(const u32 *)HEADER,*page=(const u32 *)PAGE;
    const u32 (*rows)[7]=(const u32 (*)[7])0x116e0130u;
    custom.ready=0;
    if (h[0]!=0x1200 || h[1]!=0x1187c3d0 || h[2]!=0x116d8978 ||
        h[3]!=(u32)rows || h[4]!=0x1171e4e8 || h[5]!=0x8003d ||
        page[0]!=0x1570002 || page[4]!=CALLBACKS || page[10]!=HEADER ||
        rows[11][0]!=0x52c || rows[11][6]!=0x1cc1 ||
        rows[32][0]!=0x708 || rows[32][6]!=0x1ccd ||
        rows[51][0]!=0x7f9 || rows[51][6]!=0x1e89 ||
        Z72_SWITCH_WORD(CALLBACKS)!=0x106bdbe9 || Z72_SWITCH_WORD(CALLBACKS+4)!=0x106bdcc9 ||
        Z72_SWITCH_WORD(CALLBACKS+16)!=0x106be119) return;
    custom.ready=z72_code_images_prepare();
}

static u32 selected_host(const u32 *page,u32 *row)
{
    const unsigned short *focus=(const unsigned short *)((const unsigned char *)page+0x16);
    *row=focus[0]+focus[1];
    for (u32 host=Z72_HOST_A;host<=Z72_HOST_F;++host)
        for (u32 i=0;i<z72_placement_count(host);++i)
            if (z72_placement_row(host,i).row==*row) return host;
    return Z72_HOST_COUNT;
}
static u32 group_for(u32 host) { return host==Z72_HOST_A ? 0 : host==Z72_HOST_D ? 3 : 5; }
/* Nikon's header group (letter + title) comes from 0x106bda18, a control-ID
 * lookup in its fixed 62-entry table; module IDs are not in it and resolve to
 * group 7 (blank letter, label 0). Every native caller is an event handler:
 * enter, the two arrows and the touch event 0x2cc. The host replaces those
 * for added rows and supplies the group of the row's logical host. Retitling
 * from paint or from the selection callback is deliberately avoided: native
 * never does that, and widget changes there raced the list redraw. */
static u32 shown_group(const u32 *page)
{
    u32 row,host=selected_host(page,&row);
    return host==Z72_HOST_COUNT ? Z72_SWITCH_CALL(0x106bda19u,u32,const u32 *)(page) : group_for(host);
}
static void retitle(const u32 *page,int back_icon)
{
    const u32 group=shown_group(page);
    if (group==*(const volatile unsigned char *)0xb1825058u) return;
    Z72_SWITCH_CALL(0x106bda8bu,void,const u32 *,u32)(page,group);
    if (back_icon) Z72_SWITCH_CALL(0x106bdb69u,void,const u32 *,u32)(page,0);
    Z72_SWITCH_CALL(0x1061db49u,void,const u32 *)(page);
}
static u32 selection(const u32 *page)
{
    u32 row,host=selected_host(page,&row);
    if (host==Z72_HOST_COUNT) return Z72_SWITCH_CALL(0x106bdcc9u,u32,const u32 *)(page);
    /* Nikon's control-ID lookup cannot know module IDs. Save the same relative
     * group cursor as native selection, without its invalid group-7 lookup. */
    const u32 first_id=host==Z72_HOST_A ? 0x1bb0 : host==Z72_HOST_D ? 0x1c02 : 0x1d61;
    u32 first=0;
    while (first<STOCK+custom.added && custom.rows[first][6]!=first_id) ++first;
    if (first==STOCK+custom.added) return 0;
    Z72_SWITCH_CALL(0x1061ab79u,void,u32,u32)(group_for(host),row-first);
    if (Z72_SWITCH_CALL(0x1063bf77u,u32,void)()!=1) {
        u32 overview=Z72_SWITCH_CALL(0x1061daafu,u32,u32,u32)(2,0x155);
        u32 id=host==Z72_HOST_A ? 0x1baf : host==Z72_HOST_D ? 0x1c01 : 0x1c38;
        Z72_SWITCH_CALL(0x10638983u,void,u32,u32)(overview,id);
    }
    return 0;
}
static u32 enter(const u32 *page)
{
    u32 row;
    if (selected_host(page,&row)==Z72_HOST_COUNT)
        return Z72_SWITCH_CALL(0x106bdbe9u,u32,const u32 *)(page);
    /* Keep native enablement; the a12-only cursor clamp does not apply to an
     * enabled appended row. No native group lookup is called with a new ID. */
    Z72_SWITCH_CALL(0x106ce85bu,void,const u32 *)(page);
    Z72_SWITCH_CALL(0x106bda8bu,void,const u32 *,u32)(page,group_for(selected_host(page,&row)));
    return selection(page);
}
static u32 navigate(int delta)
{
    const u32 *page=(const u32 *)Z72_SWITCH_CALL(0x1063c2b3u,u32,void)();
    Z72_SWITCH_CALL(0x1063ac69u,void,const u32 *,int)(page,delta);
    if (page==(const u32 *)PAGE) {
        /* Native arrows: retitle on a group change, then save the cursor. */
        retitle(page,1);
        selection(page);
    }
    Z72_SWITCH_CALL(0x10635a8bu,void,u32,u32,u32)(0x106355a1u,3,7);
    return 0;
}
static u32 up(u32 a,u32 b,u32 c,u32 d)
{ (void)a; (void)b; (void)c; (void)d; return navigate(-1); }
static u32 down(u32 a,u32 b,u32 c,u32 d)
{ (void)a; (void)b; (void)c; (void)d; return navigate(1); }
static u32 touch(u32 a,u32 b,u32 c,u32 d)
{
    /* Touch event 0x2cc (native 0x106cab1a): same as the native Custom-list
     * branch, but with the logical group of an added row. Other pages and
     * stock rows keep the native handler. */
    const u32 *page=(const u32 *)Z72_SWITCH_CALL(0x1063c2b3u,u32,void)();
    u32 row;
    if (page!=(const u32 *)PAGE || selected_host(page,&row)==Z72_HOST_COUNT)
        return Z72_SWITCH_CALL(0x106cab1bu,u32,u32,u32,u32,u32)(a,b,c,d);
    if (shown_group(page)!=*(const volatile unsigned char *)0xb1825058u) {
        retitle(page,0);
        Z72_SWITCH_CALL(0x10635a8bu,void,u32,u32,u32)(0x106355a1u,3,7);
    }
    selection(page);
    return 0;
}

static u32 paint(const u32 *page)
{
    u32 result=Z72_SWITCH_CALL(0x106be119u,u32,const u32 *)(page);
    if (!page[9]) return result;
    z72_stock_values_paint(page);
    u32 theme=Z72_SWITCH_CALL(0x1063619du,u32,u32)(page[3]) ? 0 : 1;
    for (u32 host=Z72_HOST_A;host<=Z72_HOST_F;++host) {
        /* Mid-group inserts renumber the stock items below them, as Nikon's
         * C 1.60 update did for d10/d11. Native paint chose the stock image;
         * keep its changed (asterisk) state and swap only the number. */
        for (u32 stock=z72_placement_group_first(host);stock<z72_placement_group_end(host);++stock) {
            const u32 native=stock-z72_placement_group_first(host)+1;
            const u32 shown=z72_placement_stock_code(host,stock);
            if (shown==native) continue;
            const u32 row=z72_placement_stock_row(host,stock),pool=page[9];
            if (!Z72_SWITCH_CALL(0x1063464fu,u32,u32,u32,u32)(pool,row,3)) continue;
            const u32 widget=Z72_SWITCH_CALL(0x1063466du,u32,u32,u32,u32)(pool,row,3);
            if (!widget) continue;
            const u32 image=Z72_SWITCH_WORD(widget+8);
            u32 changed=2;
            if (image==z72_code_image(host,native,0)) changed=0;
            else if (image==z72_code_image(host,native,1)) changed=1;
            const u32 code=changed<2 ? z72_code_image(host,shown,changed) : 0;
            if (code) {
                Z72_SWITCH_CALL(0x106361cdu,void,u32,u32)(widget,code);
                for (u32 i=0;i<late_title_count;++i)
                    if (late_titles[i].host==host && late_titles[i].code==shown) *late_titles[i].image=code;
            }
        }
        u32 color=Z72_SWITCH_CALL(0x106ce8bfu,u32,u32,u32)(host==Z72_HOST_A ? 0x1d : host==Z72_HOST_D ? 0x20 : 0x22,theme);
        for (u32 i=0;i<z72_placement_count(host);++i) {
            struct z72_placed_row p=z72_placement_row(host,i);
            const struct z72_feature_setup *s=p.setup;
            z72_placement_refresh(s);
            u32 changed=s->changed ? s->changed() : s->value()==0xd2;
            if (p.feature==Z72_INDEX_portrait_display) changed=!changed; /* native default On */
            u32 code=z72_code_image(host,z72_placement_code(host,i),changed);
            u32 pool=page[9];
            if (!Z72_SWITCH_CALL(0x1063464fu,u32,u32,u32,u32)(pool,p.row,3)) continue;
            u32 widget=Z72_SWITCH_CALL(0x1063466du,u32,u32,u32,u32)(pool,p.row,3);
            if (widget && code) {
                Z72_SWITCH_CALL(0x106361cdu,void,u32,u32)(widget,code);
                Z72_SWITCH_WORD(widget+0x38)=color;
            }
        }
    }
    return result;
}

static u32 title_color(u32 host) { return host==Z72_HOST_A ? 0x287 : host==Z72_HOST_D ? 0x28a : 0x28c; }
/* Swap the native code image of a renumbered stock item for its shown code. */
static int renumber_title(u32 *title)
{
    const u32 image=*title;
    for (u32 h=Z72_HOST_A;h<=Z72_HOST_F;++h)
        for (u32 r=z72_placement_group_first(h);r<z72_placement_group_end(h);++r) {
            const u32 native=r-z72_placement_group_first(h)+1,shown=z72_placement_stock_code(h,r);
            if (shown==native) continue;
            for (u32 changed=0;changed<2;++changed)
                if (image==z72_code_image(h,native,changed)) {
                    if (z72_code_single(h,shown) && late_title_count<sizeof(late_titles)/sizeof(*late_titles)) {
                        late_titles[late_title_count].image=title;
                        late_titles[late_title_count].host=h;
                        late_titles[late_title_count++].code=shown;
                        return 1;
                    }
                    const u32 code=z72_code_image(h,shown,changed);
                    if (code) *title=code;
                    return code!=0;
                }
        }
    return 0;
}
static void prepare_stock_titles(void)
{
    /* Custom page headers follow the list header in RAM; their layouts are
     * ROM tables between the list's layout and its row table. Only a code
     * image of a renumbered item in the layout's own entries changes. */
    stock_title_count=late_title_count=0;
    for (u32 k=0;k<HEADER_SCAN && stock_title_count<STOCK_TITLES;++k) {
        const u32 header=HEADER+k*24,layout=Z72_SWITCH_WORD(header+8);
        if (layout<TEMPLATES || layout>=TEMPLATES_END || (layout&3)) continue;
        u32 (*copy)[8]=stock_titles[stock_title_count].entries,swapped=0;
        const u32 n=z72_title_copy(copy,(const u32 (*)[8])layout,Z72_TITLE_ENTRIES);
        for (u32 e=0;e<n;++e)
            if (copy[e][1]==4 && renumber_title(&copy[e][0])) swapped=1;
        if (swapped) stock_titles[stock_title_count++].header=header;
    }
}
static void add_module_code(const u32 *header)
{
    /* The opening row is still focused on the Custom list. */
    u32 row,code=0;
    const u32 host=selected_host((const u32 *)PAGE,&row);
    if (host==Z72_HOST_COUNT) return;
    for (u32 i=0;i<z72_placement_count(host);++i)
        if (z72_placement_row(host,i).row==row) code=z72_placement_code(host,i);
    for (u32 i=0;i<MODULE_TITLES;++i) if (!module_titles[i].header || module_titles[i].header==header) {
        u32 *words=(u32 *)header;
        /* Rebuild from the module's own layout each time, so a title the
         * module changed before opening is kept. */
        if (words[2]!=(u32)module_titles[i].entries) module_titles[i].original=words[2];
        module_titles[i].header=header;
        const int built=z72_title_add_code(module_titles[i].entries,(const u32 (*)[8])module_titles[i].original,
                                           Z72_TITLE_ENTRIES,code ? z72_code_image(host,code,0) : 0,title_color(host));
        __asm__ volatile("dmb sy" ::: "memory");
        words[2]=built ? (u32)module_titles[i].entries : module_titles[i].original;
        return;
    }
}

static struct z72_menu_back_patch children[Z72_FEATURE_COUNT];
static u32 return_to_custom(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    Z72_SWITCH_CALL(0x1063ab75u,void,u32,u32)(2,0x157);
    return 0;
}
static u32 open_custom_child(const u32 *header,const u32 *callbacks)
{
    if (Z72_SWITCH_CALL(0x1063c2b3u,u32,void)()==MOVIE_PAGE) {
        /* The feature's movie row opens the same page (Reacquire after
         * occlusion). Back leads to that menu, and the title has no code. */
        for (u32 i=0;i<Z72_FEATURE_COUNT;++i) if (children[i].header==header) z72_menu_restore_back(&children[i]);
        for (u32 i=0;i<MODULE_TITLES;++i)
            if (module_titles[i].header==header && header[2]==(u32)module_titles[i].entries)
                ((u32 *)header)[2]=module_titles[i].original;
        return z72_setup_menu_open(header,callbacks);
    }
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) if (!children[i].header || children[i].header==header) {
        if (!z72_menu_patch_back(&children[i],header,return_to_custom)) return 1;
        add_module_code(header);
        return z72_setup_menu_open(header,callbacks);
    }
    return 1;
}

int z72_custom_menu_prepare(z72_open_setup_choice open,struct z72_menu_page *first)
{
    (void)open;
    custom.added=0;
    for (u32 h=Z72_HOST_A;h<=Z72_HOST_F;++h) custom.added+=z72_placement_count(h);
    if (!custom.added) return 1;
    if (!custom.ready) return 0;
    for (u32 h=Z72_HOST_A;h<=Z72_HOST_F;++h) {
        for (u32 i=0;i<z72_placement_count(h);++i)
            if (!z72_code_known(h,z72_placement_code(h,i))) return 0;
        /* Every renumbered stock item needs both of its native images and an
         * image for its new number; otherwise keep the upstream layout. */
        for (u32 r=z72_placement_group_first(h);r<z72_placement_group_end(h);++r) {
            const u32 native=r-z72_placement_group_first(h)+1,shown=z72_placement_stock_code(h,r);
            if (shown!=native && (!z72_code_known(h,native) || !z72_code_known(h,shown))) return 0;
        }
    }
    z72_placement_copy_stock(Z72_HOST_A,custom.rows,custom.maps,
        (const u32 (*)[7])0x116e0130u,(const u32 *)0x1171e4e8u,STOCK);
    for (u32 row=0;row<STOCK+custom.added;++row) {
        /* Leave added slots for their own maps below. Find stock rows by ID. */
        const u32 id=custom.rows[row][6];
        for (u32 stock=0;stock<STOCK;++stock) {
            const u32 *source=(const u32 *)0x116e0130u+stock*7;
            if (source[6]!=id) continue;
            const u32 (*events)[4]=(const u32 (*)[4])custom.maps[row];
            for (u32 e=0;e<34;++e) {
                u32 *dest=custom.stock_events[stock][e];
                for (u32 c=0;c<4;++c) dest[c]=events[e][c];
                if (dest[1]==0x106c1289) dest[1]=(u32)up;
                if (dest[1]==0x106c1307) dest[1]=(u32)down;
                if (dest[1]==0x106cab1b) dest[1]=(u32)touch;
                if (dest[0]==0x31a) break;
            }
            custom.maps[row]=(u32)custom.stock_events[stock];
            break;
        }
    }
    u32 ordinal=0;
    /* z72_menu_prepare_row uses the vetted Setup map, as Playback does. */
    for (u32 h=Z72_HOST_A;h<=Z72_HOST_F;++h) {
        for (u32 i=0;i<z72_placement_count(h);++i) {
            struct z72_placed_row p=z72_placement_row(h,i);
            const struct z72_feature_setup *s=p.setup;
            const u32 *template=(const u32 *)0x117d2e48u+41*7;
            for (u32 c=0;c<7;++c) custom.rows[p.row][c]=template[c];
            custom.rows[p.row][3]=1;
            custom.rows[p.row][5]=s->value();
            custom.rows[p.row][6]=p.id;
            const u32 (*events)[4]=(const u32 (*)[4])0x1180b848u;
            for (u32 e=0;e<Z72_MENU_EVENTS;++e) {
                u32 *dest=custom.events[ordinal][e];
                for (u32 c=0;c<4;++c) dest[c]=events[e][c];
                if (dest[0]==0x257 || dest[0]==0x25c || dest[0]==0x270 || dest[0]==0x27d) {
                    dest[1]=(u32)s->open; dest[2]=0; dest[3]=0x430;
                } else if (dest[1]!=0x1063aea9 && dest[1]!=0x1063aeb5 && dest[1]!=0x1063aec1 &&
                           dest[1]!=0x1063aec5 && dest[1]!=0x1063aec7 && dest[1]!=0x1063aeed) {
                    dest[1]=dest[2]=0; dest[3]=dest[3]==0x431 ? 0x431 : 0x430;
                }
            }
            for (u32 e=0;e<Z72_MENU_EVENTS;++e) {
                u32 *event=custom.events[ordinal][e];
                if (event[1]==0x1063aea9) event[1]=(u32)up;
                if (event[1]==0x1063aeb5) event[1]=(u32)down;
                /* Stock Custom rows map touch 0x2cc; the Setup template has
                 * none. Reuse its Setup-only (already inert) 0x148 slot. */
                if (event[0]==0x148 && !event[1]) { event[0]=0x2cc; event[1]=(u32)touch; event[3]=0x430; }
            }
            custom.maps[p.row]=(u32)custom.events[ordinal++];
        }
        struct z72_menu_page p=z72_placement_bind(h,custom.rows,custom.maps,Z72_MENU_EVENTS,open_custom_child);
        if (!first->header) *first=p;
        for (u32 i=0;i<z72_placement_count(h);++i) custom.rows[z72_placement_row(h,i).row][4]|=0x800;
    }
    for (u32 i=0;i<5;++i) custom.callbacks[i]=Z72_SWITCH_WORD(CALLBACKS+i*4);
    custom.callbacks[0]=(u32)enter;
    custom.callbacks[1]=(u32)selection;
    custom.callbacks[4]=(u32)paint;
    prepare_stock_titles();
    z72_custom_menu_stock_values();
    return 1;
}

/* Nikon builds the list widgets from the row words when the list is shown
 * again (before its init callback), so features call this when the value
 * changes, before returning to the list. Called once with the loaded settings
 * at prepare. */
void z72_custom_menu_stock_values(void)
{
    if (custom.added && custom.ready)
        z72_stock_values_rows(custom.rows,STOCK+custom.added,(const u32 (*)[7])0x116e0130u,STOCK);
}

void z72_custom_menu_publish(void)
{
    if (!custom.added) return;
    Z72_SWITCH_WORD(HEADER+12)=(u32)custom.rows;
    Z72_SWITCH_WORD(HEADER+16)=(u32)custom.maps;
    Z72_SWITCH_WORD(PAGE+16)=(u32)custom.callbacks;
    __asm__ volatile("dmb sy" ::: "memory");
    for (u32 i=0;i<stock_title_count;++i) Z72_SWITCH_WORD(stock_titles[i].header+8)=(u32)stock_titles[i].entries;
    Z72_SWITCH_WORD(HEADER+20)=0x80000+STOCK+custom.added;
}
