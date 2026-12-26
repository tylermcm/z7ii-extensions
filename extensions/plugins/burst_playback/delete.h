/* SPDX-License-Identifier: MIT */
#include "feature_labels.h"

#define DEL_CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
enum {
    DELETE_PAGE=0xb2bc4ae8u, DELETE_HEADER=0xb1856e34u, DELETE_EVENTS=42,
    DELETE_REQUEST=0x5a373244u, DELETE_PROTECTED=0x0bu,
    CATALOG_OK=0x043a0080u, CATALOG_MISSING=0x043a0084u, CATALOG_VIRTUAL=0x043a0088u
};

static u32 delete_hook,delete_send_hook,delete_query_hook,delete_check_hook,media_hooks;
static struct z72_menu_dynamic_text delete_text={.rows=1,.units=40};
static struct {
    u32 header[6],widgets[7][8],events[DELETE_EVENTS][4],map,callbacks[5];
    u32 image,group,card,generation,kept,count,next,submitted,running,wrote;
    unsigned short members[LIMIT];
} deletion;

static int file_identity(u32 id,struct burst_file_identity *identity,int *protected)
{
    struct {
        u32 id,name;
        unsigned char capacity,attributes;
        unsigned short date[3];
        u32 size,high,tail[10];
    } entry={0};
    u32 physical=0;
    /* The object lookup also returns synthetic records with the requested
     * ID for an absent JPEG/NEF partner. Read the catalogue's physical flag. */
    u32 status=DEL_CALL(0x105072efu,u32,u32,void *,u32 *)(id,&entry,&physical);
    if (status==CATALOG_MISSING || (status==CATALOG_VIRTUAL && !physical)) return 0;
    if (status!=CATALOG_OK) return -1;
    if (!physical) return 0;
    if (entry.id!=id) return -1;
    *identity=(struct burst_file_identity){entry.date[0]|((u32)entry.date[1]<<16),entry.size,entry.high};
    if (protected) *protected=entry.attributes&1u;
    return 1;
}

static int capture_identity(u32 index,u32 type)
{
    struct burst_file_identity *saved=&capture_files[index][type],current;
    if (LOAD(delete_hook)!=Z72_INLINE_READY || index<restored || LOAD(saved->time)) return 0;
    u32 id=LOAD(notices[index].key)|type,card=dcim_id_card(id);
    u32 generation=LOAD(capture_generation[index]);
    /* The notification contains the capture clock. Both identity reads
     * must use the closed file's catalogue timestamp and size. */
    if (generation!=LOAD(media_generation[card]) ||
        file_identity(id,&current,0)!=1 || !current.time || !(current.size|current.high) ||
        generation!=LOAD(media_generation[card])) return 0;
    saved->size=current.size;
    saved->high=current.high;
    STORE(saved->time,current.time);
    return 1;
}

/* Return the exact JPEG/NEF files that belong to this recorded exposure.
 * A protected component keeps the entire exposure. A changed file cancels
 * this entry. Older BURST.IDX records have no captured identity. */
static int inspect_member(u32 index,u32 *mask)
{
    u32 key=LOAD(notices[index].key),files=0;
    u32 card=dcim_id_card(key),generation=deletion.generation;
    if (generation!=LOAD(media_generation[card])) return -1;
    if (index>=restored && generation!=LOAD(capture_generation[index])) return -1;
    int confirmed_member=LOAD(confirmed[index])==BURST_CONFIRMED;
    int locked=0;
    for (u32 type=0;type<2;++type) {
        struct burst_file_identity current,*saved=&capture_files[index][type];
        int protected;
        int present=file_identity(key|type,&current,&protected);
        if (present<0) return -1;
        if (!present) continue;
        u32 stamp=LOAD(saved->time);
        if (!confirmed_member || !stamp || current.time!=stamp ||
            current.size!=saved->size || current.high!=saved->high) return -1;
        files|=1u<<type;
        locked|=protected;
    }
    /* Only a single-format capture may be deleted as one file. A missing
     * partner with a saved identity leaves its protection unknown. */
    if ((files==1u && LOAD(capture_files[index][1].time)) ||
        (files==2u && LOAD(capture_files[index][0].time))) return -1;
    if (generation!=LOAD(media_generation[card])) return -1;
    *mask=files;
    return locked;
}

static u32 mounted_card(u32 id)
{
    return DEL_CALL(0x106d3649u,u32,u32)(dcim_id_card(id));
}

static int delete_card_current(void)
{
    u32 id=LOAD(deletion.image);
    return id && deletion.card==mounted_card(id) &&
        deletion.generation==LOAD(media_generation[dcim_id_card(id)]);
}

static void replace_card_catalog(u32 instance,u32 card_handle)
{
    /* These two callers replace/clear the catalogue's backing card.
     * The per-file 041f0001/041f0004 notifications also run on normal writes. */
    for (u32 card=0;card<2;++card)
        if (instance==DEL_CALL(0x106d3649u,u32,u32)(card))
            __atomic_add_fetch(&media_generation[card],1,__ATOMIC_RELEASE);
    DEL_CALL(0x1048e9ebu,void,u32,u32)(instance,card_handle);
}

static void remove_member(u32 index)
{
    u32 key=LOAD(notices[index].key),g=deletion.group;
    u32 first=LOAD(groups[g].cover),last=LOAD(groups[g].last),count=LOAD(groups[g].count);
    STORE(confirmed[index],BURST_REMOVED);
    if (key==first || key==last) {
        first=last=0;
        u32 n=LOAD(used);
        for (u32 i=0;i<n && i<LIMIT;++i) {
            u32 item=LOAD(notices[i].key);
            if (LOAD(confirmed[i])!=BURST_CONFIRMED || photo_group(item)!=g || photos[slot(item)].notice!=i) continue;
            if (!first || item<first) first=item;
            if (item>last) last=item;
        }
        STORE(groups[g].cover,first);
        STORE(groups[g].last,last);
    }
    STORE(groups[g].count,count-1);
    if (count==2) __atomic_sub_fetch(&bursts,1,__ATOMIC_RELEASE);
    __atomic_add_fetch(&revision,1,__ATOMIC_RELEASE);
}

/* Operation 9, variant 1 uses the stock selected-picture worker. Give
 * this request its own list without writing the native selection store. */
static void delete_selected(const u32 *message)
{
    const u32 *parameters=(const u32 *)message[5];
    const u32 *request=(const u32 *)parameters[3];
    if (request[1]==DELETE_REQUEST) {
        deletion.running=1;
        deletion.next=0;
    }
    DEL_CALL(z72_playback_translate(0x106707a1u),void,const u32 *)(message);
    deletion.running=0;
}

static u32 delete_count(void)
{
    if (deletion.running)
        return LOAD(deletion.submitted) && delete_card_current() ? deletion.count : 0;
    return DEL_CALL(z72_playback_translate(0x1066cb29u),u32,void)();
}

static u32 delete_next(void)
{
    if (!deletion.running) return DEL_CALL(z72_playback_translate(0x1066cb39u),u32,void)();
    while (LOAD(deletion.submitted) && deletion.next<deletion.count && delete_card_current()) {
        u32 i=deletion.members[deletion.next++],mask;
        if (!inspect_member(i,&mask) && mask)
            return LOAD(notices[i].key)|((mask&1u)==0);
    }
    return 0;
}

static u32 delete_member(u32 id,u32 mode)
{
    u32 (*remove)(u32,u32)=(void *)z72_playback_translate(0x1063f28bu);
    if (!deletion.running) return remove(id,mode);
    if (!LOAD(deletion.submitted) || !deletion.next || deletion.next>deletion.count) return DELETE_PROTECTED;
    u32 i=deletion.members[deletion.next-1],mask,key=LOAD(notices[i].key);
    if (!delete_card_current() || (id&~31u)!=key ||
        photo_group(key)!=deletion.group || photos[slot(key)].notice!=i ||
        inspect_member(i,&mask) || !mask) return DELETE_PROTECTED;

    /* Mode 0 deletes just the physical file and rechecks its protection
     * under the vendor lock. Mode 1 can unlink the related file as well. */
    for (u32 type=0;type<2;++type) {
        if (!(mask&(1u<<type))) continue;
        if (!delete_card_current()) return DELETE_PROTECTED;
        u32 result=remove(key|type,0);
        if (result) return result;
        deletion.wrote=1;
        DEL_CALL(0x1060b489u,void,u32)(key|type);
        DEL_CALL(0x1065fe99u,void,u32)(key|type);
    }
    remove_member(i);
    return 0;
}

static void close_delete(const u32 *page)
{
    DEL_CALL(0x1076b2b9u,void,const u32 *)(page);
    volatile u32 *popup=(volatile u32 *)DELETE_PAGE;
    popup[4]=0x10971d14u;
    popup[10]=DELETE_HEADER;
    STORE(deletion.image,0);
}

/* The native GUI helper builds variant 0 here, even with r1 == 1.
 * Keep its response and refresh path while selecting the marked-list
 * worker for the extension's private request. */
static u32 send_group_delete(u32 op,u32 size,const u32 *request,u32 *bytes,u32 *response)
{
    u32 (*send)(u32,u32,const u32 *,u32 *,u32 *)=(void *)0x10655e19u;
    if (op!=9 || size!=16 || !LOAD(deletion.submitted) || (request[0]&0xffu) ||
        request[1]!=DELETE_REQUEST)
        return send(op,size,request,bytes,response);
    const u32 selected[]={request[0]|1u,request[1],request[2],request[3]};
    return send(op,size,selected,bytes,response);
}

static u32 confirm_delete(u32 a,u32 b,u32 c,u32 d)
{
    if (DEL_CALL(0x1063c2b3u,u32,void)()!=DELETE_PAGE ||
        !deletion.count || !delete_card_current())
        return DEL_CALL(0x10723aebu,u32,u32,u32,u32,u32)(a,b,c,d);

    deletion.wrote=0;
    STORE(deletion.submitted,1);
    u32 ok=DEL_CALL(0x10724437u,u32,u32,u32,u32,u32)(DELETE_REQUEST,1,0,0);
    STORE(deletion.submitted,0);
    if (ok || deletion.wrote) DEL_CALL(0x107243e1u,void,void)();
    if (DEL_CALL(0x1063c2b3u,u32,void)()==DELETE_PAGE)
        return DEL_CALL(0x10723aebu,u32,u32,u32,u32,u32)(a,b,c,d);
    return 0;
}

static unsigned short *copy_label(unsigned short *out,const unsigned short *label)
{
    while (*label) *out++=*label++;
    return out;
}

static unsigned short *label_number(unsigned short *out,u32 value)
{
    if (value>=10) out=label_number(out,value/10);
    *out++=(unsigned short)('0'+value%10);
    return out;
}

static u32 delete_label(int verified)
{
    struct z72_menu_text_edit edit;
    unsigned short label[40],*out=label;
    z72_menu_text_begin(&edit,&delete_text);
    if (!verified) {
        out=copy_label(out,edit.language==8 ? u"无法确认组内照片" : edit.language==9 ?
            u"無法確認組內相片" : u"Cannot verify burst photos");
    } else {
        int zh=edit.language==8 || edit.language==9;
        out=copy_label(out,edit.language==8 ? u"删除 " : edit.language==9 ? u"刪除 " : u"Delete ");
        out=label_number(out,deletion.count);
        out=copy_label(out,zh ? u"  保留 " : u" / Keep ");
        out=label_number(out,deletion.kept);
        *out++='?';
    }
    *out=0;
    u32 label_id=z72_menu_text_put(&edit,label);
    z72_menu_text_end(&edit);
    return label_id;
}

static int prepare_delete_popup(int protected_only)
{
    const unsigned short *grid=DEL_CALL(0x1063c2b3u,const unsigned short *,void)();
    volatile u32 *popup=(volatile u32 *)DELETE_PAGE;
    u32 layout=*(volatile unsigned char *)0xb208f562u;
    if (!grid || grid[0]!=3 || grid[1]<0x10 || grid[1]>0x13 ||
        (layout!=0 && layout!=2) || !LOAD(grouping)) return 0;
    if (!delete_text.storage || popup[10]!=DELETE_HEADER || popup[4]!=0x10971d14u) return 0;

    /* The grid and property 3B10 can describe different photos. Use the
     * same highlighted tile as the thumbnail renderer. */
    const u32 *tile=DEL_CALL(0x1070f3b5u,const u32 *,void)();
    u32 image=tile ? *tile : 0,g=photo_group(image);
    if (!g || !burst_visible(image) || LOAD(groups[g].count)<2) return 0;
    if (protected_only && !(((const unsigned char *)tile)[8]&1u)) return 0;
    deletion.group=g;
    deletion.card=mounted_card(image);
    deletion.generation=LOAD(media_generation[dcim_id_card(image)]);
    deletion.count=deletion.kept=0;
    u32 n=LOAD(used);
    int verified=deletion.card!=0;
    for (u32 i=0;i<n && i<LIMIT && verified;++i) {
        u32 key=LOAD(notices[i].key),mask;
        if (!key || photo_group(key)!=g || photos[slot(key)].notice!=i) continue;
        int locked=inspect_member(i,&mask);
        if (locked<0) verified=0;
        else if (locked) ++deletion.kept;
        else if (mask) deletion.members[deletion.count++]=(unsigned short)i;
    }
    if (!verified || deletion.card!=mounted_card(image) ||
        deletion.generation!=LOAD(media_generation[dcim_id_card(image)])) {
        verified=0;
        deletion.count=0;
    }
    deletion.widgets[1][0]=delete_label(verified);
    STORE(deletion.image,image);
    popup[4]=(u32)deletion.callbacks;
    popup[10]=(u32)deletion.header;
    return 1;
}

static int delete_popup_prepared(void)
{
    const volatile u32 *popup=(const volatile u32 *)DELETE_PAGE;
    return LOAD(deletion.image) && popup[10]==(u32)deletion.header;
}

/* The trash-key handler asks this helper first. A protected tile would
 * show its warning and return from the handler before either popup hook. */
static u32 check_delete(void)
{
    if (LOAD(delete_hook)==Z72_INLINE_READY && prepare_delete_popup(1)) return 0;
    return DEL_CALL(0x106186c5u,u32,void)();
}

/* This call feeds the stock choice between the confirmation and the
 * protected-image popup. Stage the group confirmation before that choice. */
static u32 query_delete(u32 image,u32 mode,u32 *reply)
{
    if (!mode && LOAD(delete_hook)==Z72_INLINE_READY &&
        (delete_popup_prepared() || prepare_delete_popup(0))) {
        reply[0]=reply[1]=0;
        return image;
    }
    return DEL_CALL(0x1065603fu,u32,u32,u32,u32 *)(image,mode,reply);
}

static u32 open_delete(u32 scene,u32 page)
{
    u32 (*open)(u32,u32)=(void *)0x1063ab75u;
    if (scene==3 && (page==0x43 || page==0x44) &&
        (delete_popup_prepared() || prepare_delete_popup(0))) page=0x43;
    return open(scene,page);
}

static int prepare_group_delete(void)
{
    const u32 *header=(const u32 *)DELETE_HEADER;
    const u32 *callbacks=(const u32 *)0x10971d14u;
    const u32 (*events)[4]=(const void *)0x118a6a14u;
    if (header[2]!=0x11892670u || header[4]!=0x118abbe4u ||
        callbacks[1]!=0x1076b2b9u || events[16][0]!=0x280 ||
        events[16][1]!=0x10725701u || events[DELETE_EVENTS-1][0]!=0x31a)
        return 1;
    void (*copy)(void *,const void *,u32)=(void *)0x10360facu;
    copy(deletion.header,header,sizeof(deletion.header));
    copy(deletion.widgets,(const void *)header[2],sizeof(deletion.widgets));
    copy(deletion.callbacks,callbacks,sizeof(deletion.callbacks));
    copy(deletion.events,events,sizeof(deletion.events));
    deletion.events[16][1]=(u32)confirm_delete;
    deletion.callbacks[1]=(u32)close_delete;
    deletion.map=(u32)deletion.events;
    deletion.header[2]=(u32)deletion.widgets;
    deletion.header[4]=(u32)&deletion.map;
    return z72_playback_patch_call(0x1063dda2u,(u32)delete_selected) &&
        z72_playback_patch_call(0x106707ceu,(u32)delete_count) &&
        z72_playback_patch_call(0x106707ecu,(u32)delete_next) &&
        z72_playback_patch_call(0x1067080au,(u32)delete_member);
}

static void install_group_delete(void)
{
    static const struct z72_inline_site media[]={
        {0x106d2c52u,0xfecaf5bbu,0xa3a4f8dfu,0x100ffdc0u},
        {0x106d2d6eu,0xfe3cf5bbu,0x4628b004u,0x100ffdc8u}
    };
    static const struct z72_inline_site site={
        .site=0x107243d0u,.original=0xfbd0f716u,.continuation=0xf6f42001u,.island=0x100ffe48u
    };
    static const struct z72_inline_site check={
        .site=0x10724328u,.original=0xf9ccf6f4u,.continuation=0xf642bbd0u,.island=0x100ffda8u
    };
    static const struct z72_inline_site query={
        .site=0x107243a8u,.original=0xfe49f731u,.continuation=0x60e09800u,.island=0x100ffdb0u
    };
    static const struct z72_inline_site send={
        .site=0x107244a0u,.original=0xfcbaf731u,.continuation=0xd0412800u,.island=0x100ffdb8u
    };
    if (!deletion.map || LOAD(delete_hook)!=Z72_INLINE_BUSY) return;
    while (media_hooks<sizeof(media)/sizeof(*media)) {
        enum z72_inline_result result=z72_inline_call_install(&media[media_hooks],(u32)replace_card_catalog);
        if (result==Z72_INLINE_BUSY) return;
        if (result!=Z72_INLINE_READY) { STORE(delete_hook,result); return; }
        ++media_hooks;
    }
    if (delete_send_hook==Z72_INLINE_BUSY)
        delete_send_hook=z72_inline_call_install(&send,(u32)send_group_delete);
    if (delete_send_hook!=Z72_INLINE_READY) return;
    if (LOAD(delete_query_hook)==Z72_INLINE_BUSY)
        STORE(delete_query_hook,z72_inline_call_install(&query,(u32)query_delete));
    if (LOAD(delete_query_hook)==Z72_INLINE_BUSY) return;
    if (LOAD(delete_check_hook)==Z72_INLINE_BUSY)
        STORE(delete_check_hook,z72_inline_call_install(&check,(u32)check_delete));
    if (LOAD(delete_check_hook)==Z72_INLINE_BUSY) return;
    STORE(delete_hook,z72_inline_call_install(&site,(u32)open_delete));
}

#undef DEL_CALL
