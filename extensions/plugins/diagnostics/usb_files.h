/* SPDX-License-Identifier: MIT */
/* PTP command parameters carry 12 path bytes per transaction. No file handle
 * persists across requests. Only the PTP task owns this session's path. */
typedef unsigned long long u64;
static char remote_path[264];
static u32 path_bytes;

static void clear_path(void)
{
    path_bytes=0;
    remote_path[0]=0;
}

static int card_path(void)
{
    if (path_bytes<4 || remote_path[path_bytes-1] ||
        (remote_path[0]!='A' && remote_path[0]!='B') ||
        remote_path[1]!=':' || remote_path[2]!='\\') return 0;
    u32 start=3;
    for (u32 i=3;i<path_bytes;++i) {
        unsigned char c=remote_path[i];
        if (!c || c=='\\') {
            if ((c && i==start) || (i-start==1 && remote_path[start]=='.') ||
                (i-start==2 && remote_path[start]=='.' && remote_path[start+1]=='.')) return 0;
            start=i+1;
        } else if (c<32 || c==':' || c=='/' || c=='*' || c=='?') return 0;
    }
    return 1;
}

static u32 path_part(const u32 *packet)
{
    if (!packet[4]) clear_path();
    if (packet[4]!=path_bytes || (path_bytes && !remote_path[path_bytes-1])) {
        clear_path();
        return LOG_IO;
    }
    const char *bytes=(const void *)(packet+5);
    for (u32 i=0;i<12;++i) {
        remote_path[path_bytes++]=bytes[i];
        if (!bytes[i]) {
            if (path_bytes>256 || !card_path()) {
                clear_path();
                return LOG_IO;
            }
            break;
        }
    }
    return LOG_OK;
}

/* The scanner supplies a UTF-16 name, short alias and 64-bit file size.
 * Return complete entries only, with an ordinal for the next page. */
static struct log_reply *page;
static u32 ordinal,directory_flag;
static u32 directory_entries(const struct settings_directory_entry *entries,u32 count)
{
    for (u32 i=0;i<count;++i) {
        const struct settings_directory_entry *e=entries+i;
        if ((e->attributes&8) || (e->attributes&16)!=directory_flag || ordinal++<page->index) continue;
        u32 length=0;
        while (length<255 && e->name[length]) ++length;
        u32 bytes=24+length*2;
        if (page->count+bytes>FILE_CHUNK) {
            page->more=1;
            return 1;
        }
        unsigned char *dest=page->data+page->count;
        dest[0]=e->attributes;
        dest[1]=(unsigned char)length;
        for (u32 j=0;j<8;++j) dest[2+j]=((const unsigned char *)e)[0x218+j];
        for (u32 j=0;j<14;++j) dest[10+j]=(unsigned char)e->alias[j];
        for (u32 j=0;j<length*2;++j) dest[24+j]=((const unsigned char *)e->name)[j];
        page->count+=bytes;
        ++page->total;
    }
    return 0;
}

static u32 file_request(const u32 *packet,struct log_reply *out)
{
    out->kind=out->offset=0;
    if (packet[3]==PATH_PART) return path_part(packet);
    if (!card_path()) return LOG_IO;
    if (packet[3]==DIRECTORY) {
        if (remote_path[path_bytes-2]!='\\') return LOG_IO;
        if (path_bytes>4 && !CALL(0x104d3ef1u,u32,const char *)(remote_path)) return LOG_ABSENT;
        typedef u32 (*callback)(const struct settings_directory_entry *,u32);
        page=out;
        ordinal=0;
        /* C 1.70 switches to a directory scan when bit 4 is set. Some
         * directories also match the file scan. Give each entry one owner. */
        u32 rc=FILE_OK;
        for (directory_flag=0;directory_flag<=16;directory_flag+=16) {
            rc=CALL(0x104d3e93u,u32,const char *,u32,callback,u32)(
                remote_path,0x27u|directory_flag,directory_entries,0xf00u);
            if (out->more || (rc!=FILE_OK && rc!=FILE_MISSING)) break;
        }
        page=0;
        return rc==FILE_OK || rc==FILE_MISSING || out->more ? LOG_OK : LOG_IO;
    }
    u32 file[10]={0};
    CALL(0x104d3c01u,void,u32 *,const char *)(file,remote_path);
    u32 rc=CALL(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
    if (rc!=FILE_OK) return rc==FILE_MISSING ? LOG_ABSENT : LOG_IO;
    u64 total=((u64)file[7]<<32)|file[6],offset=((u64)packet[5]<<32)|packet[4],position=0;
    out->total=file[6];
    out->total_high=file[7];
    out->offset=packet[4];
    out->offset_high=packet[5];
    u64 available=offset<total ? total-offset : 0;
    out->count=available>packet[6] ? packet[6] : (u32)available;
    int ok=!out->count ||
        ((!offset || (CALL(0x104d3dadu,int,u32 *,u64,u32,u64 *)(file,offset,0,&position) && position==offset)) &&
         card_read(file,out->data,sizeof(out->data),out->count,offset+out->count==total));
    return card_close(file) && ok ? LOG_OK : LOG_IO;
}
