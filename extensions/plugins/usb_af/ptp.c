/* SPDX-License-Identifier: MIT */
#include "usb_af.h"

typedef z72_u32 u32;
#define NATIVE(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define WORD(a) (*(volatile u32 *)(a))
#define LOAD(a) __atomic_load_n(&(a),__ATOMIC_ACQUIRE)
#define STORE(a,b) __atomic_store_n(&(a),b,__ATOMIC_RELEASE)

enum {
    USB_EXCHANGE=0x94e0, USB_PTP_OK=0x2001, USB_BAD_PARAMETER=0x201d, USB_INCOMPLETE=0x2007,
    USB_COMMAND_SLOT=0xb188b778u, USB_COMMAND_NATIVE=0x10463a41u,
    USB_TABLE_CACHE=0xb2a4e220u, USB_TRANSPORT=0xb18118b4u, USB_DEVICE=0xb1811968u,
    USB_NONE=0, USB_ACCEPTED, USB_EXPIRED, USB_INVALID, USB_BUSY, USB_MISS
};
enum {
    USB_FRESH_MS=180, USB_MAX_MS=500, PATCH_CHECK_MS=75,
    FACE_WIDTH=Z72_SUBJECT_AF_WIDTH, FACE_HEIGHT=Z72_SUBJECT_AF_HEIGHT,
    PATCH_SIDE=8, PATCH_PIXELS=PATCH_SIDE*PATCH_SIDE, PATCH_RADIUS=8, PATCH_ERROR=8*PATCH_PIXELS
};

static _Alignas(64) struct {
    u32 magic,version,width,height,tick,age,keys,status;
    u32 idle,active,held,applied_tick,applied_age;
    u32 left,top,right,bottom,focus,area;
    unsigned char pixels[FACE_WIDTH*FACE_HEIGHT];
} usb_frame;
enum { USB_HEADER_BYTES=__builtin_offsetof(__typeof__(usb_frame),pixels) };
_Static_assert(USB_HEADER_BYTES==76,"PTP v2 frame header");

/* PTP task owns the exported frame. AF and display read the bounded result under the lock. */
static struct z72_subject_af_frame exported;
static struct {
    u32 epoch,tick,focus,checked_at;
    struct z72_subject_af_hit hit;
    struct z72_subject_af_box box;
    unsigned char patch[PATCH_PIXELS];
    int valid,matchable,checked,dx,dy;
} latest;
static u32 result_lock,disconnected=1;
static u32 candidates_200,candidates_203,candidates_held,applied_tick,applied_age;

static u32 buttons(void)
{
    return (!!NATIVE(0x1022cfa7u,u32,u32)(0x18u))|((!!NATIVE(0x1022cfa7u,u32,u32)(0x5au))<<1);
}

/* Keep the v2 detector's rectangular source patch so stale boxes can follow
 * the held frame briefly even when a new USB inference has not arrived. */
static int sample_patch(const unsigned char *image,const struct z72_subject_af_box *box,unsigned rows,unsigned char *samples)
{
    unsigned left=box->x-box->width/2,top=box->y-box->height/2;
    if (left+box->width>=FACE_WIDTH || top+box->height>=rows) return 0;
    unsigned low=255,high=0;
    for (unsigned y=0;y<PATCH_SIDE;++y) {
        const unsigned char *row=image+(top+(2*y+1)*box->height/(2*PATCH_SIDE))*FACE_WIDTH;
        for (unsigned x=0;x<PATCH_SIDE;++x) {
            unsigned col=left+(2*x+1)*box->width/(2*PATCH_SIDE);
            unsigned value=(row[col]+row[col+1]+row[FACE_WIDTH+col]+row[FACE_WIDTH+col+1]+2u)>>2;
            *samples++=value;
            if (value<low) low=value;
            if (value>high) high=value;
        }
    }
    return high-low>=16;
}

struct patch_match { unsigned error; int dx,dy; };

static void compare_patch(const unsigned char *image,unsigned rows,int dx,int dy,struct patch_match *best)
{
    if (dx < -PATCH_RADIUS || dx > PATCH_RADIUS || dy < -PATCH_RADIUS || dy > PATCH_RADIUS) return;
    const struct z72_subject_af_box *box=&latest.box;
    int left=(int)(box->x-box->width/2)+dx,top=(int)(box->y-box->height/2)+dy;
    if (left<0 || top<0) return;
    const struct z72_subject_af_box moved={left+box->width/2,top+box->height/2,box->width,box->height};
    unsigned char samples[PATCH_PIXELS];
    if (!sample_patch(image,&moved,rows,samples)) return;
    unsigned difference=0;
    for (unsigned i=0;i<PATCH_PIXELS;++i) {
        int delta=(int)samples[i]-latest.patch[i];
        difference+=delta<0 ? -delta : delta;
    }
    if (difference<best->error) *best=(struct patch_match){difference,dx,dy};
}

static struct patch_match match_patch(const unsigned char *image,unsigned rows)
{
    struct patch_match best={~0u,0,0};
    if (latest.checked && (latest.dx || latest.dy)) {
        compare_patch(image,rows,latest.dx,latest.dy,&best);
        if (best.error<=2*PATCH_PIXELS) return best;
    }
    compare_patch(image,rows,0,0,&best);
    if (best.error<=2*PATCH_PIXELS) return best;
    for (int y=-PATCH_RADIUS;y<=PATCH_RADIUS;y+=4)
        for (int x=-PATCH_RADIUS;x<=PATCH_RADIUS;x+=4)
            if (x || y) compare_patch(image,rows,x,y,&best);
    for (int step=2;step;step/=2) {
        int x=best.dx,y=best.dy;
        for (int dy=-step;dy<=step;dy+=step)
            for (int dx=-step;dx<=step;dx+=step)
                if (dx || dy) compare_patch(image,rows,x+dx,y+dy,&best);
    }
    return best;
}

static int read_hit(u32 epoch,u32 tick,const unsigned char *image,const struct z72_subject_af_roi *roi,
                    struct z72_subject_af_hit *hit,u32 *source_tick)
{
    if (LOAD(disconnected) || __atomic_exchange_n(&result_lock,1,__ATOMIC_ACQUIRE)) return 0;
    u32 age=tick-latest.tick;
    int valid=latest.valid && latest.epoch==epoch && age<=USB_MAX_MS && z72_af_focus(z72_af_bank())==latest.focus;
    if (valid) {
        *hit=latest.hit;
        if (age>USB_FRESH_MS) {
            if (image && latest.matchable) {
                struct patch_match match=match_patch(image,z72_subject_af_luma_rows(epoch));
                latest.checked=match.error<=PATCH_ERROR;
                latest.dx=match.dx;
                latest.dy=match.dy;
                latest.checked_at=tick;
            }
            valid=latest.checked && tick-latest.checked_at<=PATCH_CHECK_MS;
            if (valid) {
                if (latest.dx) hit->x=z72_subject_af_fraction((int)latest.box.x+latest.dx,FACE_WIDTH);
                if (latest.dy) hit->y=z72_subject_af_fraction((int)latest.box.y+latest.dy,FACE_HEIGHT);
            }
        }
        valid=valid && z72_subject_af_contains(roi,(u32)hit->x*FACE_WIDTH>>16,(u32)hit->y*FACE_HEIGHT>>16);
        if (valid && source_tick) *source_tick=latest.tick;
    }
    STORE(result_lock,0);
    return valid && !LOAD(disconnected);
}

static void note_candidate(u32 id,u32 tick,u32 source_tick,int af_on)
{
    __atomic_add_fetch(id==0x203u ? &candidates_203 : &candidates_200,1,__ATOMIC_RELAXED);
    if (id==0x203u && af_on) __atomic_add_fetch(&candidates_held,1,__ATOMIC_RELAXED);
    if (LOAD(applied_tick)!=source_tick) {
        STORE(applied_age,tick-source_tick);
        STORE(applied_tick,source_tick);
    }
}

__attribute__((visibility("hidden"))) const struct z72_subject_af_detector usb_detector={
    .read=read_hit,.preview_candidates=1,.candidate_applied=note_candidate
};

static void reply(const u32 *packet,unsigned code,unsigned phase)
{
    NATIVE(0x1063c4fdu,void,const u32 *,unsigned,unsigned,const void *,unsigned)(packet,code,0,0,phase);
}

static int prepare(u32 context,const u32 *packet)
{
    (void)context;
    if (packet[0]==12 || packet[0]==16 || packet[0]==32) return 1;
    reply(packet,USB_BAD_PARAMETER,2);
    return 0;
}

static unsigned submit(const u32 *packet,u32 tick)
{
    if (packet[0]==12) return USB_NONE;
    struct z72_subject_af_roi roi;
    if (!packet[3] || packet[3]!=exported.tick || tick-exported.tick>USB_MAX_MS ||
        !z72_subject_af_frame_current(&exported,&roi)) return USB_EXPIRED;
    int found=packet[0]==32;
    struct z72_subject_af_hit hit={0};
    struct z72_subject_af_box box={0};
    if (found) {
        if ((packet[4]|packet[5]|packet[6]|packet[7])>65535u) return USB_INVALID;
        hit=(struct z72_subject_af_hit){packet[4],packet[5],packet[6],packet[7]};
        if (!z72_subject_af_make_box(&hit,FACE_WIDTH,FACE_HEIGHT,&box) ||
            !z72_subject_af_contains(&exported.roi,box.x,box.y) ||
            !z72_subject_af_contains(&roi,box.x,box.y)) return USB_INVALID;
    }
    if (__atomic_exchange_n(&result_lock,1,__ATOMIC_ACQUIRE)) return USB_BUSY;
    if (!z72_subject_af_current(exported.epoch)) {
        STORE(result_lock,0);
        return USB_EXPIRED;
    }
    latest.epoch=exported.epoch;
    latest.tick=exported.tick;
    latest.focus=exported.focus;
    latest.hit=hit;
    latest.box=box;
    latest.valid=found;
    latest.checked=0;
    latest.matchable=found && sample_patch(usb_frame.pixels,&box,z72_subject_af_luma_rows(exported.epoch),latest.patch);
    STORE(disconnected,0);
    STORE(result_lock,0);
    return found ? USB_ACCEPTED : USB_MISS;
}

static void disconnect(void)
{
    exported.tick=0;
    STORE(disconnected,1);
}

static int exchange(u32 context,const u32 *packet)
{
    (void)context;
    usb_frame.status=submit(packet,z72_subject_af_tick());
    usb_frame.magic=0x4255325au;
    usb_frame.version=2;
    usb_frame.width=FACE_WIDTH;
    usb_frame.height=FACE_HEIGHT;
    usb_frame.tick=usb_frame.age=0;
    usb_frame.keys=buttons();
    usb_frame.idle=LOAD(candidates_200);
    usb_frame.active=LOAD(candidates_203);
    usb_frame.held=LOAD(candidates_held);
    usb_frame.applied_tick=LOAD(applied_tick);
    usb_frame.applied_age=LOAD(applied_age);
    usb_frame.left=usb_frame.top=usb_frame.right=usb_frame.bottom=0;
    u32 bank=z72_af_bank();
    usb_frame.focus=z72_af_focus(bank);
    usb_frame.area=z72_af_area(bank);
    unsigned length=USB_HEADER_BYTES;
    if (z72_subject_af_take_frame(&usb_detector,usb_frame.pixels,&exported,&usb_frame.age,USB_MAX_MS)) {
        usb_frame.tick=exported.tick;
        usb_frame.left=exported.roi.left;
        usb_frame.top=exported.roi.top;
        usb_frame.right=exported.roi.right;
        usb_frame.bottom=exported.roi.bottom;
        usb_frame.focus=exported.focus;
        usb_frame.area=exported.area;
        length+=sizeof(usb_frame.pixels);
    }
    for (unsigned offset=0;offset<length;offset+=32) {
        const unsigned char *line=(const unsigned char *)&usb_frame+offset;
        __asm__ volatile("mcr p15,0,%0,c7,c10,1" :: "r"(line) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
    struct { unsigned length; const void *data; } part={length,&usb_frame};
    int sent=NATIVE(0x1063c5fdu,int,const u32 *,const void *,unsigned,int)(packet,&part,1,2000);
    if (!sent) disconnect();
    reply(packet,sent ? USB_PTP_OK : USB_INCOMPLETE,sent ? 0 : 1);
    return 1;
}

static const struct {
    u32 opcode,phase,context,before;
    int (*prepare)(u32,const u32 *);
    int (*execute)(u32,const u32 *);
    u32 init;
} operation={USB_EXCHANGE,1,0,0,prepare,exchange,0};

static void command(void *task,u32 events)
{
    const u32 *packet=0;
    if ((events&8u) && WORD(USB_TRANSPORT)==USB_DEVICE)
        packet=NATIVE(0x1063c3c9u,const u32 *,void)();
    if ((events&0x182u) || (packet && (packet[1]>>16)==0x1003u)) disconnect();
    if (packet && packet[1]==((USB_EXCHANGE<<16)|1u) && z72_subject_af_active(&usb_detector)) {
        /* The native dispatcher still validates the session and transaction. */
        u32 previous=WORD(USB_TABLE_CACHE),entry=(u32)&operation;
        WORD(USB_TABLE_CACHE)=entry;
        NATIVE(USB_COMMAND_NATIVE,void,void *,u32)(task,events);
        if (WORD(USB_TABLE_CACHE)==entry) WORD(USB_TABLE_CACHE)=previous;
        return;
    }
    NATIVE(USB_COMMAND_NATIVE,void,void *,u32)(task,events);
}

/* The developer manager installs after the features and chains the
 * existing command handler. Register before it wraps the native slot.
 * Starting the detector still requires the user to select an area. */
static u32 registered;
void z72_usb_af_install(void)
{
    u32 expected=USB_COMMAND_NATIVE;
    if (!LOAD(registered) &&
        (__atomic_compare_exchange_n(&WORD(USB_COMMAND_SLOT),&expected,(u32)command,0,
                                     __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE) || expected==(u32)command))
        STORE(registered,1);
}

int z72_usb_af_prepare(void)
{
    z72_usb_af_install();
    return LOAD(registered) && z72_subject_af_prepare();
}
