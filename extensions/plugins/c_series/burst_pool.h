/* SPDX-License-Identifier: MIT */
/* C 1.70 pool 15 is present in the common table in both photo and
 * movie configurations. Use the same public leases as pre_capture.
 * Do not use the still-only pools that overlap the movie pipeline. */
enum { POOL=15, POOL_CFG=0xb1d97e3cu, UNIT=0x34c800, WORK=0x056ac000u };
static struct {
    u32 lease,node,base,bytes;
} loan;
static u32 split,bank_bytes,pool_size;
static unsigned char *bank;

static int descriptor(u32 p) { return !(p&3u) && p>=0xb1800000u && p<=0xb5effff4u; }

static u32 fits(u32 bytes)
{
    return CALL(0x10298d15u,u32,u32,u32)(POOL,bytes);
}

static int leased(void)
{
    return loan.lease && WORD(loan.lease)==(u32)&loan && WORD(loan.lease+4)==loan.node &&
           WORD(loan.node+8)==loan.lease && WORD(loan.node)==loan.base &&
           WORD(loan.node+4)==loan.bytes;
}

static void return_pool(void)
{
    if (loan.lease) {
        if (leased()) CALL(0x10298c61u,u32,u32,u32)(loan.lease,POOL);
        else error=46;
        loan=(__typeof__(loan)){0};
    }
    bank=0;
}

static int mapped_pool(u32 base,u32 bytes)
{
    for (u32 page=base>>20;page<=((base+bytes-1)>>20);++page) {
        u32 attrs=WORD(0xb2b74000u+4*page)^(page<<20);
        if (attrs!=0x14422u && attrs!=0x14426u) return 0;
    }
    return 1;
}

static void borrow_pool(void)
{
    split=~0u;
    bank=arena.data;
    bank_bytes=jpeg_budget();
    pool_size=0;
    if (WORD(POOL_CFG+8)!=UNIT || !BYTE(POOL_CFG+13) || !BYTE(POOL_CFG+0x2f28) ||
        WORD(POOL_CFG+0x2f6c) || WORD(0xb18108d0u)) return;
    u32 available=fits(UNIT),keep=(WORK+UNIT-1)/UNIT;
    if (available<=keep || !fits(WORK)) return;
    u32 units=available-keep;
    if (units>44) units=44;
    while (units>=4 && !fits(units*UNIT)) --units;
    if (units<4) return;
    u32 lease=CALL(0x10298bebu,u32,void *,u32,u32)(&loan,POOL,units*UNIT);
    if (!lease) return;
    u32 node=descriptor(lease) ? WORD(lease+4) : 0;
    if (descriptor(node) && WORD(node+8)==lease && WORD(lease)==(u32)&loan &&
        WORD(node+4)==units*UNIT && fits(WORK)) {
        u32 base=WORD(node),bytes=WORD(node+4);
        if (!(base&63u) && base>=0xcc700000u && base<=0xdbb1d000u-bytes &&
            mapped_pool(base,bytes)) {
            loan.lease=lease;loan.node=node;loan.base=base;loan.bytes=pool_size=bytes;
            return;
        }
    }
    CALL(0x10298c61u,u32,u32,u32)(lease,POOL);
}

/* Wrap once into the lease, never into an earlier frame. The worker
 * writes all local frames before reusing local memory for uncached reads. */
static int advance_bank(u32 n)
{
    u32 reserve=JPEG_LIMIT+8192;
    if (bank_bytes-used>=reserve) return 1;
    if (split!=~0u || !leased()) return 0;
    split=n;
    bank=(unsigned char *)loan.base;
    bank_bytes=loan.bytes;
    used=0;
    return 1;
}

/* Walk frames in capture order. At the bank boundary all local frames
 * have reached the card, so their space can stage the borrowed JPEGs. */
static int load_frame(u32 n,u32 offset,struct frame *f)
{
    int borrowed=n>=split;
    if (borrowed && !leased()) return 0;
    if (n==split) offset=0;
    unsigned char *base=borrowed ? (unsigned char *)loan.base : arena.data;
    u32 capacity=borrowed ? loan.bytes : jpeg_budget();
    if ((offset&63u) || offset>capacity-64) return 0;
    invalidate(base+offset,64);
    *f=*(const struct frame *)(base+offset);
    if (f->next>capacity || f->next<=offset || (f->next&63u) ||
        f->offset!=offset || f->bytes<640 || f->bytes>JPEG_LIMIT ||
        64+f->bytes>f->next-offset) return 0;
    if (borrowed) {
        const void *src=base+offset+64;
        invalidate(src,(f->bytes+63u)&~63u);
        CALL(0x10360facu,void *,void *,const void *,u32)(arena.data+64,src,f->bytes);
        publish(arena.data+64,(f->bytes+63u)&~63u);
        f->offset=0;
    }
    return 1;
}
