/* SPDX-License-Identifier: MIT */
#include "feature_labels.h"
#include "card_slots.h"

#define DEL_CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
enum {
    DELETE_PAGE=0xb2bc4ae8u, DELETE_HEADER=0xb1856e34u, DELETE_EVENTS=42,
    DELETE_REQUEST=0x5a373244u, DELETE_PROTECTED=0x0bu
};

static u32 delete_hook,delete_send_hook,delete_query_hook,delete_check_hook;
static struct z72_menu_dynamic_text delete_text={.rows=1,.units=40};
struct delete_medium { u32 handle,generation; };
struct delete_member_plan { unsigned short notice,peer; };
struct delete_exposure { u32 peer,mask[2],id; };
static struct {
    u32 header[6],widgets[7][8],events[DELETE_EVENTS][4],map,callbacks[5];
    u32 image,group,cards,kept,count,next,submitted,running,wrote;
    struct delete_medium media[DCIM_CARD_COUNT];
    struct delete_member_plan members[LIMIT];
} deletion;

static int capture_identity(u32 index,u32 type)
{
    struct z72_file_identity *saved=&capture_files[index][type],current;
    if (LOAD(delete_hook)!=Z72_INLINE_READY || index<restored || LOAD(saved->time)) return 0;
    u32 id=LOAD(notices[index].key)|type,card=dcim_id_card(id);
    u32 generation=LOAD(capture_generation[index]);
    /* The notification contains the capture clock. Both identity reads
     * must use the closed file's catalogue timestamp and size. */
    if (generation!=z72_card_generation(card) ||
        z72_file_identity(id,&current,0)!=1 || !current.time || !(current.size|current.high) ||
        generation!=z72_card_generation(card)) return 0;
    saved->size=current.size;
    saved->high=current.high;
    STORE(saved->time,current.time);
    return 1;
}

static int delete_medium_current(u32 card)
{
    const struct delete_medium *medium=&deletion.media[card];
    return medium->handle && medium->handle==z72_card_handle(card) &&
        medium->generation==z72_card_generation(card);
}

static int delete_cards_current(void)
{
    if (!LOAD(deletion.image)) return 0;
    for (u32 card=0;card<DCIM_CARD_COUNT;++card)
        if ((deletion.cards&(1u<<card)) && !delete_medium_current(card)) return 0;
    return 1;
}

/* Return the exact physical JPEG/NEF files still present on this card. */
static int inspect_member(u32 index,u32 allowed,u32 *mask)
{
    u32 key=LOAD(notices[index].key),files=0;
    u32 card=dcim_id_card(key),generation=deletion.media[card].generation;
    if (!delete_medium_current(card)) return -1;
    if (index>=restored && generation!=LOAD(capture_generation[index])) return -1;
    int confirmed_member=LOAD(confirmed[index])==BURST_CONFIRMED;
    int locked=0;
    for (u32 type=0;type<2;++type) {
        struct z72_file_identity current,*saved=&capture_files[index][type];
        int protected;
        int present=z72_file_identity(key|type,&current,&protected);
        if (present<0) return -1;
        if (!present) continue;
        u32 stamp=LOAD(saved->time);
        if (!(allowed&(1u<<type)) || !confirmed_member || !stamp || current.time!=stamp ||
            current.size!=saved->size || current.high!=saved->high) return -1;
        files|=1u<<type;
        locked|=protected;
    }
    /* A missing partner with a saved identity leaves its protection unknown. */
    if ((files==1u && LOAD(capture_files[index][1].time)) ||
        (files==2u && LOAD(capture_files[index][0].time))) return -1;
    if (!delete_medium_current(card)) return -1;
    *mask=files;
    return locked;
}

static u32 paired_notice(u32 index,u32 peer)
{
    if (peer<=BURST_PEER_CONFLICT || !photo_group(peer)) return 0;
    u32 other=photos[slot(peer&~31u)].notice;
    u32 own=LOAD(notices[index].key)|((peer&1u)^1u);
    return LOAD(capture_peer[other])==own && notices[index].press==notices[other].press ? other+1 : 0;
}

static int inspect_exposure(u32 index,struct delete_exposure *shot)
{
    *shot=(struct delete_exposure){0};
    u32 peer=LOAD(capture_peer[index]);
    shot->peer=paired_notice(index,peer);
    if (peer && !shot->peer) return -1;
    int locked=inspect_member(index,peer ? 1u<<((peer&1u)^1u) : 3u,&shot->mask[0]);
    if (locked<0) return -1;
    if (shot->peer) {
        int peer_locked=inspect_member(shot->peer-1,1u<<(peer&1u),&shot->mask[1]);
        if (peer_locked<0) return -1;
        locked|=peer_locked;
    }
    if (shot->mask[0]) shot->id=LOAD(notices[index].key)|((shot->mask[0]&1u)==0);
    else if (shot->mask[1]) shot->id=peer;
    return locked;
}

static void retire_member(u32 index,u32 g)
{
    u32 key=LOAD(notices[index].key);
    u32 first=LOAD(groups[g].cover),last=LOAD(groups[g].last),count=LOAD(groups[g].count);
    STORE(confirmed[index],BURST_REMOVED);
    if (count==1) {
        STORE(groups[g].cover,0);
        STORE(groups[g].last,0);
    } else if (key==first || key==last) {
        first=last=0;
        u32 n=LOAD(used);
        for (u32 i=0;i<n && i<LIMIT;++i) {
            u32 item=LOAD(notices[i].key);
            if (photo_group(item)!=g || photos[slot(item)].notice!=i) continue;
            if (!first || item<first) first=item;
            if (item>last) last=item;
        }
        STORE(groups[g].cover,first);
        STORE(groups[g].last,last);
    }
    STORE(groups[g].count,count-1);
    if (count==2) __atomic_sub_fetch(&bursts,1,__ATOMIC_RELEASE);
}

static void remove_member(u32 index,u32 g)
{
    u32 peer=paired_notice(index,LOAD(capture_peer[index]));
    if (peer) STORE(capture_peer[peer-1],0);
    retire_member(index,g);
    __atomic_add_fetch(&revision,1,__ATOMIC_RELEASE);
}

static u32 delete_stock(u32 id,u32 mode,u32 cascade)
{
    u32 key=id&~31u,g=photo_group(id),card=dcim_id_card(id);
    u32 generation=g ? z72_card_generation(card) : 0;
    u32 result=z72_stock_delete(id,mode,cascade);
    /* Review and normal playback can delete a single file or the pair.
     * Retire the exposure only after both physical entries are gone. */
    struct z72_file_identity entry;
    if (!result && g && generation==z72_card_generation(card) &&
        z72_file_identity(key,&entry,0)==0 && z72_file_identity(key|1u,&entry,0)==0 &&
        generation==z72_card_generation(card))
        remove_member(photos[slot(key)].notice,g);
    return result;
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
        return LOAD(deletion.submitted) && delete_cards_current() ? deletion.count : 0;
    return DEL_CALL(z72_playback_translate(0x1066cb29u),u32,void)();
}

static u32 delete_next(void)
{
    if (!deletion.running) return DEL_CALL(z72_playback_translate(0x1066cb39u),u32,void)();
    while (LOAD(deletion.submitted) && deletion.next<deletion.count && delete_cards_current()) {
        const struct delete_member_plan *member=&deletion.members[deletion.next++];
        struct delete_exposure shot;
        if (!inspect_exposure(member->notice,&shot) && shot.peer==member->peer && shot.id)
            return shot.id;
    }
    return 0;
}

static u32 delete_member(u32 id,u32 mode,u32 cascade)
{
    if (!deletion.running) return delete_stock(id,mode,cascade);
    if (!LOAD(deletion.submitted) || !deletion.next || deletion.next>deletion.count) return DELETE_PROTECTED;
    const struct delete_member_plan *member=&deletion.members[deletion.next-1];
    u32 i=member->notice,key=LOAD(notices[i].key);
    struct delete_exposure shot;
    if (!delete_cards_current() || photo_group(key)!=deletion.group || photos[slot(key)].notice!=i ||
        inspect_exposure(i,&shot) || shot.peer!=member->peer || shot.id!=id) return DELETE_PROTECTED;

    /* Mode 0 deletes just the physical file and rechecks its protection
     * under the vendor lock. Process the other card first so its write
     * failure leaves the selected photo available in playback. */
    for (u32 side=1+(shot.peer!=0);side--;) {
        u32 index=side ? shot.peer-1 : i;
        u32 item=LOAD(notices[index].key),mask=shot.mask[side],group=photo_group(item);
        if (!group) return DELETE_PROTECTED;
        for (u32 type=0;type<2;++type) {
            if (!(mask&(1u<<type))) continue;
            if (!delete_cards_current()) return DELETE_PROTECTED;
            u32 result=z72_stock_delete(item|type,0,cascade);
            if (result) return result;
            deletion.wrote=1;
            DEL_CALL(0x1060b489u,void,u32)(item|type);
            DEL_CALL(0x1065fe99u,void,u32)(item|type);
        }
        if (!delete_cards_current()) return DELETE_PROTECTED;
        remove_member(index,group);
    }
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
        !deletion.count || !delete_cards_current())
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
        if (deletion.cards==3)
            out=copy_label(out,edit.language==8 ? u"双卡 " : edit.language==9 ? u"雙卡 " : u"Both cards - ");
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
    u32 card=dcim_id_card(image);
    deletion.cards=1u<<card;
    for (u32 k=0;k<DCIM_CARD_COUNT;++k) {
        deletion.media[k].generation=z72_card_generation(k);
        deletion.media[k].handle=z72_ready_drive(k) ? z72_card_handle(k) : 0;
    }
    deletion.count=deletion.kept=0;
    u32 n=LOAD(used);
    int verified=delete_medium_current(card);
    for (u32 i=0;i<n && i<LIMIT && verified;++i) {
        u32 key=LOAD(notices[i].key);
        if (!key || photo_group(key)!=g || photos[slot(key)].notice!=i) continue;
        struct delete_exposure shot;
        int locked=inspect_exposure(i,&shot);
        if (shot.peer) deletion.cards|=1u<<(card^1u);
        if (locked<0) verified=0;
        else if (locked) ++deletion.kept;
        else if (shot.id) deletion.members[deletion.count++]=(struct delete_member_plan){i,shot.peer};
    }
    for (u32 k=0;k<DCIM_CARD_COUNT;++k)
        if ((deletion.cards&(1u<<k)) && !delete_medium_current(k)) verified=0;
    if (!verified) {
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
        z72_playback_patch_call(0x106707ecu,(u32)delete_next);
}

static int prepare_stock_delete(void)
{
    /* The SDK owns the stock delete call sites. The selected-picture worker
     * among them also services the private group request. */
    z72_delete_set_override(delete_member);
    return 1;
}

static void install_group_delete(void)
{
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
    enum z72_inline_result watch=z72_card_watch_install();
    if (watch==Z72_INLINE_BUSY) return;
    if (watch!=Z72_INLINE_READY) { STORE(delete_hook,watch); return; }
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
