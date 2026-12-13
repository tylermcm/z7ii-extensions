/* SPDX-License-Identifier: MIT */
#include "movie_options.h"
#include "movie_menu.h"
#include "setup_switch.h"

typedef z72_u32 u32;
enum { MAX_ROWS=8, EVENT_COUNT=16, FIRST_ITEM=0x3201u, CHOICE_HEADER=0xb18545fcu };
struct options_page {
    u32 header[6],title[24],rows[MAX_ROWS][7],maps[MAX_ROWS],events[MAX_ROWS][EVENT_COUNT][4];
};
struct binding {
    const struct z72_movie_options *options;
    u32 text,*parent_status,row;
};
static struct binding bindings[Z72_FEATURE_COUNT],*active;
static struct options_page root,choice;
static u32 callbacks[5],root_layout[4],field;
static int in_choice;

static void copy(void *dst,const void *src,u32 bytes)
{
    Z72_SWITCH_CALL(0x10360facu,void,void *,const void *,u32)(dst,src,bytes);
}

int z72_movie_options_valid(const struct z72_movie_options *options)
{
    if (!options->count || options->count>MAX_ROWS) return 0;
    for (u32 i=0;i<options->count;++i) {
        const u32 count=options->fields[i].count;
        if (count!=2 && count!=3 && count!=5) return 0;
    }
    return 1;
}

static void page_init(const u32 *page)
{
    const u32 cursor=in_choice ? active->options->selection(field) : field;
    const u32 id=FIRST_ITEM+(in_choice ? MAX_ROWS : 0u)+cursor;
    if (Z72_SWITCH_CALL(0x1063bf77u,u32,void)()!=1)
        Z72_SWITCH_CALL(0x10638983u,void,const u32 *,u32)(page,id);
    if (in_choice) Z72_SWITCH_CALL(0x1063ac0du,void,const u32 *,u32,u32)(page,id,1);
}

static void update_rows(void)
{
    for (u32 i=0;i<active->options->count;++i) root.rows[i][5]=active->options->status(i);
}

static u32 show_root(void)
{
    update_rows();
    in_choice=0;
    u32 result=z72_setup_menu_show_child(choice.header,root.header,callbacks);
    if (result) in_choice=1;
    return result;
}

static u32 back(u32 a,u32 b,u32 c,u32 d)
{
    (void)a;(void)b;(void)c;(void)d;
    return show_root();
}

static void build_page(struct options_page *page,int child);

static u32 pick(u32 row)
{
    const struct z72_movie_options *options=active->options;
    if (in_choice) {
        if (row>=options->fields[field].count || !options->save(field,row)) return 1;
        z72_movie_options_refresh(options);
        return show_root();
    }
    if (row>=options->count) return 1;
    field=row;
    build_page(&choice,1);
    in_choice=1;
    u32 result=z72_setup_menu_show_child(root.header,choice.header,callbacks);
    if (result) in_choice=0;
    return result;
}

#define PICK(n) static u32 pick##n(u32 a,u32 b,u32 c,u32 d) \
{ (void)a;(void)b;(void)c;(void)d; return pick(n); }
PICK(0) PICK(1) PICK(2) PICK(3) PICK(4) PICK(5) PICK(6) PICK(7)
#undef PICK

static void build_page(struct options_page *page,int child)
{
    static const z72_menu_callback actions[]={pick0,pick1,pick2,pick3,pick4,pick5,pick6,pick7};
    const u32 *stock=(const u32 *)CHOICE_HEADER;
    const struct z72_movie_option *option=&active->options->fields[field];
    const u32 count=child ? option->count : active->options->count;
    copy(page->header,child ? stock : (const u32 *)Z72_SETUP_MENU,sizeof(page->header));
    copy(page->title,(const void *)stock[2],sizeof(page->title));
    page->title[0]=active->text+(child ? option->title : 0u);
    page->title[1]=1;
    page->header[1]=child ? (count==2 ? 0x1187c500u : count==3 ? 0x1187c510u : 0x1187c540u) : (u32)root_layout;
    page->header[2]=(u32)page->title;
    page->header[3]=(u32)page->rows;
    page->header[4]=(u32)page->maps;
    page->header[5]=count|(count<<16);
    for (u32 i=0;i<count;++i) {
        u32 *row=page->rows[i];
        row[0]=active->text+(child ? option->choices[i] : active->options->fields[i].title);
        row[1]=row[2]=0xffff;
        row[4]=child ? 0x1000 : 0x1001;
        row[5]=child ? 0xffff : active->options->status(i);
        row[6]=FIRST_ITEM+(child ? MAX_ROWS : 0u)+i;
        page->maps[i]=(u32)page->events[i];
        copy(page->events[i],(const void *)Z72_SWITCH_WORD(stock[4]),sizeof(page->events[i]));
        for (u32 n=0;n<EVENT_COUNT;++n) {
            u32 *e=page->events[i][n];
            if (e[0]==0x257 || e[0]==0x25c || e[0]==0x27d || e[0]==0x252) {
                e[1]=(u32)actions[i]; e[2]=0; e[3]=0x430;
            } else if (e[0]==0x256 || e[0]==0x271 || e[0]==0x2cf || e[0]==0x27f) {
                e[1]=child ? (u32)back : 0; e[2]=0; e[3]=child ? 0x430 : 0x431;
            }
        }
    }
}

static void prepare_root(struct binding *binding)
{
    active=binding;
    field=0;
    in_choice=0;
    root_layout[0]=active->options->count;
    build_page(&root,0);
}

struct z72_menu_page z72_movie_options_bind(u32 index,const struct z72_movie_options *options,
                                            u32 text,u32 *status,u32 row)
{
    bindings[index]=(struct binding){options,text,status,row};
    if (!active) {
        copy(callbacks,(const void *)0x10969c14u,sizeof(callbacks));
        callbacks[0]=(u32)page_init;
        copy(root_layout,(const void *)Z72_SWITCH_WORD(0xb1852724u+4u),sizeof(root_layout));
        prepare_root(&bindings[index]);
    }
    return (struct z72_menu_page){root.header,callbacks};
}

static struct binding *find_binding(const struct z72_movie_options *options)
{
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i)
        if (bindings[i].options==options) return &bindings[i];
    return 0;
}

u32 z72_movie_options_open(const struct z72_movie_options *options)
{
    struct binding *binding=find_binding(options);
    if (!binding || !z72_setup_menu_can_open()) return 1;
    prepare_root(binding);
    return z72_setup_menu_open(root.header,callbacks);
}

void z72_movie_options_refresh(const struct z72_movie_options *options)
{
    struct binding *binding=find_binding(options);
    if (binding) {
        const struct z72_feature_setup *setup=z72_feature_registry[binding-bindings]->setup;
        z72_movie_menu_row_status(binding->parent_status,binding->row,setup->value());
        if (binding==active && Z72_SWITCH_WORD(ROTATION_PAGE+0x28)==(u32)root.header) {
            for (u32 i=0;i<options->count;++i)
                setup_set_row_status(ROTATION_PAGE,&root.rows[i][5],i,options->status(i));
        }
    }
}
