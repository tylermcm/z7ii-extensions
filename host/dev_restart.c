/* SPDX-License-Identifier: MIT */
#include "dev_restart.h"
#include "dev_pair.h"
#include "inline_call.h"
#include "native_task.h"
#include "photo_capture_state.h"

typedef z72_u32 u32;
typedef unsigned char u8;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(volatile u8 *)(a))
#define LOAD(x) __atomic_load_n(&(x),__ATOMIC_ACQUIRE)
#define STORE(x,v) __atomic_store_n(&(x),v,__ATOMIC_RELEASE)

enum { USB=0xb1811968u, TRANSPORT=0xb18118b4u };
enum { IDLE, PREPARED, REQUESTED, ARMED, FINISHED };
static const struct z72_inline_site send_site={0x1042c12eu,0xf8def61cu,0xbdf0b019u,0x100ffa18u};
static u32 state,control[8];
static _Alignas(4) u8 descriptor[28];

struct date {
    unsigned short year;
    u8 month,day,hour,minute,second,pad;
    u32 fraction;
};

static int alarm_time(struct date *alarm)
{
    struct date now={0};
    u32 zone[2]={0};
    if (!CALL(0x103dbfd7u,int,void *,struct date *)(zone,&now)) return 0;
    CALL(0x103dc287u,void,const struct date *,u32,struct date *)(&now,12,alarm);
    return alarm->year>=2000 && alarm->year<=2099 && alarm->month && alarm->month<=12 &&
           alarm->day && alarm->day<=31 && alarm->hour<24 && alarm->minute<60 && alarm->second<60;
}

/* Only the final power-down call, after the stock scheduling checks. */
static u32 send_power(u8 *p)
{
    u32 expected=ARMED;
    if (__atomic_compare_exchange_n(&state,&expected,FINISHED,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) {
        struct date alarm;
        if (BYTE(0xb2098508u)==2 && p[0]==1 && !WORD(p+20) && alarm_time(&alarm)) {
            p[24]=(u8)(alarm.year-2000);
            p[25]=alarm.month-1;
            p[26]=alarm.day-1;
            p[27]=alarm.hour;
            p[28]=alarm.minute;
            p[29]=alarm.second;
            WORD(p+20)=1;
        }
    }
    return CALL(0x102482efu,u32,u8 *)(p);
}

static int idle(void)
{
    struct date alarm;
    if (!z72_dev_mode_enabled() || WORD(TRANSPORT)!=USB || z72_photo_powering_off() ||
        BYTE(0xb20984e4u)!=1 || BYTE(0xb2098508u)) return 0;
    if (BYTE(0xb23f6a81u) || BYTE(0xb1869364u) || BYTE(0xb1869365u) || BYTE(0xb186936bu) ||
        WORD(0xb18693a8u) || WORD(0xb18693acu) || WORD(0xb25519b8u) || WORD(0xb2379800u) ||
        CALL(0x1022aebdu,u32,void)() || CALL(0x1022c8c7u,u32,void)()) return 0;
    if (z72_photo_property(0x2201) || CALL(0x102481efu,int,void *)(&alarm)) return 0;
    return WORD(0xb1818bd0u+0x108)==0x10204f4du && WORD(0xb1818bd0u+0x138)==0x1042ebc7u &&
           WORD(0x10204f4cu)==0x48054603u && WORD(0x1020f498u)==0x4604b510u && alarm_time(&alarm);
}

static void worker(void *arg)
{
    (void)arg;
    for (;;) {
        CALL(0x103dc539u,void,u32)(100);
        if (LOAD(state)!=REQUESTED) continue;
        /* Let the USB transaction finish before posting to the AppC task. */
        CALL(0x103dc539u,void,u32)(2000);
        if (idle()) {
            STORE(state,ARMED);
            CALL(0x10204f4du,void,u32,u32)(0x05030002u,0);
            CALL(0x103dc539u,void,u32)(15000);
        }
        /* A cancelled shutdown must not arm a later manual power-off. */
        STORE(state,FINISHED);
        if (!z72_photo_powering_off()) z72_inline_call_restore(&send_site,(u32)send_power);
        for (;;) CALL(0x103dc539u,void,u32)(60000);
    }
}

int z72_restart_pending(void)
{
    u32 value=LOAD(state);
    return value==REQUESTED || value==ARMED;
}

int z72_restart_ready(void)
{
    if (LOAD(state)>PREPARED || !idle()) return 0;
    if (LOAD(state)==PREPARED) return 1;
    const u8 *original=z72_native_task_template();
    if (!original || z72_inline_call_install(&send_site,(u32)send_power)!=Z72_INLINE_READY) return 0;
    if (!z72_native_task_start(original,descriptor,control,worker,1)) {
        z72_inline_call_restore(&send_site,(u32)send_power);
        STORE(state,FINISHED);
        return 0;
    }
    STORE(state,PREPARED);
    return 1;
}

void z72_restart_request(void)
{
    STORE(state,REQUESTED);
}
