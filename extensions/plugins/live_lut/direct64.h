/* SPDX-License-Identifier: MIT */
#ifndef Z72_LUT_DIRECT64_H
#define Z72_LUT_DIRECT64_H

/* One local owner on each E6. Readers pin the alias for one row only.
 * Never retain a camera image pool address after giving its lease back. */
#ifdef Z72_SUBJECT_AF_SLAVE
enum { D64_POOL=0xc14c01c8u, D64_L1=0xc18e4000u, D64_TAKE=0x100b68f7u,
       D64_GIVE=0x100b696du, D64_FIT=0x100b6a21u, D64_SLEEP=0x10036009u,
       D64_LOW=0xc1000000u,D64_HIGH=0xc8200000u };
#else
enum { D64_POOL=0xb1d97e3cu, D64_L1=0xb2b74000u, D64_TAKE=0x10298bebu,
       D64_GIVE=0x10298c61u, D64_FIT=0x10298d15u, D64_SLEEP=0x103dc539u,
       D64_LOW=0xb1800000u,D64_HIGH=0xb5f00000u };
#endif
enum { D64_VA=0x1a000000u,D64_SECTIONS=64,D64_WORK=0x056ac000u };
#define D64_WORD(a) (*(volatile uint32_t *)(a))
#define D64_BYTE(a) (*(volatile unsigned char *)(a))
static struct {
    uint32_t lease,physical,mapped,old[D64_SECTIONS];
} loan;
static uint32_t direct_state;

static int direct_ram(uint32_t a)
{
    return !(a&3u) && a>=D64_LOW && a<=D64_HIGH-12u;
}

static int direct_context(void)
{
    uint32_t ttbr,ctl;
    __asm__ volatile("mrc p15,0,%0,c2,c0,0\n mrc p15,0,%1,c2,c0,2"
                     : "=&r"(ttbr),"=&r"(ctl));
    return !(ctl&0x80000007u) && (ttbr&0xffffc000u)==D64_L1;
}

static volatile uint32_t *direct_slot(unsigned i)
{
    return (volatile uint32_t *)(D64_L1+4*((D64_VA>>20)+i));
}

static void direct_sync(unsigned n)
{
    if(!n) return;
    z72_slave_peer_clean(direct_slot(0),n*4);
    for(unsigned i=0;i<n;++i) {
        unsigned va=D64_VA+(i<<20);
        __asm__ volatile("mcr p15,0,%0,c8,c3,3" :: "r"(va) : "memory");
    }
    __asm__ volatile("dsb sy\n isb" ::: "memory");
}

static uint32_t direct_translation(uint32_t va)
{
    uint32_t saved,result;
    __asm__ volatile("mrs %0,cpsr\n cpsid i\n"
                     "mcr p15,0,%2,c7,c8,1\n isb\n mrc p15,0,%1,c7,c4,0\n"
                     "tst %0,#128\n bne 1f\n cpsie i\n1:"
                     : "=&r"(saved),"=&r"(result) : "r"(va) : "cc","memory");
    return result;
}


/* Check the lease and every section again before a subsequent shot. */
static int direct_valid(void)
{
    if(!loan.lease || direct_state!=9 || loan.mapped!=D64_SECTIONS ||
       !direct_context() || D64_WORD(D64_POOL+0x2f6c)) return 0;
    uint32_t node=D64_WORD(loan.lease+4);
    if(!direct_ram(node) || D64_WORD(node+8)!=loan.lease) return 0;
    uint32_t base=D64_WORD(node),size=D64_WORD(node+4);
    if(!base || size<DIRECT_BYTES || base>loan.physical ||
       loan.physical-base>size-DIRECT_BYTES) return 0;
    for(unsigned i=0;i<D64_SECTIONS;++i) {
        uint32_t pa=loan.physical+(i<<20);
        if(*direct_slot(i)!=(pa|0x14426u) ||
           D64_WORD(D64_L1+4*(pa>>20))!=(pa|0x14422u)) return 0;
    }
    return 1;
}

static void direct_close(void)
{
    if(!loan.lease || direct_state==10) return;
    __atomic_store_n(&direct_ready,0,__ATOMIC_SEQ_CST);
    for(unsigned wait=0;__atomic_load_n(&direct_readers,__ATOMIC_SEQ_CST);++wait) {
        if(wait==100) { direct_state=10; return; }
        ((void (*)(uint32_t))D64_SLEEP)(1);
    }
    if(!direct_context()) { direct_state=10; return; }
    for(unsigned i=0;i<loan.mapped;++i)
        if(*direct_slot(i)!=((loan.physical+(i<<20))|0x14426u)) {
            direct_state=10;
            return;
        }
    if(direct_state==9 || direct_state==8) {
        /* The LUT is private scratch. Drop all dirty lines before unmapping. */
        z72_slave_peer_invalidate((void *)D64_VA,DIRECT_BYTES);
    }
    for(unsigned i=0;i<loan.mapped;++i) {
        unsigned expected=(loan.physical+(i<<20))|0x14426u;
        if(!__atomic_compare_exchange_n(direct_slot(i),&expected,loan.old[i],0,
                                        __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
            direct_state=10;
    }
    direct_sync(loan.mapped);
    if(direct_state==10) return; /* Quarantine if another owner changed a slot. */
    loan.mapped=0;
    if(!((uint32_t (*)(uint32_t,uint32_t))D64_GIVE)(loan.lease,15)) {
        direct_state=10;
        return;
    }
    loan.lease=0;
}

static void direct_columns(uint32_t *out,const uint32_t *table,unsigned bytes,
                           unsigned first,unsigned end)
{
    /* A shot may initialize the fallback decoder during preparation.
     * Derive immutable local dictionary views from the pinned payload. */
    const full_pair *refs=(const full_pair *)(table+WIDE_DIRECTORY/4);
    const unsigned char *high=0,*samples=0;
    if(bytes!=FULL_BYTES) {
        high=(const unsigned char *)(refs+4*table[0]);
        samples=high+table[0];
    }
    for(unsigned c=first;c<end;++c) {
        if(high) unpack_parts(out,table+4+20*c,refs,high,samples);
        else for(unsigned y=0;y<256;++y) out[y]=compact_pixel(table,table+COLUMN_WORDS*c,y);
        out+=256;
    }
}

#ifndef Z72_SUBJECT_AF_SLAVE
static int master_expand(uint32_t *out,const uint32_t *source,unsigned bytes,int (*keep)(void));
#endif

static int raw_expand(uint32_t *out);
#ifdef Z72_SUBJECT_AF_SLAVE
static uint32_t unpack_raw(uint32_t *out,const unsigned char *data,uint32_t hash)
{
    for(unsigned i=0;i<RAW_CHUNK;i+=3) {
        unsigned y=data[i],u=data[i+1],v=data[i+2];
        hash=(hash^y)*16777619u;
        hash=(hash^u)*16777619u;
        hash=(hash^v)*16777619u;
        *out++=y|(u<<8)|(v<<16);
    }
    return hash;
}
#endif

static void direct_begin(const uint32_t *table,unsigned bytes,int (*keep)(void))
{
    if(loan.lease) return;
    direct_state=1;
    if(!direct_context() || D64_WORD(D64_FIT-1)!=0x460cb570u ||
       *(volatile uint16_t *)(D64_TAKE-1)!=0xe92du || D64_WORD(D64_GIVE-1)!=0x4605b570u) return;
    direct_state=2;
    uint32_t (*fit)(uint32_t,uint32_t)=(void *)D64_FIT;
    if(!D64_BYTE(D64_POOL+13) || !D64_BYTE(D64_POOL+0x2f28) ||
       D64_WORD(D64_POOL+8)!=0x34c800u || !fit(15,DIRECT_BYTES) || !fit(15,D64_WORK)) return;
    direct_state=3;
    loan.lease=((uint32_t (*)(void *,uint32_t,uint32_t))D64_TAKE)(&loan,15,DIRECT_BYTES);
    if(!loan.lease) return;
    if(!direct_ram(loan.lease)) { direct_state=10; return; }
    direct_state=4;
    uint32_t node=D64_WORD(loan.lease+4);
    if(!direct_ram(node) || D64_WORD(node+8)!=loan.lease || !fit(15,D64_WORK)) goto fail;
    uint32_t start=D64_WORD(node),size=D64_WORD(node+4);
    if(!start || size<DIRECT_BYTES || size>DIRECT_BYTES+0x34c800u ||
       start>0xffffffffu-size) goto fail;
    /* A 20-unit lease has enough spare room to align the entire table.
     * Never map even one byte from the preceding or following allocation. */
    loan.physical=(start+0xfffffu)&0xfff00000u;
    if(loan.physical-start>size-DIRECT_BYTES) goto fail;
    direct_state=5;
    for(unsigned i=0;i<D64_SECTIONS;++i) {
        uint32_t pa=loan.physical+(i<<20),va=D64_VA+(i<<20);
        if(D64_WORD(D64_L1+(pa>>20)*4)!=(pa|0x14422u)) goto fail;
        loan.old[i]=*direct_slot(i);
        if(loan.old[i] && loan.old[i]!=va) goto fail;
    }
    direct_state=6;
    for(unsigned i=0;i<D64_SECTIONS;++i) {
        unsigned expected=loan.old[i];
        if(!__atomic_compare_exchange_n(direct_slot(i),&expected,
           (loan.physical+(i<<20))|0x14426u,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) goto fail;
        ++loan.mapped;
    }
    direct_sync(loan.mapped);
    direct_state=7;
    for(unsigned offset=0;offset<DIRECT_BYTES;offset+=4096) {
        uint32_t pa=loan.physical+offset;
        if((direct_translation(D64_VA+offset)&0xfffff071u)!=(pa|0x50u) ||
           (direct_translation(pa)&0xfffff001u)!=pa) goto fail;
    }
    direct_state=8;
    uint32_t *out=(void *)D64_VA;
    z72_slave_peer_invalidate(out,DIRECT_BYTES);
    if(bytes==RAW_BYTES) {
        if(!raw_expand(out)) goto fail;
    } else {
#ifdef Z72_SUBJECT_AF_SLAVE
        for(unsigned c=0;c<65536;c+=256) {
            if(!keep()) goto fail;
            direct_columns(out+256*c,table,bytes,c,c+256);
        }
#else
        if(!master_expand(out,table,bytes,keep)) goto fail;
#endif
    }
    __asm__ volatile("dsb sy" ::: "memory");
    if(!keep()) goto fail;
    direct_state=9;
    __atomic_store_n(&direct_ready,D64_VA,__ATOMIC_SEQ_CST);
    return;
fail:
    direct_close();
}
#endif
