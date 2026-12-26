/* SPDX-License-Identifier: MIT */
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
/* Leave atlas space for AF, f2 and the menu value pictures. */
enum { BADGES=9 };
static struct z72_icon_resource images[BADGES];
static unsigned char masks[BADGES][Z72_PICTURE_PNG_BYTES] __attribute__((aligned(4)));
static u32 first_icon,counts[BADGES];
static void bind_badges(u32 icon)
{
    first_icon=icon;
    for (u32 i=0;i<BADGES;++i)
        images[i]=(struct z72_icon_resource){0x100,Z72_PICTURE_PNG_BYTES,{0,0},masks[i]};
}

/* The thumbnail task owns these immutable masks. Never change a sprite
 * underneath a queued draw. Use the stock text slot if the cache fills. */
static u32 badge(u32 count)
{
    static unsigned char pixels[Z72_PICTURE_PIXELS];
    static const unsigned char digits[10][7]={
        {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
        {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
        {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
        {14,17,17,15,1,1,14}
    };
    u32 i=0;
    while (i<BADGES && counts[i] && counts[i]!=count) ++i;
    if (i==BADGES || count>999) return 0;
    if (counts[i]) return first_icon+i;
    for (u32 j=0;j<sizeof(pixels);++j) pixels[j]=0;
    for (int d=10;d>=0;d-=5)
        for (u32 y=0;y<16;++y)
            for (u32 x=0;x<20;++x)
                pixels[(4+d+y)*72+1+d+x]=(x<2 || x>=18 || y<2 || y>=14) ? 255 : 0;
    counts[i]=count;
    for (u32 k=0;k<3;++k,count/=10)
        for (u32 y=0;y<21;++y)
            for (u32 x=0;x<10;++x)
                if (digits[count%10][y/3]&(16u>>(x/2)))
                    pixels[(6+y)*72+60-13*k+x]=255;
    z72_picture_encode(pixels,masks[i]);
    return first_icon+i;
}

static u32 cover_count(u32 tile)
{
    const u32 *image=CALL(0x1070b7b1u,const u32 *,u32)(tile);
    if (!LOAD(grouping) || !image || (*image&15)>3) return 0;
    u32 g=photo_group(*image);
    if (!g || LOAD(groups[g].cover)!=(*image&~31u)) return 0;
    return LOAD(groups[g].count);
}

/* C 1.70 tile number callback. The stock helper places a dynamic string
 * at the bottom right. Restore its type before allowing the next reuse. */
static void tile_number(u32 tile,u32 show,const char *number)
{
    const unsigned short *page=CALL(0x1070f52bu,const unsigned short *,void)();
    if (!page || tile>=9) goto stock;
    /* Read the same layout selector and capacity as 1070b7b0. The
     * playback page can change while the four-tile grid stays active. */
    u32 grid=*(volatile unsigned char *)0xb208f562u;
    if (grid!=0 && grid!=2) goto stock;
    u32 layout=grid==0 ? 1 : 2;
    if (!(page[0]==3 && page[1]>=0x10 && page[1]<=0x13) && !player_active()) goto stock;
    if (!((layout==1 && tile<4) || layout==2)) goto stock;
    const u32 *info=CALL(0x105dced1u,const u32 *,u32)(tile);
    if (!info) goto stock;
    u32 *widget=CALL(0x105dc8d9u,u32 *,u32,u32)(0,info[7]);
    if (!widget) goto stock;
    if (!widget[3] && widget[2]-first_icon<BADGES)
        CALL(0x106361c9u,void,u32 *,u32,u32)(widget,info[8],2);
    u32 count=cover_count(tile);
    if (count<2 || widget[3]!=2) goto stock;
    u32 icon=badge(count);
    if (!icon) {
        char text[8];
        CALL(0x103fd621u,int,char *,u32,const char *,u32)(text,sizeof(text),"+%03u",count);
        CALL(0x105dd653u,void,u32,u32,const char *)(tile,1,text);
        return;
    }
    CALL(0x106361c9u,void,u32 *,u32,u32)(widget,icon,0);
    u32 x=layout==1 ? 60+312*(tile%2) : 60+204*(tile%3);
    u32 y=layout==1 ? 54+220*(tile/2) : 54+142*(tile/3);
    widget[4]=widget[0x98/4]=x|(y<<16);
    widget[5]=widget[0x9c/4]=(x+72)|((y+36)<<16);
    CALL(0x105dc8f5u,void,u32,u32,u32)(0,info[7],1);
    return;
stock:
    CALL(0x105dd653u,void,u32,u32,const char *)(tile,show,number);
}

static u32 badge_hook,grid_hooks,grid_error;
static void install_badges(void)
{
    /* The C 1.70 grid workers live outside the relocated playback range.
     * Redirect their calls to the same image-control copy as navigation.
     * Install the count last so it cannot shrink before the tile walks. */
    static const struct z72_inline_site grid[]={
        {0x105a1610u,0xffe7f0c5u,0x6828b1b0u,0x100ffdd8u},
        {0x105a1678u,0xffb3f0c5u,0x6828b330u,0x100ffde0u},
        {0x105a16feu,0xff70f0c5u,0x6828b1e8u,0x100ffde8u},
        {0x105a1912u,0xfe66f0c5u,0xd0e32801u,0x100ffdf0u},
        {0x105a1a08u,0xfdebf0c5u,0xd0ea2801u,0x100ffdf8u},
        {0x105a2238u,0xf9d3f0c5u,0xd0f62800u,0x100ffe00u},
        {0x105a1bf4u,0xfd3af0c6u,0x46062801u,0x100ffe08u},
        {0x105a2688u,0xfc63f0c7u,0xb570e7f0u,0x100ffe10u},
        {0x105a1832u,0xfef2f0c7u,0x03dcf8c4u,0x100ffe18u}
    };
    while (!grid_error && grid_hooks<sizeof(grid)/sizeof(*grid)) {
        const struct z72_inline_site *call=&grid[grid_hooks];
        u32 target=call->site==0x105a1832u ? 0x1066961bu :
                   call->site==0x105a2688u ? 0x10669f53u :
                   call->site==0x105a1bf4u ? (u32)open_grid : 0x106675e3u;
        enum z72_inline_result result=z72_inline_call_install(call,z72_playback_translate(target));
        if (result==Z72_INLINE_BUSY) return;
        if (result!=Z72_INLINE_READY) { grid_error=call->site; break; }
        ++grid_hooks;
    }
    static const struct z72_inline_site site={
        .site=0x1070ef26u,.original=0xfb94f6ceu,.continuation=0xbd70b00au,.island=0x100ffe20u
    };
    if (badge_hook==Z72_INLINE_BUSY) badge_hook=z72_inline_call_install(&site,(u32)tile_number);
}
#undef CALL
