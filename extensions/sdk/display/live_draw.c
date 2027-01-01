/* SPDX-License-Identifier: MIT */
#include "live_draw.h"
#include "diagnostics.h"
#include "display_state.h"
#include "features.h"
#include "inline_call.h"
#include "photo_af.h"

typedef z72_u32 u32;
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define LOAD(v) __atomic_load_n(&(v),__ATOMIC_ACQUIRE)
#define STORE(v,x) __atomic_store_n(&(v),x,__ATOMIC_RELEASE)

static const struct z72_inline_site widget_layout_site={
    .site=0x105232a2u,.original=0xfe11f7ffu,.continuation=0x2c401c64u,.island=0x100ffd00u
};
static void (*widget_layouts[64])(u32);

static void layout_live_widget(u32 widget)
{
    void (*layout)(u32)=widget<64 ? __atomic_load_n(&widget_layouts[widget],__ATOMIC_ACQUIRE) : 0;
    if (layout) layout(widget);
    else CALL(0x10522ec9u,void,u32)(widget);
}

enum z72_inline_result z72_live_layout_install(u32 widget,void (*layout)(u32))
{
    if (widget>=64 || !layout) return Z72_INLINE_MISMATCH;
    static enum z72_inline_result result;
    if (result==Z72_INLINE_BUSY) result=z72_inline_call_install(&widget_layout_site,(u32)layout_live_widget);
    if (result==Z72_INLINE_READY) {
        void (*previous)(u32)=0;
        if (!__atomic_compare_exchange_n(&widget_layouts[widget],&previous,layout,0,__ATOMIC_RELEASE,__ATOMIC_RELAXED)
            && previous!=layout) return Z72_INLINE_MISMATCH;
    }
    return result;
}

static const struct z72_inline_site request_site={
    .site=0x10631856u,.original=0xf852f006u,.continuation=0xb17868e0u,.island=0x100ffb40u
};
static const struct z72_inline_site clear_site={
    .site=0x105228e8u,.original=0xb9c0f113u,.continuation=0xe7f82102u,.island=0x100ffb80u
};
static const struct z72_inline_site pause_site={
    .site=0x106357dau,.original=0xfeadf5a6u,.continuation=0x42bc1c64u,.island=0x100ffba0u
};
static enum z72_inline_result pause_hook;
static const struct z72_inline_site layout_site={
    .site=0x104e1820u,.original=0xff8df040u,.continuation=0xf153b140u,.island=0x100ffb88u
};
static const struct z72_inline_site bind_sites[]={
    {.site=0x10522768u,.original=0xfe92f7ffu,.continuation=0xfbe6f006u,.island=0x100ffb90u},
    {.site=0x10522752u,.original=0xfe9df7ffu,.continuation=0x48f349f5u,.island=0x100ffb98u},
};
static const struct z72_inline_site draw_site={
    .site=0x104e184au,.original=0xff78f040u,.continuation=0xd0f22800u,.island=0x100ffb48u
};
static const struct z72_inline_site present_site={
    .site=0x104e1962u,.original=0xffaaf03fu,.continuation=0xe03ee01du,.island=0x100ffb50u
};
static enum z72_inline_result request_hook,draw_hook,present_hook;
static enum z72_inline_result clear_hook,layout_hook,bind_hooks[2];
static u32 presented_output,cleared_output,combined_request,bind_request;
static u32 depth,live_output,queued,merged_batches,merged_widgets,extra_presents;
static u32 widget_only,widget_only_batches;
static const struct z72_feature *painters[Z72_FEATURE_COUNT];
static u32 painter_count;

/* The frame producer and the GUI finish independently. Match each first
 * completion to its request, including when a switch reverses mid-frame. */
struct milestone { u32 request,elapsed; };
struct handoff {
    u32 id,start,count;
    struct milestone background,gui;
    u32 present_ms,widgets,gui_total_ms,gui_count;
    u32 arrived_request,paired_count,paired_background_ms,paired_gui_ms;
    u32 combined,bind_passes,bind_controls;
};
static struct handoff switches[2];
static u32 current_request,photo_ready,arming_output;

/* GUI task only. Keep stage totals for complete single-scene first passes, separate
 * from the existing request/background pairing on the display task. */
static struct first_pass {
    u32 id,begin,layout_begin,layout_end,draw_begin,draw_end,wait_ms,waits,skipped;
    int drawn,lcd_layout,bound;
    void (*redraw)(void);
} pass;
static struct stage_times {
    u32 count,entry,layout,prepare,draw,tail,present,wait_ms,waits,skipped;
    u32 layout_draw,deferred;
} stages[2];

int z72_live_photo_ready(void)
{
    /* The shooting word, property bank and live snapshot do not switch
     * together. Only the GUI task samples the property bank. */
    return LOAD(photo_ready) && !Z72_DISPLAY_WORD(0xb25519b8u) && !Z72_DISPLAY_BYTE(0xb202beb0u);
}

static u32 now(void) { return CALL(0x1062e59du,u32,void)(); }

/* C 1.70: the scene wrapper at 0x10637c4e keeps its root in r5.
 * 0x106357ac saves {r4-r8,lr} and sleeps 100 ms after a failed poll.
 * Split only the first sleep for a pending photo EVF draw. The native
 * loop still rechecks both flags, claims the lock and owns the timeout. */
__attribute__((used,noinline)) static void render_pause(u32 delay,u32 caller,u32 root,u32 retry)
{
    if (caller!=0x10637c5du || root!=0xb202cfb8u || retry || delay!=100 ||
        depth!=1 || live_output!=Z72_EVF_OUTPUT || !pass.id || pass.id!=LOAD(current_request) || !z72_live_photo_ready() ||
        z72_settled_output()!=Z72_EVF_OUTPUT) {
        CALL(0x103dc539u,void,u32)(delay);
        return;
    }
    u32 start=now(),elapsed=0;
    for (u32 i=0;i<25 && elapsed<delay;++i) {
        CALL(0x103dc539u,void,u32)(delay-elapsed<4 ? delay-elapsed : 4);
        elapsed=now()-start;
        if (elapsed>=delay || (!Z72_DISPLAY_WORD(0xb181d3b4u) && !CALL(0x1062e289u,u32,void)())) break;
    }
    ++pass.waits;
    pass.wait_ms+=elapsed;
}

__attribute__((naked)) static void pause_entry(u32 delay)
{
    __asm__ volatile("ldr r1,[sp,#20]\n ldr r2,[sp,#4]\n mov r3,r4\n b render_pause");
}

static u32 switch_request(u32 *request)
{
    u32 output=request[0];
    if (z72_live_photo_ready() && (output==Z72_LCD_OUTPUT || output==Z72_EVF_OUTPUT)) {
        struct handoff *s=&switches[output==Z72_EVF_OUTPUT];
        u32 id=LOAD(current_request)+1;
        STORE(s->start,now());
        STORE(s->id,id);
        __atomic_fetch_add(&s->count,1,__ATOMIC_RELAXED);
        STORE(current_request,id);
    }
    return CALL(0x106378ffu,u32,u32 *)(request);
}

/* Each task reports once per request. The second arrival counts the pair,
 * in either order. Initial display setup has no opposite preview. */
static void pair_handoff(struct handoff *s,u32 id)
{
    if (__atomic_exchange_n(&s->arrived_request,id,__ATOMIC_ACQ_REL)!=id) return;
    u32 background=LOAD(s->background.elapsed),gui=LOAD(s->gui.elapsed);
    if (LOAD(current_request)!=id) return;
    __atomic_fetch_add(&s->paired_background_ms,background,__ATOMIC_RELAXED);
    __atomic_fetch_add(&s->paired_gui_ms,gui,__ATOMIC_RELAXED);
    __atomic_fetch_add(&s->paired_count,1,__ATOMIC_RELEASE);
}

void z72_live_draw_background(u32 output,u32 previous)
{
    struct handoff *s=&switches[output==Z72_EVF_OUTPUT];
    u32 id=LOAD(current_request);
    if (!id || LOAD(s->id)!=id || LOAD(s->background.request)==id) return;
    STORE(s->background.elapsed,now()-LOAD(s->start));
    STORE(s->background.request,id);
    if (previous==(output==Z72_LCD_OUTPUT ? Z72_EVF_OUTPUT : Z72_LCD_OUTPUT))
        pair_handoff(s,id);
}

/* Widget zero tail-calls the full OSD clear from the layout loop. Keep
 * the native clear and the graphics sync at 0x104e1826 in their old order. */
static u32 clear_layout(u32 layers,u32 targets)
{
    u32 output=depth==1 && live_output ? z72_settled_output() : 0;
    u32 result=CALL(0x10635c6du,u32,u32,u32)(layers,targets);
    if (output && layers==2 && targets==1 && (u32)__builtin_return_address(0)==0x1052325fu)
        cleared_output=output;
    return result;
}

/* C 1.70 0x10522490 selects a rectangle bank for every control. The GUI
 * owns the scene throughout one binding pass. Read the bank again for the
 * next pass, since the producers between the draws can update the layout. */
static void bind_controls(u32 root)
{
    int evf=root==0xb202cfb8u;
    struct handoff *s=&switches[evf];
    if (!bind_request || depth!=1 || !z72_live_photo_ready() || bind_request!=LOAD(current_request) ||
        bind_request!=LOAD(s->id) || z72_settled_output()!=(evf ? Z72_EVF_OUTPUT : Z72_LCD_OUTPUT)) {
        CALL(0x10522491u,void,u32)(root);
        return;
    }
    int repeat=evf ? combined_request==bind_request : pass.id==bind_request && pass.bound;
    u32 bank=CALL(0x10620b9du,u32,void)(),total=0,skipped=0;
    for (u32 i=0;i<64;++i) {
        u32 descriptor=Z72_DISPLAY_WORD(0x1094aa24u+4*i);
        u32 count=Z72_DISPLAY_BYTE(descriptor+0x28);
        u32 control=Z72_DISPLAY_WORD(descriptor+0x2c);
        /* Widget 30 keeps its EVF object in a separate slot. */
        u32 slot=evf && i==30 ? 0x28u : 0x24u;
        total+=count;
        for (u32 j=0;j<count;++j,control+=0x30) {
            u32 object=Z72_DISPLAY_WORD(control+slot);
            if (!object) continue;
            /* Re-read each slot after the producers. A control already
             * bound to this root needs no rectangle test or owner write. */
            if (repeat &&
                object>=0xb1800000u && object<=0xb5f00000u-0x4cu && !(object&3u) &&
                Z72_DISPLAY_WORD(object+0x48)==root) {
                ++skipped;
                continue;
            }
            if (!CALL(0x106309f1u,u32,u32)(control+4+8*bank) &&
                Z72_DISPLAY_WORD(object+0x48)!=root) Z72_DISPLAY_WORD(object+0x48)=root;
        }
    }
    pass.bound=1;
    pass.skipped+=skipped;
    __atomic_fetch_add(&s->bind_passes,1,__ATOMIC_RELAXED);
    __atomic_fetch_add(&s->bind_controls,total,__ATOMIC_RELAXED);
}

static u32 prepare_layout(u32 scenes)
{
    /* The stock loop selects the destination scene at 0x104e1810, after
     * the live-update entry snapshot. Use the selected scene for binding. */
    u32 output=z72_settled_output();
    if (depth!=1 || scenes!=1 || !output || !presented_output || output==presented_output ||
        !z72_live_photo_ready())
        return CALL(0x1052273fu,u32,void)();
    struct handoff *s=&switches[output==Z72_EVF_OUTPUT];
    u32 id=LOAD(current_request);
    u32 root=output==Z72_LCD_OUTPUT ? 0xb202ce28u : 0xb202cfb8u;
    if (!id || LOAD(s->id)!=id || LOAD(s->gui.request)==id ||
        Z72_DISPLAY_WORD(0xb25519b8u) || Z72_DISPLAY_BYTE(0xb1821b18u) ||
        Z72_DISPLAY_BYTE(0xb202be70u) || Z72_DISPLAY_BYTE(0xb202c016u) ||
        Z72_DISPLAY_BYTE(0xb202c017u) || CALL(0x10632495u,u32,void)() ||
        (output==Z72_LCD_OUTPUT && (CALL(0x10543415u,u32,void)()&0xfeu)) ||
        !CALL(0x1052336bu,u32,void)() || z72_display_work_pending())
        return CALL(0x1052273fu,u32,void)();

    bind_request=id;
    /* Partial erases have to run before new widgets cover their regions. */
    if (cleared_output!=output || live_output!=output) {
        if (output==Z72_LCD_OUTPUT && live_output==output && pass.id==id) pass.lcd_layout=1;
        return CALL(0x1052273fu,u32,void)();
    }

    /* Bind the widget owners before the producers run. Leave dirty flags
     * intact for the second draw, including its abort callback and wait. */
    bind_controls(root);
    if (id!=LOAD(current_request) || output!=z72_settled_output() || z72_display_work_pending())
        return CALL(0x1052273fu,u32,void)();
    combined_request=id;
    return 1;
}

int z72_live_defer_lcd_paint(void (*redraw)(void))
{
    if (depth!=1 || !pass.lcd_layout || pass.redraw || pass.id!=LOAD(current_request) ||
        !z72_live_photo_ready() || z72_settled_output()!=Z72_LCD_OUTPUT) return 0;
    pass.redraw=redraw;
    return 1;
}

__attribute__((used,noinline)) static u32 draw_layout(u32 scenes)
{
    if (!pass.id || depth!=1 || scenes!=1) return prepare_layout(scenes);
    pass.layout_begin=now();
    u32 result=prepare_layout(scenes);
    pass.lcd_layout=0;
    /* The native list clears dirty flags after calling a painter. Re-arm
     * after it returns, even on abort. Never keep the native object here. */
    if (pass.redraw) pass.redraw();
    if (result) pass.layout_end=now();
    return result;
}

__attribute__((naked)) static u32 layout_entry(void)
{
    __asm__ volatile("mov r0,r7\n b draw_layout");
}

static void native_present(void)
{
    if (!z72_live_photo_ready()) {
        CALL(0x105218bbu,void,void)();
        return;
    }
    u32 output=z72_settled_output();
    struct handoff *s=&switches[output==Z72_EVF_OUTPUT];
    u32 id=LOAD(current_request);
    int first=output && id && LOAD(s->id)==id && LOAD(s->gui.request)!=id;
    u32 start=first ? now() : 0;
    CALL(0x105218bbu,void,void)();
    if (!output || output!=z72_settled_output() || Z72_DISPLAY_WORD(0xb25519b8u) || depth!=1) return;
    presented_output=output;
    bind_request=0;
    if (first && id==LOAD(current_request)) {
        u32 end=now(),elapsed=end-LOAD(s->start);
        if (output==live_output && pass.id==id && pass.drawn) {
            struct stage_times *t=&stages[output==Z72_EVF_OUTPUT];
            __atomic_fetch_add(&t->entry,pass.begin-LOAD(s->start),__ATOMIC_RELAXED);
            __atomic_fetch_add(&t->layout,pass.layout_end-pass.begin,__ATOMIC_RELAXED);
            __atomic_fetch_add(&t->prepare,pass.draw_begin-pass.layout_end,__ATOMIC_RELAXED);
            __atomic_fetch_add(&t->draw,pass.draw_end-pass.draw_begin,__ATOMIC_RELAXED);
            __atomic_fetch_add(&t->tail,start-pass.draw_end,__ATOMIC_RELAXED);
            __atomic_fetch_add(&t->present,end-start,__ATOMIC_RELAXED);
            __atomic_fetch_add(&t->wait_ms,pass.wait_ms,__ATOMIC_RELAXED);
            __atomic_fetch_add(&t->waits,pass.waits,__ATOMIC_RELAXED);
            __atomic_fetch_add(&t->skipped,pass.skipped,__ATOMIC_RELAXED);
            __atomic_fetch_add(&t->layout_draw,pass.layout_end-pass.layout_begin,__ATOMIC_RELAXED);
            if (pass.redraw) __atomic_fetch_add(&t->deferred,1,__ATOMIC_RELAXED);
            __atomic_fetch_add(&t->count,1,__ATOMIC_RELEASE);
        }
        STORE(s->present_ms,end-start);
        STORE(s->widgets,queued);
        STORE(s->gui.elapsed,elapsed);
        if (combined_request==id)
            __atomic_fetch_add(&s->combined,1,__ATOMIC_RELAXED);
        __atomic_fetch_add(&s->gui_total_ms,elapsed,__ATOMIC_RELAXED);
        __atomic_fetch_add(&s->gui_count,1,__ATOMIC_RELAXED);
        STORE(s->gui.request,id);
        pair_handoff(s,id);
    }
    if (queued && output==live_output) {
        __atomic_fetch_add(&merged_batches,1,__ATOMIC_RELAXED);
        __atomic_fetch_add(&merged_widgets,queued,__ATOMIC_RELAXED);
        if (widget_only) __atomic_fetch_add(&widget_only_batches,1,__ATOMIC_RELAXED);
        queued=widget_only=0;
    }
}

void z72_overlay_present(void)
{
    if (!Z72_DISPLAY_WORD(0xb25519b8u)) __atomic_fetch_add(&extra_presents,1,__ATOMIC_RELAXED);
    CALL(0x105218bbu,void,void)();
}

/* C 1.70 has prepared the stock objects by the second draw. For one scene
 * we can also paint when only our widgets changed. A second scene would
 * replace r6 in the next iteration, so keep the existing fallback there. */
static unsigned long long paint_widgets(u32 native_dirty,u32 scenes)
{
    if (depth!=1 || !live_output || live_output!=z72_settled_output() ||
        !z72_live_photo_ready() || Z72_DISPLAY_BYTE(0xb1821b18u) ||
        Z72_DISPLAY_BYTE(0xb202c016u) || Z72_DISPLAY_BYTE(0xb202c017u) ||
        z72_display_work_pending() || !CALL(0x1052336bu,u32,void)())
        return CALL(0x1052273fu,u32,void)();

    int idle=!native_dirty && !CALL(0x10554e67u,u32,void)();
    if (idle && scenes!=1) return CALL(0x1052273fu,u32,void)();
    u32 widgets=z72_photo_af_hud_queue();
    for (u32 i=0;i<painter_count;++i) {
        const struct z72_feature *feature=painters[i];
        if (!feature->queue_live_draw) continue;
        int prepared=feature->queue_live_draw();
        /* Temporary painters confirm their own visibility after the draw. */
        if (prepared && !feature->finish_live_draw) ++widgets;
    }
    u32 drawn=CALL(0x1052273fu,u32,void)();
    for (u32 i=0;i<painter_count;++i) {
        const struct z72_feature *feature=painters[i];
        if (feature->finish_live_draw) widgets+=feature->finish_live_draw(drawn);
    }
    if (drawn && widgets && live_output==z72_settled_output()) {
        if (idle) {
            if (z72_display_work_pending()) return drawn;
            widget_only=1;
        }
        queued+=widgets;
        if (idle) return (1ull<<32)|drawn;
    }
    return drawn;
}

__attribute__((used,noinline)) static unsigned long long draw_widgets(u32 native_dirty,u32 scenes)
{
    if (!pass.id || depth!=1 || scenes!=1) return paint_widgets(native_dirty,scenes);
    pass.draw_begin=now();
    unsigned long long result=paint_widgets(native_dirty,scenes);
    pass.draw_end=now();
    pass.drawn=(u32)result!=0;
    return result;
}

__attribute__((naked)) static u32 draw_entry(void)
{
    /* r0 remains the draw result. r1 asks the caller to present via its
     * own r6 tests at 0x104e1960 and 0x104e198a. */
    __asm__ volatile("push {r4,lr}\n mov r0,r6\n mov r1,r7\n bl draw_widgets\n"
                     "cbz r1,1f\n movs r6,#1\n1: pop {r4,pc}");
}

static void z72_live_draw_install(void)
{
    if (!painter_count) {
        for (u32 i=0;i<Z72_FEATURE_COUNT;++i) {
            const struct z72_feature *feature=z72_feature_registry[i];
            if (feature->queue_live_draw || feature->finish_live_draw) painters[painter_count++]=feature;
        }
    }
    if (request_hook==Z72_INLINE_BUSY)
        request_hook=z72_inline_call_install(&request_site,(u32)switch_request);
    if (present_hook==Z72_INLINE_BUSY)
        present_hook=z72_inline_call_install(&present_site,(u32)native_present);
    if (present_hook==Z72_INLINE_READY && draw_hook==Z72_INLINE_BUSY)
        draw_hook=z72_inline_call_install(&draw_site,(u32)draw_entry);
    if (request_hook==Z72_INLINE_READY && draw_hook==Z72_INLINE_READY && clear_hook==Z72_INLINE_BUSY)
        clear_hook=z72_inline_entry_install(&clear_site,(u32)clear_layout);
    if (clear_hook==Z72_INLINE_READY && layout_hook==Z72_INLINE_BUSY)
        layout_hook=z72_inline_call_install(&layout_site,(u32)layout_entry);
    if (layout_hook==Z72_INLINE_READY && pause_hook==Z72_INLINE_BUSY)
        pause_hook=z72_inline_call_install(&pause_site,(u32)pause_entry);
    if (layout_hook==Z72_INLINE_READY)
        for (u32 i=0;i<2;++i)
            if (bind_hooks[i]==Z72_INLINE_BUSY)
                bind_hooks[i]=z72_inline_call_install(&bind_sites[i],(u32)bind_controls);
}

static u32 photo_live_output(void)
{
    if (Z72_DISPLAY_BYTE(0xb1821b18u) || !z72_photo_af_live_ready()) return 0;
    return z72_settled_output();
}

/* Keep the native GUI call directly in dispatch_live. No extra module
 * stack frame should remain while firmware paints the movie display. */
void z72_live_draw_begin(void)
{
    if (++depth!=1) return;
    live_output=arming_output=0;
    cleared_output=combined_request=bind_request=0;
    queued=widget_only=0;
    if (z72_af_selector()!=Z72_AF_PHOTO || Z72_DISPLAY_BYTE(0xb202beb0u)) {
        STORE(photo_ready,0);
        presented_output=0;
    } else if (!LOAD(photo_ready)) {
        arming_output=photo_live_output();
    } else {
        z72_live_draw_install();
        live_output=z72_routed_output();
        u32 id=LOAD(current_request);
        const struct handoff *s=&switches[live_output==Z72_EVF_OUTPUT];
        if (live_output && id && id==LOAD(s->id) &&
            id!=LOAD(s->gui.request) && layout_hook==Z72_INLINE_READY)
            pass=(struct first_pass){.id=id,.begin=now()};
    }
}

void z72_live_draw_end(void)
{
    if (--depth) return;
    pass.id=0;
    pass.redraw=0;
    queued=widget_only=0;
    if (arming_output && z72_af_selector()==Z72_AF_PHOTO && !Z72_DISPLAY_BYTE(0xb202beb0u) &&
        photo_live_output()==arming_output)
        STORE(photo_ready,1);
}

__attribute__((target("hwdiv"))) void z72_live_draw_collect(struct z72_diagnostic_log *log)
{
    z72_diagnostics_u32(log,"photo_draw_ready",z72_live_photo_ready());
    z72_diagnostics_u32(log,"switch_hook",request_hook==Z72_INLINE_READY);
    z72_diagnostics_u32(log,"present_hook",present_hook==Z72_INLINE_READY);
    z72_diagnostics_u32(log,"batch_hook",draw_hook==Z72_INLINE_READY);
    z72_diagnostics_u32(log,"layout_hook",layout_hook==Z72_INLINE_READY);
    z72_diagnostics_u32(log,"evf_pause_hook",pause_hook==Z72_INLINE_READY);
    z72_diagnostics_u32(log,"merged_batches",LOAD(merged_batches));
    z72_diagnostics_u32(log,"merged_widgets",LOAD(merged_widgets));
    z72_diagnostics_u32(log,"widget_only_batches",LOAD(widget_only_batches));
    z72_diagnostics_u32(log,"extra_presents",LOAD(extra_presents));
    for (u32 evf=0;evf<2;++evf) {
        const struct handoff *s=&switches[evf];
        const struct stage_times *t=&stages[evf];
        u32 n=LOAD(t->count);
        z72_diagnostics_u32(log,evf ? "evf_stage_samples" : "lcd_stage_samples",n);
        if (n) {
            z72_diagnostics_u32(log,evf ? "evf_gui_entry_avg_ms" : "lcd_gui_entry_avg_ms",LOAD(t->entry)/n);
            z72_diagnostics_u32(log,evf ? "evf_layout_avg_ms" : "lcd_layout_avg_ms",LOAD(t->layout)/n);
            z72_diagnostics_u32(log,evf ? "evf_layout_draw_avg_ms" : "lcd_layout_draw_avg_ms",LOAD(t->layout_draw)/n);
            z72_diagnostics_u32(log,evf ? "evf_sync_prepare_avg_ms" : "lcd_sync_prepare_avg_ms",LOAD(t->prepare)/n);
            z72_diagnostics_u32(log,evf ? "evf_draw_avg_ms" : "lcd_draw_avg_ms",LOAD(t->draw)/n);
            z72_diagnostics_u32(log,evf ? "evf_pre_present_avg_ms" : "lcd_pre_present_avg_ms",LOAD(t->tail)/n);
            z72_diagnostics_u32(log,evf ? "evf_present_avg_ms" : "lcd_present_avg_ms",LOAD(t->present)/n);
            z72_diagnostics_u32(log,evf ? "evf_bind_skipped" : "lcd_bind_skipped",LOAD(t->skipped));
            if (evf) {
                z72_diagnostics_u32(log,"evf_render_pause_calls",LOAD(t->waits));
                z72_diagnostics_u32(log,"evf_render_pause_total_ms",LOAD(t->wait_ms));
            } else z72_diagnostics_u32(log,"lcd_overlay_deferred",LOAD(t->deferred));
        }
        u32 id=LOAD(s->id);
        z72_diagnostics_u32(log,evf ? "evf_requests" : "lcd_requests",LOAD(s->count));
        z72_diagnostics_u32(log,evf ? "evf_first_draw_merged" : "lcd_first_draw_merged",LOAD(s->combined));
        z72_diagnostics_u32(log,evf ? "evf_bind_passes" : "lcd_bind_passes",LOAD(s->bind_passes));
        z72_diagnostics_u32(log,evf ? "evf_bind_controls" : "lcd_bind_controls",LOAD(s->bind_controls));
        if (!id) continue;
        u32 count=LOAD(s->gui_count);
        z72_diagnostics_u32(log,evf ? "evf_gui_samples" : "lcd_gui_samples",count);
        if (count) z72_diagnostics_u32(log,evf ? "evf_gui_avg_ms" : "lcd_gui_avg_ms",LOAD(s->gui_total_ms)/count);
        u32 pairs=LOAD(s->paired_count);
        z72_diagnostics_u32(log,evf ? "evf_handoff_samples" : "lcd_handoff_samples",pairs);
        if (pairs) {
            z72_diagnostics_u32(log,evf ? "evf_handoff_background_avg_ms" : "lcd_handoff_background_avg_ms",LOAD(s->paired_background_ms)/pairs);
            z72_diagnostics_u32(log,evf ? "evf_handoff_gui_avg_ms" : "lcd_handoff_gui_avg_ms",LOAD(s->paired_gui_ms)/pairs);
        }
        z72_diagnostics_u32(log,evf ? "evf_switch_ms" : "lcd_switch_ms",LOAD(s->start));
        if (LOAD(s->background.request)==id)
            z72_diagnostics_u32(log,evf ? "evf_background_ms" : "lcd_background_ms",LOAD(s->background.elapsed));
        if (LOAD(s->gui.request)!=id) continue;
        z72_diagnostics_u32(log,evf ? "evf_native_present_call_end_ms" : "lcd_native_present_call_end_ms",LOAD(s->gui.elapsed));
        z72_diagnostics_u32(log,evf ? "evf_native_present_ms" : "lcd_native_present_ms",LOAD(s->present_ms));
        z72_diagnostics_u32(log,evf ? "evf_first_merged_widgets" : "lcd_first_merged_widgets",LOAD(s->widgets));
    }
}
