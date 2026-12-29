/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_AF_PICKER_H
#define Z72_PHOTO_AF_PICKER_H
#include "photo_af.h"

/* Photo AF-S and AF-C omit one area each. Movie omits both. Keep target
 * IDs independent of the position of an icon on either four-column page. */
enum { AF_PINPOINT=1,AF_SINGLE,AF_DYNAMIC,AF_WIDE_S=Z72_AF_WIDE_S,AF_WIDE_L,AF_AUTO=8,
       AF_COLUMNS=4,AF_STRIDE=AF_COLUMNS+2,AF_TILES=2*AF_STRIDE };
enum { AF_SUBJECTS=Z72_AF_SUBJECT_COUNT,AF_OFF=AF_SUBJECTS-1 };

struct af_picker {
    z72_u32 available,area_count,subject_count,area,subject,row;
    z72_u32 original_area,original_subject;
    z72_u32 (*subject_label)(z72_u32 subject);
    unsigned char areas[Z72_AF_MAX],subjects[AF_SUBJECTS];
    unsigned char draft[Z72_AF_MAX+1];
};

static z72_u32 af_subject_target(z72_u32 area,z72_u32 i)
{
    return area==AF_AUTO ? z72_photo_af_subjects[i].automatic : z72_photo_af_subjects[i].wide;
}

static void af_picker_area(struct af_picker *p,z72_u32 index)
{
    z72_u32 id=p->areas[index];
    p->area=index;
    p->subject_count=0;
    p->subject=0;
    for (z72_u32 i=0;i<AF_SUBJECTS;++i) {
        if (i!=AF_OFF && id!=AF_WIDE_L && id!=AF_AUTO && id!=Z72_AF_C1 && id!=Z72_AF_C2 &&
            !(id==AF_WIDE_S && z72_photo_af_extension(id))) continue;
        if (!(p->available&(1u<<af_subject_target(id,i)))) continue;
        if (p->draft[id]==i) p->subject=p->subject_count;
        p->subjects[p->subject_count++]=i;
    }
}

static void af_picker_open(struct af_picker *p,z72_u32 available,z72_u32 selected,
                           z72_u32 wide,z72_u32 automatic)
{
    p->available=available;
    p->area_count=p->area=p->row=0;
    p->subject_label=0;
    static const unsigned char order[]={
        AF_PINPOINT,AF_SINGLE,AF_DYNAMIC,Z72_AF_DYNAMIC_M,Z72_AF_DYNAMIC_L,AF_WIDE_S,AF_WIDE_L,
        Z72_AF_C1,Z72_AF_C2,Z72_AF_TRACKING,AF_AUTO
    };
    const struct z72_photo_af_area *small=z72_photo_af_extension(AF_WIDE_S);
    if (selected==AF_WIDE_S && small) wide=automatic=small->read_subject(AF_WIDE_S);
    for (z72_u32 i=0;i<AF_SUBJECTS;++i) {
        z72_u32 w=z72_photo_af_subjects[i].wide,a=z72_photo_af_subjects[i].automatic;
        if (selected==w || selected==a) {
            selected=selected==w ? AF_WIDE_L : AF_AUTO;
            wide=automatic=z72_photo_af_subjects[i].subject;
            break;
        }
    }
    for (z72_u32 id=1;id<=Z72_AF_MAX;++id) p->draft[id]=AF_OFF;
    for (z72_u32 i=0;i<AF_SUBJECTS;++i) {
        if (z72_photo_af_subjects[i].subject==wide) p->draft[AF_WIDE_S]=p->draft[AF_WIDE_L]=i;
        if (z72_photo_af_subjects[i].subject==automatic) p->draft[AF_AUTO]=i;
    }
    for (z72_u32 n=0;n<sizeof(order);++n) {
        z72_u32 id=order[n];
        if (!(available&(1u<<id))) continue;
        if (id==selected) p->area=p->area_count;
        p->areas[p->area_count++]=id;
        if (id!=Z72_AF_C1 && id!=Z72_AF_C2) continue;
        const struct z72_photo_af_area *preset=z72_photo_af_extension(id);
        p->subject_label=preset->subject_label;
        z72_u32 subject=preset->read_subject(id);
        for (z72_u32 i=0;i<AF_SUBJECTS;++i)
            if (z72_photo_af_subjects[i].subject==subject) p->draft[id]=i;
    }
    af_picker_area(p,p->area);
    p->original_area=p->area;
    p->original_subject=p->subjects[p->subject];
}

static void af_picker_choose(struct af_picker *p,z72_u32 row,z72_u32 index)
{
    p->row=row;
    if (!row) {
        af_picker_area(p,index);
        return;
    }
    p->subject=index;
    z72_u32 id=p->areas[p->area];
    if (id==AF_WIDE_S || id==AF_WIDE_L || id==AF_AUTO)
        p->draft[AF_WIDE_S]=p->draft[AF_WIDE_L]=p->draft[AF_AUTO]=p->subjects[index];
    else p->draft[id]=p->subjects[index];
}

static void af_picker_step(struct af_picker *p,z72_u32 row,int right)
{
    z72_u32 index=row ? p->subject : p->area;
    z72_u32 count=row ? p->subject_count : p->area_count;
    if (right) index=index+1<count ? index+1 : 0;
    else index=index ? index-1 : count-1;
    af_picker_choose(p,row,index);
}

static int af_picker_apply(const struct af_picker *p,z72_u32 bank)
{
    z72_u32 id=p->areas[p->area],i=p->subjects[p->subject];
    /* A plain confirmation after an f2 override must not save it as a preset. */
    if (bank==Z72_AF_PHOTO && (id==Z72_AF_C1 || id==Z72_AF_C2) && p->area==p->original_area &&
        i==p->original_subject) return 1;
    if (id==AF_WIDE_L || id==AF_AUTO) id=af_subject_target(id,i);
    return z72_photo_af_select_subject(bank,id,z72_photo_af_subjects[i].subject);
}
#endif
