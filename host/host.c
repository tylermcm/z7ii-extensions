/* SPDX-License-Identifier: MIT */
#include "platform.h"
#include "diagnostics.h"
#include "dual_host.h"
#ifdef Z72_CARD_LOADER
#include "card_load_metrics.h"
#include "host_version.h"
#include "card_memory.h"
#include "menu.h"
#endif
#ifdef Z72_CARD_DUAL_PRIVATE
#include "card_slave.h"
#endif
#ifdef Z72_CARD_DEV_PAIR
#include "dev_pair.h"
#endif

#define HEADER Z72_HOST_HEADER
#define MAX_FILE Z72_HOST_MAX_FILE
#ifndef Z72_READ_CHUNK
#define Z72_READ_CHUNK 65536u
#endif
#ifndef Z72_DIRECT_IMAGE_READ
#define Z72_DIRECT_IMAGE_READ 0
#endif
enum { NO_CARD=1, NO_FILE, BAD_SIZE, ALLOC_FAILED, READ_FAILED, CLOSE_FAILED,
       BAD_HEADER, BAD_CRC, BAD_RELOC, MODULE_FAILED, LOADED, APP_TIMEOUT, RESELECT_SLOT };
enum { CFB_SLOT, SD_SLOT };
enum { APP_MENU=1, APP_LIVE_VIEW=3, APP_RUNNING=2 };

#ifdef Z72_CARD_LOADER
#define MAX_MEMORY (Z72_PRIVATE_LOADER_SCRATCH-Z72_PRIVATE_LOADER_BASE)
_Static_assert(((Z72_READ_CHUNK+64u)&~63u)<=Z72_PRIVATE_LOADER_END-Z72_PRIVATE_LOADER_SCRATCH,
               "Card read staging must fit including the EOF byte and cache alignment");

static u8 *private_scratch(void)
{
    const volatile u32 *page_table=(const volatile u32 *)0xb2b74000u;
    u32 ttbr0;
    __asm__ volatile("mrc p15,0,%0,c2,c0,0" : "=r"(ttbr0));
    if ((ttbr0&0xffffc000u)!=(u32)page_table) return 0;
    if (*(const volatile u32 *)0xb18ad8d4u!=Z72_RTOS_HEAP_END) return 0;
    /* Validate the resident image and the staging section within the window. */
    for (u32 page=Z72_PRIVATE_LOADER_BASE>>20;page<(Z72_PRIVATE_LOADER_END>>20);++page)
        if (page_table[page]!=((page<<20)|0x14426u)) return 0;
    return (u8 *)Z72_PRIVATE_LOADER_SCRATCH;
}
#else
#define MAX_MEMORY Z72_HOST_MAX_MEMORY
#endif

#ifndef Z72_CARD_LOADER
static u32 mode(void) { return *(const volatile u8 *)0xb1818d28; }
struct state {
    u32 task[8];
    /* Preserve the observation fields and diagnostics offset used by existing probes. */
    u32 reserved_grid;
    u8 *image;
    u32 memory_size;
    u32 reserved_pending_grid;
    struct load_diagnostics diagnostics;
    struct z72_startup_timing timing;
};
_Static_assert(__builtin_offsetof(struct state, diagnostics)==48, "Diagnostics offset");
#define ANCHOR ((volatile u32 *)0xb18aedb8)
static struct state *current(void)
{
    u32 p=ANCHOR[0];
    if(!p || (p^ANCHOR[1])!=~0u) return 0;
    return (struct state *)p;
}
static u32 grid_table(const u16 *table)
{
    (void)table;
    return 0;
}
static const struct z72_api api = {Z72_ABI, sizeof(api), Z72_TARGET, mode, grid_table};
#endif

static void copy(u8 *dst, const u8 *src, u32 size)
{
    for (u32 i=0; i<size; ++i) dst[i] = src[i];
}

#ifndef Z72_CARD_LOADER
static u8 *aligned_buffer(void *allocation)
{
    return (u8 *)(((u32)allocation+63)&~63u);
}
#endif

#ifndef Z72_CARD_LOADER
static void *timed_allocate(struct load_diagnostics *d, u32 size)
{
    u32 start=tick();
    void *allocation=allocate(size);
    d->allocate_ms+=tick()-start;
    return allocation;
}
#endif

static int read_block(u32 *file, u8 *buffer, u32 count, u32 eof, struct load_diagnostics *d)
{
    u32 capacity=count+eof, actual=0;
    u32 cache_size=(capacity+63)&~63u;
    struct { u32 kind; u8 *buffer; u32 capacity; } request={1,buffer,capacity};
    invalidate(buffer,cache_size);
    u32 start=tick();
    u32 result=FN(0x104d3d83,u32,u32 *,void *,u32,u32 *)(file,&request,capacity,&actual);
#ifdef Z72_DUAL_HOST
    if (!d) {
        invalidate(buffer,cache_size);
        return result==FS_OK && actual==count;
    }
#endif
    d->read_ms+=tick()-start;
    invalidate(buffer,cache_size);
    d->read_rc=result;
    ++d->read_calls;
    d->requested_bytes+=capacity;
    d->actual_bytes+=actual;
    if(capacity>d->max_request_bytes) d->max_request_bytes=capacity;
    if(result==FS_OK && actual==count) return 1;
    ++d->read_failures;
    d->failed_read_rc=result;
    d->failed_read_actual=actual;
    return 0;
}

static u32 checksum(struct load_diagnostics *d, u32 crc, const void *data, u32 size)
{
    u32 start=tick();
    /* C 1.70 reflected IEEE CRC-32 with zlib-compatible incremental state. */
    crc=FN(0x105ad2d3,u32,u32,const void *,u32)(crc,data,size);
    d->crc_ms+=tick()-start;
    return crc;
}

static void executable(u8 *image, u32 size)
{
    /* Clean modified data to PoU before publishing executable code. */
    u32 ctr;
    __asm__ volatile("mrc p15, 0, %0, c0, c0, 1" : "=r"(ctr));
    u32 line=((ctr>>16)&15u)==4 ? 64 : 32;
    for (u32 offset=0; offset<size; offset+=line) {
        u32 p=(u32)image+offset;
        __asm__ volatile("mcr p15, 0, %0, c7, c11, 1" :: "r"(p) : "memory");
    }
    u32 zero=0;
    __asm__ volatile("dsb sy\n mcr p15, 0, %0, c7, c1, 0\n dsb sy\n isb sy"
                     :: "r"(zero) : "memory");
}

/* Stable observation points; they do not write firmware or emulator state. */
#ifndef Z72_CARD_LOADER
__attribute__((noinline)) u32 extension_call(u8 *image, u32 entry)
{
    return ((u32 (*)(const struct z72_api *))((u32)image + entry + 1))(&api);
}
__attribute__((noinline)) void extension_result(u32 status, void *image, u32 result)
{
    __asm__ volatile("" :: "r"(status), "r"(image), "r"(result) : "memory");
}
#endif

struct module {
    void *allocation;
    u8 *image;
    u32 image_size, memory_size, entry;
};

static int valid_header(const u32 *h, u32 size)
{
    u32 image=h[4], bss=h[5], entry=h[6], relocs=h[7];
    if(h[0]!=0x4d32375a || h[1]!=Z72_ABI || h[2]!=Z72_TARGET || h[3]!=size ||
       !image || image%64 || image>size-HEADER || bss>MAX_MEMORY-image ||
       entry%2 || entry>=image || relocs>(size-HEADER-image)/4 ||
       size!=HEADER+image+4*relocs) return 0;
    for(u32 i=9;i<16;++i) if(h[i]) return 0;
    return 1;
}

static u32 read_module(u32 *file, u8 *scratch, u32 size, struct module *m,
                       struct load_diagnostics *d,int check_eof)
{
    if(!read_block(file,scratch,HEADER,0,d)) return READ_FAILED;
    u32 *h=(u32 *)scratch;
    if(!valid_header(h,size)) return BAD_HEADER;
    m->image_size=h[4];
    m->memory_size=h[4]+h[5];
    m->entry=h[6];
    u32 reloc_bytes=4*h[7], expected_crc=h[8];
    h[8]=0;
    u32 crc=checksum(d,0,scratch,HEADER);

#ifdef Z72_CARD_LOADER
    m->image=(u8 *)Z72_PRIVATE_LOADER_BASE;
#else
    m->allocation=timed_allocate(d,m->memory_size+63);
    if(!m->allocation) return ALLOC_FAILED;
    m->image=aligned_buffer(m->allocation);
    if(!m->image || (u32)m->image>~0u-m->memory_size) return ALLOC_FAILED;
#endif

    for(u32 offset=0;offset<m->image_size;) {
        u32 count=m->image_size-offset;
        if(count>Z72_READ_CHUNK) count=Z72_READ_CHUNK;
        u32 eof=check_eof && !reloc_bytes && offset+count==m->image_size;
        u8 *dst=m->image+offset;
        /* Direct targets own whole cache lines. Route the EOF sentinel through scratch. */
        u8 *data=Z72_DIRECT_IMAGE_READ && !eof ? dst : scratch;
        if(!read_block(file,data,count,eof,d)) return READ_FAILED;
        crc=checksum(d,crc,data,count);
        if(data!=dst) {
            u32 start=tick();
            copy(dst,data,count);
            d->image_ms+=tick()-start;
        }
        offset+=count;
    }

    u32 previous=0, bad_reloc=0;
    for(u32 offset=0;offset<reloc_bytes;) {
        u32 count=reloc_bytes-offset;
        if(count>Z72_READ_CHUNK) count=Z72_READ_CHUNK;
        if(!read_block(file,scratch,count,check_eof && offset+count==reloc_bytes,d)) return READ_FAILED;
        crc=checksum(d,crc,scratch,count);
        /* Relocate only private memory, and hash all original bytes even on a bad entry. */
        u32 start=tick();
        for(u32 i=0;!bad_reloc && i<count/4;++i) {
            u32 off=((const u32 *)scratch)[i];
            if(off%4 || off>m->image_size-4 || ((offset || i) && off<=previous)) {
                bad_reloc=1;
                break;
            }
            u32 *word=(u32 *)(m->image+off);
            if(*word>=m->memory_size) {
                bad_reloc=1;
                break;
            }
            *word+=(u32)m->image;
            previous=off;
        }
        d->reloc_ms+=tick()-start;
        offset+=count;
    }
    if(crc!=expected_crc) return BAD_CRC;
    return bad_reloc ? BAD_RELOC : 0;
}

#ifdef Z72_CARD_LOADER
static struct z72_card_load_api card_api;

static struct z72_card_file_reads file_reads(const struct load_diagnostics *d)
{
    return (struct z72_card_file_reads){d->read_ms,d->read_calls,d->read_failures};
}

static u32 load(const char *path,struct load_diagnostics *d,
                u32 offset,u32 span)
{
#else
enum { POLL_MS=20, STARTUP_MS=10000 };

static int foreground_ready(struct load_diagnostics *d)
{
    const volatile u8 *app=(const volatile u8 *)0xb1811e40;
    u32 foreground=app[16];
    if(app[0]!=1 || app[24]!=APP_RUNNING ||
       (foreground!=APP_LIVE_VIEW && foreground!=APP_MENU)) return 0;
    if(d->app_wait_ms==~0u) d->app_wait_ms=tick()-d->started_ms;
    return 1;
}

static int startup_delay(struct load_diagnostics *d, u32 interval)
{
    u32 elapsed=tick()-d->started_ms;
    if(elapsed>=STARTUP_MS) return 0;
    delay(interval<STARTUP_MS-elapsed ? interval : STARTUP_MS-elapsed);
    return 1;
}

static int slot_ready(u32 index);

static u32 load(u32 index, int recheck_cfb, u8 **retained, u32 *module_result, struct load_diagnostics *d)
{
    const char *path=index==SD_SLOT ? "B:\\Z72APP.BIN" : "A:\\Z72APP.BIN";
    d->slot=index;
    const u32 offset=0,span=0;
#endif
    ++d->attempts;
    d->file_bytes=d->read_rc=d->close_rc=0;
    u32 file[10];
    for(u32 i=0;i<10;++i) ((volatile u32 *)file)[i]=0;
    FN(0x104d3c01, void, u32 *, const char *)(file,path);
    u32 start=tick();
    d->open_rc=FN(0x104d3c05, u32, u32 *, u32, u32)(file, 0, 0);
    u32 opened=tick();
    d->open_ms+=opened-start;
#ifndef Z72_CARD_LOADER
    struct z72_startup_timing *timing=&current()->timing;
    if (d->open_rc!=FS_OK) {
        if (!d->open_failures) timing->first_open_error=d->open_rc;
        timing->last_open_error=d->open_rc;
    } else if (d->attempts==d->open_failures+1) {
        timing->first_open_ms=opened-d->started_ms;
    }
#endif
    if (d->open_rc!=FS_OK) {
        ++d->open_failures;
        return NO_FILE;
    }
    const u32 total=file[6],size=span ? span : total;
    u32 status=BAD_SIZE;
    d->file_bytes=size;
    void *scratch=0;
    struct module m={0};
    if (!file[7] && size>=HEADER+2 && size<=MAX_FILE && offset<=total && size<=total-offset) {
#ifdef Z72_CARD_LOADER
        u32 position=~0u;
        if (offset && (!FN(0x104d3d91,int,u32 *,u32,u32,u32 *)(file,offset,0,&position) ||
                       position!=offset)) {
            status=READ_FAILED;
        } else {
            scratch=private_scratch();
            status=scratch ? read_module(file,scratch,size,&m,d,!span) : ALLOC_FAILED;
        }
#else
        scratch=timed_allocate(d,Z72_READ_CHUNK+64+63);
        status=scratch ? read_module(file,aligned_buffer(scratch),size,&m,d,1) : ALLOC_FAILED;
#endif
    }
    start=tick();
    d->close_rc=FN(0x104d3c91,u32,u32 *)(file);
    d->close_ms+=tick()-start;
    if(d->close_rc!=FS_OK) {
        ++d->close_failures;
        status=CLOSE_FAILED;
    }
#ifndef Z72_CARD_LOADER
    if(scratch) release(scratch);
#endif
    if(status) {
        if(m.allocation) release(m.allocation);
        return status;
    }
    start=tick();
    for(u32 i=m.image_size;i<m.memory_size;++i) m.image[i]=0;
    d->bss_ms+=tick()-start;
    start=tick();
    executable(m.image,m.memory_size);
    d->cache_ms+=tick()-start;
    start=tick();
#ifdef Z72_CARD_LOADER
    const struct z72_card_file_reads slave=card_api.slave;
    card_api.main=(struct z72_card_file_reads){
        d->read_ms-slave.read_ms,d->read_calls-slave.read_calls,d->read_failures-slave.read_failures
    };
    d->module_result=((u32 (*)(const struct z72_api *))((u32)m.image+m.entry+1))(&card_api.base);
    d->entry_ms+=tick()-start;
    return d->module_result ? MODULE_FAILED : LOADED;
#else
    /* Never keep an open file or DMA scratch while waiting for the UI. */
    timing->prepared_ms=start-d->started_ms;
    while(!foreground_ready(d)) {
        if(!startup_delay(d,POLL_MS)) {
            release(m.allocation);
            return APP_TIMEOUT;
        }
        ++d->polls;
    }
    /* A: may have mounted while B: was read or waiting for the foreground.
     * Discard the uncalled image before switching. Never hot-swap a live module. */
    if(recheck_cfb && slot_ready(CFB_SLOT)) {
        release(m.allocation);
        return RESELECT_SLOT;
    }
    if(!slot_ready(index)) {
        release(m.allocation);
        return NO_CARD;
    }
    start=tick();
    if(start-d->started_ms>=STARTUP_MS) {
        release(m.allocation);
        return APP_TIMEOUT;
    }
    timing->entry_start_ms=start-d->started_ms;
    *module_result=extension_call(m.image,m.entry);
    d->entry_ms+=tick()-start;
    if(*module_result) {
        /* An ABI 1 entry can fail after registering callbacks outside the host. */
        d->retained_failed_image=(u32)m.image;
        return MODULE_FAILED;
    }
    __asm__ volatile("dmb sy" ::: "memory");
    struct state *s=current();
    s->image=m.image;
    s->memory_size=m.memory_size;
    /* The module and its BSS remain valid until power-off. No hot unload. */
    *retained=m.image;
    return LOADED;
#endif
}

#ifdef Z72_CARD_LOADER
static struct z72_menu_storage failure_menu;

#ifdef Z72_CARD_DUAL_PRIVATE
__attribute__((used,section(".z72_peer"),aligned(64)))
static struct z72_card_slave_file slave_file={.magic=Z72_CARD_SLAVE_MAGIC};

enum { FS_MISSING=0x043a0084u };

static u32 open_card_file(u32 *file,const char *path)
{
    for (u32 i=0;i<10;++i) ((volatile u32 *)file)[i]=0;
    FN(0x104d3c01,void,u32 *,const char *)(file,path);
    return FN(0x104d3c05,u32,u32 *,u32,u32)(file,0,0);
}

static int card_file_missing(const char *path)
{
    u32 file[10];
    u32 result=open_card_file(file,path);
    if (result==FS_OK) FN(0x104d3c91,u32,u32 *)(file);
    return result==FS_MISSING;
}

static int root_slave_missing(u32 status,const char *path,const struct load_diagnostics *d)
{
    if (d->read_calls) return 0;
    if (status==NO_FILE) return d->open_rc==FS_MISSING;
    /* A main-only core can run even if the peer was unavailable before open. */
    return (status==NO_CARD || status==ALLOC_FAILED) && card_file_missing(path);
}

static u32 stage_slave(u32 slot,const char *path,u32 start,u32 span,struct load_diagnostics *d)
{
    u8 *scratch=private_scratch();
    const volatile struct z72_slave_state *state=(const void *)Z72_SLAVE_ALIASED(Z72_SLAVE_STATE);
    const volatile u32 *slave_table=(const void *)Z72_SLAVE_ALIASED(Z72_SLAVE_PRIVATE_TABLE);
    if (!scratch ||
        !z72_card_slave_sections((const volatile u32 *)0xb2b74000u,Z72_SLAVE_ALIASED(Z72_SLAVE_PRIVATE_BASE)))
        return ALLOC_FAILED;
    for (u32 wait=0;;++wait) {
        z72_invalidate_from_poc(state,sizeof(*state));
        if (state->request==Z72_SLAVE_AVAILABLE) break;
        if (wait==100u) return NO_CARD;
        delay(10);
    }
    if (!z72_card_slave_sections(slave_table,Z72_SLAVE_PRIVATE_BASE)) return ALLOC_FAILED;

    u32 file[10];
    d->open_rc=open_card_file(file,path);
    if (d->open_rc!=FS_OK) return NO_FILE;
    const u32 total=file[6],size=span ? span : total;
    u32 status=BAD_SIZE,position=~0u;
    if (!file[7] && size>=HEADER+64u && size<=MAX_FILE && start<=total && size<=total-start) {
        if (start && (!FN(0x104d3d91,int,u32 *,u32,u32,u32 *)(file,start,0,&position) ||
                      position!=start)) {
            status=READ_FAILED;
            goto close;
        }
        const u32 stage=z72_card_stage_address(size);
        u8 *destination=(void *)Z72_SLAVE_ALIASED(stage);
        status=0;
        for (u32 offset=0;offset<size;) {
            u32 count=size-offset;
            if (count>Z72_READ_CHUNK) count=Z72_READ_CHUNK;
            if (!read_block(file,scratch,count,start+offset+count==total,d)) {
                status=READ_FAILED;
                break;
            }
            copy(destination+offset,scratch,count);
            z72_clean_to_poc(destination+offset,count);
            offset+=count;
        }
        if (!status) slave_file.address=stage;
    }
close:
    if (FN(0x104d3c91,u32,u32 *)(file)!=FS_OK) return CLOSE_FAILED;
    if (status) return status;
    slave_file.slot=slot;
    slave_file.bytes=size;
    z72_clean_to_poc(&slave_file,sizeof(slave_file));
    return 0;
}
#endif

static u32 show_failure(u32 a,u32 b,u32 c,u32 d)
{
    (void)a; (void)b; (void)c; (void)d;
    return 0;
}

static void show_load_failure(const char *label)
{
    const struct z72_menu_row row={label,show_failure,0xd7};
    if (!z72_menu_prepare_groups(&failure_menu,&row,1,1))
        z72_menu_publish_rows(&failure_menu,1);
}

static int retry_card_load(int slot,u32 status)
{
    /* An SD open can fail transiently even after r5 has read Z72APP.BIN. */
    return status==READ_FAILED || (slot==Z72_LOAD_SLOT_SD && status==NO_FILE);
}

#ifdef Z72_CARD_DEV_PAIR
static u32 load_pair(int slot,const struct z72_dev_pair *pair,struct load_diagnostics *d,
                     u32 retries,u32 retry_ms)
{
    u32 status=stage_slave(slot,pair->path,Z72_PAIR_HEADER+pair->main_bytes,pair->slave_bytes,d);
    for (u32 retry=0;retry<retries && retry_card_load(slot,status);++retry) {
        delay(retry_ms);
        status=stage_slave(slot,pair->path,Z72_PAIR_HEADER+pair->main_bytes,pair->slave_bytes,d);
    }
    if (!status) {
        card_api.slave=file_reads(d);
        status=load(pair->path,d,Z72_PAIR_HEADER,pair->main_bytes);
        for (u32 retry=0;retry<retries && retry_card_load(slot,status);++retry) {
            delay(retry_ms);
            status=load(pair->path,d,Z72_PAIR_HEADER,pair->main_bytes);
        }
    }
    if (status!=LOADED) {
        slave_file.bytes=0;
        z72_clean_to_poc(&slave_file,sizeof(slave_file));
    }
    return status;
}
#endif

u32 z72_main(const struct z72_api *parent_api)
{
    if (parent_api->abi!=Z72_ABI || parent_api->size<sizeof(*parent_api) ||
       parent_api->target!=Z72_TARGET || z72_host_detect()!=Z72_HOST_R5) return BAD_HEADER;
    const int slot=z72_r4_load_slot();
    if (slot==Z72_LOAD_SLOT_UNKNOWN) return NO_CARD;
    const u32 retries=slot==Z72_LOAD_SLOT_SD ? 10u : 2u;
    const u32 retry_ms=slot==Z72_LOAD_SLOT_SD ? 50u : 100u;
    const char *path=slot==Z72_LOAD_SLOT_SD ? "B:\\Z72MAIN.BIN" : "A:\\Z72MAIN.BIN";
    struct load_diagnostics diagnostics;
    for (u32 i=0;i<sizeof(diagnostics)/4u;++i) ((volatile u32 *)&diagnostics)[i]=0;
    copy((u8 *)&card_api.base,(const u8 *)parent_api,sizeof(*parent_api));
    card_api.base.size=sizeof(card_api);
    card_api.format=Z72_CARD_LOAD_METRICS_V1;
    card_api.chunk_bytes=Z72_READ_CHUNK;
#ifdef Z72_CARD_DEV_PAIR
    z72_dev_boot_init((u32)slot);
    struct z72_dev_pair pair;
    if (z72_dev_take_trial(&pair)) {
        u32 trial=load_pair(slot,&pair,&diagnostics,retries,retry_ms);
        if (trial==LOADED || trial==MODULE_FAILED) {
            z72_dev_boot_result(pair.id,trial==LOADED ? pair.id : 0,trial);
            z72_dev_usb_start(0);
            return 0;
        }
        for (u32 i=0;i<sizeof(diagnostics)/4u;++i) ((volatile u32 *)&diagnostics)[i]=0;
    }
    u32 release=z72_dev_release_at_boot();
    if (release!=Z72_DEV_RELEASE_LEGACY) {
        u32 status=NO_FILE;
        if (release && z72_dev_open_release(release,&pair))
            status=load_pair(slot,&pair,&diagnostics,retries,retry_ms);
        if (status!=LOADED) show_load_failure(release ? "USB: module load failed" : "USB: no modules installed");
        z72_dev_boot_result(0,0,status);
        z72_dev_usb_start(status==LOADED ? 0 : failure_menu.rows);
        return 0;
    }
#endif
    int aspec=0;
#ifdef Z72_CARD_DUAL_PRIVATE
    const char *slave_path=slot==SD_SLOT ? "B:\\Z72SMAIN.BIN" : "A:\\Z72SMAIN.BIN";
    u32 slave_status,retry=0;
    for (;;) {
        slave_status=stage_slave(slot,slave_path,0,0,&diagnostics);
        if (!slave_status) break;
        /* Check for an absent root pair before the SD retry delay. */
        if (!aspec && root_slave_missing(slave_status,slave_path,&diagnostics) && card_file_missing(path)) {
            aspec=1;
            path=slot==SD_SLOT ? "B:\\ASPEC\\COREM.APM" : "A:\\ASPEC\\COREM.APM";
            slave_path=slot==SD_SLOT ? "B:\\ASPEC\\CORES.APM" : "A:\\ASPEC\\CORES.APM";
            if (card_file_missing(slave_path)) {
                /* R5.1 may still start Z72SLV.BIN. Publish no secondary payload. */
                slave_file.bytes=0;
                z72_clean_to_poc(&slave_file,sizeof(slave_file));
                slave_status=0;
                break;
            }
            retry=0;
            continue;
        }
        if (retry>=retries || !retry_card_load(slot,slave_status)) break;
        ++retry;
        delay(retry_ms);
    }
    if (slave_status) {
        const char *label=slave_status==NO_FILE ? (aspec ? "ASPEC: CORES.APM open failed" : "Dual RAM: need Z72SMAIN.BIN") :
            slave_status==NO_CARD ? "Dual RAM: slave loader not ready" :
            slave_status==ALLOC_FAILED ? "Dual RAM: mapping mismatch" : "Dual RAM: slave file failed";
        show_load_failure(label);
#ifdef Z72_CARD_DEV_PAIR
        z72_dev_boot_result(0,0,slave_status);
        z72_dev_usb_start(failure_menu.rows);
        return 0;
#else
        return slave_status;
#endif
    }
#endif
    card_api.slave=file_reads(&diagnostics);
    u32 status=load(path,&diagnostics,0,0);
    for (u32 retry=0;retry<retries && retry_card_load(slot,status);++retry) {
        delay(retry_ms);
        status=load(path,&diagnostics,0,0);
    }
    /* R5 starts the companion on the selected card after this entry returns zero. */
    if (status==LOADED) {
#ifdef Z72_CARD_DEV_PAIR
        z72_dev_boot_result(0,0,status);
        z72_dev_usb_start(0);
#endif
        return 0;
    }
    if (status!=MODULE_FAILED) {
        const char *label=status==NO_FILE ? (aspec ? "ASPEC: need COREM.APM" : "AD loader: need Z72MAIN.BIN") :
            aspec && status!=ALLOC_FAILED ? "ASPEC: COREM.APM invalid" :
            status==ALLOC_FAILED ? "AD loader: mapping mismatch" : "AD loader: file invalid";
        show_load_failure(label);
    }
#ifdef Z72_CARD_DEV_PAIR
    slave_file.bytes=0;
    z72_clean_to_poc(&slave_file,sizeof(slave_file));
    z72_dev_boot_result(0,0,status);
    z72_dev_usb_start(failure_menu.rows);
    return 0;
#else
    return status;
#endif
}
#else
static int slot_ready(u32 index)
{
    void *slot=FN(0x10509395,void *,u32)(index);
    u32 ready=0,answered=0;
    return slot && FN(0x10495c1d,u32,void *,u32,u32 *,u32 *)(slot,0,&ready,&answered)==FS_OK && ready;
}

#ifdef Z72_DUAL_HOST
static const struct z72_slave_state *const slave_state =
    (const void *)(Z72_PEER_BASE + Z72_SLAVE_STATE - 0xc0000000u);

static u8 *slave_destination(u32 request, u32 size)
{
    for (u32 attempt=0; attempt<200; ++attempt) {
        z72_invalidate_from_poc(slave_state,sizeof(*slave_state));
        if (slave_state->request==request) {
            int status=slave_state->status;
            if (status==Z72_SLAVE_RECEIVING) {
                __asm__ volatile("dmb sy" ::: "memory");
                u32 address=slave_state->image;
                if ((address&63) || address<0xc0000000u || address>0xd0000000u-size)
                    return 0;
                return (u8 *)(Z72_PEER_BASE+address-0xc0000000u);
            }
            if (status>0) return 0;
        }
        delay(10);
    }
    return 0;
}

static int copy_slave_file(u32 *file, u8 *destination, u8 *scratch,
                           const struct z72_slave_transfer *transfer)
{
    copy(destination,transfer->header,HEADER);
    z72_clean_to_poc(destination,HEADER);
    for (u32 offset=HEADER; offset<transfer->file_size;) {
        u32 count=transfer->file_size-offset;
        if (count>Z72_READ_CHUNK) count=Z72_READ_CHUNK;
        if (!read_block(file,scratch,count,offset+count==transfer->file_size,0)) return 0;
        copy(destination+offset,scratch,count);
        z72_clean_to_poc(destination+offset,count);
        offset+=count;
    }
    return 1;
}

static void start_slave_module(u32 slot)
{
    z72_invalidate_from_poc(slave_state,sizeof(*slave_state));
    if (slave_state->request!=Z72_SLAVE_AVAILABLE) return;

    u32 file[10];
    for (u32 i=0;i<10;++i) ((volatile u32 *)file)[i]=0;
    FN(0x104d3c01, void, u32 *, const char *)(file, slot==SD_SLOT ? "B:\\Z72SLV.BIN" : "A:\\Z72SLV.BIN");
    if (FN(0x104d3c05,u32,u32 *,u32,u32)(file,0,0)!=FS_OK) return;

    void *allocation=0, *scratch_allocation=0;
    struct z72_slave_transfer *transfer=0;
    int sent=0, copied=0;
    u32 size=file[6];
    if (!file[7] && size>=HEADER+64 && size<=MAX_FILE) {
        allocation=allocate(sizeof(*transfer)+63);
        scratch_allocation=allocate(Z72_READ_CHUNK+64+63);
    }
    if (allocation && scratch_allocation) {
        transfer=(void *)aligned_buffer(allocation);
        u8 *scratch=aligned_buffer(scratch_allocation);
        u32 address=(u32)transfer;
        if (address>=0xb0000000u && address<=0xc0000000u-sizeof(*transfer) &&
            read_block(file,scratch,HEADER,0,0)) {
            transfer->result=Z72_TRANSFER_PENDING;
            transfer->file_size=size;
            transfer->slot=slot;
            copy(transfer->header,scratch,HEADER);
            z72_clean_to_poc(transfer,sizeof(*transfer));
            u32 request=Z72_PEER_BASE+address-0xb0000000u;
            sent=FN(0x10388667,int,u32,u32,u32,const u32 *)(8,Z72_SLAVE_REQUEST,4,&request);
            u8 *destination=sent ? slave_destination(request,size) : 0;
            if (destination) copied=copy_slave_file(file,destination,scratch,transfer);
        }
    }
    u32 closed=FN(0x104d3c91,u32,u32 *)(file);
    if (sent) {
        /* Keep the descriptor live for a late receiver until power-off. */
        transfer->result=copied && closed==FS_OK ? Z72_TRANSFER_DONE : Z72_TRANSFER_ABORTED;
        z72_clean_to_poc(transfer,32);
    } else if (allocation) {
        release(allocation);
    }
    if (scratch_allocation) release(scratch_allocation);
}
#endif

static void worker(void *task)
{
    (void)task;
    struct load_diagnostics *d=&current()->diagnostics;
    d->version=1;
    d->size=sizeof(*d);
    d->slot=SD_SLOT+1;
    d->started_ms=tick();
    u32 status=NO_CARD, result=0;
    u32 retry_read=0;
    u8 *image=0;
    d->app_wait_ms=~0u;
    while(tick()-d->started_ms<STARTUP_MS) {
        ++d->polls;
        int ready=foreground_ready(d);
        /* Prefetch the first readable entry, preferring CFexpress/XQD. */
        const volatile u8 *app=(const volatile u8 *)0xb1811e40;
        if(ready || app[0]!=1 || !app[16] || app[16]==APP_LIVE_VIEW || app[16]==APP_MENU) {
            int tried_cfb=0;
            for(int index=CFB_SLOT;index<=SD_SLOT;++index) {
                if(!slot_ready(index)) continue;
                if(!d->attempts) {
                    u32 elapsed=tick()-d->started_ms;
                    current()->timing.first_ready_ms=elapsed;
                    if(ready) d->card_wait_ms=elapsed-d->app_wait_ms;
                }
                d->read_retries+=retry_read;
                retry_read=0;
                if(index==CFB_SLOT) tried_cfb=1;
                status=load(index,index==SD_SLOT && !tried_cfb,&image,&result,d);
                if(status==READ_FAILED) retry_read=1;
                if(status!=NO_FILE || tick()-d->started_ms>=STARTUP_MS) break;
            }
            if(status==RESELECT_SLOT) {
                status=NO_CARD;
                continue;
            }
            if(status!=NO_CARD && status!=NO_FILE && status!=READ_FAILED) break;
        }
        u32 interval=POLL_MS;
        if(status==NO_FILE) interval=d->open_failures<=4 ? POLL_MS : d->open_failures<=12 ? 50 : 100;
        if(status==READ_FAILED) interval=100;
        if(!startup_delay(d,interval)) break;
    }
    d->elapsed_ms=tick()-d->started_ms;
    if(d->app_wait_ms==~0u) d->app_wait_ms=d->elapsed_ms;
    if(!d->attempts) d->card_wait_ms=d->elapsed_ms-d->app_wait_ms;
    d->module_result=result;
    __asm__ volatile("dmb sy" ::: "memory");
    d->status=status;
    extension_result(status,image,result);
#ifdef Z72_DUAL_HOST
    if (status==LOADED) start_slave_module(d->slot);
#endif
    /* Native tk_ext_tsk makes this task dormant; its stack is kept until reboot. */
    for(;;) FN(0x101045f1,void,void)();
}

/* Called once by the original AUTOOP initialization, without changing inputs. */
void extension_boot(void)
{
    FN(0x104e0695,void,void)();
    if(current()) return;
    struct state *s=allocate(sizeof(*s));
    if(!s) return;
    for(u32 i=0;i<sizeof(*s)/4;++i) ((volatile u32 *)s)[i]=0;
    _Alignas(4) u8 descriptor[28];
    const u8 *original=FN(0x103d3dff,const u8 *,u32)(0x10005);
    copy(descriptor,original,sizeof(descriptor));
    descriptor[0]=1;
    *(u32 *)(descriptor+8)=8192;
    *(u16 *)(descriptor+26)=0;
    FN(0x103dc46b,int,void *,void (*)(void *),void *)(s,worker,descriptor);
    if((int)s->task[0]<=0) { release(s); return; }
    ANCHOR[0]=(u32)s;
    ANCHOR[1]=~(u32)s;
    __asm__ volatile("dmb sy" ::: "memory");
    FN(0x103606df,int,void *)(s);
}
#endif
