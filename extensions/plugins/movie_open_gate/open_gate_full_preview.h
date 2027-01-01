/* SPDX-License-Identifier: MIT */

enum {
    OG_FULL_FRAME=0x10269566u, OG_FULL_FRAME_BYTES=0x124u,
    OG_FULL_FRAME_LITERAL=0x46au, OG_FULL_FRAME_STUBS=0x46eu,
    OG_FULL_DIRECT=0x10269a6eu, OG_FULL_DIRECT_BYTES=0x2c8u,
    OG_FULL_DIRECT_LITERALS=0x3b6u, OG_FULL_DIRECT_STUBS=0x3beu,
    OG_FULL_SLOT=0x1c4000u, OG_FULL_UV=0x12d400u, OG_FULL_REGION=0x1bu,
    OG_FULL_BG_SIZE=0x20144204u, OG_FULL_SCALE_US=24000u,
    OG_FULL_TILE_WORDS=OG_FULL_W/8u, OG_FULL_TILE_Y=OG_FULL_H/2u, OG_FULL_TILE_UV=(OG_FULL_TILE_Y+1u)/2u
};
enum { OG_FULL_IDLE, OG_FULL_OFFERED, OG_FULL_SCALED, OG_FULL_SHOWING };

static const u32 og_full_calls[][2]={
    {0x10u,0x10361035u}, {0x46u,0x10360f44u}, {0x58u,0x102655d1u},
    {0x60u,0x102663bfu}, {0x70u,0x10360f19u}, {0x7eu,0x10360f13u},
    {0x88u,0x10263aefu}, {0x9cu,0x102b3291u}, {0xccu,0x10263ae1u},
    {0xe4u,0x102b3291u}, {0x100u,0x102692cbu}, {0x114u,0x10263acbu}
};
static const u32 og_full_direct_calls[][2]={
    {0x10u,0x10361035u}, {0x20u,0x10361035u}, {0x46u,0x10360f44u},
    {0x5cu,0x102655d1u}, {0x66u,0x102663bfu}, {0x7eu,0x10360f19u},
    {0x8eu,0x10360f13u}, {0x98u,0x10263aefu}, {0xa4u,0x10263ae1u},
    {0xbau,0x102b3291u}, {0xd6u,0x10263aefu}, {0xecu,0x102b3291u},
    {0x128u,0x10263ae1u}, {0x13eu,0x102b3291u}, {0x166u,0x102692cbu},
    {0x17eu,0x10263acbu}, {0x1a0u,0x10360f44u}, {0x226u,0x10360f19u},
    {0x236u,0x10360f13u}, {0x24au,0x102b3291u}, {0x26eu,0x102692cbu},
    {0x282u,0x10263aefu}, {0x290u,0x10263ae1u}, {0x2a0u,0x10263acbu}
};
static _Alignas(64) u8 og_full_code[2u+OG_FULL_FRAME_STUBS+sizeof(og_full_calls)+8u];
static _Alignas(64) u8 og_full_direct_code[2u+OG_FULL_DIRECT_STUBS+sizeof(og_full_direct_calls)+16u];
struct og_full_tile {
    u32 y[OG_FULL_TILE_WORDS*OG_FULL_TILE_Y],uv[OG_FULL_TILE_WORDS*OG_FULL_TILE_UV];
};
static _Alignas(64) struct og_full_tile og_full_tiles[2];
static u32 og_full_work,og_full_request,og_full_job,og_full_disabled,og_full_front,og_full_showing;

static int og_full_lcd(void)
{
    /* Full LCD tile publication blocks JPEG completion on the capture task.
     * Leave the native display path and AF overlay paired during a burst. */
    if (og_burst(load(&og_active_choice)) && raw_capture_active()) return 0;
    return (WORD(0xb181d3a4u)&7u)==1u && !BYTE(0xb180854cu) &&
        !WORD(0x20144400u) && (WORD(0x20144404u)&0x1f1fu)==0x101u &&
        (WORD(0x20144408u)&0x1f1fu)==0x101u;
}

/* The movie AF window still starts on the first readout row. The LCD
 * preview moves that row from the centered 576-line inset to row zero.
 * 0x106dccbc adds the request origin to every box before clipping. */
static u32 og_full_af_draw(u32 rects,u32 output,u32 size,u32 request,const u32 *clip)
{
    const u32 canvas[2]={0u,(OG_FULL_H<<16)|OG_FULL_W};
    const u32 origin=request+0x24cu;
    u32 (*const draw)(u32,u32,u32,u32,const u32 *)=CALL(0x106b84bbu,u32,u32,u32,u32,u32,const u32 *);
    if (!load(&wide_input) || output!=1u || request!=0xb1fa34e8u ||
        BYTE(request+4u)<5u || BYTE(request+4u)>9u || BYTE(request+0x1d0u) ||
        WORD(origin) || WORD(origin+4u)!=canvas[1] || !og_full_lcd() ||
        (WORD(OG_FULL_BG_SIZE)&0x3fffffffu)!=canvas[1] ||
        !((load(&og_standby_ready) && og_standby_selected()) || raw_capture_active()))
        return draw(rects,output,size,request,clip);

    /* The display task holds its lock. Restore the shared request before
     * the same packet can be drawn on HDMI or the EVF. */
    const u32 shift=((OG_FULL_H-576u)/2u)<<16;
    WORD(origin)=canvas[0]-shift;
    WORD(origin+4u)=canvas[1]-shift;
    const u32 result=draw(rects,output,size,request,canvas);
    WORD(origin)=canvas[0];
    WORD(origin+4u)=canvas[1];
    return result;
}

static void install_og_af_draw(void)
{
    static const struct z72_inline_site site={
        .site=0x1057ffa0u,.original=0xfa8bf138u,.continuation=0x0028f894u,.island=0x100ffbb0u
    };
    if (load(&og_af_draw_hook)!=Z72_INLINE_READY)
        store(&og_af_draw_hook,z72_inline_call_install(&site,(u32)og_full_af_draw));
}

static int og_full_body_slot(u32 y,u32 uv)
{
    const u32 handle=WORD(0xb26b4cd4u), index=handle&0xffffu;
    if (handle>>16!=OG_FULL_REGION || index>=10u) return 0;
    const u32 table=0xb1e93ffcu+0x38u*OG_FULL_REGION+4u*(index+1u);
    const u32 arena=WORD(table);
    if (!known_ram(arena,20u) || WORD(arena)!=handle || WORD(arena+12u)!=OG_FULL_SLOT) return 0;
    const u32 base=WORD(arena+4u),count=WORD(arena+16u);
    return count && count<=16u && WORD(arena+8u)==count*OG_FULL_SLOT &&
        y>=base && y<=0xffffffffu-OG_FULL_SLOT && y-base<count*OG_FULL_SLOT && !((y-base)%OG_FULL_SLOT) &&
        uv==y+OG_FULL_UV && z72_raw_identity_span(y,OG_FULL_W*OG_FULL_ALLOC_H) &&
        z72_raw_identity_span(uv,OG_FULL_W*OG_FULL_ALLOC_H/2u);
}

static int og_full_scale(u32 source,u32 tile,u32 started)
{
    for (u32 row=0;row<OG_FULL_TILE_Y;++row) {
        if (!(row&15u) && clock_us()-started>=OG_FULL_SCALE_US) return 0;
        const u32 from=(row*MIPU_HEIGHT+MIPU_HEIGHT/2u)/OG_FULL_TILE_Y;
        const u32 *in=(const u32 *)(source+from*NATIVE_2K_PITCH);
        u32 *out=og_full_tiles[tile].y+row*OG_FULL_TILE_WORDS;
        CALL(0x1034fa29u,void,const void *,u32)(in,MIPU_WIDTH);
        for (u32 x=0;x<OG_FULL_TILE_WORDS;++x,in+=4u) {
            in+=(x==42u || x==85u);
            out[x]=((in[0]>>8)&0xffu)|(in[1]&0xff00u)|((in[2]&0xff00u)<<8)|((in[3]&0xff00u)<<16);
        }
    }
    source+=NATIVE_2K_UV;
    for (u32 row=0;row<OG_FULL_TILE_UV;++row) {
        if (!(row&15u) && clock_us()-started>=OG_FULL_SCALE_US) return 0;
        const u32 from=(row*(MIPU_HEIGHT/2u)+MIPU_HEIGHT/4u)/OG_FULL_TILE_UV;
        const u32 *in=(const u32 *)(source+from*NATIVE_2K_PITCH);
        u32 *out=og_full_tiles[tile].uv+row*OG_FULL_TILE_WORDS;
        CALL(0x1034fa29u,void,const void *,u32)(in,MIPU_WIDTH);
        for (u32 x=0;x<OG_FULL_TILE_WORDS;++x,in+=4u) {
            in+=(x==42u || x==85u);
            out[x]=(in[0]>>16)|(in[2]&0xffff0000u);
        }
    }
    return 1;
}

static void og_full_offer(u32 slot)
{
    if (load(&og_full_disabled) || load(&og_full_job)!=OG_FULL_IDLE) return;
    /* Keep LCD scaling on the original heap-backed recorder surfaces.
     * The additional native-pool slots only feed the encoder. */
    if (slot>=og_record_pool_first) return;
    store(&og_full_pin,slot+1u);
    store(&og_full_job,OG_FULL_OFFERED);
}

/* The worker owns this job through scaling and releases the borrowed input. */
static void og_full_process(void)
{
    if (load(&og_full_job)!=OG_FULL_OFFERED) return;
    const u32 pin=load(&og_full_pin);
    int ready=0;
    if (pin && pin<=og_record_count && raw_capture_active()) {
        const u32 tile=load(&og_full_front)==1u;
        const u32 started=clock_us();
        const int scaled=og_full_scale(og_record_frames[pin-1u].y,tile,started);
        const u32 elapsed=clock_us()-started;

        if (!scaled || elapsed>=OG_FULL_SCALE_US) {
            if (!og_high_rate(load(&og_active_choice))) store(&og_full_disabled,1u);
        } else if (raw_capture_active()) {
            ready=1;
        }
    }
    store(&og_full_pin,0u);
    store(&og_full_job,ready ? OG_FULL_SCALED : OG_FULL_IDLE);
}

static void og_full_publish(u32 dst,const u32 *in,u32 rows,int chroma)
{
    /* Stay below the native whole-cache threshold. */
    const u32 limit=0x40000u, bytes=OG_FULL_W*rows;
    for (u32 offset=0;offset<bytes;offset+=limit) {
        const u32 len=bytes-offset<limit ? bytes-offset : limit;
        CALL(0x1034fa29u,void,u32,u32)(dst+offset,len);
    }
    _Alignas(64) u32 line[OG_FULL_W/4u];
    for (u32 row=0;row<rows;row+=2u,in+=OG_FULL_TILE_WORDS) {
        if (chroma) {
            for (u32 x=0;x<OG_FULL_TILE_WORDS;++x) {
                const u32 uv=in[x];
                line[2u*x]=(uv&0xffffu)|(uv<<16);
                line[2u*x+1u]=(uv>>16)|(uv&0xffff0000u);
            }
        } else {
            for (u32 x=0;x<OG_FULL_TILE_WORDS;++x) {
                const u32 y=in[x];
                const u32 low=(y&0xffu)|((y&0xff00u)<<8), high=((y>>16)&0xffu)|((y>>8)&0xff0000u);
                line[2u*x]=low|(low<<8);
                line[2u*x+1u]=high|(high<<8);
            }
        }
        CALL(0x10360facu,void,u32,const void *,u32)(dst+row*OG_FULL_W,line,OG_FULL_W);
        if (row+1u<rows)
            CALL(0x10360facu,void,u32,const void *,u32)(dst+(row+1u)*OG_FULL_W,line,OG_FULL_W);
    }
    for (u32 offset=0;offset<bytes;offset+=limit) {
        const u32 len=bytes-offset<limit ? bytes-offset : limit;
        CALL(0x1034f9edu,void,u32,u32)(dst+offset,len);
    }
}

static int og_full_body_desc(u32 desc)
{
    return known_ram(desc,0x34u) && HALF(desc+0x18u)==2u &&
        HALF(desc+0x1au)==OG_FULL_W && HALF(desc+0x1cu)==OG_FULL_W &&
        HALF(desc+0x1eu)==OG_FULL_W && HALF(desc+0x22u)==OG_FULL_W && HALF(desc+0x24u)==576u &&
        og_full_body_slot(WORD(desc+0x2cu),WORD(desc+0x30u));
}

static int og_standby_display_ready(u32 work)
{
    const u32 request=load(&og_standby_request);
    u32 expected=work;
    if (!request || WORD(work+8u)!=request ||
        !__atomic_compare_exchange_n(&og_standby_frame,&expected,0u,0,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED))
        return 0;

    const u32 body=WORD(work+0x9cu), capture=WORD(work+0x144u);
    if (!og_full_lcd() || WORD(work+0x10u) || !known_ram(capture,0x16c0u) || WORD(capture+0x16bcu) ||
        BYTE(capture+0x108u)==1u || !og_full_body_desc(body)) return 0;

    /* The native completion already owns the DMA-written LCD slot. */
    const u32 lcd=OG_STANDBY_LCD_DMA, reader=OG_STANDBY_READER_DMA;
    const u32 rows=HALF(lcd+0x34u), source_rows=HALF(reader+0x34u);

    return rows==OG_FULL_H && HALF(lcd+0x32u)==OG_FULL_W &&
        WORD(lcd)==OG_FULL_W && WORD(lcd+4u)==OG_FULL_W && WORD(lcd+0x14u)==OG_FULL_UV &&
        source_rows==OG_STANDBY_ISP_H && WORD(reader+0x14u)==OG_STANDBY_ISP_PITCH*OG_STANDBY_ISP_H;
}

static u32 og_full_submit(u32 route,u32 config,u32 rect,const u32 *surface,u32 owner,u32 secondary)
{
    typedef u32 (*submit_fn)(u32,u32,u32,const u32 *,u32,u32);
    const submit_fn native=(submit_fn)0x102692cbu;
    const int standby=load(&og_standby_ready) && og_standby_selected();
    if (route>1u || secondary || !og_full_lcd() || (!standby && !raw_capture_active()) ||
        (surface[3]&0xffffu)!=576u || !og_full_body_slot(surface[5],surface[6]))
        return native(route,config,rect,surface,owner,secondary);

    /* 0x10269544 passes rect+0x18 to the queue, which copies both words. */
    const u32 canvas[8]={0u,0u,0u,0u,0u,0u,0u,(OG_FULL_H<<16)|OG_FULL_W};
    u32 image[7];
    for (u32 i=0;i<7u;++i) image[i]=surface[i];
    image[2]=(OG_FULL_W<<16)|OG_FULL_ALLOC_H;
    image[3]=OG_FULL_H;
    image[4]=0;
    return native(route,config,(u32)canvas,image,owner,secondary);
}

static void og_full_frame_ready(u32 work,u32 request)
{
    if (!request || !load(&live_codec_active)) return;
    store(&og_full_request,request);
    store(&og_full_work,work);
}

static int og_full_display_ready(u32 work)
{
    if (og_standby_frame_work(work)) return og_standby_display_ready(work);
    const u32 request=load(&og_full_request);
    u32 expected=work;
    if (!__atomic_compare_exchange_n(&og_full_work,&expected,0u,0,__ATOMIC_ACQ_REL,__ATOMIC_RELAXED) ||
        WORD(work+8u)!=request || !raw_capture_active())
        return 0;

    const u32 body=WORD(work+0x9cu), capture=WORD(work+0x144u);

    if (!known_ram(body,0x34u) || !known_ram(capture,0xd4u) || WORD(work+0x10u) ||
        HALF(body+0x18u)!=2u || HALF(body+0x1au)!=OG_FULL_W || HALF(body+0x1cu)!=OG_FULL_W ||
        HALF(body+0x1eu)!=OG_FULL_W || HALF(body+0x22u)!=OG_FULL_W || HALF(body+0x24u)!=576u)
        return 0;

    if (!og_full_lcd()) return 0;

    const u32 y=WORD(body+0x2cu), uv=WORD(body+0x30u);

    if (!og_full_body_slot(y,uv)) return 0;
    if (load(&og_full_disabled)) return 0;
    if (__atomic_exchange_n(&og_full_showing,1u,__ATOMIC_ACQUIRE)) return 0;
    u32 front=load(&og_full_front);
    expected=OG_FULL_SCALED;
    const int updated=__atomic_compare_exchange_n(&og_full_job,&expected,OG_FULL_SHOWING,0,
                                                   __ATOMIC_ACQ_REL,__ATOMIC_RELAXED);
    if (updated) {
        /* The worker only writes the other tile, including while this one
         * is being displayed again between new preview samples. */
        front=front==1u ? 2u : 1u;
        store(&og_full_front,front);
        store(&og_full_job,OG_FULL_IDLE);
    }
    if (!front) {

        store(&og_full_showing,0u);
        return 0;
    }

    og_full_publish(y,og_full_tiles[front-1u].y,OG_FULL_H,0);
    og_full_publish(uv,og_full_tiles[front-1u].uv,OG_FULL_H/2u,1);
    __asm__ volatile("dsb sy" ::: "memory");

    store(&og_full_showing,0u);
    return 1;
}

static u32 og_full_display(u32 work,u32 result)
{
    const u32 address=og_full_display_ready(work) ? (u32)(og_full_code+2) : OG_FULL_FRAME;
    return CALL(address|1u,u32,u32,u32)(work,result);
}

static u32 og_full_direct_display(u32 work)
{
    const u32 address=og_full_display_ready(work) ? (u32)(og_full_direct_code+2) : OG_FULL_DIRECT;
    return CALL(address|1u,u32,u32)(work);
}

static int og_full_build(void)
{
    u8 *const code=og_full_code+2;
    if (copy_code(code,OG_FULL_FRAME,OG_FULL_FRAME_BYTES,0xe5acc702u) ||
        WORD(0x102699d0u)!=0xb1864890u) return 0;
    const u32 entry=(u32)code;
    WORD(entry+OG_FULL_FRAME_LITERAL)=WORD(0x102699d0u);
    u32 stub=entry+OG_FULL_FRAME_STUBS;
    for (u32 i=0;i<sizeof(og_full_calls)/sizeof(og_full_calls[0]);++i,stub+=8u)
        write_call(entry+og_full_calls[i][0],stub,og_full_calls[i][1]);
    write_call(entry+0xb8u,stub,(u32)og_full_submit);
    clean_code(og_full_code,sizeof(og_full_code));

    u8 *const direct=og_full_direct_code+2;
    if (copy_code(direct,OG_FULL_DIRECT,OG_FULL_DIRECT_BYTES,0xeab9dcd3u)) return 0;
    const u32 dispatch=(u32)direct;
    WORD(dispatch+OG_FULL_DIRECT_LITERALS)=WORD(0x10269e24u);
    WORD(dispatch+OG_FULL_DIRECT_LITERALS+4u)=WORD(0x10269e28u);
    stub=dispatch+OG_FULL_DIRECT_STUBS;
    for (u32 i=0;i<sizeof(og_full_direct_calls)/sizeof(og_full_direct_calls[0]);++i,stub+=8u)
        write_call(dispatch+og_full_direct_calls[i][0],stub,og_full_direct_calls[i][1]);
    write_call(dispatch+0x114u,stub,(u32)og_full_submit);
    /* Native early return uses the shared epilogue, with LR intact. */
    write_call(dispatch+0x3cu,stub+8u,0x1026955fu);
    HALF(dispatch+0x3eu)&=0xbfffu;
    clean_code(og_full_direct_code,sizeof(og_full_direct_code));
    sync_code();
    return 1;
}
