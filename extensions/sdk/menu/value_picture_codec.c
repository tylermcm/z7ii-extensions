/* SPDX-License-Identifier: MIT */
#include "value_picture_codec.h"

/* Inflate after RFC 1951, PNG after the PNG specification (8-bit grayscale,
 * no interlace). Only what Nikon's value pictures use; the caller checks the
 * decoded pixels against a known hash, so a picture that decodes to anything
 * unexpected is never used. Not reentrant: start-up use only. */

typedef unsigned int u32;
enum { W=Z72_PICTURE_WIDTH, H=Z72_PICTURE_HEIGHT, STRIDE=W+1, RAW=Z72_PICTURE_RAW };

struct stream { const unsigned char *p,*end; u32 bits,count; int bad; };
struct tree { unsigned short counts[16],symbols[288]; };

static u32 bit(struct stream *s)
{
    if (!s->count) {
        if (s->p==s->end) { s->bad=1; return 0; }
        s->bits=*s->p++;
        s->count=8;
    }
    u32 b=s->bits&1u;
    s->bits>>=1;
    --s->count;
    return b;
}

static u32 bits(struct stream *s,u32 n)
{
    u32 value=0;
    for (u32 i=0;i<n;++i) value|=bit(s)<<i;
    return value;
}

static void build(struct tree *t,const unsigned char *lengths,u32 n)
{
    unsigned short offsets[16];
    for (u32 i=0;i<16;++i) t->counts[i]=0;
    for (u32 i=0;i<n;++i) t->counts[lengths[i]]++;
    t->counts[0]=0;
    offsets[1]=0;
    for (u32 i=1;i<15;++i) offsets[i+1]=(unsigned short)(offsets[i]+t->counts[i]);
    for (u32 i=0;i<n;++i) if (lengths[i]) t->symbols[offsets[lengths[i]]++]=(unsigned short)i;
}

static int symbol(struct stream *s,const struct tree *t)
{
    int code=0,first=0,index=0;
    for (u32 length=1;length<16;++length) {
        code|=(int)bit(s);
        int count=t->counts[length];
        if (code-first<count) return s->bad ? -1 : t->symbols[index+code-first];
        index+=count;
        first=(first+count)<<1;
        code<<=1;
    }
    return -1;
}

static const unsigned short length_base[29]={
    3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
};
static const unsigned short distance_base[30]={
    1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,
    4097,6145,8193,12289,16385,24577
};
static struct tree literal_tree,distance_tree;

static int block(struct stream *s,unsigned char *out,u32 *pos,u32 cap)
{
    for (;;) {
        int sym=symbol(s,&literal_tree);
        if (sym<0) return 0;
        if (sym<256) {
            if (*pos>=cap) return 0;
            out[(*pos)++]=(unsigned char)sym;
            continue;
        }
        if (sym==256) return 1;
        sym-=257;
        if (sym>=29) return 0;
        u32 length=length_base[sym]+bits(s,sym<8 || sym==28 ? 0u : (u32)(sym-4)/4u);
        int d=symbol(s,&distance_tree);
        if (d<0 || d>=30) return 0;
        u32 distance=distance_base[d]+bits(s,d<4 ? 0u : (u32)(d-2)/2u);
        if (s->bad || distance>*pos || length>cap-*pos) return 0;
        for (u32 i=0;i<length;++i,++*pos) out[*pos]=out[*pos-distance];
    }
}

static void fixed_trees(void)
{
    unsigned char lengths[288];
    for (u32 i=0;i<288;++i) lengths[i]=i<144 ? 8 : i<256 ? 9 : i<280 ? 7 : 8;
    build(&literal_tree,lengths,288);
    for (u32 i=0;i<30;++i) lengths[i]=5;
    build(&distance_tree,lengths,30);
}

static int dynamic_trees(struct stream *s)
{
    static const unsigned char order[19]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    unsigned char lengths[288+32];
    u32 literals=bits(s,5)+257,distances=bits(s,5)+1,codes=bits(s,4)+4;
    if (literals>286 || distances>30) return 0;
    for (u32 i=0;i<19;++i) lengths[i]=0;
    for (u32 i=0;i<codes;++i) lengths[order[i]]=(unsigned char)bits(s,3);
    build(&literal_tree,lengths,19);
    for (u32 n=0;n<literals+distances;) {
        int sym=symbol(s,&literal_tree);
        u32 repeat,value=0;
        if (sym<0) return 0;
        if (sym<16) { lengths[n++]=(unsigned char)sym; continue; }
        if (sym==16) {
            if (!n) return 0;
            value=lengths[n-1];
            repeat=3+bits(s,2);
        } else repeat=sym==17 ? 3+bits(s,3) : 11+bits(s,7);
        if (repeat>literals+distances-n) return 0;
        while (repeat--) lengths[n++]=(unsigned char)value;
    }
    if (s->bad || !lengths[256]) return 0;
    build(&literal_tree,lengths,literals);
    build(&distance_tree,lengths+literals,distances);
    return 1;
}

/* zlib stream to exactly cap bytes. */
static int inflate(const unsigned char *in,u32 bytes,unsigned char *out,u32 cap)
{
    if (bytes<2 || (in[0]&15u)!=8u || ((u32)in[0]<<8|in[1])%31u || (in[1]&0x20u)) return 0;
    struct stream s={in+2,in+bytes,0,0,0};
    u32 pos=0,last;
    do {
        last=bit(&s);
        u32 type=bits(&s,2);
        if (type==0) {
            s.count=0;
            if (s.end-s.p<4) return 0;
            u32 length=s.p[0]|(u32)s.p[1]<<8,inverse=s.p[2]|(u32)s.p[3]<<8;
            s.p+=4;
            if ((length^0xffffu)!=inverse || length>(u32)(s.end-s.p) || length>cap-pos) return 0;
            for (u32 i=0;i<length;++i) out[pos++]=*s.p++;
        } else if (type==1) {
            fixed_trees();
            if (!block(&s,out,&pos,cap)) return 0;
        } else if (type==2) {
            if (!dynamic_trees(&s) || !block(&s,out,&pos,cap)) return 0;
        } else return 0;
        if (s.bad) return 0;
    } while (!last);
    return pos==cap;
}

static u32 be32(const unsigned char *p) { return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3]; }

static int is_type(const unsigned char *p,const char *type)
{
    return p[0]==(unsigned char)type[0] && p[1]==(unsigned char)type[1] &&
           p[2]==(unsigned char)type[2] && p[3]==(unsigned char)type[3];
}

static const unsigned char signature[8]={0x89,'P','N','G','\r','\n',0x1a,'\n'};

int z72_picture_decode(const unsigned char *png,unsigned int bytes,unsigned char *pixels,unsigned char *scratch)
{
    const unsigned char *idat=0;
    u32 idat_bytes=0,pos=8;
    int header=0;
    if (bytes<8) return 0;
    for (u32 i=0;i<8;++i) if (png[i]!=signature[i]) return 0;
    while (pos+12<=bytes) {
        u32 length=be32(png+pos);
        const unsigned char *type=png+pos+4,*body=png+pos+8;
        if (length>bytes-pos-12) return 0;
        if (is_type(type,"IHDR")) {
            if (length!=13 || be32(body)!=W || be32(body+4)!=H ||
                body[8]!=8 || body[9]!=0 || body[10] || body[11] || body[12]) return 0;
            header=1;
        } else if (is_type(type,"IDAT")) {
            if (idat) return 0;
            idat=body;
            idat_bytes=length;
        } else if (is_type(type,"IEND")) break;
        pos+=12+length;
    }
    if (!header || !idat || !inflate(idat,idat_bytes,scratch,RAW)) return 0;
    for (u32 y=0;y<H;++y) {
        const unsigned char *in=scratch+y*STRIDE+1;
        const unsigned char *up=y ? pixels+(y-1)*W : 0;
        unsigned char *row=pixels+y*W;
        u32 filter=scratch[y*STRIDE];
        if (filter>4) return 0;
        for (u32 x=0;x<W;++x) {
            u32 a=x ? row[x-1] : 0,b=up ? up[x] : 0,c=x && up ? up[x-1] : 0,v=in[x];
            if (filter==1) v+=a;
            else if (filter==2) v+=b;
            else if (filter==3) v+=(a+b)/2;
            else if (filter==4) {
                int p=(int)(a+b)-(int)c,pa=p-(int)a,pb=p-(int)b,pc=p-(int)c;
                if (pa<0) pa=-pa;
                if (pb<0) pb=-pb;
                if (pc<0) pc=-pc;
                v+=pa<=pb && pa<=pc ? a : pb<=pc ? b : c;
            }
            row[x]=(unsigned char)v;
        }
    }
    return 1;
}

unsigned int z72_picture_hash(const unsigned char *pixels)
{
    u32 h=0x811c9dc5u;
    for (u32 i=0;i<Z72_PICTURE_PIXELS;++i) h=(h^pixels[i])*0x01000193u;
    return h;
}

int z72_picture_place(unsigned char *canvas,const unsigned char *source,const struct z72_picture_piece *piece)
{
    if ((u32)piece->x0+piece->width>W || (u32)piece->dx+piece->width>W) return 0;
    for (u32 y=0;y<H;++y)
        for (u32 i=0;i<piece->width;++i) {
            unsigned char v=source[y*W+piece->x0+i],*to=canvas+y*W+piece->dx+i;
            if (v>*to) *to=v;
        }
    return 1;
}

static u32 crc_add(u32 crc,const unsigned char *p,u32 n)
{
    while (n--) {
        crc^=*p++;
        for (u32 k=0;k<8;++k) crc=(crc>>1)^(0xedb88320u&(0u-(crc&1u)));
    }
    return crc;
}

static unsigned char *put32(unsigned char *p,u32 v)
{
    p[0]=(unsigned char)(v>>24); p[1]=(unsigned char)(v>>16); p[2]=(unsigned char)(v>>8); p[3]=(unsigned char)v;
    return p+4;
}

static unsigned char *chunk_end(unsigned char *start,unsigned char *end)
{
    /* start points at the chunk type; the CRC covers type and body. */
    return put32(end,~crc_add(0xffffffffu,start,(u32)(end-start)));
}

void z72_picture_encode(const unsigned char *pixels,unsigned char *png)
{
    unsigned char *p=png;
    for (u32 i=0;i<8;++i) *p++=signature[i];
    p=put32(p,13);
    unsigned char *type=p;
    *p++='I'; *p++='H'; *p++='D'; *p++='R';
    p=put32(p,W);
    p=put32(p,H);
    *p++=8; *p++=0; *p++=0; *p++=0; *p++=0;
    p=chunk_end(type,p);
    p=put32(p,2+5+RAW+4);
    type=p;
    *p++='I'; *p++='D'; *p++='A'; *p++='T';
    *p++=0x78; *p++=0x01;          /* zlib, no dictionary */
    *p++=0x01;                     /* final stored block */
    const u32 inverse=~(u32)RAW;
    *p++=(unsigned char)RAW; *p++=(unsigned char)(RAW>>8);
    *p++=(unsigned char)inverse; *p++=(unsigned char)(inverse>>8);
    u32 a=1,b=0;
    for (u32 y=0;y<H;++y)
        for (u32 x=0;x<=W;++x) {
            unsigned char v=x ? pixels[y*W+x-1] : 0; /* filter type 0 */
            *p++=v;
            a=(a+v)%65521u;
            b=(b+a)%65521u;
        }
    p=put32(p,b<<16|a);
    p=chunk_end(type,p);
    p=put32(p,0);
    type=p;
    *p++='I'; *p++='E'; *p++='N'; *p++='D';
    chunk_end(type,p);
}
