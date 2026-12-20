/* SPDX-License-Identifier: MIT */

enum {
    OG_RASTER_UV_QUEUE=0xb1d53284u, OG_RASTER_UV_LOCK=RASTER_MODE+0x14u,
    OG_RASTER_Y_BITS=3u, OG_RASTER_UV_BITS=12u,
    OG_RASTER_UV_SUCCESS=0x42190c01u, OG_RASTER_UV_FAILURE=0x42190c08u
};

static __typeof__(raster) og_raster_uv;
/* Accessed under og_record_busy. Only terminal notifications retire a plane. */
static u32 og_raster_pair_pending;

static void og_raster_uv_complete(u32 code,u32 context)
{
    (void)context;
    if (code==OG_RASTER_UV_SUCCESS || code==OG_RASTER_UV_FAILURE) {
        CALL(0x103610cdu,void,u32 *,u32)(&raster_event,code==OG_RASTER_UV_SUCCESS ? 4u : 8u);
    }
}

static __typeof__(raster_message) og_raster_uv_message={
    {0},og_raster_uv_complete,0x42190c01u,&og_raster_uv,0
};

static u32 og_raster_pair_collect(u32 deadline)
{
    u32 received=0u;
    while (og_raster_pair_pending) {
        u32 events=0u;
        const int remaining=deadline ? (int)(deadline-clock_us()) : 0;
        const u32 timeout=remaining>0 ? (u32)remaining/1000u : 0u;
        if (!CALL(0x10361117u,int,u32 *,u32,u32 *,u32)(&raster_event,og_raster_pair_pending,&events,timeout))
            break;
        events&=og_raster_pair_pending;
        if (!events) break;
        received|=events;
        if (events&OG_RASTER_Y_BITS) og_raster_pair_pending&=~OG_RASTER_Y_BITS;
        if (events&OG_RASTER_UV_BITS) og_raster_pair_pending&=~OG_RASTER_UV_BITS;
    }
    return received;
}

static int og_raster_uv_acquire(void)
{
    /* The OEM wrappers 0x1038a094 and 0x10389f98 guard separate Raster queues.
     * The UV queue dispatches opcode 0x42190c01 to 0x1038a442. */
    return (int)WORD(OG_RASTER_UV_QUEUE+0x20u)>0 && WORD(RASTER_MODE+8u) &&
        (int)WORD(OG_RASTER_UV_LOCK)>0 &&
        CALL(0x10360f2fu,int,u32,u32)(OG_RASTER_UV_LOCK,0u);
}

static u32 og_raster_grace_deadline(u32 source,u32 deadline)
{
    const u32 slot=og_isp_ring_slot(source);
    if (slot>=RAW_SLOT_COUNT || load(&og_isp_ordered_writes)<RAW_SLOT_COUNT) return 0u;
    const u32 started=load(&og_isp_slot_started[slot]);
    if (!started) return 0u;
    /* The recorder arrives after the ISP has moved on. Bound the extra
     * wait by the start of the next pass through this source slot. */
    const u32 safe=started+RAW_SLOT_COUNT*og_active_rate()->period-3000u;
    const int extra=(int)(safe-deadline);
    if (extra<1000) return 0u;
    return deadline+((u32)extra<14000u ? (u32)extra : 14000u);
}

static u32 og_raster_secondary_plane(u32 source,u32 dest,u32 rows,u32 deadline)
{
    og_record_raster_rect(&og_raster_uv,source,dest,rows,mipu_record_pitch(),NATIVE_2K_PITCH,MIPU_WIDTH);
    /* These bits identify the secondary queue's terminal event, for either plane. */
    og_raster_pair_pending=OG_RASTER_UV_BITS;
    CALL(0x103610d3u,void,u32 *,u32)(&raster_event,OG_RASTER_UV_BITS);
    CALL(0x10389f75u,void,void *)(&og_raster_uv_message);
    const u32 events=og_raster_pair_collect(deadline);
    if (og_raster_pair_pending) return 0u;
    return events==4u ? 1u : 2u;
}

static u32 og_raster_secondary_copy(u32 source,u32 dest,u32 bank,u32 generation,u32 deadline)
{
    /* The file writer can hold the primary queue for more than one frame.
     * Require a known reuse deadline before queuing on the other engine. */
    const u32 safe=deadline && bank<RAW_SLOT_COUNT ? og_raster_grace_deadline(source,deadline) : 0u;
    if (!safe) return 2u;
    if (!og_raster_uv_acquire()) return 2u;

    u32 result=2u;
    if (raw_capture_active() && !og_isp_copy_conflict(bank,generation,source) && (int)(safe-clock_us())>=12000) {
        result=og_raster_secondary_plane(source,dest,MIPU_HEIGHT,safe);
    }
    if (result==1u) {
        if (raw_capture_active() && !og_isp_copy_conflict(bank,generation,source) && (int)(safe-clock_us())>=5000) {
            result=og_raster_secondary_plane(source+mipu_record_uv(),dest+NATIVE_2K_UV,MIPU_HEIGHT/2u,safe);
            if (result==1u && og_isp_copy_conflict(bank,generation,source)) result=2u;
        } else result=2u;
    }
    CALL(0x10360f13u,void,u32)(OG_RASTER_UV_LOCK);
    return result;
}

static u32 og_raster_pair_copy(u32 source,u32 dest,u32 deadline)
{
    const u32 grace=og_raster_grace_deadline(source,deadline);
    const u32 pitch=mipu_record_pitch();
    og_record_raster_rect(&raster,source,dest,MIPU_HEIGHT,pitch,NATIVE_2K_PITCH,MIPU_WIDTH);
    og_record_raster_rect(&og_raster_uv,source+mipu_record_uv(),dest+NATIVE_2K_UV,
                          MIPU_HEIGHT/2u,pitch,NATIVE_2K_PITCH,MIPU_WIDTH);
    og_raster_pair_pending=OG_RASTER_Y_BITS|OG_RASTER_UV_BITS;
    CALL(0x103610d3u,void,u32 *,u32)(&raster_event,og_raster_pair_pending);
    CALL(0x10389f7du,void,void *)(&raster_message);
    CALL(0x10389f75u,void,void *)(&og_raster_uv_message);
    u32 events=og_raster_pair_collect(deadline);
    if (og_raster_pair_pending && grace && (int)(grace-clock_us())>=1000 &&
        raw_capture_active() && WORD(OG_ISP_WRITER_READBACK)!=source) {
        events|=og_raster_pair_collect(grace);
    }
    if (og_raster_pair_pending) return 0u;
    return events==5u ? 1u : 2u;
}
