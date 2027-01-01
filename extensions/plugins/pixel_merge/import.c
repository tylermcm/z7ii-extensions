/* SPDX-License-Identifier: MIT */
#include "import.h"
#include "import_platform.h"
#include "adopt.h"
#include "link.h"
#include "link_platform.h"
#include "merged_file.h"
#include "metadata_fields.h"
#include "proxy.h"
#include "card_directory.h"
#include "dcf_jpeg.h"
#include "delete_hooks.h"
#include "diagnostics.h"
#include "nef_file.h"

typedef z72_u32 u32;
#define LOAD(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
#define STORE(x,v) __atomic_store_n(&(x),v,__ATOMIC_RELEASE)

/* One call of merge_import_step is one tick of the link worker, 250 ms. */
enum {
    IMPORT_SETTLE=20,           /* idle ticks before the first import */
    IMPORT_PAUSE=4,             /* between two photos */
    IMPORT_BACKOFF=120,         /* after a failure that may pass */
    IMPORT_CONFIRM=240,         /* before a missing linked photo is believed */
    IMPORT_TRIES=3,
    IMPORT_CANCELS=32,          /* saves interrupted without a photo in between */
    IMPORT_BATCH=16,
    IMPORT_SKIPS=64
};
enum { IMPORT_NONE, IMPORT_LIST, IMPORT_CATALOG, IMPORT_FULL, IMPORT_READ, IMPORT_FILE, IMPORT_INDEX,
       IMPORT_MEMORY, IMPORT_DECODE, IMPORT_WRITER, IMPORT_LINK, IMPORT_ADOPT };
enum { FILE_DONE, FILE_LATER, FILE_RETRY, FILE_SKIP, FILE_FULL, FILE_HALT, FILE_KEEP };

/* A key orders the files of a card: the number, then the extension. */
static const char extensions[][5]={"DNG","JPG","NEFX","TIF"};

static struct {
    u32 handle,generation,cursor,pending;
    u32 age,later;              /* ticks since the card came; a file waits for IMPORT_CONFIRM */
    char drive;
} cards[2];
static struct { u32 card,key,photo; } skips[IMPORT_SKIPS];    /* photo: it may have one without a link */
static u32 skip_count,delay,finished,touched,halted,wanted,adopted;
static u32 tries,tried_key,cancels;
static u32 found,imported,skipped,failure,camera;
/* The snapshot of the save in progress. */
static u32 save_touched,save_deletes,save_stopped;
/* merge_import_all: who may stop it, and what it reports. All 0 in the background. */
static int (*asked_stop)(void);
static void (*asked_report)(unsigned number,unsigned total,unsigned percent);
static void (*asked_parallel)(void (*run)(void *,unsigned),void *arg);
static u32 asked_number,asked_total;
static struct merge_import_total asked_last;
static u32 looked;          /* the link worker has looked at the slots */

/* ---- the directory ---- */

/* The smallest keys at or above `from`. */
static struct { u32 from,count,more,keys[IMPORT_BATCH]; } batch;

/* Exactly PSnnnnnn.EXT. Returns the key plus one, or 0. */
static u32 name_key(const struct directory_entry *entry)
{
    char name[14];
    const u32 n=directory_name(entry,name,sizeof(name));
    if (n<12 || name[0]!='P' || name[1]!='S' || name[8]!='.') return 0;
    u32 number=0;
    for (u32 i=2;i<8;++i) {
        if (name[i]<'0' || name[i]>'9') return 0;
        number=number*10+(u32)(name[i]-'0');
    }
    for (u32 e=0;e<sizeof(extensions)/sizeof(*extensions);++e) {
        u32 i=0;
        while (extensions[e][i] && name[9+i]==extensions[e][i]) ++i;
        if (!extensions[e][i] && !name[9+i]) return number*4+e+1;
    }
    return 0;
}

static u32 collect_names(const struct directory_entry *entries,u32 count)
{
    for (u32 i=0;i<count;++i) {
        if (entries[i].attributes&(CARD_DIRECTORY_FOLDER|CARD_DIRECTORY_LABEL)) continue;     /* directories and labels */
        u32 key=name_key(&entries[i]);
        if (!key || --key<batch.from) continue;
        u32 at=batch.count;
        while (at && batch.keys[at-1]>key) --at;
        if (at==IMPORT_BATCH) { batch.more=1; continue; }
        if (batch.count==IMPORT_BATCH) batch.more=1;
        else ++batch.count;
        for (u32 n=batch.count-1;n>at;--n) batch.keys[n]=batch.keys[n-1];
        batch.keys[at]=key;
    }
    return 0;
}

static void directory_path(char path[MERGE_LINK_PATH_SIZE],char drive)
{
    static const char tail[]=":\\Synthesis\\";
    path[0]=drive;
    for (u32 i=0;i<sizeof(tail);++i) path[1+i]=tail[i];
}

/* 1: listed, or there is no such directory. 0: the listing failed. */
static int list_files(char drive,u32 from)
{
    char path[MERGE_LINK_PATH_SIZE];
    directory_path(path,drive);
    batch.from=from;
    batch.count=batch.more=0;
    return directory_list(path,collect_names);
}

static void file_path(char path[MERGE_LINK_PATH_SIZE],char drive,u32 key)
{
    directory_path(path,drive);
    char *name=path+13;
    *name++='P';
    *name++='S';
    u32 number=key>>2;
    for (u32 power=100000;power;power=power==100000 ? 10000 : power==10000 ? 1000 :
             power==1000 ? 100 : power==100 ? 10 : power==10 ? 1 : 0) {
        char digit='0';
        while (number>=power) { number-=power; ++digit; }
        *name++=digit;
    }
    *name++='.';
    const char *extension=extensions[key&3u];
    while ((*name++=*extension++)) {}
}

/* ---- files not to try again ---- */

static int path_key(const char *path,u32 *card,u32 *key)
{
    struct directory_entry entry;
    u32 n=0;
    entry.name[0]=0;
    for (;n<sizeof(entry.alias)-1 && path[13+n];++n) entry.alias[n]=path[13+n];
    entry.alias[n]=0;
    *card=(u32)(path[0]-'A');
    *key=name_key(&entry);
    if (!*key || *card>1) return 0;
    --*key;
    return 1;
}

static int skip_listed(u32 card,u32 key)
{
    for (u32 i=0;i<skip_count;++i)
        if (skips[i].card==card && skips[i].key==key) return 1;
    return 0;
}

/* A full list keeps what it has: a later file is read again after the next event only. */
static void skip_add(u32 card,u32 key,u32 photo)
{
    if (skip_listed(card,key)) return;
    ++skipped;
    if (skip_count==IMPORT_SKIPS) return;
    skips[skip_count].card=card;
    skips[skip_count].photo=photo;
    skips[skip_count++].key=key;
}

/* The files that failed before a photo was written may be tried again. */
static void skip_retry(u32 card)
{
    for (u32 i=skip_count;i--;)
        if (skips[i].card==card && !skips[i].photo) skips[i]=skips[--skip_count];
}

static void skip_drop(u32 card,u32 key,int whole_card)
{
    for (u32 i=skip_count;i--;)
        if (skips[i].card==card && (whole_card || skips[i].key==key)) skips[i]=skips[--skip_count];
}

void merge_import_skip(const char *path)
{
    u32 card,key;
    if (path_key(path,&card,&key)) skip_add(card,key,1);
}

void merge_import_forget(const char *path)
{
    u32 card,key;
    if (path_key(path,&card,&key)) skip_drop(card,key,0);
}

void merge_import_wake(void) { __atomic_store_n(&wanted,1,__ATOMIC_RELEASE); }

/* The shutter input dispatcher also runs a timer callback about ten times a second, so
 * only a half or full press counts. */
void merge_import_touch(u32 event)
{
    enum { HALF_DOWN=0x1022aa83u, FULL_DOWN=0x1022aa5du };
    if (event!=HALF_DOWN && event!=FULL_DOWN) return;
    __atomic_add_fetch(&touched,1,__ATOMIC_RELEASE);
}

/* ---- one file ---- */

static struct merged_scratch parse_scratch;
static struct merge_metadata metadata;
static struct merge_picture picture;
static struct dcf_jpeg_state state;

/* The shutter, a delete, a merge or anything else the camera starts stops the save. A stop
 * lasts until the next attempt: a passing one must not look like a failure of the writer. */
static int import_stop(void)
{
    if (save_stopped) return 1;
    save_stopped=1;
    if (asked_stop) {
        if (link_powering_off() || asked_stop() || merge_link_delete_count()!=save_deletes) return 1;
        save_stopped=0;
        return 0;
    }
    if (!merge_auto_import_enabled() || LOAD(touched)!=save_touched || merge_link_delete_count()!=save_deletes ||
        link_merge_waiting() || merge_link_import_blocked() ||
        dcf_jpeg_wanted() || import_camera_busy()) return 1;
    save_stopped=0;
    import_stay_awake();
    return 0;
}

struct import_file { u32 handle[10]; };

static int import_read(void *context,u32 offset,unsigned char *data,u32 bytes)
{
    struct import_file *file=context;
    return nx_read(file->handle,offset,data,bytes);
}

/* 1, 0 for another kind of file, -1 for a read error. */
static int parse_file(const char *path)
{
    struct import_file file;
    if (!card_open(file.handle,path)) return -1;
    int result=0;
    if (!file.handle[7]) {
        const struct merged_file source={import_read,&file,file.handle[6]};
        result=merged_file_parse(&source,path,&picture,&metadata,&parse_scratch);
    }
    if (!card_close(file.handle)) result=-1;
    return result;
}

static int read_picture(const char *path)
{
    const int parsed=parse_file(path);
    for (u32 i=0;i<sizeof(picture.path);++i) picture.path[i]=i<MERGE_LINK_PATH_SIZE ? path[i] : 0;
    picture.metadata=&metadata;
    return parsed;
}

static u32 result(u32 stage,u32 action)
{
    failure=stage;
    return action;
}

/* The photo is the longer half of the work on one file. */
enum { PHOTO_SHARE=70 };
static void photo_progress(unsigned percent)
{
    asked_report(asked_number,asked_total,percent>=100 ? PHOTO_SHARE : (percent*PHOTO_SHARE*41u)>>12);
}

static u32 import_file(const char *path,u32 card,u32 key)
{
    struct merge_big_file big;
    if (!merge_big_file_identify(path,&big)) return result(IMPORT_READ,FILE_RETRY);
    const int parsed=read_picture(path);
    if (parsed<0) return result(IMPORT_READ,FILE_RETRY);
    if (!parsed) return result(IMPORT_FILE,FILE_SKIP);
    if (import_stop()) return FILE_LATER;
    /* Never save a photo that could not be linked. */
    if (!merge_link_probe())
        return link_powering_off() || import_camera_busy() ? FILE_LATER : result(IMPORT_INDEX,FILE_HALT);

    const u32 status=merge_proxy_publish(&picture,import_stop,&state,
                                         asked_report ? photo_progress : 0,asked_parallel);
    if (!status) {
        cancels=0;
        if (!merge_link_add_new(state.id,&big)) {
            skip_add(card,key,1);
            return result(IMPORT_LINK,FILE_HALT);
        }
        ++imported;
        return FILE_DONE;
    }
    /* The writer may have left the photo on the card: no second try. */
    if (status==PROXY_WRITER && (state.stage==DCF_JPEG_FINALIZE || state.stage==DCF_JPEG_METADATA))
        return result(IMPORT_WRITER,FILE_SKIP);
    /* A save abandoned after its reservation uses up a photo number. */
    if (status==PROXY_CANCELLED && !state.id) return FILE_LATER;
    if (status==PROXY_CANCELLED)
        return ++cancels<IMPORT_CANCELS ? FILE_LATER : result(IMPORT_WRITER,FILE_HALT);
    if (status==PROXY_MEMORY) return result(IMPORT_MEMORY,FILE_RETRY);
    if (status==PROXY_FORMAT) return result(IMPORT_DECODE,FILE_SKIP);
    return result(status==PROXY_READ ? IMPORT_DECODE : IMPORT_WRITER,FILE_RETRY);
}

static const struct merge_picture *adopt_picture(const char *path)
{
    return read_picture(path)==1 ? &picture : 0;
}

/* Only the job that just committed this file still has the original NEF
 * metadata. Keep the file reader's checks and pixel layout for the thumbnail. */
static const struct merge_picture *current_picture(const char *path)
{
    const struct merge_picture *current=merge_picture_last();
    if (!current || current->path!=path || !adopt_picture(path)) return 0;
    picture.metadata=current->metadata;
    return &picture;
}

/* The merge worker still owns the encoder and the link worker is excluded.
 * If playback cannot take this format, the linked JPEG remains usable. */
void merge_import_current(const char *path,int (*stop_requested)(void))
{
    if (merge_adopt_ready() && !stop_requested() && import_usb_state()!=IMPORT_USB_HOST &&
        merge_adopt(path,current_picture,stop_requested)==ADOPT_DONE) ++adopted;
}

/* A merged file with its photo: it becomes the photo. */
static u32 adopt_file(const char *path)
{
    const u32 done=merge_adopt(path,adopt_picture,import_stop);
    if (done==ADOPT_DONE) { ++adopted; return FILE_DONE; }
    if (done==ADOPT_LATER) return FILE_LATER;
    if (done==ADOPT_KEEP) return FILE_KEEP;
    return result(IMPORT_ADOPT,done==ADOPT_RETRY ? FILE_RETRY : FILE_SKIP);
}

static void rescan(u32 card)
{
    cards[card].pending=1;
    cards[card].cursor=cards[card].later=0;
}

/* The next files of one card, up to the first that needs a photo. Returns the ticks to
 * wait before the next call. */
static u32 import_card(u32 card)
{
    const char drive=cards[card].drive;
    if (!list_files(drive,cards[card].cursor)) {
        failure=IMPORT_LIST;
        if (++tries<IMPORT_TRIES) return IMPORT_BACKOFF;
        cards[card].pending=0;
        tries=0;
        return IMPORT_PAUSE;
    }
    for (u32 i=0;i<batch.count;++i) {
        const u32 key=batch.keys[i];
        cards[card].cursor=key;
        if (skip_listed(card,key)) { cards[card].cursor=key+1; continue; }
        char path[MERGE_LINK_PATH_SIZE];
        file_path(path,drive,key);
        const int present=merge_link_present(path);
        if (present==-2 && cards[card].age<IMPORT_CONFIRM) {
            /* The catalogue may still be filling after power-up. */
            cards[card].later=1;
            cards[card].cursor=key+1;
            continue;
        }
        const int adopt=present==1 && merge_adopt_ready();
        if (present && present!=-2 && !adopt) {
            if (present<0) failure=IMPORT_CATALOG;      /* cannot tell: leave the file */
            cards[card].cursor=key+1;
            continue;
        }
        if (tried_key!=key*2+card) { tried_key=key*2+card; tries=0; ++found; }
        if (!adopt && !merge_link_make_room()) {
            failure=IMPORT_FULL;
            cards[0].pending=cards[1].pending=0;
            return IMPORT_PAUSE;
        }
        const u32 action=adopt ? adopt_file(path) : import_file(path,card,key);
        if (action==FILE_LATER) return IMPORT_SETTLE*(1u+(cancels<11u ? cancels : 11u));
        if (action==FILE_HALT) { halted=1; return IMPORT_PAUSE; }
        if (action==FILE_RETRY && ++tries<IMPORT_TRIES) return IMPORT_BACKOFF;
        if (action==FILE_SKIP) skip_add(card,key,failure==IMPORT_WRITER);
        else if (action==FILE_RETRY) ++skipped;
        tries=0;
        tried_key=~0u;
        /* The new photo of a merged file gives way to that file in the next turn. */
        cards[card].cursor=action==FILE_DONE && !adopt && merge_adopt_ready() ? key : key+1;
        return IMPORT_PAUSE;
    }
    if (batch.more) return 0;
    if (cards[card].later) {
        rescan(card);
        return IMPORT_BACKOFF;
    }
    cards[card].pending=0;
    return 0;
}

void merge_import_step(void)
{
    if (link_powering_off() || !merge_link_import_ready()) return;
    for (u32 card=0;card<2;++card) {
        const char drive=link_ready_drive(card);
        const u32 handle=z72_card_handle(card),generation=z72_card_generation(card);
        const int replaced=handle!=cards[card].handle || generation!=cards[card].generation;
        if (cards[card].age<IMPORT_CONFIRM) ++cards[card].age;
        if (drive==cards[card].drive && !replaced) continue;
        cards[card].drive=drive;
        cards[card].handle=handle;
        cards[card].generation=generation;
        cards[card].pending=cards[card].age=0;
        halted=cancels=0;
        if (replaced) skip_drop(card,0,1);
        if (drive && merge_auto_import_enabled()) rescan(card);
        delay=IMPORT_SETTLE;
        tried_key=~0u;
    }
    STORE(looked,1);
    if (!merge_auto_import_enabled()) {
        cards[0].pending=cards[1].pending=0;
        return;
    }
    if (halted) return;
    if (finished!=merge_link_finished() || __atomic_exchange_n(&wanted,0,__ATOMIC_ACQUIRE)) {
        finished=merge_link_finished();
        for (u32 card=0;card<2;++card)
            if (cards[card].drive) rescan(card);
    }
    if (!cards[0].pending && !cards[1].pending) return;
    camera=import_camera_busy();
    if (camera || link_merge_waiting() || merge_link_import_blocked()) {
        if (delay<IMPORT_SETTLE) delay=IMPORT_SETTLE;
        return;
    }
    if (delay) { --delay; return; }
    merge_link_hold(1);
    /* Pairs with a merge worker that looked before the hold. */
    if (!link_merge_waiting()) {
        save_touched=LOAD(touched);
        save_deletes=merge_link_delete_count();
        save_stopped=0;
        delay=import_card(cards[0].pending ? 0u : 1u);
    }
    merge_link_hold(0);
}

/* ---- all at once ---- */

int merge_import_ready(void)
{
    if (!merge_link_import_ready() || !LOAD(looked)) return 0;
    for (u32 card=0;card<2;++card)
        if (link_ready_drive(card)!=cards[card].drive) return 0;
    return 1;
}

/* 1: work for merge_import_all. -1: it cannot be told. 0: playback shows it already. */
static int asked_work(const char *path,u32 card,u32 key)
{
    if (skip_listed(card,key)) return 0;
    int present;
    /* The catalogue may still be filling after power-up. */
    while ((present=merge_link_present(path))==-2 && cards[card].age<IMPORT_CONFIRM) {
        if (import_stop()) return 0;
        link_sleep(250);
    }
    if (present==-1) return -1;
    if (present!=1) return 1;
    if (!merge_adopt_ready()) return 0;
    /* A JPEG of the double size stays with its copy. */
    return (key&3u)!=1 || read_picture(path)!=1 || picture.width==NX_IMAGE_WIDTH;
}

/* 1: shown. 0: not shown. -1: no use to go on. */
static int asked_file(const char *path,u32 card,u32 key)
{
    for (u32 attempt=0;attempt<2;++attempt) {
        if (import_stop()) return -1;
        u32 action=FILE_DONE;
        if (merge_link_present(path)!=1) {
            if (!merge_link_make_room()) { failure=IMPORT_FULL; return -1; }
            action=import_file(path,card,key);
        }
        if (action==FILE_DONE) {
            if (!merge_adopt_ready()) return 1;
            asked_report(asked_number,asked_total,PHOTO_SHARE);
            action=adopt_file(path);
            /* Its copy is in playback, also when it is protected. */
            if (action==FILE_DONE || action==FILE_KEEP || action==FILE_SKIP) return 1;
        }
        if (action==FILE_HALT || action==FILE_LATER) return -1;
        if (action==FILE_SKIP) {
            skip_add(card,key,failure==IMPORT_WRITER);
            return 0;
        }
    }
    return 0;
}

struct merge_import_total merge_import_all(int (*stop_requested)(void),
    void (*report)(unsigned number,unsigned total,unsigned percent),
    void (*parallel)(void (*run)(void *,unsigned),void *arg))
{
    struct merge_import_total sum={0,0,0,0};
    if (!merge_link_import_ready() || import_usb_state()==IMPORT_USB_HOST) {
        sum.failed=1;
        return sum;
    }
    asked_stop=stop_requested;
    asked_report=report;
    asked_parallel=parallel;
    asked_number=asked_total=0;
    save_deletes=merge_link_delete_count();
    save_stopped=halted=cancels=0;
    u32 found_work=0;
    /* First count, then work. Files that failed in the background get another chance. */
    for (u32 pass=0;pass<2;++pass) for (u32 card=0;card<2;++card) {
        if (pass) asked_total=found_work;
        const char drive=link_ready_drive(card);
        if (!drive || cards[card].drive!=drive) continue;
        if (!pass) skip_retry(card);
        for (u32 from=0;;) {
            if (import_stop()) goto done;
            if (!list_files(drive,from)) {
                failure=IMPORT_LIST;
                if (pass) ++sum.failed;
                break;
            }
            const u32 more=batch.more,count=batch.count;
            for (u32 i=0;i<count;++i) {
                const u32 key=batch.keys[i];
                char path[MERGE_LINK_PATH_SIZE];
                if (import_stop()) goto done;
                from=key+1;
                file_path(path,drive,key);
                const int work=asked_work(path,card,key);
                if (!pass) { found_work+=(u32)(work!=0); continue; }
                if (!work) continue;
                if (++asked_number>asked_total) asked_total=asked_number;
                asked_report(asked_number,asked_total,0);
                const int shown=work<0 ? 0 : asked_file(path,card,key);
                if (shown>0) ++sum.shown;
                else if (!save_stopped) ++sum.failed;
                if (shown<0) goto done;
            }
            if (!more) break;
        }
    }
done:
    sum.total=asked_total;      /* 0 when the count did not finish */
    sum.stopped=save_stopped;
    cancels=0;
    asked_stop=0;
    asked_report=0;
    asked_parallel=0;
    asked_last=sum;
    return sum;
}

void merge_import_collect(struct z72_diagnostic_log *log)
{
    static const char *const stages[]={"none","list","catalog","full","read","file","index",
        "memory","decode","writer","link","adopt"};
    z72_diagnostics_u32(log,"import_found",found);
    z72_diagnostics_u32(log,"import_done",imported);
    z72_diagnostics_u32(log,"import_adopted",adopted);
    z72_diagnostics_u32(log,"import_skipped",skipped);
    z72_diagnostics_text(log,"import_failure",stages[failure]);
    z72_diagnostics_u32(log,"import_pending",cards[0].pending+2*cards[1].pending);
    z72_diagnostics_u32(log,"import_halted",halted);
    z72_diagnostics_u32(log,"viewer",(u32)merge_adopt_ready());    /* playback accepts merged files */
    z72_diagnostics_u32(log,"asked_total",asked_last.total);
    z72_diagnostics_u32(log,"asked_shown",asked_last.shown);
    z72_diagnostics_u32(log,"asked_failed",asked_last.failed);
    /* Why the last tick did not run (import_platform.h), and the raw USB state. */
    z72_diagnostics_u32(log,"import_busy",camera);
    z72_diagnostics_u32(log,"usb_state",import_usb_state());
}
