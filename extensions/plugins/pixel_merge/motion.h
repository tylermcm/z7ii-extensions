/* SPDX-License-Identifier: MIT */
/* Remove the grid that a moving subject leaves in the standard formats.
 *
 * The samples of a merged picture come from the frames in a fixed order that repeats every two
 * raw pixels. If a branch, a cloud or a car moves between the frames, the differences between
 * them repeat with the same period. Every output pixel holds two green samples from different
 * frames. In a still area they differ only by noise, whatever its detail and colour, so their
 * difference shows where something moved. It is summed while the frames are accumulated:
 *  - fine: its energy in cells of 8 x 8 output pixels, for branches and outlines;
 *  - even: the energy of its sums over 16 raw pixels, for clouds and light that change slowly.
 *
 * Where something moved, the pixels come from two sources without a grid:
 *  - the average of one period around the pixel, in which every frame counts the same;
 *  - the first frame alone, demosaicked. It is sharp, but has the noise of one exposure.
 * The first frame supplies the detail where it has more than noise, and the brightness where
 * the average is a mixture of different things. All weights change gradually between the cells.
 *
 * A pixel needs the cells and the raw rows below it, so the output runs MERGE_MOTION_DELAY rows
 * behind the input. Rows are counted from the start of the current strip. */
#ifndef Z72_PIXEL_MERGE_MOTION_H
#define Z72_PIXEL_MERGE_MOTION_H

#include "motion_sums.h"
#include "core/ps_fixed.h"

void __aeabi_memcpy4(void *to,const void *from,z72_u32 bytes);

enum {
    MERGE_MOTION_DELAY=12,           /* output rows */
    MERGE_MOTION_LANES=2,
    MERGE_MOTION_ONE=32,             /* full weight of a cell */
    MERGE_MOTION_BLOCK=32,           /* output pixels: four cells side by side */
    MERGE_MOTION_FLOOR=16,           /* lowest level above black, 14-bit units */
    MERGE_MOTION_CELLS=NX_IMAGE_WIDTH/4,
    MERGE_MOTION_MAX_BLOCKS=NX_IMAGE_WIDTH*2/MERGE_MOTION_BLOCK,
    MERGE_MOTION_ABOVE=3,            /* cell rows kept from the strips above */
    MERGE_MOTION_REFERENCE=3*MERGE_ROWS,
    MERGE_MOTION_ROWS=2*MERGE_ROWS,  /* most output rows of one step */
    MERGE_MOTION_WHITE=16383
};
_Static_assert(NX_IMAGE_WIDTH%32==0 && MERGE_ROWS==8,"Whole blocks cover the strip");
_Static_assert(NX_IMAGE_LEFT>=4 && NX_IMAGE_LEFT+NX_IMAGE_WIDTH+6<=NX_RAW_WIDTH,"The first frame has a margin");

/* A cell where something moved: how much to replace, how much of the brightness and how much of
 * the detail to take from the first frame. */
enum { MERGE_MOTION_WEIGHT, MERGE_MOTION_CHANGE, MERGE_MOTION_DETAIL, MERGE_MOTION_PLANES };

struct merge_motion_tile {
    int raw[17][40],green[13][38],colour[11][3*36],wide[11][3*MERGE_MOTION_BLOCK];
    /* 16 times the smooth first frame, and the smooth result with the scale of the strip. */
    int low[10][3*34],base[10][3*34];
    int full[3*MERGE_MOTION_BLOCK],smooth[3*MERGE_MOTION_BLOCK];
};

struct merge_motion {
    struct merge_motion_sums lane[MERGE_MOTION_LANES];
    unsigned scale,repeated,black,slope,floor;
    unsigned input,output;           /* rows of the strips before this one, and rows delivered */
    int first,last;                  /* the rows of this step are first..last-1 */
    unsigned drain;
    unsigned bank;                   /* the first of the three parts of `reference` for this strip */
    unsigned char cells[MERGE_MOTION_PLANES][MERGE_MOTION_ABOVE+2][MERGE_MOTION_CELLS];
    unsigned char moved[MERGE_MOTION_ABOVE+2][MERGE_MOTION_MAX_BLOCKS];
    struct merge_motion_tile tile[MERGE_MOTION_LANES];
    /* The first frame, whole raw rows. */
    _Alignas(64) unsigned short reference[MERGE_MOTION_REFERENCE][NX_RAW_WIDTH];
    _Alignas(64) unsigned short kept[];
};

static inline unsigned merge_motion_kept_rows(unsigned scale) { return MERGE_MOTION_DELAY+scale; }

/* `rows` more output rows for a caller that cannot write the result elsewhere. */
static inline unsigned merge_motion_size(unsigned scale,unsigned rows)
{
    return sizeof(struct merge_motion)+(merge_motion_kept_rows(scale)+rows)*NX_IMAGE_WIDTH*scale*6u;
}

/* The MERGE_ROWS raw rows of the first frame that belong to the current strip. */
static inline unsigned short *merge_motion_reference(struct merge_motion *m)
{
    return m->reference[m->bank];
}

/* Both cycles together hold 2.5 times the noise of one. */
static inline uint64_t merge_motion_energy(const struct merge_motion *m,uint64_t sum)
{
    return m->repeated ? (sum*26214u)>>16 : sum;
}

static void merge_motion_start(struct merge_motion *m,unsigned scale,unsigned repeated,unsigned black,
                               unsigned iso)
{
    /* Variance of a sample: 0.0048*ISO*level + 9*(ISO/200)^1.5, in 14-bit units. Below the base
     * sensitivity only the exposure changes. An unknown value counts as a very high one, so that
     * noise is not taken for movement. */
    if (!iso) iso=25600;
    if (iso<64) iso=64;
    m->scale=scale;
    m->repeated=repeated;
    m->black=black;
    /* In units of a cell: 128 times the variance for 64 times the level. */
    m->slope=iso*629u;
    m->floor=(unsigned)(((uint64_t)iso*ps_isqrt64((uint64_t)iso<<16)*209u)>>17);
    m->input=m->output=m->drain=m->bank=0;
    m->first=m->last=0;
}

/* 32*(value/unit-low)/(high-low), limited to 0..32. */
static unsigned merge_motion_ramp(uint64_t value,uint64_t unit,unsigned low,unsigned high)
{
    if (value<=unit*low) return 0;
    if (value>=unit*high) return MERGE_MOTION_ONE;
    value-=unit*low;
    unit*=high-low;
    while (unit>>26) { value>>=1; unit>>=1; }
    return ps_udiv32((uint32_t)value*MERGE_MOTION_ONE,(uint32_t)unit);
}

/* Squared differences of the green channel over a distance of `step` samples. */
static uint64_t merge_motion_gradient(const unsigned short *green,unsigned stride,unsigned step,
                                      unsigned rows,unsigned columns,unsigned shift,int *mean)
{
    uint64_t sum=0;
    int total=0;
    for (unsigned y=0;y<rows;++y,green+=stride) {
        unsigned energy=0;
        for (unsigned x=0;x<3*columns;x+=3) {
            int d=merge_motion_clip(((int)green[x+step]-(int)green[x])>>shift);
            energy+=(unsigned)(d*d);
            total+=d;
        }
        sum+=energy;
    }
    if (mean) *mean=total;
    return sum;
}

/* A sharp edge moves by a fraction of a pixel in every hand-held or vibrating set, and its two
 * greens differ a little. Movement must differ by at least 4 to 12 percent of the detail there. */
static unsigned merge_motion_cell(const struct merge_motion *m,const unsigned short *band,unsigned row,
                                  unsigned x,unsigned energy,unsigned noise,unsigned level)
{
    const unsigned width=NX_IMAGE_WIDTH*m->scale,stride=3*width,period=2*m->scale,shift=1+m->repeated;
    unsigned weight=merge_motion_ramp(energy,noise,2,4);
    energy-=noise;
    /* 0.8 to 2 percent of the level. */
    uint64_t unit=((uint64_t)level*level*37u)>>24;
    weight*=merge_motion_ramp(energy,unit ? unit : 1u,1,6);
    if (!weight) return 0;

    unsigned left=x<m->scale ? 0 : x-m->scale;
    if (left+8+period>width) left=width-8-period;
    const unsigned short *green=band+8*row*stride+1;
    uint64_t detail=merge_motion_gradient(green+3*left,stride,3*period,8,8,shift,0);
    /* Vertical pairs inside this strip: rows 0-7 and 4-11 of 16, or 0-5 of 8. */
    if (m->scale==2) {
        detail+=merge_motion_gradient(green+3*x-4*row*stride,stride,period*stride,8,8,shift,0);
    } else detail+=(merge_motion_gradient(green+3*x,stride,period*stride,6,8,shift,0)*341u)>>8;
    noise>>=m->repeated;
    detail=detail>noise+64u ? detail-noise : 64u;
    weight*=merge_motion_ramp((uint64_t)energy*25u,detail,2,6);
    return weight>>10;
}

/* Light that changes slowly also crosses still detail. The change must reach 12 to 36 percent of
 * the detail with the size of the grid, so that asphalt is replaced and a wall is not. */
static unsigned merge_motion_light(const struct merge_motion *m,const unsigned short *band,unsigned x,
                                   uint64_t change,uint64_t noise)
{
    const unsigned scale=m->scale,width=NX_IMAGE_WIDTH*scale,stride=3*width,period=2*scale;
    const unsigned log=6+scale,shift=1+m->repeated,rows=4*scale;
    int mean;
    unsigned left=x+MERGE_MOTION_BLOCK+period>width ? width-MERGE_MOTION_BLOCK-period : x;
    uint64_t square=merge_motion_gradient(band+2*scale*stride+3*left+1,stride,3*period,rows,
                                          MERGE_MOTION_BLOCK,shift,&mean);
    /* Without the slope of the block. */
    uint64_t detail=square-((uint64_t)((int64_t)mean*mean)>>log);
    square=merge_motion_gradient(band+scale*stride+3*x+1,stride,period*stride,rows,
                                 MERGE_MOTION_BLOCK,shift,&mean);
    square-=(uint64_t)((int64_t)mean*mean)>>log;
    if (square>detail) detail=square;
    detail>>=log-6;                  /* 64 times the variance */
    change-=noise;
    noise>>=2+scale+m->repeated;     /* the same for noise alone */
    uint64_t least=(noise>>3)+1u;
    detail=detail>noise+least ? detail-noise : least;
    return merge_motion_ramp((change*25u)>>(5+scale),detail,3,9);
}

/* Compare the first frame with the average of all in a cell where something moved. */
static void merge_motion_compare(struct merge_motion *m,const unsigned short *band,unsigned r,unsigned cell,
                                 unsigned noise)
{
    const unsigned scale=m->scale,side=8u>>(scale-1),stride=NX_IMAGE_WIDTH*scale*3,dark=64*m->black;
    unsigned all[3]={0,0,0},one[3]={0,0,0};
    const unsigned short *from=band+8*r*stride+24*cell;
    for (unsigned y=0;y<8;++y,from+=stride)
        for (unsigned x=0;x<24;x+=3) {
            all[0]+=from[x];
            all[1]+=from[x+1];
            all[2]+=from[x+2];
        }
    const unsigned short *raw=merge_motion_reference(m)+side*r*NX_RAW_WIDTH+NX_IMAGE_LEFT+side*cell,*row=raw;
    for (unsigned y=0;y<side;y+=2,row+=2*NX_RAW_WIDTH)
        for (unsigned x=0;x<side;x+=2) {
            one[0]+=row[x];
            one[1]+=(unsigned)row[x+1]+row[NX_RAW_WIDTH+x];
            one[2]+=row[NX_RAW_WIDTH+x+1];
        }
    /* 64 times the levels. A difference of 5 to 11 percent, or of the noise of so few samples,
     * means that the average mixes different things. */
    uint64_t distance=0;
    unsigned level=0;
    for (unsigned c=0;c<3;++c) {
        unsigned green=c==1,mean=all[c]>>(m->repeated+green);
        one[c]*=(scale==2 ? 16u : 4u)>>green;
        int64_t d=(int64_t)one[c]-mean;
        distance+=(uint64_t)(d*d)<<green;
        level+=mean<<green;
    }
    level>>=2;
    level=level>dark+64*MERGE_MOTION_FLOOR ? level-dark : 64*MERGE_MOTION_FLOOR;
    uint64_t unit=(((uint64_t)level*level*41u)>>14)+24u*(uint64_t)noise;
    m->cells[MERGE_MOTION_CHANGE][MERGE_MOTION_ABOVE+r][cell]=
        (unsigned char)merge_motion_ramp(distance>>2,unit,1,5);

    /* Diagonal neighbours of the green filter. The last row of each group of four has no lower
     * neighbour in every strip. At scale 2 a cell is small, so count half a cell on each side. */
    unsigned energy=0,columns=8,start=0;
    if (scale==2) {
        raw-=4;
        columns=12;
    }
    for (unsigned y=0;y<side;++y,raw+=NX_RAW_WIDTH) {
        if ((y&3u)==3) continue;
        start=(y&1u)^1u;
        for (unsigned x=start;x<columns;x+=2)
            energy+=merge_motion_square((int)raw[x]-(int)raw[(int)(NX_RAW_WIDTH+x)-1])+
                    merge_motion_square((int)raw[x]-(int)raw[NX_RAW_WIDTH+x+1]);
    }
    level=one[1]>dark+64*MERGE_MOTION_FLOOR ? one[1]-dark : 64*MERGE_MOTION_FLOOR;
    noise=(unsigned)(((uint64_t)m->slope*level)>>16)+m->floor;
    /* 36 or 48 squares, each with twice the noise of a sample. Detail begins at three times. */
    m->cells[MERGE_MOTION_DETAIL][MERGE_MOTION_ABOVE+r][cell]=(unsigned char)(scale==2 ?
        merge_motion_ramp((uint64_t)energy*16u,(uint64_t)noise*9u,3,6) :
        merge_motion_ramp((uint64_t)energy*4u,(uint64_t)noise*3u,3,6));
}

/* Weights of one block of the strip, from the sums of both cores. */
static void merge_motion_weigh(struct merge_motion *m,const unsigned short *band,unsigned block)
{
    const unsigned scale=m->scale,stride=NX_IMAGE_WIDTH*scale*3,x=block*MERGE_MOTION_BLOCK;
    const unsigned dark=64*m->black;
    unsigned noise[2][4];
    uint64_t noises=0,even=0;
    for (unsigned r=0;r<scale;++r)
        for (unsigned c=0;c<4;++c) {
            const unsigned short *green=band+8*r*stride+3*(x+8*c)+1;
            unsigned level=0,energy=0;
            for (unsigned y=0;y<8;++y,green+=stride)
                level+=(unsigned)green[0]+green[3]+green[6]+green[9]+green[12]+green[15]+green[18]+green[21];
            level>>=1+m->repeated;
            level=level>dark+64*MERGE_MOTION_FLOOR ? level-dark : 64*MERGE_MOTION_FLOOR;
            unsigned own=noise[r][c]=(unsigned)(((uint64_t)m->slope*level)>>16)+m->floor;
            noises+=own;
            for (unsigned l=0;l<MERGE_MOTION_LANES;++l) {
                const struct merge_motion_sums *sums=&m->lane[l];
                if (scale==2) energy+=sums->fine[r][4*block+c];
                else for (unsigned half=0;half<2;++half)
                    energy+=sums->fine[half][8*block+2*c]+sums->fine[half][8*block+2*c+1];
            }
            energy=(unsigned)merge_motion_energy(m,energy);
            m->cells[MERGE_MOTION_WEIGHT][MERGE_MOTION_ABOVE+r][4*block+c]=(unsigned char)(energy>2*(uint64_t)own ?
                merge_motion_cell(m,band,r,x+8*c,energy,own,level) : 0);
        }
    for (unsigned l=0;l<MERGE_MOTION_LANES;++l) {
        const unsigned *from=m->lane[l].even;
        even+=scale==2 ? from[block] : (uint64_t)from[2*block]+from[2*block+1];
    }
    /* Noise alone gives 1. Begin at 1.8. */
    even=merge_motion_energy(m,even);
    unsigned weight=merge_motion_ramp(even*5u,noises,9,15);
    if (weight) weight=(weight*merge_motion_light(m,band,x,even,noises))>>5;
    for (unsigned r=0;r<scale;++r) {
        unsigned moved=0;
        for (unsigned c=0;c<4;++c) {
            unsigned char *cell=&m->cells[MERGE_MOTION_WEIGHT][MERGE_MOTION_ABOVE+r][4*block+c];
            if (*cell<weight) *cell=(unsigned char)weight;
            moved|=*cell;
            if (*cell) merge_motion_compare(m,band,r,4*block+c,noise[r][c]);
        }
        m->moved[MERGE_MOTION_ABOVE+r][block]=moved!=0;
    }
}

static inline unsigned merge_motion_blocks(const struct merge_motion *m)
{
    return NX_IMAGE_WIDTH*m->scale/MERGE_MOTION_BLOCK;
}

static void merge_motion_copy_cells(struct merge_motion *m,unsigned to,unsigned from)
{
    _Static_assert(sizeof(m->cells[0][0])%4==0,"Whole words");
    for (unsigned p=0;p<MERGE_MOTION_PLANES;++p) __aeabi_memcpy4(m->cells[p][to],m->cells[p][from],sizeof(m->cells[p][to]));
    for (unsigned b=0;b<MERGE_MOTION_MAX_BLOCKS;++b) m->moved[to][b]=m->moved[from][b];
}

/* After all blocks of a strip, or without a strip to finish the picture. The first strips and
 * the end of a small picture deliver fewer rows. */
static void merge_motion_join(struct merge_motion *m,int drain)
{
    const unsigned high=MERGE_ROWS*m->scale;
    unsigned last;
    m->drain=drain!=0;
    if (drain) {
        for (unsigned r=0;r<2;++r) merge_motion_copy_cells(m,MERGE_MOTION_ABOVE+r,MERGE_MOTION_ABOVE-1);
        last=m->output+high<m->input ? m->output+high : m->input;
    } else {
        if (!m->input)
            for (unsigned r=0;r<MERGE_MOTION_ABOVE;++r) merge_motion_copy_cells(m,r,MERGE_MOTION_ABOVE);
        last=m->input+high>MERGE_MOTION_DELAY ? m->input+high-MERGE_MOTION_DELAY : 0;
    }
    m->first=(int)(m->output-m->input);
    m->last=(int)(last-m->input);
}

static inline unsigned merge_motion_count(const struct merge_motion *m) { return (unsigned)(m->last-m->first); }

static inline const unsigned short *merge_motion_source(const struct merge_motion *m,
                                                        const unsigned short *band,int row)
{
    const unsigned stride=NX_IMAGE_WIDTH*m->scale*3;
    if (row<-(int)m->input) row=-(int)m->input;
    if (m->drain && row>=0) row=-1;
    if (row>=0) return band+(unsigned)row*stride;
    return m->kept+(unsigned)(row+(int)merge_motion_kept_rows(m->scale))*stride;
}

/* A raw row of the first frame, mirrored at the ends of the picture as the filter repeats. */
static inline const unsigned short *merge_motion_raw(const struct merge_motion *m,int row)
{
    const int above=(int)(m->input>>(m->scale-1));
    if (row<-above) row=-2*above-row;
    else if (m->drain && row>=0) row=-2-row;
    int at=(int)m->bank+row;
    return m->reference[at<0 ? at+MERGE_MOTION_REFERENCE : at]+NX_IMAGE_LEFT;
}

static inline int merge_motion_abs(int v) { return v<0 ? -v : v; }
static inline int merge_motion_limit(int v) { return v<0 ? 0 : v>MERGE_MOTION_WHITE ? MERGE_MOTION_WHITE : v; }

/* Demosaic the first frame: green along the edges, red and blue by their difference to green.
 * Rows top..top+rows-1 and `columns` columns from x. Its first sample is always red. */
static void merge_motion_demosaic(const struct merge_motion *m,struct merge_motion_tile *t,
                                  int top,unsigned rows,int x,unsigned columns)
{
    for (unsigned y=0;y<rows+6;++y) {
        const unsigned short *from=merge_motion_raw(m,top-3+(int)y)+x-3;
        for (unsigned i=0;i<columns+6;++i) t->raw[y][i]=from[i];
    }
    /* The colour of a position repeats every two rows and columns. */
    const unsigned odd=((unsigned)top^(unsigned)x)&1u,line=(unsigned)top&1u;
    for (unsigned y=0;y<rows+2;++y)
        for (unsigned i=0;i<columns+2;++i) {
            const int *s=&t->raw[y+2][i+2];
            if ((y+i+odd)&1u) {
                t->green[y][i]=*s;
                continue;
            }
            enum { DOWN=sizeof(t->raw[0])/sizeof(t->raw[0][0]) };
            int curveh=2*s[0]-s[-2]-s[2],curvev=2*s[0]-s[-2*DOWN]-s[2*DOWN];
            int h=2*(s[-1]+s[1])+curveh,v=2*(s[-DOWN]+s[DOWN])+curvev;
            int dh=merge_motion_abs(s[-1]-s[1])+merge_motion_abs(curveh);
            int dv=merge_motion_abs(s[-DOWN]-s[DOWN])+merge_motion_abs(curvev);
            t->green[y][i]=2*dh<dv ? (h+2)>>2 : 2*dv<dh ? (v+2)>>2 : (h+v+4)>>3;
        }
    for (unsigned y=0;y<rows;++y)
        for (unsigned i=0;i<columns;++i) {
            int *out=&t->colour[y][3*i];
            const int green=t->green[y+1][i+1];
#define MERGE_DIFFERENCE(dy,dx) (t->raw[y+3+(dy)][i+3+(dx)]-t->green[y+1+(dy)][i+1+(dx)])
            const unsigned blue_row=(y^line)&1u;     /* rows of green and blue */
            int here,other;
            if ((y+i+odd)&1u) {
                int beside=MERGE_DIFFERENCE(0,-1)+MERGE_DIFFERENCE(0,1);
                int above=MERGE_DIFFERENCE(-1,0)+MERGE_DIFFERENCE(1,0);
                here=(beside+1)>>1;
                other=(above+1)>>1;
            } else {
                here=MERGE_DIFFERENCE(0,0);
                other=(MERGE_DIFFERENCE(-1,-1)+MERGE_DIFFERENCE(-1,1)+
                       MERGE_DIFFERENCE(1,-1)+MERGE_DIFFERENCE(1,1)+2)>>2;
            }
#undef MERGE_DIFFERENCE
            out[0]=merge_motion_limit(green+(blue_row ? other : here));
            out[1]=merge_motion_limit(green);
            out[2]=merge_motion_limit(green+(blue_row ? here : other));
        }
}

/* The filters of the first frame that all rows of a tile share. `rows` raw rows are needed. */
static void merge_motion_prepare(const struct merge_motion *m,struct merge_motion_tile *t,unsigned block,
                                 int top,unsigned rows,int sharp)
{
    const unsigned scale=m->scale,width=MERGE_MOTION_BLOCK>>(scale-1);
    merge_motion_demosaic(m,t,top-1,rows+1+scale,(int)(block*width)-1,width+1+scale);
    for (unsigned y=0;y<rows+scale-1;++y) {
        const int *a=t->colour[y],*b=t->colour[y+1],*c=t->colour[y+2];
        int *out=t->low[y];
        for (unsigned i=0;i<3*(width+scale-1);++i)
            out[i]=a[i]+c[i]+a[i+6]+c[i+6]+2*(a[i+3]+c[i+3]+b[i]+b[i+6])+4*b[i+3];
    }
    if (scale==1 || !sharp) return;
    for (unsigned y=0;y<rows+3;++y) {
        const int *s=t->colour[y];
        int *out=t->wide[y];
        for (unsigned i=0;i<width;++i,s+=3,out+=6)
            for (unsigned c=0;c<3;++c) {
                out[c]=16*s[3+c];
                out[3+c]=9*(s[3+c]+s[6+c])-s[c]-s[9+c];
            }
    }
}

/* The average of one period around every raw position of a tile, times 16. Between them both
 * filters are interpolated, which keeps them free of the grid. */
static inline __attribute__((always_inline))
void merge_motion_average(int *restrict out,const unsigned short *const rows[5],unsigned x,unsigned width,
                          unsigned count,unsigned scale)
{
    unsigned column[3*(MERGE_MOTION_BLOCK+6)];
    const unsigned need=scale*(count-1)+2*scale+1;
    if (x>=scale && x-scale+need<=width) {
        const unsigned short *a=rows[0]+3*(x-scale),*b=rows[1]+3*(x-scale),*c=rows[2]+3*(x-scale);
        const unsigned short *d=scale==2 ? rows[3]+3*(x-scale) : 0,*e=scale==2 ? rows[4]+3*(x-scale) : 0;
        for (unsigned i=0;i<3*need;++i)
            column[i]=scale==2 ? a[i]+2u*(b[i]+c[i]+d[i])+e[i] : a[i]+2u*b[i]+c[i];
    } else for (unsigned i=0;i<need;++i) {
        unsigned at=x+i<scale ? 0 : x+i-scale;
        if (at>=width) at=width-1;
        for (unsigned c=0,k=3*at;c<3;++c,++k)
            column[3*i+c]=scale==2 ? rows[0][k]+2u*(rows[1][k]+rows[2][k]+rows[3][k])+rows[4][k] :
                                     rows[0][k]+2u*rows[1][k]+rows[2][k];
    }
    const unsigned *sum=column;
#define MERGE_ACROSS(c) (int)(scale==2 ? (sum[c]+2u*(sum[c+3]+sum[c+6]+sum[c+9])+sum[c+12]+2u)>>2 : \
                                         sum[c]+2u*sum[c+3]+sum[c+6])
    for (unsigned i=0;i<count;++i,sum+=3*scale,out+=3) {
        out[0]=MERGE_ACROSS(0);
        out[1]=MERGE_ACROSS(1);
        out[2]=MERGE_ACROSS(2);
    }
#undef MERGE_ACROSS
}

/* The smooth part of the result: the average, or the first frame where the average is a mixture. */
static void merge_motion_smooth(const struct merge_motion *m,const unsigned short *band,struct merge_motion_tile *t,
                                unsigned block,int top,unsigned rows,unsigned char change[3][6],int single)
{
    const unsigned scale=m->scale,count=(MERGE_MOTION_BLOCK>>(scale-1))+scale-1;
    for (unsigned y=0;y<rows+scale-1;++y) {
        const int row=(int)scale*(top+(int)y);
        const unsigned short *from[5];
        for (unsigned i=0;i<=2*scale;++i) from[i]=merge_motion_source(m,band,row+(int)i-(int)scale);
        int *out=t->base[y];
        if (scale==2) merge_motion_average(out,from,block*MERGE_MOTION_BLOCK,NX_IMAGE_WIDTH*2,count,2);
        else merge_motion_average(out,from,block*MERGE_MOTION_BLOCK,NX_IMAGE_WIDTH,count,1);
        if (!single) continue;
        /* One row below the tile is only for the interpolation. */
        const unsigned at=(unsigned)((row<m->last ? row : m->last-1)+12),part=2*((at-8)&7u)+1;
        unsigned side[6];
        for (unsigned i=0;i<6;++i) side[i]=change[at>>3][i]*(16u-part)+change[(at>>3)+1][i]*part;
        const int *low=t->low[y];
        for (unsigned i=0;i<count;++i,out+=3,low+=3) {
            const unsigned x=scale*i+4,right=2*(x&7u)+1;
            const int share=(int)((side[x>>3]*(16u-right)+side[(x>>3)+1]*right)>>5);
            if (!share) continue;
            out[0]+=(((low[0]<<m->repeated)-out[0])*share+128)>>8;
            out[1]+=(((low[1]<<(m->repeated+1))-out[1])*share+128)>>8;
            out[2]+=(((low[2]<<m->repeated)-out[2])*share+128)>>8;
        }
    }
}

/* One output row from the rows a and b of a filter, times 64. */
static void merge_motion_interpolate(int *restrict out,const int *a,const int *b,unsigned scale)
{
    if (scale==1) {
        for (unsigned i=0;i<3*MERGE_MOTION_BLOCK;++i) out[i]=4*a[i];
        return;
    }
    int r=a[0]+b[0],g=a[1]+b[1],l=a[2]+b[2];
    for (unsigned i=0;i<MERGE_MOTION_BLOCK/2;++i,out+=6) {
        a+=3;
        b+=3;
        int nr=a[0]+b[0],ng=a[1]+b[1],nl=a[2]+b[2];
        out[0]=2*r; out[1]=2*g; out[2]=2*l;
        out[3]=r+nr; out[4]=g+ng; out[5]=l+nl;
        r=nr; g=ng; l=nl;
    }
}

/* One output row of the sharp first frame, times 256. */
static void merge_motion_sharp(struct merge_motion_tile *t,unsigned scale,unsigned y,unsigned half)
{
    int *out=t->full;
    if (scale==1) {
        const int *from=t->colour[y+1]+3;
        for (unsigned i=0;i<3*MERGE_MOTION_BLOCK;++i) out[i]=256*from[i];
        return;
    }
    const int *a=t->wide[y],*b=t->wide[y+1],*c=t->wide[y+2],*d=t->wide[y+3];
    if (half) for (unsigned i=0;i<3*MERGE_MOTION_BLOCK;++i) out[i]=9*(b[i]+c[i])-a[i]-d[i];
    else for (unsigned i=0;i<3*MERGE_MOTION_BLOCK;++i) out[i]=16*b[i];
}

/* The strongest cell among the neighbours, so that the edge of a moving subject is included.
 * Rows -2..0 of cells, and the columns from one before the block to one after it. */
static unsigned merge_motion_widen(const struct merge_motion *m,unsigned plane,unsigned block,
                                   unsigned char out[3][6])
{
    const int cells=(int)(NX_IMAGE_WIDTH*m->scale/8);
    unsigned any=0;
    for (unsigned r=0;r<3;++r) {
        unsigned char top[8];
        for (int i=0;i<8;++i) {
            int at=(int)(4*block)-2+i;
            at=at<0 ? 0 : at>=cells ? cells-1 : at;
            unsigned most=0;
            /* At scale 1 the last row is only used while draining. */
            for (unsigned k=r;k<r+3 && (k<MERGE_MOTION_ABOVE+m->scale || m->drain);++k) {
                /* The other values are only set where something moved. */
                unsigned value=m->cells[MERGE_MOTION_WEIGHT][k][at] ? m->cells[plane][k][at] : 0;
                if (value>most) most=value;
            }
            top[i]=(unsigned char)most;
        }
        for (unsigned i=0;i<6;++i) {
            unsigned most=top[i]>top[i+1] ? top[i] : top[i+1];
            if (top[i+2]>most) most=top[i+2];
            out[r][i]=(unsigned char)most;
            any|=most;
        }
    }
    return any;
}

static int merge_motion_active(const struct merge_motion *m,unsigned block)
{
    unsigned left=block ? block-1 : 0,right=block+1<merge_motion_blocks(m) ? block+1 : block,any=0;
    for (unsigned r=0;r<MERGE_MOTION_ABOVE+(m->drain ? 2 : m->scale);++r)
        any|=m->moved[r][left]|m->moved[r][block]|m->moved[r][right];
    return any!=0;
}

static int merge_motion_all(unsigned char cells[3][6],unsigned rows)
{
    for (unsigned r=0;r<rows;++r)
        for (unsigned i=0;i<6;++i) if (cells[r][i]!=MERGE_MOTION_ONE) return 0;
    return 1;
}

static inline __attribute__((always_inline))
int merge_motion_value(int mean,int full,int low,int sharp,unsigned shift,int only,int detail)
{
    const int white=MERGE_MOTION_WHITE<<shift,half=128>>shift;
    int result=only ? (full+half)>>(8-shift) : (mean+32)>>6;
    if (detail) result+=(((full-4*low+half)>>(8-shift))*sharp+4096)>>13;
    if ((unsigned)result>(unsigned)white) result=result<0 ? 0 : white;
    return result;
}

/* Part of a row with constant steps of the weights. The flags are constants at each call. */
static inline __attribute__((always_inline))
void merge_motion_blend(unsigned short *restrict to,const unsigned short *restrict from,const int *restrict mean,
                        const int *restrict full,const int *restrict low,unsigned pixels,unsigned up,
                        int share,int step,int sharp,int bend,int whole,int only,int detail)
{
    for (unsigned i=0;i<3*pixels;i+=3) {
        int r=merge_motion_value(mean[i],full[i],low[i],sharp,up,only,detail);
        int g=merge_motion_value(mean[i+1],full[i+1],low[i+1],sharp,up+1,only,detail);
        int b=merge_motion_value(mean[i+2],full[i+2],low[i+2],sharp,up,only,detail);
        if (!whole) {
            r=from[i]+(((r-from[i])*share+4096)>>13);
            g=from[i+1]+(((g-from[i+1])*share+4096)>>13);
            b=from[i+2]+(((b-from[i+2])*share+4096)>>13);
            share+=step;
        }
        if (detail) sharp+=bend;
        to[i]=(unsigned short)r;
        to[i+1]=(unsigned short)g;
        to[i+2]=(unsigned short)b;
    }
}

static __attribute__((noinline)) void merge_motion_block(struct merge_motion *m,const unsigned short *band,
                                                         unsigned block,unsigned lane,unsigned short *const *out)
{
    struct merge_motion_tile *t=&m->tile[lane];
    const unsigned scale=m->scale,x=3*block*MERGE_MOTION_BLOCK,n=merge_motion_count(m),up=m->repeated;
    unsigned char planes[MERGE_MOTION_PLANES][3][6];
    if (!merge_motion_widen(m,MERGE_MOTION_WEIGHT,block,planes[MERGE_MOTION_WEIGHT])) {
        for (unsigned r=0;r<n;++r)
            __aeabi_memcpy4(out[r]+x,merge_motion_source(m,band,m->first+(int)r)+x,MERGE_MOTION_BLOCK*6u);
        return;
    }
    const int change=merge_motion_widen(m,MERGE_MOTION_CHANGE,block,planes[MERGE_MOTION_CHANGE])!=0;
    const int detail=merge_motion_widen(m,MERGE_MOTION_DETAIL,block,planes[MERGE_MOTION_DETAIL])!=0;
    /* The first frame alone, as in most branches. Scale 1 uses two rows of cells, except at the end. */
    const unsigned used=scale==2 || m->drain ? 3 : 2;
    const int only=merge_motion_all(planes[MERGE_MOTION_CHANGE],used) && merge_motion_all(planes[MERGE_MOTION_DETAIL],used);
    const int top=scale==2 ? m->first>>1 : m->first;
    const unsigned raws=(unsigned)((scale==2 ? (m->last+1)>>1 : m->last)-top);
    if (change || detail) merge_motion_prepare(m,t,block,top,raws,detail);
    if (!only) merge_motion_smooth(m,band,t,block,top,raws,planes[MERGE_MOTION_CHANGE],change);

    for (unsigned r=0;r<n;++r) {
        const int row=m->first+(int)r;
        const unsigned cell=(unsigned)(row+12)>>3,part=2*((unsigned)(row+4)&7u)+1;
        const unsigned y=(unsigned)((scale==2 ? row>>1 : row)-top),half=scale==2 ? (unsigned)row&1u : 0;
        int base[3*MERGE_MOTION_BLOCK];
        if (!only) merge_motion_interpolate(base,t->base[y],t->base[y+half],scale);
        if (detail) {
            merge_motion_sharp(t,scale,y,half);
            if (!only) merge_motion_interpolate(t->smooth,t->low[y],t->low[y+half],scale);
        }
        const unsigned short *from=merge_motion_source(m,band,row)+x;
        unsigned short *to=out[r]+x;
        const int *mean=base,*full=t->full,*low=t->smooth;
        unsigned char (*w)[6]=planes[MERGE_MOTION_WEIGHT],(*d)[6]=planes[MERGE_MOTION_DETAIL];
        int weight=w[cell][0]*(int)(16u-part)+w[cell+1][0]*(int)part;
        int fine=detail ? d[cell][0]*(int)(16u-part)+d[cell+1][0]*(int)part : 0;
        /* From the centre of one cell to the centre of the next, in steps of 1/16. */
        for (unsigned i=0,k=1;i<MERGE_MOTION_BLOCK;++k) {
            const int next=w[cell][k]*(int)(16u-part)+w[cell+1][k]*(int)part;
            const int then=detail ? d[cell][k]*(int)(16u-part)+d[cell+1][k]*(int)part : 0;
            const unsigned at=2*((i+4)&7u)+1,end=i+(17-at)/2<MERGE_MOTION_BLOCK ? i+(17-at)/2 : MERGE_MOTION_BLOCK;
            int share=16*weight+(next-weight)*(int)at,sharp=16*fine+(then-fine)*(int)at;
            const int step=2*(next-weight),bend=2*(then-fine);
            const unsigned at3=3*i,pixels=end-i;
            i=end;
            /* Most cells need less work than the general case. */
            const int whole=share==MERGE_MOTION_ONE*256 && !step;
            if (only) {
                if (whole) merge_motion_blend(to+at3,from+at3,mean+at3,full+at3,low+at3,pixels,up,share,step,sharp,bend,1,1,0);
                else merge_motion_blend(to+at3,from+at3,mean+at3,full+at3,low+at3,pixels,up,share,step,sharp,bend,0,1,0);
            } else if (sharp || bend) {
                merge_motion_blend(to+at3,from+at3,mean+at3,full+at3,low+at3,pixels,up,share,step,sharp,bend,0,0,1);
            } else if (whole) merge_motion_blend(to+at3,from+at3,mean+at3,full+at3,low+at3,pixels,up,share,step,sharp,bend,1,0,0);
            else merge_motion_blend(to+at3,from+at3,mean+at3,full+at3,low+at3,pixels,up,share,step,sharp,bend,0,0,0);
            weight=next;
            fine=then;
        }
    }
}

/* Write the blocks start..end-1 of the rows of this step to `out`, which must not overlap the
 * strip or the kept rows. Any core may take any blocks, each core with its own lane. */
static void merge_motion_apply(struct merge_motion *m,const unsigned short *band,unsigned start,unsigned end,
                               unsigned lane,unsigned short *const *out)
{
    while (start<end && merge_motion_count(m)) {
        if (merge_motion_active(m,start)) {
            merge_motion_block(m,band,start++,lane,out);
            continue;
        }
        unsigned x=start*MERGE_MOTION_BLOCK;
        do ++start; while (start<end && !merge_motion_active(m,start));
        for (unsigned r=0;r<merge_motion_count(m);++r)
            __aeabi_memcpy4(out[r]+3*x,merge_motion_source(m,band,m->first+(int)r)+3*x,
                            (start*MERGE_MOTION_BLOCK-x)*6u);
    }
}

/* Keep the end of the strip for the next one. A strip of scale 1 is shorter than the kept rows:
 * first move the rows 0..merge_motion_carried-1, then the others in any order. */
static inline unsigned merge_motion_carried(unsigned scale)
{
    return scale==2 ? 0 : MERGE_MOTION_DELAY+1-MERGE_ROWS;
}

static void merge_motion_keep(struct merge_motion *m,const unsigned short *band,unsigned row)
{
    const unsigned stride=NX_IMAGE_WIDTH*m->scale*3,carried=merge_motion_carried(m->scale);
    const unsigned extra=MERGE_ROWS*m->scale+carried-merge_motion_kept_rows(m->scale);
    const unsigned short *from=row<carried ? m->kept+(row+MERGE_ROWS*m->scale)*stride : band+(row-carried+extra)*stride;
    __aeabi_memcpy4(m->kept+row*stride,from,stride*2u);
}

/* After the rows of this step are written and the strip is kept. */
static void merge_motion_next(struct merge_motion *m)
{
    m->output+=merge_motion_count(m);
    if (m->drain) return;
    m->input+=MERGE_ROWS*m->scale;
    m->bank=m->bank+MERGE_ROWS<MERGE_MOTION_REFERENCE ? m->bank+MERGE_ROWS : 0;
    for (unsigned r=0;r<MERGE_MOTION_ABOVE;++r) merge_motion_copy_cells(m,r,r+m->scale);
}

#ifndef Z72_SUBJECT_AF_SLAVE
/* The whole step on one core. The result is behind the kept rows. Returns the output rows.
 * rows is a full strip, or 0 to drain the last rows. */
static unsigned short *merge_motion_result(struct merge_motion *m)
{
    return m->kept+merge_motion_kept_rows(m->scale)*NX_IMAGE_WIDTH*m->scale*3;
}

static unsigned merge_motion_band(struct merge_motion *m,const unsigned short *band,unsigned rows)
{
    const unsigned stride=NX_IMAGE_WIDTH*m->scale*3,blocks=merge_motion_blocks(m);
    unsigned short *out[MERGE_MOTION_ROWS];
    for (unsigned i=0;i<MERGE_MOTION_ROWS;++i) out[i]=merge_motion_result(m)+i*stride;
    if (rows) for (unsigned b=0;b<blocks;++b) merge_motion_weigh(m,band,b);
    merge_motion_join(m,!rows);
    merge_motion_apply(m,band,0,blocks,0,out);
    if (rows) for (unsigned i=0;i<merge_motion_kept_rows(m->scale);++i) merge_motion_keep(m,band,i);
    merge_motion_next(m);
    return merge_motion_count(m);
}
#endif

#endif
