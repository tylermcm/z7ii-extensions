/* SPDX-License-Identifier: MIT */

enum {
    OG_ISP_CAPTURE_CALLBACK=0x102637c3u, OG_ISP_OUTPUT_NOTICE=0x42190805u,
    OG_ISP_OUTPUT_REASON=0x1000u, OG_ISP_WRITER_READBACK=0x203804ccu
};

static u32 og_isp_ring_armed;
static u32 og_isp_written[RAW_SLOT_COUNT],og_isp_copy_conflicts;
static u32 og_isp_slot_started[RAW_SLOT_COUNT],og_isp_writer_slot,og_isp_ordered_writes;

static u32 og_isp_ring_slot(u32 address)
{
    for (u32 i=0;i<RAW_SLOT_COUNT;++i)
        if (address==MIPU_RING_BASE+i*MIPU_RING_STRIDE) return i;
    return RAW_SLOT_COUNT;
}

static int og_isp_ring_active(void)
{
    return load(&og_isp_ring_armed) && load(&mipu_active) && mipu_slot_count==RAW_SLOT_COUNT;
}

static int og_isp_copy_conflict(u32 slot,u32 generation,u32 source)
{
    if (slot==RAW_SLOT_COUNT) return 0;
    if (WORD(OG_ISP_WRITER_READBACK)!=source && load(&og_isp_written[slot])==generation) return 0;
    __atomic_fetch_add(&og_isp_copy_conflicts,1u,__ATOMIC_RELAXED);
    return 1;
}

static void og_isp_ring_reset(void)
{
    store(&og_isp_ring_armed,0u);
    store(&og_isp_copy_conflicts,0u);
    for (u32 i=0;i<RAW_SLOT_COUNT;++i) {
        store(&og_isp_written[i],0u);
        store(&og_isp_slot_started[i],0u);
    }
    store(&og_isp_writer_slot,RAW_SLOT_COUNT);
    store(&og_isp_ordered_writes,0u);
}

static void og_isp_capture_notice(u32 event,u32 reason)
{
    if (event==OG_ISP_OUTPUT_NOTICE && (reason&OG_ISP_OUTPUT_REASON)) {
        if (og_isp_ring_active()) {
            const u32 slot=og_isp_ring_slot(WORD(OG_ISP_WRITER_READBACK));
            if (slot<RAW_SLOT_COUNT) {
                const u32 previous=load(&og_isp_writer_slot);
                if (previous!=slot) {
                    const u32 now=clock_us(), period=og_active_rate()->period;
                    u32 ordered=0u;
                    if (previous<RAW_SLOT_COUNT && slot==(previous+1u)%RAW_SLOT_COUNT) {
                        const u32 elapsed=now-load(&og_isp_slot_started[previous]);
                        if (elapsed>=period-1500u && elapsed<=period+1500u) ordered=load(&og_isp_ordered_writes)+1u;
                    }
                    store(&og_isp_slot_started[slot],now);
                    store(&og_isp_writer_slot,slot);
                    store(&og_isp_ordered_writes,ordered);
                }
                __atomic_fetch_add(&og_isp_written[slot],1u,__ATOMIC_RELEASE);
            }
        }
    }
    CALL(OG_ISP_CAPTURE_CALLBACK,void,u32,u32)(event,reason);
}

static u32 og_isp_ring_callback(u32 callback)
{
    if (callback!=OG_ISP_CAPTURE_CALLBACK || !og_high_rate(load(&og_active_choice))) return callback;
    store(&og_isp_ring_armed,1u);
    return (u32)og_isp_capture_notice;
}

static void og_isp_ring_collect(struct z72_diagnostic_log *log)
{
    z72_diagnostics_u32(log,"isp_ring_copy_conflicts",load(&og_isp_copy_conflicts));
}
