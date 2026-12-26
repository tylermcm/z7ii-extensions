/* SPDX-License-Identifier: MIT */
#include "../../sdk/core/code_copy.h"
#include "jpeg_crop.h"
#ifdef Z72_DATE_STAMP
#include "../date_stamp/stamp.h"
#include "preview_crop.h"
#endif

enum {
    JPEG_ACTION=0x1012daccu, JPEG_ACTION_BYTES=0x154u,
    JPEG_ACTION_HASH=0xfefd9e23u, JPEG_ENCODER=0x1011600fu,
    QUANT_TABLE_WORD=0x1012df4cu, QUANT_TABLE=0xc16c3da0u,
    QUANT_LOAD=0x86u, FINISH_BRANCH=0x152u
};

static z72_u32 encode_cropped(z72_u32 request,z72_u32 owner,z72_u32 area)
{
#ifdef Z72_DATE_STAMP
    struct stamp_jpeg stamp;
    stamp.encoder=JPEG_ENCODER;
    stamp.owner=owner;
    if (z72_stamp_slave_snapshot(&stamp.style))
        return z72_xpan_crop_jpeg(request,z72_stamp_encode,&stamp,0xc1000000u,0xc8200000u,area);
#endif
    (void)owner;
    return z72_xpan_crop_jpeg(request,z72_native_jpeg_encode,(void *)JPEG_ENCODER,0xc1000000u,0xc8200000u,area);
}

static __attribute__((used)) z72_u32 encode_image(z72_u32 request,z72_u32 owner)
{
    const z72_u32 area=z72_xpan_slave_crop_area();
#ifdef Z72_DATE_STAMP
    /* The previews of the photo need the size of this JPEG. */
    struct z72_photo_step *step=z72_xpan_jpeg_begin(request,owner,area);
    const z72_u32 result=encode_cropped(request,owner,area);
    z72_xpan_jpeg_end(step,request,area);
    return result;
#else
    return encode_cropped(request,owner,area);
#endif
}

static __attribute__((naked)) void encode_image_entry(void)
{
    __asm__ volatile("mov r1,r4\n b encode_image");
}

static const struct {
    unsigned short offset;
    z72_u32 target;
} calls[]={
    {0x00cu,0x100f988du},
    {0x014u,0x100f988du},
    {0x01cu,0x100f988du},
    {0x030u,0x10135ac1u},
    {0x04cu,0x1012b065u},
    {0x054u,0x1012b7d5u},
    {0x090u,0x101675b8u},
    {0x0a0u,0x1012d981u},
    {0x0a6u,(z72_u32)encode_image_entry},
    {0x146u,0x100cbb09u}
};

enum { CALL_COUNT=sizeof(calls)/sizeof(*calls), STUB_BYTES=8u };
static _Alignas(32) unsigned char shadow[JPEG_ACTION_BYTES+(CALL_COUNT+1u)*STUB_BYTES+4u];
static z72_u32 ready,synced_cores;

int z72_xpan_slave_prepare(void)
{
    if (*(const volatile z72_u32 *)QUANT_TABLE_WORD!=QUANT_TABLE ||
        copy_code(shadow,JPEG_ACTION,JPEG_ACTION_BYTES,JPEG_ACTION_HASH)) return 0;

    const z72_u32 start=(z72_u32)shadow;
    /* Keep the native local branches. Only the exits and literal references
     * need relocation. The codec wrapper affects this full JPEG action. */
    for (z72_u32 i=0;i<CALL_COUNT;++i)
        write_call(start+calls[i].offset,start+JPEG_ACTION_BYTES+i*STUB_BYTES,calls[i].target);

    const z72_u32 finish=start+JPEG_ACTION_BYTES+CALL_COUNT*STUB_BYTES;
    write_stub(finish,0x1012d441u);
    const z72_u32 branch=start+FINISH_BRANCH;
    *(volatile unsigned short *)branch=(unsigned short)(0xe000u|((finish-branch-4u)>>1));
    const z72_u32 literal=finish+STUB_BYTES;
    *(volatile z72_u32 *)literal=QUANT_TABLE;
    const z72_u32 load=start+QUANT_LOAD;
    *(volatile unsigned short *)load=(unsigned short)(0x4800u|((literal-((load+4u)&~3u))>>2));

    clean_code(shadow,sizeof(shadow));
    __asm__ volatile("dsb sy" ::: "memory");
    __atomic_store_n(&ready,1,__ATOMIC_RELEASE);
    return 1;
}

z72_u32 z72_xpan_slave_encode(z72_u32 request,z72_u32 a,z72_u32 b,z72_u32 c)
{
    z72_u32 entry=JPEG_ACTION|1u;
    if (__atomic_load_n(&ready,__ATOMIC_ACQUIRE)) {
        z72_u32 core;
        __asm__ volatile("mrc p15,0,%0,c0,c0,5" : "=r"(core));
        const z72_u32 bit=1u<<(core&31u);
        if (!(__atomic_load_n(&synced_cores,__ATOMIC_ACQUIRE)&bit)) {
            sync_code();
            __atomic_fetch_or(&synced_cores,bit,__ATOMIC_RELEASE);
        }
        entry=(z72_u32)shadow|1u;
    }
    return ((z72_u32 (*)(z72_u32,z72_u32,z72_u32,z72_u32))entry)(request,a,b,c);
}
