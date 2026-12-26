/* SPDX-License-Identifier: MIT */
#include "subject_af_face.h"
#include "subject_af_face_frame.h"
#include "subject_af.h"

typedef z72_u32 u32;
#define WORD(a) (*(volatile u32 *)(a))
#define BYTE(a) (*(const volatile unsigned char *)(a))
#define HALF(a) (*(const volatile uint16_t *)(a))

enum {
    FACE_STAGE=0x10271bd5u, ANIMAL_STAGE=0x10271d31u,
    SLOT_200=0xb186b1acu, SLOT_203=0xb186bdacu, SLOT_204=0xb186cac4u, SLOT_206=0xb186d6e8u,
    FRAME_OWNER=0xb25ef020u
};
typedef void (*supplement_fn)(u32 job,u32 focus,u32 area);
static supplement_fn supplements[Z72_FACE_ANIMALS+1];

static u32 property(u32 id) { return ((u32 (*)(u32))0x1063c7d5u)(id); }

static unsigned face_subject(u32 focus,u32 area)
{
    u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    if (WORD(0xb25519b8u) || (menu>=1u && menu<=3u) || (playback>=1u && playback<=3u) ||
        !z72_subject_af_focus_supported(focus) ||
        (area!=Z72_SUBJECT_AF_AUTO && area!=Z72_SUBJECT_AF_WIDE) || z72_subject_af_custom_mode()) return 0;
    return property(area==Z72_SUBJECT_AF_WIDE ? Z72_SUBJECT_AF_WIDE_SUBJECT : Z72_SUBJECT_AF_AUTO_SUBJECT);
}

u32 z72_face_area(u32 focus,unsigned subject)
{
    u32 area=property(Z72_SUBJECT_AF_AREA);
    return face_subject(focus,area)==subject ? area : 0;
}

const unsigned char *z72_face_input(u32 job,u32 area,struct z72_subject_af_roi *roi)
{
    u32 frame=WORD(job+0x180u),image=WORD(job+0xdcu);
    if (z72_face_frame_status(job,frame,WORD(FRAME_OWNER),image,area)!=ASSOC_NO_RESULT) return 0;
    u32 orientation=WORD(job+0x1b8u);
    if (orientation>=8u || WORD(0xb186acc0u+4u*orientation) ||
        !z72_subject_af_roi_get(area,roi) ||
        (area==Z72_SUBJECT_AF_WIDE &&
         !z72_subject_af_contains(roi,HALF(job+0x19au),HALF(job+0x19cu)))) return 0;
    return (const unsigned char *)image;
}

void z72_face_write(u32 job,unsigned x,unsigned y,unsigned width,unsigned height)
{
    volatile uint16_t *entry=(volatile uint16_t *)(job+Z72_FACE_ENTRIES);
    for (unsigned i=0;i<28u;++i) entry[i]=0;
    entry[0]=x;
    entry[1]=y;
    entry[2]=width;
    entry[3]=height;
    entry[6]=1000u;
    entry[7]=1u;
    entry[8]=1u;
}

static u32 run_stage(u32 job,u32 native,unsigned first_subject)
{
    u32 status=((u32 (*)(u32))native)(job);
    u32 focus=property(Z72_SUBJECT_AF_FOCUS),area=property(Z72_SUBJECT_AF_AREA);
    unsigned subject=face_subject(focus,area);
    if (subject>=first_subject && subject<=Z72_FACE_ANIMALS) {
        supplement_fn supplement=__atomic_load_n(&supplements[subject],__ATOMIC_ACQUIRE);
        if (supplement) supplement(job,focus,area);
    }
    return status;
}

static u32 face_stage(u32 job) { return run_stage(job,FACE_STAGE,Z72_FACE_PEOPLE); }
static u32 animal_stage(u32 job) { return run_stage(job,ANIMAL_STAGE,Z72_FACE_ANIMALS); }

int z72_face_stage_ready(unsigned subject)
{
    if (WORD(SLOT_200)!=FACE_STAGE || WORD(SLOT_203)!=FACE_STAGE ||
        WORD(0x10271bd4u)!=0x4ff0e92du || WORD(0x10271bd8u)!=0x68404604u) return 0;
    return subject!=Z72_FACE_ANIMALS ||
        (WORD(SLOT_204)==ANIMAL_STAGE && WORD(SLOT_206)==ANIMAL_STAGE &&
         WORD(0x10271d30u)==0x4604b5f0u && WORD(0x10271d34u)==0xb0876840u);
}

void z72_face_stage_register(unsigned subject,supplement_fn supplement)
{
    __atomic_store_n(&supplements[subject],supplement,__ATOMIC_RELEASE);
    if (WORD(SLOT_200)==FACE_STAGE) {
        __atomic_store_n(&WORD(SLOT_200),(u32)face_stage,__ATOMIC_RELEASE);
        __atomic_store_n(&WORD(SLOT_203),(u32)face_stage,__ATOMIC_RELEASE);
    }
    if (subject==Z72_FACE_ANIMALS) {
        __atomic_store_n(&WORD(SLOT_204),(u32)animal_stage,__ATOMIC_RELEASE);
        __atomic_store_n(&WORD(SLOT_206),(u32)animal_stage,__ATOMIC_RELEASE);
    }
}
