/* SPDX-License-Identifier: MIT */
#ifndef Z72_USB_FILE_PROTOCOL_H
#define Z72_USB_FILE_PROTOCOL_H

enum { PATH_PART=5, FILE_RANGE, DIRECTORY, FILE_CHUNK=65536,
       LOG_OK=0, LOG_ABSENT, LOG_IO, LOG_FULL, LOG_BUSY };
struct log_reply {
    u32 magic,version,status,action,index,kind,total,offset;
    u32 total_high,offset_high,count,more,reserved[4];
    unsigned char data[FILE_CHUNK+64];
};

#endif
