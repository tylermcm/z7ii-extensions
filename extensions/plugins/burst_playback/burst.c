/* SPDX-License-Identifier: MIT */
#include "services.h"
#include "burst.h"
#include "features.h"
#include "playback.h"
#include "dcim_catalog.h"
#include "raw_input.h"
#include "photo_capture_hooks.h"
#include "shutter_input.h"
#include "inline_call.h"
#include "value_picture_codec.h"
#include "extension_settings.h"
#include "photo_capture_state.h"
#include "delete_hooks.h"
#include "dcim_identity.h"

typedef z72_u32 u32;
#define LOAD(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
#define STORE(x,v) __atomic_store_n(&(x),v,__ATOMIC_RELEASE)
enum { HISTORY=2048, LIMIT=2*HISTORY, SLOTS=2*LIMIT };
enum { BURST_CONFIRMED=1, BURST_REMOVED=2 };
enum { BURST_PEER_CONFLICT=1 };
static u32 press,used,restored;
static u32 down,bursts,grouping;
static u32 enabled=1;
static struct burst_record { u32 key,press; } notices[LIMIT];
static u32 confirmed[LIMIT],revision;
static u32 capture_generation[LIMIT];
static u32 capture_peer[LIMIT];
static struct z72_file_identity capture_files[LIMIT][2];
static int capture_identity(u32 index,u32 type);

static int valid(u32 value) { return value<=1; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("BURSTDEV",0x31435342u,valid);

int burst_playback_enabled(void) { return LOAD(enabled)!=0; }

int burst_playback_set_enabled(u32 value)
{
    if (value==(u32)burst_playback_enabled()) return 1;
    if (!extension_settings_save(&config,value)) return 0;
    STORE(enabled,value);
    return 1;
}

static void shutter(u32 event)
{
    if (event==0x1022aa25u) STORE(down,0);
    if (event==0x1022aa5du) {
        if (!down) __atomic_add_fetch(&press,1,__ATOMIC_RELEASE);
        STORE(down,1);
    }
}

static int ram(u32 address,u32 bytes)
{
    return !(address&3) && address>=0xb1800000u && address<=0xb5f00000u-bytes;
}

static u32 record(u32 id,u32 batch)
{
    if (!batch || !dcim_card_id(id) || (id&15)>1 || !((id>>5)&0x3fff)) return 0;
    u32 key=id&~31u;
    u32 n=LOAD(used);
    for (u32 j=0;j<8 && j<n && n<=LIMIT;++j)
        if (n-j-1>=restored && LOAD(notices[n-j-1].key)==key &&
            LOAD(capture_generation[n-j-1])==z72_card_generation(dcim_id_card(id)) &&
            LOAD(confirmed[n-j-1])!=BURST_REMOVED) return n-j;
    u32 i=__atomic_fetch_add(&used,1,__ATOMIC_RELAXED);
    if (i>=LIMIT) return 0;
    STORE(capture_generation[i],z72_card_generation(dcim_id_card(id)));
    notices[i].press=batch;
    STORE(notices[i].key,key);
    return i+1;
}

static int record_peer(u32 index,u32 id)
{
    u32 old=0;
    if (__atomic_compare_exchange_n(&capture_peer[index],&old,id,0,__ATOMIC_RELEASE,__ATOMIC_RELAXED)) return 1;
    if (old==id) return 0;
    STORE(capture_peer[index],BURST_PEER_CONFLICT);
    return old!=BURST_PEER_CONFLICT;
}

/* Native file owner +0x10 contains up to two destinations, each with
 * one or two physical IDs. The first notification fixes the press. */
static u32 file_before(u32 event,u32 arg)
{
    if (event!=0x041b0030u && event!=0x041b0090u && event!=0x041b0095u) return 0;
    if (!ram(arg,16) || *(const u32 *)(arg+4)) return 0;
    u32 owner=*(const u32 *)(arg+12);
    if (!ram(owner,0x2c)) return 0;
    const u32 *group=(const u32 *)(owner+0x10);
    u32 count=group[0],batch=LOAD(press);
    if (count<1 || count>2) return 0;
    u32 token[2]={0};
    for (u32 j=0;j<count;++j) {
        const u32 *entry=group+1+3*j;
        if (entry[0]<1 || entry[0]>2) continue;
        token[j]=record(entry[1],batch);
    }
    /* A split RAW/JPEG exposure has one physical ID per slot. Keep
     * the allocator's exact pair even when folders or numbers differ. */
    u32 first=group[2],second=group[5];
    if (count==2 && group[1]==1 && group[4]==1 && dcim_card_id(first) && dcim_card_id(second) &&
        dcim_id_card(first)!=dcim_id_card(second) && !((first|second)&16u) && ((first^second)&15u)==1) {
        int changed=0;
        for (u32 j=0;j<2;++j)
            if (token[j]) changed|=record_peer(token[j]-1,token[j^1u] ? group[2+3*(j^1u)] : BURST_PEER_CONFLICT);
        if (changed) __atomic_add_fetch(&revision,1,__ATOMIC_RELEASE);
    }
    return 0;
}

static u32 image_before(u32 event,u32 arg)
{
    if (event!=0x041f0002u || !ram(arg,20)) return 0;
    u32 id=*(const u32 *)arg;
    u32 token=record(id,LOAD(press));
    if (!token) return 0;
    return (token<<1)|(id&1u);
}

static void image_after(u32 token)
{
    u32 i=(token>>1)-1;
    int saved=capture_identity(i,token&1u);
    u32 empty=0;
    if (__atomic_compare_exchange_n(&confirmed[i],&empty,BURST_CONFIRMED,0,__ATOMIC_RELEASE,__ATOMIC_RELAXED) || saved)
        __atomic_add_fetch(&revision,1,__ATOMIC_RELEASE);
}

/* Only image control touches the index. Keep each card and folder independent. */
static struct { u32 key,group,notice; } photos[SLOTS];
static struct { u32 batch,cover,last,count; } groups[LIMIT+1];
static u32 indexed,group_count;
static u32 slot(u32 key)
{
    u32 i=((key>>5)*2654435761u)>>19;
    while (LOAD(photos[i].key) && LOAD(photos[i].key)!=key) i=(i+1)&(SLOTS-1);
    return i;
}

static void retire_member(u32 index,u32 g);

int burst_snapshot(int allow)
{
    u32 n=LOAD(used),retry=LIMIT;
    while (indexed<n && indexed<LIMIT) {
        u32 key=LOAD(notices[indexed].key);
        if (!key) break;
        u32 notice=indexed++,batch=notices[notice].press,i=slot(key);
        if (LOAD(confirmed[notice])==BURST_REMOVED) continue;
        if (photos[i].key) {
            u32 old=photos[i].notice;
            if (old>=notice) continue;
            if (LOAD(confirmed[old])!=BURST_REMOVED) {
                /* A reused DCF number belongs to the newest confirmed shot.
                 * Retry early file notices after image control confirms them. */
                if (LOAD(confirmed[notice])!=BURST_CONFIRMED) {
                    if (notice<retry) retry=notice;
                    continue;
                }
                retire_member(old,photos[i].group);
            }
        }
        u32 g=group_count;
        while (g && (groups[g].batch!=batch || groups[g].cover>>19!=key>>19)) --g;
        if (!g) {
            g=++group_count;
            groups[g].batch=batch;
            STORE(groups[g].cover,key);
        } else if (key<groups[g].cover) STORE(groups[g].cover,key);
        if (key>groups[g].last) STORE(groups[g].last,key);
        STORE(groups[g].count,groups[g].count+1);
        if (groups[g].count==2) __atomic_add_fetch(&bursts,1,__ATOMIC_RELEASE);
        photos[i].group=g;
        photos[i].notice=notice;
        STORE(photos[i].key,key);
    }
    if (retry<indexed) indexed=retry;
    STORE(grouping,allow && burst_playback_enabled() && LOAD(bursts));
    return LOAD(grouping);
}

static int player_active(void)
{
    u32 menu=*(volatile unsigned char *)0xb1824f0cu;
    u32 play=*(volatile unsigned char *)0xb1828174u;
    return !(menu>=1 && menu<=3) &&
        ((play>=1 && play<=3) || *(volatile unsigned char *)0xb1821b18u==2);
}

int burst_browsing(u32 mode)
{
    /* The zoom renderer publishes mode 7/15 until playback has reopened
     * the selected image. Fold only thumbnail requests. */
    if (!mode) mode=*(volatile unsigned char *)0xb188b57bu;
    if (mode==2 || mode==12) return 1;
    return (mode==4 || mode==13) && player_active();
}

static u32 photo_group(u32 id)
{
    if (!id || (id&15)>3) return 0;
    u32 key=id&~31u,i=slot(key);
    return LOAD(photos[i].key)==key && LOAD(confirmed[photos[i].notice])!=BURST_REMOVED ? photos[i].group : 0;
}

int burst_visible(u32 id)
{
    u32 g=photo_group(id);
    return !g || LOAD(groups[g].cover)==(id&~31u);
}

/* Use the de-duplicated image-control index. Each key represents one DCF
 * number even if more than one file was recorded for that exposure. */
u32 burst_next_hidden(u32 directory,u32 *cursor)
{
    while (*cursor<SLOTS) {
        u32 i=(*cursor)++,key=LOAD(photos[i].key);
        if (key && (key&~0x7ffffu)==directory && LOAD(confirmed[photos[i].notice])!=BURST_REMOVED &&
            key!=LOAD(groups[photos[i].group].cover))
            return key;
    }
    return 0;
}

/* Re-enter the grid on the cover even from the middle of a burst. */
static u32 open_grid(u32 *spec,u32 *image)
{
    u32 g=photo_group(spec[0]);
    if (LOAD(grouping) && g && burst_browsing(((unsigned char *)spec)[0x1a]))
        spec[0]=LOAD(groups[g].cover)|(spec[0]&15);
    return ((u32 (*)(u32 *,u32 *))z72_playback_translate(0x1066866du))(spec,image);
}

/* Stock navigation checks a resolved candidate before decrementing its
 * remaining step count. This also covers direct and cached lookups. */
static u32 accept_image(u32 mode,u32 sub,const u32 *image)
{
    if (LOAD(grouping) && burst_browsing(mode) && !burst_visible(*image)) return 0;
    return ((u32 (*)(u32,u32,const u32 *))z72_playback_translate(0x10668293u))(mode,sub,image);
}

static u32 candidate_folder(const unsigned char *spec,u32 *count)
{
    /* These callers have a resolved candidate and only use the boolean
     * result. Recounting hidden photos here repeats a whole-folder query
     * for each step of the grid ordinal and each candidate check. */
    u32 target=0x106669cbu;
    if (!LOAD(grouping) || !burst_browsing(spec[0x1a]))
        target=z72_playback_translate(target);
    return ((u32 (*)(const unsigned char *,u32 *))target)(spec,count);
}

#include "delete.h"

static int burst_configure(void)
{
    static const u32 sites[]={0x10667720,0x10667780,0x10667b84,0x1066851c,0x106685b4,
                              0x10668d82,0x1066937e,0x106693b8,0x106695a2,0x1066f7fe};
    static const u32 folder_checks[]={0x10667272,0x10668302};
    return z72_playback_patch_calls(sites,sizeof(sites)/sizeof(*sites),(u32)accept_image) &&
        z72_playback_patch_calls(folder_checks,sizeof(folder_checks)/sizeof(*folder_checks),(u32)candidate_folder) &&
        prepare_stock_delete() &&
        prepare_group_delete();
}

/* The date iterator at 1063f73e uses a different status family and no
 * rating predicate. Preserve its descriptor, card order and date key. */
static u32 date_seek(const void *desc,u32 direction,const void *date,u32 *id)
{
    u32 (*seek)(const void *,u32,const void *,u32 *)=(void *)0x105681bbu;
    u32 mode=*(volatile unsigned char *)0xb188b57bu;
    if (!LOAD(grouping) || direction>1 || !burst_browsing(mode))
        return seek(desc,direction,date,id);
    u32 cursor=*id;
    for (u32 i=0;i<=LIMIT;++i) {
        u32 old=cursor,status=seek(desc,direction,date,&cursor);
        if (status!=0x043a0080u) return status;
        if (burst_visible(cursor)) { *id=cursor; return status; }
        if (cursor==old) break;
    }
    return 0x043a0083u;
}

static u32 burst_target(u32 site,u32 target)
{
    (void)site;
    return target==0x105681bbu ? (u32)date_seek : target;
}

#include "badge.h"
#include "navigation.h"
#include "index.h"

static void load_settings(void)
{
    STORE(enabled,extension_settings_select(&config)!=0);
    load_index();
}

static void bind(u32 text,u32 icon)
{
    (void)text;
    bind_badges(icon);
}

static void install(void) { z72_shutter_input_install(); }
static void update(void)
{
    install_navigation();
    install_group_delete();
    start_index_worker();
}
static const struct z72_playback_client client={burst_target,burst_configure};
static const struct z72_menu_resources resources={.bind=bind,.icons=BADGES,.images=images,.dynamic=&delete_text};
static const struct z72_photo_capture_events capture={
    .notices={[Z72_PHOTO_FILE_NOTICE]={file_before,0},[Z72_PHOTO_IMAGE_NOTICE]={image_before,image_after}}
};
static void register_services(struct z72_services *services)
{
    services->burst_snapshot=burst_snapshot;
    services->burst_browsing=burst_browsing;
    services->burst_visible=burst_visible;
    services->burst_next_hidden=burst_next_hidden;
}

__attribute__((visibility("hidden"))) const struct z72_feature z72_burst_playback={
    .register_services=register_services,
    .prepare_hooks=z72_shutter_input_ready,.install_hooks=install,.observe_shutter=shutter,
    .load_settings=load_settings,
    .photo_events=&capture,.resources=&resources,.update_live=update,.observe_input=final_stick,
    .playback=&client,.observe_raw_input=map_stick
};
