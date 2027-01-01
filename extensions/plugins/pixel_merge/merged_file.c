/* SPDX-License-Identifier: MIT */
#include "merged_file.h"
#include "metadata_fields.h"
#include "nef_file.h"
#include "pixel_merge.h"
#include "proxy.h"

typedef z72_u32 u32;
enum { MERGED_STRIPS=512, MERGED_JPEG_EXIF=1024, MERGED_JPEG_MARKERS=16 };

struct parser {
    const struct merged_file *file;
    struct merged_scratch *scratch;
    u32 base,limit;             /* TIFF offsets count from base, within limit bytes */
    int failed;                 /* a read error */
};

static int fetch(struct parser *p,u32 offset,unsigned char *data,u32 bytes)
{
    if (offset>p->file->size || bytes>p->file->size-offset || bytes>MERGED_SCRATCH_BYTES) return 0;
    if (p->file->read(p->file->context,offset,data,bytes)) return 1;
    p->failed=1;
    return 0;
}

/* No integer divide instruction on the Cortex-A9. The quotient is below 1<<17. */
static unsigned ratio(unsigned numerator,unsigned denominator)
{
    unsigned quotient=0;
    for (unsigned bit=1u<<16;bit;bit>>=1) {
        unsigned trial=quotient|bit;
        if (trial*denominator<=numerator) quotient=trial;
    }
    return quotient;
}

/* A directory, into ifd. */
static int directory(struct parser *p,u32 offset,unsigned char *ifd)
{
    if (offset<8 || offset>p->limit || p->limit-offset<6) return 0;
    u32 bytes=p->limit-offset;
    if (bytes>MERGED_SCRATCH_BYTES) bytes=MERGED_SCRATCH_BYTES;
    return fetch(p,p->base+offset,ifd,bytes) && nx_u16(ifd)<=(bytes-6)/NX_ENTRY;
}

/* A value of `bytes` bytes of an entry, wherever it is, into the value buffer. */
static const unsigned char *value_of(struct parser *p,const unsigned char *entry,u32 bytes)
{
    unsigned char *out=p->scratch->value;
    if (bytes<=4) {
        for (unsigned i=0;i<4;++i) out[i]=entry[8+i];
        return out;
    }
    u32 at=nx_u32(entry+8);
    if (at<8 || at>p->limit || bytes>p->limit-at || !fetch(p,p->base+at,out,bytes)) return 0;
    return out;
}

/* One SHORT or LONG. */
static int number(unsigned char *ifd,unsigned tag,u32 *out)
{
    const unsigned char *entry=nx_entry(ifd,tag);
    if (nx_match(entry,3,1)) *out=nx_u16(entry+8);
    else if (nx_match(entry,4,1)) *out=nx_u32(entry+8);
    else return 0;
    return 1;
}

static int equals(unsigned char *ifd,unsigned tag,u32 expected)
{
    u32 value;
    return number(ifd,tag,&value) && value==expected;
}

static int three(struct parser *p,unsigned char *ifd,unsigned tag,unsigned value)
{
    const unsigned char *entry=nx_entry(ifd,tag);
    if (!nx_match(entry,3,3)) return 0;
    const unsigned char *data=value_of(p,entry,6);
    return data && nx_u16(data)==value && nx_u16(data+2)==value && nx_u16(data+4)==value;
}

static int dimensions(unsigned char *ifd,struct merge_picture *picture)
{
    u32 width,height;
    if (!number(ifd,0x100,&width) || !number(ifd,0x101,&height) ||
        !((width==NX_IMAGE_WIDTH && height==NX_IMAGE_HEIGHT) ||
          (width==2*NX_IMAGE_WIDTH && height==2*NX_IMAGE_HEIGHT))) return 0;
    picture->width=width;
    picture->height=height;
    return 1;
}

static int orientation(unsigned char *ifd,struct merge_picture *picture)
{
    u32 value;
    if (!number(ifd,0x112,&value) || value<1 || value>8) return 0;
    picture->orientation=value;
    return 1;
}

/* The same selection as the merge applies to the first frame (metadata.h merge_read_tags). */
static void capture_fields(struct parser *p,unsigned char *ifd,struct merge_metadata *metadata,
                           unsigned first,unsigned end)
{
    for (unsigned i=first;i<end;++i) {
        const struct merge_metadata_tag *tag=&merge_metadata_tags[i];
        const unsigned char *entry=nx_entry(ifd,tag->tag);
        if (!entry || nx_u16(entry+2)!=tag->type) continue;
        u32 count=nx_u32(entry+4),size=tag->size,length;
        if (tag->type==2) {
            if (!count) continue;
            if (count<size) size=count;
            length=count<=4 ? count : size;
        } else {
            if (count>8u || count*(tag->type==3 ? 2u : tag->type==4 ? 4u : 8u)!=size) continue;
            length=size;
        }
        const unsigned char *data=value_of(p,entry,length);
        if (!data) continue;
        if (tag->type==2) {
            unsigned used=0;
            while (used<size && data[used]) ++used;
            if (!used || used==size) continue;
            size=used+1;
        } else if ((tag->type==5 || tag->type==10) && !nx_u32(data+4)) continue;
        struct merge_metadata_value *field=&metadata->fields[i];
        for (unsigned n=0;n<size;++n) field->data[n]=data[n];
        field->size=(unsigned char)size;
        ++metadata->count;
    }
}

/* IFD0 is in ifd. Uses ifd for the Exif directory. */
static void capture(struct parser *p,struct merge_metadata *metadata)
{
    unsigned char *ifd=p->scratch->ifd;
    u32 exif=0;
    (void)number(ifd,0x8769,&exif);
    capture_fields(p,ifd,metadata,META_MAKE,META_EXPOSURE);
    if (exif && directory(p,exif,ifd))
        capture_fields(p,ifd,metadata,META_EXPOSURE,META_FIELDS);
}

/* white balance and black level as merge_read_note derives them from the MakerNote. */
static int balance(struct merge_picture *picture,const u32 black[3],const u32 green[3],
                   const u32 value[3])
{
    for (unsigned c=0;c<3;++c) {
        if (black[c]>2048 || !green[c] || green[c]>0x8000u || value[c]>4*green[c] || 8*value[c]<green[c])
            return 0;
        unsigned wb_q10=ratio(value[c]*1024,green[c]);
        unsigned white_q10=ratio(16383u*1024,16383u-black[c]);
        picture->black[c]=black[c];
        picture->gain[c]=(wb_q10*white_q10+512)/1024;
    }
    return 1;
}

/* Which advanced DNG: the Software text adv_dng_meta (advanced.h) writes. */
static unsigned advanced_method(struct parser *p,unsigned char *ifd)
{
    static const char names[][29]={"z7ii-extensions ps_core fast","z7ii-extensions ps_core adap"};
    const unsigned char *entry=nx_entry(ifd,0x131);
    if (!entry || nx_u16(entry+2)!=2 || nx_u32(entry+4)<28) return 0;
    const unsigned char *data=value_of(p,entry,28);
    for (unsigned i=0;data && i<2;++i)
        if (nx_equal(data,(const unsigned char *)names[i],28)) return i ? MERGE_DNG_ADAPTIVE : MERGE_DNG_FAST;
    return 0;
}

static int strips(struct parser *p,unsigned char *ifd,struct merge_picture *picture,u32 stride)
{
    const unsigned char *offsets=nx_entry(ifd,0x111),*counts=nx_entry(ifd,0x117);
    u32 rows;
    if (!offsets || !counts || !number(ifd,0x116,&rows) || !rows || rows>picture->height) return 0;
    u32 total=0;
    for (u32 y=0;y<picture->height;y+=rows) if (++total>MERGED_STRIPS) return 0;
    if (total<2 || !nx_match(offsets,4,total) || !nx_match(counts,4,total)) return 0;
    for (unsigned pass=0;pass<2;++pass) {
        const unsigned char *data=value_of(p,pass ? counts : offsets,4*total);
        if (!data) return 0;
        u32 y=0,first=nx_u32(data);
        if (!pass) picture->data=first;
        for (u32 i=0;i<total;++i,y+=rows) {
            u32 height=picture->height-y<rows ? picture->height-y : rows;
            /* One block of rows: proxy.c addresses any row from the first. */
            if (nx_u32(data+4*i)!=(pass ? height*stride : picture->data+y*stride)) return 0;
        }
    }
    return 1;
}

static int parse_tiff(struct parser *p,unsigned format,struct merge_picture *picture,
                      struct merge_metadata *metadata)
{
    unsigned char *ifd=p->scratch->ifd;
    if (!fetch(p,0,ifd,8) || nx_u32(ifd)!=0x002a4949u) return 0;
    u32 root=nx_u32(ifd+4);
    if (!directory(p,root,ifd) || !orientation(ifd,picture)) return 0;
    if (format==MERGE_NEFX) {
        u32 exif;
        const unsigned char *subs=nx_entry(ifd,0x14a);
        if (!subs || nx_u16(subs+2)!=4 || nx_u32(subs+4)<2 || nx_u32(subs+4)>8 ||
            !number(ifd,0x8769,&exif)) return 0;
        const unsigned char *list=value_of(p,subs,8);
        if (!list) return 0;
        u32 image=nx_u32(list+4);

        /* The white balance and black level are in the copied MakerNote. */
        if (!directory(p,exif,ifd)) return 0;
        const unsigned char *reference=nx_entry(ifd,0x927c);
        if (!reference || nx_u16(reference+2)!=7) return 0;
        u32 note=nx_u32(reference+8),note_bytes=nx_u32(reference+4);
        if (note>p->file->size || note_bytes>p->file->size-note || note_bytes<MERGED_SCRATCH_BYTES ||
            !fetch(p,note,ifd,MERGED_SCRATCH_BYTES) ||
            !nx_equal(ifd,(const unsigned char *)"Nikon\0\2\x11\0\0II*\0\10\0\0",18) ||
            nx_u16(ifd+18)>(MERGED_SCRATCH_BYTES-24)/NX_ENTRY) return 0;
        unsigned char *tags=ifd+18;
        /* 0xe2d: the pixel shift result, which only a merged NEFX has. */
        const unsigned char *black=nx_entry(tags,0x3d),*wb=nx_entry(tags,0x0c);
        if (!nx_entry(tags,0xe2d) || !nx_match(black,3,4) || !nx_match(wb,5,4)) return 0;
        u32 black_at=nx_u32(black+8),wb_at=nx_u32(wb+8);
        if (note_bytes<42 || black_at>note_bytes-18 || wb_at>note_bytes-42 ||
            !fetch(p,note+10+black_at,p->scratch->value,8)) return 0;
        const unsigned char *v=p->scratch->value;
        const u32 blacks[3]={nx_u16(v),(nx_u16(v+2)+nx_u16(v+4))/2,nx_u16(v+6)};
        if (!fetch(p,note+10+wb_at,p->scratch->value,32)) return 0;
        u32 gains[4];
        for (unsigned i=0;i<4;++i) {
            u32 n=nx_u32(v+8*i),d=nx_u32(v+8*i+4);
            if (!n || !d || n>4096 || d>4096 || n*8<d || n>d*8) return 0;
            gains[i]=ratio(n*1024,d);
        }
        const u32 green=(gains[2]+gains[3])/2;
        const u32 greens[3]={green,green,green},values[3]={gains[0],green,gains[1]};
        if (!balance(picture,blacks,greens,values)) return 0;

        if (!directory(p,image,ifd) || !dimensions(ifd,picture) || !three(p,ifd,0x102,14) ||
            !equals(ifd,0x106,2) || !equals(ifd,0x115,3)) return 0;
        const u32 bytes=(picture->width*21u>>2)*picture->height;
        if (!number(ifd,0x111,&picture->data) || !equals(ifd,0x117,bytes) ||
            picture->data<8 || picture->data>p->file->size || bytes>p->file->size-picture->data) return 0;
        /* The capture fields, from IFD0 and its Exif directory. */
        if (!directory(p,root,ifd)) return 0;
        capture(p,metadata);
        picture->format=picture->method=MERGE_NEFX;
        return 1;
    }

    u32 green[3]={0},value[3]={0};
    unsigned method=format;
    if (format==MERGE_DNG) {
        const unsigned char *entry=nx_entry(ifd,50728),*data;
        if (!nx_match(nx_entry(ifd,50706),1,4) || !nx_match(entry,5,3) || !(data=value_of(p,entry,24)))
            return 0;
        /* AsShotNeutral: green multiplier / channel multiplier. */
        for (unsigned c=0;c<3;++c) { green[c]=nx_u32(data+8*c); value[c]=nx_u32(data+8*c+4); }
        method=advanced_method(p,ifd);
        /* With embedded previews (adopt.c) the samples are in the second of three directories. */
        entry=nx_entry(ifd,0x14a);
        if (entry && (!nx_match(entry,4,3) || !(data=value_of(p,entry,12)) || !directory(p,nx_u32(data+4),ifd)))
            return 0;
    }
    if (!dimensions(ifd,picture) || !three(p,ifd,0x102,16) || !equals(ifd,0x103,1) ||
        !equals(ifd,0x115,3) || !equals(ifd,0x11c,1)) return 0;
    const u32 stride=picture->width*6u,bytes=stride*picture->height;
    if (format==MERGE_TIFF) {
        if (!equals(ifd,0x106,2) || !equals(ifd,0x111,MERGED_JPEG_EXIF) ||
            !equals(ifd,0x116,picture->height) || !equals(ifd,0x117,bytes)) return 0;
        picture->data=MERGED_JPEG_EXIF;
        for (unsigned c=0;c<3;++c) { picture->black[c]=0; picture->gain[c]=1024; }
    } else {
        if (!equals(ifd,0x106,34892) || !strips(p,ifd,picture,stride)) return 0;
        const unsigned char *entry=nx_entry(ifd,50714);
        if (!nx_match(entry,3,3)) return 0;
        const unsigned char *data=value_of(p,entry,6);
        if (!data) return 0;
        const u32 black4[3]={nx_u16(data),nx_u16(data+2),nx_u16(data+4)};
        if (!black4[0] && !black4[1] && !black4[2]) {
            /* The advanced DNG: black already subtracted, white balance not applied. */
            for (unsigned c=0;c<3;++c) {
                if (!green[c] || green[c]>0x8000u || value[c]>4*green[c] || 8*value[c]<green[c]) return 0;
                picture->black[c]=0;
                picture->gain[c]=ratio(value[c]*1024u,green[c]);
            }
        } else {
            method=format;
            u32 black[3];
            for (unsigned c=0;c<3;++c) {
                if (black4[c]&3u) return 0;
                black[c]=black4[c]>>2;
            }
            if (!balance(picture,black,green,value)) return 0;
        }
    }
    if (picture->data<8 || picture->data>p->file->size || bytes>p->file->size-picture->data) return 0;
    if (format==MERGE_DNG && !directory(p,root,ifd)) return 0;
    capture(p,metadata);
    picture->format=format;
    picture->method=method;
    return 1;
}

static int parse_jpeg(struct parser *p,struct merge_picture *picture,struct merge_metadata *metadata)
{
    unsigned char *ifd=p->scratch->ifd;
    /* SOI, then the fixed APP1 of merge_jpeg_header. After adopt.c a thumbnail follows it. */
    static const unsigned char start[]={0xff,0xd8,0xff,0xe1,(MERGED_JPEG_EXIF+8)>>8,
                                        (MERGED_JPEG_EXIF+8)&255,'E','x','i','f',0,0};
    if (!fetch(p,0,ifd,12+MERGED_JPEG_EXIF) || !nx_equal(ifd,start,4) || !nx_equal(ifd+6,start+6,6) ||
        nx_u32(ifd+12)!=0x002a4949u || (!nx_equal(ifd+4,start+4,2) &&
        !nx_equal(ifd+12+MERGED_PHOTO_MARK,(const unsigned char *)merged_photo_mark,MERGED_PHOTO_BYTES)))
        return 0;
    const u32 root=nx_u32(ifd+16),segment=(u32)ifd[4]<<8|ifd[5];
    p->base=12;
    p->limit=MERGED_JPEG_EXIF;
    if (!directory(p,root,ifd) || !orientation(ifd,picture))
        return 0;
    capture(p,metadata);

    u32 at=4+segment,width=0,height=0;
    for (unsigned n=0;;++n) {
        if (n>=MERGED_JPEG_MARKERS || !fetch(p,at,ifd,4) || ifd[0]!=0xff) return 0;
        const unsigned marker=ifd[1],bytes=(unsigned)ifd[2]<<8|ifd[3];
        if (bytes<2) return 0;
        if (marker==0xda) break;
        if (marker==0xc0) {
            if (bytes!=17 || !fetch(p,at+4,ifd,15) || ifd[0]!=8) return 0;
            height=(unsigned)ifd[1]<<8|ifd[2];
            width=(unsigned)ifd[3]<<8|ifd[4];
        }
        at+=2+bytes;
    }
    if (!((width==NX_IMAGE_WIDTH && height==NX_IMAGE_HEIGHT) ||
          (width==2*NX_IMAGE_WIDTH && height==2*NX_IMAGE_HEIGHT))) return 0;
    /* A finished file ends with EOI, or with EOI and the 16 bytes of merge_make_unique. */
    const u32 size=p->file->size;
    if (size<at+32 || !fetch(p,size-18,ifd,18) ||
        !((ifd[16]==0xff && ifd[17]==0xd9) || (ifd[0]==0xff && ifd[1]==0xd9))) return 0;
    picture->format=picture->method=MERGE_JPEG;
    picture->width=width;
    picture->height=height;
    picture->data=0;
    for (unsigned c=0;c<3;++c) { picture->black[c]=0; picture->gain[c]=1024; }
    return 1;
}

int merged_file_parse(const struct merged_file *file,const char *path,struct merge_picture *picture,
                      struct merge_metadata *metadata,struct merged_scratch *scratch)
{
    struct parser p={file,scratch,0,file->size,0};
    metadata->count=0;
    metadata->iso_info[0]=metadata->wb_name[0]=metadata->focus_mode[0]=0;
    for (unsigned i=0;i<META_FIELDS;++i) metadata->fields[i].size=0;
    const char *extension=path;
    while (*extension && *extension!='.') ++extension;
    int ok=0;
    if (*extension) {
        const char first=extension[1];
        if (first=='J') ok=parse_jpeg(&p,picture,metadata);
        else ok=parse_tiff(&p,first=='T' ? MERGE_TIFF : first=='N' ? MERGE_NEFX : MERGE_DNG,
                           picture,metadata);
    }
    if (ok && !p.failed) merge_complete_iso(metadata);
    return p.failed ? -1 : ok;
}
