/* SPDX-License-Identifier: MIT */
/* The latest calls of the two playback hooks for Export log, with every size that
 * zooming in could use, before and after our correction. All words are hex:
 *   seen   order, first and last time in ms, number of equal calls
 *   from   ZOOM_LOG_* corrections, native caller, file structure, native result
 *   file   the first 0x28 bytes of the file structure
 *   sizes  photo and preview before native code, after it, and when we leave
 *   query  streams asked and failed as bits, then streams 1, 4 and 5
 *   record0-5  a decode record as native code left it, then its real size */
#include "diagnostics.h"

enum zoom_log_hook { ZOOM_LOG_SIZE, ZOOM_LOG_DECODE };
/* The first reason that kept a call, or a part of it, from being corrected. */
enum zoom_log_reason {
    ZOOM_LOG_CHECKED, ZOOM_LOG_NOT_READY, ZOOM_LOG_FILE_POINTER, ZOOM_LOG_FLAG, ZOOM_LOG_FILE_TYPE,
    ZOOM_LOG_SIZE_POINTER, ZOOM_LOG_WHOLE_JPEG, ZOOM_LOG_REQUEST, ZOOM_LOG_RECORD_POINTER,
    ZOOM_LOG_QUERY_FAILED, ZOOM_LOG_WHOLE_PHOTO, ZOOM_LOG_OTHER_STREAM, ZOOM_LOG_REASONS
};
/* What was corrected. Bit 8 is the first of the six decode records. */
enum { ZOOM_LOG_BEFORE_NATIVE=1, ZOOM_LOG_PHOTO=2, ZOOM_LOG_PREVIEW=4, ZOOM_LOG_RECORD=0x100 };
enum { ZOOM_LOG_CALLS=24, ZOOM_LOG_FILE_WORDS=10, ZOOM_LOG_RECORDS=6, ZOOM_LOG_RECORD_WORDS=6, ZOOM_LOG_STREAMS=3 };

/* A size is one word, width in the low half. */
struct zoom_log_call {
    u32 hook,reason,corrected,caller,file,result;
    u32 sizes[3][2];              /* Photo and preview: before native code, after it, when we leave. */
    u32 asked,failed,answers[ZOOM_LOG_STREAMS]; /* Size query for streams 1, 4 and 5. An error keeps its code. */
    u32 real[ZOOM_LOG_RECORDS];   /* Corrected size of a record, or zero. */
};
struct zoom_log_entry {
    u32 last,first_ms,last_ms,count;
    struct zoom_log_call call;    /* From here on, repeated calls are equal. */
    u32 words[ZOOM_LOG_FILE_WORDS],records[ZOOM_LOG_RECORDS][ZOOM_LOG_RECORD_WORDS];
};
enum { ZOOM_LOG_WORDS=sizeof(struct zoom_log_entry)/4, ZOOM_LOG_SAME=4 };

static struct zoom_log_entry zoom_log_entries[ZOOM_LOG_CALLS],zoom_log_draft;
static u32 zoom_log_busy,zoom_log_last,zoom_log_missed,zoom_log_calls[2],zoom_log_ready_ms;

static u32 zoom_log_clock(void) { return ((u32 (*)(void))0x1062e59du)(); }

static void zoom_log_why(struct zoom_log_call *call,enum zoom_log_reason reason)
{
    if (!call->reason) call->reason=reason;
}

static void zoom_log_copy(u32 *to,const u32 *from,u32 words)
{
    for (u32 i=0;i<words;++i) to[i]=from ? from[i] : 0;
}

/* Playback task. Never waits: a call during an export is only counted. The
 * caller has checked both pointers, or passes zero. */
static void zoom_log_add(const struct zoom_log_call *call,const u32 *file,const u32 *records)
{
    const u32 now=zoom_log_clock();
    __atomic_fetch_add(&zoom_log_calls[call->hook],1,__ATOMIC_RELAXED);
    if (__atomic_exchange_n(&zoom_log_busy,1,__ATOMIC_ACQUIRE)) {
        __atomic_fetch_add(&zoom_log_missed,1,__ATOMIC_RELAXED);
        return;
    }
    u32 *draft=(u32 *)&zoom_log_draft;
    zoom_log_copy((u32 *)&zoom_log_draft.call,(const u32 *)call,sizeof(*call)/4);
    zoom_log_copy(zoom_log_draft.words,file,ZOOM_LOG_FILE_WORDS);
    zoom_log_copy(&zoom_log_draft.records[0][0],records,ZOOM_LOG_RECORDS*ZOOM_LOG_RECORD_WORDS);
    struct zoom_log_entry *entry=zoom_log_entries;
    u32 same=0;
    for (u32 i=0;i<ZOOM_LOG_CALLS && !same;++i) {
        const u32 *old=(const u32 *)&zoom_log_entries[i];
        u32 word=ZOOM_LOG_SAME;
        while (word<ZOOM_LOG_WORDS && old[word]==draft[word]) ++word;
        same=zoom_log_entries[i].count && word==ZOOM_LOG_WORDS;
        /* Otherwise replace the entry that was not seen for the longest time. */
        if (same || zoom_log_entries[i].last<entry->last) entry=&zoom_log_entries[i];
    }
    if (!same) {
        zoom_log_draft.first_ms=now;
        zoom_log_draft.count=0;
        zoom_log_copy((u32 *)entry,draft,ZOOM_LOG_WORDS);
    }
    entry->last=++zoom_log_last;
    entry->last_ms=now;
    ++entry->count;
    __atomic_store_n(&zoom_log_busy,0,__ATOMIC_RELEASE);
}

/* Menu task: a private copy of the next call after a given one. */
static int zoom_log_next(u32 after,struct zoom_log_entry *copy)
{
    u32 tries=1000;
    while (__atomic_exchange_n(&zoom_log_busy,1,__ATOMIC_ACQUIRE))
        if (!--tries) return -1;
    const struct zoom_log_entry *next=0;
    for (u32 i=0;i<ZOOM_LOG_CALLS;++i)
        if (zoom_log_entries[i].last>after && (!next || zoom_log_entries[i].last<next->last)) next=&zoom_log_entries[i];
    if (next) zoom_log_copy((u32 *)copy,(const u32 *)next,ZOOM_LOG_WORDS);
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

/* At most 768 bytes for each call, see LOG_BYTES in the export. */
static void zoom_log_collect(struct z72_diagnostic_log *log)
{
    static const char *const reasons[ZOOM_LOG_REASONS]={
        "checked","not_ready","file_pointer","flag","file_type","size_pointer","whole_jpeg","request",
        "record_pointer","query_failed","whole_photo","other_stream"
    };
    static struct zoom_log_entry entry;
    z72_diagnostics_u32(log,"ready_ms",__atomic_load_n(&zoom_log_ready_ms,__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"size_calls",__atomic_load_n(&zoom_log_calls[ZOOM_LOG_SIZE],__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"decode_calls",__atomic_load_n(&zoom_log_calls[ZOOM_LOG_DECODE],__ATOMIC_RELAXED));
    z72_diagnostics_u32(log,"missed",__atomic_load_n(&zoom_log_missed,__ATOMIC_RELAXED));
    int more=0;
    entry.last=0;
    for (u32 i=0;i<ZOOM_LOG_CALLS && (more=zoom_log_next(entry.last,&entry))>0;++i) {
        const struct zoom_log_call *call=&entry.call;
        z72_diagnostics_text(log,"call",call->hook==ZOOM_LOG_SIZE ? "size" : "decode");
        z72_diagnostics_text(log,"reason",reasons[call->reason]);
        zoom_log_line(log,"seen",&entry.last,4);
        zoom_log_line(log,"from",&call->corrected,4);
        zoom_log_line(log,"file",entry.words,ZOOM_LOG_FILE_WORDS);
        zoom_log_line(log,"sizes",&call->sizes[0][0],6);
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
    }
    if (more<0) z72_diagnostics_text(log,"incomplete","busy");
}

__attribute__((visibility("hidden"))) const struct z72_diagnostics_source z72_xpan_playback_diagnostics={
    "playback_zoom",zoom_log_collect
};
_Static_assert(sizeof(struct zoom_log_entry)==4*(4+23+10+36),"No gaps between the words that are compared");
