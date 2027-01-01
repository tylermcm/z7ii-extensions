/* SPDX-License-Identifier: MIT */
#include "diagnostics.h"

/* The last H+ press only. Never perform card I/O from a capture hook. */
enum { LOG_SIDES=64 };
static struct {
    u32 pending,recording,shutter,stock,shortest,stop;
    u32 frames,first,last,main,peer,repeated,complete,missing,timeouts,previous;
    char sides[LOG_SIDES];
} burst;

static void start_log(void)
{
    STORE(burst.recording,0);
    STORE(burst.stop,0);
    STORE(burst.pending,1);
}

void hplus_record(u32 type,u32 stock,u32 target)
{
    if (__atomic_exchange_n(&burst.pending,0,__ATOMIC_ACQ_REL)) {
        STORE(burst.shutter,type);
        STORE(burst.stock,stock);
        STORE(burst.shortest,stock);
        STORE(burst.frames,0);
        STORE(burst.main,0);
        STORE(burst.peer,0);
        STORE(burst.repeated,0);
        STORE(burst.complete,0);
        STORE(burst.missing,0);
        STORE(burst.timeouts,0);
        STORE(burst.recording,1);
    }
    if (LOAD(burst.recording) && target<LOAD(burst.shortest))
        STORE(burst.shortest,target);
}

static void log_tail(u32 owner)
{
    if (!LOAD(burst.recording)) return;
    u32 count=LOAD(burst.frames),side=WORD(owner+0x30c),now=micros();
    if (!count) STORE(burst.first,now);
    STORE(burst.last,now);
    if (count<LOG_SIDES) STORE(burst.sides[count],side==0 ? 'S' : side==1 ? 'M' : '?');
    if (side==1) STORE(burst.main,LOAD(burst.main)+1);
    if (side==0) {
        STORE(burst.peer,LOAD(burst.peer)+1);
        if (count && !LOAD(burst.previous)) STORE(burst.repeated,LOAD(burst.repeated)+1);
    }
    STORE(burst.previous,side);
    if (WORD(0xb1887e78u)) {
        STORE(burst.timeouts,LOAD(burst.timeouts)+1);
        STORE(burst.stop,1);
    }
    /* Only count verified full-size layouts. Other native layouts stay unknown. */
    u32 desc=WORD(owner+(side ? 0x310u : 0x46cu));
    u32 width=WORD(0x20069504u)>>16;
    if (ram(desc,0x38) && WORD(desc+0x28)==0x15902060u &&
        WORD(0x20069508u)==(5520u<<16) && (width==8288 || width==2816)) {
        u32 full=WORD(desc+0x24)>>16;
        if (full==12432 || full==14512) {
            u32 pitch=width==8288 ? full : full==14512 ? 4928u : 4224u;
            u32 main=WORD(0x20069878u),peer=WORD(0x20069978u);
            if (main && WORD(0x2006987cu)==main+pitch*5520u-256u &&
                (width==8288 || (peer && WORD(0x2006997cu)==peer+full*5520u-pitch-256u))) {
                STORE(burst.complete,LOAD(burst.complete)+1);
            } else {
                STORE(burst.missing,LOAD(burst.missing)+1);
                STORE(burst.stop,1);
            }
        }
    }
    STORE(burst.frames,count+1);
}

static void collect_burst(struct z72_diagnostic_log *log)
{
    if (!LOAD(burst.recording)) {
        z72_diagnostics_text(log,"burst","none");
        return;
    }
    u32 count=LOAD(burst.frames);
    char sides[LOG_SIDES+1];
    u32 n=count>LOG_SIDES ? LOG_SIDES : count;
    for (u32 i=0;i<n;++i) sides[i]=LOAD(burst.sides[i]);
    sides[n]=0;
    z72_diagnostics_u32(log,"shutter",LOAD(burst.shutter));
    z72_diagnostics_u32(log,"stock_ms",LOAD(burst.stock));
    z72_diagnostics_u32(log,"min_request_ms",LOAD(burst.shortest));
    z72_diagnostics_u32(log,"frames",count);
    z72_diagnostics_u32(log,"elapsed_us",count>1 ? LOAD(burst.last)-LOAD(burst.first) : 0);
    z72_diagnostics_u32(log,"main",LOAD(burst.main));
    z72_diagnostics_u32(log,"secondary",LOAD(burst.peer));
    z72_diagnostics_u32(log,"secondary_repeats",LOAD(burst.repeated));
    z72_diagnostics_text(log,"first_64",sides);
    z72_diagnostics_u32(log,"dma_ok",LOAD(burst.complete));
    z72_diagnostics_u32(log,"dma_short",LOAD(burst.missing));
    z72_diagnostics_u32(log,"timeouts",LOAD(burst.timeouts));
    z72_diagnostics_u32(log,"stop",LOAD(burst.stop));
}

const struct z72_diagnostics_source hplus_diagnostics={"hplus",collect_burst};
