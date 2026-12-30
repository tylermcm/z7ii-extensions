/* SPDX-License-Identifier: MIT */
#ifndef Z72_SUBJECT_AF_INTERFRAME_H
#define Z72_SUBJECT_AF_INTERFRAME_H

/* The settings task advances the session on each change. Even an OFF/ON
 * between two jobs must invalidate the previous detection. */
static u32 afc_session;

int z72_subject_af_tracking_enabled(void) { return LOAD(afc_session)&1u; }

void z72_subject_af_tracking_set(u32 enabled)
{
    if (!!enabled!=z72_subject_af_tracking_enabled())
        __atomic_add_fetch(&afc_session,1u,__ATOMIC_RELEASE);
}

/* The association callback owns this history. The detector's source time
 * stays fixed when a patch is matched again on a later live-view frame. */
static struct {
    u32 epoch,source,id,center,frame,session;
} afc_previous;

struct afc_counts { u32 locked,repeated,yielded,advanced; };
static struct afc_counts afc_bird,afc_aircraft;

/* C 1.70: the 0x203 worker has joined the matching stages before association.
 * Validate the selected slot against Nikon's 128-entry track pool. ID 0 is valid. */
static u32 afc_selected(void)
{
    u32 base=WORD(0xb23f7f4cu),track=WORD(0xb23fb688u);
    if (!track || !base || track-base>=128u*0x22cu || (track-base)%0x22cu ||
        WORD(track)!=(track-base)/0x22cu || BYTE(track+0x50u)) return 0;
    unsigned state=BYTE(track+4u);
    return state==1 || state==2 ? track : 0;
}

static u32 afc_record(u32 track)
{
    u32 record=WORD(track+0x220u),offset=record-(track+0x54u);
    return offset<5u*0x48u && !(offset%0x48u) ? record : 0;
}

/* Nikon truncates on both conversions (0x10270950, 0x10270642).
 * Both axes use the width ratio. A stationary patch can return a different
 * pixel even when its position in the matching image never changed. */
static u32 afc_project(u32 coordinate,u32 width)
{
    u32 cell=coordinate*width/FACE_WIDTH;
    return z72_subject_af_div(cell*FACE_WIDTH,width);
}

static u32 afc_yield(u32 job,u32 epoch,u32 session,u32 source,const struct z72_subject_af_hit *hit,
                     const struct z72_subject_af_roi *roi,struct afc_counts *counts)
{
    u32 track=afc_selected();
    if (!track) {
        afc_previous.epoch=0;
        return 0;
    }
    STORE(counts->locked,LOAD(counts->locked)+1u);
    u32 id=WORD(track),x=(u32)hit->x*FACE_WIDTH>>16,y=(u32)hit->y*FACE_HEIGHT>>16;
    u32 center=x|(y<<16);
    /* 0x102ED174 retains the last associated detection at +0x1D8 even
     * through tracking-only frames. A previous subject can still own the
     * selected slot after switching detectors. Keep feeding the new one
     * until the selected track has actually accepted its candidate. */
    u32 anchor=afc_previous.center;
    int repeat=afc_previous.session==session && afc_previous.epoch==epoch && afc_previous.id==id &&
        afc_previous.source==source && !WORD(job+0x18cu) &&
        WORD(track+0x1d8u)==afc_previous.frame && WORD(track+0x1e8u)==anchor;
    afc_previous=(__typeof__(afc_previous)){epoch,source,id,center,afc_previous.frame,session};
    if (!repeat) return 0;
    STORE(counts->repeated,LOAD(counts->repeated)+1u);

    /* Use the same primary match as 0x102721DA. Never suppress a candidate
     * for a fallback packet, another ID, or an out-of-area match. */
    u32 p=job+0x70cu,n=WORD(job+0x708u);
    if (!(BYTE(job+0x1cu)&0x10u) || n<2 || n>8 || (n&1u) || WORD(p)!=id || BYTE(p+4u)!=1 ||
        WORD(p+8u)!=5 || WORD(p+0xcu)!=1 || !HALF(p+0x18u) || !HALF(p+0x1au)) return 0;
    u32 mx=HALF(p+0x14u),my=HALF(p+0x16u);
    if ((mx==x && my==y) || !z72_subject_af_contains(roi,mx,my)) return 0;
    u32 width=HALF(job+0x102u);
    if (!width || (mx==afc_project(x,width) && my==afc_project(y,width))) return 0;

    /* Reject large jumps before Nikon's own distance filter at 0x102EC85C.
     * The current record must belong to this track's five-slot history. */
    u32 record=afc_record(track);
    if (!record ||
        subject_patch_abs((int)mx-HALF(record+0x10u))*2>HALF(record+0x14u) ||
        subject_patch_abs((int)my-HALF(record+0x12u))*2>HALF(record+0x14u)) return 0;
    if (center!=anchor) {
        /* The extension can move a patch from the same detector frame.
         * Limit overshoot only when Nikon also moved, in the same direction,
         * and its match stays within a quarter box of the patch. */
        int ax=anchor&65535u,ay=anchor>>16;
        int dx=(int)x-ax,dy=(int)y-ay;
        int nx=(int)mx-ax,ny=(int)my-ay;
        if ((mx==afc_project(ax,width) && my==afc_project(ay,width)) ||
            dx*nx+dy*ny<=0 || nx*nx+ny*ny>=dx*dx+dy*dy ||
            subject_patch_abs((int)mx-(int)x)*4>HALF(record+0x14u) ||
            subject_patch_abs((int)my-(int)y)*4>HALF(record+0x16u)) return 0;
        /* A skipped candidate does not advance the last accepted detection. */
        afc_previous.center=anchor;
    }
    STORE(counts->yielded,LOAD(counts->yielded)+1u);
    return track;
}

#endif
