/* SPDX-License-Identifier: MIT */
#include "ftp.h"
#include "card_read.h"
#include "extension_settings.h"

#define FTP_CALL Z72_CARD_CALL
static _Alignas(64) unsigned char card_buffer[576];

static int options_valid(u32 word)
{
    return !(word&~(u32)(FTP_PROFILE_MASK|FTP_LARGE|FTP_LEGACY_JPEG_ONLY|FTP_OVERWRITE|FTP_FORMAT_MASK)) &&
        (word&FTP_PROFILE_MASK)<FTP_CONFIGS;
}
static struct extension_settings_file preferences=Z72_EXTENSION_SETTINGS("FTPDEV",0x31505446u,options_valid);
static u32 options;

u32 ftp_options(void) { return __atomic_load_n(&options,__ATOMIC_ACQUIRE); }

u32 ftp_types(void) { return FTP_TYPES_ALL^((ftp_options()&FTP_FORMAT_MASK)>>FTP_FORMAT_SHIFT); }

u32 ftp_catalog_formats(void)
{
    u32 types=ftp_types();
    /* JPEG and NEF use bits zero and one; MOV and MP4 use five and six. */
    return (types&(FTP_TYPE_JPEG|FTP_TYPE_NEF))|((types&(FTP_TYPE_MOV|FTP_TYPE_MP4))<<3);
}

int ftp_save_options(u32 next)
{
    if (next==ftp_options()) return 1;
    if (!extension_settings_save(&preferences,next)) return 0;
    __atomic_store_n(&options,next,__ATOMIC_RELEASE);
    return 1;
}

void ftp_load_settings(void)
{
    int value=extension_settings_select(&preferences);
    u32 loaded=value<0 ? FTP_LARGE : (u32)value;
    if (loaded&FTP_LEGACY_JPEG_ONLY)
        loaded=(loaded&~(u32)FTP_LEGACY_JPEG_ONLY)|(FTP_TYPE_NEF<<FTP_FORMAT_SHIFT);
    __atomic_store_n(&options,loaded,__ATOMIC_RELEASE);
}

static int endpoint(const char *p,struct ftp_request *request)
{
    for (z72_u32 field=0;field<5;++field) {
        z72_u32 limit=field<4 ? 255u : 65535u, value=0;
        if (*p<'0' || *p>'9') return 0;
        do {
            value=10u*value+(z72_u32)(*p++-'0');
            if (value>limit) return 0;
        } while (*p>='0' && *p<='9');
        if (field<4) {
            if (*p++!=(field==3 ? ':' : '.')) return 0;
            request->ip[field]=(unsigned char)value;
        } else {
            if (*p || !value || !request->ip[0] || request->ip[0]>=224 ||
                request->ip[0]==127) return 0;
            request->port=value;
        }
    }
    return 1;
}

enum { FTP_CONFIG_MISSING, FTP_CONFIG_INVALID, FTP_CONFIG_VALID };

static int read_config(struct ftp_config *config,const char *config_path)
{
    z72_u32 file[10];
    if (!card_open(file,config_path)) return FTP_CONFIG_MISSING;
    z72_u32 size=file[6];
    int ok=size && size<=512 && !file[7] && card_read(file,card_buffer,sizeof(card_buffer),size,1);
    if (!card_close(file) || !ok) return FTP_CONFIG_INVALID;

    char *fields[]={config->address,config->user,config->password};
    const z72_u32 limits[]={sizeof(config->address),sizeof(config->user),sizeof(config->password)};
    z72_u32 pos=0;
    for (z72_u32 i=0;i<3u;++i) {
        if (pos>=size) return FTP_CONFIG_INVALID;
        z72_u32 n=0;
        while (pos<size && card_buffer[pos]!='\n' && card_buffer[pos]!='\r') {
            unsigned char c=card_buffer[pos++];
            if (c<32 || c>126 || n+1>=limits[i]) return FTP_CONFIG_INVALID;
            fields[i][n++]=(char)c;
        }
        if (!n && i!=2) return FTP_CONFIG_INVALID;
        fields[i][n]=0;
        if (pos<size && card_buffer[pos]=='\r') ++pos;
        if (pos<size && card_buffer[pos++]!='\n') return FTP_CONFIG_INVALID;
    }
    config->folder[0]=0;
    /* An optional tagged line specifies the server directory. */
    if (size-pos>=4 && card_buffer[pos]=='C' && card_buffer[pos+1]=='W' &&
        card_buffer[pos+2]=='D' && card_buffer[pos+3]==':') {
        z72_u32 length=0;
        pos+=4;
        while (pos<size && card_buffer[pos]!='\r' && card_buffer[pos]!='\n') {
            unsigned char c=card_buffer[pos++];
            if (c<32 || c>126 || length+1u>=sizeof(config->folder)) return FTP_CONFIG_INVALID;
            config->folder[length++]=(char)c;
        }
        config->folder[length]=0;
    }
    return FTP_CONFIG_VALID;
}

static void ftp_copy_field(char *out,const char *in)
{
    while ((*out++=*in++)) {}
}

int ftp_config_request(struct ftp_request *request,const struct ftp_config *config)
{
    if (!endpoint(config->address,request)) return 0;
    ftp_copy_field(request->user,config->user);
    ftp_copy_field(request->password,config->password);
    ftp_copy_field(request->folder,config->folder);
    return 1;
}

int ftp_address_valid(const char *address)
{
    struct ftp_request request;
    return endpoint(address,&request);
}

const char *ftp_profile_name(u32 profile)
{
    static const char *const names[]={"FTPDEVP1.CFG","FTPDEVP2.CFG","FTPDEVP3.CFG"};
    return profile<FTP_CONFIGS ? names[profile] : "";
}

static int read_valid_profile(struct ftp_config *config,const char *path)
{
    return read_config(config,path)==FTP_CONFIG_VALID && ftp_address_valid(config->address);
}

int ftp_read_profile(struct ftp_config *config,u32 profile)
{
    static const char *const legacy[FTP_CONFIGS][2]={
        {"A:\\Z72FTP.CFG","A:\\Z72FTP.BAK"},
        {"A:\\Z72FTP2.CFG","A:\\Z72FTP2.BAK"},
        {"A:\\Z72FTP3.CFG","A:\\Z72FTP3.BAK"}
    };
    const char drive=extension_settings_module_drive();
    if (!drive || profile>=FTP_CONFIGS) return 0;
    char path[Z72_SETTINGS_PATH_BYTES];
    extension_settings_path(path,ftp_profile_name(profile),"CFG");
    if (read_valid_profile(config,path)) return 1;
    extension_settings_path(path,ftp_profile_name(profile),"BAK");
    if (read_valid_profile(config,path)) return 1;

    /* Root files are a read-only fallback on the module's card. */
    for (u32 i=0;i<2;++i) {
        ftp_copy_field(path,legacy[profile][i]);
        path[0]=drive;
        if (read_valid_profile(config,path)) return 1;
    }
    return 0;
}

int ftp_write_profile(const struct ftp_config *config,u32 profile)
{
    if (profile>=FTP_CONFIGS || !config->user[0] ||
        !extension_settings_directory_ready(extension_settings_module_drive())) return 0;
    char path[Z72_SETTINGS_PATH_BYTES],temp[Z72_SETTINGS_PATH_BYTES],backup[Z72_SETTINGS_PATH_BYTES];
    const char *name=ftp_profile_name(profile);
    extension_settings_path(path,name,"CFG");
    extension_settings_path(temp,name,"TMP");
    extension_settings_path(backup,name,"BAK");
    _Alignas(64) char data[256];
    const char *fields[]={config->address,config->user,config->password,config->folder};
    const u32 sizes[]={sizeof(config->address),sizeof(config->user),sizeof(config->password),sizeof(config->folder)};
    u32 count=0,actual=0;
    for (u32 i=0;i<4;++i) {
        if (i==3) {
            if (!fields[i][0]) break;
            ftp_copy_field(data+count,"CWD:");
            count+=4;
        }
        u32 n=0;
        for (;n<sizes[i] && fields[i][n];++n) {
            unsigned char c=(unsigned char)fields[i][n];
            if (c<32 || c>126) return 0;
            data[count++]=(char)c;
        }
        if (n==sizes[i]) return 0;
        data[count++]='\r';
        data[count++]='\n';
    }
    if (!ftp_address_valid(config->address)) return 0;
    int handle=FTP_CALL(0x105beb2bu,int,const char *,u32)(temp,0);
    if (handle<0) return 0;
    u32 (*remove)(const char *)=FTP_CALL(0x105beb81u,u32,const char *);
    u32 (*rename)(const char *,const char *)=FTP_CALL(0x105beb5bu,u32,const char *,const char *);
    struct { u32 kind; void *buffer; u32 capacity; } request={1,data,count};
    publish(data,sizeof(data));
    u32 wrote=FTP_CALL(0x105bea79u,u32,int,void *,u32,u32 *)(handle,&request,count,&actual);
    u32 closed=FTP_CALL(0x105be9ddu,u32,int)(handle);
    if (wrote || closed || actual!=count) goto failed;
    u32 file[10];
    if (!card_open(file,temp)) goto failed;
    int verified=file[6]==count && !file[7] && card_read(file,card_buffer,sizeof(card_buffer),count,1);
    if (!card_close(file) || !verified) goto failed;
    for (u32 i=0;i<count;++i)
        if ((unsigned char)data[i]!=card_buffer[i]) goto failed;

    int moved=0;
    if (card_open(file,path)) {
        if (!card_close(file)) goto failed;
        if (card_open(file,backup)) {
            if (!card_close(file) || remove(backup)) goto failed;
        }
        if (rename(path,backup)) goto failed;
        moved=1;
    }
    if (!rename(temp,path)) return 1;
    if (moved) rename(backup,path);
failed:
    remove(temp);
    return 0;
}
