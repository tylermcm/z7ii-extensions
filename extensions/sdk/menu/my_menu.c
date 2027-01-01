/* SPDX-License-Identifier: MIT */
#include "my_menu.h"
#include "extension_settings.h"
#include "feature_labels.h"
#include "inline_call.h"
#include "setup_switch.h"
#include "features.h"
#include "menu_placement.h"

typedef z72_u32 u32;
typedef unsigned short u16;

enum {
    LIMIT=20, EXTENSION_ID=0x7000, MY_KEY=0x3b1d, RECENT_KEY=0x3b1e, TAB_KEY=0x3b1c,
    MAIN_PAGE=0x3c4, RANK_PAGE=0x3e0, STOCK_CANDIDATE_EVENTS=0x1178e8c4u
};
enum { IDLE, ADD, REPLAY };

/* The 10-byte native catalog entry describes the row in its original page,
 * its Add items row, and the child page associated with the original row. */
struct item { u16 root_row, candidate_row, root_page, child_page, allowed; };
struct list { _Alignas(4) u16 ids[LIMIT]; };
struct menu_source {
    u32 host, root, page, header, stock_rows, stock_maps, size, tab;
};
static const struct menu_source sources[]={
    {Z72_HOST_PLAYBACK,0xb1853984u,0x12,0xb1852facu,0x1178c2ccu,0x117a1c40u,11,0x1000},
    {Z72_HOST_PHOTO,0xb18556dcu,0x46,0xb1852fc4u,0x1178c400u,0x117a1c6cu,36,0x2000},
    {Z72_HOST_MOVIE,0xb1852724u,0xfd,0xb185303cu,0x1178cae4u,0x117a1d68u,29,0x3000},
    {Z72_HOST_SETUP,Z72_SETUP_MENU,0x1ed,0xb1853114u,0x1178d778u,0x117a1f34u,42,0x5000},
};
enum { SOURCES=sizeof(sources)/sizeof(sources[0]), MAX_STOCK_ROWS=42 };
static const u32 feature_keys[Z72_FEATURE_COUNT]=Z72_FEATURE_MENU_KEYS;
static struct {
    struct item items[Z72_FEATURE_COUNT];
    u16 tabs[Z72_FEATURE_COUNT];
    struct {
        u32 count, rows[MAX_STOCK_ROWS+Z72_FEATURE_COUNT][7], maps[MAX_STOCK_ROWS+Z72_FEATURE_COUNT];
    } candidates[SOURCES];
    u32 root_callbacks[5],rank_callbacks[5];
    struct list favorites,recent,working;
    u32 hidden[LIMIT]; /* Saved slots belonging to currently unavailable entries. */
    u32 tab,scope,adding,enabled;
} state;
static struct extension_settings_file settings=Z72_EXTENSION_SETTINGS("MYMENU",0x314d595au,0);

#define CALL Z72_SWITCH_CALL
#define PAGE(id) CALL(0x1061daafu,u32 *,u32,u32)(2,id)
#define RANK_FLAGS (*(volatile unsigned char *)0xb203bbca)
#define RANK_FROM (*(volatile u16 *)0xb203bbc8)

static int enabled(void)
{
    return __atomic_load_n(&state.enabled,__ATOMIC_ACQUIRE)!=0;
}

static u32 selected(const u32 *page)
{
    const u16 *position=(const u16 *)page;
    return position[0xb]+position[0xc];
}

static const struct item *extension_item(u32 id)
{
    u32 i=id-EXTENSION_ID;
    return i<Z72_FEATURE_COUNT && state.items[i].allowed ? &state.items[i] : 0;
}

__attribute__((naked)) static u32 stock_valid(u32 id __attribute__((unused)))
{
    __asm volatile("and r1,r0,#0xf000\n ldr.w pc,1f\n .p2align 2\n 1: .word 0x106cebb1");
}

__attribute__((naked)) static u32 stock_info(u32 id __attribute__((unused)),struct item *out __attribute__((unused)))
{
    __asm volatile("mov r3,r1\n and r1,r0,#0xf000\n ldr.w pc,1f\n .p2align 2\n 1: .word 0x106cec09");
}

__attribute__((naked)) static u32 stock_find(u32 row __attribute__((unused)),u32 tab __attribute__((unused)),
                                            u32 source __attribute__((unused)))
{
    __asm volatile("push {r4-r7,lr}\n cmp.w r1,#0x4000\n ldr.w pc,1f\n .p2align 2\n 1: .word 0x106cee4f");
}

static u32 valid(u32 id)
{
    return enabled() && extension_item(id) ? 1u : stock_valid(id);
}

static u32 info(u32 id,struct item *out)
{
    const struct item *item=enabled() ? extension_item(id) : 0;
    if (!item) return stock_info(id,out);
    out->root_row=item->root_row;
    out->candidate_row=item->candidate_row;
    out->root_page=item->root_page;
    out->child_page=item->child_page;
    out->allowed=item->allowed;
    return 1;
}

static u32 find(u32 row,u32 tab,u32 source)
{
    if (enabled() && source==1 && row-EXTENSION_ID<Z72_FEATURE_COUNT && state.tabs[row-EXTENSION_ID]==tab)
        return extension_item(row) ? row : 0;
    return stock_find(row,tab,source);
}

static int record_valid(const u32 *words,u32 count)
{
    if (count!=LIMIT) return 0;
    int ended=0;
    for (u32 i=0;i<LIMIT;++i) {
        u32 key=words[i];
        if (!key) ended=1;
        else {
            if (ended || (!(key&0x80000000u) && (key>=EXTENSION_ID || !stock_valid(key)))) return 0;
            for (u32 j=0;j<i;++j) if (words[j]==key) return 0;
        }
    }
    return 1;
}

static int read_favorites(void)
{
    u32 words[LIMIT];
    if (!extension_settings_load_record(&settings,words,LIMIT,record_valid)) return 0;
    u32 dest=0;
    for (u32 i=0;i<LIMIT && words[i];++i) {
        if (!(words[i]&0x80000000u)) state.favorites.ids[dest++]=words[i];
        else {
            /* Multiple former rows can now point to one submenu. Keep its
             * first position without rewriting the card during startup. */
            static const struct { u32 old,key; } aliases[]=Z72_FEATURE_MENU_ALIASES;
            u32 key=words[i];
            for (u32 j=0;j<sizeof(aliases)/sizeof(*aliases);++j)
                if (key==aliases[j].old) key=aliases[j].key;
            for (u32 j=0;j<Z72_FEATURE_COUNT;++j) {
                u32 id=EXTENSION_ID+j;
                if (feature_keys[j]!=key) continue;
                u32 k=0;
                if (!extension_item(id)) {
                    while (k<i && state.hidden[k]!=key) ++k;
                    if (k==i) state.hidden[i]=key;
                    break;
                }
                while (k<dest && state.favorites.ids[k]!=id) ++k;
                if (k==dest) state.favorites.ids[dest++]=id;
                break;
            }
        }
    }
    return 1;
}

static int save_favorites(const struct list *list)
{
    if (!settings.drive) return 0;
    /* Reorder visible favorites around hidden slots. Compact gaps on delete
     * and reject overflow rather than discarding a disabled module's key. */
    u32 words[LIMIT]={0},dest=0,source=0;
    for (u32 i=0;i<LIMIT;++i) {
        if (state.hidden[i]) words[dest++]=state.hidden[i];
        else if (list->ids[source]) {
            u32 id=list->ids[source++];
            words[dest++]=extension_item(id) ? feature_keys[id-EXTENSION_ID] : id;
        }
    }
    if (source<LIMIT && list->ids[source]) return 0;
    return extension_settings_save_record(&settings,words,LIMIT,record_valid);
}

static int same_list(const struct list *a,const struct list *b)
{
    for (u32 i=0;i<LIMIT;++i) if (a->ids[i]!=b->ids[i]) return 0;
    return 1;
}

static u32 stock_tab(void) { return CALL(0x103e3715u,u32,u32)(TAB_KEY); }
static u32 get_tab(void) { return enabled() ? state.tab : stock_tab(); }

static u32 set_tab(u32 tab)
{
    if (!enabled()) return CALL(0x103e37ddu,u32,u32,u32)(TAB_KEY,tab);
    if (tab>1) return 0;
    state.adding=0;
    state.tab=tab;
    return 1;
}

static int rank_active(void)
{
    const u32 *page=CALL(0x1063c2b3u,u32 *,void)();
    return page && page[0]==(RANK_PAGE<<16|2u);
}

static u32 read_list(u32 key,struct list *out,u32 size)
{
    if (!enabled() || (key!=MY_KEY && key!=RECENT_KEY))
        return CALL(0x103e3769u,u32,u32,struct list *,u32)(key,out,size);
    if (!out || size!=sizeof(*out)) return 0;
    const struct list *list=&state.favorites;
    if (key==RECENT_KEY) list=&state.recent;
    else if (state.scope || (state.adding && rank_active())) list=&state.working;
    *out=*list;
    return 1;
}

static u32 write_list(u32 key,const struct list *list,u32 size)
{
    if (!enabled() || (key!=MY_KEY && key!=RECENT_KEY))
        return CALL(0x103e3bfdu,u32,u32,const struct list *,u32)(key,list,size);
    if (!list || size!=sizeof(*list)) return 0;
    if (key==RECENT_KEY) state.recent=*list;
    else if (state.scope) {
        state.working=*list;
        if (state.scope==ADD) state.adding=1;
    } else if (!same_list(list,&state.favorites)) {
        /* The native startup sanitizer can request a rewrite on menu-service
         * reload. A read of our already validated list must never save it. */
        return 0;
    }
    return 1;
}

__attribute__((naked)) static void stock_add(void)
{
    __asm volatile("push.w {r4-r8,lr}\n ldr.w pc,1f\n .p2align 2\n 1: .word 0x10697a09");
}

__attribute__((naked)) static void stock_rank(void)
{
    __asm volatile("push {r4-r6,lr}\n ldr.w ip,1f\n blx ip\n ldr.w pc,2f\n .p2align 2\n"
                   "1: .word 0x1063c2b3\n 2: .word 0x10697ddf");
}

__attribute__((naked)) static void stock_delete_one(void)
{
    __asm volatile("push {r4-r7,lr}\n movw r7,#0x3c4\n ldr.w pc,1f\n .p2align 2\n 1: .word 0x106974fd");
}

__attribute__((naked)) static void stock_delete_checked(void)
{
    __asm volatile("push {r4-r7,lr}\n sub sp,#0x2c\n ldr.w pc,1f\n .p2align 2\n 1: .word 0x10697cc5");
}

static void add(void)
{
    if (!enabled() || state.tab) { stock_add(); return; }
    state.adding=0;
    state.working=state.favorites;
    state.scope=ADD;
    stock_add(); /* The first OK stages a row for the native position picker. */
    state.scope=IDLE;
}

static int replay(const struct list *before,const struct list *after,void (*action)(void))
{
    if (!same_list(after,&state.favorites) && !save_favorites(after)) {
        CALL(0x10635bdfu,void,u32)(7);
        return 0;
    }
    if (before!=&state.working) state.working=*before;
    state.scope=REPLAY;
    action();
    state.favorites=*after;
    state.adding=0;
    state.scope=IDLE;
    return 1;
}

static void rank(void)
{
    if (!enabled() || state.tab || !(RANK_FLAGS&2u)) { stock_rank(); return; }
    const struct list *before=state.adding ? &state.working : &state.favorites;
    u32 from=RANK_FROM,to=selected(PAGE(RANK_PAGE));
    if (from>=LIMIT || to>=LIMIT || !before->ids[from] || !before->ids[to]) return;
    struct list after=*before;
    for (u32 i=from;i<to;++i) after.ids[i]=before->ids[i+1];
    for (u32 i=from;i>to;--i) after.ids[i]=before->ids[i-1];
    after.ids[to]=before->ids[from];
    if (replay(before,&after,stock_rank)) RANK_FLAGS&=(unsigned char)~3u;
}

static void delete_one(void)
{
    if (!enabled() || state.tab) { stock_delete_one(); return; }
    u32 row=selected(PAGE(MAIN_PAGE));
    if (row>=LIMIT || !state.favorites.ids[row]) return;
    struct list after=state.favorites;
    for (u32 i=row;i+1<LIMIT;++i) after.ids[i]=after.ids[i+1];
    after.ids[LIMIT-1]=0;
    replay(&state.favorites,&after,stock_delete_one);
}

static void delete_checked(void)
{
    if (!enabled() || state.tab) { stock_delete_checked(); return; }
    struct list after={0};
    u32 dest=0;
    const unsigned char *checks=(const unsigned char *)0x1095fa1cu;
    for (u32 i=0;i<LIMIT && state.favorites.ids[i];++i)
        if (CALL(0x10619b79u,u32,u32)(checks[i])!=1)
            after.ids[dest++]=state.favorites.ids[i];
    replay(&state.favorites,&after,stock_delete_checked);
}

__attribute__((naked)) static void stock_create_widgets(const u32 *page __attribute__((unused)))
{
    __asm volatile("push.w {r4-r11,lr}\n ldr.w pc,1f\n .p2align 2\n 1: .word 0x10639a3b");
}

static void create_widgets(const u32 *page)
{
    if (enabled() && page[0]==(MAIN_PAGE<<16|2u) && page[10]==0xb1852f64u) {
        /* The widget constructor copies titles before init_main rebuilds the
         * native rows. Discard a canceled insertion before building them here. */
        if (!state.scope) state.adding=0;
        CALL(0x106982afu,void,void)();
    }
    stock_create_widgets(page);
}

static void init_main(const u32 *page)
{
    if (!state.scope) {
        state.adding=0;
        RANK_FLAGS&=(unsigned char)~3u;
    }
    CALL(0x10697365u,void,const u32 *)(page);
}

static void init_rank(const u32 *page)
{
    /* Page init can run before the native current-page pointer changes. */
    u32 scope=state.scope;
    if (state.adding && !scope) state.scope=ADD;
    CALL(0x10697d3fu,void,const u32 *)(page);
    state.scope=scope;
}

static const struct {
    struct z72_inline_site site;
    u32 callback;
} hooks[]={
    {{0x1063c7e4u,0xba0af5a7u,0xb879f5a7u,0x100ffc80u},(u32)write_list},
    {{0x1063c7d8u,0xbfc6f5a6u,0xbfa6f5a6u,0x100ffc88u},(u32)read_list},
    {{0x106ceb46u,0x301cf643u,0xbe43f76du,0x100ffc90u},(u32)get_tab},
    {{0x106ceba2u,0xf6434601u,0xf76d301cu,0x100ffc98u},(u32)set_tab},
    {{0x106cebacu,0x4170f400u,0x4f80f5b1u,0x100ffca0u},(u32)valid},
    {{0x106cec02u,0xf400460bu,0xf4204170u,0x100ffca8u},(u32)info},
    {{0x106cee48u,0xf5b1b5f0u,0x46064f80u,0x100ffcb0u},(u32)find},
    {{0x10697a04u,0x41f0e92du,0xfc53f7a4u,0x100ffcb8u},(u32)add},
    {{0x10697dd8u,0xf7a4b570u,0x4da2fa6au,0x100ffcc0u},(u32)rank},
    {{0x106974f6u,0xf240b5f0u,0x200237c4u,0x100ffcc8u},(u32)delete_one},
    {{0x10697cc0u,0xb08bb5f0u,0xf0364668u,0x100ffcd0u},(u32)delete_checked},
    {{0x10639a36u,0x4ff0e92du,0x6a804606u,0x100ffce0u},(u32)create_widgets},
};

static int prepare_candidates(void)
{
    if (Z72_FEATURE_COUNT>=0x1000 || Z72_SWITCH_WORD(STOCK_CANDIDATE_EVENTS+14u*16u)!=0x31a)
        return 0;
    for (u32 s=0;s<SOURCES;++s) {
        const struct menu_source *source=&sources[s];
        const u32 *header=(const u32 *)source->header;
        if (header[0]!=0x40001000u || header[3]!=source->stock_rows || header[4]!=source->stock_maps ||
            header[5]!=(0x60000u|source->size)) return 0;
        const u32 (*rows)[7]=(const u32 (*)[7])header[3];
        const u32 *maps=(const u32 *)header[4];
        for (u32 i=0;i<source->size;++i) {
            for (u32 j=0;j<7;++j) state.candidates[s].rows[i][j]=rows[i][j];
            state.candidates[s].maps[i]=maps[i];
        }
        state.candidates[s].count=source->size;
    }
    u32 first=Z72_FIRST_FEATURE_LABEL;
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_feature_setup *setup=z72_feature_visible_menu(i);
        u32 label=first;
        first+=z72_feature_label_count(i);
        if (!setup || !setup->open) continue;
        /* The placement table decides the list, not the upstream group. Rows in
         * Custom Settings or inside another item have no candidate list here:
         * how a favorite reopens Nikon's shared Custom page is not known. */
        const u32 host=z72_placement_feature_host(i);
        u32 s=0;
        while (s<SOURCES && sources[s].host!=host) ++s;
        if (s==SOURCES) continue;
        const struct menu_source *source=&sources[s];
        const u32 *root=(const u32 *)source->root;
        const u32 (*rows)[7]=(const u32 (*)[7])root[3];
        u32 row=0,size=root[5]&0xffffu;
        while (row<size && rows[row][0]!=label) ++row;
        if (row==size) return 0;
        u32 id=EXTENSION_ID+i;
        state.items[i]=(struct item){rows[row][6],id,source->page,0,1};
        state.tabs[i]=source->tab;
        u32 cursor=state.candidates[s].count++;
        u32 *candidate=state.candidates[s].rows[cursor];
        candidate[0]=label;
        candidate[1]=candidate[2]=0xffff;
        candidate[3]=1;
        candidate[4]=5;
        candidate[5]=0xd4;
        candidate[6]=id;
        state.candidates[s].maps[cursor]=STOCK_CANDIDATE_EVENTS;
    }
    return 1;
}

static void seed_stock(struct list *out,u32 key)
{
    struct list list={0};
    if (!CALL(0x103e3769u,u32,u32,struct list *,u32)(key,&list,sizeof(list))) return;
    u32 count=0;
    for (u32 i=0;i<LIMIT;++i) {
        u32 id=list.ids[i];
        if (!stock_valid(id)) continue;
        u32 j=0;
        while (j<count && out->ids[j]!=id) ++j;
        if (j==count) out->ids[count++]=id;
    }
}

void z72_my_menu_install(void)
{
    u32 *page=PAGE(MAIN_PAGE),*rank_page=PAGE(RANK_PAGE);
    if (!page || page[0]!=(MAIN_PAGE<<16|2u) || page[4]!=0x1096ba14u || page[10]!=0xb1852f64u ||
        !rank_page || rank_page[0]!=(RANK_PAGE<<16|2u) || rank_page[4]!=0x1096bc6cu ||
        rank_page[10]!=0xb1853204u || !prepare_candidates()) return;
    state.tab=stock_tab()==1;
    if (!read_favorites()) seed_stock(&state.favorites,MY_KEY);
    seed_stock(&state.recent,RECENT_KEY);

    u32 i=0;
    for (;i<sizeof(hooks)/sizeof(hooks[0]);++i)
        if (z72_inline_replace_install(&hooks[i].site,hooks[i].callback)!=Z72_INLINE_READY) break;
    if (i<sizeof(hooks)/sizeof(hooks[0])) {
        /* Every replacement still delegates to stock until enabled. */
        while (i) {
            --i;
            z72_inline_replace_restore(&hooks[i].site,hooks[i].callback);
        }
        return;
    }
    const u32 *callbacks=(const u32 *)page[4],*rank_callbacks=(const u32 *)rank_page[4];
    for (i=0;i<5;++i) {
        state.root_callbacks[i]=callbacks[i];
        state.rank_callbacks[i]=rank_callbacks[i];
    }
    state.root_callbacks[0]=(u32)init_main;
    state.rank_callbacks[0]=(u32)init_rank;
    __atomic_store_n(&state.enabled,1,__ATOMIC_RELEASE);
    page[4]=(u32)state.root_callbacks;
    rank_page[4]=(u32)state.rank_callbacks;
    for (u32 s=0;s<SOURCES;++s) {
        u32 *header=(u32 *)sources[s].header;
        header[3]=(u32)state.candidates[s].rows;
        header[4]=(u32)state.candidates[s].maps;
        __asm volatile("dmb sy" ::: "memory");
        header[5]=0x60000u|state.candidates[s].count;
    }
}
