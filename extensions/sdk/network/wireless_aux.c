/* SPDX-License-Identifier: MIT */
#include "wireless_aux.h"

#define WORD(a) (*(volatile u32 *)(a))
#define CALL(a,r,...) ((r (*)(__VA_ARGS__))(a))
#define AP_STATE WORD(0xb12007f0u)
#define STA_CONTEXT WORD(0xb1200820u)

volatile u32 wifi_aux_services_enabled;

static int ap_active(void)
{
    u32 state=AP_STATE;
    return state==2 || state==3;
}

u32 z72_aux_network_mode(void)
{
    u32 state=AP_STATE;
    if (!state) return 0;
    return ap_active() ? 1u : (state==6 || STA_CONTEXT) ? 2u : 0u;
}

static void notify(u32 previous,int start)
{
    u32 enabled=wifi_aux_services_enabled;
    if (!enabled) return;
    u32 mode=z72_aux_network_mode();
    for (const struct z72_aux_network_client *const *client=z72_aux_clients;*client;++client)
        if (enabled&(1u<<(client-z72_aux_clients))) (*client)->changed(previous,mode,start);
}

u32 wifi_aux_ap(u32 event,volatile u32 *request)
{
    int start=request[0]!=0xffffffffu;
    u32 result=z72_wifi_aux_ap(event,request);
    notify(0,start && ap_active());
    return result;
}

u32 wifi_aux_sta(u32 event,volatile u32 *request)
{
    u32 context=request[1];
    int start=request[0]!=0xffffffffu && context && !STA_CONTEXT;
    u32 result=z72_wifi_aux_sta(event,request);
    notify(0,start && STA_CONTEXT==context);
    return result;
}

u32 wifi_aux_init(u32 event,volatile u32 *request)
{
    int start=request[0]!=0xffffffffu;
    u32 result=CALL(0xb107149du,u32,u32,volatile u32 *)(event,request);
    notify(0,start);
    return result;
}

u32 wifi_aux_radio_stop(u32 event,volatile u32 *request)
{
    u32 previous=z72_aux_network_mode();
    u32 result=CALL(0xb10715fbu,u32,u32,volatile u32 *)(event,request);
    notify(previous,0);
    return result;
}

u32 wifi_aux_ap_stop(u32 event,volatile u32 *request)
{
    u32 previous=z72_aux_network_mode();
    u32 result=CALL(0xb1071a7du,u32,u32,volatile u32 *)(event,request);
    notify(previous,0);
    return result;
}

u32 z72_main(const void *api)
{
    (void)api;
    return 0;
}
