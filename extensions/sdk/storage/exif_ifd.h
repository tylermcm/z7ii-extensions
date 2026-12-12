/* SPDX-License-Identifier: MIT */
/* Shared from pixel_merge/metadata.h; little-endian TIFF/Exif IFD construction. */
#ifndef Z72_EXIF_IFD_H
#define Z72_EXIF_IFD_H
static void z72_exif_put(unsigned char *p,unsigned value,unsigned count)
{ for (unsigned i=0;i<count;++i) p[i]=(unsigned char)(value>>(8*i)); }
struct merge_tiff_ifd {
    unsigned char *header;
    unsigned start,next;
    unsigned *values;
};

static void merge_tiff_tag(struct merge_tiff_ifd *ifd,unsigned tag,unsigned type,
                           unsigned count,unsigned value)
{
    unsigned char *entry=ifd->header+ifd->next;
    z72_exif_put(entry,tag,2);
    z72_exif_put(entry+2,type,2);
    z72_exif_put(entry+4,count,4);
    z72_exif_put(entry+8,value,4);
    ifd->next+=12;
}

static unsigned merge_tiff_data(struct merge_tiff_ifd *ifd,const unsigned char *data,unsigned size)
{
    unsigned at=*ifd->values;
    for (unsigned i=0;i<size;++i) ifd->header[at+i]=data[i];
    *ifd->values=at+((size+1u)&~1u);
    return at;
}

static void merge_tiff_finish(const struct merge_tiff_ifd *ifd)
{
    z72_exif_put(ifd->header+ifd->start,(ifd->next-ifd->start-2)/12,2);
}

#endif
