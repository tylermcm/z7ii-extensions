/* SPDX-License-Identifier: MIT */
/* C 1.70 capture manager. Keep one exposure on the selected accessible
 * card, using the explicit-card allocator also used by screenshots. */
#include "photo_capture_hooks.h"
#include "dcim_index.h"
#include "card_slots.h"

static inline char z72_data_drive(void)
{
    /* C 1.70 Primary slot selection, before the photo router applies backup roles. */
    z72_u32 index=*(const volatile unsigned char *)0xb189dab8u==Z72_CARD_SD ? Z72_CARD_SD : Z72_CARD_CFB;
    char drive=z72_ready_drive(index);
    return drive ? drive : z72_ready_drive(index^1u);
}



enum { SAVED_EVENT=0x041f0002u, NO_FILE=0x043a0084u, CONTEXT_DATE=0x2864 };
struct dcf_file {
    struct { unsigned char *start; u32 size; } parts[2];
    u32 bytes,width,height;
};
static _Alignas(8) unsigned char context[0x2870],base_date[12];
static u32 base_time;
static unsigned char *const photo_date=context+CONTEXT_DATE;
static u32 awaiting,notice_state,notice[5];

static int start_clock(void)
{
    base_time=now();
    if (!CALL(0x103dbfd7u,int,void *,void *)(0,base_date)) return 0;
    u32 year=base_date[0]+256u*base_date[1];
    return year>=1980 && year<=2107 && base_date[2] && base_date[2]<=12 &&
        base_date[3] && base_date[3]<=31 && base_date[4]<24 && base_date[5]<60 &&
        base_date[6]<60 && *(unsigned short *)(base_date+8)<1000;
}

static void frame_clock(u32 stamp)
{
    u32 ms=*(unsigned short *)(base_date+8)+(stamp-base_time)/1000;
    CALL(0x103dc287u,void,const void *,u32,void *)(base_date,ms/1000,photo_date);
    *(unsigned short *)(photo_date+8)=ms%1000;
}

static void exif_date(unsigned char *text,unsigned char *fraction)
{
    const unsigned char positions[]={0,5,8,11,14,17};
    const char layout[]="0000:00:00 00:00:00";
    for (u32 i=0;i<20;++i) text[i]=layout[i];
    for (u32 i=0;i<6;++i) {
        u32 n=i ? photo_date[i+1] : *(unsigned short *)photo_date;
        for (u32 j=i ? 2 : 4;j;--j,n/=10) text[positions[i]+j-1]='0'+n%10;
    }
    u32 ms=*(unsigned short *)(photo_date+8);
    for (u32 j=3;j;--j,ms/=10) fraction[j-1]='0'+ms%10;
    fraction[3]=0;
}

/* The native finalizer passes a stack payload. Hold only our own five
 * words until the closed file has been parsed. Pass other traffic through. */
static int defer_image(u32 event,u32 arg)
{
    u32 id=LOAD(awaiting);
    if (!id || event!=SAVED_EVENT || (arg&3) || arg<0xb0000000u ||
        arg>0xc0000000u-sizeof(notice) || WORD(arg)!=id) return 0;
    u32 expected=0;
    if (__atomic_compare_exchange_n(&notice_state,&expected,1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
        for (u32 i=0;i<5;++i) notice[i]=WORD(arg+4*i);
        STORE(notice_state,2);
    }
    return 1;
}
static const struct z72_photo_capture_events image_events={.defer_image=defer_image};

static int dcf_ready(char drive)
{
    return (drive=='A' || drive=='B') && !z72_photo_powering_off() &&
        !WORD(0xb25519b8u) && !BYTE(0xb1811788u) && !BYTE(0xb181176cu) &&
        z72_photo_capture_hooks_active() && z72_ready_drive(drive-'A')==drive;
}

static int dcf_unused(const char *path)
{
    u32 file[10]={0};
    CALL(0x104d3c01u,void,u32 *,const char *)(file,path);
    u32 result=CALL(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
    if (result==FS_OK) card_close(file);
    return result==NO_FILE;
}

static int dcf_path(u32 id,char *path)
{
    if (dcim_file_path(id,path)!=DCIM_MEDIA_JPEG ||
        path[16]!='\\' || path[25]!='.' || path[29]) return 0;
    u32 folder=0,number=0;
    for (u32 i=0;i<4;++i) {
        if (i<3) {
            if (path[8+i]<'0' || path[8+i]>'9') return 0;
            folder=folder*10+path[8+i]-'0';
        }
        if (path[21+i]<'0' || path[21+i]>'9') return 0;
        number=number*10+path[21+i]-'0';
    }
    return number && number==((id>>5)&0x3fffu) && folder==dcim_id_folder(id);
}

static int write_span(u32 object,unsigned char *p,u32 bytes)
{
    while (bytes) {
        if (z72_photo_powering_off()) return 0;
        u32 n=bytes>65536u ? 65536u : bytes,actual=0;
        u32 part[]={1,(u32)p,n};
        publish(p,n);
        if (CALL(0x10567dadu,u32,u32,void *,u32,u32 *)(object,part,n,&actual)!=FS_OK ||
            actual!=n) return 0;
        p+=n;bytes-=n;
    }
    return 1;
}

/* Until open succeeds, the worker owns the reservation. After open the
 * stock finalizer owns close/rollback, flush, release and the notification. */
static int dcf_commit(u32 id,const struct dcf_file *file,int *opened)
{
    u32 object=CALL(0x10567c09u,u32,u32)(id);
    if (!object) return 0;
    if (CALL(0x10567cafu,u32,u32)(object)!=FS_OK) {
        CALL(0x1056788bu,void,u32)(object);
        return 0;
    }
    *opened=1;
    u32 bytes=0;
    for (u32 i=0;i<2;++i) {
        u32 n=file->parts[i].size;
        if (!n) continue;
        if (!write_span(object,file->parts[i].start,n)) break;
        bytes+=n;
    }
    int ok=bytes==file->bytes && !z72_photo_powering_off();
    _Alignas(8) u32 record[14]={id,0,(u32)context,0,0,0,ok ? bytes : 0};
    STORE(notice_state,0);
    STORE(awaiting,id);
    u32 result=CALL(0x104ef467u,u32,u32,u32,void *)(object,ok ? 0 : 3,record);
    STORE(awaiting,0);
    return !result && ok && LOAD(notice_state)==2;
}

static int dcf_publish(u32 id,const struct dcf_file *jpg)
{
    u32 object=CALL(0x10567c09u,u32,u32)(id);
    if (!object) return 0;
    CALL(0x10567fffu,void,u32)(object);
    CALL(0x1056788bu,void,u32)(object);
    if (CALL(0x1055e1a1u,u32,u32)(id)!=1) return 0;
    /* Playback reads the main size at +12. Leave the thumbnail at +16 alone. */
    object=CALL(0x10567c09u,u32,u32)(id);
    if (object) {
        const u32 info=CALL(0x105294b1u,u32,u32)(object);
        if (info) {
            const u32 dimensions=jpg->width|(jpg->height<<16);
            if (WORD(info+12u)!=dimensions) {
                CALL(0x105295bfu,void,u32,u32)(info,jpg->width);
                CALL(0x105295c9u,void,u32,u32)(info,jpg->height);
                CALL(0x105294b5u,void,u32)(object);
            }
        }
        CALL(0x1056788bu,void,u32)(object);
    }
    z72_photo_publish_image(SAVED_EVENT,(u32)notice);
    return 1;
}

static u32 dcf_save(char drive,const struct dcf_file *jpg)
{
    if (!dcf_ready(drive)) return 0;
    _Alignas(8) u32 plan[10]={1,0,0,0,jpg->bytes},group[7]={0},date[2]={0};
    u32 flags=0;
    if (CALL(0x10509b5bu,u32,void *,const void *)(date,photo_date)) return 0;
    u32 status=CALL(0x10507991u,u32,u32,u32,void *,void *,void *,void *)(
        drive-'A',2,&flags,date,plan,group);
    u32 id=group[2];
    if (status!=FS_OK || group[0]!=1 || group[1]!=1 || (id&15u) ||
        !dcim_card_id(id) || dcim_id_card(id)!=(u32)(drive-'A') ||
        !CALL(0x105094e5u,u32,u32)(id)) return 0;
    int opened=0;
    char path[DCIM_PATH_BYTES]={0};
    if (!dcf_path(id,path) || !dcf_unused(path)) goto cancel;
    path[26]='N';path[27]='E';path[28]='F';
    if (!dcf_unused(path) || !dcf_ready(drive) || !dcf_commit(id,jpg,&opened)) goto cancel;
    return dcf_publish(id,jpg) ? id : 0;
cancel:
    if (!opened) CALL(0x105070fdu,void,u32)(id);
    return 0;
}
