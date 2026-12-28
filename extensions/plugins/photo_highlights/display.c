/* SPDX-License-Identifier: MIT */
#include "highlights.h"
#include "frame_producers.h"
#include "lcd_presets.h"
#include "live_frame.h"

#define WORD(a) (*(volatile z72_u32 *)(a))
#define BYTE(a) (*(volatile unsigned char *)(a))
#define CALL(a, result, ...) ((result (*)(__VA_ARGS__))(a))

/* Display-task results used by the GUI and frame producers. Zero means
 * unconfigured, otherwise the word is one plus the packed preferences. */
static z72_u32 applied[2],objects[2];
static z72_u32 live_settings(void)
{
    z72_u32 value=zebra_settings();
    if (!(value&3u)) return value;
    int overlays=z72_lcd_preset_overlays();
    return overlays==Z72_LCD_NATIVE || (overlays&Z72_LCD_HIGHLIGHTS) ? value : value&~3u;
}
static int matches(z72_u32 output,z72_u32 value)
{
    return __atomic_load_n(&applied[output==4],__ATOMIC_ACQUIRE)==value+1;
}

static int ram(z72_u32 p,z72_u32 bytes)
{
    return !(p&3u) && p>=0xb0000000u && p<=0xc0000000u-bytes;
}

static int zebra_packet_apply(volatile z72_u32 *data,z72_u32 mode,z72_u32 command,
                                 z72_u32 pattern,z72_u32 threshold);
static z72_u32 zebra_evf_message[7],zebra_evf_payload[26],zebra_evf_key;
static volatile z72_u32 zebra_evf_pending,zebra_evf_generation,zebra_evf_applied_generation;
/* The first acknowledgement enables LCD restoration after EVF use. */
static volatile z72_u32 zebra_evf_completed;

static inline z72_u32 zebra_photo_output(void)
{
    z72_u32 output=WORD(0xb181d3a4u)&7u;
    z72_u32 target=BYTE(0xb180854cu);
    return (output==1 && target==0) || (output==4 && target==1) ? output : 0;
}

static inline z72_u32 zebra_command_output(z72_u32 command)
{
    z72_u32 family=command&0xffffff00u;
    /* The native EVF command decoder ends at 0x1E; LCD also has 0x1F. */
    return family==0x42060000u ? 1u :
           family==0x42062000u && (command&255u)<=0x1eu ? 4u : 0u;
}

static inline z72_u32 zebra_photo_context(z72_u32 mode)
{
    if (mode) return 2;
    z72_u32 output=zebra_photo_output();
    if (!output) return 3;
    z72_u32 menu=BYTE(0xb1824f0cu),playback=BYTE(0xb1828174u);
    z72_u32 op=BYTE(0xb202be70u);
    /* Normal photo GUI scenes differ from the renderer target byte:
     * rear LCD uses scene 0, while the electronic viewfinder uses scene 2. */
    if (BYTE(0xb181da91u)!=(output==4 ? 2u : 0u) || BYTE(0xb1821b18u) ||
        (op!=0 && op!=2 && op!=5) || BYTE(0xb202c016u) ||
        WORD(0xb181dabcu) || (menu>=1 && menu<=3) ||
        (playback>=1 && playback<=3)) return 4;
    return 0;
}

static void zebra_evf_ack(z72_u32 command,z72_u32 generation)
{
    (void)command;
    __atomic_store_n(&zebra_evf_applied_generation,generation,__ATOMIC_RELEASE);
    __atomic_store_n(&zebra_evf_completed,1,__ATOMIC_RELEASE);
    __atomic_store_n(&zebra_evf_pending,0,__ATOMIC_RELEASE);
}

/* Only our owned asynchronous packet may be dropped after a mode transition.
 * Ordinary native packets retain their original handler and acknowledgement. */
int zebra_packet_cancel(const void *message)
{
    if (message!=zebra_evf_message) return 0;
    z72_u32 output=zebra_command_output(zebra_evf_message[4]);
    if (zebra_photo_output()==output && !zebra_photo_context(WORD(0xb25519b8u)) &&
        matches(output,live_settings()) && (output!=1 || !z72_lcd_first_frame_pending())) return 0;
    __atomic_store_n(&zebra_evf_pending,0,__ATOMIC_RELEASE);
    return 1;
}

/* An output switch need not produce a native highlight packet. Queue one
 * owned request without the native GUI driver's completion wait. After EVF
 * use, restore LCD parameters on return to the shared renderer. The display
 * task converts each request only while its photo output still matches. */
static void zebra_evf_request(void)
{
    z72_u32 mode=WORD(0xb25519b8u);
    z72_u32 output=zebra_photo_output();
    z72_u32 value=live_settings(),pattern=value&3u,threshold=value>>2;
    if (!output || (output==1 && z72_lcd_preset_overlays()==Z72_LCD_NATIVE &&
        !__atomic_load_n(&zebra_evf_completed,__ATOMIC_ACQUIRE)) ||
        zebra_photo_context(mode)) {
        zebra_evf_key=0; return;
    }
    if (output==1 && z72_lcd_first_frame_pending()) return;
    z72_u32 key=(output<<8)+(pattern<<4)+threshold;
    if (key!=zebra_evf_key) { zebra_evf_key=key; ++zebra_evf_generation; }
    z72_u32 state=WORD(0xb1808580u);
    if ((state&3u) || state<0xb0000000u || state>0xc0000000u-0x26cu ||
        (BYTE(0xb1d178dcu)!=3 && BYTE(0xb1d178dcu)!=4) ||
        BYTE(state+0x268)>4) return;
    if (!pattern && !WORD(state+0x28) && !WORD(state+0x1c) &&
        !WORD(state+0x24)) return;
    if (__atomic_load_n(&zebra_evf_applied_generation,__ATOMIC_ACQUIRE)==zebra_evf_generation &&
        matches(output,value) &&
        WORD(state+0x28)==(pattern!=0) &&
        (!pattern || BYTE(state+0x88)==(output==4 ? 2u : 0u))) return;
    /* A settled request needs no object lookup. Revalidate before queuing any
     * new request, including restoration after a native state change. */
    z72_u32 object=CALL(0x1068cf07u,z72_u32,z72_u32,z72_u32,z72_u32)(0,output,0);
    if ((object&3u) || object<0xb0000000u || object>0xc0000000u-0x84u ||
        BYTE(object+0x80)) return;
    if (__atomic_exchange_n(&zebra_evf_pending,1,__ATOMIC_ACQ_REL)) return;
    for (z72_u32 i=0;i<7;++i) zebra_evf_message[i]=0;
    for (z72_u32 i=0;i<26;++i) zebra_evf_payload[i]=0;
    zebra_evf_message[3]=(z72_u32)zebra_evf_ack;
    zebra_evf_message[4]=output==4 ? 0x42062007u : 0x42060007u;
    zebra_evf_message[5]=(z72_u32)zebra_evf_payload;
    zebra_evf_message[6]=zebra_evf_generation;
    __asm__ volatile("dmb sy" ::: "memory");
    z72_u32 result=CALL(0x10446995u,z72_u32,void *)(zebra_evf_message);
    if (result) {
        __atomic_store_n(&zebra_evf_pending,0,__ATOMIC_RELEASE);
    }
}

/* These callbacks precede the native metadata copy into the live source queues.
 * Change the frame template only during the original callback, then restore it. */
static volatile z72_u32 zebra_producer_busy;
/* Check the parameters installed for this output before touching any frame
 * gate. The photo and video paths share this state in the native renderer. */
static int frame_enabled(z72_u32 output,z72_u32 state)
{
    z72_u32 value=live_settings();
    return (value&3u) && matches(output,value) && ram(state,0x8cu) &&
        WORD(state+0x28)==1 && BYTE(state+0x88)==(output==4 ? 2u : 0u) &&
        (output!=1 || !z72_lcd_first_frame_pending());
}

static int stream_ready(z72_u32 state)
{
    z72_u32 phase=BYTE(0xb1d178dcu);
    return ram(state,0x26cu) && (phase==3 || phase==4) && BYTE(state+0x268)<=4;
}

static int cached_object_ready(z72_u32 output)
{
    z72_u32 object=__atomic_load_n(&objects[output==4],__ATOMIC_ACQUIRE);
    return ram(object,0x84u) && !BYTE(object+0x80);
}

static z72_u32 zebra_producer(z72_frame_fn next,z72_u32 context,z72_u32 a,z72_u32 b,z72_u32 c)
{
    if (!(live_settings()&3u) || __atomic_exchange_n(&zebra_producer_busy,1,__ATOMIC_ACQUIRE))
        return next(context,a,b,c);
    z72_u32 changed=0,output=zebra_photo_output(),state=WORD(0xb1808580u);
    if (!zebra_photo_context(WORD(0xb25519b8u)) && frame_enabled(output,state) &&
        stream_ready(state) && cached_object_ready(output) && ram(context,0x78u) &&
        !WORD(context+4) && !BYTE(context+0x74)) {
        z72_u32 work=WORD(context+0xc);
        if (ram(work,0x148u)) {
            z72_u32 image=WORD(work+0x144);
            if (ram(image,0x46cu) && !WORD(image+0x468)) {
                changed=image+0x468;
                WORD(changed)=1;
                __asm__ volatile("dmb sy" ::: "memory");
            }
        }
    }
    z72_u32 result=next(context,a,b,c);
    if (changed && WORD(changed)==1) {
        WORD(changed)=0;
        __asm__ volatile("dmb sy" ::: "memory");
    }
    __atomic_store_n(&zebra_producer_busy,0,__ATOMIC_RELEASE);
    return result;
}

static void zebra_source_update(void)
{
    if (zebra_photo_context(WORD(0xb25519b8u))) return;
    z72_u32 output=zebra_photo_output(),state=WORD(0xb1808580u);
    z72_u32 root=output==4 ? 0xb1d6ad3cu : 0xb1d697dcu;
    z72_u32 active=BYTE(root+0x5d8);
    if (!frame_enabled(output,state) || !stream_ready(state) || !cached_object_ready(output) ||
        WORD(root+0xc)!=8 || !active || active>2) return;
    for (z72_u32 i=0;i<11;++i) {
        z72_u32 source=WORD(root+(i<8 ? 0x10+i*4 : 0x714+(i-8)*4));
        if (source<root+0xf8 || source>=root+0x538 || (source-root-0xf8)%0x88u) continue;
        if (!WORD(source+0x68)) WORD(source+0x68)=1;
    }
}

/* Deferred display events consume the queued image, not the earlier batch entry.
 * Keep its gate enabled before the original consumer can disable the hardware. */
static void zebra_pending_update(void)
{
    if (zebra_photo_context(WORD(0xb25519b8u))) return;
    z72_u32 output=zebra_photo_output();
    z72_u32 state=WORD(0xb1808580u);
    if (!ram(state,0x558u) || !frame_enabled(output,state) || !stream_ready(state)) return;
    z72_u32 object=CALL(0x1068cf07u,z72_u32,z72_u32,z72_u32,z72_u32)(0,output,0);
    if ((object&3u) || object<0xb0000000u || object>0xc0000000u-0x84u ||
        BYTE(object+0x80)) return;
    z72_u32 pending=WORD(0xb1d0da48u);
    if (ram(pending,0x34u) && !WORD(pending+0x30)) WORD(pending+0x30)=1;
    if (BYTE(state+0x51c)==1 && !BYTE(state+0x520) && !WORD(state+0x554))
        WORD(state+0x554)=1;
}

/* The native image consumer copies descriptor+0x30 to its per-frame gate,
 * independently of the highlight parameters carried by command 0x07. */
static void zebra_frame_update(const volatile z72_u32 *msg)
{
    if (zebra_photo_context(WORD(0xb25519b8u))) return;
    z72_u32 output=zebra_photo_output();
    if (!frame_enabled(output,WORD(0xb1808580u))) return;
    z72_u32 batch=msg[5];
    if (!ram(batch,8)) return;
    z72_u32 count=WORD(batch),entries=WORD(batch+4);
    if (!count || count>5 || !ram(entries,count*8u)) return;
    for (z72_u32 i=0;i<count;++i) {
        if ((WORD(entries+i*8)&255u)!=0) continue;
        z72_u32 descriptor=WORD(entries+i*8+4);
        if (!ram(descriptor,0x34u) || WORD(descriptor+0x30)>1) continue;
        z72_u32 object=CALL(0x1068cf07u,z72_u32,z72_u32,z72_u32,z72_u32)(0,output,0);
        if (ram(object,0x84u) && !BYTE(object+0x80)) WORD(descriptor+0x30)=1;
    }
}

/* The parameter receiver only marks its state dirty. Photo live view can keep
 * running without another metadata update to consume that state. Apply the
 * native decision in the same display task after its original handler returns. */
static void zebra_commit(z72_u32 state,z72_u32 result)
{
    z72_u32 output=zebra_photo_output();
    if (result!=1 || !output) return;
    z72_u32 phase=BYTE(0xb1d178dcu);
    z72_u32 format=BYTE(state+0x268);
    if ((phase!=3 && phase!=4) || format>4) return;
    z72_u32 enabled=WORD(state+0x28);
    if (enabled>1) return;
    if (live_settings()&3u) {
        if (!frame_enabled(output,state)) return;
        z72_u32 object=CALL(0x1068cf07u,z72_u32,z72_u32,z72_u32,z72_u32)(0,output,0);
        if ((object&3u) || object<0xb0000000u || object>0xc0000000u-0x84u ||
            BYTE(object+0x80)) return;
        WORD(state+0x20)=1;
    } else if (enabled) return;
    if (!WORD(state+0x24) &&
        WORD(state+0x1c)==enabled) return;

    CALL(0x10448251u,z72_u32,z72_u32)(format);
}

/* Commit a parameter change only after the secondary task consumed it. */
void zebra_packet_complete(z72_u32 command,z72_u32 result)
{
    z72_u32 output=zebra_command_output(command);
    if (!output || output!=zebra_photo_output()) return;
    z72_u32 local=command-(output==4 ? 0x2000u : 0u);
    if (local!=0x42060007u && local!=0x42060004u && local!=0x42060005u) return;
    if (output==1 && z72_lcd_first_frame_pending()) return;
    z72_u32 mode=WORD(0xb25519b8u);
    if (zebra_photo_context(mode)) return;
    z72_u32 state=WORD(0xb1808580u);
    if (ram(state,0x26cu)) zebra_commit(state,result);
}

/* Preserve the message and completion callback. Both LCD and EVF packets
 * arrive on the secondary display task; the primary task handles HDMI. */
void zebra_packet_update(enum z72_display_channel channel,void *message)
{
    if (channel!=Z72_DISPLAY_SECONDARY) return;

    z72_u32 address=(z72_u32)message;
    if (!ram(address,24)) return;
    const volatile z72_u32 *msg=message;
    z72_u32 command=msg[4];
    z72_u32 output=zebra_command_output(command);
    z72_u32 local=command-(output==4 ? 0x2000u : 0u);
    z72_u32 selected=output && output==zebra_photo_output();
    if (selected && (local==0x4206001eu || local==0x4206001fu)) {
        zebra_source_update();
        zebra_pending_update(); return;
    }
    if (selected && (local==0x42060004u || local==0x42060005u)) {
        zebra_frame_update(msg); return;
    }
    if (command!=0x42060007u && command!=0x42062007u) return;
    z72_u32 mode=WORD(0xb25519b8u);
    if (mode) return;
    z72_u32 menu=BYTE(0xb1824f0cu);
    if (menu>=1 && menu<=3) return;
    z72_u32 payload=msg[5];
    if (!ram(payload,100)) return;
    volatile z72_u32 *data=(volatile z72_u32 *)payload;
    z72_u32 enabled=data[0];
    if (enabled>1) return;

    z72_u32 value=live_settings();
    int ok=zebra_packet_apply(data,mode,command,value&3u,value>>2);
    __atomic_store_n(&applied[output==4],ok ? value+1 : 0,__ATOMIC_RELEASE);
}

/* Native 36-byte highlight request. Only live-view output state is changed. */
struct z72_zebra_request {
    z72_u32 enabled;
    unsigned char reserved[2];
    unsigned short first[4], second[4];
    unsigned short padding;
    z72_u32 horizontal, vertical;
    unsigned char pattern[2], tail[2];
};
_Static_assert(sizeof(struct z72_zebra_request)==36,"Highlight request size");

static inline void z72_zebra_make(struct z72_zebra_request *request,
                                 z72_u32 output,z72_u32 pattern,z72_u32 threshold)
{
    static const unsigned short levels[]={255,248,235,224,213,202,191,180};
    unsigned short value=threshold<8 ? levels[threshold] : 248;
    for (z72_u32 i=0;i<sizeof(*request);++i) ((volatile unsigned char *)request)[i]=0;
    request->enabled=pattern==1 || pattern==2;
    request->first[0]=request->second[0]=255;
    request->first[1]=request->second[1]=value;
    request->first[2]=output==4 ? 13 : 15;
    request->second[2]=15;
    request->first[3]=request->second[3]=5;
    request->horizontal=request->vertical=4;
    request->pattern[0]=request->pattern[1]=pattern==1 ? 0 : pattern==2 ? 1 : 2;
}

/* Called only while an existing LCD/EVF highlight packet is being dispatched.
 * The native converter reads tables and writes this task's temporary buffer;
 * it neither queues a request nor waits for a graphics completion. */
static int zebra_packet_apply(volatile z72_u32 *data,z72_u32 mode,z72_u32 command,
                                 z72_u32 pattern,z72_u32 threshold)
{
    if (mode) return 0;
    z72_u32 output=zebra_command_output(command);
    if (!output || output!=zebra_photo_output()) return 0;
    z72_u32 context=zebra_photo_context(mode);
    if (context || (output==1 && z72_lcd_first_frame_pending())) return 0;

    __atomic_store_n(&objects[output==4],0,__ATOMIC_RELEASE);
    if (pattern>2 || threshold>7) return 0;
    if (!pattern) { data[0]=0; return 1; }
    z72_u32 object=CALL(0x1068cf07u,z72_u32,z72_u32,z72_u32,z72_u32)(0,output,0);

    __atomic_store_n(&objects[output==4],object,__ATOMIC_RELEASE);
    if ((object&3u) || object<0xb0000000u || object>0xc0000000u-0x84u) return 0;
    if (BYTE(object+0x80)) return 0;
    z72_u32 palette=CALL(0x1068f3efu,z72_u32,z72_u32,z72_u32)(1,0);

    /* The native getter supplies a mapped display address, not a heap pointer. */
    if (!palette || (palette&3u)) return 0;
    struct z72_zebra_request request;
    z72_u32 converted[25];
    for (z72_u32 i=0;i<25;++i) ((volatile z72_u32 *)converted)[i]=0;
    z72_zebra_make(&request,output,pattern,threshold);
    CALL(0x10578921u,void,void *,const void *,z72_u32)(converted,&request,output);
    for (z72_u32 i=1;i<25;++i) data[i]=converted[i];
    __asm__ volatile("dmb sy" ::: "memory");
    data[0]=converted[0];
    return 1;
}

void zebra_install(void) { z72_frame_producers_bind(zebra_producer); }

void zebra_live(void)
{
    z72_frame_producers_refresh();
    zebra_evf_request();
}
