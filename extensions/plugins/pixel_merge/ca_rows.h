/* SPDX-License-Identifier: MIT */
enum {
    MERGE_CA_RADIUS_BITS=12, MERGE_CA_RADIUS_SIZE=1<<MERGE_CA_RADIUS_BITS,
    MERGE_CA_COEFFICIENT_ONE=1<<20, MERGE_CA_MAX_MARGIN=16
};

struct merge_ca_factors { short red,blue; };
struct merge_ca {
    unsigned width,height,stride,margin,capacity,scale;
    unsigned head,input_rows,output_rows;
    int center_x,center_y;       /* Output coordinates in sixteenths of a pixel. */
    struct merge_ca_factors *factors;
    unsigned short *radius_x,*rows;
};

static unsigned merge_ca_radius(int delta,unsigned scale)
{
    /* Q30 reciprocal of half the 8288 x 5520 RAW diagonal. */
    enum { INV_RADIUS=215655 };
    unsigned shift=18+(scale==2u);
    unsigned normalized=(unsigned)(((unsigned long long)merge_abs(delta)*INV_RADIUS+
                                    (1u<<(shift-1)))>>shift);
    return (normalized*normalized+(1u<<19))>>20;
}

static const unsigned short *merge_ca_source(const struct merge_ca *state,unsigned y)
{
    unsigned slot=state->head+state->capacity-(state->input_rows-y);
    if (slot>=state->capacity) slot-=state->capacity;
    return state->rows+slot*state->stride;
}

/* Convert the signed Q20 radial scale and Q4 distance into a Q8 coordinate. */
static inline __attribute__((always_inline))
unsigned merge_ca_coordinate(int pos,int delta,int factor,unsigned maximum)
{
    int source=pos+((factor*delta+32768)>>16);
    if (source<=0) return 0;
    return (unsigned)source>maximum ? maximum : (unsigned)source;
}

static inline __attribute__((always_inline))
unsigned short merge_ca_sample(const unsigned short *const *rows,unsigned first,unsigned channel,
                               unsigned x,unsigned y)
{
    unsigned left=3*(x>>8)+channel,right=3*((x+255)>>8)+channel;
    const unsigned short *a=rows[(y>>8)-first],*b=rows[((y+255)>>8)-first];
    unsigned wx=x&255u,wy=y&255u;
    unsigned top=(256-wx)*a[left]+wx*a[right];
    unsigned bottom=(256-wx)*b[left]+wx*b[right];
    return (unsigned short)(((256-wy)*top+wy*bottom+32768u)>>16);
}

static void merge_ca_row(struct merge_ca *state,unsigned short *output)
{
    unsigned y=state->output_rows++,margin=state->margin;
    unsigned first=y>margin ? y-margin : 0;
    unsigned last=y+margin;
    if (last>=state->height) last=state->height-1;
    const unsigned short *rows[2*MERGE_CA_MAX_MARGIN*2+1];
    for (unsigned i=first;i<=last;++i) rows[i-first]=merge_ca_source(state,i);
    const unsigned short *green=rows[y-first]+1;
    unsigned max_x=(state->width-1)*256,max_y=(state->height-1)*256;
    int dy=(int)(16*y)-state->center_y,dx=-state->center_x;
    unsigned radius_y=merge_ca_radius(dy,state->scale);
    int py=(int)(y*256),px=0;
    for (unsigned x=0;x<state->width;++x,output+=3,green+=3,dx+=16,px+=256) {
        unsigned radius=state->radius_x[x]+radius_y;
        if (radius>=MERGE_CA_RADIUS_SIZE) radius=MERGE_CA_RADIUS_SIZE-1;
        int red=state->factors[radius].red,blue=state->factors[radius].blue;
        unsigned rx=merge_ca_coordinate(px,dx,red,max_x),ry=merge_ca_coordinate(py,dy,red,max_y);
        unsigned bx=merge_ca_coordinate(px,dx,blue,max_x),by=merge_ca_coordinate(py,dy,blue,max_y);
        output[0]=merge_ca_sample(rows,first,0,rx,ry);
        output[1]=*green;
        output[2]=merge_ca_sample(rows,first,2,bx,by);
    }
}

/* Reuse the accumulated band for corrected output. Each output row replaces
 * a row already saved in the ring. Empty input drains one output band. */
static unsigned merge_ca_band(struct merge_ca *state,unsigned short *band,unsigned input)
{
    unsigned output=0,stride=state->stride;
    if (!input) {
        unsigned capacity=MERGE_ROWS*state->scale;
        while (output<capacity && state->output_rows<state->height) {
            merge_ca_row(state,band+output*stride);
            ++output;
        }
        return output;
    }
    for (unsigned i=0;i<input;++i) {
        __aeabi_memcpy4(state->rows+state->head*stride,band+i*stride,stride*2);
        if (++state->head==state->capacity) state->head=0;
        if (++state->input_rows>state->output_rows+state->margin) {
            merge_ca_row(state,band+output*stride);
            ++output;
        }
    }
    return output;
}
