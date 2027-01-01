/* SPDX-License-Identifier: MIT */
/* Calls of the two playback hooks for Export log, with the sizes that pass through
 * them, before and after our correction. The first calls stay, then the latest. A
 * call with the size of a whole photo or a failed query stays longer than others.
 * A wrong size from anywhere else does not show up here. All words are hex:
 *   metadata  order, first and last time in ms, number of equal calls, then the
 *          native caller, the file, whether the camera had its metadata in memory,
 *          and the size in there (0 if nobody looked)
 *   memory a cropped NEF, where its metadata was, and the start of it: the latest one
 *          that had to be read from the card again, and the latest one that was right
 *   known  a cropped NEF, its real size, how often it was read again since the size
 *          was right for the last time, and in all
 *   waited a NEF that could not be read, when, then the last question before its
 *          metadata: native caller, time, and the size or the error
 *   seen   order, first and last time in ms, number of equal calls
 *   from   ZOOM_LOG_* corrections, native caller, file structure, native result
 *   file   the first 0x28 bytes of the file structure
 *   sizes  photo and preview before native code, after it, and when we leave
 *   whole  places in the size structure that still describe a whole photo:
 *          1 for a word or 2 for two words, then the offset
 *   query  asked and failed as bits, then the full JPEG and streams 4 and 5
 *   record0-5  a decode record as native code left it, then its real size */
#include "diagnostics.h"
#include "services.h"

enum zoom_log_hook { ZOOM_LOG_SIZE, ZOOM_LOG_DECODE };
/* The first reason that kept a call, or a part of it, from being corrected. */
enum zoom_log_reason {
    ZOOM_LOG_CHECKED, ZOOM_LOG_NOT_READY, ZOOM_LOG_FILE_POINTER, ZOOM_LOG_FLAG, ZOOM_LOG_FILE_TYPE,
    ZOOM_LOG_SIZE_POINTER, ZOOM_LOG_WHOLE_JPEG, ZOOM_LOG_REQUEST, ZOOM_LOG_RECORD_POINTER,
    ZOOM_LOG_QUERY_FAILED, ZOOM_LOG_WHOLE_PHOTO, ZOOM_LOG_OTHER_STREAM, ZOOM_LOG_REASONS
};
/* What was corrected. Bit 8 is the first of the six decode records. */
enum { ZOOM_LOG_PHOTO=2, ZOOM_LOG_PREVIEW=4, ZOOM_LOG_RECORD=0x100 };
enum {
    ZOOM_LOG_CALLS=24, ZOOM_LOG_FIRST_CALLS=8, ZOOM_LOG_FILE_WORDS=10, ZOOM_LOG_RECORDS=6, ZOOM_LOG_RECORD_WORDS=6,
    ZOOM_LOG_STREAMS=3, ZOOM_LOG_WHOLE=8, ZOOM_LOG_METADATA=24, ZOOM_LOG_MEMORY=66, ZOOM_LOG_WAITS=8
};

/* A size is one word, width in the low half. */
struct zoom_log_call {
    u32 hook,reason,corrected,caller,file,result;
    u32 sizes[3][2];              /* Photo and preview: before native code, after it, when we leave. */
    u32 asked,failed,answers[ZOOM_LOG_STREAMS]; /* Size query for the full JPEG and streams 4 and 5. An error keeps its code. */
    u32 real[ZOOM_LOG_RECORDS];   /* Corrected size of a record, or zero. */
    u32 keep;                     /* Not written: more important than other calls. */
};
struct zoom_log_seen { u32 last,first_ms,last_ms,count; };
/* After "seen", repeated calls are equal. */
struct zoom_log_entry {
    struct zoom_log_seen seen;
    struct zoom_log_call call;
    u32 whole[ZOOM_LOG_WHOLE],words[ZOOM_LOG_FILE_WORDS],records[ZOOM_LOG_RECORDS][ZOOM_LOG_RECORD_WORDS];
};
struct zoom_log_metadata { struct zoom_log_seen seen; u32 caller,file,cached,size; };

static struct zoom_log_entry zoom_log_entries[ZOOM_LOG_CALLS],zoom_log_draft;
static struct zoom_log_metadata zoom_log_metadata[ZOOM_LOG_METADATA];
static u32 zoom_log_memory[2][ZOOM_LOG_MEMORY]; /* File, address, metadata. */
static u32 zoom_log_busy,zoom_log_last,zoom_log_missed,zoom_log_calls[2],zoom_log_ready_ms;

static int readable(const void *p,u32 bytes);
static void log_known_crops(struct z72_diagnostic_log *log);
static void log_waits(struct z72_diagnostic_log *log);
static u32 zoom_log_clock(void) { return ((u32 (*)(void))0x1062e59du)(); }

static void zoom_log_why(struct zoom_log_call *call,enum zoom_log_reason reason)
{
    if (!call->reason) call->reason=reason;
}

static void zoom_log_copy(u32 *to,const u32 *from,u32 words)
{
    for (u32 i=0;i<words;++i) to[i]=from ? from[i] : 0;
}

/* Never waits: a call during another one or during an export is only counted. */
static int zoom_log_take(void)
{
    if (!__atomic_exchange_n(&zoom_log_busy,1,__ATOMIC_ACQUIRE)) return 1;
    __atomic_fetch_add(&zoom_log_missed,1,__ATOMIC_RELAXED);
    return 0;
}

/* Counts a repeated call, or puts it in place of the one that was not seen for
 * the longest time. The first ones stay. "keep" is the word that marks important
 * ones, or zero. Every entry starts with zoom_log_seen. */
static void zoom_log_note(u32 *entries,u32 count,u32 first,u32 keep,const u32 *draft,u32 words)
{
    enum { SAME=sizeof(struct zoom_log_seen)/4 };
    const u32 now=zoom_log_clock();
    struct zoom_log_seen *seen=0;
    u32 same=0,oldest=~0u;
    for (u32 i=0;i<count && !same;++i) {
        u32 *old=entries+i*words,word=SAME;
        struct zoom_log_seen *const entry=(struct zoom_log_seen *)old;
        while (word<words && old[word]==draft[word]) ++word;
        same=entry->count && word==words;
        const u32 age=entry->count && i<first ? ~0u : entry->last|(keep && old[keep] ? 1u<<31 : 0);
        if (!same && age>=oldest) continue;
        oldest=age;
        seen=entry;
    }
    if (!seen) return;
    if (!same) {
        zoom_log_copy((u32 *)seen,draft,words);
        seen->first_ms=now;
        seen->count=0;
    }
    seen->last=++zoom_log_last;
    seen->last_ms=now;
    ++seen->count;
}

/* Playback task. The caller has checked the pointers to native memory, or passes zero. */
static void zoom_log_add(const struct zoom_log_call *call,const u32 *whole,const u32 *file,const u32 *records)
{
    __atomic_fetch_add(&zoom_log_calls[call->hook],1,__ATOMIC_RELAXED);
    if (!zoom_log_take()) return;
    zoom_log_copy((u32 *)&zoom_log_draft.call,(const u32 *)call,sizeof(*call)/4);
    zoom_log_copy(zoom_log_draft.whole,whole,ZOOM_LOG_WHOLE);
    zoom_log_copy(zoom_log_draft.words,file,ZOOM_LOG_FILE_WORDS);
    zoom_log_copy(&zoom_log_draft.records[0][0],records,ZOOM_LOG_RECORDS*ZOOM_LOG_RECORD_WORDS);
    zoom_log_draft.call.keep=call->failed || (call->corrected&ZOOM_LOG_PHOTO);
    zoom_log_note((u32 *)zoom_log_entries,ZOOM_LOG_CALLS,ZOOM_LOG_FIRST_CALLS,
                  __builtin_offsetof(struct zoom_log_entry,call.keep)/4,(const u32 *)&zoom_log_draft,sizeof(zoom_log_draft)/4);
    __atomic_store_n(&zoom_log_busy,0,__ATOMIC_RELEASE);
}

void z72_xpan_log_metadata(u32 caller,u32 file,u32 cached,u32 size)
{
    const struct zoom_log_metadata draft={.caller=caller,.file=file,.cached=cached,.size=size};
    if (!zoom_log_take()) return;
    zoom_log_note((u32 *)zoom_log_metadata,ZOOM_LOG_METADATA,0,0,(const u32 *)&draft,sizeof(draft)/4);
    __atomic_store_n(&zoom_log_busy,0,__ATOMIC_RELEASE);
}

static void zoom_log_metadata_start(u32 file,const u32 *info,int stale)
{
    enum { WORDS=ZOOM_LOG_MEMORY-2 };
    if (!readable(info,4*WORDS) || !zoom_log_take()) return;
    zoom_log_memory[!stale][0]=file;
    zoom_log_memory[!stale][1]=(u32)info;
    zoom_log_copy(&zoom_log_memory[!stale][2],info,WORDS);
    __atomic_store_n(&zoom_log_busy,0,__ATOMIC_RELEASE);
}

/* Menu task: a private copy of the next call after a given one, or of all metadata. */
static int zoom_log_next(u32 after,struct zoom_log_entry *copy,struct zoom_log_metadata *metadata)
{
    u32 tries=1000;
    while (__atomic_exchange_n(&zoom_log_busy,1,__ATOMIC_ACQUIRE))
        if (!--tries) return -1;
    const struct zoom_log_entry *next=0;
    for (u32 i=0;i<ZOOM_LOG_CALLS;++i)
        if (zoom_log_entries[i].seen.last>after && (!next || zoom_log_entries[i].seen.last<next->seen.last))
            next=&zoom_log_entries[i];
    if (next) zoom_log_copy((u32 *)copy,(const u32 *)next,sizeof(*next)/4);
    if (metadata) zoom_log_copy((u32 *)metadata,(const u32 *)zoom_log_metadata,sizeof(zoom_log_metadata)/4);
    __atomic_store_n(&zoom_log_busy,0,__ATOMIC_RELEASE);
    return next!=0;
}

static void zoom_log_line(struct z72_diagnostic_log *log,const char *key,const u32 *list,u32 count)
{
    char line[ZOOM_LOG_FILE_WORDS*9+1],*out=line;
    for (u32 i=0;i<count;++i) {
        for (u32 digit=8;digit;--digit) *out++="0123456789abcdef"[(list[i]>>(4*(digit-1)))&15u];
        *out++=' ';
    }
    out[-1]=0;
    z72_diagnostics_text(log,key,line);
}

/* At most 848 bytes for each call, see LOG_BYTES in the export. */
static void zoom_log_collect(struct z72_diagnostic_log *log)
{
    static const char *const reasons[ZOOM_LOG_REASONS]={
        "checked","not_ready","file_pointer","flag","file_type","size_pointer","whole_jpeg","request",
        "record_pointer","query_failed","whole_photo","other_stream"
    };
    static struct zoom_log_entry entry;
    static struct zoom_log_metadata metadata[ZOOM_LOG_METADATA];
    /* Both times tell whether playback was possible at all with the hooks. */
    z72_diagnostics_u32(log,"exported_ms",zoom_log_clock());
    z72_diagnostics_u32(log,"ready_ms",__atomic_load_n(&zoom_log_ready_ms,__ATOMIC_RELAXED));
    /* 1 when the hooks that have a photo read again are in. 0 before start-up is
     * through, or when Open Gate is off in Feature modules. */
    u32 retries=0;
    z72_diagnostics_u32(log,"cache_hooks",z72_services->playback_hooks ? z72_services->playback_hooks(&retries) : 0);
    z72_diagnostics_u32(log,"cache_hook_retries",retries);
    z72_diagnostics_u32(log,"size_calls",__atomic_load_n(&zoom_log_calls[ZOOM_LOG_SIZE],__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"decode_calls",__atomic_load_n(&zoom_log_calls[ZOOM_LOG_DECODE],__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"missed",__atomic_load_n(&zoom_log_missed,__ATOMIC_RELAXED));
    int more=zoom_log_next(0,&entry,metadata);
    for (u32 i=0;more>=0 && i<ZOOM_LOG_METADATA;++i)
        if (metadata[i].seen.count) zoom_log_line(log,"metadata",&metadata[i].seen.last,sizeof(*metadata)/4);
    for (u32 i=0;i<2;++i) {
        if (!zoom_log_memory[i][0]) continue;
        zoom_log_line(log,"memory",&zoom_log_memory[i][0],2);
        for (u32 word=2;word<ZOOM_LOG_MEMORY;word+=8) zoom_log_line(log,"memory",&zoom_log_memory[i][word],8);
    }
    log_known_crops(log);
    log_waits(log);
    for (u32 i=0;i<ZOOM_LOG_CALLS && more>0;++i) {
        const struct zoom_log_call *call=&entry.call;
        z72_diagnostics_text(log,"call",call->hook==ZOOM_LOG_SIZE ? "size" : "decode");
        z72_diagnostics_text(log,"reason",reasons[call->reason]);
        zoom_log_line(log,"seen",&entry.seen.last,4);
        zoom_log_line(log,"from",&call->corrected,4);
        zoom_log_line(log,"file",entry.words,ZOOM_LOG_FILE_WORDS);
        zoom_log_line(log,"sizes",&call->sizes[0][0],6);
        u32 whole=0;
        while (whole<ZOOM_LOG_WHOLE && entry.whole[whole]) ++whole;
        if (whole) zoom_log_line(log,"whole",entry.whole,whole);
        if (call->asked) zoom_log_line(log,"query",&call->asked,2+ZOOM_LOG_STREAMS);
        for (u32 r=0;r<ZOOM_LOG_RECORDS;++r) {
            char key[]="record0";
            u32 line[ZOOM_LOG_RECORD_WORDS+1],used=0;
            zoom_log_copy(line,entry.records[r],ZOOM_LOG_RECORD_WORDS);
            line[ZOOM_LOG_RECORD_WORDS]=call->real[r];
            for (u32 w=0;w<ZOOM_LOG_RECORD_WORDS;++w) used|=line[w];
            key[sizeof(key)-2]=(char)('0'+r);
            if (used) zoom_log_line(log,key,line,call->real[r] ? ZOOM_LOG_RECORD_WORDS+1 : ZOOM_LOG_RECORD_WORDS);
        }
        more=zoom_log_next(entry.seen.last,&entry,0);
    }
    if (more<0) z72_diagnostics_text(log,"incomplete","busy");
}

__attribute__((visibility("hidden"))) const struct z72_diagnostics_source z72_xpan_playback_diagnostics={
    "playback_zoom",zoom_log_collect
};
_Static_assert(sizeof(struct zoom_log_entry)==4*(4+24+8+10+36),"No gaps between the words that are compared");
