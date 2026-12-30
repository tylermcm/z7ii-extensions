/* SPDX-License-Identifier: MIT */
#ifndef Z72_PHOTO_AF_BADGE_H
#define Z72_PHOTO_AF_BADGE_H

#include "photo_af.h"

/* All C 1.70 LCD and EVF AF controls reserve 50 x 36 for the outline.
 * Keep both indicators inside it, including their one-pixel shadow. */
enum { BADGE_S=1,BADGE_L,BADGE_C1,BADGE_C2,BADGE_AUTO,
       BADGE_W=48,BADGE_H=32 };

static z72_u32 af_badge_selection(z72_u32 bank,z72_u32 target)
{
    if (!z72_af_available(bank)) return 0;
    z72_u32 area,subject;
    if (target==Z72_AF_WIDE_S || target==Z72_AF_C1 || target==Z72_AF_C2) {
        const struct z72_photo_af_area *preset=z72_photo_af_extension(target);
        if (!preset || !preset->read_subject) return 0;
        area=target==Z72_AF_WIDE_S ? BADGE_S : target==Z72_AF_C1 ? BADGE_C1 : BADGE_C2;
        subject=preset->read_subject(target);
    } else if (target) {
        /* An extension's Nikon backing property can say People for birds,
         * vehicles, etc. Resolve the actual registered detector instead. */
        for (unsigned i=0;i<Z72_AF_SUBJECT_COUNT;++i) {
            const struct z72_photo_af_subject *entry=&z72_photo_af_subjects[i];
            if (entry->wide==target) return (BADGE_L<<8)|entry->subject;
            if (entry->automatic==target) return (BADGE_AUTO<<8)|entry->subject;
        }
        return 0;
    } else {
        z72_u32 native=z72_af_area(bank);
        if (native==3u) return BADGE_S<<8; /* Stock Wide S has no detector. */
        if (native!=Z72_SUBJECT_AF_WIDE && native!=Z72_SUBJECT_AF_AUTO) return 0;
        area=native==Z72_SUBJECT_AF_WIDE ? BADGE_L : BADGE_AUTO;
        subject=z72_af_subject(bank,native);
        if (subject>2u) return 0;
    }
    return subject<Z72_AF_SUBJECT_COUNT ? (area<<8)|subject : 0;
}

static void af_badge_pixels(z72_u32 *pixels,z72_u32 badge)
{
    static const unsigned char letters[][7]={
        [BADGE_S]   ={0x3e,0x60,0x60,0x3c,0x06,0x06,0x7c},
        [BADGE_L]   ={0x60,0x60,0x60,0x60,0x60,0x60,0x7e},
        [BADGE_C1]  ={0x72,0x86,0x82,0x82,0x82,0x82,0x77},
        [BADGE_C2]  ={0x66,0x89,0x81,0x82,0x84,0x88,0x6f},
        [BADGE_AUTO]={0x18,0x3c,0x66,0x66,0x7e,0x66,0x66}
    };
    const unsigned char *label=letters[badge>>8];
    const z72_u32 *mask=z72_photo_af_subject_mask(badge&255u);
    for (unsigned i=0;i<BADGE_H*BADGE_W;++i) pixels[i]=0;
    for (unsigned y=0;y<30;++y) {
        z72_u32 *row=pixels+(y+1)*BADGE_W+1;
        unsigned edge=y<15 ? y : 29-y;
        for (unsigned x=0;x<20;++x) {
            unsigned side=x<10 ? x : 19-x;
            if ((side<2 && edge<6) || (edge<2 && side<6) ||
                (edge>=8 && side>=2 && (label[(y-8)/2]&(128u>>((x-2)/2)))))
                row[x]=0xffffffffu;
        }
    }
    if (mask) {
        /* Sample the same two-bit silhouettes used by the i menu. */
        for (unsigned y=0;y<24;++y) for (unsigned x=0;x<24;++x) {
            unsigned i=((2*y+1)*16/24)*32+(2*x+1)*16/24;
            unsigned alpha=(mask[i/16]>>(2*(i%16)))&3u;
            if (alpha) pixels[(y+4)*BADGE_W+23+x]=0xff000000u|alpha*0x555555u;
        }
    } else {
        static const unsigned short off[]={0x777,0x544,0x566,0x544,0x744};
        for (unsigned y=0;y<10;++y) for (unsigned x=0;x<22;++x)
            if (off[y/2]&(0x400u>>(x/2))) pixels[(y+11)*BADGE_W+24+x]=0xffffffffu;
    }
    for (unsigned y=1;y<BADGE_H-1;++y) for (unsigned x=1;x<BADGE_W-1;++x) {
        z72_u32 *p=pixels+y*BADGE_W+x;
        if (!(*p&0xffffffu)) continue;
        for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx)
            if (!p[dy*BADGE_W+dx]) p[dy*BADGE_W+dx]=0xff000000u;
    }
}
#endif
