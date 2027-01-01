/* SPDX-License-Identifier: MIT */
#ifndef Z72_BANK_FILE_H
#define Z72_BANK_FILE_H

/* One write of a two-bank index: fill a new temporary file in the extension
 * directory, let the caller read it back, then rename it over the older bank. */
#include "card_read.h"
#include "extension_settings.h"

/* name is a five-character stem followed by "000". */
static inline int bank_open_temp(char path[Z72_SETTINGS_PATH_BYTES],const char *name)
{
    char *digits=extension_settings_path(path,name,"TMP")+5;
    for (z72_u32 i=0;i<1000;++i) {
        digits[0]='0'+i/100;
        digits[1]='0'+i/10%10;
        digits[2]='0'+i%10;
        z72_u32 file[10]={0};
        Z72_CARD_CALL(0x104d3c01u,void,z72_u32 *,const char *)(file,path);
        z72_u32 status=Z72_CARD_CALL(0x104d3c05u,z72_u32,z72_u32 *,z72_u32,z72_u32)(file,0,0);
        if (status==0x043a0084u) return Z72_CARD_CALL(0x105beb2bu,int,const char *,z72_u32)(path,0);
        if (status!=FS_OK || !card_close(file)) break;
    }
    return -1;
}

static inline void bank_discard(const char *temp)
{
    Z72_CARD_CALL(0x105beb81u,z72_u32,const char *)(temp);
}

/* cache is the cache-line rounded size of the buffer holding data. */
static inline int bank_write_temp(char temp[Z72_SETTINGS_PATH_BYTES],const char *name,
                                  void *data,z72_u32 bytes,z72_u32 cache)
{
    int file=bank_open_temp(temp,name);
    if (file<0) return 0;
    struct { z72_u32 kind; void *buffer; z72_u32 capacity; } request={1,data,bytes};
    z72_u32 actual=0;
    publish(data,cache);
    z72_u32 status=Z72_CARD_CALL(0x105bea79u,z72_u32,int,void *,z72_u32,z72_u32 *)(file,&request,bytes,&actual);
    z72_u32 closed=Z72_CARD_CALL(0x105be9ddu,z72_u32,int)(file);
    if (!status && !closed && actual==bytes) return 1;
    bank_discard(temp);
    return 0;
}

static inline int bank_commit(const char *temp,const char *path,int replace)
{
    if (replace && Z72_CARD_CALL(0x105beb81u,z72_u32,const char *)(path)) return 0;
    return !Z72_CARD_CALL(0x105beb5bu,z72_u32,const char *,const char *)(temp,path);
}

#endif
