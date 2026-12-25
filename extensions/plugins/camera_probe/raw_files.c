/* SPDX-License-Identifier: MIT */
#include "raw_files.h"

typedef z72_u32 u32;
typedef unsigned char u8;
#define WORD(a) (*(const volatile u32 *)(a))
#define BYTE(a) (*(const volatile u8 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))

enum {
    PEER_EVENT=0x42070001u, CARD_WRITE=3, NEF=1, LOCAL=1, PEER=2,
    REQUEST_READY=0x041b0030u, REQUEST_WRITTEN=0x041b0031u, IMAGE_CLOSED=0x041f0002u,
    CONTEXT_BYTES=0x3400, OWNER_BYTES=0x4f8, REQUEST_BYTES=0x4bdc, MAX_FILE=0x08000000,
    MAIN_PAGES=0xb2b74000u, PEER_PAGES=0xc18e4000u, PEER_WINDOW=0x80000000u,
    FILES=32, PIECES=4, WIRE_WORDS=0x180/4, RECORD_WORDS=14, HEADER_WORDS=22,
    LENS_FILES=5, LENS_WORDS=448/4, EDGE_WORDS=8, HITS=32
};

/* What the TIFF header says, in the order it is printed. */
enum { RAW_IFD, RAW_WIDTH, RAW_HEIGHT, RAW_BITS, RAW_STRIP, RAW_BYTES, CROP_AREA, SENSOR_CROP=CROP_AREA+2,
       RAW_CENTER=SENSOR_CROP+4, RAW_FORMAT, CURVE, FOCAL_35=CURVE+3, ISO, TIFF_WORDS };
/* Memory map entries: header, strip start, strip end, and this processor's view of a companion strip. */
enum { MAP_HEADER, MAP_FIRST, MAP_LAST, MAP_WINDOW, MAPS };

struct raw_file {
    u32 route,id,started,closed;
    u32 record[RECORD_WORDS],headers[HEADER_WORDS],wire[WIRE_WORDS];
    u32 state[PIECES],pieces[PIECES][4];
    u32 tiff[TIFF_WORDS],first[EDGE_WORDS],last[EDGE_WORDS],maps[MAPS];
    u32 written[2];           /* Main route after the write: total, 0x100|result. */
    u32 hit_count,hits[HITS]; /* area<<28 | value<<20 | byte offset, see find_values(). */
};
static struct raw_file files[FILES];
static u32 file_count,busy[PEER+1],skipped;
static struct { u32 id,width,height,words[LENS_WORDS]; } lens[LENS_FILES];
static u32 lens_count;

static u32 page_entry(u32 address) { return WORD(MAIN_PAGES+4u*(address>>20)); }

/* Native heap is always mapped. Image memory is checked section by section. */
static int readable(u32 address,u32 bytes)
{
    if (!bytes || address<0xb0000000u || address>0xffffffffu-bytes) return 0;
    if (address>=0xb1800000u && address+bytes<=0xb5f00000u) return 1;
    for (u32 page=address>>20;page<=(address+bytes-1u)>>20;++page) {
        const u32 entry=page_entry(page<<20)^(page<<20);
        if (entry!=0x14422u && entry!=0x14426u) return 0;
    }
    return 1;
}

static int ram(u32 address,u32 bytes)
{
    return !(address&3u) && address<=0xc0000000u-bytes && readable(address,bytes);
}

/* The peer task owns these. The sizes match the native unpacker. */
static _Alignas(64) u8 peer_wire[0x180],peer_context[CONTEXT_BYTES];
static _Alignas(64) u32 peer_record[RECORD_WORDS],peer_headers[HEADER_WORDS],peer_parts[9];

static u32 clock_ms(void) { return CALL(0x1062e59du,u32,void)(); }

/* Header and strip bytes, from this processor's memory or the companion's.
 * One set for each route keeps the card and notice task stacks small. */
struct source { u32 address,size,peer,at,loaded; _Alignas(8) u8 lane[64]; };
static struct source headers[PEER+1],strips[PEER+1];
static int copy(struct source *s,u32 at,void *out,u32 bytes)
{
    if (at>s->size || bytes>s->size-at) return 0;
    const u32 address=s->address+at;
    u8 *to=out;
    if (!s->peer) {
        /* Never clean or invalidate: the camera may still own dirty lines here. */
        if (s->size>0xffffffffu-s->address || !readable(address,bytes)) return 0;
        for (u32 i=0;i<bytes;++i) to[i]=BYTE(address+i);
        return 1;
    }
    if (s->address<0xc0000000u || s->address>=0xd0000000u || s->size>0xd0000000u-s->address) return 0;
    /* Whole eight-byte lanes. The last block stays, since a directory is read in order. */
    const u32 end=(s->address+s->size+7u)&~7u;
    for (u32 done=0;done<bytes;) {
        const u32 from=address+done;
        if (!s->loaded || from<s->at || from>=s->at+s->loaded) {
            const u32 start=from&~7u;
            u32 count=end-start;
            if (count>sizeof(s->lane)) count=sizeof(s->lane);
            s->loaded=0;
            if (!CALL(0x105bf529u,u32,void *,u32,u32)(s->lane,start,count)) return 0;
            s->at=start;
            s->loaded=count;
        }
        for (u32 i=from-s->at;i<s->loaded && done<bytes;++i) to[done++]=s->lane[i];
    }
    return 1;
}

static u32 number(const u8 *p,u32 bytes)
{
    u32 value=0;
    for (u32 i=0;i<bytes;++i) value|=(u32)p[i]<<(8u*i);
    return value;
}

/* Little-endian directory entry: type, count, and where its value starts. */
static int find(struct source *s,u32 base,u32 ifd,u32 tag,u32 bytes,u32 *where)
{
    u8 entry[12];
    if (!ifd || !copy(s,ifd,entry,2)) return 0;
    const u32 count=number(entry,2);
    for (u32 i=0;i<count && i<128u;++i) {
        if (!copy(s,ifd+2u+12u*i,entry,sizeof(entry))) return 0;
        if (number(entry,2)!=tag) continue;
        *where=bytes<=4u ? ifd+2u+12u*i+8u : base+number(entry+8,4);
        return 1;
    }
    return 0;
}

static u32 value(struct source *s,u32 base,u32 ifd,u32 tag,u32 bytes)
{
    u32 where;
    u8 data[4];
    return find(s,base,ifd,tag,bytes,&where) && copy(s,where,data,bytes) ? number(data,bytes) : 0;
}

static void values(struct source *s,u32 base,u32 ifd,u32 tag,u32 *out,u32 bytes)
{
    u32 where;
    if (find(s,base,ifd,tag,bytes,&where)) copy(s,where,out,bytes);
}

static void read_header(struct raw_file *file,struct source *s)
{
    u8 head[8];
    u32 where,*t=file->tiff;
    if (!copy(s,0,head,sizeof(head)) || number(head,4)!=0x002a4949u) return;
    const u32 root=number(head+4,4),exif=value(s,0,root,0x8769,4);
    if (!find(s,0,root,0x14a,12,&where)) return;
    for (u32 i=0;i<3u && !t[RAW_IFD];++i) {
        if (!copy(s,where+4u*i,head,4)) return;
        const u32 child=number(head,4);
        if (value(s,0,child,0x106,2)==32803u) t[RAW_IFD]=child;
    }
    const u32 raw=t[RAW_IFD];
    if (!raw) return;
    t[RAW_WIDTH]=value(s,0,raw,0x100,4);
    t[RAW_HEIGHT]=value(s,0,raw,0x101,4);
    t[RAW_BITS]=value(s,0,raw,0x102,2);
    t[RAW_STRIP]=value(s,0,raw,0x111,4);
    t[RAW_BYTES]=value(s,0,raw,0x117,4);
    t[FOCAL_35]=value(s,0,exif,0xa405,2);
    t[ISO]=value(s,0,exif,0x8827,2);
    if (find(s,0,exif,0x927c,12,&where)) {
        const u32 note=where+10u,ifd=note+8u;
        values(s,note,ifd,0x45,&t[CROP_AREA],8);
        values(s,note,ifd,0x1b,&t[SENSOR_CROP],14);
        values(s,note,ifd,0x99,&t[RAW_CENTER],4);
        t[RAW_FORMAT]=value(s,note,ifd,0x93,2);
        /* Version, first predictors, and the row where a lossy table changes. */
        if (find(s,note,ifd,0x96,12,&where)) {
            copy(s,where,&t[CURVE],8);
            if ((t[CURVE]&255u)==0x44u) copy(s,where+562u,&t[CURVE+2],2);
        }
    }
    /* Keep one set of lens corrections for each image area. */
    for (u32 i=0;i<lens_count && i<LENS_FILES;++i)
        if (lens[i].width==t[RAW_WIDTH] && lens[i].height==t[RAW_HEIGHT]) return;
    const u32 slot=__atomic_fetch_add(&lens_count,1,__ATOMIC_ACQ_REL);
    if (slot>=LENS_FILES) return;
    values(s,0,raw,0xc7d5,lens[slot].words,sizeof(lens[slot].words));
    lens[slot].id=file->id;
    lens[slot].width=t[RAW_WIDTH];
    lens[slot].height=t[RAW_HEIGHT];
}

/* Where does the camera keep each address and size? Values 0-3 are the piece
 * addresses, 4-7 their totals, 8-11 the totals without padding, 12 the file. */
static void find_values(struct raw_file *file,u32 area,u32 from,u32 bytes)
{
    u32 wanted[3*PIECES+1];
    for (u32 i=0;i<PIECES;++i) {
        const u32 *piece=file->pieces[i],known=file->state[i]==1u;
        wanted[i]=known ? piece[0] : 0;
        wanted[PIECES+i]=known ? piece[1] : 0;
        wanted[2*PIECES+i]=known && piece[2] ? piece[1]-piece[2] : 0;
    }
    wanted[3*PIECES]=file->record[6];
    for (u32 at=0;at<bytes;at+=4u) {
        const u32 word=WORD(from+at);
        for (u32 i=0;word && i<sizeof(wanted)/4u;++i) {
            if (word!=wanted[i]) continue;
            if (file->hit_count<HITS) file->hits[file->hit_count]=area<<28|i<<20|at;
            ++file->hit_count;
        }
    }
}

static u32 map_entry(u32 address,u32 peer)
{
    _Alignas(8) u32 lane[2]={0,0};
    if (!peer) return page_entry(address);
    const u32 at=PEER_PAGES+4u*(address>>20);
    return CALL(0x105bf529u,u32,void *,u32,u32)(lane,at&~7u,8) ? lane[(at>>2)&1u] : 0;
}

/* The camera's own resolver names each piece: address, total, padding, capacity. */
static void read_pieces(struct raw_file *file,u32 record)
{
    const u32 route=file->route,peer=route==PEER;
    struct source *header=&headers[route],*strip=&strips[route];
    header->peer=strip->peer=peer;
    header->address=header->loaded=strip->address=strip->size=strip->loaded=0;
    for (u32 i=0;i<PIECES;++i) {
        const u32 component=CALL(0x104ef019u,u32,u32,u32)(NEF,i);
        file->state[i]=1u+CALL(0x104eefc5u,u32,u32,u32,u32,void *)(NEF,record,component,file->pieces[i]);
        if (file->state[i]!=1u) continue;
        strip->address=file->pieces[i][0];
        strip->size=file->pieces[i][1]-file->pieces[i][2];
        if (header->address) continue;
        header->address=strip->address;
        header->size=strip->size;
    }
    find_values(file,1,file->record[2],CONTEXT_BYTES);
    if (!header->address) return;
    file->maps[MAP_HEADER]=map_entry(header->address,peer);
    read_header(file,header);
    if (strip->size<sizeof(file->first) || strip->size>0xffffffffu-strip->address) return;
    file->maps[MAP_FIRST]=map_entry(strip->address,peer);
    file->maps[MAP_LAST]=map_entry(strip->address+strip->size-1u,peer);
    if (peer) {
        /* No companion image has been read this way before: the window must be mapped. */
        const u32 end=strip->address+strip->size-1u;
        if (strip->address<0xc0000000u || end>=0xd0000000u) return;
        file->maps[MAP_WINDOW]=page_entry(strip->address-PEER_WINDOW);
        if ((file->maps[MAP_WINDOW]&3u)!=2u || (page_entry(end-PEER_WINDOW)&3u)!=2u) return;
    }
    copy(strip,0,file->first,sizeof(file->first));
    copy(strip,strip->size-sizeof(file->last),file->last,sizeof(file->last));
}

static int enter(u32 route)
{
    if (!__atomic_exchange_n(&busy[route],1,__ATOMIC_ACQUIRE)) return 1;
    __atomic_fetch_add(&skipped,1,__ATOMIC_RELAXED);
    return 0;
}

static void leave(u32 route) { __atomic_store_n(&busy[route],0,__ATOMIC_RELEASE); }

static struct raw_file *next_file(u32 route,u32 id)
{
    struct raw_file *file=&files[__atomic_fetch_add(&file_count,1,__ATOMIC_ACQ_REL)%FILES];
    for (u32 i=0;i<sizeof(*file)/4u;++i) ((u32 *)file)[i]=0;
    file->route=route;
    file->id=id;
    file->started=clock_ms();
    return file;
}

/* Companion files: the card task holds the packet until it acknowledges it. */
void probe_raw_peer(u32 event,u32 packet)
{
    if (event!=PEER_EVENT || !ram(packet,16) || WORD(packet)!=CARD_WRITE || BYTE(packet+8) ||
        BYTE(packet+9)!=NEF || !WORD(packet+12)) return;
    if (!enter(PEER)) return;
    /* A failed unpack must not show the previous photo again. */
    for (u32 i=0;i<RECORD_WORDS;++i) ((volatile u32 *)peer_record)[i]=0;
    for (u32 i=0;i<HEADER_WORDS;++i) ((volatile u32 *)peer_headers)[i]=0;
    for (u32 i=0;i<WIRE_WORDS;++i) ((volatile u32 *)peer_wire)[i]=0;
    CALL(0x104ee77bu,u32,u32,void *,void *,void *,void *)(packet+8,peer_wire,peer_record,peer_context,peer_headers);
    struct raw_file *file=next_file(PEER,peer_record[0]);
    for (u32 i=0;i<RECORD_WORDS;++i) file->record[i]=peer_record[i];
    for (u32 i=0;i<HEADER_WORDS;++i) file->headers[i]=peer_headers[i];
    for (u32 i=0;i<WIRE_WORDS;++i) file->wire[i]=WORD((u32)peer_wire+4u*i);
    if (peer_record[2]==(u32)peer_context && peer_record[3]==(u32)peer_headers && peer_record[13]==1u &&
        (peer_record[0]&15u)==NEF) {
        for (u32 i=0;i<3u;++i) peer_parts[i]=WORD((u32)peer_wire+0x120u+4u*i);
        peer_record[4]=(u32)peer_parts;
        read_pieces(file,(u32)peer_record);
    }
    leave(PEER);
}

static void read_local(u32 request,u32 owner,u32 n)
{
    const u32 from=request+n*0xb8u+0x20u;
    struct raw_file *file=next_file(LOCAL,WORD(from));
    for (u32 i=0;i<13u;++i) file->record[i]=WORD(from+4u*i);
    const u32 *record=file->record,context=record[2],parts=record[4];
    if (!ram(context,CONTEXT_BYTES) || !ram(record[3],HEADER_WORDS*4u) || !ram(parts,12) ||
        context!=WORD(owner+0x4f4)) return;
    for (u32 i=0;i<HEADER_WORDS;++i) file->headers[i]=WORD(record[3]+4u*i);
    for (u32 i=0;i<3u;++i) file->wire[i]=WORD(parts+4u*i);
    file->wire[3]=WORD(request+0x360);
    file->wire[4]=BYTE(context+0xe7);
    file->wire[5]=BYTE(context+0x27fa);
    file->wire[6]=WORD(owner+0x41c);
    file->wire[7]=WORD(owner+0x41c+4u*n);
    /* The same conditions as RAW pre-capture, which resolves these pieces too.
     * Its two lease words are only logged: they may be filled in after this notice. */
    if (record[6]<8u || record[6]>MAX_FILE || record[7] || !WORD(parts) || file->wire[3] ||
        file->wire[4] || file->wire[5]) return;
    read_pieces(file,(u32)record);
    find_values(file,2,owner,OWNER_BYTES);
    find_values(file,3,request,REQUEST_BYTES);
}

/* This processor's files. A photo with several files gets one notice for each,
 * highest first, just before the card task writes it. Leave the others alone. */
u32 probe_raw_local(u32 event,u32 request)
{
    if ((event!=REQUEST_READY && event!=REQUEST_WRITTEN) || !ram(request,REQUEST_BYTES)) return 0;
    const u32 count=WORD(request+0x7c),owner=WORD(request+0xc);
    if (event==REQUEST_WRITTEN) {
        if (count>=4u) return 0;
        const u32 from=request+(count+1u)*0xb8u+0x20u,id=WORD(from);
        for (u32 i=0;id && i<FILES;++i) {
            if (files[i].id!=id || files[i].route!=LOCAL || files[i].written[1]) continue;
            files[i].written[0]=WORD(from+0x18);
            files[i].written[1]=0x100u|BYTE(from+0x5c);
        }
        return 0;
    }
    if (WORD(request+4) || !count || count>4u || !ram(owner,OWNER_BYTES)) return 0;
    const u32 id=WORD(request+count*0xb8u+0x20u);
    if ((id&15u)!=NEF || !CALL(0x105094e5u,u32,u32)(id) || !enter(LOCAL)) return 0;
    read_local(request,owner,count);
    leave(LOCAL);
    return 0;
}

u32 probe_raw_closed(u32 event,u32 argument)
{
    if (event==IMAGE_CLOSED && ram(argument,20)) {
        const u32 id=WORD(argument);
        for (u32 i=0;i<FILES;++i)
            if (files[i].id==id && !files[i].closed) files[i].closed=clock_ms();
    }
    return 0;
}

static void hex_line(struct z72_diagnostic_log *log,const char *name,const u32 *words,u32 count)
{
    char line[8*9+1];
    for (u32 at=0;at<count;at+=8u) {
        char *out=line;
        for (u32 i=at;i<count && i<at+8u;++i) {
            if (i>at) *out++=' ';
            for (u32 shift=32;shift;shift-=4u) *out++="0123456789abcdef"[(words[i]>>(shift-4u))&15u];
        }
        *out=0;
        z72_diagnostics_text(log,name,line);
    }
}

u32 probe_raw_files(void) { return __atomic_load_n(&file_count,__ATOMIC_ACQUIRE); }

void probe_raw_collect(struct z72_diagnostic_log *log)
{
    const u32 total=probe_raw_files();
    z72_diagnostics_u32(log,"raw_files",total);
    z72_diagnostics_u32(log,"raw_skipped",skipped);
    for (u32 i=total>FILES ? total-FILES : 0;i<total;++i) {
        const struct raw_file *file=&files[i%FILES];
        z72_diagnostics_u32(log,"file",i);
        hex_line(log,"when",&file->route,4);
        hex_line(log,"record",file->record,RECORD_WORDS);
        hex_line(log,"heads",file->headers,HEADER_WORDS);
        hex_line(log,"wire",file->wire,file->route==PEER ? WIRE_WORDS : 8u);
        hex_line(log,"state",file->state,PIECES);
        hex_line(log,"piece",file->pieces[0],PIECES*4u);
        hex_line(log,"tiff",file->tiff,TIFF_WORDS);
        hex_line(log,"first",file->first,EDGE_WORDS);
        hex_line(log,"last",file->last,EDGE_WORDS);
        hex_line(log,"maps",file->maps,MAPS);
        hex_line(log,"done",file->written,2);
        hex_line(log,"hits",file->hits,file->hit_count<HITS ? file->hit_count : HITS);
        if (file->hit_count>HITS) z72_diagnostics_u32(log,"hits_total",file->hit_count);
    }
    for (u32 i=0;i<lens_count && i<LENS_FILES;++i) {
        hex_line(log,"lens_id",&lens[i].id,3);
        hex_line(log,"lens",lens[i].words,LENS_WORDS);
    }
}
