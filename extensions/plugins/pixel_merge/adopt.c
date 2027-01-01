/* SPDX-License-Identifier: MIT */
#include "adopt.h"
#include "link.h"
#include "merged_file.h"
#include "metadata_fields.h"
#include "proxy.h"
#include "card_read.h"
#include "dcim_catalog.h"
#include "nef_file.h"
#include "delete_hooks.h"
#include "work_buffer.h"
#include "../dng_playback/dng_playback.h"

typedef z72_u32 u32;

/* The tail, after the merged file as it was written:
 *   directories and their values, ADOPT_DIRECTORY bytes
 *   thumbnail, 160x120 RGB (small grid)
 *   Nikon MakerNote with capture fields and the 640x424 preview (large grid)
 *   the 8256x5504 JPEG (zoom) and the 1620x1080 JPEG (full screen)
 * Playback finds each of them as in a NEF. The header changes last: the root pointer of a DNG,
 * or in a TIF and a NEFX the view of dng_playback.h. The directories end with the header bytes
 * that the view replaced.
 *
 * A merged JPEG is written again with the header and the two previews of its copy. */
enum {
    ADOPT_DIRECTORY=MERGE_TAIL_DIRECTORY, ADOPT_ALIGN=MERGE_TAIL_ALIGN, ADOPT_CHUNK=65536, ADOPT_PATH=29,
    ADOPT_ORIGINAL=40, ADOPT_ENTRIES=ADOPT_ORIGINAL+14,
    ADOPT_VALUES=MERGE_TAIL_SAVED, ADOPT_EXIF=1024, ADOPT_JFIF=18,
    ADOPT_THUMB=3*MERGE_THUMB_WIDTH*MERGE_THUMB_HEIGHT, ADOPT_NOTE=246,
    PHOTO_EXIF=12+ADOPT_EXIF, PHOTO_MPF=128, PHOTO_LIMIT=64u<<20,
    TYPE_ASCII=2, TYPE_SHORT=3, TYPE_LONG=4, TYPE_RATIONAL=5, TYPE_UNDEFINED=7
};

enum { NIKON_QUALITY=8 };
static const unsigned char nikon_note[]={'N','i','k','o','n',0,2,0x11,0,0,'I','I','*',0,8,0,0,0};

struct adopt_photo { u32 header,full,small,small_bytes,preview,preview_bytes; };
struct adopt_work {
    _Alignas(64) unsigned char chunk[ADOPT_CHUNK+64];   /* next bytes to write */
    _Alignas(64) unsigned char input[ADOPT_CHUNK+64];
    _Alignas(64) unsigned char scan[NX_SCAN_BYTES];
    _Alignas(64) unsigned char tail[ADOPT_DIRECTORY];
    unsigned char note[ADOPT_NOTE];
    unsigned char thumb[ADOPT_THUMB];
    u32 file[10],photo[10],merged[10];
    u32 view;                   /* where the header holds the view; 0 for a DNG */
    u32 root;                   /* the root directory of the merge */
    u32 checked,sum;            /* a JPEG: the sum of the bytes written */
    u32 at,used;                /* file offset of the chunk, bytes in it */
    u32 base,filled;            /* file offset of the directories, bytes in them */
    int (*stop)(void);
    u32 card,handle,generation;
};

static int adopt_same_card(const struct adopt_work *work)
{
    return z72_card_handle(work->card)==work->handle && z72_card_generation(work->card)==work->generation;
}

/* Every step opens its file by name: never go on with the same name on another card. */
static int adopt_stopped(const struct adopt_work *work)
{
    return !adopt_same_card(work) || work->stop();
}

int merge_adopt_ready(void) { return dng_playback_ready(); }

/* The same quality text in the Exif of a JPEG, which has a free entry in its directory and
 * free room before the mark. Anything else in that room stays, and playback then shows no quality or size. */
void merge_jpeg_quality(unsigned char *tiff,const struct merge_metadata *metadata)
{
    enum { NOTE=MERGE_PROXY_NOTE, FIRST=sizeof(nikon_note), QUALITY=8+2+3*NX_ENTRY+4,
           ISO=QUALITY+NIKON_QUALITY, BYTES=10+ISO+14 };
    _Static_assert(NOTE+BYTES<=MERGED_PHOTO_MARK,"room before the mark");
    const u32 at=nx_tag_value(tiff+8,0x8769,TYPE_LONG);
    /* Older playback copies use a different directory layout. */
    if (at!=MERGE_PROXY_EXIF || at+2+NX_ENTRY*(nx_u16(tiff+at)+1u)+4>MERGE_PROXY_INTEROP ||
        nx_entry(tiff+at,0x927c)) return;
    unsigned char *note=tiff+NOTE;
    for (u32 i=0;i<BYTES+8;++i) if (tiff[NOTE-8+i]) return;      /* also not right after a text */
    for (u32 i=0;i<FIRST;++i) note[i]=nikon_note[i];
    nx_insert_typed(note+FIRST,1,TYPE_UNDEFINED,4,0x31313230u);
    nx_insert_typed(note+FIRST,4,TYPE_ASCII,NIKON_QUALITY,QUALITY);
    note[10+QUALITY]='J';
    note[10+QUALITY+1]='P';
    note[10+QUALITY+2]='G';
    if (metadata->iso_info[0]) {
        nx_insert_typed(note+FIRST,0x25,TYPE_UNDEFINED,sizeof(metadata->iso_info),ISO);
        for (u32 i=0;i<sizeof(metadata->iso_info);++i) note[10+ISO+i]=metadata->iso_info[i];
    }
    nx_insert_typed(tiff+at,0x927c,TYPE_UNDEFINED,BYTES,NOTE);
}

/* ---- the directories ---- */

static u32 adopt_value(struct adopt_work *work,const void *data,u32 bytes)
{
    const unsigned char *source=data;
    work->filled=(work->filled+3)&~3u;
    if (bytes>ADOPT_VALUES-work->filled) { work->filled=ADOPT_VALUES; return 0; }
    const u32 at=work->filled;
    for (u32 i=0;i<bytes;++i) work->tail[at+i]=source[i];
    work->filled+=bytes;
    return work->base+at;
}

struct adopt_ifd { unsigned char data[2+NX_ENTRY*ADOPT_ENTRIES+4]; };

static void adopt_entry(struct adopt_ifd *ifd,unsigned tag,unsigned type,u32 count,u32 value)
{
    if (nx_u16(ifd->data)<ADOPT_ENTRIES) nx_insert_typed(ifd->data,tag,type,count,value);
}

static u32 adopt_close(struct adopt_work *work,struct adopt_ifd *ifd)
{
    const u32 bytes=2+NX_ENTRY*nx_u16(ifd->data);
    nx_put(ifd->data+bytes,0,4);
    return adopt_value(work,ifd->data,bytes+4);
}

static void adopt_open(struct adopt_ifd *ifd,u32 resolution)
{
    nx_put(ifd->data,0,2);
    adopt_entry(ifd,0x11a,TYPE_RATIONAL,1,resolution);
    adopt_entry(ifd,0x11b,TYPE_RATIONAL,1,resolution);
    adopt_entry(ifd,0x128,TYPE_SHORT,1,2);
}

static u32 adopt_jpeg(struct adopt_work *work,u32 resolution,u32 offset,u32 bytes)
{
    struct adopt_ifd ifd;
    adopt_open(&ifd,resolution);
    adopt_entry(&ifd,0xfe,TYPE_LONG,1,1);
    adopt_entry(&ifd,0x103,TYPE_SHORT,1,6);
    adopt_entry(&ifd,0x201,TYPE_LONG,1,offset);
    adopt_entry(&ifd,0x202,TYPE_LONG,1,bytes);
    adopt_entry(&ifd,0x213,TYPE_SHORT,1,2);
    return adopt_close(work,&ifd);
}

/* Tags that describe the merged samples. The others stay in the first directory. In a
 * NEFX these belong to the old thumbnail. */
static int adopt_raw_tag(unsigned tag)
{
    static const unsigned short tags[]={0x100,0x101,0x102,0x103,0x106,0x111,0x115,0x116,0x117,0x11c,0x153,
        50712,50713,50714,50717,50829,51022};
    for (u32 i=0;i<sizeof(tags)/sizeof(*tags);++i) if (tags[i]==tag) return 1;
    return 0;
}

static void note_field(unsigned char *note,u32 tag,u32 type,u32 offset,const unsigned char *data,u32 size)
{
    if (!data[0]) return;
    nx_insert_typed(note+sizeof(nikon_note),tag,type,size,offset);
    for (u32 i=0;i<size;++i) note[10+offset+i]=data[i];
}

/* The MakerNote: capture fields, quality and preview directory. Offsets count from its own TIFF
 * header. The quality is the kind of file, after a space when the image has twice the
 * width of the sensor: dng.c shows both on the information bar. */
static void adopt_note(unsigned char note[ADOPT_NOTE],const char *kind,int large,u32 bytes,
                       const struct merge_metadata *metadata)
{
    enum { FIRST=sizeof(nikon_note), QUALITY=8+2+6*NX_ENTRY+4, WB=QUALITY+NIKON_QUALITY,
           FOCUS=WB+14, ISO=FOCUS+8, PREVIEW=ISO+14, VALUES=PREVIEW+2+7*NX_ENTRY+4 };
    _Static_assert(10+VALUES+16==ADOPT_NOTE,"MakerNote size");
    for (u32 i=0;i<ADOPT_NOTE;++i) note[i]=i<sizeof(nikon_note) ? nikon_note[i] : 0;
    nx_insert_typed(note+FIRST,1,TYPE_UNDEFINED,4,0x31313230u);
    nx_insert_typed(note+FIRST,4,TYPE_ASCII,NIKON_QUALITY,QUALITY);
    for (u32 i=0;kind[i];++i) note[10+QUALITY+(large ? 1 : 0)+i]=(unsigned char)kind[i];
    if (large) note[10+QUALITY]=' ';
    note_field(note,5,TYPE_ASCII,WB,metadata->wb_name,sizeof(metadata->wb_name));
    note_field(note,7,TYPE_ASCII,FOCUS,metadata->focus_mode,sizeof(metadata->focus_mode));
    nx_insert_typed(note+FIRST,0x11,TYPE_LONG,1,PREVIEW);
    note_field(note,0x25,TYPE_UNDEFINED,ISO,metadata->iso_info,sizeof(metadata->iso_info));
    unsigned char *preview=note+10+PREVIEW;
    nx_insert_typed(preview,0x103,TYPE_SHORT,1,6);
    nx_insert_typed(preview,0x11a,TYPE_RATIONAL,1,VALUES);
    nx_insert_typed(preview,0x11b,TYPE_RATIONAL,1,VALUES+8);
    nx_insert_typed(preview,0x128,TYPE_SHORT,1,2);
    nx_insert_typed(preview,0x201,TYPE_LONG,1,VALUES+16);
    nx_insert_typed(preview,0x202,TYPE_LONG,1,bytes);
    nx_insert_typed(preview,0x213,TYPE_SHORT,1,2);
    for (u32 i=0;i<2;++i) {
        nx_put(note+10+VALUES+8*i,300,4);
        nx_put(note+10+VALUES+8*i+4,1,4);
    }
}

static int adopt_directory(struct adopt_work *work,u32 offset,struct adopt_ifd *ifd)
{
    if (!nx_directory(work->scan,work->file,offset)) return 0;
    const u32 count=nx_u16(work->scan);
    if (!count || count>ADOPT_ORIGINAL) return 0;
    for (u32 i=0;i<2+NX_ENTRY*count;++i) ifd->data[i]=work->scan[i];
    return 1;
}

/* Fills the directories. Returns the offset of the new root, or 0. */
static u32 adopt_directories(struct adopt_work *work,const struct adopt_photo *photo,u32 thumb,
                             u32 note,u32 jpeg,const struct merge_picture *picture)
{
    struct adopt_ifd old,ifd,raw;
    if (!adopt_directory(work,work->root,&old)) return 0;
    /* A NEFX has its samples in the second of its directories already. */
    const int nefx=work->view==VIEW_NEFX;
    const unsigned char *list=nx_entry(old.data,0x14a);
    u32 samples=0;
    if (nefx ? !list || nx_u16(list+2)!=TYPE_LONG || nx_u32(list+4)<2 : list!=0) return 0;
    if (nefx) {
        const u32 at=nx_u32(list+8);
        if (at<8 || at>work->file[6]-8 || !nx_read(work->file,at,work->scan,8)) return 0;
        samples=nx_u32(work->scan+4);
        if (samples<8 || samples>work->file[6]) return 0;
    }
    const u32 exif=nx_tag_value(old.data,0x8769,TYPE_LONG);
    static const u32 dots[2]={300,1};
    static const unsigned short bits[3]={8,8,8};
    const u32 resolution=adopt_value(work,dots,sizeof(dots)),depth=adopt_value(work,bits,sizeof(bits));

    /* Exif, with the MakerNote. Its values stay where they are. */
    if (exif) {
        if (!adopt_directory(work,exif,&ifd)) return 0;
        unsigned char *maker=nx_entry(ifd.data,0x927c);
        if (maker) {        /* of the first frame: a NEFX only */
            if (!nefx) return 0;
            const u32 left=nx_u16(ifd.data)-1u;
            unsigned char *end=ifd.data+2+NX_ENTRY*left;
            for (;maker<end;++maker) *maker=maker[NX_ENTRY];
            nx_put(ifd.data,left,2);
        }
    } else nx_put(ifd.data,0,2);
    /* The root dimensions describe the thumbnail. Exif describes the actual
     * merged image, even when the JPEG was generated at reduced size. */
    const struct merge_metadata *metadata=picture->metadata;
    const unsigned char *date=nx_entry(ifd.data,0x9003);
    u32 taken=nx_match(date,TYPE_ASCII,20) ? nx_u32(date+8) : 0;
    if (taken<8 || taken>work->file[6]-20) taken=0;
    if (taken && !nx_entry(ifd.data,0x9004)) adopt_entry(&ifd,0x9004,TYPE_ASCII,20,taken);
    for (u32 tag=0xa002;tag<=0xa003;++tag) {
        u32 value=tag==0xa002 ? picture->width : picture->height;
        unsigned char *entry=nx_entry(ifd.data,tag);
        if (!entry) adopt_entry(&ifd,tag,TYPE_LONG,1,value);
        else {
            nx_put(entry+2,TYPE_LONG,2);
            nx_put(entry+4,1,4);
            nx_put(entry+8,value,4);
        }
    }
    /* The advanced writer keeps a smaller Exif set. Fill missing scalar
     * capture tags from the first frame, without replacing existing values. */
    static const unsigned char extras[]={META_ISO_TYPE,META_REI,META_ISO_SPEED,META_METERING,
        META_LIGHT,META_FLASH,META_EXPOSURE_MODE,META_WHITE_BALANCE,META_FOCAL_35};
    _Static_assert(ADOPT_ORIGINAL+sizeof(extras)+4<=ADOPT_ENTRIES,"Playback Exif fits");
    for (u32 i=0;i<sizeof(extras);++i) {
        const struct merge_metadata_tag *tag=&merge_metadata_tags[extras[i]];
        const struct merge_metadata_value *v=&metadata->fields[extras[i]];
        if (v->size==tag->size && !nx_entry(ifd.data,tag->tag))
            adopt_entry(&ifd,tag->tag,tag->type,1,tag->type==TYPE_SHORT ? nx_u16(v->data) : nx_u32(v->data));
    }
    adopt_entry(&ifd,0x927c,TYPE_UNDEFINED,ADOPT_NOTE+photo->small_bytes,note);
    const u32 new_exif=adopt_close(work,&ifd);

    u32 subs[3];
    subs[0]=adopt_jpeg(work,resolution,jpeg,photo->full);
    subs[2]=adopt_jpeg(work,resolution,jpeg+photo->preview-photo->header,photo->preview_bytes);
    adopt_open(&raw,resolution);
    adopt_entry(&raw,0xfe,TYPE_LONG,1,0);
    adopt_open(&ifd,resolution);
    for (u32 i=0;i<nx_u16(old.data);++i) {
        const unsigned char *entry=old.data+2+NX_ENTRY*i;
        const unsigned tag=nx_u16(entry);
        if (tag==0xfe || tag==0x14a || tag==0x8769 || tag==0x11a || tag==0x11b || tag==0x128) continue;
        if (nefx && adopt_raw_tag(tag)) continue;
        adopt_entry(adopt_raw_tag(tag) ? &raw : &ifd,tag,nx_u16(entry+2),nx_u32(entry+4),nx_u32(entry+8));
    }
    subs[1]=nefx ? samples : adopt_close(work,&raw);
    adopt_entry(&ifd,0xfe,TYPE_LONG,1,1);
    adopt_entry(&ifd,0x100,TYPE_LONG,1,MERGE_THUMB_WIDTH);
    adopt_entry(&ifd,0x101,TYPE_LONG,1,MERGE_THUMB_HEIGHT);
    adopt_entry(&ifd,0x102,TYPE_SHORT,3,depth);
    adopt_entry(&ifd,0x103,TYPE_SHORT,1,1);
    adopt_entry(&ifd,0x106,TYPE_SHORT,1,2);
    adopt_entry(&ifd,0x111,TYPE_LONG,1,thumb);
    adopt_entry(&ifd,0x115,TYPE_SHORT,1,3);
    adopt_entry(&ifd,0x116,TYPE_LONG,1,MERGE_THUMB_HEIGHT);
    adopt_entry(&ifd,0x117,TYPE_LONG,1,ADOPT_THUMB);
    adopt_entry(&ifd,0x11c,TYPE_SHORT,1,1);
    if (taken && !nx_entry(ifd.data,0x132)) adopt_entry(&ifd,0x132,TYPE_ASCII,20,taken);
    adopt_entry(&ifd,0x14a,TYPE_LONG,3,adopt_value(work,subs,sizeof(subs)));
    adopt_entry(&ifd,0x8769,TYPE_LONG,1,new_exif);
    const u32 root=adopt_close(work,&ifd);
    return work->filled<ADOPT_VALUES ? root : 0;
}

/* ---- the photo ---- */

/* The layout that dcf_jpeg.c writes: Exif with a thumbnail, the MPF index, the main image,
 * then the 640x424 and the 1620x1080 images. */
static int adopt_layout(struct adopt_work *work,struct adopt_photo *photo)
{
    const u32 size=work->photo[6];
    const unsigned char *data=work->input;
    if (work->photo[7] || size<ADOPT_CHUNK || size>PHOTO_LIMIT ||
        !nx_read(work->photo,0,work->input,ADOPT_CHUNK)) return 0;
    if (data[0]!=0xff || data[1]!=0xd8 || data[2]!=0xff || data[3]!=0xe1) return 0;
    const u32 mpf=4+((u32)data[4]<<8|data[5]);
    if (mpf<PHOTO_EXIF || mpf>ADOPT_CHUNK-PHOTO_MPF-4) return 0;
    const unsigned char *t=data+mpf;
    if (t[0]!=0xff || t[1]!=0xe2 || t[2] || t[3]!=PHOTO_MPF-2 || t[4]!='M' || t[5]!='P' || t[6]!='F' ||
        t[PHOTO_MPF]!=0xff || t[PHOTO_MPF+1]!=0xdb) return 0;
    t+=8;
    const u32 main=nx_u32(t+54),origin=mpf+8;
    photo->header=mpf+PHOTO_MPF;
    photo->small_bytes=nx_u32(t+70);
    photo->small=origin+nx_u32(t+74);
    photo->preview_bytes=nx_u32(t+86);
    photo->preview=origin+nx_u32(t+90);
    if (main<=photo->header || main>size || photo->small!=main || photo->small_bytes<4 ||
        photo->small_bytes>size-main || photo->preview!=main+photo->small_bytes ||
        photo->preview_bytes<4 || photo->preview_bytes!=size-photo->preview) return 0;
    /* The main image without Exif and MPF: zoom reads it only with its tables at the start.
     * The end of the index makes room for a new start marker. */
    photo->header-=2;
    photo->full=main-photo->header;
    for (u32 i=0;i<2;++i)
        if (!nx_read(work->photo,i ? photo->preview : photo->small,work->scan,8) ||
            work->scan[0]!=0xff || work->scan[1]!=0xd8) return 0;
    return 1;
}

/* ---- writing ---- */

static u32 adopt_sum(u32 sum,const unsigned char *data,u32 bytes)
{
    for (u32 i=0;i<bytes;++i) sum=(sum^data[i])*16777619u;
    return sum;
}

static int adopt_flush(struct adopt_work *work)
{
    if (work->checked) work->sum=adopt_sum(work->sum,work->chunk,work->used);
    if (work->used && (adopt_stopped(work) || !nx_write(work->file,work->at,work->chunk,work->used))) return 0;
    work->at+=work->used;
    work->used=0;
    return 1;
}

static int adopt_put(struct adopt_work *work,const unsigned char *data,u32 bytes)
{
    while (bytes) {
        u32 count=ADOPT_CHUNK-work->used;
        if (count>bytes) count=bytes;
        if (data) {
            Z72_CARD_CALL(0x10360facu,void,void *,const void *,u32)(work->chunk+work->used,data,count);
            data+=count;
        } else for (u32 i=0;i<count;++i) work->chunk[work->used+i]=0;
        work->used+=count;
        bytes-=count;
        if (work->used==ADOPT_CHUNK && !adopt_flush(work)) return 0;
    }
    return 1;
}

static int adopt_pad(struct adopt_work *work,u32 offset)
{
    return adopt_put(work,0,offset-work->at-work->used);
}

static int adopt_copy(struct adopt_work *work,u32 *from,u32 offset,u32 bytes,int start)
{
    if (!nx_seek(from,offset)) return 0;
    while (bytes) {
        const u32 count=bytes<ADOPT_CHUNK ? bytes : ADOPT_CHUNK;
        if (!nx_read_current(from,work->input,count)) return 0;
        if (start) { work->input[0]=0xff; work->input[1]=0xd8; start=0; }
        if (!adopt_put(work,work->input,count)) return 0;
        bytes-=count;
    }
    return 1;
}

/* The header with this root directory: the root pointer of a DNG, or the view. */
static int adopt_root(struct adopt_work *work,u32 root)
{
    if (work->view) {
        const u32 mark[4]={VIEW_WORD0,VIEW_WORD1,root,~root};
        for (u32 i=0;i<4;++i) nx_put(work->scan+4*i,mark[i],4);
        return nx_write(work->file,work->view,work->scan,VIEW_BYTES);
    }
    if (!nx_read(work->file,0,work->scan,8) || nx_u32(work->scan)!=0x002a4949u) return 0;
    nx_put(work->scan+4,root,4);
    return nx_write(work->file,0,work->scan,8);
}

/* After an interruption the root may already be in the tail that is about to be rewritten. */
static int adopt_restore(struct adopt_work *work,const struct merge_big_file *file)
{
    if (!nx_open(work->file,file->path)) return 0;
    int ok=!work->file[7] && !adopt_stopped(work) && nx_read(work->file,0,work->scan,8) && nx_u32(work->scan)==0x002a4949u;
    u32 root=nx_u32(work->scan+4);
    if (work->view) {
        work->root=root;
        ok=ok && root>=8 && root<file->size && nx_read(work->file,work->view,work->scan,VIEW_BYTES);
        /* merge_big_file_same has accepted a view here, whole or half written. */
        if (ok && nx_u32(work->scan)==VIEW_WORD0) ok=
            nx_read(work->file,merge_tail_base(file->size)+MERGE_TAIL_SAVED,work->scan,VIEW_BYTES) &&
            nx_write(work->file,work->view,work->scan,VIEW_BYTES);
    } else if (ok && root!=MERGE_ROOT_DIRECTORY)
        ok=merge_tail_root(root,file->size) && root<work->file[6] && adopt_root(work,MERGE_ROOT_DIRECTORY);
    return nx_close(work->file) && ok;
}

/* Appends the tail. Returns the new root, or 0. */
static u32 adopt_append(struct adopt_work *work,const struct merge_big_file *file,
                        const struct adopt_photo *photo,const char *kind,const struct merge_picture *picture)
{
    work->base=merge_tail_base(file->size);
    const u32 thumb=work->base+ADOPT_DIRECTORY,note=thumb+ADOPT_THUMB;
    const u32 jpeg=(note+ADOPT_NOTE+photo->small_bytes+ADOPT_ALIGN-1)&~(ADOPT_ALIGN-1u);
    for (u32 i=0;i<ADOPT_DIRECTORY;++i) work->tail[i]=0;
    work->filled=0;
    if (!nx_open(work->file,file->path)) return 0;
    u32 root=work->file[7] || work->file[6]<file->size || adopt_stopped(work) ? 0 : adopt_directories(work,photo,thumb,note,jpeg,picture);
    if (root && work->view) {
        if (!nx_read(work->file,work->view,work->scan,VIEW_BYTES)) root=0;
        for (u32 i=0;i<VIEW_BYTES;++i) work->tail[MERGE_TAIL_SAVED+i]=work->scan[i];
    }
    adopt_note(work->note,kind,picture->width!=NX_IMAGE_WIDTH,photo->small_bytes,picture->metadata);
    work->at=file->size;
    work->used=0;
    const u32 bytes=photo->preview+photo->preview_bytes-photo->header;
    if (root && !(adopt_pad(work,work->base) && adopt_put(work,work->tail,ADOPT_DIRECTORY) &&
        adopt_put(work,work->thumb,ADOPT_THUMB) && adopt_put(work,work->note,ADOPT_NOTE) &&
        adopt_copy(work,work->photo,photo->small,photo->small_bytes,0) && adopt_pad(work,jpeg) &&
        adopt_copy(work,work->photo,photo->header,bytes,1) && adopt_flush(work))) root=0;
    if (!nx_close(work->file)) root=0;
    return root;
}

/* The directories as the card returns them, then the header. */
static int adopt_commit(struct adopt_work *work,const struct merge_big_file *file,u32 root)
{
    if (!nx_open(work->file,file->path)) return 0;
    int ok=nx_read(work->file,work->base,work->scan,ADOPT_DIRECTORY) &&
        nx_equal(work->scan,work->tail,ADOPT_DIRECTORY) && !adopt_stopped(work) && adopt_root(work,root);
    return nx_close(work->file) && ok;
}

/* 1: this file is on the card, with at least this size when one is given. */
static int adopt_there(const char *path,u32 size)
{
    u32 probe[10];
    if (!card_open(probe,path)) return 0;
    const int there=!size || (!probe[7] && probe[6]>=size);
    (void)card_close(probe);
    return there;
}

static u32 adopt_result(const struct adopt_work *work,u32 otherwise)
{
    return adopt_stopped(work) ? (u32)ADOPT_LATER : otherwise;
}

/* ---- a merged JPEG ---- */

/* The header of the copy, in work->input, for the merged image: the size in Exif, the word
 * that tells it from a copy, and the index of images. */
static int adopt_jpeg_header(struct adopt_work *work,const struct adopt_photo *photo,u32 bytes,
                             const struct merge_picture *picture)
{
    unsigned char *tiff=work->input+12;
    if (nx_u32(tiff)!=0x002a4949u || nx_u32(tiff+4)!=8 || nx_u16(tiff+8)>ADOPT_ENTRIES) return 0;
    const u32 at=nx_tag_value(tiff+8,0x8769,TYPE_LONG);
    if (at<8 || at>ADOPT_EXIF-2 || nx_u16(tiff+at)>(ADOPT_EXIF-2-at)/NX_ENTRY) return 0;
    unsigned char *width=nx_entry(tiff+at,0xa002),*height=nx_entry(tiff+at,0xa003);
    if (!nx_match(width,TYPE_LONG,1) || !nx_match(height,TYPE_LONG,1)) return 0;
    nx_put(width+8,picture->width,4);
    nx_put(height+8,picture->height,4);
    merge_jpeg_quality(tiff,picture->metadata);
    for (u32 i=0;i<MERGED_PHOTO_BYTES;++i) tiff[MERGED_PHOTO_MARK+i]=(unsigned char)merged_photo_mark[i];
    /* The offsets count from the TIFF header of the index. */
    unsigned char *index=work->input+photo->header+2-PHOTO_MPF+8;
    const u32 main=photo->header+2+bytes,origin=photo->header+2-PHOTO_MPF+8;
    nx_put(index+54,main,4);
    nx_put(index+70,photo->small_bytes+ADOPT_JFIF,4);
    nx_put(index+74,main-origin,4);
    nx_put(index+86,photo->preview_bytes+ADOPT_JFIF,4);
    nx_put(index+90,main+photo->small_bytes+ADOPT_JFIF-origin,4);
    return 1;
}

/* A preview with the JFIF segment that playback wants after the start marker. */
static int adopt_preview(struct adopt_work *work,u32 offset,u32 bytes)
{
    static const unsigned char start[2+ADOPT_JFIF]={0xff,0xd8,0xff,0xe0,0,16,'J','F','I','F',0,1,1,0,0,1,0,1,0,0};
    return adopt_put(work,start,sizeof(start)) && adopt_copy(work,work->photo,offset+2,bytes-2,0);
}

/* The new file as the card returns it. */
static int adopt_written(struct adopt_work *work,const char *path)
{
    const u32 size=work->at;
    if (!card_open(work->file,path)) return 0;
    int ok=!work->file[7] && work->file[6]==size && nx_seek(work->file,0);
    u32 sum=2166136261u;
    for (u32 at=0;ok && at<size;at+=ADOPT_CHUNK) {
        const u32 count=size-at<ADOPT_CHUNK ? size-at : ADOPT_CHUNK;
        ok=!adopt_stopped(work) && nx_read_current(work->file,work->input,count);
        if (ok) sum=adopt_sum(sum,work->input,count);
    }
    return card_close(work->file) && ok && sum==work->sum;
}

/* Writes the merged JPEG as a photo to path. Returns 0 on an error, -1 for an unknown copy. */
static int adopt_jpeg_write(struct adopt_work *work,const struct merge_big_file *file,const char *photo_path,
                            const char *path,const struct merge_picture *picture)
{
    struct adopt_photo photo;
    enum { FIRST=12+ADOPT_EXIF };
    if (!card_open(work->photo,photo_path)) return 0;
    int ok=adopt_layout(work,&photo) ? 1 : -1;
    if (ok>0 && !card_open(work->merged,file->path)) ok=0;
    else if (ok>0) {
        /* The 16 bytes of merge_make_unique after the image stay behind. */
        const u32 size=file->size;
        ok=!work->merged[7] && work->merged[6]==size && size>FIRST+18 &&
            nx_read(work->merged,size-18,work->scan,18);
        const u32 end=ok && work->scan[16]==0xff && work->scan[17]==0xd9 ? size : size-16;
        /* adopt_layout read other parts of the copy into the scan buffer only. */
        if (ok) ok=adopt_jpeg_header(work,&photo,end-FIRST,picture) ? 1 : -1;
        if (ok>0) {
            const int created=Z72_CARD_CALL(0x105beb2bu,int,const char *,u32)(path,0);
            ok=created>=0 && !Z72_CARD_CALL(0x105be9ddu,u32,int)(created) && nx_open(work->file,path);
        }
        if (ok>0) {
            work->at=work->used=0;
            work->checked=1;
            work->sum=2166136261u;
            ok=!work->file[6] && !work->file[7] && adopt_put(work,work->input,photo.header+2) &&
                adopt_copy(work,work->merged,FIRST,end-FIRST,0) &&
                adopt_preview(work,photo.small,photo.small_bytes) &&
                adopt_preview(work,photo.preview,photo.preview_bytes) && adopt_flush(work);
            if (!nx_close(work->file)) ok=0;
        }
        if (!card_close(work->merged)) ok=ok<0 ? ok : 0;
    }
    if (!card_close(work->photo) && ok>0) ok=0;
    return ok>0 ? adopt_written(work,path) : ok;
}

/* After a rename that succeeded one failed look is not enough to make a second photo. */
static int adopt_arrived(const char *path,u32 size)
{
    for (u32 i=0;i<3;++i) if (adopt_there(path,size)) return 1;
    return 0;
}

/* The link leads to a photo that this file already wrote: only the delete of the merge failed. */
static int adopt_marked(struct adopt_work *work,const char *path)
{
    if (!card_open(work->photo,path)) return -1;
    int marked=!work->photo[7] && work->photo[6]>12+ADOPT_EXIF ?
        (nx_read(work->photo,12+MERGED_PHOTO_MARK,work->scan,MERGED_PHOTO_BYTES) ? 1 : -1) : 0;
    for (u32 i=0;marked>0 && i<MERGED_PHOTO_BYTES;++i)
        if (work->scan[i]!=(unsigned char)merged_photo_mark[i]) marked=0;
    return card_close(work->photo) ? marked : -1;
}

/* The merge goes. While it cannot be deleted it keeps a link to the new photo, or the next
 * scan would make another photo of it. */
static u32 adopt_jpeg_finish(struct adopt_work *work,const struct merge_big_file *file,u32 id)
{
    if (!adopt_same_card(work)) return ADOPT_RETRY;
    const int left=Z72_CARD_CALL(0x105beb81u,u32,const char *)(file->path) && adopt_there(file->path,0);
    (void)merge_link_drop(file->path,id);
    dng_playback_refresh(work->card,dcim_id_folder(id));
    if (!left) return ADOPT_DONE;
    (void)merge_link_add_new(id,file);
    return ADOPT_RETRY;
}

/* The new file is complete and read back before the copy and the merge go. Between its rename
 * and the last delete the picture is on the card twice, which a power loss can keep. */
static u32 adopt_jpeg_run(struct adopt_work *work,const struct merge_big_file *file,u32 id,
                          const char *photo_path,const struct merge_picture *picture)
{
    /* Playback cannot enlarge an image of the double size. Its copy can be. */
    if (picture->width!=NX_IMAGE_WIDTH) return ADOPT_KEEP;
    const int marked=adopt_marked(work,photo_path);
    if (marked) return marked<0 ? (u32)ADOPT_RETRY : adopt_jpeg_finish(work,file,id);
    char temp[MERGE_LINK_PATH_SIZE];
    u32 length=0;
    for (;file->path[length];++length) temp[length]=file->path[length];
    temp[length]=0;
    temp[length-3]='T';
    temp[length-2]='M';
    temp[length-1]='P';
    /* Only this worker and the merge, which waits, write this name. */
    if (adopt_there(temp,0) && Z72_CARD_CALL(0x105beb81u,u32,const char *)(temp)) return ADOPT_RETRY;
    const int written=adopt_jpeg_write(work,file,photo_path,temp,picture);
    const u32 bytes=work->at;
    u32 kept;
    struct merge_big_file now;
    if (written<=0 || adopt_stopped(work) || !merge_big_file_same(file) ||
        !merge_link_photo(file->path,&kept,&now) || kept!=id ||
        Z72_CARD_CALL(0x105beb81u,u32,const char *)(photo_path)) {
        if (adopt_same_card(work)) (void)Z72_CARD_CALL(0x105beb81u,u32,const char *)(temp);
        return written<0 ? (u32)ADOPT_SKIP : adopt_result(work,ADOPT_RETRY);
    }
    if (!adopt_same_card(work) || Z72_CARD_CALL(0x105beb5bu,u32,const char *,const char *)(temp,photo_path) ||
        !adopt_arrived(photo_path,bytes)) return ADOPT_RETRY;
    return adopt_jpeg_finish(work,file,id);
}

/* ---- one file ---- */

static void adopt_name(char path[ADOPT_PATH+2],const char *extension)
{
    u32 i=0;
    for (;extension[i];++i) path[ADOPT_PATH-3+i]=extension[i];
    path[ADOPT_PATH-3+i]=0;
}

static u32 adopt_run(struct adopt_work *work,const char *path,
                     const struct merge_picture *(*parse)(const char *path))
{
    struct merge_big_file file;
    u32 id;
    char photo_path[96],new_path[ADOPT_PATH+2];
    if (!merge_link_photo(path,&id,&file) || file.size>0x7ff00000u-PHOTO_LIMIT ||
        !nx_photo_path(id,photo_path,".JPG")) return ADOPT_SKIP;
    work->card=dcim_id_card(id);
    work->handle=z72_card_handle(work->card);
    work->generation=z72_card_generation(work->card);
    u32 length=0;
    while (photo_path[length]) ++length;
    if (length!=ADOPT_PATH || photo_path[0]!=path[0]) return ADOPT_SKIP;
    const char *extension=path;
    while (*extension!='.') ++extension;
    ++extension;
    const int jpeg=*extension=='J';
    work->view=*extension=='T' ? VIEW_TIF : *extension=='N' ? VIEW_NEFX : 0;
    work->root=MERGE_ROOT_DIRECTORY;
    work->checked=0;
    if (!jpeg) {
        /* A photo with this number in raw keeps it: both would be one entry in playback. */
        static const char raws[][5]={"NEF","DNG","TIF","NEFX"};
        for (u32 i=0;i<=ADOPT_PATH;++i) new_path[i]=photo_path[i];
        for (u32 i=0;i<sizeof(raws)/sizeof(*raws);++i) {
            adopt_name(new_path,raws[i]);
            if (adopt_there(new_path,0)) return ADOPT_SKIP;
        }
        adopt_name(new_path,extension);
    }
    if (!merge_big_file_same(&file)) return ADOPT_SKIP;
    if (adopt_stopped(work)) return ADOPT_LATER;
    if (!jpeg && !adopt_restore(work,&file)) return ADOPT_RETRY;
    const struct merge_picture *picture=parse(path);
    if (!picture) return ADOPT_SKIP;
    if (jpeg) return adopt_jpeg_run(work,&file,id,photo_path,picture);
    if (!merge_proxy_thumbnail(picture,work->thumb,work->stop)) return adopt_result(work,ADOPT_RETRY);

    struct adopt_photo photo;
    if (!card_open(work->photo,photo_path)) return ADOPT_RETRY;
    const int known=adopt_layout(work,&photo);
    const u32 root=known ? adopt_append(work,&file,&photo,extension,picture) : 0;
    const int closed=card_close(work->photo);
    if (!known) return ADOPT_SKIP;
    if (!root || !closed || !adopt_commit(work,&file,root)) return adopt_result(work,ADOPT_RETRY);

    /* From here on the photo and the merge share a number, as a RAW and JPEG pair does. */
    if (adopt_stopped(work)) return ADOPT_LATER;
    if (Z72_CARD_CALL(0x105beb5bu,u32,const char *,const char *)(path,new_path)) return ADOPT_RETRY;
    const u32 bytes=work->at;
    if (!adopt_there(new_path,bytes)) return ADOPT_RETRY;
    (void)merge_link_forget(path);
    if (adopt_same_card(work) && adopt_there(new_path,bytes))
        (void)Z72_CARD_CALL(0x105beb81u,u32,const char *)(photo_path);
    dng_playback_refresh(dcim_id_card(id),dcim_id_folder(id));
    return ADOPT_DONE;
}

unsigned merge_adopt(const char *path,const struct merge_picture *(*parse)(const char *path),
                     int (*stop_requested)(void))
{
    struct z72_buffer storage={0};
    u32 result=ADOPT_RETRY;
    if (z72_buffer_acquire(&storage,sizeof(struct adopt_work),Z72_LOCAL_ONLY)) {
        struct adopt_work *work=(void *)storage.data;
        work->stop=stop_requested;
        result=adopt_run(work,path,parse);
    }
    z72_buffer_release(&storage);
    return result;
}
