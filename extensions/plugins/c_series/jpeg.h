/* SPDX-License-Identifier: MIT */
struct surface {
    unsigned short format,stride,uv_stride,columns,rows,width,height,left,top,pad;
    u32 y,uv;
};
static inline void jpeg_params(u32 builder,struct surface *s,u32 address,
                               u32 capacity,u32 quant,u32 *options,u32 *params)
{
    u32 dest[]={(u32)s->width<<16,s->height,address,0};
    u32 request[12]={(u32)s,(u32)dest,capacity,0,0,1,quant<<24,1u<<16};
    for (unsigned i=0;i<6;++i) options[i]=request[4+i];
    ((void (*)(const u32 *,const void *,void *))builder)(request,options,params);
    params[11]=capacity;
    params[12]=0;
}
