/* SPDX-License-Identifier: MIT */
/* Read the average colour of each 8x8 block after the graph releases the
 * surface. E6 emits two quantization tables and four Huffman tables, then
 * one baseline 4:2:0 scan. */
struct dc_table {
    unsigned short fast[512];
    u32 first[17],start[17];
    const unsigned char *lengths,*values;
};
struct dc_stream { const unsigned char *p,*end;u32 bits,left; };

static int dc_tables(struct dc_table *tables,const unsigned char *a)
{
    static const unsigned char order[]={0,16,1,17};
    if (a[3]!=0xdb || a[6]!=0 || a[71]!=1 || a[137]!=0xc4 ||
        a[557]!=0xc0 || a[567]!=0x22 || a[576]!=0xda) return 0;
    u32 pos=140;
    for (u32 i=0;i<4;++i) {
        if (pos+17>556 || a[pos]!=order[i]) return 0;
        struct dc_table *t=&tables[i];
        t->lengths=a+pos;t->values=a+pos+17;
        for (u32 j=0;j<512;++j) t->fast[j]=0;
        pos+=17;
        u32 code=0,index=0;
        for (u32 n=1;n<=16;++n) {
            t->first[n]=code;t->start[n]=index;
            u32 count=t->lengths[n];
            if (code+count>(1u<<n) || pos+count>556) return 0;
            for (u32 j=0;j<count;++j,++index,++code) if (n<=9) {
                u32 entry=(n<<8)|t->values[index];
                for (u32 k=code<<(9-n);k<(code+1)<<(9-n);++k) t->fast[k]=entry;
            }
            code*=2;pos+=count;
        }
    }
    return pos==556;
}

/* Peek at most 16 bits with zero fill at EOI. Only actual bits can be
 * consumed. Ignore the stuffing byte following an entropy-coded 0xff. */
static inline int dc_symbol(struct dc_stream *s,const struct dc_table *t)
{
    while (s->left<24 && s->p<s->end) {
        u32 b=*s->p++;
        if (b==255 && (s->p==s->end || *s->p++)) return -1;
        s->bits=(s->bits<<8)|b;s->left+=8;
    }
    if (!s->left) return -1;
    u32 key=(s->bits<<(32u-s->left))>>16;
    u32 entry=t->fast[key>>7],n=entry>>8;
    if (n && n<=s->left) { s->left-=n;return entry&255; }
    for (n=10;n<=16 && n<=s->left;++n) {
        u32 j=(key>>(16-n))-t->first[n];
        if (j<t->lengths[n]) { s->left-=n;return t->values[t->start[n]+j]; }
    }
    return -1;
}

static int dc_slice(const unsigned char *a,u32 size,unsigned char *y,unsigned char *uv,
                    u32 width,u32 height)
{
    static struct dc_table tables[4];
    struct dc_stream stream={a+HEADER,a+size-2,0,0};
    int predictor[3]={0};
    if (!dc_tables(tables,a)) return 0;
    u32 pitch=width/8;
    for (u32 row=0;row<height;row+=16) {
        if (z72_photo_powering_off()) return 0;
        for (u32 x=0;x<pitch;x+=2) for (u32 block=0;block<6;++block) {
            u32 channel=block<4 ? 0 : block-3;
            struct dc_table *t=tables+(channel ? 2 : 0);
            u32 n=dc_symbol(&stream,t);
            if (n>11 || n>stream.left) return 0;
            stream.left-=n;
            int delta=(stream.bits>>stream.left)&((1u<<n)-1);
            if (n && delta<(1<<(n-1))) delta-=(1<<n)-1;
            int dc=predictor[channel]+delta;
            if (dc < -2048 || dc>2048) return 0;
            predictor[channel]=dc;
            int value=128+((dc*a[channel ? 72 : 7]+4)>>3);
            unsigned char *dst=channel ? uv+x+channel-1 : y+x+(block&1)+(block/2)*pitch;
            *dst=value<0 ? 0 : value>255 ? 255 : value;
            for (u32 k=1;k<64;) {
                int symbol=dc_symbol(&stream,t+1);
                if (symbol<0) return 0;
                if (!symbol) break;
                u32 skip=symbol&15;
                if (skip>10) return 0;
                if (skip>stream.left) {
                    if (stream.p==stream.end) return 0;
                    u32 byte=*stream.p++;
                    if (byte==255 && (stream.p==stream.end || *stream.p++)) return 0;
                    stream.bits=(stream.bits<<8)|byte;stream.left+=8;
                    if (skip>stream.left) return 0;
                }
                stream.left-=skip;
                k+=1+(symbol>>4);
                if (k>64) return 0;
            }
        }
        y+=pitch*2;uv+=pitch;
    }
    return stream.p==stream.end && stream.left<8;
}
