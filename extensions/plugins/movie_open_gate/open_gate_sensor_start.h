/* SPDX-License-Identifier: MIT */
#define Z72_OPEN_GATE_SENSOR_START_H

#include "code_copy.h"

enum {
    SENSOR_MODE=0xb18a769cu, SENSOR_PERIOD=0xb2b36684u,
    FPS_NUM=0xb1f5995cu, FPS_DEN=0xb1f59960u,
    SUBMITTED=0xb1887dccu, INPUT_CHANNELS=0x302u,
    STOCK_START=454u, STOCK_HEIGHT=1556u, SENSOR_PREFIX_SIZE=0x2e6
};

static _Alignas(64) u8 sensor_code[2+SENSOR_PREFIX_SIZE];


static int og_sensor_period_matches(const struct og_rate *rate)
{
    const u32 period=WORD(SENSOR_PERIOD);
    return BYTE(SENSOR_MODE+0x5au)==rate->sensor &&
        period>=rate->period-50u && period<=rate->period+50u;
}

static int known_ram(u32 address,u32 bytes)
{
    return !(address&3u) && address>=0xb1800000u && address<=0xb6000000u-bytes &&
        z72_raw_identity_span(address,bytes);
}

static int four_slots(void)
{
    const u32 handle=WORD(0xb26b4ca8u), index=handle&0xffffu;
    if (handle>>16!=0x10u || index>=10u) return 0;
    const u32 entry=0xb1e93ffcu+0x38u*0x10u+4u*(index+1u), arena=WORD(entry);
    return known_ram(arena,20u) && WORD(arena)==handle && WORD(arena+4u)==RAW_FIRST_SLOT &&
        WORD(arena+8u)==RAW_SLOT_COUNT*RAW_SLOT_STRIDE && WORD(arena+12u)==RAW_SLOT_STRIDE &&
        WORD(arena+16u)==RAW_SLOT_COUNT && WORD(entry)==arena && WORD(0xb26b4ca8u)==handle;
}

static u32 packet_address(void)
{
    const u8 expected[]={0x81,0x00,0x07,0x02,0x00,0x01,0xc6,0x01,
                         0x14,0x06,0x10,0x00,0x00,0x0a,0x00,0x00};
    u32 object[5];
    if (CALL(0x103a485du,int,u32,u32 *)(0x50u,object)!=1 || object[3]!=0x16e000u ||
        object[0]!=WORD(0xb18a77a0u) || !object[0] || object[0]>0xffff0000u-0x16e000u) return 0;
    const u32 packet=object[0]+0xc0078u;
    if ((packet&3u) || packet<0xb1800000u || packet>0xb8000000u-sizeof(expected) ||
        !z72_raw_identity_span(packet,sizeof(expected))) return 0;
    for (u32 i=0;i<sizeof(expected);++i) if (BYTE(packet+i)!=expected[i]) return 0;
    return packet+6u;
}

static int build_sensor_shadow(u32 start,u32 alternate,u32 wait)
{
    const u32 native=0x1026c66eu;
    if (copy_code(sensor_code+2,native,SENSOR_PREFIX_SIZE,0x6e88ece6u)) return 0;
    const struct { u32 site, target; } calls[]={
        {0x1026c69au,0x1026c26bu},{0x1026c6acu,0x1026c345u},
        {0x1026c6b6u,0x103610d3u},{0x1026c6dau,0x103610d3u},
        {0x1026c6deu,0x102e9f3bu},{0x1026c6fau,0x1026c26bu},
        {0x1026c704u,wait},{0x1026c70eu,0x103610d3u},{0x1026c71au,wait},
        {0x1026c72eu,start},{0x1026c732u,0x1026c1d5u},
        {0x1026c746u,alternate},{0x1026c758u,0x1026c345u}
    };
    const u32 base=(u32)(sensor_code+2)-native;
    u32 stub=base+0x1026c78cu;
    for (u32 i=0;i<sizeof(calls)/sizeof(calls[0]);++i,stub+=8u)
        write_call(base+calls[i].site,stub,calls[i].target);
    /* Continue with the original task stack and registers. Keep the original
     * literal pool at its copied offsets for the relocated prefix. */
    write_stub(base+0x1026c768u,0x1026c769u);
    clean_code(sensor_code,sizeof(sensor_code));
    sync_code();
    return 1;
}
