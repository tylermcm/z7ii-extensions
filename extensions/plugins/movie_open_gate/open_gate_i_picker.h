/* SPDX-License-Identifier: MIT */
#include "inline_call.h"

enum {
    OG_I_APP_SIZE=0x3301u, OG_I_VIEW=0xb1824270u,
    OG_I_LCD_PAGE=0xb2bc6e3cu, OG_I_EVF_PAGE=0xb2bc7454u,
    OG_I_LCD_ENTRIES=0x116ca5f0u, OG_I_EVF_ENTRIES=0x116ca6c8u,
    OG_I_PAGE_ROWS=27u, OG_I_FIRST_TILE=5u, OG_I_TAIL_TILE=8u,
    OG_I_NAV=0xb203250cu, OG_I_FRAME_ROW=1u, OG_I_FRAME_COLUMNS=4u, OG_I_QUALITY_COLUMNS=2u,
    OG_I_TAIL_FIRST=OG_SIZE_ROWS-OG_SIZE_ROWS%OG_I_FRAME_COLUMNS,
    OG_I_CAPTURE_DRIVER=0xb1868af0u, OG_I_CAPTURE_CONTEXT=0xb1868b7cu
};

static u32 og_i_focus_gate;
static int og_i_page_seen;

static int og_i_fx_standby(void)
{
    return !BYTE(RAW_MOVIE_PHASE) && !BYTE(RAW_ENCODER_PHASE) && og_fx_selected() &&
        CALL(0x104e6403u,u32,void)()<0xfu;
}

static int og_i_size_focused(void)
{
    return !BYTE(OG_I_APP) && og_i_fx_standby() &&
        CALL(0x106020edu,u32,void)()==OG_I_SIZE_SCENE;
}

static u32 og_i_setting_signature(void)
{
    return 2u*og_size_preset()+!!CALL(0x1063c7d5u,u32,u32)(0xc04u);
}

static int og_i_arm(u32 choice)
{
    if (og_mode_selected()) return load(&og_active_choice)==choice;
    if (load(&state)!=IDLE || !og_i_fx_standby()) return 0;
    store(&og_i_requested,1u);
    if (arm_expand(choice)) {
        store(&deadline,clock_us()+SWITCH_WINDOW_US);
        return 1;
    }
    store(&og_i_requested,0u);
    return 0;
}

/* Run the stock capture reconfiguration on its own task. Writing the same
 * frame-size properties produces no change notification in 10101a5a. */
static void og_i_reapply_capture(void)
{
    const u32 stage=load(&state);
    const int entering=(stage==PRIME || stage==SUSPENDED) && !load(&og_stock_requested);
    const int leaving=stage==WIDE && load(&og_stock_requested);
    if (!entering && !leaving) return;

    const u32 driver=OG_I_CAPTURE_DRIVER, current=WORD(OG_I_CAPTURE_CONTEXT);
    const int can_retry=stage==PRIME && og_high_rate(load(&og_active_choice));
    if (BYTE(RAW_MOVIE_PHASE) || BYTE(RAW_ENCODER_PHASE) || !og_fx_selected() ||
        og_size_preset()!=og_active_rate()->preset) goto failed;
    const int input_ready=profile() && !WORD(PENDING_STOP) && four_slots() &&
        geometry()==(entering ? STOCK_VIEW : TEST_VIEW);
    if (!input_ready || BYTE(driver+0x12u)==6u || BYTE(driver+6u)==3u || BYTE(driver+1u)==6u ||
        BYTE(driver+0x29u) || WORD(driver+0x90u) || WORD(driver+0x94u) ||
        !known_ram(current,0x2f90u)) {
        /* The stock capture transition can still own the template when the menu closes. */
        if (can_retry && !__atomic_exchange_n(&og_i_retry_used,1u,__ATOMIC_ACQ_REL)) {
            store(&og_i_retry_at,(clock_us()+200000u)|1u);
            return;
        }
        goto failed;
    }
    const u32 capture=CALL(0x1030a177u,u32,void)();
    if (!capture) goto failed;
    /* Build from current settings on the capture task, as in 1032613e.
     * Keep the apply step even when the native comparison would skip it. */
    CALL(0x103197fdu,void,u32)(capture);
    if (BYTE(capture)!=1u || BYTE(capture+1u) || BYTE(capture+0x4d4u)!=4u ||
        BYTE(capture+0x4d5u)!=1u || BYTE(capture+0x4d6u)!=og_active_rate()->sensor) {
        CALL(0x1032a501u,void,u32,u32)(capture,0x51a0u);
        goto failed;
    }
    CALL(0x10319f8bu,void,void)();
    BYTE(driver+4u)=BYTE(driver+3u);
    const u32 result=CALL(0x103259cdu,u32,u32)(capture);
    CALL(0x10323199u,void,u32)(result);
    if (result!=0x12u) return;

failed:
    if (leaving) store(&og_stock_requested,0u);
    else {
        u32 expected=stage;
        __atomic_compare_exchange_n(&state,&expected,DECLINED,0,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED);
    }
}

static void og_i_request_reapply(void)
{
    CALL(0x10319d57u,void,void (*)(void),const void *,u32,u32)(og_i_reapply_capture,0,0,0);
}

static int og_i_page_open(void)
{
    return HALF(OG_I_APP)==OG_I_APP_SIZE && BYTE(OG_I_MODEL)==OG_I_SIZE_SCENE &&
        (WORD(OG_I_VIEW+0x70u)==OG_I_LCD_PAGE || WORD(OG_I_VIEW+0x74u)==OG_I_EVF_PAGE);
}

/* Enter on the selected OG page without changing the native frame cursor.
 * Keep subsequent paging within this visit under the user's control. */
static void og_i_track_page(void)
{
    if (!og_i_page_open()) {
        og_i_page_seen=0;
        og_i_focus_gate=0;
    } else if (!og_i_page_seen && og_i_fx_standby()) {
        og_i_page_seen=1;
        og_i_focus_gate=og_i_display_choice();
    }
}

static u32 og_i_page_tile(u32 page,u32 slot)
{
    const u32 entries=WORD(page+4u);
    const u32 tile=WORD(entries+8u*slot);
    return WORD(WORD(tile+4u));
}

static void og_i_page_color(u32 widget,u32 active_row,u32 focused)
{
    CALL(0x10636193u,void,u32,u32)(widget,focused);
    const u32 color=CALL(0x1060d0dbu,u32,u32,u32,u32)(active_row,focused,0);
    const u32 border=CALL(0x1060d085u,u32,u32,u32,u32)(active_row,focused,0);
    CALL(0x106361f5u,void,u32,u32,u32)(widget,WORD(widget+0x34u),color);
    CALL(0x10636207u,void,u32,u32,u32)(widget,WORD(widget+0x3cu),border);
    WORD(widget+0xb0u)=border;
}

static u32 og_i_page_widget(u32 page,u32 list,u32 slot)
{
    if (!list || (page!=OG_I_LCD_PAGE && page!=OG_I_EVF_PAGE)) return 0;
    const u32 id=og_i_page_tile(page,slot);
    return id ? CALL(0x10635cefu,u32,u32,u32)(id,list) : 0;
}

static u32 og_i_page_draw(u32 page,u32 list)
{
    const u32 focused=og_i_focus_gate;
    const u32 active_row=CALL(0x10658837u,u32,void)()==OG_I_FRAME_ROW;
    if (!focused) return 0;
    /* Reuse the native frame widgets for the page containing the OG rates. */
    u32 selected=0;
    for (u32 slot=OG_I_FIRST_TILE;slot<=OG_I_TAIL_TILE;++slot) {
        const u32 widget=og_i_page_widget(page,list,slot), choice=slot-OG_I_FIRST_TILE+1u;
        if (!widget) continue;
        const int visible=choice<=OG_CHOICES;
        if (visible) {
            CALL(0x106361c9u,void,u32,u32,u32)(widget,og_i_badge(choice),0);
            og_i_page_color(widget,active_row,choice==focused);
        }
        CALL(0x106361a5u,void,u32,u32)(widget,visible);
        CALL(0x106361b7u,void,u32,u32)(widget,visible);
        CALL(0x1063618bu,void,u32,u32)(widget,1);
        if (choice==focused) selected=widget;
    }
    return selected;
}

static void og_i_page_highlight(u32 focused)
{
    const u32 previous=og_i_focus_gate;
    og_i_focus_gate=focused;
    const u32 previous_display=WORD(OG_I_VIEW+4u);
    for (u32 display=0;display<2;++display) {
        if (!WORD(OG_I_VIEW+0x70u+4u*display)) continue;
        CALL(0x1060d03fu,void,u32)(display);
        const u32 page=WORD(OG_I_VIEW+0x6cu), list=CALL(0x1060d027u,u32,void)();
        if (previous && !focused)
            CALL(0x1060fa7bu,void,void)(); /* Restore the original frame widgets. */
        else if (!og_i_page_draw(page,list)) continue;
        if ((previous || focused) && CALL(0x10658837u,u32,void)()==OG_I_FRAME_ROW) {
            /* The native cursor stays on its backing frame tile. */
            const u32 index=CALL(0x106028fdu,u32,void)();
            const u32 slot=OG_I_TAIL_TILE+1u-OG_I_FRAME_COLUMNS+index%OG_I_FRAME_COLUMNS;
            const u32 widget=og_i_page_widget(page,list,slot);
            if (widget && !focused) og_i_page_color(widget,1u,!focused);
        }
        CALL(0x10635cf7u,void,u32,u32)(list,0x106355dbu);
    }
    CALL(0x1060d03fu,void,u32)(previous_display);
}

static int og_i_page_tail(void)
{
    if (!og_i_page_open() || !og_i_fx_standby()) return 0;
    if (og_i_focus_gate) return 1;
    const u32 index=CALL(0x106028fdu,u32,void)();
    return index>=OG_I_TAIL_FIRST && index<OG_SIZE_ROWS;
}

/* The renderer draws the row here, then styles the selected widget in r6.
 * Point that final pass at the OG tile while it owns focus. */
__attribute__((used,noinline)) static u32 og_i_page_redraw(u32 anchor,u32 selected)
{
    CALL(0x106159c3u,void,u32)(anchor);
    og_i_track_page();
    if (!og_i_page_tail()) return selected;
    const u32 widget=og_i_page_draw(WORD(OG_I_VIEW+0x6cu),CALL(0x1060d027u,u32,void)());
    if (!widget || !og_i_focus_gate || !selected || selected==widget) return selected;
    if (CALL(0x10658837u,u32,void)()!=OG_I_FRAME_ROW) return selected;
    og_i_page_color(selected,1u,0u);
    return widget;
}

__attribute__((naked)) static void og_i_page_redraw_hook(void)
{
    __asm__ volatile(
        "push {r4,lr}\n"
        "mov r1,r6\n"
        "bl og_i_page_redraw\n"
        "mov r6,r0\n"
        "pop {r4,pc}\n"
    );
}

static const struct z72_inline_site og_i_redraw_site={
    .site=0x1060fdd8u,.original=0xfdf3f005u,.continuation=0x0090f8d6u,.island=0x100ffff0u
};

static void og_i_page_refresh(void)
{
    og_i_track_page();
    if (og_i_page_tail()) og_i_page_highlight(og_i_focus_gate);
    else if (og_i_focus_gate && og_i_page_open()) og_i_page_highlight(0);
    else og_i_focus_gate=0;
}

static u32 og_i_event(u32 event)
{
    if (event==2u) og_i_icons();
    const u32 result=Z72_I_NATIVE_EVENT(event);
    og_i_page_refresh();
    return result;
}

static u32 og_i_commit_choice(void)
{
    og_i_icons();
    const u32 result=Z72_I_NATIVE_INPUT(0x1bu);
    z72_movie_i_refresh_root();
    return result;
}

static u32 og_i_page_confirm(void)
{
    const u32 choice=og_i_focus_gate, backing=og_rates[choice].preset;
    if (!choice || CALL(0x10601ecfu,u32,u32)(backing)) return 0;
    if (og_size_pick(choice,0,0,0,0)) return 0;
    og_i_page_highlight(0);
    /* Select the backing preset through the same cursor setters as native
     * navigation. Native OK commits the staged movie configuration. */
    const u32 column=OG_I_QUALITY_COLUMNS+backing%OG_I_FRAME_COLUMNS;
    WORD(OG_I_NAV+0xcu)=OG_I_FRAME_ROW;
    WORD(OG_I_NAV+4u)=column;
    CALL(0x10602625u,void,u32)(backing);
    CALL(0x1060263bu,void,u32)(column);
    const u32 result=og_i_commit_choice();
    store(&og_i_refresh_pending,1u);
    return result;
}

static int og_i_page_touch(void)
{
    u32 route=0,widget=0;
    CALL(0x10623521u,void,u32 *,u32 *)(&route,&widget);
    if (!route || !widget || !WORD(widget)) return 0;
    const u32 lcd=WORD(OG_I_VIEW+0x70u),evf=WORD(OG_I_VIEW+0x74u);
    if (!og_i_focus_gate) return 0;
    for (u32 slot=OG_I_FIRST_TILE;slot<=OG_I_TAIL_TILE;++slot) {
        if ((lcd!=OG_I_LCD_PAGE || WORD(widget)!=og_i_page_tile(lcd,slot)) &&
            (evf!=OG_I_EVF_PAGE || WORD(widget)!=og_i_page_tile(evf,slot))) continue;
        const u32 choice=slot-OG_I_FIRST_TILE+1u;
        if (choice<=OG_CHOICES) {
            if (BYTE(route+8u)) og_i_page_highlight(choice);
            else if (og_i_focus_gate==choice) og_i_page_confirm();
        }
        return 1;
    }
    return 0;
}

#include "open_gate_i_wheel.h"

static u32 og_i_input(u32 key)
{
    og_i_track_page();
    const int dial=key>=0x41u && key<=0x44u;
    const int root=(dial || key==0x1bu || key==0x50u) && og_i_size_focused();
    const int page=og_i_page_open();
    const int size_dial=key==0x41u || key==0x42u;
    if (size_dial && (root || og_i_stock_wheel()) && og_i_wheel_input(key,root)) return 0;
    if (og_i_wheel_active()) {
        if (key==0x1bu) return og_i_wheel_confirm();
        if (dial) {
            og_i_wheel_step(key);
            return 0;
        }
        if (key==0x50u) return 0;
    }
    const int stick=page && key>=0x30u && key<=0x33u && CALL(0x1063c7d5u,u32,u32)(0x1151u)!=3u;
    /* State 1 dispatches 2/6/8 as direction 2, and 3/7/9 as direction 3. */
    const int right=key==2u || key==6u || key==8u || key==0x42u || (stick && key==0x30u);
    const int left=key==3u || key==7u || key==9u || key==0x41u || (stick && key==0x31u);
    const u32 index=page ? CALL(0x106028fdu,u32,void)() : OG_SIZE_ROWS;
    const int frame=page && CALL(0x10658837u,u32,void)()==OG_I_FRAME_ROW;
    const int reverse_candidate=frame && left && index<OG_SIZE_ROWS-1u;
    if (page && og_i_fx_standby() &&
        ((index>=OG_I_TAIL_FIRST && index<OG_SIZE_ROWS) || og_i_focus_gate)) {
        if (key==0x50u && og_i_page_touch()) return 0;
        if (key==0x1bu && og_i_focus_gate) return og_i_page_confirm();
        if (!og_i_focus_gate && right && frame && index==OG_SIZE_ROWS-1u) {
            og_i_page_highlight(OG_25);
            return 0;
        }
        if (frame && right && og_i_focus_gate && og_i_focus_gate<OG_CHOICES) {
            og_i_page_highlight(og_i_focus_gate+1u);
            return 0;
        }
        if (frame && left && og_i_focus_gate>OG_25) {
            og_i_page_highlight(og_i_focus_gate-1u);
            return 0;
        }
        if (og_i_focus_gate && frame && (left || right)) {
            og_i_page_highlight(0);
            if (left) return 0;
        }
    }

    const u32 stage=load(&state);
    const int stock_page=HALF(OG_I_APP)==OG_I_APP_SIZE && BYTE(OG_I_MODEL)==OG_I_SIZE_SCENE;
    const int editing=(og_selected_stage(stage) || load(&og_menu_pending)) &&
        (((stock_page || og_i_stock_wheel()) &&
          ((key>=2u && key<=9u) || (key>=0x30u && key<=0x33u) ||
           dial || key==0x1bu || key==0x1fu || key==0x50u)) ||
         (root && (key==0x43u || key==0x44u)));
    u32 result;
    if (editing) {
        const u32 previous=og_i_setting_signature();
        const int confirm_frame=frame && key==0x1bu;
        const u32 requested=__atomic_exchange_n(&og_stock_requested,1u,__ATOMIC_ACQ_REL);
        result=Z72_I_NATIVE_INPUT(key);
        const int leaving=confirm_frame && !og_i_page_open();
        if ((leaving || og_i_setting_signature()!=previous) && load(&og_preference) && og_save_choice(0) &&
            leaving) {
            og_i_icons();
            z72_movie_i_refresh_root();
        }
        if (!requested && load(&state)==stage && og_i_setting_signature()==previous) {
            if (leaving && stage==WIDE) og_i_request_reapply();
            else if (!leaving || stage!=SUSPENDED) store(&og_stock_requested,0);
        }
    } else {
        result=Z72_I_NATIVE_INPUT(key);
    }
    if (og_i_focus_gate && page && key==0x50u && og_i_page_open() &&
        CALL(0x106028fdu,u32,void)()!=index) og_i_page_highlight(0);
    /* Let the native reverse step pick its last available preset first. The
     * frame row wraps from the first stock preset onto OG at that boundary. */
    if (reverse_candidate && og_i_page_tail() && CALL(0x106028fdu,u32,void)()==OG_SIZE_ROWS-1u &&
        CALL(0x10658837u,u32,void)()==OG_I_FRAME_ROW)
        og_i_page_highlight(OG_CHOICES);
    else
        og_i_page_refresh();
    return result;
}

static int og_i_prepare(void)
{
    if (WORD(OG_I_LCD_PAGE)!=0x1664u || WORD(OG_I_LCD_PAGE+4u)!=OG_I_LCD_ENTRIES ||
        WORD(OG_I_EVF_PAGE)!=0x1664u || WORD(OG_I_EVF_PAGE+4u)!=OG_I_EVF_ENTRIES ||
        WORD(OG_I_LCD_PAGE+8u)!=OG_I_PAGE_ROWS || WORD(OG_I_EVF_PAGE+8u)!=OG_I_PAGE_ROWS ||
        !og_i_wheel_ready()) return 0;
    return WORD(OG_I_LCD_ENTRIES+8u*OG_I_TAIL_TILE)==0xb184c498u &&
        WORD(OG_I_EVF_ENTRIES+8u*OG_I_TAIL_TILE)==0xb184c74cu;
}
