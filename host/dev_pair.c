/* SPDX-License-Identifier: MIT */
#include "dev_pair.h"
#include "card_read.h"
#include "extension_settings.h"
#include "slave_peer.h"
#include "stage.h"

typedef z72_u32 u32;
#define NATIVE(a,result,...) ((result (*)(__VA_ARGS__))(a))
#define WORD(a) (*(volatile u32 *)(a))

enum {
    PAIR_MAGIC=0x5032375au, BOOT_MAGIC=0x4432375au, FILE_MAX=4u<<20,
    RELEASE_MAGIC=0x5232375au, RELEASE_LOADED=11,
    FS_MISSING=0x043a0084u, COMMAND_SLOT=0xb188b778u, COMMAND_NATIVE=0x10463a41u,
    TABLE_CACHE=0xb2a4e220u, TRANSPORT=0xb18118b4u, USB=0xb1811968u
};

static char drive;
static u32 trial_id,active_id,main_result,chain;
static int command_installed;
enum { MODE_ON=1, RESET_UPLOAD=2 };
static u32 mode;
static int valid_mode(u32 value) { return value<=1; }
static struct extension_settings_file config=Z72_EXTENSION_SETTINGS("DEVMODE",0x4d443237u,valid_mode);
static struct extension_settings_file release_config=Z72_EXTENSION_SETTINGS("USBREL",RELEASE_MAGIC,0);
static u32 release_at_boot;
static int install_usb(void);

int z72_dev_mode_enabled(void)
{
    return (__atomic_load_n(&mode,__ATOMIC_ACQUIRE)&MODE_ON)!=0;
}

int z72_dev_usb_active(void)
{
    /* Only the PTP task owns the transfer and any open files. */
    const u32 state=__atomic_fetch_and(&mode,MODE_ON,__ATOMIC_ACQ_REL);
    if (state&RESET_UPLOAD) z72_stage_abort();
    return (state&MODE_ON)!=0;
}

int z72_dev_mode_save(u32 value)
{
    if (value==(u32)z72_dev_mode_enabled()) return 1;
    if (value && !install_usb()) return 0;
    if (!extension_settings_save(&config,value)) return 0;
    if (value) __atomic_fetch_or(&mode,MODE_ON,__ATOMIC_RELEASE);
    else __atomic_store_n(&mode,RESET_UPLOAD,__ATOMIC_RELEASE);
    return 1;
}

static void path_for(char *out,const char *suffix)
{
    *out++=drive;
    const char *directory=":\\Z72DEV\\";
    while (*directory) *out++=*directory++;
    while ((*out++=*suffix++)) {}
}

static int missing(const char *path)
{
    u32 file[10];
    for (u32 i=0;i<10;++i) ((volatile u32 *)file)[i]=0;
    NATIVE(0x104d3c01u,void,u32 *,const char *)(file,path);
    u32 status=NATIVE(0x104d3c05u,u32,u32 *,u32,u32)(file,0,0);
    if (status==FS_OK) card_close(file);
    return status==FS_MISSING;
}

static int remove_if_present(const char *path)
{
    return !NATIVE(0x105beb81u,u32,const char *)(path) || missing(path);
}

static void pair_path(char *path,u32 id)
{
    const char hex[]="0123456789ABCDEF";
    char name[13];
    for (unsigned i=0;i<8;++i) name[i]=hex[(id>>(28u-4u*i))&15u];
    name[8]='.';
    name[9]='P';
    name[10]='A';
    name[11]='K';
    name[12]=0;
    path_for(path,name);
}

static int open_pair(u32 id,struct z72_dev_pair *pair)
{
    pair_path(pair->path,id);
    u32 file[10];
    _Alignas(64) u32 header[16];
    if (!card_open(file,pair->path)) return 0;
    u32 bytes=file[6];
    int read=!file[7] && card_read(file,header,sizeof(header),Z72_PAIR_HEADER,0);
    if (!card_close(file) || !read || header[0]!=PAIR_MAGIC || header[1]!=1 ||
        header[2]<128u || header[2]>FILE_MAX || header[3]<128u || header[3]>FILE_MAX ||
        bytes!=Z72_PAIR_HEADER+header[2]+header[3]) return 0;
    pair->id=id;
    pair->main_bytes=header[2];
    pair->slave_bytes=header[3];
    return 1;
}

static int valid_release(const u32 *record,u32 count)
{
    return count==2 && record[0]!=Z72_DEV_RELEASE_LEGACY && record[0]!=record[1];
}

static void read_release(u32 *record)
{
    if (!extension_settings_load_record(&release_config,record,2,valid_release)) {
        record[0]=Z72_DEV_RELEASE_LEGACY;
        record[1]=0;
    }
}

static int root_pair(u32 remove)
{
    char main_file[]="A:\\Z72MAIN.BIN",slave_file[]="A:\\Z72SMAIN.BIN";
    main_file[0]=slave_file[0]=drive;
    if (remove) {
        int main_removed=remove_if_present(main_file);
        return remove_if_present(slave_file) && main_removed;
    }
    return !missing(main_file) || !missing(slave_file);
}

z72_u32 z72_dev_release_at_boot(void)
{
    return release_at_boot;
}

char z72_dev_release_drive(void)
{
    return drive;
}

int z72_dev_open_release(u32 id,struct z72_dev_pair *pair)
{
    return open_pair(id,pair);
}

static u32 read_trial(const char *path)
{
    u32 file[10];
    _Alignas(64) u32 record[16];
    if (!card_open(file,path)) return 0;
    int read=!file[7] && file[6]==12 && card_read(file,record,sizeof(record),12,1);
    if (!card_close(file) || !read || record[0]!=BOOT_MAGIC || record[1]!=~record[2]) return 0;
    return record[1];
}

static int queue_trial(const char *path,u32 id)
{
    struct z72_dev_pair pair;
    if (!id || !open_pair(id,&pair) || !missing(path)) return 0;
    char temporary[Z72_PAIR_PATH_BYTES];
    path_for(temporary,"NEXT.TMP");
    if (!remove_if_present(temporary)) return 0;
    int handle=NATIVE(0x105beb2bu,int,const char *,u32)(temporary,0);
    if (handle<0) return 0;
    _Alignas(64) u32 record[3]={BOOT_MAGIC,id,~id};
    publish(record,sizeof(record));
    struct { u32 kind; void *data; u32 bytes; } request={1,record,sizeof(record)};
    u32 actual=0;
    u32 written=NATIVE(0x105bea79u,u32,int,void *,u32,u32 *)(handle,&request,sizeof(record),&actual);
    u32 closed=NATIVE(0x105be9ddu,u32,int)(handle);
    if (!written && actual==sizeof(record) && !closed && read_trial(temporary)==id &&
        !NATIVE(0x105beb5bu,u32,const char *,const char *)(temporary,path)) return 1;
    remove_if_present(temporary);
    return 0;
}

void z72_dev_boot_init(u32 slot)
{
    drive=slot ? 'B' : 'A';
    extension_settings_init();
    mode=extension_settings_module_drive()==drive && extension_settings_select(&config)==1;
    u32 record[2];
    read_release(record);
    release_at_boot=record[0];
    extension_settings_finish_startup();
}

int z72_dev_take_trial(struct z72_dev_pair *pair)
{
    char marker[Z72_PAIR_PATH_BYTES];
    path_for(marker,"NEXT.ID");
    u32 id=read_trial(marker);
    if (!id || !remove_if_present(marker) || !z72_dev_mode_enabled()) return 0;
    trial_id=id;
    return open_pair(id,pair);
}

void z72_dev_boot_result(u32 trial,u32 active,u32 result)
{
    if (trial) trial_id=trial;
    active_id=active;
    main_result=result;
}

int z72_dev_boot_control(u32 action,u32 id,u32 *status)
{
    char marker[Z72_PAIR_PATH_BYTES];
    path_for(marker,"NEXT.ID");
    if ((action==Z72_DEV_SELECT && !queue_trial(marker,id)) ||
        (action==Z72_DEV_ROLLBACK && !remove_if_present(marker))) return 0;
    status[0]=BOOT_MAGIC;
    status[1]=1;
    status[2]=(unsigned char)drive;
    status[3]=read_trial(marker);
    status[4]=trial_id;
    status[5]=active_id;
    status[6]=main_result;
    status[7]=z72_slave_peer_image()!=0;
    return 1;
}

int z72_dev_release_control(u32 action,u32 expected,u32 id,u32 *status)
{
    if (extension_settings_module_drive()!=drive) return 0;
    u32 record[2];
    read_release(record);
    char marker[Z72_PAIR_PATH_BYTES],previous[Z72_PAIR_PATH_BYTES];
    path_for(marker,"NEXT.ID");
    int queued=!missing(marker);
    int slave_ready=z72_slave_peer_image()!=0;
    int main_ready=main_result==RELEASE_LOADED;
    int cleanup=record[1] && record[1]!=Z72_DEV_RELEASE_LEGACY;
    if (cleanup) {
        pair_path(previous,record[1]);
        cleanup=!missing(previous);
    }
    if (action!=Z72_DEV_RELEASE_STATUS) {
        if (queued || active_id || expected!=record[0]) return 0;
        if (action==Z72_DEV_RELEASE_INSTALL || action==Z72_DEV_RELEASE_REMOVE) {
            if (record[0]!=release_at_boot) return 0;
            if (action==Z72_DEV_RELEASE_INSTALL) {
                struct z72_dev_pair pair;
                if (cleanup || (!record[0] && root_pair(0)) || !id ||
                    id==Z72_DEV_RELEASE_LEGACY || id==record[0] || !open_pair(id,&pair)) return 0;
            } else {
                if (!record[0] || (cleanup && !remove_if_present(previous))) return 0;
                cleanup=0;
            }
            record[1]=record[0];
            record[0]=id;
            if (!extension_settings_save_record(&release_config,record,2,valid_release)) return 0;
            if (record[1] && record[1]!=Z72_DEV_RELEASE_LEGACY) {
                pair_path(previous,record[1]);
                cleanup=1;
            }
        } else if (action==Z72_DEV_RELEASE_CLEAN) {
            /* Keep the previous pair until the new pair has started on both E6s. */
            if (record[0]!=release_at_boot || (record[0] && !(main_ready && slave_ready))) return 0;
            if (cleanup && !remove_if_present(previous)) return 0;
            if (!record[0] && !root_pair(1)) return 0;
            cleanup=0;
        } else if (action!=Z72_DEV_RELEASE_RESTART || record[0]==release_at_boot) return 0;
    }
    if (!record[0] && root_pair(0)) cleanup=1;
    status[0]=RELEASE_MAGIC;
    status[1]=1;
    status[2]=(unsigned char)drive;
    status[3]=record[0];
    status[4]=release_at_boot;
    status[5]=queued;
    status[6]=active_id;
    status[7]=(u32)main_ready | ((u32)slave_ready<<1) | ((u32)cleanup<<2) |
        ((u32)(record[0]==Z72_DEV_RELEASE_LEGACY && root_pair(0))<<3);
    return 1;
}

static void command(void *task,u32 events)
{
    const int enabled=z72_dev_usb_active();
    const u32 *packet=0;
    int usb=WORD(TRANSPORT)==USB;
    if (enabled && usb && (events&8u)) packet=NATIVE(0x1063c3c9u,const u32 *,void)();
    if (!usb || (events&0x10182u) || (packet && packet[1]==((0x1003u<<16)|1u))) z72_stage_abort();
    const void *operation=packet ? z72_stage_operation(packet[1]) : 0;
    if (!operation) {
        NATIVE(chain,void,void *,u32)(task,events);
        return;
    }
    u32 saved=WORD(TABLE_CACHE);
    WORD(TABLE_CACHE)=(u32)operation;
    NATIVE(COMMAND_NATIVE,void,void *,u32)(task,events);
    if (WORD(TABLE_CACHE)==(u32)operation) WORD(TABLE_CACHE)=saved;
}

static int install_usb(void)
{
    u32 previous=WORD(COMMAND_SLOT);
    if (!previous || !z72_stage_install()) return 0;
    /* A trial GDB module may wrap this callback after it has been installed. */
    if (command_installed) return 1;
    chain=previous;
    command_installed=__atomic_compare_exchange_n(&WORD(COMMAND_SLOT),&previous,(u32)command,0,
                                                   __ATOMIC_RELEASE,__ATOMIC_RELAXED);
    return command_installed;
}

void z72_dev_usb_start(const void *fallback_rows)
{
    if (z72_dev_mode_enabled() && !install_usb()) __atomic_store_n(&mode,0,__ATOMIC_RELEASE);
    z72_dev_menu_install(fallback_rows);
}
