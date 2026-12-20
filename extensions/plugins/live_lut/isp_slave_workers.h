/* SPDX-License-Identifier: MIT */
#ifndef Z72_ISP_SLAVE_WORKERS_H
#define Z72_ISP_SLAVE_WORKERS_H

/* C 1.70 queue workers. Preserve the message address through native completion.
 * Rebase the literal loads and calls in a private copy, redirecting only the
 * synchronous ISP publisher calls for the 0x42190801 frame request. */
enum { WORKER_BYTES=384u, ISP_NATIVE=0x100b2c9bu, ISP_STILL_INPUT=0xc16be7f4u };
static const u32 worker_slot[]={0xc148672cu,0xc1486880u};
static _Alignas(64) unsigned char worker_code[2][WORKER_BYTES];

static u32 hash(u32 address,u32 bytes)
{
    const volatile unsigned char *source=(const void *)address;
    u32 result=2166136261u;
    for (u32 i=0;i<bytes;++i) result=(result^source[i])*16777619u;
    return result;
}

static int prepare_workers(u32 publisher)
{
    static const struct { unsigned short offset,kind; u32 address; } calls[][11]={
        {
            {0x02e,1,0x100b29c1u},{0x038,0,0x100b3b4du},{0x046,0,0x100b33c3u},
            {0x052,0,0},{0x068,0,0},{0x07a,0,0},{0x08c,2,0x100b31f7u},
            {0x0ae,0,0x100b3b4du},{0x0b6,0,0x100b33c3u},{0x0c2,0,ISP_NATIVE},{0x0d2,0,ISP_NATIVE}
        },{
            {0x02c,0,0x100b29c1u},{0x034,0,0x100b3b33u},{0x040,0,0},
            {0x054,0,0x100b31f7u},{0x05a,0,0x100b3b33u},{0x062,0,0x100b3b33u},
            {0x072,0,0x1006a95du},{0x07c,0,0x1006a965u},{0x094,0,ISP_NATIVE}
        }
    };
    static const struct { unsigned short offset,reg; u32 value; } literals[][8]={
        {
            {0x004,5,0xc10079dcu},{0x008,7,0x42190806u},{0x00a,2,0xbde6f7ffu},
            {0x08e,2,0xc10079dcu},{0x09c,8,0x42190806u},{0x0ee,0,0x42190806u}
        },{
            {0x004,7,0x42190806u},{0x008,1,0xbde6f7ffu},{0x012,5,0xc10079dcu},
            {0x06e,0,0xc148685cu},{0x076,0,0xc148685cu},{0x082,2,0xc10079dcu},
            {0x0a0,0,0x42190806u},{0x0ae,0,0x42190806u}
        }
    };
    static const struct { u32 native,bytes,fingerprint,branches,loads; } workers[]={
        {0x100b3405u,252u,0x4bb5b5a0u,11u,6u},{0x100b32f9u,186u,0x1d89ba7eu,9u,8u}
    };
    if (hash(ISP_NATIVE&~1u,1372u)!=0xcb1214eeu || WORD(0x100b35e0u)!=0xc10079dcu ||
        WORD(0x100b35e8u)!=0xc148685cu || WORD(0x100b35f4u)!=0x42190806u ||
        WORD(0x100b35f8u)!=0xbde6f7ffu || WORD(0x1012ce2cu)!=ISP_STILL_INPUT ||
        WORD(0x10128430u)!=0xc16a46d8u) return 0;
    for (u32 bank=0;bank<2u;++bank) {
        u32 entry=workers[bank].native;
        if (WORD(worker_slot[bank])!=entry ||
            hash(entry&~1u,workers[bank].bytes)!=workers[bank].fingerprint) return 0;
    }
    for (u32 bank=0;bank<2u;++bank) {
        unsigned char *code=worker_code[bank];
        unsigned short *thumb=(void *)code;
        u32 bytes=workers[bank].bytes;
        z72_style_copy(code,(const void *)(workers[bank].native&~1u),bytes);
        u32 cursor=(bytes+3u)&~3u;
        for (u32 i=0;i<workers[bank].branches;++i) {
            u32 offset=calls[bank][i].offset,kind=calls[bank][i].kind;
            u32 displacement=(cursor-offset-4u)/2u;
            if (kind==2u) thumb[offset/2u]=(unsigned short)(0xe000u|displacement);
            else {
                thumb[offset/2u]=0xf000u;
                thumb[offset/2u+1u]=(unsigned short)((kind ? 0xb800u : 0xf800u)|displacement);
            }
            WORD(code+cursor)=0xf000f8dfu;
            u32 address=calls[bank][i].address;
            WORD(code+cursor+4u)=address ? address : publisher;
            cursor+=8u;
        }
        for (u32 i=0;i<workers[bank].loads;++i) {
            u32 offset=literals[bank][i].offset,reg=literals[bank][i].reg;
            u32 displacement=cursor-((offset+4u)&~3u);
            WORD(code+cursor)=literals[bank][i].value;
            if (reg==8u) {
                thumb[offset/2u]=0xf8dfu;
                thumb[offset/2u+1u]=(unsigned short)((reg<<12)|displacement);
            } else thumb[offset/2u]=(unsigned short)(0x4800u|(reg<<8)|(displacement/4u));
            cursor+=4u;
        }
        z72_slave_peer_clean(code,cursor);
    }
    u32 zero=0;
    __asm__ volatile("mcr p15,0,%0,c7,c1,0\n dsb sy\n isb sy" :: "r"(zero) : "memory");
    return 1;
}

#endif
