/* SPDX-License-Identifier: MIT */
#ifndef Z72_JPEG_DMA_H
#define Z72_JPEG_DMA_H

/* Slave C 1.70: 0x100655e8 leases a channel under the pool lock;
 * 0x1006556e programs it, 0x10065508 normally starts and waits together.
 * Split start from wait, preserving the stock completion event and owner. */
enum { JPEG_EVENT=0xc1007874u, JPEG_LOCK=JPEG_EVENT+4, JPEG_POOL=JPEG_EVENT+8,
       JPEG_DRIVER=0xc1005c48u, DMA_CHANNELS=4 };
struct jpeg_channel {
    u32 driver;
    unsigned char mode,owner,reserved[2],status,pad[3];
    u32 count,mask;
};
_Static_assert(sizeof(struct jpeg_channel)==20,"C 1.70 DMA descriptor");

static volatile struct jpeg_channel *dma_channel(u32 i)
{
    return (volatile struct jpeg_channel *)JPEG_POOL+i;
}

static int dma_acquire(u32 channels[2],int limit)
{
    if((int)WORD(JPEG_EVENT)<=0 || (int)WORD(JPEG_LOCK)<=0 ||
       !CALL(0x100f972bu,int,u32,u32)(JPEG_LOCK,0)) return 0;
    int count=0;
    for(u32 i=0;i<DMA_CHANNELS && count<limit;++i) {
        volatile struct jpeg_channel *ch=dma_channel(i);
        if(ch->owner || ch->driver!=JPEG_DRIVER+36*i || ch->mask!=(1u<<i)) continue;
        ch->owner=1;
        channels[count++]=i;
    }
    CALL(0x100f970fu,void,u32)(JPEG_LOCK);
    return count;
}

static void dma_start(u32 index,u32 dst,u32 src,u32 bytes)
{
    volatile struct jpeg_channel *ch=dma_channel(index);
    u32 cfg[8];
    cfg[7]=0;
    CALL(0x100655b9u,void,u32 *)(cfg);
    cfg[0]=bytes-1;
    cfg[1]=src;
    cfg[2]=dst;
    ch->mode=1;
    CALL(0x10067075u,void,u32,u32 *,u32)(ch->driver,cfg,0x10065429u);
    CALL(0x100f978du,void,u32,u32)(JPEG_EVENT,ch->mask);
    __asm__ volatile("dsb sy" ::: "memory");
    CALL(0x10067125u,void,u32,u32)(ch->driver,1);
}

/* Never return ownership of a surface or retry a copy while DMA is in flight. */
static int dma_finish(u32 index)
{
    volatile struct jpeg_channel *ch=dma_channel(index);
    u32 flags=0;
    do {
        CALL(0x100f9795u,int,u32,u32,u32 *)(JPEG_EVENT,ch->mask,&flags);
    } while(!(flags&ch->mask));
    __asm__ volatile("dsb sy" ::: "memory");
    int ok=ch->status==8;
    CALL(0x1006581du,void,u32)(index);
    return ok;
}

static int dma_identity(u32 address,u32 bytes)
{
    if((address|bytes)&63u || !bytes || address>0xffffffffu-bytes) return 0;
    for(u32 page=address>>20;page<=((address+bytes-1)>>20);++page) {
        u32 entry=WORD(STILL_TABLE+page*4u)^(page<<20);
        if(entry!=0x14422u && entry!=0x14426u) return 0;
    }
    return CALL(0x10065a7bu,u32,u32)(address)==address &&
           CALL(0x10065a7bu,u32,u32)(address+bytes-1)==address+bytes-1;
}

static int dma_disabled;
static int dma_ready;
static _Alignas(64) unsigned char test_src[512],test_dst[512];

static int dma_check(void)
{
    if(dma_disabled) return 0;
    if(dma_ready) return 1;
    if(WORD(0x10065428u)!=0x18834ad2u || WORD(0x10067074u)!=0x6102b5f0u ||
       WORD(0x10067124u)!=0x69806840u || WORD(0x1006581cu)!=0x4604b510u ||
       !dma_identity((u32)test_src,512) || !dma_identity((u32)test_dst,512)) {
        dma_disabled=1;
        return 0;
    }
    u32 channels[2];
    int count=dma_acquire(channels,2);
    if(!count) return 0;
    for(u32 i=0;i<512;++i) {
        test_src[i]=(unsigned char)(i*37u+(i>>8));
        test_dst[i]=(unsigned char)~test_src[i];
    }
    z72_slave_peer_clean(test_src,512);
    z72_slave_peer_invalidate(test_dst,512);
    u32 bytes=count==2 ? 256 : 512;
    for(int i=0;i<count;++i)
        dma_start(channels[i],(u32)test_dst+i*bytes,(u32)test_src+i*bytes,bytes);
    int ok=1;
    for(int i=0;i<count;++i) {
        u32 index=channels[i],flags=0;
        volatile struct jpeg_channel *ch=dma_channel(index);
        if(!CALL(0x100f97d1u,int,u32,u32,u32 *,u32)(JPEG_EVENT,ch->mask,&flags,100) ||
           !(flags&ch->mask)) {
            /* The private test buffers remain reserved until power off.
             * Leave a pending channel owned rather than racing its IRQ. */
            ok=0;
            continue;
        }
        ok&=ch->status==8;
        CALL(0x1006581du,void,u32)(index);
    }
    if(!ok) {
        dma_disabled=1;
        return 0;
    }
    z72_slave_peer_invalidate(test_dst,512);
    for(u32 i=0;i<512;++i) if(test_src[i]!=test_dst[i]) ok=0;
    dma_disabled=!ok;
    dma_ready=ok;
    return ok;
}

#endif
