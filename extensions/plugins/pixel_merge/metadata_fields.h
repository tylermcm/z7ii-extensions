/* SPDX-License-Identifier: MIT */
/* The capture fields every merged file carries: written by metadata.h, read back by
 * merged_file.c. */
#ifndef Z72_PIXEL_MERGE_METADATA_FIELDS_H
#define Z72_PIXEL_MERGE_METADATA_FIELDS_H

enum {
    META_MAKE,META_MODEL,META_EXPOSURE,META_APERTURE,META_PROGRAM,
    META_ISO,META_ISO_TYPE,META_REI,META_ISO_SPEED,META_DATE,META_TIME_ZONE,
    META_COMPENSATION,META_METERING,META_LIGHT,META_FLASH,META_FOCAL,META_SUBSECOND,META_EXPOSURE_MODE,
    META_WHITE_BALANCE,META_FOCAL_35,META_LENS_MAKE,META_LENS_MODEL,META_FIELDS
};

static const struct merge_metadata_tag {
    unsigned short tag;
    unsigned char type,size;
} merge_metadata_tags[META_FIELDS]={
    [META_MAKE]={0x010f,2,32}, [META_MODEL]={0x0110,2,32},
    [META_EXPOSURE]={0x829a,5,8}, [META_APERTURE]={0x829d,5,8},
    [META_PROGRAM]={0x8822,3,2}, [META_ISO]={0x8827,3,2},
    [META_ISO_TYPE]={0x8830,3,2}, [META_REI]={0x8832,4,4}, [META_ISO_SPEED]={0x8833,4,4},
    [META_DATE]={0x9003,2,20}, [META_TIME_ZONE]={0x9011,2,7},
    [META_COMPENSATION]={0x9204,10,8}, [META_METERING]={0x9207,3,2},
    [META_LIGHT]={0x9208,3,2}, [META_FLASH]={0x9209,3,2}, [META_FOCAL]={0x920a,5,8},
    [META_SUBSECOND]={0x9291,2,16}, [META_EXPOSURE_MODE]={0xa402,3,2},
    [META_WHITE_BALANCE]={0xa403,3,2}, [META_FOCAL_35]={0xa405,3,2},
    [META_LENS_MAKE]={0xa433,2,64}, [META_LENS_MODEL]={0xa434,2,64}
};

struct merge_metadata_value { unsigned char size,data[64]; };
struct merge_metadata {
    struct merge_metadata_value fields[META_FIELDS];
    unsigned count;
    unsigned char iso_info[14],wb_name[13],focus_mode[7];
};

/* Earlier merges kept PhotographicSensitivity but lost the recommended
 * exposure index. Never treat the Exif overflow sentinel as an ISO. */
static inline void merge_complete_iso(struct merge_metadata *m)
{
    struct merge_metadata_value *type=&m->fields[META_ISO_TYPE],*rei=&m->fields[META_REI];
    const struct merge_metadata_value *field=&m->fields[META_ISO];
    if (field->size!=2) return;
    unsigned iso=field->data[0]+256u*field->data[1];
    if (!iso || iso==65535) return;
    if (!type->size && !m->fields[META_ISO_SPEED].size) {
        type->data[0]=2; type->data[1]=0; type->size=2;
        ++m->count;
    }
    if (!rei->size && type->size==2 && type->data[0]==2 && !type->data[1]) {
        rei->data[0]=field->data[0]; rei->data[1]=field->data[1];
        rei->data[2]=rei->data[3]=0; rei->size=4;
        ++m->count;
    }
    if (m->iso_info[0]) return;
    /* Standard Z 7II third stops. ISOInfo encodes 100 as 60, 12 units/EV.
     * Preserve the camera's bytes for other steps and expanded sensitivities. */
    static const unsigned short stops[]={
        64,80,100,125,160,200,250,320,400,500,640,800,1000,1250,1600,2000,
        2500,3200,4000,5000,6400,8000,10000,12800,16000,20000,25600
    };
    for (unsigned i=0;i<sizeof(stops)/sizeof(*stops);++i) if (iso==stops[i]) {
        for (unsigned j=0;j<sizeof(m->iso_info);++j) m->iso_info[j]=0;
        m->iso_info[0]=m->iso_info[6]=(unsigned char)(52+4*i);
        m->iso_info[1]=m->iso_info[7]=1;
        m->iso_info[2]=m->iso_info[8]=12;
        break;
    }
}

#endif
