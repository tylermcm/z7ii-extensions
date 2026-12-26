/* SPDX-License-Identifier: MIT */
#include "diagnostics.h"
#include "features.h"
#include "host_version.h"
#include "inline_call.h"
#include "native_task.h"
#include "photo_capture_state.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define HALF(a) (*(const volatile unsigned short *)(a))
#define WORD(a) (*(const volatile u32 *)(a))
#define LOAD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define STORE(v,n) __atomic_store_n(&(v),(n),__ATOMIC_RELEASE)

enum {
    OUTPUT_A=8, OUTPUT_B=16, COMPARE_A=0xb18688d0u, COMPARE_B=0xb186892cu,
    START_A=0x102e882fu, START_B=0x102e8849u, START_B_LATE=0x102e8de7u,
    SHUTTER_MODE=0x1618, REMAINING_US=0x1b49, DISPLAY_MODE=0x14,
    DISPLAY_FLAG=0xb25d8ae4u, US_PER_SECOND=1000000u,
    TAG_A=1, TAG_B=2, TAG_MASK=3
};
enum { PENDING, ACTIVE, UNSUPPORTED_HOST, TASK_UNAVAILABLE, HOOK_BUSY, HOOK_MISMATCH };

/* Low bits identify the compare output. A completion only clears the
 * deadline if it still matches the snapshot used to select that output. */
static u32 exposure, status;
static _Alignas(4) unsigned char task_descriptor[28];
static u32 task_control[8];

static u32 now_us(void)
{
    u32 stamp[2];
    CALL(0x103a30f1u,void,u32 *)(stamp);
    return stamp[0];
}

static u32 exposure_duration(u32 bank)
{
    const u32 middle=WORD(bank+0x20);
    if (HALF(bank+0x28) || middle>0xffff || HALF(bank+0x1c)!=0xffff ||
        WORD(bank+0x24)!=0xffffff || HALF(bank+0x2a)!=0xffff) return 0;
    /* The 72 MHz single compare can include the sampling offset. A nominal
     * 30-second exposure programs about 32 seconds on the camera. */
    const u32 us=((middle<<16)|HALF(bank+0x1a))/72u;
    return us>=US_PER_SECOND && us<=33u*US_PER_SECOND ? us : 0;
}

static __attribute__((noinline)) void start_output(void *context,u32 output)
{
    const u32 caller=(u32)__builtin_return_address(0);
    if ((output==OUTPUT_A && caller==START_A) ||
        (output==OUTPUT_B && (caller==START_B || caller==START_B_LATE))) {
        const u32 us=exposure_duration(output==OUTPUT_A ? COMPARE_A : COMPARE_B);
        if (us) {
            const u32 deadline=(now_us()+us)&~TAG_MASK;
            if (output==OUTPUT_B) STORE(exposure,deadline|TAG_B);
            else {
                u32 previous=LOAD(exposure);
                if ((previous&TAG_MASK)!=TAG_B)
                    __atomic_compare_exchange_n(&exposure,&previous,deadline|TAG_A,0,
                                                __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
            }
        }
    }
    CALL(0x102962ebu,void,void *,u32)(context,output);
}

static void clear_output(u32 outputs)
{
    u32 previous=LOAD(exposure);
    const u32 tag=previous&TAG_MASK;
    if (tag && (outputs&(tag==TAG_A ? OUTPUT_A : OUTPUT_B)))
        __atomic_compare_exchange_n(&exposure,&previous,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
}

static void finish_a(u32 event,u32 flags)
{
    clear_output(OUTPUT_A);
    CALL(0x102e854bu,void,u32,u32)(event,flags);
}

static void finish_b(u32 event,u32 flags)
{
    clear_output(OUTPUT_B);
    CALL(0x102e8209u,void,u32,u32)(event,flags);
}

static void stop_output(void *context,u32 outputs)
{
    clear_output(outputs);
    CALL(0x10296325u,void,void *,u32)(context,outputs);
}

struct hook {
    struct z72_inline_site site;
    u32 destination;
    int is_call;
};

/* Install the exposure-start branch after both completion callbacks. */
static const struct hook hooks[]={
    {{0x102e9af8u,0xfb86f7feu,0xe8bd2100u,0x100ffd88u},(u32)finish_b,1},
    {{0x102e9b0au,0xfd1ef7feu,0xe8bd2100u,0x100ffd90u},(u32)finish_a,1},
    {{0x102976b2u,0xbe37f7feu,0x48694601u,0x100ffd98u},(u32)stop_output,0},
    {{0x102976a6u,0xbe20f7feu,0x486c4601u,0x100ffda0u},(u32)start_output,0}
};

static int install_output_hooks(void)
{
    for (u32 i=0;i<sizeof(hooks)/sizeof(*hooks);++i) {
        const struct hook *hook=&hooks[i];
        enum z72_inline_result result=Z72_INLINE_BUSY;
        for (u32 attempt=0;attempt<40 && result==Z72_INLINE_BUSY;++attempt) {
            result=hook->is_call ? z72_inline_call_install(&hook->site,hook->destination) :
                                   z72_inline_entry_install(&hook->site,hook->destination);
            if (result==Z72_INLINE_BUSY) CALL(0x103dc539u,void,u32)(50);
        }
        if (result==Z72_INLINE_READY) continue;
        while (i) {
            hook=&hooks[--i];
            if (hook->is_call) z72_inline_call_restore(&hook->site,hook->destination);
            else z72_inline_entry_restore(&hook->site,hook->destination);
        }
        STORE(status,result==Z72_INLINE_MISMATCH ? HOOK_MISMATCH : HOOK_BUSY);
        return 0;
    }
    STORE(status,ACTIVE);
    return 1;
}

static void worker(void *argument)
{
    (void)argument;
    if (!install_output_hooks()) return;
    u32 shown=0;
    for (;;) {
        u32 observed=LOAD(exposure);
        const int left=observed ? (int)((observed&~TAG_MASK)-now_us()) : 0;
        if (left>0 && !z72_photo_powering_off() && !z72_photo_property(SHUTTER_MODE)) {
            const u32 seconds=((u32)left+US_PER_SECOND-1)/US_PER_SECOND;
            if (seconds!=shown && (shown || (!WORD(DISPLAY_FLAG) && !z72_photo_property(REMAINING_US))) &&
                LOAD(exposure)==observed) {
                if (!WORD(DISPLAY_FLAG)) CALL(0x106cf611u,void,u32,u32)(DISPLAY_MODE,1);
                CALL(0x1034ffadu,void,u32,u32)(REMAINING_US,seconds*US_PER_SECOND);
                shown=seconds;
            }
        } else {
            if (shown) {
                CALL(0x1034ffadu,void,u32,u32)(REMAINING_US,0);
                CALL(0x106cf611u,void,u32,u32)(DISPLAY_MODE,0);
                shown=0;
            }
            if (observed && left<=0)
                __atomic_compare_exchange_n(&exposure,&observed,0,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
        }
        CALL(0x103dc539u,void,u32)(shown ? 20 : 50);
    }
}

static void install(void)
{
    if (z72_host_detect()!=Z72_HOST_R5) {
        STORE(status,UNSUPPORTED_HOST);
        return;
    }
    const unsigned char *original=z72_native_task_template();
    if (!original || !z72_native_task_start(original,task_descriptor,task_control,worker,1))
        STORE(status,TASK_UNAVAILABLE);
}

static void collect(struct z72_diagnostic_log *log)
{
    static const char *const states[]={
        "pending","active","unsupported host","task unavailable","hook busy","hook mismatch"
    };
    z72_diagnostics_text(log,"state",states[LOAD(status)]);
}

static const struct z72_diagnostics_source diagnostics={"shoulder_countdown",collect};

const struct z72_feature z72_shoulder_countdown={
    .install_hooks=install,.diagnostics=&diagnostics
};
