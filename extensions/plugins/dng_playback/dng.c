/* SPDX-License-Identifier: MIT */
/* Lets the stock catalogue and playback accept DNG, TIF and NEFX files in DCIM. They are
 * catalogued as NEF, whose decoder shows the JPEG previews any TIFF-based file can carry. A
 * spare bit of the catalogue object remembers the real extension, so that every path the
 * camera builds from the object (open, delete, protect) names the right file. */
#include "dng_playback.h"
#include "features.h"
#include "inline_call.h"

typedef z72_u32 u32;
enum { TYPE_NEF=1, NATIVE_PARSE=0x104b580d, NATIVE_NAME=0x104b5ccd, NATIVE_ADD_TYPE=0x104b5a1d,
       NATIVE_ENTRY=0x104b5a43, NATIVE_ROOT=0x10529be5, NATIVE_FIRST=0x104b5893,
       NATIVE_PRINT=0x103fa101, NATIVE_SIZE_TEXT=0x1072c113, NATIVE_BAR_HIDDEN=0x1063c7d5 };
static const struct { char name[8]; u32 flag; } kinds[3] __attribute__((aligned(4)))={
    {"DNG",DNG_FLAG},{"TIF",TIF_FLAG},{"NEFX",NEFX_FLAG}
};
enum { KINDS=sizeof(kinds)/sizeof(*kinds) };

static u32 kind_of(const unsigned char *extension)
{
    for (u32 k=0;k<KINDS;++k) {
        u32 i=0;
        while (kinds[k].name[i] && extension[i]==(unsigned char)kinds[k].name[i]) ++i;
        if (!kinds[k].name[i] && !extension[i]) return k;
    }
    return KINDS;
}

static const char *flag_name(u32 types)
{
    for (u32 k=0;k<KINDS;++k) if (types&kinds[k].flag) return kinds[k].name;
    return 0;
}

/* A directory record: a 14-byte 8.3 name, then the long name in UTF-16. The native parser
 * drops a long name of more than twelve characters before it reads the 8.3 field. Give it
 * "DSC_nnnn.NEFX", which just fits that field, and hide the thirteenth character for the
 * length of the call. */
__attribute__((used)) static u32 parse_entry(u32 object,unsigned char *record)
{
    enum { ALIAS=14 };
    u32 (*native)(u32,unsigned char *)=(u32 (*)(u32,unsigned char *))NATIVE_ENTRY;
    unsigned short *name=(unsigned short *)(record+ALIAS);
    static const char tail[]=".NEFX";
    u32 length=0;
    while (length<ALIAS && name[length]) ++length;
    if (length!=ALIAS-1) return native(object,record);
    unsigned char kept[ALIAS],alias[ALIAS];
    for (u32 i=0;i<ALIAS;++i) {
        const u32 c=name[i];
        if (c>126) return native(object,record);
        kept[i]=record[i];
        alias[i]=(unsigned char)(c>='a' && c<='z' ? c-32 : c);
        if (i>=8 && alias[i]!=(unsigned char)tail[i-8]) return native(object,record);
    }
    const unsigned short last=name[ALIAS-2];
    for (u32 i=0;i<ALIAS;++i) record[i]=alias[i];
    name[ALIAS-2]=0;
    const u32 result=native(object,record);
    name[ALIAS-2]=last;
    for (u32 i=0;i<ALIAS;++i) record[i]=kept[i];
    return result;
}

/* File name to type: the argument points to the upper-case extension. */
__attribute__((used)) static u32 parse_extension(const u32 *extension)
{
    if (kind_of((const unsigned char *)extension)<KINDS) return TYPE_NEF;
    return ((u32 (*)(const u32 *))NATIVE_PARSE)(extension);
}

/* The native callee leaves r12 alone and its caller keeps the file number there. */
__attribute__((naked)) static void parse_extension_entry(void)
{
    __asm__ volatile("push {r2,r3,r12,lr}\n bl parse_extension\n pop {r2,r3,r12,pc}");
}

/* The call that adds the parsed type to the new object. r4 still points to the four digits
 * of the name, followed by the dot and the extension. */
__attribute__((used)) static void add_type(unsigned char *object,u32 type,const unsigned char *digits)
{
    ((void (*)(unsigned char *,u32))NATIVE_ADD_TYPE)(object,type);
    const u32 kind=type==TYPE_NEF ? kind_of(digits+5) : KINDS;
    if (kind<KINDS) *(unsigned short *)(object+DNG_TYPES)|=(unsigned short)kinds[kind].flag;
}
__attribute__((naked)) static void add_type_entry(void)
{
    __asm__ volatile("mov r2,r4\n b.w add_type");
}

/* Files with one number share one object, and the stock code is about to add up their types.
 * A NEF of the camera keeps the object: the other file, as an export copied back to the card,
 * stays out of playback, as without this module. */
__attribute__((used)) static u32 join_types(unsigned char *object,unsigned char *added)
{
    unsigned short *a=(unsigned short *)(object+DNG_TYPES),*b=(unsigned short *)(added+DNG_TYPES);
    if ((*a>>TYPE_NEF&1) && (*b>>TYPE_NEF&1) && (!(*a&NAMED_FLAGS) || !(*b&NAMED_FLAGS))) {
        *a&=(unsigned short)~NAMED_FLAGS;
        *b&=(unsigned short)~NAMED_FLAGS;
    }
    return ((u32 (*)(u32))NATIVE_FIRST)(*a);
}
/* The caller keeps both objects in r2 and r3. */
__attribute__((naked)) static void join_types_entry(void)
{
    __asm__ volatile("push {r2,r3,r12,lr}\n mov r0,r2\n mov r1,r3\n bl join_types\n pop {r2,r3,r12,pc}");
}

/* Type to extension while a name is built. r4 points to the name prefix in the object and
 * r3 keeps the file number for the caller. */
__attribute__((used)) static const char *extension_name(u32 type,const unsigned char *prefix)
{
    const char *name=type==TYPE_NEF ? flag_name(*(const unsigned short *)(prefix+DNG_TYPES-DNG_PREFIX)) : 0;
    if (name) return name;
    return ((const char *(*)(u32))NATIVE_NAME)(type);
}
__attribute__((naked)) static void extension_name_entry(void)
{
    __asm__ volatile("push {r2,r3,r12,lr}\n mov r1,r4\n bl extension_name\n pop {r2,r3,r12,pc}");
}

/* The same for a path built from the file number alone. r9 holds the number. */
__attribute__((used)) static const char *extension_of_id(u32 type,u32 id)
{
    if (type==TYPE_NEF) {
        u32 object[16]={0},physical=0;
        if (((u32 (*)(u32,void *,u32 *))0x105072ef)(id,object,&physical)==0x043a0080 && physical) {
            const char *name=flag_name((u32)((const unsigned char *)object)[DNG_TYPES+1]<<8);
            if (name) return name;
        }
    }
    return ((const char *(*)(u32))NATIVE_NAME)(type);
}
__attribute__((naked)) static void extension_of_id_entry(void)
{
    __asm__ volatile("mov r1,r9\n b.w extension_of_id");
}

/* The types a delete goes through, one bit after another until none is left. It cannot take
 * a spare bit away and would never end. r0 points to its copy of the object. */
__attribute__((naked)) static void delete_types_entry(void)
{
    __asm__ volatile("ldrh r0,[r0,%0]\n bic r0,r0,%1\n bx lr"::"i"(DNG_TYPES),"i"(NAMED_FLAGS));
}

/* The root directory of a TIFF-based file. The native reader holds: file, TIFF base, two byte
 * order functions, ..., seek at word 7, read at word 8. */
__attribute__((used)) static u32 view_root(const u32 *reader)
{
    const u32 root=((u32 (*)(const u32 *))NATIVE_ROOT)(reader);
    u32 mark[4],done=0;
    if (!root || reader[1]) return root;        /* an embedded TIFF */
    if (((u32 (*)(u32,u32,u32,u32 *))reader[7])(reader[0],root==8 ? VIEW_TIF : VIEW_NEFX,0,&done) ||
        ((u32 (*)(u32,void *,u32,u32 *))reader[8])(reader[0],mark,sizeof(mark),&done) || done!=sizeof(mark))
        return root;
    const u32 view=dng_playback_view(mark);
    return view ? view : root;
}

enum { PHOTO_FLAGS=0x0a, PHOTO_HIDDEN=0x20, PHOTO_NAME=0x10, PHOTO_OWN=0x52, PHOTO_QUALITY=0xe4,
       SENSOR_WIDTH=8256, SENSOR_HEIGHT=5504 };

static int same_text(const unsigned char *a,const unsigned char *b)
{
    while (*a && *a==*b) { ++a; ++b; }
    return *a==*b;
}
/* 1 for a merge of the size of the sensor, 2 for one twice as wide and high, 0 for any other
 * photo. The quality text of a merge is its own extension, after a space for the double size. The second
 * processor, which reads the file, does not know that text and prints a single space over it:
 * what follows the end of that space is still there. */
static u32 merge_scale(const unsigned char *photo,const unsigned char **extension)
{
    const unsigned char *name=photo+PHOTO_NAME,*text=photo+PHOTO_QUALITY;
    u32 i=0;
    while (i<16 && name[i] && name[i]!='.') ++i;
    if (i==16 || !name[i]) return 0;
    name+=i+1;
    if (!same_text(name,(const unsigned char *)"JPG") && kind_of(name)==KINDS) return 0;
    *extension=name;
    if (same_text(text,name)) return 1;
    if (*text!=' ') return 0;
    if (text[1]) return same_text(text+1,name) ? 2 : 0;
    return same_text(text+2,name+2) ? 1 : same_text(text+2,name+1) ? 2 : 0;
}
/* Stands for the call that prints the quality text of the photo on the information bar. */
static void show_quality(char *out,const char *format,const unsigned char *text)
{
    const unsigned char *extension;
    if (merge_scale(text-PHOTO_QUALITY,&extension)) text=extension;
    ((int (*)(char *,const char *,...))NATIVE_PRINT)(out,format,text);
}
/* The information bar hides the size of a photo that this camera did not take. The flag that
 * says so also opens retouch and the like, so it stays as it is and only the size is shown. */
__attribute__((used)) static int show_size(const unsigned char *photo,u32 mode,char *text)
{
    const unsigned char *extension;
    if ((photo[PHOTO_FLAGS]&PHOTO_HIDDEN) || photo[PHOTO_OWN] || !*text) return 0;
    const u32 scale=merge_scale(photo,&extension);
    if (!scale || ((u32 (*)(u32))NATIVE_BAR_HIDDEN)(mode)) return 0;
    /* The text holds the size of the preview, which is smaller when memory was short. A JPEG
     * has its own size there. */
    if (*extension!='J') ((void (*)(u32,u32,char *))NATIVE_SIZE_TEXT)(scale*SENSOR_WIDTH,scale*SENSOR_HEIGHT,text);
    return 1;
}
/* Stands for the call that hides the size: r4 is the photo, r8 the argument of the check above
 * and the text is at sp+0x64. To show it, go on where the native code does so. */
__attribute__((naked)) static void show_size_entry(void)
{
    __asm__ volatile("push {r0,r1,r2,lr}\n mov r0,r4\n mov r1,r8\n add r2,sp,#0x74\n bl show_size\n"
                     " cmp r0,#0\n pop {r0,r1,r2,lr}\n ite ne\n"
                     " movwne r12,#0x5e0f\n movweq r12,#0x61b7\n ite ne\n"
                     " movtne r12,#0x105d\n movteq r12,#0x1063\n bx r12");
}

static const struct { struct z72_inline_site site; void (*target)(void); } hooks[]={
    {{.site=0x104b5a82u,.original=0xfec3f7ffu,.continuation=0x4603280cu,.island=0x100ff868u},parse_extension_entry},
    {{.site=0x104b5ac0u,.original=0xffacf7ffu,.continuation=0xe7844628u,.island=0x100ff870u},add_type_entry},
    {{.site=0x104b5d46u,.original=0xffc1f7ffu,.continuation=0x4622a122u,.island=0x100ff878u},extension_name_entry},
    {{.site=0x10508a76u,.original=0xf929f7adu,.continuation=0xd00f0006u,.island=0x100ff880u},extension_of_id_entry},
    {{.site=0x10567918u,.original=0xf9a9f74eu,.continuation=0x46384683u,.island=0x100ff888u},delete_types_entry},
    {{.site=0x10529c4cu,.original=0xffcaf7ffu,.continuation=0x69edb168u,.island=0x100ff890u},(void (*)(void))view_root},
    {{.site=0x104931c4u,.original=0xfc3df022u,.continuation=0xd0740007u,.island=0x100ff898u},(void (*)(void))parse_entry},
    {{.site=0x10494950u,.original=0xf877f021u,.continuation=0x4635b900u,.island=0x100ff8a0u},(void (*)(void))parse_entry},
    {{.site=0x104b6e68u,.original=0xfdebf7feu,.continuation=0x45c1b138u,.island=0x100ff8a8u},(void (*)(void))parse_entry},
    {{.site=0x104b5b30u,.original=0xfeaff7ffu,.continuation=0x8b984605u,.island=0x100ff8b0u},join_types_entry},
    {{.site=0x105d5d50u,.original=0xf9d6f624u,.continuation=0x21652203u,.island=0x100ff8b8u},(void (*)(void))show_quality},
    {{.site=0x105d5e3au,.original=0xf9bcf060u,.continuation=0xf24168f1u,.island=0x100ff8c0u},show_size_entry},
};
static u32 installed;

/* The catalogue of a card keeps the listing of each folder it has read and reads a missing one
 * on demand. Dropping a listing makes the camera read that folder again, now with these files. */
enum { CATALOG_FOLDERS=0x186ac0, CATALOG_CURRENT=0x1c0b60, CATALOG_MUTEX=0x1dd410, CATALOG_OK=0x043a0080,
       INSTALL_TRIES=50 };
#define NATIVE(a,r,...) ((r (*)(__VA_ARGS__))(a))
void dng_playback_refresh(u32 card,u32 number)
{
    const u32 catalog=NATIVE(0x10509395u,u32,u32)(card);
    if (!catalog || !dng_playback_ready() || NATIVE(0x104b791bu,u32,u32,u32,u32)(catalog+CATALOG_MUTEX,100,100)!=CATALOG_OK)
        return;
    const u32 folders=catalog+CATALOG_FOLDERS;
    for (u32 folder=NATIVE(0x104b576fu,u32,u32)(folders);folder;folder=NATIVE(0x104b5781u,u32,u32,u32)(folders,folder)) {
        if ((number && NATIVE(0x104b50b5u,u32,u32)(folder)!=number) || !NATIVE(0x104b513bu,u32,u32)(folder)) continue;
        NATIVE(0x104b5085u,void,u32,u32)(folder,0);
        NATIVE(0x10492c5du,void,u32,u32)(catalog,folder);
        /* Playback asks the kept counts of the current folder, not the listing. */
        const u32 name=NATIVE(0x104b50b5u,u32,u32)(folder);
        if (NATIVE(0x104b5f29u,u32,u32)(catalog+CATALOG_CURRENT)==name &&
            NATIVE(0x104932e1u,u32,u32,u32)(catalog,name)==folder)
            NATIVE(0x104938fdu,void,u32,u32)(catalog,folder);
    }
    NATIVE(0x104b7963u,u32,u32)(catalog+CATALOG_MUTEX);
}

static void install(void)
{
    /* Names last to first: a file must never be catalogued without its flag and its name. */
    for (u32 i=sizeof(hooks)/sizeof(*hooks);i--;) {
        enum z72_inline_result result=Z72_INLINE_BUSY;
        for (u32 attempt=0;attempt<INSTALL_TRIES && result==Z72_INLINE_BUSY;++attempt) {
            if (attempt) NATIVE(0x103dc539u,void,u32)(10);
            result=z72_inline_call_install(&hooks[i].site,(u32)hooks[i].target);
        }
        if (result!=Z72_INLINE_READY) return;
        ++installed;
    }
    for (u32 card=0;card<2;++card) dng_playback_refresh(card,0);
}
int dng_playback_ready(void) { return installed==sizeof(hooks)/sizeof(*hooks); }

const struct z72_feature z72_dng_playback={.install_hooks=install};
