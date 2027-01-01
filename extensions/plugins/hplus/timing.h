/* SPDX-License-Identifier: MIT */
/* C 1.70 silent modes 4 and 5. Prepare only private values during the old DMA.
 * The sensor task still owns both the SPI transaction and the sampling start. */
enum {
    CTX=0xb18a769cu, TIMER=0xb18a7670u,
    SLOTS=4, SHS=2855, LIMIT12=4950, LIMIT14=4940
};
#define HALFWORD(a) (*(volatile unsigned short *)(a))
struct timing_row {
    u32 prepared,config,submitted,ack,returned,dma,tail;
    u32 mode,rows,shs,ticks,extra,options,timer,rc,full;
    u32 next_rows,next_shs,trim,applied;
};
static u32 current_shot,trim_rows;

struct dma_row {
    u32 start,width,main,peer,first;
};
struct bank_row {
    u32 selected,configured,stop,period,slot1,peer1;
};

/* The sensor task may still be completing N-1 when N is queued. Keep N-2
 * for the issue-time estimate. Reuse only the oldest, completed slot. */
static struct frame {
    struct timing_row timing;
    struct dma_row dma;
    struct bank_row bank;
    u32 target;
} frames[SLOTS];
#define FRAME(n) frames[(n)&(SLOTS-1)]

static int ordinary(const struct timing_row *t)
{
    /* The native integration time is rows - 2*SHS. Only accept the
     * ordinary, even-row programs through 1/15 s, without extra periods. */
    if (t->shs!=SHS || t->extra || t->rows<=2*SHS || (t->rows&1)) return 0;
    if (LOAD(profile)==RAW14)
        return t->mode==4 && t->ticks==860 && t->rows<=10940 && t->options==0x01000000u;
    return LOAD(profile)==RAW12 && t->mode==5 && t->ticks==668 && t->rows<=12444 && t->options==0x02000000u;
}

static u32 native_timer(const struct timing_row *t)
{
    return t->mode==4 ? 68080u : 52880u;
}

/* Driver completion includes integration, while the final readout timer
 * only spans the native sampling period. Both are in microseconds. */
static u32 exposure_us(const struct timing_row *t)
{
    return ((t->rows-2*t->shs)*t->ticks+36u)/72u;
}

static u32 earlier_us(const struct timing_row *t)
{
    return (t->applied*t->ticks+36u)/72u;
}

static void reset_timing(u32 format)
{
    STORE(current_shot,0);
    CALL(0x10361035u,void,void *,u32)(frames,sizeof(frames));
    STORE(trim_rows,format==RAW12 ? LIMIT12 : LIMIT14);
}

static void prepare_next(u32 n)
{
    if (n<2 || LOAD(current_shot)!=n-1) return;
    if (n==2) {
        if (LOAD(confirmed)!=1 || !LOAD(FRAME(1).timing.dma)) return;
    } else if (LOAD(selected)!=n-1 || LOAD(confirmed)!=n-2) return;
    struct timing_row *t=&FRAME(n).timing,*prev=&FRAME(n-1).timing;
    u32 rows=LOAD(trim_rows);
    if (!LOAD(prev->returned) || prev->rc || prev->timer!=~native_timer(prev) ||
        !ordinary(prev) || (n>2 && LOAD(prev->dma))) return;
    /* At 4806 rows the second shortened shot lost the data after column
     * 2815 despite a timely receiver acknowledgement (DSC_7823). */
    if (prev->applied) {
        const struct bank_row *b=&FRAME(n-1).bank;
        if (!b->configured || !b->stop || b->period!=5714 || b->configured-prev->ack>1200u ||
            b->stop-b->configured<(prev->mode==4 ? 8000u : 5200u) || prev->returned-b->stop>500u)
            return;
    }
    if (!rows ||
        rows!=(prev->mode==4 ? LIMIT14 : LIMIT12) ||
        prev->returned-prev->submitted>native_timer(prev)+exposure_us(prev)+1400u || !prev->ack ||
        (prev->applied && prev->returned-prev->ack<5600u) ||
        (n>3 && !prev->applied)) return;
    /* The shutter start is in pairs of lines. Keep rows - 2*SHS constant.
     * The second program independently uses 5714 rows from resource 80. */
    t->next_rows=prev->rows-rows;
    t->next_shs=prev->shs-rows/2;
    t->trim=rows;
    STORE(t->prepared,micros());
}

static u32 program(void)
{
    u32 n=WORD(SHOT);
    u32 format=LOAD(profile);
    if (!LOAD(active) || !n || (format!=RAW12 && format!=RAW14) || LOAD(requests)!=n)
        return CALL(0x102da977u,u32,void)();
    struct timing_row *t=&FRAME(n).timing,*prev=&FRAME(n-1).timing;
    t->config=micros();
    FRAME(n).target=WORD(0xb23ecd18u);
    t->mode=BYTE(CTX);
    t->rows=WORD(CTX+0x94);
    t->shs=HALFWORD(CTX+0xac);
    t->ticks=HALFWORD(CTX+0x9c);
    t->extra=WORD(CTX+0x68);
    t->options=BYTE(CTX+0x38)|(WORD(CTX+0x6c)<<8)|(WORD(CTX+0x70)<<16)|(BYTE(CTX+3)<<24);
    /* The first request is not overlapped. Its tail is already available
     * when the second sensor configuration starts. */
    if (n==2) prepare_next(n);
    u32 ready=LOAD(t->prepared),end=LOAD(prev->dma);
    struct dma_row *p=&FRAME(n).dma;
    /* The readout of a shortened picture did not end as it should. Go back to
     * the stock pace for the rest of this burst. */
    if (n>2 && LOAD(prev->applied) && !end) STORE(trim_rows,0);
    if (!LOAD(held) || !ready || !t->trim || t->trim!=LOAD(trim_rows) || n<2 ||
        !LOAD(p->start) || t->config-p->start>3000u || !p->main ||
        (p->width!=8288 && (p->width!=2816 || !p->peer)) ||
        !ordinary(t) ||
        !end || (n>2 && end-ready>native_timer(prev)+7000u) || t->config-end>20000 || !prev->tail ||
        (prev->full!=8288 && prev->full!=2816) || prev->tail-end>5000 ||
        end-LOAD(prev->returned)<native_timer(prev)-1380u ||
        end-LOAD(prev->returned)>native_timer(prev)+1120u ||
        LOAD(confirmed)!=n-1 || BYTE(CTX+0x21)!=1 || z72_photo_powering_off())
        return CALL(0x102da977u,u32,void)();
    /* Shot two has a native startup delay. Later targets can still
     * include the preceding shot's lead. */
    u32 gap=FRAME(n).target-t->config;
    if (n==2) {
        if (gap+5000u<native_timer(t) || gap>native_timer(t) || p->first)
            return CALL(0x102da977u,u32,void)();
    } else if (gap<6000u || gap>15000u+earlier_us(prev) ||
               (t->trim>3240u && gap>12000u+earlier_us(prev)))
        return CALL(0x102da977u,u32,void)();
    /* Use the previous DMA boundary as the epoch. Do not make up a
     * missed deadline by cutting below the validated preparation budget. */
    u32 target=t->mode==4 ? 83324u : 66670u;
    /* The two paths alternate. Using the immediately preceding cost
     * overcorrects in opposite directions on split and full frames. */
    u32 typical=t->mode==4 ? 1650u : (p->width==2816 ? 2500u : 1870u);
    u32 issue=typical;
    if (n>=4 && FRAME(n-2).timing.full==p->width) {
        u32 last=FRAME(n-2).timing.submitted-FRAME(n-2).timing.config;
        if (last>=1200u && last<=2950u) issue=(typical+last)/2u;
    }
    issue+=t->mode==4 ? 30u : 100u;
    u32 estimate=t->config-end+issue+native_timer(t)+1300u+(end-prev->returned);
    if (estimate<=target) return CALL(0x102da977u,u32,void)();
    u32 pairs=(estimate-target)*36u+t->ticks/2u,need;
    __asm__(".arch_extension idiv\n\tudiv %0, %1, %2"
            : "=r"(need) : "r"(pairs), "r"(t->ticks));
    need*=2u;
    if (need<t->trim) t->trim=need;
    /* Faster shutters have fewer original rows. Preserve at least the
     * shortest validated preparation program, even at maximum trim. */
    u32 available=t->rows-(t->mode==4 ? 850u : 864u);
    if (t->trim>available) t->trim=available;
    /* Keep a longer setup on every split, including the first, and more still
     * if the second processor also took the picture before. */
    const u32 limit=prev->full==8288 ? 3240u : 2400u;
    if (p->width==2816 && t->trim>limit) {
        t->trim=limit;
    }
    if (t->trim!=LOAD(trim_rows) || t->rows!=prev->rows) {
        t->next_rows=t->rows-t->trim;
        t->next_shs=t->shs-t->trim/2;
    }
    /* Override only selector 3 of the serial program and timing program 4.
     * Restore the stock context before the receiver and readout are set up. */
    WORD(CTX+0x94)=t->next_rows;
    HALFWORD(CTX+0xac)=t->next_shs;
    u32 rc=CALL(0x102da977u,u32,void)();
    HALFWORD(CTX+0xac)=t->shs;
    WORD(CTX+0x94)=t->rows;
    if (!rc) STORE(t->applied,t->trim);
    else STORE(trim_rows,0);
    return rc;
}

/* Only the local time copy for the three native 0x80 timer stages changes.
 * Preserve the shared shot plan and all native readiness and stop events. */
static void receiver_time(unsigned long long *out,u32 index)
{
    CALL(0x1039930bu,void,unsigned long long *,u32)(out,index);
    u32 n=WORD(SHOT);
    if (index!=13 || !LOAD(active) || !n || LOAD(requests)!=n) return;
    FRAME(n).dma.first=1;
    if (n<2 || !LOAD(FRAME(n).timing.applied) ||
        (u32)*out!=FRAME(n).target || FRAME(n).timing.ack) return;
    u32 gap=FRAME(n).target-FRAME(n).timing.config;
    const u32 floor=8200u;
    if (gap<=floor) return;
    u32 delta=n==2 ? earlier_us(&FRAME(n).timing)+5000u : earlier_us(&FRAME(n-1).timing)+2800u;
    if (delta>gap-floor) delta=gap-floor;
    *out-=delta;
}

static void initial_time(unsigned long long *out,u32 index)
{
    u32 n=WORD(SHOT);
    if (index==13 && LOAD(active) && n==2) {
        receiver_time(out,index);
    } else CALL(0x1039930bu,void,unsigned long long *,u32)(out,index);
}

static u32 drive(void)
{
    u32 n=WORD(SHOT);
    if (!LOAD(active) || !n || LOAD(requests)!=n || !FRAME(n).timing.config)
        return CALL(0x102d90cdu,u32,void)();
    struct timing_row *t=&FRAME(n).timing;
    STORE(current_shot,n);
    t->submitted=micros();
    u32 rc=CALL(0x102d90cdu,u32,void)();
    t->rc=rc;
    STORE(t->returned,micros());
    if (rc || !t->ack || t->returned-t->ack<1800u) STORE(trim_rows,0);
    return rc;
}

static u32 timer_setup(u32 id,u32 timer)
{
    struct timing_row *t=&FRAME(LOAD(current_shot)).timing;
    if (timer==TIMER && t->submitted && !LOAD(t->returned)) {
        t->timer=WORD(timer+0x18);
        if (t->applied && t->timer==~native_timer(t)) {
            u32 delta=earlier_us(t);
            WORD(timer+0x18)=~(native_timer(t)-delta);
            u32 rc=CALL(0x10371705u,u32,u32,u32)(id,timer);
            WORD(timer+0x18)=t->timer;
            return rc;
        }
    }
    return CALL(0x10371705u,u32,u32,u32)(id,timer);
}

static u32 receiver(void)
{
    struct timing_row *t=&FRAME(LOAD(current_shot)).timing;
    if (t->submitted && !LOAD(t->returned)) t->ack=micros();
    u32 rc=CALL(0x102dab43u,u32,void)();
    if (t->submitted && !LOAD(t->returned)) FRAME(LOAD(current_shot)).bank.configured=micros();
    return rc;
}

/* Switch banks only between completed finite captures. Both tables
 * name exactly the same buffers belonging to this shot, even if the peer
 * does not follow the main channel's selector. */
static void mirror_bank(u32 n)
{
    enum { MAIN=0xb26b48fcu, PEER=0xb26b4940u };
    u32 fmt=LOAD(profile);
    if (!LOAD(held) || !LOAD(trim_rows) || n<2 || !(n&1u) ||
        !LOAD(FRAME(n-1).timing.dma) || !FRAME(n-1).timing.tail || !ordinary(&FRAME(n-1).timing) || LOAD(requests)!=n ||
        (fmt!=RAW12 && fmt!=RAW14) || !(BYTE(0xb26b38ccu)&1u) ||
        BYTE(MAIN) || BYTE(MAIN+1) || !WORD(MAIN+0x24)) return;
    /* 0x10239D52 and 0x10239DBC pass these two 0x44-byte descriptors
     * into 0x10239900. MMIO before the latch can still show the old frame. */
    u32 pitch=HALFWORD(MAIN+0x1a),full=fmt==RAW12 ? 12432u : 14512u;
    if (pitch!=(fmt==RAW12 ? 4224u : 4928u) && pitch!=full) return;
    if (pitch!=full && (BYTE(PEER)!=1 || HALFWORD(PEER+0x1a)!=full ||
        !WORD(PEER+0x24) || WORD(PEER+0x24)>=0x20000000u)) return;
    for (u32 i=0;i<=(pitch!=full);++i) {
        u32 desc=i ? PEER : MAIN;
        if (WORD(desc+0x34) || WORD(desc+0x38) || WORD(desc+0x3c) || WORD(desc+0x40)) return;
    }
    CALL(0x1020c359u,void,u32,u32,const u32 *)(0,1,(const u32 *)(MAIN+0x24));
    if (pitch!=full)
        CALL(0x1020c359u,void,u32,u32,const u32 *)(1,1,(const u32 *)(PEER+0x24));
    CALL(0x1020c367u,void,u32,u32)(0,1);
}

static u32 sensor_stop(u32 mask)
{
    u32 n=LOAD(current_shot);
    if (LOAD(active) && n && mask==0x107 && !FRAME(n).timing.returned) {
        FRAME(n).bank.period=WORD(0x20063004u)+1;
        FRAME(n).bank.stop=micros();
    }
    return CALL(0x102ff523u,u32,u32)(mask);
}

/* Record the actual finite input commit separately from the 0x40 event. */
static u32 dma_start(u32 group)
{
    if (!group && LOAD(active)) mirror_bank(WORD(SHOT));
    u32 rc=CALL(0x1020c23du,u32,u32)(group);
    u32 n=WORD(SHOT);
    if (LOAD(active) && n && LOAD(requests)==n && WORD(0x20069508u)==(5520u<<16)) {
        struct dma_row *p=&FRAME(n).dma;
        u32 now=micros();
        p->width=WORD(0x20069504u)>>16;
        p->main=WORD(0x20069850u);
        p->peer=p->width==2816 ? WORD(0x20069950u) : 0;
        FRAME(n).bank.selected=WORD(0x2006983cu);
        FRAME(n).bank.slot1=WORD(0x20069860u);
        if (p->peer) FRAME(n).bank.peer1=WORD(0x20069960u);
        STORE(p->start,now);
    }
    return rc;
}

/* Observe IRQ 94 before the native cause is cleared. Keep the IRQ slot
 * available to movie RAW and Open Gate and replay the original clear. */
static void dma_irq(void *dst,u32 size)
{
    u32 n=LOAD(current_shot);
    if (LOAD(active) && n && !LOAD(FRAME(n).timing.dma) &&
        (WORD(0x20068210u)&WORD(0xb180681cu)&0x40u) && WORD(0x20069508u)==(5520u<<16)) {
        struct dma_row *p=&FRAME(n).dma;
        struct bank_row *b=&FRAME(n).bank;
        u32 now=micros();
        u32 full=FRAME(n).timing.mode==4 ? 14512u : 12432u;
        u32 pitch=p->width==2816 ? (FRAME(n).timing.mode==4 ? 4928u : 4224u) : full;
        if (p->main && WORD(0x20069878u)==p->main && p->main==WORD(0x20069850u) &&
            b->selected==WORD(0x2006983cu) && (!b->selected || (b->slot1==p->main && b->peer1==p->peer)) &&
            WORD(0x2006987cu)==p->main+pitch*5520u-256u &&
            (p->width==8288 || (p->width==2816 && p->peer && p->peer==WORD(0x20069978u) &&
                               WORD(0x2006997cu)==p->peer+full*5520u-pitch-256u))) {
            FRAME(n).timing.full=WORD(0x20069504u)>>16;
            STORE(FRAME(n).timing.dma,now);
        }
    }
    CALL(0x10361035u,void,void *,u32)(dst,size);
}
