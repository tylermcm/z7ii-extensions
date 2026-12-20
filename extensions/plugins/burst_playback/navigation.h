/* SPDX-License-Identifier: MIT */
enum { RIGHT=0x80, LEFT=0x40, UP=0x20, DOWN=0x10 };
static u32 input_hook,seek_hook;
static u32 claimed,projected,pending,stamp,blocked,handled,group_key;

static u32 tick(void) { return ((u32 (*)(void))0x1062e59du)(); }

static int playback_controls(void)
{
    const unsigned short *page=((const unsigned short *(*)(void))0x1063c2b3u)();
    u32 stick_mode=*(volatile unsigned char *)0xb188b57bu;
    u32 stick_page=page ? page[1] : 0;
    u32 stick_scene=page ? page[0] : 0;
    u32 player_state=player_active();
    /* The GUI stack and image control change state at different times.
     * The GUI's photo page is sufficient even before a DCF ID arrives. */
    if (stick_scene==3) {
        if ((stick_page>=1 && stick_page<=12) || stick_page==0x1c) return 2;
        return 1;
    }
    if (!player_state) return 0;
    return stick_mode==1 || stick_mode==11 ? 2 : 1;
}

/* Match the SW2 -> SW0 projection in 1053af38 including diagonal
 * transitions. Keep the center button and all other switches intact. */
static void map_stick(u32 address)
{
    u32 *pad=(u32 *)(address+4),*stick=(u32 *)(address+0x2c);
    u32 key=stick[0]&0xffu,previous=projected;
    if (pad[3]&0xff) STORE(pending,0);
    if (key && key!=claimed) {
        u32 context=playback_controls();
        if (context || claimed) {
            claimed=key;
            u32 stick_id=*(volatile u32 *)0xb2029d2cu;
            group_key=context==2 && LOAD(grouping) && LOAD(seek_hook)==Z72_INLINE_READY &&
                (key==UP || key==DOWN || key==LEFT || key==RIGHT);
            u32 g=photo_group(stick_id);
            blocked=group_key && g && (key==UP || key==DOWN) &&
                (stick_id&~31u)==(key==UP ? LOAD(groups[g].cover) : LOAD(groups[g].last));
            STORE(pending,0);
            STORE(handled,0);
        }
    }
    if (!claimed && !previous) return;
    if (!key) {
        claimed=0;
        if (LOAD(handled)) STORE(pending,0);
    }
    for (u32 i=0;i<5;++i) stick[i]&=~0xffu;
    u32 axis=claimed;
    if (group_key && claimed) axis=blocked ? 0 : ((claimed==LEFT || claimed==UP) ? LEFT : RIGHT);
    STORE(projected,axis);
    if (axis && group_key) {
        STORE(stamp,tick());
        STORE(pending,claimed);
    }
    pad[0]|=axis;
    pad[1]|=previous;
    u32 changed=(pad[0]^pad[1])&0xff;
    pad[2]=(pad[2]&~0xffu)|changed;
    pad[3]=(pad[3]&~0xffu)|(changed&pad[0]);
    pad[4]=(pad[4]&~0xffu)|(changed&pad[1]);
}

/* 1038b558 also produces held-state packets without calling 1038b47e.
 * Catch only unconverted SW2 input before 1053d50e dispatches it. */
static void final_stick(u32 address)
{
    if (!ram(address,0x40)) return;
    const u32 *stick=(const u32 *)(address+0x2c);
    if (!((stick[0]|stick[1]|stick[2]|stick[3]|stick[4])&0xff)) return;
    map_stick(address);
}

struct move_request {
    u32 id;
    unsigned short distance;
    unsigned char direction,wrap,condition,rating,pad[2];
};

static u32 adjacent(u32 id,u32 group,u32 forward)
{
    u32 key=id&~31u,best=key;
    if (!group) return id;
    u32 n=LOAD(used);
    if (n>LIMIT) n=LIMIT;
    for (u32 i=0;i<n;++i) {
        u32 item=LOAD(notices[i].key);
        if ((forward ? item>key && (best==key || item<best) : item<key && (best==key || item>best))
            && photo_group(item)==group) best=item;
    }
    return best|(id&15);
}

/* 10722640 submits operation 15 synchronously, then its caller publishes
 * the returned ID. Use the firmware's exact-ID request for group members. */
static u32 move_picture(u32 op,u32 size,const struct move_request *request,u32 *bytes,u32 *out)
{
    u32 (*send)(u32,u32,const struct move_request *,u32 *,u32 *)=(void *)0x10655e19u;
    u32 key=LOAD(pending);
    if (!key || !LOAD(grouping) || op!=15 || size!=sizeof(*request) || request->direction>1 ||
        !request->distance || tick()-LOAD(stamp)>350 || playback_controls()!=2)
        return send(op,size,request,bytes,out);

    STORE(handled,1);
    if (!LOAD(projected)) STORE(pending,0);
    struct move_request move=*request;
    u32 g=photo_group(move.id);
    if (key==UP || key==DOWN) {
        move.id=adjacent(move.id,g,key==DOWN);
        move.direction=2;
        move.distance=0;
    } else {
        if (g) move.id=(key==RIGHT ? LOAD(groups[g].last) : LOAD(groups[g].cover))|(move.id&15);
        move.direction=key==RIGHT;
        move.distance=1;
    }
    u32 ok=send(op,size,&move,bytes,out);
    if (!ok || *bytes<4) return ok;
    u32 result_id=out[0];
    u32 dest=photo_group(result_id);
    if ((key==LEFT || key==RIGHT) && dest && (result_id&~31u)!=LOAD(groups[dest].cover)) {
        move.id=LOAD(groups[dest].cover)|(result_id&15);
        move.direction=2;
        move.distance=0;
        ok=send(op,size,&move,bytes,out);
    }
    return ok;
}

static void install_navigation(void)
{
    static const struct z72_inline_site site={
        .site=0x10722676u,.original=0xfbcff733u,.continuation=0xd0002800u,.island=0x100ffdd0u
    };
    install_badges();
    if (seek_hook==Z72_INLINE_BUSY) seek_hook=z72_inline_call_install(&site,(u32)move_picture);
    if (input_hook==Z72_INLINE_BUSY) input_hook=z72_raw_input_install();
}
