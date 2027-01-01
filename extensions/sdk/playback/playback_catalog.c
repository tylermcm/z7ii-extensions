/* SPDX-License-Identifier: MIT */
#include "playback.h"
#include "playback_criteria.h"
#include "services.h"
#define NATIVE(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define BYTE(a) (*(volatile unsigned char *)(a))
#define WORD(a) (*(volatile z72_u32 *)(a))
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
enum {
    METADATA_FILTER=0x8000, CHECK_PROTECTION=0x4000, NATIVE_ATTRIBUTES=0xfff,
    NATIVE_FOUND=0x042b0080, NATIVE_NO_MATCH=0x042b0083,
    DATE_FOUND=0x043a0080, DATE_NO_MATCH=0x043a0084, DATE_FALLBACK=0
};

/* Image-control dispatch is serialized. All queries in one request use the same settings. */
static z72_u32 playback_settings;
static int grouping;
static z72_u32 ordinal_in_progress;
static _Alignas(4) unsigned char ordinal_view[0x3f0];

/* Extend the release build's no-op normalized-query validation calls. Admit
 * the rating condition before native seeking/counting, including native
 * no-match/fallback decisions. Each descriptor is a native mutable RAM query.
 * Mode 1 is ordinary playback, including its thumbnail grid. Selection/editing,
 * slideshows and capture-source playback retain their original conditions. */
static z72_u32 ordinary_query(const unsigned char *spec)
{
    if (grouping) return z72_services->burst_browsing(spec[0x1a]);
    return (playback_settings&Z72_FILTER_ENABLED) && spec[0x1a]==1 &&
           (spec[0x26]==0 || spec[0x26]==4) && !WORD(0xb188b580u);
}

static void query_filter(unsigned char *spec)
{
    if ((z72_u32)spec<0xb0000000u || (z72_u32)spec>0xbfffffcfu || !ordinary_query(spec))
        return;
    if (grouping && spec[0x26]!=0 && spec[0x26]!=4) return;
    unsigned short *rating=(unsigned short *)(spec+0x28);
    z72_u32 mask=(playback_settings>>Z72_RATING_SHIFT)&RATING_ALL;
    z72_u32 media=(playback_settings>>Z72_MEDIA_SHIFT)&3;
    if (playback_settings!=Z72_FILTER_ENABLED) {
        *rating=(spec[0x26]==4 ? *rating : RATING_ALL)&(mask ? mask : RATING_ALL);
        spec[0x26]=4;
    }
    if (media) {
        /* Preserve the native descriptor's independent folder modifier. */
        unsigned short *formats=(unsigned short *)(spec+0x14);
        *formats&=0x400u|(media==1 ? 0x07u : 0x70u);
    }
}

static int use_native_protection(unsigned char *descriptor,z72_u32 protection)
{
    unsigned char mode=descriptor[0x10],flags=descriptor[0x11];
    /* Mode 3 includes unmarked and protected items. Mode 7 includes all
     * attribute classes. Intersect those queries with the protection bit. */
    if (mode!=3 && mode!=7) return 0;
    if (protection==1) {
        descriptor[0x10]=2;
        if (mode==7) descriptor[0x11]=flags&~4u;
    } else {
        descriptor[0x10]=mode==3 ? 1 : 5;
        descriptor[0x11]=flags|2u;
    }
    return 1;
}

static void build_filter(unsigned char *spec,unsigned char *descriptor,unsigned short *filter)
{
    NATIVE(z72_playback_translate(0x1063e777u),void,unsigned char *,void *,unsigned short *)(spec,descriptor,filter);
    if (!ordinary_query(spec)) return;
    if (grouping || playback_settings>>Z72_DATE_SHIFT) filter[1]|=METADATA_FILTER;
    z72_u32 protection=(playback_settings>>Z72_PROTECTION_SHIFT)&3;
    if (protection && !use_native_protection(descriptor,protection))
        filter[1]|=METADATA_FILTER|CHECK_PROTECTION;
}

static z72_u32 metadata_matches(z72_u32 id)
{
    if (grouping) return z72_services->burst_visible(id);
    z72_u32 protection=(playback_settings>>Z72_PROTECTION_SHIFT)&3;
    z72_u32 date=playback_settings>>Z72_DATE_SHIFT;
    /* Read the native catalogue object's protection bit and packed capture date. */
    void *object=NATIVE(0x1063ea8bu,void *,z72_u32)(id);
    if (!object) return 0;
    z72_u32 matches=(!protection ||
        NATIVE(0x10567e19u,z72_u32,void *)(object)==(protection==1));
    if (matches && date)
        matches=*NATIVE(0x10567f05u,const unsigned short *,void *)(object)==date;
    NATIVE(0x1056788bu,void,void *)(object);
    return matches;
}

static z72_u32 catalogue_seek(const void *descriptor,const unsigned short *filter,z72_u32 direction,z72_u32 *id)
{
    return NATIVE(0x106d3285u,z72_u32,const void *,const unsigned short *,z72_u32,z72_u32 *)(
        descriptor,filter,direction,id);
}

struct date_query {
    _Alignas(4) unsigned char descriptor[0x14];
    unsigned short captured[3];
};

static int make_date_query(struct date_query *query,const unsigned char *descriptor,
                           const unsigned short *filter)
{
    z72_u32 date=playback_settings>>Z72_DATE_SHIFT;
    unsigned short folder=*(const unsigned short *)(descriptor+2);
    if (!date || grouping || (filter[1]&CHECK_PROTECTION) || descriptor[0]>=2 ||
        folder<100 || folder>=1000 || descriptor[4] || descriptor[0x12] ||
        (*(const z72_u32 *)(descriptor+0xc)&~0xffu)) return 0;

    for (z72_u32 i=0;i<sizeof(query->descriptor);++i) query->descriptor[i]=descriptor[i];
    /* Date services number the physical cards from one. They cache results
     * using the folder, file types and native protection class. */
    ++query->descriptor[0];
    query->captured[0]=(unsigned short)date;
    query->captured[1]=query->captured[2]=0;
    return 1;
}

static z72_u32 seek_date(const struct date_query *query,const void *descriptor,
                         const unsigned short *rating,z72_u32 direction,z72_u32 *id)
{
    z72_u32 candidate=*id;
    for (;;) {
        z72_u32 previous=candidate;
        z72_u32 result=NATIVE(0x105681bbu,z72_u32,const void *,z72_u32,const void *,z72_u32 *)(
            query->descriptor,direction,query->captured,&candidate);
        if (result==DATE_NO_MATCH) return NATIVE_NO_MATCH;
        if (result!=DATE_FOUND || !candidate || (direction==0 && candidate<=previous) ||
            (direction==1 && previous && candidate>=previous) ||
            (direction==2 && (candidate&~31u)!=(previous&~31u))) return DATE_FALLBACK;
        if (rating) {
            z72_u32 matched=candidate;
            result=catalogue_seek(descriptor,rating,2,&matched);
            if (result==NATIVE_NO_MATCH) {
                if (direction==2) return NATIVE_NO_MATCH;
                continue;
            }
            if (result!=NATIVE_FOUND || matched!=candidate) return DATE_FALLBACK;
        }
        *id=candidate;
        return NATIVE_FOUND;
    }
}

static z72_u32 seek_filtered(const void *descriptor,const unsigned short *filter,z72_u32 direction,z72_u32 *id)
{
    if (!filter || !(filter[1]&METADATA_FILTER))
        return catalogue_seek(descriptor,filter,direction,id);
    const unsigned short native_filter[]={filter[0],filter[1]&~(METADATA_FILTER|CHECK_PROTECTION)};
    const unsigned short *predicate=(native_filter[0]==RATING_ALL && native_filter[1]==NATIVE_ATTRIBUTES) ?
        0 : native_filter;
    struct date_query query;
    if (make_date_query(&query,descriptor,filter)) {
        z72_u32 result=seek_date(&query,descriptor,predicate,direction,id);
        if (result!=DATE_FALLBACK) return result;
    }
    z72_u32 candidate=*id;
    for (;;) {
        z72_u32 previous=candidate;
        z72_u32 result=catalogue_seek(descriptor,predicate,direction,&candidate);
        if (result!=NATIVE_FOUND) return result;
        if ((direction==0 && candidate<=previous) ||
            (direction==1 && previous && candidate>=previous)) return NATIVE_NO_MATCH;
        if (metadata_matches(candidate)) {
            *id=candidate;
            return NATIVE_FOUND;
        }
        if (direction>=2) return NATIVE_NO_MATCH;
    }
}

static int count_bursts(const unsigned char *descriptor,const unsigned short *filter,z72_u32 *count)
{
    unsigned short folder=*(const unsigned short *)(descriptor+2);
    if (filter[0]!=RATING_ALL || filter[1]!=(METADATA_FILTER|NATIVE_ATTRIBUTES) ||
        descriptor[0]>=2 || folder<100 || folder>=1000 || descriptor[4] || descriptor[0x12]) return 0;

    /* The stock count and exact seek select one entry per DCF number when
     * the split-file flag is clear. Only probe indexed non-cover numbers.
     * An old index can still contain a file that was deleted from the card. */
    z72_u32 total=NATIVE(0x106d32cdu,z72_u32,const void *,const unsigned short *)(descriptor,0);
    z72_u32 directory=((z72_u32)descriptor[0]<<29)|((z72_u32)folder<<19);
    z72_u32 cursor=0,hidden=0;
    z72_u32 key=total ? z72_services->burst_next_hidden(directory,&cursor) : 0;
    if (!key) { *count=total; return 1; }

    /* A reused folder can have hundreds of obsolete burst numbers. Bound
     * exact probes by the first and last entries of this same native query.
     * Keep checking gaps and non-photo entries inside the range. */
    z72_u32 first=0,last=0;
    if (catalogue_seek(descriptor,0,0,&first)!=NATIVE_FOUND ||
        catalogue_seek(descriptor,0,1,&last)!=NATIVE_FOUND ||
        (first&~0x7ffffu)!=directory || (last&~0x7ffffu)!=directory || first>last)
        return 0;
    do {
        if (key<(first&~31u) || key>(last&~31u)) continue;
        z72_u32 id=key;
        z72_u32 result=catalogue_seek(descriptor,0,2,&id);
        if (result==NATIVE_NO_MATCH) continue;
        if (result!=NATIVE_FOUND || (id&~31u)!=key) return 0;
        if ((id&15u)<=3) ++hidden;
    } while (hidden<total && (key=z72_services->burst_next_hidden(directory,&cursor)));
    *count=total-hidden;
    return 1;
}

static z72_u32 count_filtered(const void *descriptor,const unsigned short *filter)
{
    if (!filter || !(filter[1]&METADATA_FILTER))
        return NATIVE(0x106d32cdu,z72_u32,const void *,const unsigned short *)(descriptor,filter);
    z72_u32 id=0,count=0;
    if (grouping && count_bursts(descriptor,filter,&count)) return count;
    struct date_query query;
    if (filter[0]==RATING_ALL && filter[1]==(METADATA_FILTER|NATIVE_ATTRIBUTES) &&
        make_date_query(&query,descriptor,filter)) {
        z72_u32 result=NATIVE(0x1050878fu,z72_u32,const void *,const void *,z72_u32 *)(
            query.descriptor,query.captured,&count);
        if (result==DATE_FOUND) return count;
        count=0;
    }
    while (seek_filtered(descriptor,filter,0,&id)==NATIVE_FOUND) ++count;
    return count;
}

static z72_u32 *ordinal_workspace(void)
{
    return ordinal_in_progress ? (z72_u32 *)ordinal_view : NATIVE(0x1060be9bu,z72_u32 *,void)();
}

static const void *ordinal_view_state(void)
{
    return ordinal_in_progress ? ordinal_view : NATIVE(0x1063e2f3u,const void *,void)();
}

static z72_u32 use_filtered_ordinal(z72_u32 mode)
{
    return mode==1 && (playback_settings&Z72_FILTER_ENABLED) &&
           !WORD(0xb188b580u) && !WORD(0xb188b588u);
}

static z72_u32 directory_ordinal(z72_u32 id,const unsigned char *spec)
{
    /* The native ordinal helper derives its file-type mask from this view mode.
     * Ordinary playback doesn't initialize the shared view's mode field. Use
     * a private ordinary view for both that read and the per-folder search. */
    ordinal_view[0x3bc]=1;
    ordinal_in_progress=1;
    z72_u32 index=NATIVE(z72_playback_translate(0x10669f53u),z72_u32,const z72_u32 *,const unsigned char *)(&id,spec);
    ordinal_in_progress=0;
    return index;
}

__attribute__((used,noinline)) static z72_u32 ordinal_in_mode(z72_u32 id,z72_u32 mode)
{
    if (!id || !use_filtered_ordinal(mode)) return NATIVE(0x10667287u,z72_u32,z72_u32)(id);
    unsigned char spec[0x30] __attribute__((aligned(4)));
    NATIVE(0x10361035u,void,void *,z72_u32)(spec,sizeof(spec));
    spec[0x1a]=1;
    return directory_ordinal(id,spec);
}

static z72_u32 current_ordinal(z72_u32 id)
{
    return ordinal_in_mode(id,BYTE(0xb188b57bu));
}

/* Initial playback calculates the position before publishing its mode. The
 * call at 1066d32c already has the effective mode in its stack query. */
__attribute__((naked)) static z72_u32 initial_ordinal(z72_u32 id __attribute__((unused)))
{
    __asm__ volatile("ldrb.w r1,[sp,#0x1a]\n b.w ordinal_in_mode");
}

static z72_u32 requested_ordinal(const z72_u32 *view,unsigned char *spec)
{
    /* The index-only request passes mode zero even during ordinary playback. */
    if (!spec[0x1a] && use_filtered_ordinal(BYTE(0xb188b57bu)))
        return ordinal_in_mode(view[0],1);
    if (use_filtered_ordinal(spec[0x1a])) return directory_ordinal(view[0],spec);
    return NATIVE(z72_playback_translate(0x10669f53u),z72_u32,const z72_u32 *,unsigned char *)(view,spec);
}

static z72_u32 filter_target(z72_u32 site,z72_u32 target)
{
    if (site==0x1066719au) return (z72_u32)ordinal_workspace;
    if (target==0x106d3285u) return (z72_u32)seek_filtered;
    if (target==0x106d32cdu) return (z72_u32)count_filtered;
    return target;
}

static int configure(void)
{
    static const z72_u32 query_calls[]={
        0x1063e6f0u, 0x1063e7c6u, 0x1063e844u, 0x1063e8c4u, 0x1063e96au, 0x1063ea02u,
        0x1063eb34u, 0x1063f3e6u, 0x1063f4c6u, 0x1063f6b0u, 0x1063f730u, 0x1063f8feu, 0x1063fcbeu
    };
    static const z72_u32 descriptors[]={
        0x1063e80au,0x1063e85au,0x1063e8ceu,0x1063e976u,0x1063ea0eu,0x1063eb68u,0x1063fcc8u
    };
    static const z72_u32 requested[]={0x1067019cu,0x106702bau};
    return z72_playback_patch_calls(query_calls,COUNT(query_calls),(z72_u32)query_filter) &&
        z72_playback_patch_calls(descriptors,COUNT(descriptors),(z72_u32)build_filter) &&
        z72_playback_patch_call(0x10669f7au,(z72_u32)ordinal_view_state) &&
        z72_playback_patch_call(0x106672dcu,(z72_u32)current_ordinal) &&
        z72_playback_patch_call(0x1066d32cu,(z72_u32)initial_ordinal) &&
        z72_playback_patch_calls(requested,COUNT(requested),(z72_u32)requested_ordinal);
}

void z72_catalog_snapshot(void)
{
    /* A rating/date filter can match a member without matching its cover.
     * Let the filtered catalogue show every match individually. */
    playback_settings=z72_services->filter_value ? z72_services->filter_value() : 0;
    grouping=z72_services->burst_snapshot && z72_services->burst_snapshot(!(playback_settings&Z72_FILTER_ENABLED));
    if (grouping) playback_settings=0;
}
const struct z72_playback_client z72_catalog_client={filter_target,configure};
