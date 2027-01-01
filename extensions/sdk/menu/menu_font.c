/* SPDX-License-Identifier: MIT */
#include "menu_font.h"
#include "features.h"
#include "feature_labels.h"
#include "menu_cjk_glyphs.h"

typedef z72_u32 u32;
enum { FACES=24, STYLES=18, LANGUAGES=36, HEADER=64,
       LATIN_STYLE=4, SMALL_SIZE=24, SMALL_STYLE=STYLES+Z72_FEATURE_COUNT,
       HELP_STYLE=SMALL_STYLE+1 };
#define FONT_ROOTS ((volatile u32 *)0xb1d60b58u)
#define FONT_CLASSES (*(volatile u32 *)0xb1d60b7cu)

static const void *faces[FACES+Z72_FEATURE_COUNT];
static u32 sizes[FACES+Z72_FEATURE_COUNT];
static const void *groups[HELP_STYLE+1];
static unsigned char classes[HELP_STYLE+1];
static unsigned char small_text[LANGUAGES][8],small_style=LATIN_STYLE;
static unsigned char help_text[LANGUAGES][8];
static unsigned char languages[Z72_FEATURE_COUNT][LANGUAGES][8];

struct cjk_face {
    u32 face,address,bytes,count,outline_bytes;
    const struct z72_menu_glyph *glyphs;
};

static const struct cjk_face cjk_faces[]={
    {0,0x10972c2cu,0x5d147, Z72_CJK_TW_COUNT,Z72_CJK_TW_BYTES,z72_cjk_tw},
    {2,0x109e2fe2u,0x4af0a, Z72_CJK_CN_COUNT,Z72_CJK_CN_BYTES,z72_cjk_cn}
};

static void copy(void *dst,const void *src,u32 len)
{
    ((void *(*)(void *,const void *,u32))0x10360facu)(dst,src,len);
}

int z72_menu_fonts_ready(void)
{
    if (FONT_ROOTS[0]!=0x10c0bd80u || FONT_ROOTS[1]!=0x10c0bde0u ||
        FONT_ROOTS[2]!=0x10947290u || FONT_CLASSES!=0x109472d8u) return 0;
    const u32 *stock_faces=(const void *)FONT_ROOTS[0],*stock_sizes=(const void *)FONT_ROOTS[1];
    for (u32 i=0;i<sizeof(cjk_faces)/sizeof(*cjk_faces);++i) {
        const struct cjk_face *face=&cjk_faces[i];
        if (stock_faces[face->face]!=face->address || stock_sizes[face->face]!=face->bytes) return 0;
    }
    return 1;
}

static u32 cjk_bytes(const struct cjk_face *face)
{
    /* One new Unicode record per character and one outline run with an end offset. */
    return face->bytes+6*face->count+8+2*(face->count+1)+face->outline_bytes;
}

static u32 face_bytes(const struct z72_menu_font *font)
{
    u32 bytes=HEADER+8+6*font->count+10+2*(font->count+1);
    for (u32 i=0;i<font->count;++i) bytes+=font->glyphs[i].bytes;
    return (bytes+3u)&~3u;
}

static const struct z72_menu_font *feature_font(const struct z72_feature *feature)
{
    if (feature->setup) return feature->setup->menu_font;
    return feature->resources ? feature->resources->menu_font : 0;
}

u32 z72_menu_fonts_bytes(void)
{
    u32 bytes=0;
    for (u32 i=0;i<sizeof(cjk_faces)/sizeof(*cjk_faces);++i)
        bytes+=(cjk_bytes(&cjk_faces[i])+3u)&~3u;
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_menu_font *font=feature_font(z72_feature_registry[i]);
        if (font) bytes+=face_bytes(font);
    }
    return bytes;
}

static void write16(unsigned char *p,u32 v) { p[0]=v; p[1]=v>>8; }
static void write32(unsigned char *p,u32 v) { write16(p,v); write16(p+2,v>>16); }
static u32 read16(const unsigned char *p) { return p[0]|((u32)p[1]<<8); }
static u32 read32(const unsigned char *p) { return read16(p)|(read16(p+2)<<16); }

/* Extend the two stock CJK faces in RAM. Other Unicode planes, feature
 * tables, outline data and the existing glyph IDs stay intact. */
static void extend_cjk(unsigned char *out,const struct cjk_face *face)
{
    const unsigned char *src=(const void *)face->address;
    const u32 count=face->count,map=read32(src+0x28),index=read32(src+0x2c);
    const u32 outlines=read32(src+0x30),feature=read32(src+0x3c);
    const u32 map_extra=6*count,index_extra=8+2*(count+1);
    const u32 bmp=map+read32(src+map+2),entries=read16(src+bmp);
    const u32 bmp_end=bmp+2+6*entries;
    const u32 runs=read16(src+index);
    u32 index_end=index+2,next_id=0;
    for (u32 i=0;i<runs;++i) {
        u32 units=read16(src+index_end+6);
        next_id=read16(src+index_end)+units;
        index_end+=8+2*units;
    }

    copy(out,src,bmp+2);
    write32(out+0x2c,index+map_extra);
    write32(out+0x30,outlines+map_extra+index_extra);
    write32(out+0x3c,feature+map_extra+index_extra);
    for (u32 plane=1;plane<src[map];++plane) {
        u32 entry=map+2+5*plane;
        write32(out+entry,read32(src+entry)+map_extra);
    }
    write16(out+bmp,entries+count);
    const unsigned char *old=src+bmp+2;
    unsigned char *row=out+bmp+2;
    for (u32 i=0;i<count;++i) {
        const struct z72_menu_glyph *glyph=&face->glyphs[i];
        while (old<src+bmp_end && read16(old)<glyph->character) {
            copy(row,old,6);
            old+=6;
            row+=6;
        }
        write16(row,glyph->character);
        write16(row+2,next_id+i);
        write16(row+4,1);
        row+=6;
    }
    copy(row,old,src+index_end-old);
    write16(out+index+map_extra,runs+1);
    unsigned char *run=out+index_end+map_extra;
    write16(run,next_id);
    write32(run+2,face->bytes-outlines);
    write16(run+6,count+1);
    copy(run+index_extra,src+index_end,face->bytes-index_end);

    u32 offset=0;
    unsigned char *pixels=out+face->bytes+map_extra+index_extra;
    for (u32 i=0;i<count;++i) {
        const struct z72_menu_glyph *glyph=&face->glyphs[i];
        write16(run+8+2*i,offset);
        copy(pixels+offset,(const void *)glyph->address,glyph->bytes);
        offset+=glyph->bytes;
    }
    write16(run+8+2*count,offset);
}

/* A native Unicode map followed by one run of 16-bit outline offsets. */
static void build_face(unsigned char *data,const struct z72_menu_font *font)
{
    const u32 count=font->count;
    unsigned char *map=data+HEADER,*index=map+8+6*count,*outlines=index+10+2*(count+1);
    copy(data,(const void *)0x109e2fe2u,HEADER);
    write32(data+0x28,HEADER);
    write32(data+0x2c,index-data);
    write32(data+0x30,outlines-data);
    for (u32 i=0x34;i<HEADER;i+=4) write32(data+i,0);
    write16(map,1); write32(map+2,6); write16(map+6,count);
    write16(index,1); write16(index+2,0); write32(index+4,0); write16(index+8,count+1);
    u32 offset=0;
    for (u32 i=0;i<count;++i) {
        const struct z72_menu_glyph *glyph=&font->glyphs[i];
        unsigned char *entry=map+8+6*i;
        write16(entry,glyph->character); write16(entry+2,i); write16(entry+4,i!=0);
        write16(index+10+2*i,offset);
        copy(outlines+offset,(const void *)glyph->address,glyph->bytes);
        offset+=glyph->bytes;
    }
    write16(index+10+2*count,offset);
}

void z72_menu_fonts_install(unsigned char *storage,unsigned char *styles)
{
    copy(faces,(const void *)FONT_ROOTS[0],FACES*sizeof(*faces));
    copy(sizes,(const void *)FONT_ROOTS[1],FACES*sizeof(*sizes));
    copy(groups,(const void *)FONT_ROOTS[2],STYLES*sizeof(*groups));
    copy(classes,(const void *)FONT_CLASSES,STYLES);
    for (u32 i=0;i<sizeof(cjk_faces)/sizeof(*cjk_faces);++i) {
        const struct cjk_face *face=&cjk_faces[i];
        u32 size=cjk_bytes(face);
        extend_cjk(storage,face);
        faces[face->face]=storage;
        sizes[face->face]=size;
        storage+=(size+3u)&~3u;
    }
    u32 label=Z72_FIRST_FEATURE_LABEL,added=0;
    for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
        const struct z72_menu_font *font=feature_font(z72_feature_registry[i]);
        if (font) {
            u32 style=styles[label],size=face_bytes(font);
            build_face(storage,font);
            faces[FACES+added]=storage;
            sizes[FACES+added]=size;
            copy(languages[added],groups[style],sizeof(languages[added]));
            languages[added][8][0]=languages[added][9][0]=FACES+added;
            groups[STYLES+added]=languages[added];
            classes[STYLES+added]=classes[style];
            for (u32 n=0;n<font->label_count;++n)
                styles[label+font->labels[n]]=STYLES+added;
            storage+=size;
            ++added;
        }
        label+=z72_feature_label_count(i);
    }
    /* Use the stock Latin face for filenames. Localized menu faces can lack the underscore. */
    _Static_assert(HELP_STYLE<256,"Styles are stored in one byte");
    copy(small_text,groups[LATIN_STYLE],sizeof(small_text));
    for (u32 i=0;i<LANGUAGES;++i) small_text[i][1]=SMALL_SIZE;
    groups[SMALL_STYLE]=small_text;
    classes[SMALL_STYLE]=classes[LATIN_STYLE];
    small_style=SMALL_STYLE;
    u32 stock_help=((const unsigned char *)0x1107cb04u)[Z72_HELP_STYLE_TEMPLATE];
    copy(help_text,groups[stock_help],sizeof(help_text));
    /* All other menu languages receive the English extension help text. */
    for (u32 lang=0;lang<LANGUAGES;++lang)
        if (lang!=8 && lang!=9) help_text[lang][0]=help_text[1][0];
    groups[HELP_STYLE]=help_text;
    classes[HELP_STYLE]=classes[stock_help];
    __asm__ volatile("dmb sy" ::: "memory");
    FONT_ROOTS[0]=(u32)faces;
    FONT_ROOTS[1]=(u32)sizes;
    FONT_ROOTS[2]=(u32)groups;
    FONT_CLASSES=(u32)classes;
}

unsigned char z72_menu_small_style(void) { return small_style; }
unsigned char z72_menu_help_style(void) { return HELP_STYLE; }
