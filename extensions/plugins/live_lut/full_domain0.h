/* SPDX-License-Identifier: MIT */
#ifndef Z72_FULL_DOMAIN0_H
#define Z72_FULL_DOMAIN0_H

#include "movie_raw_source.h"

enum { LUT_DMA_LOCK=0xb1809648u, LUT_DMA_DONE=0x42192c04u, LUT_DMA_ERROR=0x42192c14u };
enum { LUT_DMA_CPU, LUT_DMA_COPIED, LUT_DMA_UNCONFIRMED };

static u32 lut_dma_event,lut_dma_terminal,lut_dma_quarantined;
static u32 lut_dma_desc[17];

static void lut_dma_complete(u32 code,u32 context)
{
    (void)context;
    __atomic_store_n(&lut_dma_terminal,code,__ATOMIC_RELEASE);
    FN(0x103610cdu,void,u32 *,u32)(&lut_dma_event,1u);
}

static struct {
    u32 links[3];
    void (*callback)(u32,u32);
    u32 opcode,*descriptor,context;
} lut_dma_job={{0},lut_dma_complete,0x42192c44u,lut_dma_desc,0};

static int lut_dma_drained(void)
{
    /* After a timeout the descriptor is retired for this boot. Only a
     * terminal callback can return the payload buffers to CPU ownership. */
    if(!lut_dma_quarantined) return 1;
    u32 code=__atomic_load_n(&lut_dma_terminal,__ATOMIC_ACQUIRE);
    return code==LUT_DMA_DONE || code==LUT_DMA_ERROR;
}

static int lut_dma_idle(void)
{
    return !z72_photo_powering_off() && cloud_photo_mode() && z72_photo_capture_idle() &&
           !D64_BYTE(RAW_MOVIE_PHASE) && !D64_BYTE(RAW_ENCODER_PHASE) &&
           !D64_WORD(0xb2379800u) && !FN(0x1022cfa7u,u32,u32)(0x58u) &&
           !FN(0x1022cfa7u,u32,u32)(0x59u);
}

static int lut_domain0_copy(unsigned char *dst,const unsigned char *src)
{
    if(lut_dma_quarantined || (((u32)dst|(u32)src)&255u) ||
       !z72_raw_identity_span((u32)src,RAW_CHUNK) ||
       !D64_WORD(0xb1809638u) || (int)D64_WORD(LUT_DMA_LOCK)<=0 ||
       (int)D64_WORD(0xb1d52d54u)<=0 || !lut_dma_idle()) return LUT_DMA_CPU;
    u32 address=(u32)dst-Z72_SLAVE_ALIAS+Z72_SLAVE_RAM;
    /* Use the existing mapping without programming a PCIe window. */
    if(FN(0x103880e5u,u32,u32,u32,u32)(0,address,RAW_CHUNK)!=(u32)dst)
        return LUT_DMA_CPU;
    if(!lut_dma_event) FN(0x10361083u,void,u32 *)(&lut_dma_event);
    if((int)lut_dma_event<=0) return LUT_DMA_CPU;
    full_tile_sync((unsigned char *)src,RAW_CHUNK,1);
    if(!FN(0x10360f2fu,int,u32,u32)(LUT_DMA_LOCK,0)) return LUT_DMA_CPU;
    int result=LUT_DMA_CPU;
    if(lut_dma_idle()) {
        for(u32 i=0;i<17;++i) lut_dma_desc[i]=0;
        lut_dma_desc[0]=0x04040000u;
        lut_dma_desc[4]=RAW_CHUNK;
        lut_dma_desc[8]=(u32)src;
        lut_dma_desc[10]=(u32)dst;
        __atomic_store_n(&lut_dma_terminal,0,__ATOMIC_RELEASE);
        FN(0x103610d3u,void,u32 *,u32)(&lut_dma_event,1u);
        FN(0x103b57bdu,void,void *)(&lut_dma_job);
        u32 fired=0;
        int woke=FN(0x10361117u,int,u32 *,u32,u32 *,u32)(&lut_dma_event,1u,&fired,3000u);
        u32 code=__atomic_load_n(&lut_dma_terminal,__ATOMIC_ACQUIRE);
        if(!woke || !(fired&1u) || (code!=LUT_DMA_DONE && code!=LUT_DMA_ERROR)) {
            lut_dma_quarantined=1;
            result=LUT_DMA_UNCONFIRMED;
        } else if(code==LUT_DMA_DONE) result=LUT_DMA_COPIED;
    }
    FN(0x10360f13u,void,u32)(LUT_DMA_LOCK);
    return result;
}
#endif
