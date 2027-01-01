/* SPDX-License-Identifier: MIT */
#include "ca_rows.h"
#include "work_buffer.h"
#include "core/ps_lens.h"

struct merge_ca_profile { int coefficients[2][3]; unsigned present; };

static void merge_ca_read(z72_u32 *file,struct merge_ca_profile *profile)
{
    profile->present=0;
    const unsigned char *outer=nx_entry(nx_scan,0xc7d5);
    if (!outer || nx_u16(outer+2)!=7) return;
    unsigned bytes=nx_u32(outer+4),offset=nx_u32(outer+8);
    unsigned window=bytes<NX_SCAN_BYTES ? bytes : NX_SCAN_BYTES;
    static const unsigned char header[]={'N','i','k','o','n',0,1,1,0,0,'I','I',42,0};
    if (window<24 || offset<8 || offset>file[6] || bytes>file[6]-offset ||
        !nx_read(file,offset,nx_scan,window) || !nx_equal(nx_scan,header,sizeof(header))) return;
    unsigned directory=nx_u32(nx_scan+14);
    if (directory<8 || directory>window-16) return;
    const unsigned char *ifd=nx_scan+10+directory;
    unsigned count=nx_u16(ifd);
    if (count>(window-16-directory)/NX_ENTRY) return;

    const unsigned char *entry=nx_entry((unsigned char *)ifd,7);
    if (!entry || nx_u16(entry+2)!=7) return;
    enum { VALUE_BYTES=88 };
    unsigned size=nx_u32(entry+4),value=nx_u32(entry+8);
    unsigned ifd_end=directory+6+count*NX_ENTRY;
    if (size<VALUE_BYTES || value<ifd_end || value>bytes-10 || size>bytes-10-value) return;
    const unsigned char *data=nx_scan;
    if (value<=window-10 && VALUE_BYTES<=window-10-value) data+=10+value;
    else if (!nx_read(file,offset+10+value,nx_scan,VALUE_BYTES)) return;
    if (!nx_equal(data,(const unsigned char *)"0100",4)) return;

    /* Nikon stores six signed rationals for the red and blue radial scales.
     * The green channel keeps its original coordinates. */
    static const unsigned char fields[2][3]={{44,28,20},{80,64,56}};
    for (unsigned c=0;c<2;++c) {
        for (unsigned term=0;term<3;++term) {
            const unsigned char *p=data+fields[c][term];
            int coefficient=(int)nx_u32(p);
            if (nx_u32(p+4)!=MERGE_CA_COEFFICIENT_ONE || coefficient< -16384 || coefficient>16384) return;
            profile->coefficients[c][term]=coefficient;
        }
    }
    profile->present=1;
}

/* The Viltrox AF 35mm f/1.2 LAB Z reports lateral CA data that do not describe the
 * lens: applied, they leave up to 0.9 px in the corners, as much as no correction. These
 * coefficients, in the same form, were measured on the RAW planes of three f/8 series focused at
 * 2.4 m to 45 m. Each series is within 0.15 px with a fit of the other two. `lens` was found by
 * name: other Viltrox lenses report the same LensID, 2820. */
static void merge_ca_measured(struct merge_ca_profile *profile,const ps_lens_entry *lens)
{
    static const short measured[2][3]={{127,-655,374},{-155,1026,-707}};
    if (!lens || lens->lens_id!=2820u) return;
    for (unsigned c=0;c<2;++c)
        for (unsigned term=0;term<3;++term) profile->coefficients[c][term]=measured[c][term];
    profile->present=1;
}

static int merge_ca_factor(const int coeff[3],unsigned radius2)
{
    int t=(int)radius2;
    int inner=coeff[1]+((coeff[2]*t+(MERGE_CA_RADIUS_SIZE/2))>>MERGE_CA_RADIUS_BITS);
    return coeff[0]+((inner*t+(MERGE_CA_RADIUS_SIZE/2))>>MERGE_CA_RADIUS_BITS);
}

static unsigned merge_ca_init(struct merge_ca *state,const struct merge_ca_profile *profile,
                              struct merge_offset position,unsigned scale,struct z72_buffer *storage)
{
    state->rows=0;
    if (!profile->present) return MERGE_CA_NO_PROFILE;

    unsigned peak=0;
    for (unsigned i=0;i<MERGE_CA_RADIUS_SIZE;++i) {
        unsigned red=merge_abs(merge_ca_factor(profile->coefficients[0],i));
        unsigned blue=merge_abs(merge_ca_factor(profile->coefficients[1],i));
        if (red>peak) peak=red;
        if (blue>peak) peak=blue;
    }
    if (!peak) return MERGE_CA_NO_PROFILE;
    state->width=MERGE_WIDTH*scale;
    state->height=MERGE_HEIGHT*scale;
    state->stride=state->width*3;
    state->scale=scale;
    /* Match the RAW optical center used at merge, translated into our crop. */
    state->center_x=((MERGE_RAW_WIDTH-1)*8-16*(MERGE_LEFT+1)+position.x)*(int)scale;
    state->center_y=((MERGE_RAW_HEIGHT-1)*8-16*(MERGE_TOP+1)+position.y)*(int)scale;
    unsigned far=merge_abs(state->center_y);
    unsigned lower=merge_abs((int)((state->height-1)*16)-state->center_y);
    if (lower>far) far=lower;
    unsigned margin=(unsigned)(((unsigned long long)peak*far+(1u<<24)-1)>>24);
    if (margin>MERGE_CA_MAX_MARGIN*scale) return MERGE_CA_RANGE;
    state->margin=margin;
    state->capacity=2*margin+1;
    state->head=state->input_rows=state->output_rows=0;

    unsigned lookup_bytes=MERGE_CA_RADIUS_SIZE*sizeof(*state->factors)+state->width*sizeof(*state->radius_x);
    unsigned bytes=lookup_bytes+state->capacity*state->stride*sizeof(*state->rows);
    if (!z72_buffer_acquire(storage,bytes,Z72_LOCAL_ONLY)) return MERGE_CA_NO_MEMORY;
    state->factors=(void *)storage->data;
    state->radius_x=(unsigned short *)(state->factors+MERGE_CA_RADIUS_SIZE);
    state->rows=state->radius_x+state->width;
    for (unsigned i=0;i<MERGE_CA_RADIUS_SIZE;++i) {
        state->factors[i].red=(short)merge_ca_factor(profile->coefficients[0],i);
        state->factors[i].blue=(short)merge_ca_factor(profile->coefficients[1],i);
    }
    merge_ca_prepare(state);
    for (unsigned x=0;x<state->width;++x)
        state->radius_x[x]=(unsigned short)merge_ca_radius((int)(16*x)-state->center_x,scale);
    return MERGE_CA_APPLIED;
}
