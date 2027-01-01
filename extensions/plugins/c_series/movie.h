/* SPDX-License-Identifier: MIT */
/* Same C 1.70 mux callbacks as movie_raw/movie_raw_mov_sink.h. Only the
 * explicitly armed C-series session consumes the native movie stream. */
enum { MUX=0xb1f2d598u, DISCARD=0x5a720001u, WAITING=1, OPEN, CLOSED };
static u32 mux;
static const u32 native_io[]={
    0x105adbb7u,0x105adb6du,0x105adb23u,0x105adad7u,0x105ada8du,0x105ada69u
};

static int movie_mode(void)
{
    u32 (*setting)(u32)=(void *)0x1063c7d5u;
    return WORD(0xb25519b8u)==1 && setting(0xc01)==mode->format[0] && setting(0xc02)==mode->format[1] && !setting(0xc03);
}

static int open_movie(const void *ctx,u32 mode)
{
    u32 expected=WAITING;
    if (((u32)__builtin_return_address(0)&~1u)==0x10536c36u && mode==1 && LOAD(state)==ARMED &&
        movie_mode() && __atomic_compare_exchange_n(&mux,&expected,OPEN,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
        return DISCARD;
    return CALL(native_io[0],int,const void *,u32)(ctx,mode);
}

static int close_movie(int h)
{
    if (h!=DISCARD) return CALL(native_io[1],int,int)(h);
    STORE(mux,CLOSED);
    return 0;
}

static int write_movie(int h,const void *data,u32 bytes,u32 *actual)
{
    if (h!=DISCARD) return CALL(native_io[3],int,int,const void *,u32,u32 *)(h,data,bytes,actual);
    if (LOAD(mux)!=OPEN) return -1;
    if (actual) *actual=bytes;
    return 0;
}

static int seek_movie(int h,long long offset,u32 origin)
{
    if (h!=DISCARD) return CALL(native_io[4],int,int,long long,u32)(h,offset,origin);
    return LOAD(mux)==OPEN ? 0 : -1;
}

static int flush_movie(int h)
{
    if (h!=DISCARD) return CALL(native_io[5],int,int)(h);
    return LOAD(mux)==OPEN ? h : -1;
}

static const u32 series_io[]={
    (u32)open_movie,(u32)close_movie,0x105adb23u,(u32)write_movie,(u32)seek_movie,(u32)flush_movie
};

static int install_movie(void)
{
    u32 *table=(void *)MUX;
    for (u32 i=0;i<6;++i) if (LOAD(table[i])!=native_io[i]) return 0;
    STORE(mux,WAITING);
    for (u32 i=6;i;--i) if (i!=3) STORE(table[i-1],series_io[i-1]);
    return 1;
}

static void restore_movie(void)
{
    u32 *table=(void *)MUX;
    for (u32 i=0;i<6;++i) {
        u32 expected=series_io[i];
        if (i!=2) __atomic_compare_exchange_n(&table[i],&expected,native_io[i],0,
                                               __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
    }
}
