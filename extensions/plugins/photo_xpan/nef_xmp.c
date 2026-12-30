/* SPDX-License-Identifier: MIT */
#include "inline_call.h"
#include "xpan.h"

typedef z72_u32 u32;
typedef unsigned char u8;
#define CALL(a,result,...) ((result (*)(__VA_ARGS__))(a))

enum { XMP_BYTES=0x8000, XMP_PREFIX=0x2000, PHOTO_PEER_EVENT=0x42070001u };
static enum z72_inline_result writer_hook;

static int equal(const u8 *data,const char *text,u32 length)
{
    for (u32 i=0;i<length;++i)
        if (data[i]!=(u8)text[i]) return 0;
    return 1;
}

static u32 find_text(const u8 *part,u32 begin,u32 end,const char *text,u32 length)
{
    if (begin<=end && length<=end-begin) {
        for (u32 at=begin;at<=end-length;++at)
            if (equal(part+at,text,length)) return at;
    }
    return end;
}

static int space(u8 value)
{
    return value==' ' || value=='\r' || value=='\n' || value=='\t';
}

static __attribute__((target("hwdiv"))) void fraction(u8 *text,u32 coord,u32 extent)
{
    text[0]=(u8)('0'+coord/extent);
    text[1]='.';
    u32 remain=coord%extent;
    for (u32 i=2;i<8;++i) {
        remain*=10u;
        text[i]=(u8)('0'+remain/extent);
        remain%=extent;
    }
}

/* Retain the packet capacity and its end processing instruction. Move only
 * the RDF and xmpmeta closing tags into the stock whitespace reserve. */
static int add_crop(u8 *part,u32 bytes,u32 area,const struct z72_crop_source *source,u32 *first,u32 *last)
{
    static const char packet[]="<?xpacket begin=";
    static const char raw_settings[]="http://ns.adobe.com/camera-raw-settings/1.0/";
    static const char rdf_end[]="</rdf:RDF>";
    static const char xmp_end[]="</x:xmpmeta>";
    static const char crop[]=
        "<rdf:Description rdf:about=\"\" xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\""
        " crs:HasSettings=\"True\" crs:HasCrop=\"True\" crs:CropAngle=\"0\" crs:CropConstrainToWarp=\"0\""
        " crs:CropLeft=\"????????\" crs:CropTop=\"????????\" crs:CropRight=\"????????\" crs:CropBottom=\"????????\"/>\n";
    const u32 width=source->width,height=source->height,length=sizeof(crop)-1;
    struct z72_aspect_crop window;
    if (bytes<sizeof(packet)-1 || !equal(part,packet,sizeof(packet)-1) ||
        !z72_aspect_crop(area,width,height,&window) || (!window.left && !window.top)) return 0;
    const u32 at=find_text(part,0,bytes,rdf_end,sizeof(rdf_end)-1);
    if (at==bytes || find_text(part,0,at,raw_settings,sizeof(raw_settings)-1)!=at) return 0;
    u32 end=at+sizeof(rdf_end)-1;
    while (end<bytes && space(part[end])) ++end;
    if (end>bytes-(sizeof(xmp_end)-1) || !equal(part+end,xmp_end,sizeof(xmp_end)-1)) return 0;
    end+=sizeof(xmp_end)-1;
    if (length>bytes-end) return 0;
    for (u32 i=0;i<length;++i)
        if (!space(part[end+i])) return 0;

    for (u32 i=end;i>at;--i) part[i-1+length]=part[i-1];
    const u32 edges[]={window.left,window.top,window.left+window.width,window.top+window.height};
    const u32 extents[]={width,height,width,height};
    for (u32 i=0,n=0;i<length;) {
        if (crop[i]=='?') {
            fraction(part+at+i,edges[n],extents[n]);
            i+=8;
            ++n;
        } else {
            part[at+i]=(u8)crop[i];
            ++i;
        }
    }
    *first=at;
    *last=end+length;
    return 1;
}

static u32 write_nef_xmp(u32 kind,u32 source,const u8 *settings,u32 bytes,u8 *packet)
{
    const u32 area=z72_xpan_capture_area(),pointer=(u32)packet,context=(u32)settings;
    u32 written=CALL(0x104f6f2du,u32,u32,u32,const u8 *,u32,u8 *)(kind,source,settings,bytes,packet);
    if (!area || (kind!=1 && kind!=2) || bytes!=XMP_BYTES || written!=bytes ||
        pointer<0xb0000000u || pointer>0xc0000000u-bytes ||
        context<0xb0000000u || context>0xc0000000u-0x223u || settings[0x222]) return written;
    const struct z72_crop_source *image=z72_crop_image_area(settings[0x200]);
    u32 first,last;
    if (image) add_crop(packet,XMP_PREFIX,area,image,&first,&last);
    return written;
}

int z72_xpan_nef_xmp_ready(void)
{
    /* Only the IFD0 tag 700 callback reaches this callsite. JPEG APP1 XMP
     * uses its own call and keeps the stock XML. */
    static const struct z72_inline_site site={
        .site=0x104f70a0u,.original=0xff44f7ffu,.continuation=0x0c2180b4u,.island=0x100ffd48u
    };
    if (writer_hook==Z72_INLINE_BUSY)
        writer_hook=z72_inline_call_install(&site,(u32)write_nef_xmp);
    return writer_hook==Z72_INLINE_READY;
}

struct peer_header {
    u32 address,size,loaded,offset,big;
    _Alignas(8) u8 cache[64];
};

static int peer_range(u32 address,u32 size)
{
    return !(address&7u) && address>=0xc0000000u && address<0xd0000000u && size<=0xd0000000u-address;
}

static int peer_read(void *destination,u32 source,u32 size)
{
    return CALL(0x105bf529u,u32,void *,u32,u32)(destination,source,size)!=0;
}

static const u8 *peer_bytes(struct peer_header *h,u32 at,u32 count)
{
    if (at>h->size || count>h->size-at) return 0;
    if (at>=h->offset && at+count<=h->offset+h->loaded) return h->cache+at-h->offset;
    const u32 offset=at&~7u,remaining=(h->size-offset)&~7u;
    const u32 length=remaining<sizeof(h->cache) ? remaining : sizeof(h->cache);
    h->loaded=0;
    if (at-offset+count>length || !peer_read(h->cache,h->address+offset,length)) return 0;
    h->offset=offset;
    h->loaded=length;
    return h->cache+at-offset;
}

static u32 tiff_uint(const u8 *data,u32 length,u32 big)
{
    u32 number=0;
    for (u32 n=0;n<length;++n) number=(number<<8)|data[big ? n : length-1-n];
    return number;
}

static const u8 *tiff_tag(struct peer_header *h,u32 ifd,u32 tag)
{
    const u8 *entry=peer_bytes(h,ifd,2);
    if (!entry) return 0;
    const u32 entries=tiff_uint(entry,2,h->big),first=ifd+2;
    if (entries>64 || entries>(h->size-first)/12u) return 0;
    for (u32 e=0;e<entries;++e) {
        entry=peer_bytes(h,first+12u*e,12);
        if (!entry || tiff_uint(entry,2,h->big)==tag) return entry;
    }
    return 0;
}

static u32 tiff_scalar(struct peer_header *h,u32 ifd,u32 tag)
{
    const u8 *entry=tiff_tag(h,ifd,tag);
    if (!entry || tiff_uint(entry+4,4,h->big)!=1u) return 0;
    const u32 type=tiff_uint(entry+2,2,h->big);
    return type==3 || type==4 ? tiff_uint(entry+8,type==3 ? 2 : 4,h->big) : 0;
}

/* RAW frames carry a small margin around the image, 32 x 16 pixels in FX and
 * 16:9. No two supported image areas are close enough to share this range. */
static const struct z72_crop_source *raw_source(u32 width,u32 height)
{
    enum { MAX_MARGIN=64 };
    for (u32 i=0;i<Z72_SOURCE_COUNT;++i) {
        const struct z72_crop_source *source=&z72_crop_sources[i];
        if (width>=source->width && width-source->width<=MAX_MARGIN &&
            height>=source->height && height-source->height<=MAX_MARGIN) return source;
    }
    return 0;
}

static const struct z72_crop_source *peer_source(struct peer_header *h,u32 ifd)
{
    const u8 *entry=tiff_tag(h,ifd,0x14a);
    if (!entry || tiff_uint(entry+2,2,h->big)!=4u) return 0;
    const u32 count=tiff_uint(entry+4,4,h->big),table=tiff_uint(entry+8,4,h->big);
    if (!count || count>8 || (count>1 && (table>h->size || 4u*count>h->size-table))) return 0;
    for (u32 n=0;n<count;++n) {
        entry=count==1 ? 0 : peer_bytes(h,table+4*n,4);
        if (count!=1 && !entry) return 0;
        const u32 child=count==1 ? table : tiff_uint(entry,4,h->big);
        if (tiff_scalar(h,child,0x106)!=32803u) continue;
        const struct z72_crop_source *source=raw_source(tiff_scalar(h,child,0x100),tiff_scalar(h,child,0x101));
        if (source) return source;
    }
    return 0;
}

static _Alignas(8) u8 peer_xmp[XMP_PREFIX+8];
static u32 peer_busy;

void z72_xpan_nef_xmp_peer(u32 event,u32 packet)
{
    if (event!=PHOTO_PEER_EVENT || packet<0xb0000000u || packet>0xbffffff0u || (packet&3u)) return;
    const u32 area=z72_xpan_capture_area();
    const u32 *request=(const u32 *)packet;
    const u8 *params=(const u8 *)packet+8;
    const u32 wire=request[3];
    if (!area || request[0]!=3u || (request[1]&0xffff00ffu)!=0x00080005u ||
        params[0] || params[1]!=1u || !peer_range(wire,0x168u)) return;
    _Alignas(8) u32 file[(0x168u-0x120u)/4u];
    if (!peer_read(file,wire+0x120u,sizeof(file)) || file[(0x164u-0x120u)/4u]!=1u) return;
    const u32 address=file[0],capacity=file[1],size=file[2];
    if (size<8 || size>capacity || !peer_range(address,capacity)) return;
    struct peer_header header={.address=address,.size=size};
    const u8 *entry=peer_bytes(&header,0,8);
    if (!entry || entry[0]!=entry[1] || (entry[0]!='I' && entry[0]!='M')) return;
    header.big=entry[0]=='M';
    if (tiff_uint(entry+2,2,header.big)!=42) return;
    const u32 ifd=tiff_uint(entry+4,4,header.big);
    const struct z72_crop_source *source=peer_source(&header,ifd);
    if (!source) return;
    entry=tiff_tag(&header,ifd,700);
    if (!entry || tiff_uint(entry+2,2,header.big)!=1 ||
        tiff_uint(entry+4,4,header.big)!=XMP_BYTES) return;
    const u32 position=tiff_uint(entry+8,4,header.big);
    if (position<8 || position>size || XMP_BYTES>size-position) return;
    const u32 aligned=position&~7u,lead=position-aligned;
    if (__atomic_exchange_n(&peer_busy,1,__ATOMIC_ACQUIRE)) return;
    if (peer_read(peer_xmp,address+aligned,sizeof(peer_xmp))) {
        u32 first,last;
        if (add_crop(peer_xmp+lead,XMP_PREFIX,area,source,&first,&last)) {
            first=(first+lead)&~7u;
            last=(last+lead+7u)&~7u;
            if (CALL(0x105bf507u,u32,u32,const void *,u32)(address+aligned+first,peer_xmp+first,last-first))
                __asm__ volatile("dsb sy" ::: "memory");
        }
    }
    __atomic_store_n(&peer_busy,0,__ATOMIC_RELEASE);
}
