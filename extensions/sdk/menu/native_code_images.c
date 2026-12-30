/* SPDX-License-Identifier: MIT. Independent bounded PNG mask compositor.
 * Decode the owner's C 1.70 resources at runtime; never embed vendor pixels.
 * Missing a15+ and d15+ use the stock letter and stock f10..f20 digit images.
 * These are composed Nikon masks, not newly drawn font approximations. */
#include "native_code_images.h"
#include "menu_placement.h"
#include "feature_labels.h"
typedef z72_u32 u32;
typedef unsigned char u8;
struct bits { const u8 *p,*end; u32 value,count; int bad; };
struct tree { u32 count[16],symbols[288]; };
static u32 take(struct bits *b,u32 n)
{
    while (b->count<n) {
        if (b->p==b->end) { b->bad=1; return 0; }
        b->value|=(u32)*b->p++<<b->count; b->count+=8;
    }
    u32 v=b->value&((1u<<n)-1); b->value>>=n; b->count-=n; return v;
}
static int tree(struct tree *t,const u8 *length,u32 n)
{
    u32 offset[16]={0}; int left=1;
    for (u32 i=0;i<16;++i) t->count[i]=0;
    for (u32 i=0;i<n;++i) { if (length[i]>15) return 0; ++t->count[length[i]]; }
    for (u32 i=1;i<16;++i) {
        left=2*left-(int)t->count[i]; if (left<0) return 0;
        if (i<15) offset[i+1]=offset[i]+t->count[i];
    }
    for (u32 i=0;i<n;++i) if (length[i]) t->symbols[offset[length[i]]++]=i;
    return t->count[0]!=n;
}
static u32 symbol(struct bits *b,const struct tree *t)
{
    u32 code=0,first=0,index=0;
    for (u32 len=1;len<=15;++len) {
        code|=take(b,1);
        if (code>=first && code-first<t->count[len]) return t->symbols[index+code-first];
        index+=t->count[len]; first=(first+t->count[len])<<1; code<<=1;
    }
    b->bad=1; return 0;
}
static int inflate(const u8 *in,u32 bytes,u8 out[1332])
{
    static const u32 lb[]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const u8 le[]={0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const u32 db[]={1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const u8 de[]={0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    static const u8 order[]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    if (bytes<6 || (in[0]&15)!=8 || ((in[0]<<8)+in[1])%31 || (in[1]&32)) return 0;
    struct bits b={in+2,in+bytes-4,0,0,0};
    u32 pos=0,last=0;
    while (!last && !b.bad) {
        last=take(&b,1); u32 kind=take(&b,2);
        if (!kind) {
            b.value=0; b.count=0;
            u32 n=take(&b,16),inverse=take(&b,16);
            if ((n^inverse)!=65535 || n>1332-pos) return 0;
            while (n--) out[pos++]=(u8)take(&b,8);
            continue;
        }
        if (kind==3) return 0;
        static struct tree lit,dist;
        static u8 lengths[320];
        for (u32 i=0;i<320;++i) lengths[i]=0;
        u32 nl=288,nd=32;
        if (kind==1) {
            for (u32 i=0;i<288;++i) lengths[i]=i<144 ? 8 : i<256 ? 9 : i<280 ? 7 : 8;
            for (u32 i=288;i<320;++i) lengths[i]=5;
        } else {
            nl=257+take(&b,5); nd=1+take(&b,5); u32 nc=4+take(&b,4);
            if (nl>286 || nd>32) return 0;
            u8 cl[19]={0}; static struct tree codes;
            for (u32 i=0;i<nc;++i) cl[order[i]]=(u8)take(&b,3);
            if (!tree(&codes,cl,19)) return 0;
            for (u32 i=0;i<nl+nd;) {
                u32 s=symbol(&b,&codes),repeat=1,v=s;
                if (b.bad) return 0;
                if (s>=16) {
                    if (s==16) { if (!i) return 0; v=lengths[i-1]; repeat=3+take(&b,2); }
                    else { v=0; repeat=s==17 ? 3+take(&b,3) : 11+take(&b,7); }
                }
                if (repeat>nl+nd-i) return 0;
                while (repeat--) lengths[i++]=(u8)v;
            }
        }
        if (!lengths[256] || !tree(&lit,lengths,nl) || !tree(&dist,lengths+nl,nd)) return 0;
        for (;;) {
            u32 s=symbol(&b,&lit);
            if (b.bad) return 0;
            if (s==256) break;
            if (s<256) { if (pos==1332) return 0; out[pos++]=(u8)s; continue; }
            if (s>285) return 0;
            u32 n=lb[s-257]+take(&b,le[s-257]),d=symbol(&b,&dist);
            if (d>=30 || b.bad) return 0;
            d=db[d]+take(&b,de[d]);
            if (b.bad || d>pos || n>1332-pos) return 0;
            while (n--) { out[pos]=out[pos-d]; ++pos; }
        }
    }
    return !b.bad && pos==1332;
}
static u32 be(const u8 *p) { return ((u32)p[0]<<24)|((u32)p[1]<<16)|((u32)p[2]<<8)|p[3]; }
static void put(u8 *p,u32 v) { p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v; }
static u32 crc(const u8 *p,u32 n)
{
    u32 v=~0u;
    while (n--) { v^=*p++; for (u32 j=0;j<8;++j) v=(v>>1)^((0u-(v&1))&0xedb88320u); }
    return ~v;
}
static u32 adler(const u8 *p,u32 n)
{
    u32 a=1,b=0;
    while (n--) { a=(a+*p++)%65521; b=(b+a)%65521; }
    return (b<<16)|a;
}
int z72_code_decode(const u8 *png,u32 bytes,u8 out[1296])
{
    if (bytes<57 || be(png)!=0x89504e47 || be(png+4)!=0x0d0a1a0a ||
        be(png+8)!=13 || be(png+12)!=0x49484452 || be(png+16)!=36 || be(png+20)!=36 ||
        png[24]!=8 || png[25] || png[26] || png[27] || png[28]) return 0;
    static u8 compressed[4096],raw[1332]; u32 used=0,ended=0;
    for (u32 at=8;at<=bytes-12;) {
        u32 n=be(png+at),kind=be(png+at+4);
        if (n>bytes-at-12 || crc(png+at+4,n+4)!=be(png+at+8+n)) return 0;
        if (kind==0x49444154) {
            if (n>sizeof(compressed)-used) return 0;
            for (u32 j=0;j<n;++j) compressed[used++]=png[at+8+j];
        }
        at+=n+12;
        if (kind==0x49454e44) { ended=at==bytes; break; }
    }
    if (!ended || !inflate(compressed,used,raw) || adler(raw,sizeof(raw))!=be(compressed+used-4)) return 0;
    for (u32 y=0;y<36;++y) {
        u32 filter=raw[y*37]; if (filter>4) return 0;
        for (u32 x=0;x<36;++x) {
            int a=x ? out[y*36+x-1] : 0,b=y ? out[(y-1)*36+x] : 0,c=x && y ? out[(y-1)*36+x-1] : 0,v=0;
            if (filter==1) v=a;
            if (filter==2) v=b;
            if (filter==3) v=(a+b)/2;
            if (filter==4) {
                int p=a+b-c,da=p-a,db=p-b,dc=p-c;
                if (da<0) da=-da; if (db<0) db=-db; if (dc<0) dc=-dc;
                v=da<=db && da<=dc ? a : db<=dc ? b : c;
            }
            out[y*36+x]=(u8)(raw[y*37+1+x]+v);
        }
    }
    return 1;
}
void z72_code_encode(const u8 pixels[1296],u8 png[1400])
{
    put(png,0x89504e47); put(png+4,0x0d0a1a0a); put(png+8,13); put(png+12,0x49484452);
    put(png+16,36); put(png+20,36); png[24]=8;
    for (u32 i=25;i<29;++i) png[i]=0;
    put(png+29,crc(png+12,17)); put(png+33,1343); put(png+37,0x49444154);
    png[41]=0x78; png[42]=1; png[43]=1; png[44]=0x34; png[45]=5; png[46]=0xcb; png[47]=0xfa;
    for (u32 y=0;y<36;++y) {
        png[48+y*37]=0;
        for (u32 x=0;x<36;++x) png[49+y*37+x]=pixels[y*36+x];
    }
    put(png+1380,adler(png+48,1332)); put(png+1384,crc(png+37,1347));
    put(png+1388,0); put(png+1392,0x49454e44); put(png+1396,crc(png+1392,4));
}

enum { CODE_PLACES=16, VALUE_PLACES=3 };
static u8 generated[Z72_CODE_GENERATED][1400],shown[CODE_PLACES][1400] __attribute__((aligned(4)));
static u32 ids[Z72_CODE_GENERATED],base,planned,last[2],codes,wanted,places,used;
int z72_code_images_prepare(void)
{
    const struct z72_icon_resource *atlas=(const struct z72_icon_resource *)0x110595dcu;
    static u8 letter[1296],digits[11][1296],result[1296];
    if (wanted>places) return 0;
    for (u32 changed=0;changed<2;++changed) {
        for (u32 n=10;n<=20;++n) {
            u32 id=(changed ? 0x7b2u : 0x770u)+n-10;
            if (atlas[id].flags!=0x100 || !z72_code_decode(atlas[id].data,atlas[id].bytes,digits[n-10])) return 0;
        }
        for (u32 group=0;group<2;++group) {
            u32 id=(group ? 0x151bu : 0xb2eu)+changed;
            if (atlas[id].flags!=0x100 || !z72_code_decode(atlas[id].data,atlas[id].bytes,letter)) return 0;
            for (u32 n=15;n<=29;++n) {
                for (u32 y=0;y<36;++y) for (u32 x=0;x<36;++x) {
                    const u8 *number=n<=20 ? digits[n-10] : x<24 ? digits[10] : digits[n%10];
                    result[y*36+x]=x<13 ? letter[y*36+x] : number[y*36+x];
                }
                z72_code_encode(result,generated[group*30+(n-15)*2+changed]);
            }
        }
    }
    return 1;
}
static u32 codes_above(u32 top) { return top>=15 ? top-14 : 0; }
z72_u32 z72_code_images_reserve(z72_u32 room)
{
    u32 total=0;
    for (u32 g=0;g<2;++g) {
        const u32 host=g ? Z72_HOST_D : Z72_HOST_A;
        const u32 top=z72_placement_group_end(host)-z72_placement_group_first(host)+z72_placement_planned(host);
        total+=codes_above(top>29 ? 29 : top);
    }
    /* Each code has a plain and a changed picture. Without room for both,
     * leave some places to the value pictures and keep one for every code. */
    const u32 rest=room>VALUE_PLACES ? room-VALUE_PLACES : 0;
    places=2*total;
    if (places>rest) places=rest>total ? rest : total;
    if (places>CODE_PLACES) places=CODE_PLACES;
    if (total>places || total>room) places=0;
    wanted=total;
    return places;
}
z72_u32 z72_code_images_plan(void)
{
    /* Recomputed on each call: cheap, and the placement tests re-plan. */
    codes=0;
    for (u32 g=0;g<2;++g) {
        const u32 host=g ? Z72_HOST_D : Z72_HOST_A;
        /* Highest code shown: the stock group plus every item placed in it. */
        u32 top=z72_placement_group_end(host)-z72_placement_group_first(host)+z72_placement_count(host);
        if (top>29) top=29;
        last[g]=top;
        codes+=codes_above(top);
    }
    planned=1;
    return places;
}
void z72_code_images_set_base(z72_u32 first_icon) { base=first_icon; }
void z72_code_images_install(struct z72_icon_resource *atlas)
{
    if (!planned || !base) return;
    for (u32 i=0;i<places;++i) atlas[base+i]=(struct z72_icon_resource){0x100,1400,{0,0},shown[i]};
}
static int own(u32 host,u32 n) { return (host==Z72_HOST_A || host==Z72_HOST_D) && n>=15 && n<=29; }
int z72_code_known(u32 host,u32 n)
{
    if (!own(host,n)) return z72_code_image(host,n,0) && z72_code_image(host,n,1);
    return planned && base && n<=last[host==Z72_HOST_D] && codes<=places;
}
int z72_code_single(u32 host,u32 n) { return own(host,n) && places<2*codes; }
/* Codes that have no place yet, neither for their plain nor their changed picture. */
static u32 waiting(void)
{
    u32 n=0;
    for (u32 g=0;g<2;++g)
        for (u32 i=0;i<2*codes_above(last[g]);i+=2) n+=!ids[g*30+i] && !ids[g*30+i+1];
    return n;
}
u32 z72_code_image(u32 host,u32 n,u32 changed)
{
    changed=!!changed;
    /* Native images, as C 1.70's Custom paint selects them per item. */
    if (host==Z72_HOST_A && n>=1 && n<=13) return (changed ? 0x77e : 0x73c)+n;
    if (host==Z72_HOST_D && n>=1 && n<=10) return (changed ? 0x796 : 0x754)+n;
    if (host==Z72_HOST_D && n>=11 && n<=13) return (changed ? 0xec5 : 0xec1)+n;
    if (host==Z72_HOST_D && n==14) return 0x151bu+changed;
    if (host==Z72_HOST_A && n==14) return 0xb2eu+changed;
    if (host==Z72_HOST_F && n>=13 && n<=20) return (changed ? 0x7b5 : 0x773)+n-13;
    if (!own(host,n) || !z72_code_known(host,n)) return 0;
    const u32 i=(host==Z72_HOST_D)*30+(n-15)*2+changed,other=ids[i^1];
    if (ids[i]) return ids[i];
    /* A second picture of the same code must leave one place for every other code. */
    if (used>=places || (other && places-used<=waiting())) return other;
    for (u32 b=0;b<sizeof(*shown);++b) shown[used][b]=generated[i][b];
    __asm__ volatile("dmb sy" ::: "memory");
    return ids[i]=base+used++;
}
