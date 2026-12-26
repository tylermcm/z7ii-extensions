/* SPDX-License-Identifier: MIT */
#ifndef Z72_JPEG_WBWA_H
#define Z72_JPEG_WBWA_H

/* C 1.70 slave, 1 MiB short descriptors. The JPEG guard serializes these
 * mappings. Only the encoder task accesses an alias, never a late worker. */
enum { WB_FIRST=0xc80, WB_COUNT=0x1000-WB_FIRST, WB_TEMP=0x500, WB_LIMIT=96 };
static u32 aliases[WB_COUNT];
static u32 original_slots[WB_LIMIT],temporary_count,temporary_pages[WB_LIMIT];
static const struct surface *mapped_surface;
static int window_retired;

static volatile u32 *section(u32 index)
{
    return (volatile u32 *)(STILL_TABLE+index*4);
}

static void sync_sections(void)
{
    if(!temporary_count) return;
    z72_slave_peer_clean(section(WB_TEMP),temporary_count*4);
    for(u32 i=0;i<temporary_count;++i) {
        u32 va=(WB_TEMP+i)<<20;
        __asm__ volatile("mcr p15,0,%0,c8,c3,3" :: "r"(va) : "memory");
    }
    __asm__ volatile("dsb sy\n isb" ::: "memory");
}

static void wbwa_release(void)
{
    mapped_surface=0;
    for(u32 i=0;i<temporary_count;++i) {
        u32 expected=temporary_pages[i];
        if(!__atomic_compare_exchange_n(section(WB_TEMP+i),&expected,original_slots[i],0,
                                        __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
            window_retired=1;
    }
    sync_sections();
    temporary_count=0;
}

/* A row may cross a section boundary. Its two aliases must be consecutive. */
static u32 row_alias(u32 address,u32 width)
{
    u32 index=(address>>20)-WB_FIRST;
    u32 base=aliases[index];
    u32 offset=address&0xfffffu;
    if(!base || (offset+width>0x100000u &&
       (index+1>=WB_COUNT || aliases[index+1]!=base+0x100000u))) return 0;
    return base+offset;
}

static int map_plane_sections(u32 addr,u32 size)
{
    for(u32 i=addr>>20;i<=((addr+size-1)>>20);++i) {
        u32 *alias=&aliases[i-WB_FIRST];
        if(*alias) continue;
        if(*section(i)!=((i<<20)|0x14422u) || temporary_count>=WB_LIMIT) return 0;
        u32 slot=WB_TEMP+temporary_count;
        u32 old=*section(slot);
        /* Only the stock fault descriptors in the unused slave window. */
        if(old!=(slot<<20) && old!=0) return 0;
        u32 desc=(i<<20)|0x14426u;
        if(!__atomic_compare_exchange_n(section(slot),&old,desc,0,
                                        __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)) return 0;
        original_slots[temporary_count]=old;
        temporary_pages[temporary_count++]=desc;
        *alias=slot<<20;
    }
    return 1;
}

static int verify_plane(u32 addr,u32 size)
{
    u32 last=(addr+size-1)>>12;
    for(u32 page=addr>>12;page<=last;++page) {
        u32 pa=page<<12;
        u32 alias=row_alias(pa,4096);
        if(!alias) return 0;
        u32 actual=direct_translation(alias);
        if((actual&0xfffff071u)!=(pa|0x50u) ||
           (direct_translation(pa)&0xfffff001u)!=pa) return 0;
    }
    return 1;
}

static void wbwa_begin(const struct surface *s,int chroma)
{
    if(window_retired) return;
    if(s->width<4096 || s->cached_y || ((s->pitch_y|s->width)&63u) ||
       (chroma && (s->cached_uv || (s->pitch_uv&63u)))) return;
    if(!direct_context() || full_cache_stride()!=64) return;
    for(u32 i=0;i<WB_COUNT;++i) ((volatile u32 *)aliases)[i]=0;
    u32 y_bytes=s->pitch_y*s->height,uv_bytes=s->pitch_uv*s->height;
    for(u32 i=1;i<4096;++i) {
        u32 desc=*section(i),pa=desc&0xfff00000u;
        if(i>=(D64_VA>>20) && i<(D64_VA>>20)+D64_SECTIONS) continue;
        if((desc&0xfffffu)!=0x14426u || pa<0xc8000000u || pa==(i<<20)) continue;
        if(!((pa>>20)>=(s->y>>20) && pa<s->y+y_bytes) &&
           !(chroma && (pa>>20)>=(s->uv>>20) && pa<s->uv+uv_bytes)) continue;
        aliases[(pa>>20)-WB_FIRST]=i<<20;
    }
    if(!map_plane_sections(s->y,y_bytes) || (chroma && !map_plane_sections(s->uv,uv_bytes))) {
        wbwa_release();
        return;
    }
    sync_sections();
    if(!verify_plane(s->y,y_bytes) || (chroma && !verify_plane(s->uv,uv_bytes))) {
        wbwa_release();
        return;
    }
    mapped_surface=s;
}

static int grade_alias_strip(const struct surface *s,u32 first,u32 rows)
{
    u32 y[STRIP_ROWS],uv[STRIP_ROWS];
    /* Validate the entire strip before changing any pixel. A discontinuous
     * alias within a row sends the untouched strip to the DMA path. */
    for(u32 i=0;i<rows;++i) {
        y[i]=row_alias(s->y+(first+i)*s->pitch_y,s->width);
        uv[i]=row_alias(s->uv+(first+i)*s->pitch_uv,s->width);
        if(!y[i] || !uv[i]) return 0;
    }
    for(u32 i=0;i<rows;++i) {
        full_tile_sync((void *)y[i],s->width,0);
        full_tile_sync((void *)uv[i],s->width,0);
    }
    u32 alias=pin_lookup();
    for(u32 x=0;x<s->width;x+=TILE_WIDTH) {
        u32 n=s->width-x<TILE_WIDTH ? s->width-x : TILE_WIDTH;
        for(u32 i=0;i<rows;++i)
            lookup_row((void *)(y[i]+x),(void *)(uv[i]+x),n,jpeg_table,alias,capture_weight);
    }
    unpin_lookup(alias);
    if(s->grain.seed) {
        for(u32 i=0;i<rows;++i)
            film_grain_row((void *)y[i],s->width,film_grain_offset(s->grain,first+i));
    }
    for(u32 i=0;i<rows;++i)
        for(u32 x=0;x<s->width;x+=64) {
            __asm__ volatile("mcr p15,0,%0,c7,c14,1\n mcr p15,0,%1,c7,c14,1"
                             :: "r"(y[i]+x),"r"(uv[i]+x) : "memory");
        }
    __asm__ volatile("dsb sy" ::: "memory");
    return 1;
}
#endif
